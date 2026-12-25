#include "of.h"
#include "ff.h"
#include "rb_host.h"
#include "rb_font.h"
#include "rb_meta.h"
#include "rb_cover.h"
#include "rb_lrc.h"
#include "rb_state.h"
#include "font8x8.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

extern int diskio_img_open(const char *pc_path);
extern uint64_t diskio_img_size(void);

#define RGB565(r, g, b) ((uint16_t)((((r) & 0xf8) << 8) | (((g) & 0xfc) << 3) | (((b) & 0xf8) >> 3)))

#define COL_BLACK   RGB565(0, 0, 0)
#define COL_BG      RGB565(13, 17, 25)
#define COL_CARD    RGB565(22, 30, 44)
#define COL_BAR     RGB565(26, 36, 54)
#define COL_BORDER  RGB565(50, 68, 96)
#define COL_SEL     RGB565(46, 92, 168)
#define COL_TEXT    RGB565(238, 242, 250)
#define COL_DIM     RGB565(142, 158, 182)
#define COL_MUTED   RGB565(92, 106, 128)
#define COL_ACCENT  RGB565(92, 212, 255)
#define COL_GOOD    RGB565(80, 228, 136)
#define COL_WARN    RGB565(255, 198, 72)
#define COL_BAD     RGB565(255, 86, 86)
#define COL_DIR     RGB565(255, 216, 118)

#define MAX_ENTRIES 256
#define MAX_NAME    128
#define MAX_PATHLEN 384

typedef struct {
    char name[MAX_NAME];
    bool is_dir;
    rb_codec_kind_t codec;
    uint32_t size;
} dir_entry_t;

typedef enum {
    VIEW_BROWSER = 0,
    VIEW_WPS     = 1,
} ui_view_t;

static FATFS g_fs;
static bool g_fs_ok = false;
static char g_cwd[MAX_PATHLEN] = "/Music";
static dir_entry_t g_entries[MAX_ENTRIES];
static int g_entry_count = 0;
static int g_sel = 0;
static int g_scroll = 0;

static ui_view_t g_view = VIEW_BROWSER;
static bool g_locked = false;
static bool g_playing = false;
static bool g_paused = false;
static bool g_want_switch = false;
static bool g_want_seek = false;
static int32_t g_seek_target_ms = 0;
static int g_next_track_idx = -1;
static char g_play_path[MAX_PATHLEN];
static char g_play_name[MAX_NAME];
static rb_codec_kind_t g_play_kind = RB_CODEC_NONE;
static int g_play_idx = -1;

/* Active track metadata, cover art, lyrics, and saved state */
static rb_meta_t g_meta;
static rb_cover_t g_cover;
static rb_lrc_t g_lrc;
static rb_saved_state_t g_saved;
static bool g_state_dirty = false;
static uint32_t g_last_save_ms = 0;

/* Software volume table (-40 dB .. 0 dB in 2 dB steps -> Q15 gain 0..32768) */
static const uint16_t g_vol_q15[21] = {
      328,   413,   519,   654,   823,  1036,  1305,  1642,  2068,  2603,
     3277,  4125,  5193,  6538,  8231, 10362, 13045, 16423, 20675, 26029, 32768
};
static int16_t g_scaled_pcm[2048 * 2];

/* Audio & benchmark metrics */
static int g_ring_cap = OF_AUDIO_RING_PAIRS;
static uint32_t g_cpu_mhz = 95;
static uint64_t g_frames_played = 0;
static uint64_t g_decode_us_total = 0;
static uint32_t g_last_ui_ms = 0;
static unsigned long g_elapsed_ms = 0;
static int g_backlog_ms = 0;
static int g_min_backlog_ms = 9999;
static int g_underruns = 0;
static float g_speed_x = 0.0f;
static uint32_t g_last_pcm_out_us = 0;

/* Target ring fill: ~300 ms (14,400 stereo pairs @ 48 kHz) */
#define TARGET_BACKLOG_PAIRS 14400

static uint32_t now_ms(void) {
#ifdef OF_PC
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL);
#else
    return (uint32_t)of_time_ms();
#endif
}

static uint32_t now_us(void) {
#ifdef OF_PC
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)ts.tv_nsec / 1000ULL);
#else
    return (uint32_t)of_time_us();
#endif
}

static void draw_rect(uint16_t *fb, int x, int y, int w, int h, uint16_t col) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > OF_SCREEN_W) w = OF_SCREEN_W - x;
    if (y + h > OF_SCREEN_H) h = OF_SCREEN_H - y;
    for (int j = 0; j < h; j++) {
        uint16_t *row = fb + (y + j) * OF_SCREEN_W + x;
        for (int i = 0; i < w; i++) row[i] = col;
    }
}

static void draw_border(uint16_t *fb, int x, int y, int w, int h, uint16_t col) {
    draw_rect(fb, x, y, w, 1, col);
    draw_rect(fb, x, y + h - 1, w, 1, col);
    draw_rect(fb, x, y, 1, h, col);
    draw_rect(fb, x + w - 1, y, 1, h, col);
}

static void draw_char8(uint16_t *fb, int x, int y, char c, uint16_t fg) {
    if ((unsigned char)c < 32 || (unsigned char)c > 126) c = '?';
    const uint8_t *g = font8x8_ascii[(unsigned char)c - 32];
    for (int r = 0; r < 8; r++) {
        int py = y + r;
        if (py < 0 || py >= OF_SCREEN_H) continue;
        uint8_t bits = g[r];
        for (int col = 0; col < 8; col++) {
            int px = x + col;
            if (px < 0 || px >= OF_SCREEN_W) continue;
            if (bits & (0x80u >> col)) fb[py * OF_SCREEN_W + px] = fg;
        }
    }
}

static void draw_text8(uint16_t *fb, int x, int y, const char *s, uint16_t fg, int max_chars) {
    int n = 0;
    while (*s && (max_chars <= 0 || n < max_chars)) {
        draw_char8(fb, x + n * 8, y, *s++, fg);
        n++;
    }
}

static void draw_utf8(uint16_t *fb, int x, int y, const char *s, uint16_t fg, int max_px) {
    rb_font_draw_utf8(fb, OF_SCREEN_W, OF_SCREEN_H, x, y, s, fg, max_px, 1);
}

static void draw_cover(uint16_t *fb, int x, int y, int box) {
    draw_rect(fb, x, y, box, box, COL_CARD);
    draw_border(fb, x, y, box, box, COL_BORDER);
    if (g_cover.valid) {
        int ox = x + (box - g_cover.w) / 2;
        int oy = y + (box - g_cover.h) / 2;
        for (int j = 0; j < g_cover.h; j++) {
            int py = oy + j;
            if (py < 0 || py >= OF_SCREEN_H) continue;
            const uint16_t *src = g_cover.pixels + j * g_cover.w;
            uint16_t *dst = fb + py * OF_SCREEN_W + ox;
            for (int i = 0; i < g_cover.w; i++) {
                if (ox + i >= 0 && ox + i < OF_SCREEN_W) dst[i] = src[i];
            }
        }
    } else {
        draw_text8(fb, x + 24, y + box / 2 - 4, "NO ART", COL_MUTED, 8);
    }
}

static rb_codec_kind_t detect_codec(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot) return RB_CODEC_NONE;
    char ext[8];
    size_t i = 0;
    dot++;
    while (dot[i] && i + 1 < sizeof(ext)) {
        ext[i] = (char)tolower((unsigned char)dot[i]);
        i++;
    }
    ext[i] = '\0';
    if (strcmp(ext, "m4a") == 0 || strcmp(ext, "mp4") == 0 || strcmp(ext, "aac") == 0) {
        return RB_CODEC_AAC;
    }
    if (strcmp(ext, "mp3") == 0) {
        return RB_CODEC_MPA;
    }
    return RB_CODEC_NONE;
}

static int cmp_entry(const void *a, const void *b) {
    const dir_entry_t *ea = (const dir_entry_t *)a;
    const dir_entry_t *eb = (const dir_entry_t *)b;
    if (ea->is_dir != eb->is_dir) return ea->is_dir ? -1 : 1;
    return strcasecmp(ea->name, eb->name);
}

static void load_dir(const char *path) {
    g_entry_count = 0;
    g_sel = 0;
    g_scroll = 0;
    if (!g_fs_ok) return;

    DIR dir;
    FILINFO fno;
    if (f_opendir(&dir, path) != FR_OK) return;
    while (g_entry_count < MAX_ENTRIES) {
        if (f_readdir(&dir, &fno) != FR_OK || fno.fname[0] == '\0') break;
        if (fno.fname[0] == '.') continue;
        bool is_dir = (fno.fattrib & AM_DIR) != 0;
        rb_codec_kind_t ck = is_dir ? RB_CODEC_NONE : detect_codec(fno.fname);
        if (!is_dir && ck == RB_CODEC_NONE) continue;
        dir_entry_t *e = &g_entries[g_entry_count++];
        size_t n = strlen(fno.fname);
        if (n >= MAX_NAME) n = MAX_NAME - 1;
        memcpy(e->name, fno.fname, n);
        e->name[n] = '\0';
        e->is_dir = is_dir;
        e->codec = ck;
        e->size = (uint32_t)fno.fsize;
    }
    f_closedir(&dir);
    if (g_entry_count > 1) {
        qsort(g_entries, (size_t)g_entry_count, sizeof(dir_entry_t), cmp_entry);
    }
}

static void join_path(char *dst, size_t dst_sz, const char *dir, const char *name) {
    if (strcmp(dir, "/") == 0) {
        snprintf(dst, dst_sz, "/%s", name);
    } else {
        size_t dl = strlen(dir);
        size_t nl = strlen(name);
        if (dl + 1 + nl >= dst_sz) {
            if (dl >= dst_sz - 1) dl = dst_sz - 1;
            memcpy(dst, dir, dl);
            dst[dl] = '\0';
            return;
        }
        memcpy(dst, dir, dl);
        dst[dl] = '/';
        memcpy(dst + dl + 1, name, nl + 1);
    }
}

static void go_parent(void) {
    if (strcmp(g_cwd, "/") == 0) return;
    char *slash = strrchr(g_cwd, '/');
    if (!slash || slash == g_cwd) strcpy(g_cwd, "/");
    else *slash = '\0';
    load_dir(g_cwd);
}

static void flush_saved_state(bool force) {
    uint32_t ms = now_ms();
    if (!force && (!g_state_dirty || ms - g_last_save_ms < 2000)) return;
    g_saved.resume_ms = (uint32_t)g_elapsed_ms;
    strncpy(g_saved.last_dir, g_cwd, sizeof(g_saved.last_dir) - 1);
    g_saved.last_dir[sizeof(g_saved.last_dir) - 1] = '\0';
    if (g_play_path[0]) {
        strncpy(g_saved.last_track, g_play_path, sizeof(g_saved.last_track) - 1);
        g_saved.last_track[sizeof(g_saved.last_track) - 1] = '\0';
    }
    rb_state_save(&g_saved);
    g_state_dirty = false;
    g_last_save_ms = ms;
}

static void render_progress(uint16_t *fb, int y) {
    uint32_t cur_ms = (uint32_t)g_elapsed_ms;
    uint32_t tot_ms = g_meta.length_ms;
    if (tot_ms > 0 && cur_ms > tot_ms) cur_ms = tot_ms;

    char tbuf[32];
    unsigned cs = cur_ms / 1000u;
    if (tot_ms > 0) {
        unsigned ts = tot_ms / 1000u;
        snprintf(tbuf, sizeof(tbuf), "%02u:%02u / %02u:%02u", cs / 60, cs % 60, ts / 60, ts % 60);
    } else {
        snprintf(tbuf, sizeof(tbuf), "%02u:%02u", cs / 60, cs % 60);
    }
    draw_text8(fb, 10, y, tbuf, COL_DIM, 20);

    int bx = 10, by = y + 11, bw = OF_SCREEN_W - 20, bh = 7;
    draw_rect(fb, bx, by, bw, bh, COL_CARD);
    draw_border(fb, bx, by, bw, bh, COL_BORDER);
    if (tot_ms > 0) {
        int fw = (int)(((uint64_t)cur_ms * (uint64_t)(bw - 2)) / (uint64_t)tot_ms);
        if (fw > bw - 2) fw = bw - 2;
        if (fw > 0) draw_rect(fb, bx + 1, by + 1, fw, bh - 2, COL_ACCENT);
    }
}

static void render_ui(void) {
    uint16_t *fb = of_video_surface16();

    /* Key-lock + screen-blank mode: pure black framebuffer */
    if (g_locked) {
        draw_rect(fb, 0, 0, OF_SCREEN_W, OF_SCREEN_H, COL_BLACK);
        of_video_flip();
        return;
    }

    draw_rect(fb, 0, 0, OF_SCREEN_W, OF_SCREEN_H, COL_BG);

    /* Top bar */
    draw_rect(fb, 0, 0, OF_SCREEN_W, 20, COL_BAR);
    char hdr[48];
    snprintf(hdr, sizeof(hdr), "PocketRock  Vol:%ddB", (int)g_saved.volume_db);
    draw_text8(fb, 6, 6, hdr, COL_ACCENT, 24);
    if (g_playing) {
        char st[20];
        snprintf(st, sizeof(st), "%s %.1fx", g_paused ? "PAUSE" : "PLAY ", g_speed_x);
        draw_text8(fb, 224, 6, st, g_paused ? COL_WARN : COL_GOOD, 12);
    }

    if (!g_fs_ok) {
        draw_text8(fb, 12, 48, "music.img not found / mount failed", COL_BAD, 38);
        draw_text8(fb, 12, 68, "Place music.img in slot 4 (<=4 GiB)", COL_DIM, 38);
        of_video_flip();
        return;
    }

    if (g_view == VIEW_BROWSER) {
        draw_utf8(fb, 6, 22, g_cwd, COL_DIM, OF_SCREEN_W - 12);
        draw_rect(fb, 0, 39, OF_SCREEN_W, 1, COL_BORDER);

        const int rows = 10;
        if (g_sel < g_scroll) g_scroll = g_sel;
        if (g_sel >= g_scroll + rows) g_scroll = g_sel - rows + 1;

        for (int r = 0; r < rows; r++) {
            int idx = g_scroll + r;
            if (idx >= g_entry_count) break;
            int y = 42 + r * 18;
            if (idx == g_sel) {
                draw_rect(fb, 2, y, OF_SCREEN_W - 4, 17, COL_SEL);
            }
            const dir_entry_t *e = &g_entries[idx];
            if (e->is_dir) {
                draw_text8(fb, 6, y + 4, "DIR", COL_DIR, 4);
                draw_utf8(fb, 38, y + 1, e->name, COL_DIR, OF_SCREEN_W - 44);
            } else {
                const char *tag = (e->codec == RB_CODEC_AAC) ? "AAC" : "MP3";
                draw_text8(fb, 6, y + 4, tag, COL_ACCENT, 4);
                draw_utf8(fb, 38, y + 1, e->name, COL_TEXT, OF_SCREEN_W - 44);
            }
        }
        if (g_entry_count == 0) {
            draw_text8(fb, 12, 64, "(empty folder)", COL_DIM, 30);
        }

        draw_rect(fb, 0, 224, OF_SCREEN_W, 16, COL_BAR);
        draw_text8(fb, 6, 228, "A:Play B:Up X:WPS START:Resume", COL_DIM, 38);
    } else if (g_saved.wps_mode == 0) {
        /* ── WPS Sub-mode 0: Cover Art + Tags + 2-Line Synced Lyric + Progress ── */
        draw_cover(fb, 10, 28, 104);

        const char *title  = g_meta.title[0]  ? g_meta.title  : (g_play_name[0] ? g_play_name : "(none)");
        const char *artist = g_meta.artist[0] ? g_meta.artist : "Unknown Artist";
        const char *album  = g_meta.album[0]  ? g_meta.album  : "";

        draw_utf8(fb, 122, 30, title,  COL_TEXT,   192);
        draw_utf8(fb, 122, 50, artist, COL_ACCENT, 192);
        draw_utf8(fb, 122, 70, album,  COL_DIM,    192);

        char info[40];
        const char *fmt = (g_play_kind == RB_CODEC_AAC) ? "AAC-LC" :
                          (g_play_kind == RB_CODEC_MPA) ? "MP3" : "---";
        snprintf(info, sizeof(info), "%s  %u Hz", fmt, rb_host_last_sample_rate());
        draw_text8(fb, 122, 96, info, COL_DIM, 24);

        snprintf(info, sizeof(info), "%.2fx  drop:%d  %s",
                 g_speed_x, g_underruns, g_lrc.loaded ? "LRC" : "");
        draw_text8(fb, 122, 112, info, g_underruns == 0 ? COL_GOOD : COL_BAD, 24);

        /* 2-line synced LRC preview (current + next line) */
        draw_rect(fb, 10, 142, OF_SCREEN_W - 20, 42, COL_CARD);
        if (g_lrc.loaded) {
            int li = rb_lrc_find_line(&g_lrc, (int32_t)g_elapsed_ms);
            if (li >= 0 && g_lrc.lines[li].text[0]) {
                draw_utf8(fb, 14, 145, g_lrc.lines[li].text, COL_ACCENT, OF_SCREEN_W - 28);
            } else {
                draw_text8(fb, 14, 149, "...", COL_MUTED, 10);
            }
            if (li + 1 >= 0 && li + 1 < g_lrc.count && g_lrc.lines[li + 1].text[0]) {
                draw_utf8(fb, 14, 165, g_lrc.lines[li + 1].text, COL_DIM, OF_SCREEN_W - 28);
            }
        } else {
            draw_text8(fb, 14, 159, "Y:Mode  SEL:Lock  L/R:Seek", COL_MUTED, 34);
        }

        render_progress(fb, 194);

        draw_rect(fb, 0, 224, OF_SCREEN_W, 16, COL_BAR);
        draw_text8(fb, 6, 228, "A:Pause U/D:Vol L/R:Seek Y:View", COL_DIM, 38);
    } else if (g_saved.wps_mode == 1) {
        /* ── WPS Sub-mode 1: Full-Screen Synced Lyrics ── */
        const char *title = g_meta.title[0] ? g_meta.title : g_play_name;
        draw_utf8(fb, 10, 24, title, COL_ACCENT, OF_SCREEN_W - 20);
        draw_rect(fb, 0, 42, OF_SCREEN_W, 1, COL_BORDER);

        if (!g_lrc.loaded) {
            draw_text8(fb, 20, 96, "No .lrc file found for this track", COL_DIM, 36);
        } else {
            int cur = rb_lrc_find_line(&g_lrc, (int32_t)g_elapsed_ms);
            int base = (cur >= 2) ? (cur - 2) : 0;
            for (int r = 0; r < 7; r++) {
                int idx = base + r;
                if (idx >= g_lrc.count) break;
                int y = 48 + r * 20;
                bool active = (idx == cur);
                if (active) {
                    draw_rect(fb, 4, y - 1, OF_SCREEN_W - 8, 19, COL_CARD);
                }
                uint16_t col = active ? COL_ACCENT : (idx < cur ? COL_MUTED : COL_TEXT);
                draw_utf8(fb, 10, y + 1, g_lrc.lines[idx].text, col, OF_SCREEN_W - 20);
            }
        }
        render_progress(fb, 196);
        draw_rect(fb, 0, 224, OF_SCREEN_W, 16, COL_BAR);
        draw_text8(fb, 6, 228, "LYRICS  Y:NextView  B:Files", COL_DIM, 38);
    } else {
        /* ── WPS Sub-mode 2: Telemetry HUD ── */
        draw_text8(fb, 10, 28, "TELEMETRY HUD (RV32 os25)", COL_ACCENT, 30);
        char buf[64];
        snprintf(buf, sizeof(buf), "CPU Clock:     %u MHz", (unsigned)g_cpu_mhz);
        draw_text8(fb, 10, 48, buf, COL_TEXT, 37);
        snprintf(buf, sizeof(buf), "Decode Speed:  %.2fx real-time", g_speed_x);
        draw_text8(fb, 10, 66, buf, g_speed_x >= 1.2f ? COL_GOOD : COL_WARN, 37);
        snprintf(buf, sizeof(buf), "Audio Backlog: %d ms (min %d ms)",
                 g_backlog_ms, g_min_backlog_ms == 9999 ? 0 : g_min_backlog_ms);
        draw_text8(fb, 10, 84, buf, g_backlog_ms >= 80 ? COL_GOOD : COL_WARN, 37);
        snprintf(buf, sizeof(buf), "Underruns:     %d", g_underruns);
        draw_text8(fb, 10, 102, buf, g_underruns == 0 ? COL_GOOD : COL_BAD, 37);
        snprintf(buf, sizeof(buf), "Ring Cap:      %d pairs (%d ms)",
                 g_ring_cap, (g_ring_cap * 1000) / 48000);
        draw_text8(fb, 10, 120, buf, COL_DIM, 37);
        snprintf(buf, sizeof(buf), "Cover Art:     %s (%dx%d)",
                 g_cover.valid ? "LOADED" : "none", g_cover.w, g_cover.h);
        draw_text8(fb, 10, 138, buf, COL_DIM, 37);
        snprintf(buf, sizeof(buf), "Lyrics (.lrc): %s (%d lines)",
                 g_lrc.loaded ? "LOADED" : "none", g_lrc.count);
        draw_text8(fb, 10, 156, buf, COL_DIM, 37);
        snprintf(buf, sizeof(buf), "Volume:        %d dB (save slot 10)", (int)g_saved.volume_db);
        draw_text8(fb, 10, 174, buf, COL_DIM, 37);
        render_progress(fb, 196);
        draw_rect(fb, 0, 224, OF_SCREEN_W, 16, COL_BAR);
        draw_text8(fb, 6, 228, "HUD  Y:CoverWPS  SEL:Lock  B:Files", COL_DIM, 38);
    }

    of_video_flip();
}

static void request_play_index(int idx) {
    if (idx < 0 || idx >= g_entry_count || g_entries[idx].is_dir) return;
    g_next_track_idx = idx;
    g_want_switch = true;
}

static void step_track(int delta) {
    if (g_entry_count <= 0) return;
    int idx = g_play_idx;
    for (int tries = 0; tries < g_entry_count; tries++) {
        idx += delta;
        if (idx < 0) idx = g_entry_count - 1;
        if (idx >= g_entry_count) idx = 0;
        if (!g_entries[idx].is_dir) {
            request_play_index(idx);
            return;
        }
    }
}

static void try_resume_saved(void) {
    if (!g_fs_ok || !g_saved.last_track[0]) return;
    const char *slash = strrchr(g_saved.last_track, '/');
    if (!slash) return;
    char dir[MAX_PATHLEN];
    if (slash == g_saved.last_track) {
        strcpy(dir, "/");
    } else {
        size_t dl = (size_t)(slash - g_saved.last_track);
        if (dl >= sizeof(dir)) dl = sizeof(dir) - 1;
        memcpy(dir, g_saved.last_track, dl);
        dir[dl] = '\0';
    }
    const char *fname = slash + 1;
    strncpy(g_cwd, dir, sizeof(g_cwd) - 1);
    g_cwd[sizeof(g_cwd) - 1] = '\0';
    load_dir(g_cwd);
    for (int i = 0; i < g_entry_count; i++) {
        if (!g_entries[i].is_dir && strcmp(g_entries[i].name, fname) == 0) {
            g_sel = i;
            if (g_saved.resume_ms > 2000) {
                g_want_seek = true;
                g_seek_target_ms = (int32_t)g_saved.resume_ms;
            }
            request_play_index(i);
            g_view = VIEW_WPS;
            return;
        }
    }
}

static void poll_ui_input(void) {
    of_input_poll();

    /* SELECT toggles Key Lock + Black Screen from anywhere */
    if (of_btn_pressed(OF_BTN_SELECT)) {
        g_locked = !g_locked;
        render_ui();
        return;
    }
    if (g_locked) {
        return;
    }

    if (of_btn_pressed(OF_BTN_X)) {
        g_view = (g_view == VIEW_BROWSER) ? VIEW_WPS : VIEW_BROWSER;
    }

    if (g_view == VIEW_BROWSER) {
        if (of_btn_pressed(OF_BTN_UP) && g_entry_count > 0) {
            g_sel = (g_sel > 0) ? g_sel - 1 : g_entry_count - 1;
        }
        if (of_btn_pressed(OF_BTN_DOWN) && g_entry_count > 0) {
            g_sel = (g_sel + 1) % g_entry_count;
        }
        if (of_btn_pressed(OF_BTN_B)) {
            go_parent();
        }
        if (of_btn_pressed(OF_BTN_START) && !g_playing) {
            try_resume_saved();
        }
        if (of_btn_pressed(OF_BTN_A) && g_entry_count > 0) {
            const dir_entry_t *e = &g_entries[g_sel];
            if (e->is_dir) {
                char next[MAX_PATHLEN];
                join_path(next, sizeof(next), g_cwd, e->name);
                strncpy(g_cwd, next, sizeof(g_cwd) - 1);
                g_cwd[sizeof(g_cwd) - 1] = '\0';
                load_dir(g_cwd);
            } else {
                request_play_index(g_sel);
                g_view = VIEW_WPS;
            }
        }
    } else {
        if (of_btn_pressed(OF_BTN_A) && g_playing) {
            g_paused = !g_paused;
            g_state_dirty = true;
            flush_saved_state(true);
        }
        if (of_btn_pressed(OF_BTN_B)) {
            g_view = VIEW_BROWSER;
        }
        if (of_btn_pressed(OF_BTN_Y)) {
            g_saved.wps_mode = (g_saved.wps_mode + 1u) % 3u;
            g_state_dirty = true;
        }
        if (of_btn_pressed(OF_BTN_UP)) {
            if (g_saved.volume_db < 0) {
                g_saved.volume_db += 2;
                if (g_saved.volume_db > 0) g_saved.volume_db = 0;
                g_state_dirty = true;
            }
        }
        if (of_btn_pressed(OF_BTN_DOWN)) {
            if (g_saved.volume_db > -40) {
                g_saved.volume_db -= 2;
                if (g_saved.volume_db < -40) g_saved.volume_db = -40;
                g_state_dirty = true;
            }
        }
        if (of_btn_pressed(OF_BTN_LEFT) && g_playing) {
            int32_t t = (int32_t)g_elapsed_ms - 10000;
            if (t < 0) t = 0;
            g_seek_target_ms = t;
            g_want_seek = true;
        }
        if (of_btn_pressed(OF_BTN_RIGHT) && g_playing) {
            int32_t t = (int32_t)g_elapsed_ms + 10000;
            if (g_meta.length_ms > 2000 && t > (int32_t)g_meta.length_ms - 1000) {
                t = (int32_t)g_meta.length_ms - 1000;
            }
            g_seek_target_ms = t;
            g_want_seek = true;
        }
        if (of_btn_pressed(OF_BTN_L1)) {
            step_track(-1);
        }
        if (of_btn_pressed(OF_BTN_R1)) {
            step_track(1);
        }
    }
}

typedef struct {
    FIL fil;
    uint64_t pos;
} fatfs_io_t;

static size_t fatfs_read_at(void *ctx, uint64_t offset, void *dst, size_t len) {
    fatfs_io_t *io = (fatfs_io_t *)ctx;
    if (io->pos != offset) {
        if (f_lseek(&io->fil, (FSIZE_t)offset) != FR_OK) return 0;
        io->pos = offset;
    }
    UINT br = 0;
    if (f_read(&io->fil, dst, (UINT)len, &br) != FR_OK) return 0;
    io->pos += br;
    return (size_t)br;
}

static bool player_pcm_out(void *ctx, const int16_t *stereo_s16, int frames) {
    (void)ctx;
    uint32_t t_us = now_us();
    if (g_last_pcm_out_us != 0 && t_us >= g_last_pcm_out_us) {
        g_decode_us_total += (uint64_t)(t_us - g_last_pcm_out_us);
    }

    /* Apply software volume */
    const int16_t *out_ptr = stereo_s16;
    int vol_idx = (g_saved.volume_db + 40) / 2;
    if (vol_idx < 0) vol_idx = 0;
    if (vol_idx > 20) vol_idx = 20;
    uint16_t gain = g_vol_q15[vol_idx];
    if (gain < 32768 && frames <= 2048) {
        for (int i = 0; i < frames * 2; i++) {
            g_scaled_pcm[i] = (int16_t)(((int32_t)stereo_s16[i] * (int32_t)gain) >> 15);
        }
        out_ptr = g_scaled_pcm;
    }

    int written = 0;
    while (written < frames) {
        poll_ui_input();
        if (g_want_switch) return false;

        while (g_paused && !g_want_switch) {
            poll_ui_input();
            uint32_t ms = now_ms();
            if (ms - g_last_ui_ms >= 33) {
                g_last_ui_ms = ms;
                render_ui();
            }
            usleep(10000);
        }
        if (g_want_switch) return false;

        int free_pairs = of_audio_free();
        int queued = g_ring_cap - free_pairs;
        if (queued < 0) queued = 0;
        g_backlog_ms = (queued * 1000) / 48000;
        if (g_frames_played > 48000ULL / 2) {
            if (g_backlog_ms < g_min_backlog_ms) g_min_backlog_ms = g_backlog_ms;
            if (queued == 0) g_underruns++;
        }

        if (queued >= TARGET_BACKLOG_PAIRS) {
            uint32_t ms = now_ms();
            if (ms - g_last_ui_ms >= 33) {
                g_last_ui_ms = ms;
                render_ui();
            }
            flush_saved_state(false);
            usleep(4000);
            continue;
        }

        int n = of_audio_write(out_ptr + written * 2, frames - written);
        if (n > 0) {
            written += n;
            g_frames_played += (uint64_t)n;
        } else {
            usleep(2000);
        }
    }

    if (g_decode_us_total > 0 && g_frames_played > 4096) {
        double audio_s = (double)g_frames_played / 48000.0;
        double dec_s   = (double)g_decode_us_total / 1000000.0;
        if (dec_s > 0.001) g_speed_x = (float)(audio_s / dec_s);
    }

    uint32_t ms = now_ms();
    if (ms - g_last_ui_ms >= 40) {
        g_last_ui_ms = ms;
        render_ui();
    }

    g_last_pcm_out_us = now_us();
    return !g_want_switch;
}

static long player_get_cmd(void *ctx, intptr_t *param) {
    (void)ctx;
    if (g_want_switch) return RB_CMD_HALT;
    if (g_want_seek) {
        g_want_seek = false;
        if (param) *param = (intptr_t)g_seek_target_ms;
        return RB_CMD_SEEK_TIME;
    }
    return RB_CMD_NULL;
}

static void player_on_elapsed(void *ctx, unsigned long ms) {
    (void)ctx;
    g_elapsed_ms = ms;
}

static void play_selected_track(int idx) {
    const dir_entry_t *e = &g_entries[idx];
    join_path(g_play_path, sizeof(g_play_path), g_cwd, e->name);
    strncpy(g_play_name, e->name, sizeof(g_play_name) - 1);
    g_play_name[sizeof(g_play_name) - 1] = '\0';
    g_play_kind = e->codec;
    g_play_idx = idx;

    fatfs_io_t io;
    memset(&io, 0, sizeof(io));
    if (f_open(&io.fil, g_play_path, FA_READ) != FR_OK) return;

    /* Parse metadata, embedded JPEG/PNG cover, and matching .lrc lyrics */
    rb_meta_parse(&io.fil, e->codec, e->name, &g_meta);
    g_cover.valid = false;
    if (g_meta.has_cover) {
        rb_cover_load(&io.fil, g_meta.cover_offset, g_meta.cover_size, 102, &g_cover);
    }
    rb_lrc_load_for_track(g_play_path, &g_lrc);
    io.pos = 0;
    f_lseek(&io.fil, 0);

    g_playing = true;
    g_paused = false;
    g_want_switch = false;
    g_frames_played = 0;
    g_decode_us_total = 0;
    g_elapsed_ms = g_want_seek ? (unsigned long)g_seek_target_ms : 0;
    g_backlog_ms = 0;
    g_min_backlog_ms = 9999;
    g_underruns = 0;
    g_speed_x = 0.0f;
    g_state_dirty = true;
    flush_saved_state(true);

    g_last_pcm_out_us = now_us();
    render_ui();

    rb_play_request_t req;
    memset(&req, 0, sizeof(req));
    req.kind = e->codec;
    req.filesize = (uint64_t)f_size(&io.fil);
    req.frequency = g_meta.frequency ? g_meta.frequency : 44100u;
    req.lead_trim = g_meta.lead_trim;
    req.tail_trim = g_meta.tail_trim;
    req.bitrate = g_meta.bitrate_kbps ? g_meta.bitrate_kbps : 192u;
    req.layer = g_meta.layer;
    req.first_frame_offset = g_meta.first_frame_offset;
    req.length_ms = g_meta.length_ms;
    req.io_ctx = &io;
    req.read_at = fatfs_read_at;
    req.pcm_out = player_pcm_out;
    req.get_cmd = player_get_cmd;
    req.on_elapsed = player_on_elapsed;

    rb_host_play(&req);
    f_close(&io.fil);

    bool natural_eof = !g_want_switch;
    g_playing = false;
    g_want_seek = false;
    if (natural_eof) {
        step_track(1);
    }
}

int main(void) {
    of_video_init();
    of_video_set_color_mode(OF_VIDEO_MODE_RGB565);
    of_audio_init();

    int cap = of_audio_free();
    if (cap > 0) g_ring_cap = cap;

#ifndef OF_PC
    uint32_t hz = of_get_caps()->cpu_freq_hz;
    if (hz >= 1000000u) g_cpu_mhz = hz / 1000000u;
    of_file_slot_register(4, "music.img");
#endif

    rb_host_init();
    rb_state_load(&g_saved);

    if (diskio_img_open(NULL) == 0 && f_mount(&g_fs, "", 1) == FR_OK) {
        g_fs_ok = true;
        DIR d;
        if (g_saved.last_dir[0] && f_opendir(&d, g_saved.last_dir) == FR_OK) {
            f_closedir(&d);
            strncpy(g_cwd, g_saved.last_dir, sizeof(g_cwd) - 1);
            g_cwd[sizeof(g_cwd) - 1] = '\0';
        } else if (f_opendir(&d, "/Music") == FR_OK) {
            f_closedir(&d);
            strcpy(g_cwd, "/Music");
        } else {
            strcpy(g_cwd, "/");
        }
        load_dir(g_cwd);
    }

    render_ui();

    while (1) {
        if (g_want_switch && g_next_track_idx >= 0) {
            int idx = g_next_track_idx;
            g_next_track_idx = -1;
            g_want_switch = false;
            play_selected_track(idx);
            render_ui();
            continue;
        }
        poll_ui_input();
        uint32_t ms = now_ms();
        if (ms - g_last_ui_ms >= 33) {
            g_last_ui_ms = ms;
            render_ui();
        }
        flush_saved_state(false);
        usleep(10000);
    }
    return 0;
}

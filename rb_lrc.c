#include "rb_lrc.h"
#include "ff.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#define LRC_MAX_BYTES (64u * 1024u)
static char g_lrc_buf[LRC_MAX_BYTES + 1];

static int cmp_lrc(const void *a, const void *b) {
    const rb_lrc_line_t *la = (const rb_lrc_line_t *)a;
    const rb_lrc_line_t *lb = (const rb_lrc_line_t *)b;
    if (la->time_ms < lb->time_ms) return -1;
    if (la->time_ms > lb->time_ms) return 1;
    return 0;
}

static bool parse_tag_ms(const char *p, const char *end, int32_t *out_ms) {
    /* Accepts mm:ss, mm:ss.xx, mm:ss.xxx, mm:ss:xx */
    const char *q = p;
    if (q >= end || !isdigit((unsigned char)*q)) return false;
    int mm = 0;
    while (q < end && isdigit((unsigned char)*q)) {
        mm = mm * 10 + (*q++ - '0');
    }
    if (q >= end || *q != ':') return false;
    q++;
    if (q >= end || !isdigit((unsigned char)*q)) return false;
    int ss = 0;
    while (q < end && isdigit((unsigned char)*q)) {
        ss = ss * 10 + (*q++ - '0');
    }
    int ms = 0;
    if (q < end && (*q == '.' || *q == ':')) {
        q++;
        int digits = 0;
        int val = 0;
        while (q < end && isdigit((unsigned char)*q) && digits < 3) {
            val = val * 10 + (*q++ - '0');
            digits++;
        }
        while (q < end && isdigit((unsigned char)*q)) q++;
        if (digits == 1) ms = val * 100;
        else if (digits == 2) ms = val * 10;
        else ms = val;
    }
    if (q != end) return false;
    *out_ms = (int32_t)(mm * 60000 + ss * 1000 + ms);
    return true;
}

bool rb_lrc_load_for_track(const char *track_path, rb_lrc_t *out) {
    memset(out, 0, sizeof(*out));
    if (!track_path) return false;

    const char *dot = strrchr(track_path, '.');
    if (!dot) return false;
    size_t base_len = (size_t)(dot - track_path);
    if (base_len + 5 >= 400) return false;

    char lrc_path[400];
    memcpy(lrc_path, track_path, base_len);
    memcpy(lrc_path + base_len, ".lrc", 5);

    FIL fil;
    if (f_open(&fil, lrc_path, FA_READ) != FR_OK) {
        return false;
    }
    FSIZE_t fsz = f_size(&fil);
    if (fsz > LRC_MAX_BYTES) fsz = LRC_MAX_BYTES;
    UINT br = 0;
    FRESULT fr = f_read(&fil, g_lrc_buf, (UINT)fsz, &br);
    f_close(&fil);
    if (fr != FR_OK || br == 0) return false;
    g_lrc_buf[br] = '\0';

    char *p = g_lrc_buf;
    /* Skip UTF-8 BOM if present */
    if (br >= 3 && (unsigned char)p[0] == 0xEF &&
        (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) {
        p += 3;
    }

    while (*p && out->count < RB_LRC_MAX_LINES) {
        char *eol = p;
        while (*eol && *eol != '\n' && *eol != '\r') eol++;
        char *next = eol;
        while (*next == '\r' || *next == '\n') next++;
        *eol = '\0';

        int32_t stamps[16];
        int nstamps = 0;
        char *cur = p;
        while (*cur == '[') {
            char *rb = strchr(cur + 1, ']');
            if (!rb) break;
            int32_t tms = 0;
            if (parse_tag_ms(cur + 1, rb, &tms)) {
                if (nstamps < 16) stamps[nstamps++] = tms;
            } else if (rb - (cur + 1) > 7 && strncasecmp(cur + 1, "offset:", 7) == 0) {
                out->offset_ms = (int32_t)strtol(cur + 8, NULL, 10);
            }
            cur = rb + 1;
        }
        while (*cur == ' ' || *cur == '\t') cur++;
        size_t tlen = strlen(cur);
        while (tlen > 0 && (cur[tlen - 1] == ' ' || cur[tlen - 1] == '\t')) tlen--;

        for (int i = 0; i < nstamps && out->count < RB_LRC_MAX_LINES; i++) {
            rb_lrc_line_t *ln = &out->lines[out->count++];
            ln->time_ms = stamps[i];
            size_t cp = tlen < RB_LRC_LINE_LEN - 1 ? tlen : RB_LRC_LINE_LEN - 1;
            memcpy(ln->text, cur, cp);
            ln->text[cp] = '\0';
        }
        p = next;
    }

    if (out->count > 1) {
        qsort(out->lines, (size_t)out->count, sizeof(rb_lrc_line_t), cmp_lrc);
    }
    out->loaded = (out->count > 0);
    return out->loaded;
}

int rb_lrc_find_line(const rb_lrc_t *lrc, int32_t elapsed_ms) {
    if (!lrc || !lrc->loaded || lrc->count == 0) return -1;
    int32_t t = elapsed_ms + lrc->offset_ms;
    if (t < lrc->lines[0].time_ms) return -1;
    int lo = 0, hi = lrc->count - 1, ans = 0;
    while (lo <= hi) {
        int mid = lo + ((hi - lo) >> 1);
        if (lrc->lines[mid].time_ms <= t) {
            ans = mid;
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return ans;
}

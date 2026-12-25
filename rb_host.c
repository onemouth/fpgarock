#include "rb_host.h"
#include "codecs.h"
#include "dsp_core.h"
#include "dsp_proc_entry.h"

#include <stdlib.h>
#include <string.h>

extern struct codec_api *ci;

/* Linked statically from unmodified upstream aac.c and mpa.c */
extern enum codec_status aac_codec_main(enum codec_entry_call_reason reason);
extern enum codec_status aac_codec_run(void);
extern enum codec_status mpa_codec_main(enum codec_entry_call_reason reason);
extern enum codec_status mpa_codec_run(void);

enum codec_status aac_codec_start(enum codec_entry_call_reason reason) {
    return aac_codec_main(reason);
}

enum codec_status mpa_codec_start(enum codec_entry_call_reason reason) {
    return mpa_codec_main(reason);
}

/* Rockbox codec bump allocator (from lib/rbcodec/codecs/lib/codeclib.c) */
static size_t g_codec_mem_ptr = 0;
static size_t g_codec_bufsize = 0;
static unsigned char *g_codec_mallocbuf = NULL;

int codec_init(void) {
    g_codec_mem_ptr = 0;
    g_codec_mallocbuf = (unsigned char *)ci->codec_get_buffer(&g_codec_bufsize);
    return 0;
}

void codec_set_replaygain(const struct mp3entry *id3) {
    struct dsp_replay_gains gains = {
        .track_gain = id3->track_gain,
        .album_gain = id3->album_gain,
        .track_peak = id3->track_peak,
        .album_peak = id3->album_peak,
    };
    ci->configure(REPLAYGAIN_SET_GAINS, (intptr_t)&gains);
}

void *codec_malloc(size_t size) {
    if (g_codec_mem_ptr + size > g_codec_bufsize) {
        return NULL;
    }
    void *p = &g_codec_mallocbuf[g_codec_mem_ptr];
    g_codec_mem_ptr += MEM_ALIGN_UP(size);
    return p;
}

void *codec_malloc_spare(size_t *size) {
    *size = g_codec_bufsize - g_codec_mem_ptr;
    return &g_codec_mallocbuf[g_codec_mem_ptr];
}

void *codec_calloc(size_t nmemb, size_t size) {
    void *p = codec_malloc(nmemb * size);
    if (p) {
        memset(p, 0, nmemb * size);
    }
    return p;
}

void codec_free(void *ptr) {
    (void)ptr;
}

void *codec_realloc(void *ptr, size_t size) {
    void *p = codec_malloc(size);
    if (p && ptr) {
        memcpy(p, ptr, size);
    }
    return p;
}

size_t codec_strlen(const char *s) {
    return strlen(s);
}

const uint8_t bs_log2_tab[256] = {
    0,0,1,1,2,2,2,2,3,3,3,3,3,3,3,3,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,
    5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,
    6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,
    6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,
    7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,
    7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,
    7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,
    7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7
};

/* Optional DSP effects not yet linked in Phase 1 (unmodified dsp_core.c references them) */
static intptr_t stub_dsp_cfg(struct dsp_proc_entry *this, struct dsp_config *dsp,
                             unsigned int setting, intptr_t value) {
    (void)this; (void)dsp; (void)setting; (void)value;
    return 0;
}
#define STUB_DSP(name) \
    const struct dsp_proc_db_entry name##_proc_db_entry = { DSP_PROC_##name, stub_dsp_cfg }
STUB_DSP(CROSSFEED);
STUB_DSP(EQUALIZER);
STUB_DSP(PBE);
STUB_DSP(AFR);
STUB_DSP(SURROUND);
STUB_DSP(CHANNEL_MODE);
STUB_DSP(COMPRESSOR);

void dsp_timestretch_init(void) {}
long get_replaygain_int(bool album_mode, long track_gain, long album_gain,
                        long track_peak, long album_peak) {
    (void)album_mode; (void)track_gain; (void)album_gain;
    (void)track_peak; (void)album_peak;
    return 0;
}

/* Shared codec_api pointer expected by upstream Rockbox codecs & codeclib.c */
static struct codec_api g_api;
struct codec_api *ci = &g_api;
static struct mp3entry g_id3;

/* Static codec scratch heap (2 MiB) and streaming file buffer (128 KiB) */
#define CODEC_HEAP_SIZE (2u * 1024u * 1024u)
#define FILE_WIN_SIZE   (128u * 1024u)
#define DSP_OUT_FRAMES  1024

static uint8_t g_codec_heap[CODEC_HEAP_SIZE] __attribute__((aligned(64)));
static uint8_t g_file_win[FILE_WIN_SIZE] __attribute__((aligned(64)));
static int16_t g_dsp_out[DSP_OUT_FRAMES * 2] __attribute__((aligned(16)));

static struct {
    rb_play_request_t req;
    uint64_t win_off;
    size_t win_len;
    bool halted;
    bool dsp_ready;
    unsigned int in_freq;
} g_st;

static void file_win_invalidate(void) {
    g_st.win_off = 0;
    g_st.win_len = 0;
}

static size_t file_win_ensure(uint64_t off, size_t want) {
    if (off >= g_st.req.filesize) {
        return 0;
    }
    uint64_t remain = g_st.req.filesize - off;
    if (want > remain) {
        want = (size_t)remain;
    }
    if (want > FILE_WIN_SIZE) {
        want = FILE_WIN_SIZE;
    }
    if (g_st.win_len > 0 && off >= g_st.win_off &&
        (off - g_st.win_off) + want <= g_st.win_len) {
        return want;
    }
    /* Refill window starting at `off` (aligned down slightly only if cheap? Keep exact `off` so want fits). */
    size_t to_read = FILE_WIN_SIZE;
    if ((uint64_t)to_read > remain) {
        to_read = (size_t)remain;
    }
    size_t got = g_st.req.read_at(g_st.req.io_ctx, off, g_file_win, to_read);
    g_st.win_off = off;
    g_st.win_len = got;
    return got < want ? got : want;
}

static void *cb_codec_get_buffer(size_t *size) {
    *size = sizeof(g_codec_heap);
    return g_codec_heap;
}

static void *cb_request_buffer(size_t *realsize, size_t reqsize) {
    if (g_st.halted || (uint64_t)g_api.curpos >= g_st.req.filesize) {
        *realsize = 0;
        return NULL;
    }
    size_t got = file_win_ensure((uint64_t)g_api.curpos, reqsize);
    *realsize = got;
    if (got == 0) {
        return NULL;
    }
    return g_file_win + ((uint64_t)g_api.curpos - g_st.win_off);
}

static size_t cb_read_filebuf(void *ptr, size_t size) {
    uint8_t *dst = (uint8_t *)ptr;
    size_t total = 0;
    while (total < size && !g_st.halted && (uint64_t)g_api.curpos < g_st.req.filesize) {
        size_t chunk = size - total;
        if (chunk > FILE_WIN_SIZE) {
            chunk = FILE_WIN_SIZE;
        }
        size_t got = file_win_ensure((uint64_t)g_api.curpos, chunk);
        if (got == 0) {
            break;
        }
        memcpy(dst + total, g_file_win + ((uint64_t)g_api.curpos - g_st.win_off), got);
        g_api.curpos += (ssize_t)got;
        total += got;
    }
    return total;
}

static void cb_advance_buffer(size_t amount) {
    uint64_t next = (uint64_t)g_api.curpos + amount;
    if (next > g_st.req.filesize) {
        next = g_st.req.filesize;
    }
    g_api.curpos = (ssize_t)next;
}

static bool cb_seek_buffer(size_t newpos) {
    if ((uint64_t)newpos > g_st.req.filesize) {
        return false;
    }
    g_api.curpos = (ssize_t)newpos;
    return true;
}

static void cb_seek_complete(void) {
    struct dsp_config *dsp = dsp_get_config(CODEC_IDX_AUDIO);
    dsp_configure(dsp, DSP_FLUSH, 0);
}
static void cb_set_offset(size_t value) { (void)value; }
static void cb_set_elapsed(unsigned long value) {
    if (g_st.req.on_elapsed) {
        g_st.req.on_elapsed(g_st.req.cb_ctx, value);
    }
}

static void cb_configure(int setting, intptr_t value) {
    struct dsp_config *dsp = dsp_get_config(CODEC_IDX_AUDIO);
    if (setting == DSP_SET_FREQUENCY && value > 0) {
        g_st.in_freq = (unsigned int)value;
    }
    dsp_configure(dsp, (unsigned int)setting, value);
}

static void cb_pcmbuf_insert(const void *ch1, const void *ch2, int count) {
    if (count <= 0 || g_st.halted) {
        return;
    }
    struct dsp_config *dsp = dsp_get_config(CODEC_IDX_AUDIO);
    struct dsp_buffer src;
    src.remcount = count;
    src.pin[0] = ch1;
    src.pin[1] = ch2;
    src.proc_mask = 0;

    while (src.remcount > 0 && !g_st.halted) {
        struct dsp_buffer dst;
        dst.remcount = 0;
        dst.p16out = g_dsp_out;
        dst.bufcount = DSP_OUT_FRAMES;
        dsp_process(dsp, &src, &dst, false);
        if (dst.remcount > 0) {
            if (g_st.req.pcm_out) {
                if (!g_st.req.pcm_out(g_st.req.cb_ctx, g_dsp_out, dst.remcount)) {
                    g_st.halted = true;
                    break;
                }
            }
        } else {
            break;
        }
    }
}

static long cb_get_command(intptr_t *param) {
    if (g_st.halted) {
        return CODEC_ACTION_HALT;
    }
    if (g_st.req.get_cmd) {
        long act = g_st.req.get_cmd(g_st.req.cb_ctx, param);
        if (act == CODEC_ACTION_HALT) {
            g_st.halted = true;
        }
        return act;
    }
    return CODEC_ACTION_NULL;
}

static bool cb_loop_track(void) { return false; }
static void cb_yield(void) {}
static void cb_strip_filesize(off_t size) { (void)size; }

void rb_host_init(void) {
    if (!g_st.dsp_ready) {
        dsp_init();
        g_st.dsp_ready = true;
    }
}

unsigned int rb_host_last_sample_rate(void) {
    return g_st.in_freq;
}

int rb_host_play(const rb_play_request_t *req) {
    rb_host_init();

    memset(&g_st, 0, sizeof(g_st));
    g_st.dsp_ready = true;
    g_st.req = *req;
    g_st.in_freq = req->frequency ? (unsigned int)req->frequency : 44100u;
    file_win_invalidate();

    memset(&g_id3, 0, sizeof(g_id3));
    g_id3.filesize = (unsigned long)req->filesize;
    g_id3.frequency = req->frequency ? req->frequency : 44100ul;
    g_id3.length = req->length_ms;
    g_id3.bitrate = req->bitrate ? req->bitrate : 192u;
    g_id3.first_frame_offset = req->first_frame_offset;
    g_id3.lead_trim = req->lead_trim;
    g_id3.tail_trim = req->tail_trim;
    if (req->kind == RB_CODEC_AAC) {
        g_id3.codectype = AFMT_MP4_AAC;
    } else if (req->kind == RB_CODEC_MPA) {
        g_id3.codectype = AFMT_MPA_L3;
        g_id3.layer = req->layer ? req->layer : 2;
    }

    memset(&g_api, 0, sizeof(g_api));
    g_api.filesize = (off_t)req->filesize;
    g_api.curpos = 0;
    g_api.id3 = &g_id3;
    g_api.codec_get_buffer = cb_codec_get_buffer;
    g_api.pcmbuf_insert = cb_pcmbuf_insert;
    g_api.configure = cb_configure;
    g_api.get_command = cb_get_command;
    g_api.loop_track = cb_loop_track;
    g_api.set_elapsed = cb_set_elapsed;
    g_api.read_filebuf = cb_read_filebuf;
    g_api.request_buffer = cb_request_buffer;
    g_api.advance_buffer = cb_advance_buffer;
    g_api.seek_buffer = cb_seek_buffer;
    g_api.seek_complete = cb_seek_complete;
    g_api.set_offset = cb_set_offset;
    g_api.strip_filesize = cb_strip_filesize;
    g_api.yield = cb_yield;
    g_api.memcpy = memcpy;
    g_api.memset = memset;
    g_api.memmove = memmove;
    g_api.memcmp = memcmp;
    g_api.strlen = strlen;
    g_api.strcpy = strcpy;
    g_api.strcat = strcat;
    g_api.strcmp = strcmp;
    g_api.qsort = qsort;

    struct dsp_config *dsp = dsp_get_config(CODEC_IDX_AUDIO);
    dsp_configure(dsp, DSP_RESET, 0);
    dsp_configure(dsp, DSP_SET_OUT_FREQUENCY, 48000);

    enum codec_status st = CODEC_ERROR;
    if (req->kind == RB_CODEC_AAC) {
        st = aac_codec_main(CODEC_LOAD);
        if (st == CODEC_OK) {
            st = aac_codec_run();
        }
    } else if (req->kind == RB_CODEC_MPA) {
        st = mpa_codec_main(CODEC_LOAD);
        if (st == CODEC_OK) {
            st = mpa_codec_run();
        }
    }

    return (int)st;
}

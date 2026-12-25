#include "rb_host.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    FILE *fp;
} file_io_t;

typedef struct {
    FILE *ref;
    size_t frames_out;
    size_t frames_cmp;
    size_t max_frames;
    int max_err;
    size_t exact_matches;
} cmp_ctx_t;

static size_t stdio_read_at(void *ctx, uint64_t offset, void *dst, size_t len) {
    file_io_t *io = (file_io_t *)ctx;
    if (fseeko(io->fp, (off_t)offset, SEEK_SET) != 0) {
        return 0;
    }
    return fread(dst, 1, len, io->fp);
}

static bool cmp_pcm_out(void *ctx, const int16_t *stereo_s16, int frames) {
    cmp_ctx_t *c = (cmp_ctx_t *)ctx;
    for (int i = 0; i < frames; i++) {
        if (c->max_frames && c->frames_out >= c->max_frames) {
            return false;
        }
        c->frames_out++;
        if (c->ref) {
            int16_t ref_pair[2];
            if (fread(ref_pair, sizeof(int16_t), 2, c->ref) == 2) {
                int dl = abs((int)stereo_s16[i * 2] - (int)ref_pair[0]);
                int dr = abs((int)stereo_s16[i * 2 + 1] - (int)ref_pair[1]);
                int d = dl > dr ? dl : dr;
                if (d > c->max_err) {
                    c->max_err = d;
                }
                if (d == 0) {
                    c->exact_matches++;
                }
                c->frames_cmp++;
            }
        }
    }
    return true;
}

static int run_check(const char *label, rb_codec_kind_t kind, const char *in_path,
                     const char *ref_path, int lead_trim, int tail_trim, size_t max_frames) {
    FILE *in = fopen(in_path, "rb");
    if (!in) {
        fprintf(stderr, "FAIL %s: cannot open %s\n", label, in_path);
        return 1;
    }
    fseeko(in, 0, SEEK_END);
    uint64_t fsz = (uint64_t)ftello(in);
    fseeko(in, 0, SEEK_SET);

    FILE *ref = ref_path ? fopen(ref_path, "rb") : NULL;
    file_io_t io = { .fp = in };
    cmp_ctx_t cmp = { .ref = ref, .max_frames = max_frames };

    rb_play_request_t req;
    memset(&req, 0, sizeof(req));
    req.kind = kind;
    req.filesize = fsz;
    req.frequency = 44100;
    req.lead_trim = lead_trim;
    req.tail_trim = tail_trim;
    req.bitrate = 192;
    req.layer = 2;
    req.io_ctx = &io;
    req.read_at = stdio_read_at;
    req.cb_ctx = &cmp;
    req.pcm_out = cmp_pcm_out;

    int st = rb_host_play(&req);
    fclose(in);
    if (ref) {
        fclose(ref);
    }

    printf("%-6s status=%d frames=%zu compared=%zu exact=%zu max_err=%d rate=%u\n",
           label, st, cmp.frames_out, cmp.frames_cmp, cmp.exact_matches, cmp.max_err,
           rb_host_last_sample_rate());

    if (cmp.frames_out == 0) {
        return 1;
    }
    if (ref_path && (cmp.frames_cmp == 0 || cmp.max_err > 1)) {
        return 1;
    }
    return 0;
}

int main(void) {
    int fail = 0;
    fail |= run_check("aac", RB_CODEC_AAC,
                      "../out/006f/input.m4a", "../out/007de-ref/aac.raw",
                      2112, 1000, 144000);
    fail |= run_check("cbr", RB_CODEC_MPA,
                      "../out/007de/input.mp3", NULL,
                      -1, -1, 0);
    fail |= run_check("vbr", RB_CODEC_MPA,
                      "../out/007de/vbr.mp3", NULL,
                      -1, -1, 0);
    return fail ? 1 : 0;
}

#ifndef RB_HOST_H
#define RB_HOST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    RB_CODEC_NONE = 0,
    RB_CODEC_AAC  = 1,
    RB_CODEC_MPA  = 2,
} rb_codec_kind_t;

enum {
    RB_CMD_HALT      = -1,
    RB_CMD_NULL      = 0,
    RB_CMD_SEEK_TIME = 1,
};

typedef size_t (*rb_read_at_fn)(void *ctx, uint64_t offset, void *dst, size_t len);
typedef bool (*rb_pcm_out_fn)(void *ctx, const int16_t *stereo_s16, int frames);
typedef long (*rb_cmd_fn)(void *ctx, intptr_t *param);
typedef void (*rb_elapsed_fn)(void *ctx, unsigned long elapsed_ms);

typedef struct {
    rb_codec_kind_t kind;
    uint64_t filesize;
    unsigned long frequency;
    int lead_trim;
    int tail_trim;
    unsigned int bitrate;
    int layer;
    size_t first_frame_offset;
    uint32_t length_ms;

    void *io_ctx;
    rb_read_at_fn read_at;

    void *cb_ctx;
    rb_pcm_out_fn pcm_out;
    rb_cmd_fn get_cmd;
    rb_elapsed_fn on_elapsed;
} rb_play_request_t;

void rb_host_init(void);
int rb_host_play(const rb_play_request_t *req);
unsigned int rb_host_last_sample_rate(void);

#endif

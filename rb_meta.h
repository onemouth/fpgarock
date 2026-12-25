#ifndef RB_META_H
#define RB_META_H

#include "ff.h"
#include "rb_host.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    char title[128];
    char artist[128];
    char album[128];
    uint32_t length_ms;
    uint32_t frequency;
    uint32_t bitrate_kbps;
    int layer;
    uint32_t first_frame_offset;
    int lead_trim;
    int tail_trim;

    bool has_cover;
    uint64_t cover_offset;
    uint32_t cover_size;
} rb_meta_t;

void rb_meta_parse(FIL *fil, rb_codec_kind_t kind, const char *fallback_name, rb_meta_t *out);

#endif

#ifndef RB_COVER_H
#define RB_COVER_H

#include "ff.h"

#include <stdbool.h>
#include <stdint.h>

#define RB_COVER_MAX_DIM 104

typedef struct {
    bool valid;
    int w;
    int h;
    uint16_t pixels[RB_COVER_MAX_DIM * RB_COVER_MAX_DIM];
} rb_cover_t;

bool rb_cover_load(FIL *fil, uint64_t offset, uint32_t size, int max_dim, rb_cover_t *out);

#endif

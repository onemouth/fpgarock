#include "rb_cover.h"

#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_THREAD_LOCALS
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#include "third_party/stb_image.h"

#define COVER_MAX_FILE_BYTES (768u * 1024u)

static uint8_t g_cover_raw[COVER_MAX_FILE_BYTES] __attribute__((aligned(64)));

static inline uint16_t rgb_to_565(int r, int g, int b) {
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | ((b & 0xF8) >> 3));
}

bool rb_cover_load(FIL *fil, uint64_t offset, uint32_t size, int max_dim, rb_cover_t *out) {
    out->valid = false;
    out->w = 0;
    out->h = 0;

    if (size < 64 || size > COVER_MAX_FILE_BYTES) return false;
    if (max_dim <= 0 || max_dim > RB_COVER_MAX_DIM) max_dim = RB_COVER_MAX_DIM;

    if (f_lseek(fil, (FSIZE_t)offset) != FR_OK) return false;
    UINT br = 0;
    if (f_read(fil, g_cover_raw, (UINT)size, &br) != FR_OK || br != size) return false;
    f_lseek(fil, 0);

    int iw = 0, ih = 0, comp = 0;
    unsigned char *rgb = stbi_load_from_memory(g_cover_raw, (int)size, &iw, &ih, &comp, 3);
    if (!rgb || iw <= 0 || ih <= 0) {
        if (rgb) stbi_image_free(rgb);
        return false;
    }

    int dw, dh;
    if (iw >= ih) {
        dw = max_dim;
        dh = (ih * max_dim + iw / 2) / iw;
        if (dh < 1) dh = 1;
    } else {
        dh = max_dim;
        dw = (iw * max_dim + ih / 2) / ih;
        if (dw < 1) dw = 1;
    }

    /* Area-averaged box downscale for crisp album art without aliasing */
    for (int y = 0; y < dh; y++) {
        int y0 = (y * ih) / dh;
        int y1 = ((y + 1) * ih) / dh;
        if (y1 <= y0) y1 = y0 + 1;
        if (y1 > ih) y1 = ih;
        for (int x = 0; x < dw; x++) {
            int x0 = (x * iw) / dw;
            int x1 = ((x + 1) * iw) / dw;
            if (x1 <= x0) x1 = x0 + 1;
            if (x1 > iw) x1 = iw;
            uint32_t sr = 0, sg = 0, sb = 0, cnt = 0;
            for (int sy = y0; sy < y1; sy++) {
                const unsigned char *row = rgb + (size_t)sy * (size_t)iw * 3u;
                for (int sx = x0; sx < x1; sx++) {
                    sr += row[sx * 3 + 0];
                    sg += row[sx * 3 + 1];
                    sb += row[sx * 3 + 2];
                    cnt++;
                }
            }
            out->pixels[y * dw + x] = rgb_to_565((int)(sr / cnt), (int)(sg / cnt), (int)(sb / cnt));
        }
    }

    stbi_image_free(rgb);
    out->w = dw;
    out->h = dh;
    out->valid = true;
    return true;
}

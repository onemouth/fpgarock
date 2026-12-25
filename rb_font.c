#include "rb_font.h"

#include <stddef.h>

extern const uint32_t rb_unifont_count;
extern const uint16_t rb_unifont_cp[];
extern const uint32_t rb_unifont_off[];
extern const uint8_t  rb_unifont_bits[];

static uint32_t decode_utf8(const char **ps) {
    const unsigned char *s = (const unsigned char *)*ps;
    unsigned char c = *s;
    if (!c) return 0;
    if (c < 0x80) {
        *ps = (const char *)(s + 1);
        return c;
    }
    if ((c & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) {
        *ps = (const char *)(s + 2);
        return ((uint32_t)(c & 0x1F) << 6) | (uint32_t)(s[1] & 0x3F);
    }
    if ((c & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        *ps = (const char *)(s + 3);
        return ((uint32_t)(c & 0x0F) << 12) | ((uint32_t)(s[1] & 0x3F) << 6) | (uint32_t)(s[2] & 0x3F);
    }
    if ((c & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 &&
        (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
        *ps = (const char *)(s + 4);
        return ((uint32_t)(c & 0x07) << 18) | ((uint32_t)(s[1] & 0x3F) << 12) |
               ((uint32_t)(s[2] & 0x3F) << 6) | (uint32_t)(s[3] & 0x3F);
    }
    *ps = (const char *)(s + 1);
    return '?';
}

static int find_glyph(uint32_t cp) {
    if (cp > 0xFFFFu) return -1;
    uint32_t lo = 0, hi = rb_unifont_count;
    while (lo < hi) {
        uint32_t mid = lo + ((hi - lo) >> 1);
        uint16_t v = rb_unifont_cp[mid];
        if (v < (uint16_t)cp) lo = mid + 1;
        else if (v > (uint16_t)cp) hi = mid;
        else return (int)mid;
    }
    return -1;
}

static int draw_glyph(uint16_t *fb, int fb_w, int fb_h, int x, int y, uint32_t cp, uint16_t fg) {
    int idx = find_glyph(cp);
    if (idx < 0) idx = find_glyph('?');
    if (idx < 0) return 8;
    uint32_t entry = rb_unifont_off[idx];
    int w = (entry & 0x80000000u) ? 16 : 8;
    const uint8_t *bits = rb_unifont_bits + (entry & 0x7FFFFFFFu);
    int bpr = (w == 16) ? 2 : 1;

    for (int r = 0; r < 16; r++) {
        int py = y + r;
        if (py < 0 || py >= fb_h) continue;
        uint16_t row = (bpr == 2) ? (uint16_t)((bits[r * 2] << 8) | bits[r * 2 + 1])
                                  : (uint16_t)(bits[r] << 8);
        uint16_t *dst = fb + py * fb_w;
        for (int c = 0; c < w; c++) {
            int px = x + c;
            if (px < 0 || px >= fb_w) continue;
            if (row & (0x8000u >> c)) {
                dst[px] = fg;
            }
        }
    }
    return w;
}

int rb_font_measure_utf8(const char *utf8) {
    if (!utf8) return 0;
    int px = 0;
    const char *p = utf8;
    while (*p) {
        uint32_t cp = decode_utf8(&p);
        int idx = find_glyph(cp);
        if (idx >= 0 && (rb_unifont_off[idx] & 0x80000000u)) px += 16;
        else px += 8;
    }
    return px;
}

int rb_font_draw_utf8(uint16_t *fb, int fb_w, int fb_h,
                      int x, int y, const char *utf8,
                      uint16_t fg, int max_px, int ellipsis) {
    if (!utf8) return 0;
    int total = (max_px > 0 && ellipsis) ? rb_font_measure_utf8(utf8) : 0;
    int limit = max_px;
    int use_ell = 0;
    if (max_px > 0 && ellipsis && total > max_px && max_px >= 24) {
        limit = max_px - 20;
        use_ell = 1;
    }
    int cur = 0;
    const char *p = utf8;
    while (*p) {
        const char *prev = p;
        uint32_t cp = decode_utf8(&p);
        int idx = find_glyph(cp);
        int gw = (idx >= 0 && (rb_unifont_off[idx] & 0x80000000u)) ? 16 : 8;
        if (limit > 0 && cur + gw > limit) {
            (void)prev;
            if (use_ell) {
                cur += draw_glyph(fb, fb_w, fb_h, x + cur, y, '.', fg);
                cur += draw_glyph(fb, fb_w, fb_h, x + cur, y, '.', fg);
                cur += draw_glyph(fb, fb_w, fb_h, x + cur, y, '.', fg);
            }
            break;
        }
        cur += draw_glyph(fb, fb_w, fb_h, x + cur, y, cp, fg);
    }
    return cur;
}

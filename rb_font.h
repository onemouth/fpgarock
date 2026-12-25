#ifndef RB_FONT_H
#define RB_FONT_H

#include <stdint.h>

/* Draw UTF-8 string using 16px GNU Unifont (ASCII + Latin + CJK).
 * Clips horizontally to max_px pixels (with "..." if truncated when ellipsis != 0).
 * Returns pixel width drawn. */
int rb_font_draw_utf8(uint16_t *fb, int fb_w, int fb_h,
                      int x, int y, const char *utf8,
                      uint16_t fg, int max_px, int ellipsis);

/* Measure pixel width of UTF-8 string in 16px Unifont. */
int rb_font_measure_utf8(const char *utf8);

#endif

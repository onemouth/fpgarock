#ifndef RB_LRC_H
#define RB_LRC_H

#include <stdbool.h>
#include <stdint.h>

#define RB_LRC_MAX_LINES 512
#define RB_LRC_LINE_LEN  128

typedef struct {
    int32_t time_ms;
    char text[RB_LRC_LINE_LEN];
} rb_lrc_line_t;

typedef struct {
    bool loaded;
    int count;
    int32_t offset_ms;
    rb_lrc_line_t lines[RB_LRC_MAX_LINES];
} rb_lrc_t;

/* Loads "<track_path_without_ext>.lrc" from FatFs if present. */
bool rb_lrc_load_for_track(const char *track_path, rb_lrc_t *out);

/* Returns index of active lyric line for `elapsed_ms`, or -1 if before first line. */
int rb_lrc_find_line(const rb_lrc_t *lrc, int32_t elapsed_ms);

#endif

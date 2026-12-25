#ifndef RB_STATE_H
#define RB_STATE_H

#include <stdbool.h>
#include <stdint.h>

#define RB_STATE_MAGIC   0x52424F53u /* RBOS */
#define RB_STATE_VERSION 1u

typedef struct {
    uint32_t magic;
    uint32_t version;
    int32_t  volume_db;       /* -40 .. 0 dB (0 = 100%) */
    uint32_t wps_mode;        /* 0 = Cover+WPS, 1 = Lyrics, 2 = Telemetry HUD */
    uint32_t resume_ms;
    char     last_dir[384];
    char     last_track[384];
    uint32_t crc32;
} rb_saved_state_t;

void rb_state_default(rb_saved_state_t *st);
bool rb_state_load(rb_saved_state_t *st);
bool rb_state_save(const rb_saved_state_t *st);

#endif

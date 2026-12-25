#include "rb_state.h"

#include <stdio.h>
#include <string.h>

#ifdef OF_PC
#define SAVE_PATH "build/pocketrock_0.sav"
#else
#define SAVE_PATH "pocketrock_0.sav"
#endif

static uint32_t calc_crc32(const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= p[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)-(int32_t)(crc & 1u));
        }
    }
    return ~crc;
}

void rb_state_default(rb_saved_state_t *st) {
    memset(st, 0, sizeof(*st));
    st->magic = RB_STATE_MAGIC;
    st->version = RB_STATE_VERSION;
    st->volume_db = 0;
    st->wps_mode = 0;
    st->resume_ms = 0;
    strcpy(st->last_dir, "/Music");
}

bool rb_state_load(rb_saved_state_t *st) {
    rb_state_default(st);
    FILE *fp = fopen(SAVE_PATH, "rb");
    if (!fp) return false;
    rb_saved_state_t tmp;
    size_t got = fread(&tmp, 1, sizeof(tmp), fp);
    fclose(fp);
    if (got != sizeof(tmp)) return false;
    if (tmp.magic != RB_STATE_MAGIC || tmp.version != RB_STATE_VERSION) return false;
    uint32_t expect = calc_crc32(&tmp, sizeof(tmp) - sizeof(tmp.crc32));
    if (tmp.crc32 != expect) return false;
    if (tmp.volume_db < -40) tmp.volume_db = -40;
    if (tmp.volume_db > 0)   tmp.volume_db = 0;
    if (tmp.wps_mode > 2)    tmp.wps_mode = 0;
    tmp.last_dir[sizeof(tmp.last_dir) - 1] = '\0';
    tmp.last_track[sizeof(tmp.last_track) - 1] = '\0';
    *st = tmp;
    return true;
}

bool rb_state_save(const rb_saved_state_t *st) {
    rb_saved_state_t tmp = *st;
    tmp.magic = RB_STATE_MAGIC;
    tmp.version = RB_STATE_VERSION;
    tmp.crc32 = calc_crc32(&tmp, sizeof(tmp) - sizeof(tmp.crc32));
    FILE *fp = fopen(SAVE_PATH, "wb");
    if (!fp) return false;
    size_t put = fwrite(&tmp, 1, sizeof(tmp), fp);
    fclose(fp);
    return put == sizeof(tmp);
}

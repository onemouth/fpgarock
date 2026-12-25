#include "ff.h"
#include "diskio.h"
#include "of.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SECTOR_SIZE     512u
#define CACHE_BYTES     (64u * 1024u)

static uint8_t g_sec_cache[CACHE_BYTES] __attribute__((aligned(64)));
static uint64_t g_cache_off = 0;
static size_t g_cache_len = 0;
static uint64_t g_img_size = 0;
static bool g_ready = false;
static FILE *g_fp = NULL;

int diskio_img_open(const char *pc_path) {
    g_cache_off = 0;
    g_cache_len = 0;
    g_ready = false;
    if (g_fp) {
        fclose(g_fp);
        g_fp = NULL;
    }
#ifdef OF_PC
    if (!pc_path || !pc_path[0]) {
        pc_path = getenv("POCKET_IMG");
    }
    if (!pc_path || !pc_path[0]) {
        pc_path = "../out/music-various-007dea/music.img";
    }
    g_fp = fopen(pc_path, "rb");
#else
    (void)pc_path;
    g_fp = fopen("music.img", "rb");
    if (!g_fp) {
        g_fp = fopen("slot:4", "rb");
    }
#endif
    if (!g_fp) {
        return -1;
    }
    if (fseeko(g_fp, 0, SEEK_END) != 0) {
        fclose(g_fp);
        g_fp = NULL;
        return -1;
    }
    off_t end = ftello(g_fp);
    if (end < (off_t)SECTOR_SIZE) {
        fclose(g_fp);
        g_fp = NULL;
        return -1;
    }
    g_img_size = (uint64_t)end;
    fseeko(g_fp, 0, SEEK_SET);
    g_ready = true;
    return 0;
}

uint64_t diskio_img_size(void) {
    return g_img_size;
}

static size_t raw_read(uint64_t off, void *dst, size_t len) {
    if (!g_fp || off >= g_img_size) {
        return 0;
    }
    if (off + len > g_img_size) {
        len = (size_t)(g_img_size - off);
    }
    if (fseeko(g_fp, (off_t)off, SEEK_SET) != 0) {
        return 0;
    }
    return fread(dst, 1, len, g_fp);
}

DSTATUS disk_status(BYTE pdrv) {
    if (pdrv != 0) return STA_NOINIT;
    return g_ready ? 0 : STA_NOINIT;
}

DSTATUS disk_initialize(BYTE pdrv) {
    if (pdrv != 0) return STA_NOINIT;
    return g_ready ? 0 : STA_NOINIT;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count) {
    if (pdrv != 0 || !g_ready) return RES_NOTRDY;
    uint64_t off = (uint64_t)sector * SECTOR_SIZE;
    size_t need = (size_t)count * SECTOR_SIZE;
    if (off + need > g_img_size) return RES_PARERR;

    /* Fast path: large read directly into caller buffer */
    if (need >= CACHE_BYTES) {
        size_t got = raw_read(off, buff, need);
        return got == need ? RES_OK : RES_ERROR;
    }

    /* Small read: serve from 64 KiB aligned cache */
    if (g_cache_len > 0 && off >= g_cache_off &&
        (off - g_cache_off) + need <= g_cache_len) {
        memcpy(buff, g_sec_cache + (off - g_cache_off), need);
        return RES_OK;
    }

    uint64_t base = off & ~(uint64_t)(CACHE_BYTES - 1u);
    if (off + need > base + CACHE_BYTES) {
        base = off;
    }
    size_t to_read = CACHE_BYTES;
    if (base + to_read > g_img_size) {
        to_read = (size_t)(g_img_size - base);
    }
    size_t got = raw_read(base, g_sec_cache, to_read);
    g_cache_off = base;
    g_cache_len = got;
    if (off < g_cache_off || (off - g_cache_off) + need > g_cache_len) {
        return RES_ERROR;
    }
    memcpy(buff, g_sec_cache + (off - g_cache_off), need);
    return RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff) {
    if (pdrv != 0 || !g_ready) return RES_NOTRDY;
    switch (cmd) {
        case CTRL_SYNC:
            return RES_OK;
        case GET_SECTOR_COUNT:
            *(LBA_t *)buff = (LBA_t)(g_img_size / SECTOR_SIZE);
            return RES_OK;
        case GET_SECTOR_SIZE:
            *(WORD *)buff = SECTOR_SIZE;
            return RES_OK;
        case GET_BLOCK_SIZE:
            *(DWORD *)buff = 1;
            return RES_OK;
        default:
            return RES_PARERR;
    }
}

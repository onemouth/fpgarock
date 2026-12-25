#ifndef RB_SHIM_LOAD_CODE_H
#define RB_SHIM_LOAD_CODE_H
#include "rbcodecconfig.h"

struct lc_header {
    uint32_t magic;
    unsigned short target_id;
    unsigned short api_version;
    unsigned char *load_addr;
    unsigned char *end_addr;
};
#endif

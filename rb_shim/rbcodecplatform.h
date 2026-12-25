#ifndef RBCODECPLATFORM_H_INCLUDED
#define RBCODECPLATFORM_H_INCLUDED

#include <assert.h>
#include <ctype.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#ifndef swap16
#define swap16(x) __builtin_bswap16((uint16_t)(x))
#endif
#ifndef swap32
#define swap32(x) __builtin_bswap32((uint32_t)(x))
#endif

#ifndef betoh16
#define betoh16(x) swap16(x)
#endif
#ifndef betoh32
#define betoh32(x) swap32(x)
#endif
#ifndef htobe16
#define htobe16(x) swap16(x)
#endif
#ifndef htobe32
#define htobe32(x) swap32(x)
#endif
#ifndef letoh16
#define letoh16(x) ((uint16_t)(x))
#endif
#ifndef letoh32
#define letoh32(x) ((uint32_t)(x))
#endif
#ifndef htole16
#define htole16(x) ((uint16_t)(x))
#endif
#ifndef htole32
#define htole32(x) ((uint32_t)(x))
#endif

#ifndef ROCKBOX_LITTLE_ENDIAN
#define ROCKBOX_LITTLE_ENDIAN 1
#endif

#define ICODE_ATTR
#define ICONST_ATTR
#define IDATA_ATTR
#define IBSS_ATTR
#define INIT_ATTR
#define INITDATA_ATTR
#define MEM_ALIGN_ATTR __attribute__((aligned(16)))
#define MEM_ALIGN_UP(n) (((size_t)(n) + 15u) & ~(size_t)15u)
#define DATA_ATTR

#ifndef DEBUGF
#define DEBUGF(...)
#endif
#ifndef LDEBUGF
#define LDEBUGF(...)
#endif
#ifndef LOGF
#define LOGF(...) do {} while (0)
#endif
#ifndef panicf
#define panicf(...) do {} while (0)
#endif

#define UNUSED_ATTR __attribute__((unused))

#ifndef MIN
#define MIN(a, b) (((a) < (b)) ? (a) : (b))
#endif
#ifndef MAX
#define MAX(a, b) (((a) > (b)) ? (a) : (b))
#endif
#ifndef ARRAYLEN
#define ARRAYLEN(x) (sizeof(x) / sizeof((x)[0]))
#endif

static inline void yield(void) {}
static inline void commit_discard_idcache(void) {}

#endif

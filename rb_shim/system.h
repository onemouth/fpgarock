#ifndef SYSTEM_H_INCLUDED
#define SYSTEM_H_INCLUDED
#include "rbcodecconfig.h"
#include "rbcodecplatform.h"

#ifndef LIKELY
#define LIKELY(x)   __builtin_expect(!!(x), 1)
#endif
#ifndef UNLIKELY
#define UNLIKELY(x) __builtin_expect(!!(x), 0)
#endif

#ifndef NO_INLINE
#define NO_INLINE __attribute__((noinline))
#endif

#ifndef FORCE_INLINE
#define FORCE_INLINE __attribute__((always_inline)) inline
#endif

#ifndef BIT_N
#define BIT_N(n) (1U << (n))
#endif

#ifndef MASK_N
#define MASK_N(type, count, shift) \
    ((type)((((type)1 << (count)) - 1) << (shift)))
#endif

static inline int find_first_set_bit(uint32_t value) {
    if (!value) return 32;
    return __builtin_ctz(value);
}

#endif

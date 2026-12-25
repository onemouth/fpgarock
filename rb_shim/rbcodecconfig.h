#ifndef RBCODECCONFIG_H_INCLUDED
#define RBCODECCONFIG_H_INCLUDED

#define CONFIG_PLATFORM    PLATFORM_HOSTED
#define PLATFORM_NATIVE    0x0001
#define PLATFORM_HOSTED    0x0002

#define TARGET_ID          197
#define NUM_CORES          1
#define HAVE_ALBUMART

#define DSP_OUT_MIN_HZ     48000
#define DSP_OUT_DEFAULT_HZ 48000
#define DSP_OUT_MAX_HZ     48000

#define ROCKBOX_LITTLE_ENDIAN 1
#define CODEC_SIZE         (1024 * 1024)
#define MAX_PATH           260

#ifndef __ASSEMBLER__
#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <unistd.h>
#endif

#endif

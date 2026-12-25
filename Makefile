# PocketRock — Analogue Pocket music player on openfpgaOS SDK (stock os25, zero FPGA modifications)

ROCKBOX_DIR ?= deps/rockbox
SDK_ROOT    ?= deps/openfpgaSDK
SDK_DIR     := $(SDK_ROOT)/src/sdk
MUSL_DIR    := $(SDK_DIR)/musl
FATFS_DIR   := third_party/fatfs

RB_INC := \
	-Irb_shim \
	-I$(ROCKBOX_DIR)/lib/rbcodec \
	-I$(ROCKBOX_DIR)/lib/rbcodec/codecs \
	-I$(ROCKBOX_DIR)/lib/rbcodec/codecs/lib \
	-I$(ROCKBOX_DIR)/lib/rbcodec/codecs/libfaad \
	-I$(ROCKBOX_DIR)/lib/rbcodec/dsp \
	-I$(ROCKBOX_DIR)/lib/rbcodec/metadata \
	-I$(ROCKBOX_DIR)/lib/fixedpoint \
	-I$(ROCKBOX_DIR)/apps \
	-I$(ROCKBOX_DIR)/firmware/include \
	-I$(ROCKBOX_DIR)/firmware/export

FAAD_SRCS := $(addprefix $(ROCKBOX_DIR)/lib/rbcodec/codecs/libfaad/, \
	bits.c common.c decoder.c drc.c error.c filtbank.c huffman.c is.c \
	mp4.c ms.c pns.c ps_dec.c ps_syntax.c pulse.c sbr_dct.c sbr_dec.c \
	sbr_e_nf.c sbr_fbt.c sbr_hfadj.c sbr_hfgen.c sbr_huff.c sbr_qmf.c \
	sbr_syntax.c sbr_tf_grid.c specrec.c syntax.c tns.c)

M4A_SRCS := $(addprefix $(ROCKBOX_DIR)/lib/rbcodec/codecs/libm4a/, \
	m4a.c demux.c)

MAD_SRCS := $(addprefix $(ROCKBOX_DIR)/lib/rbcodec/codecs/libmad/, \
	bit.c frame.c huffman.c layer12.c layer3.c stream.c synth.c)

ASF_SRCS := $(ROCKBOX_DIR)/lib/rbcodec/codecs/libasf/asf.c

CODECLIB_SRCS := $(addprefix $(ROCKBOX_DIR)/lib/rbcodec/codecs/lib/, \
	ffmpeg_bitstream.c fft-ffmpeg.c mdct.c mdct_lookup.c)

DSP_SRCS := \
	$(ROCKBOX_DIR)/lib/fixedpoint/fixedpoint.c \
	$(addprefix $(ROCKBOX_DIR)/lib/rbcodec/dsp/, \
		dsp_core.c dsp_misc.c dsp_sample_io.c \
		dsp_sample_input.c dsp_sample_output.c resample.c pga.c)

FATFS_SRCS := $(FATFS_DIR)/ff.c $(FATFS_DIR)/ffunicode.c
UNIFONT_C  := build/unifont_data.c

UI_SRCS := rb_font.c rb_meta.c rb_cover.c rb_lrc.c rb_state.c

AAC_SRC := $(ROCKBOX_DIR)/lib/rbcodec/codecs/aac.c
MPA_SRC := $(ROCKBOX_DIR)/lib/rbcodec/codecs/mpa.c

AAC_DEFS := -DCODEC -D__header=aac_codec_header -Dcodec_start=aac_codec_start -Dcodec_main=aac_codec_main -Dcodec_run=aac_codec_run
MPA_DEFS := -DCODEC -D__header=mpa_codec_header -Dcodec_start=mpa_codec_start -Dcodec_main=mpa_codec_main -Dcodec_run=mpa_codec_run

# ── Host verification & PC SDL2 player ───────────────────────────────
HOST_CC     := cc
HOST_CFLAGS := -O2 -DICONST_ATTR= -Wno-unused-parameter -Wno-sign-compare -Wno-pointer-sign -Wno-absolute-value $(RB_INC)
HOST_OBJ    := build/host
SDL_CFLAGS  := $(shell sdl2-config --cflags 2>/dev/null)
SDL_LIBS    := $(shell sdl2-config --libs 2>/dev/null)

host_obj = $(HOST_OBJ)/$(subst ../,__up__/,$(basename $(1))).o

HOST_CODEC_OBJS := \
	$(foreach s,$(FAAD_SRCS) $(M4A_SRCS) $(MAD_SRCS) $(ASF_SRCS) $(CODECLIB_SRCS),$(call host_obj,$(s))) \
	$(HOST_OBJ)/aac_codec.o $(HOST_OBJ)/mpa_codec.o
HOST_DSP_OBJS   := $(foreach s,$(DSP_SRCS),$(call host_obj,$(s)))
HOST_FATFS_OBJS := $(foreach s,$(FATFS_SRCS),$(call host_obj,$(s)))
HOST_UI_OBJS    := $(foreach s,$(UI_SRCS),$(HOST_OBJ)/$(basename $(s))_pc.o) $(HOST_OBJ)/unifont_pc.o

# ── Pocket RV32IMAFC build (openfpgaOS SDK) ──────────────────────────
CROSS      := $(shell which riscv64-unknown-elf-gcc >/dev/null 2>&1 && echo riscv64-unknown-elf- || echo riscv64-elf-)
RV_CC      := $(CROSS)gcc
RV_SIZE    := $(CROSS)size
RV_ARCH    := -march=rv32imafc -mabi=ilp32f
RV_INC     := -nostdinc -I$(SDK_DIR)/include -isystem $(MUSL_DIR)/include
RV_BASE    := $(RV_ARCH) -O2 -ffunction-sections -fdata-sections -falign-functions=64 -falign-loops=8 -fno-tree-loop-distribute-patterns $(RV_INC)
RV_RBFLAGS := $(RV_BASE) -DICONST_ATTR= -Wno-unused-parameter -Wno-sign-compare -Wno-pointer-sign $(RB_INC)
RV_LDFLAGS := $(RV_ARCH) -nostdlib -static -T $(SDK_DIR)/app.ld -L$(MUSL_DIR)/lib -Wl,--gc-sections -Wl,--no-warn-rwx-segments
RV_CRT     := $(MUSL_DIR)/lib/crt1.o $(MUSL_DIR)/lib/crti.o $(MUSL_DIR)/lib/crtn.o
RV_LIBS    := -Wl,--start-group -lc -lm -lgcc -Wl,--end-group
RV_OBJ     := build/rv32

rv_obj = $(RV_OBJ)/$(subst ../,__up__/,$(basename $(1))).o

RV_CODEC_OBJS := \
	$(foreach s,$(FAAD_SRCS) $(M4A_SRCS) $(MAD_SRCS) $(ASF_SRCS) $(CODECLIB_SRCS),$(call rv_obj,$(s))) \
	$(RV_OBJ)/aac_codec.o $(RV_OBJ)/mpa_codec.o
RV_DSP_OBJS   := $(foreach s,$(DSP_SRCS),$(call rv_obj,$(s)))
RV_FATFS_OBJS := $(foreach s,$(FATFS_SRCS),$(call rv_obj,$(s)))
RV_UI_OBJS    := $(foreach s,$(UI_SRCS),$(RV_OBJ)/$(basename $(s)).o) $(RV_OBJ)/unifont.o
RV_APP_OBJS   := $(RV_OBJ)/of_init.o $(RV_OBJ)/rb_host.o $(RV_OBJ)/diskio_img.o $(RV_OBJ)/main.o $(RV_UI_OBJS)

.PHONY: all verify app_pc build package clean

all: verify build

# ── Generated CJK Unifont from upstream rockbox/fonts/16-GNU-Unifont.bdf ──
$(UNIFONT_C): $(ROCKBOX_DIR)/fonts/16-GNU-Unifont.bdf gen_font.py
	python3 gen_font.py $< $@

# ── Host verify ──────────────────────────────────────────────────────
verify: build/rb_verify
	./build/rb_verify

build/rb_verify: $(HOST_OBJ)/rb_host.o $(HOST_OBJ)/rb_verify.o $(HOST_CODEC_OBJS) $(HOST_DSP_OBJS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -O2 -o $@ $^ -lm

# ── Mac SDL2 interactive player ──────────────────────────────────────
app_pc: build/app_pc

build/app_pc: $(HOST_OBJ)/main_pc.o $(HOST_OBJ)/diskio_pc.o $(HOST_OBJ)/of_sdl2_pc.o \
              $(HOST_OBJ)/rb_host.o $(HOST_UI_OBJS) $(HOST_FATFS_OBJS) $(HOST_CODEC_OBJS) $(HOST_DSP_OBJS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -O2 -o $@ $^ $(SDL_LIBS) -lm

$(HOST_OBJ)/main_pc.o: main.c rb_host.h rb_font.h rb_meta.h rb_cover.h rb_lrc.h rb_state.h font8x8.h
	@mkdir -p $(dir $@)
	$(HOST_CC) -DOF_PC -O2 -Wall -Wextra -I$(SDK_DIR)/include -I$(FATFS_DIR) -c -o $@ $<

$(HOST_OBJ)/diskio_pc.o: diskio_img.c
	@mkdir -p $(dir $@)
	$(HOST_CC) -DOF_PC -O2 -Wall -Wextra -I$(SDK_DIR)/include -I$(FATFS_DIR) -c -o $@ $<

$(HOST_OBJ)/of_sdl2_pc.o: $(SDK_DIR)/pc/of_sdl2.c
	@mkdir -p $(dir $@)
	$(HOST_CC) -DOF_PC -O2 -I$(SDK_DIR)/include -I/opt/homebrew/include $(SDL_CFLAGS) -c -o $@ $<

$(HOST_OBJ)/unifont_pc.o: $(UNIFONT_C)
	@mkdir -p $(dir $@)
	$(HOST_CC) -O2 -c -o $@ $<

define HOST_UI_RULE
$(HOST_OBJ)/$(basename $(1))_pc.o: $(1)
	@mkdir -p $$(dir $$@)
	$$(HOST_CC) -DOF_PC -O2 -Wall -Wextra -Wno-unused-function -I$$(SDK_DIR)/include -I$$(FATFS_DIR) -c -o $$@ $$<
endef
$(foreach s,$(UI_SRCS),$(eval $(call HOST_UI_RULE,$(s))))

$(HOST_OBJ)/aac_codec.o: $(AAC_SRC)
	@mkdir -p $(dir $@)
	$(HOST_CC) $(HOST_CFLAGS) $(AAC_DEFS) -c -o $@ $<

$(HOST_OBJ)/mpa_codec.o: $(MPA_SRC)
	@mkdir -p $(dir $@)
	$(HOST_CC) $(HOST_CFLAGS) $(MPA_DEFS) -c -o $@ $<

$(HOST_OBJ)/rb_host.o: rb_host.c rb_host.h
	@mkdir -p $(dir $@)
	$(HOST_CC) $(HOST_CFLAGS) -Wall -Wextra -c -o $@ $<

$(HOST_OBJ)/rb_verify.o: rb_verify.c rb_host.h
	@mkdir -p $(dir $@)
	$(HOST_CC) $(HOST_CFLAGS) -Wall -Wextra -c -o $@ $<

define HOST_CODEC_RULE
$(call host_obj,$(1)): $(1)
	@mkdir -p $$(dir $$@)
	$$(HOST_CC) $$(HOST_CFLAGS) -DCODEC -c -o $$@ $$<
endef
$(foreach s,$(FAAD_SRCS) $(M4A_SRCS) $(MAD_SRCS) $(ASF_SRCS) $(CODECLIB_SRCS),$(eval $(call HOST_CODEC_RULE,$(s))))

define HOST_DSP_RULE
$(call host_obj,$(1)): $(1)
	@mkdir -p $$(dir $$@)
	$$(HOST_CC) $$(HOST_CFLAGS) -c -o $$@ $$<
endef
$(foreach s,$(DSP_SRCS),$(eval $(call HOST_DSP_RULE,$(s))))

define HOST_FATFS_RULE
$(call host_obj,$(1)): $(1)
	@mkdir -p $$(dir $$@)
	$$(HOST_CC) -O2 -I$(FATFS_DIR) -c -o $$@ $$<
endef
$(foreach s,$(FATFS_SRCS),$(eval $(call HOST_FATFS_RULE,$(s))))

# ── Pocket RV32IMAFC ELF ─────────────────────────────────────────────
build: build/pocketrock.elf

build/pocketrock.elf: $(RV_APP_OBJS) $(RV_FATFS_OBJS) $(RV_CODEC_OBJS) $(RV_DSP_OBJS) $(SDK_DIR)/app.ld $(RV_CRT)
	@mkdir -p $(dir $@)
	$(RV_CC) $(RV_LDFLAGS) -o $@ $(RV_CRT) $(RV_APP_OBJS) $(RV_FATFS_OBJS) $(RV_CODEC_OBJS) $(RV_DSP_OBJS) $(RV_LIBS)
	$(RV_SIZE) $@

$(RV_OBJ)/of_init.o: $(SDK_DIR)/of_init.c
	@mkdir -p $(dir $@)
	$(RV_CC) $(RV_BASE) -c -o $@ $<

$(RV_OBJ)/main.o: main.c rb_host.h rb_font.h rb_meta.h rb_cover.h rb_lrc.h rb_state.h font8x8.h
	@mkdir -p $(dir $@)
	$(RV_CC) $(RV_BASE) -Wall -Wextra -I$(FATFS_DIR) -c -o $@ $<

$(RV_OBJ)/diskio_img.o: diskio_img.c
	@mkdir -p $(dir $@)
	$(RV_CC) $(RV_BASE) -Wall -Wextra -I$(FATFS_DIR) -c -o $@ $<

$(RV_OBJ)/unifont.o: $(UNIFONT_C)
	@mkdir -p $(dir $@)
	$(RV_CC) $(RV_BASE) -c -o $@ $<

define RV_UI_RULE
$(RV_OBJ)/$(basename $(1)).o: $(1)
	@mkdir -p $$(dir $$@)
	$$(RV_CC) $$(RV_BASE) -Wall -Wextra -Wno-unused-function -I$$(FATFS_DIR) -c -o $$@ $$<
endef
$(foreach s,$(UI_SRCS),$(eval $(call RV_UI_RULE,$(s))))

$(RV_OBJ)/rb_host.o: rb_host.c rb_host.h
	@mkdir -p $(dir $@)
	$(RV_CC) $(RV_RBFLAGS) -Wall -Wextra -c -o $@ $<

$(RV_OBJ)/aac_codec.o: $(AAC_SRC)
	@mkdir -p $(dir $@)
	$(RV_CC) $(RV_RBFLAGS) $(AAC_DEFS) -c -o $@ $<

$(RV_OBJ)/mpa_codec.o: $(MPA_SRC)
	@mkdir -p $(dir $@)
	$(RV_CC) $(RV_RBFLAGS) $(MPA_DEFS) -c -o $@ $<

define RV_CODEC_RULE
$(call rv_obj,$(1)): $(1)
	@mkdir -p $$(dir $$@)
	$$(RV_CC) $$(RV_RBFLAGS) -DCODEC -c -o $$@ $$<
endef
$(foreach s,$(FAAD_SRCS) $(M4A_SRCS) $(MAD_SRCS) $(ASF_SRCS) $(CODECLIB_SRCS),$(eval $(call RV_CODEC_RULE,$(s))))

define RV_DSP_RULE
$(call rv_obj,$(1)): $(1)
	@mkdir -p $$(dir $$@)
	$$(RV_CC) $$(RV_RBFLAGS) -c -o $$@ $$<
endef
$(foreach s,$(DSP_SRCS),$(eval $(call RV_DSP_RULE,$(s))))

define RV_FATFS_RULE
$(call rv_obj,$(1)): $(1)
	@mkdir -p $$(dir $$@)
	$$(RV_CC) $(RV_BASE) -I$(FATFS_DIR) -c -o $$@ $$<
endef
$(foreach s,$(FATFS_SRCS),$(eval $(call RV_FATFS_RULE,$(s))))

# ── Standalone Pocket core package (stock os25, zero FPGA changes) ───
package: build/pocketrock.elf
	SDK_ROOT="$(SDK_ROOT)" python3 package.py

clean:
	rm -rf build

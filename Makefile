# t3i-film: add-on firmware for the Canon EOS 600D (fw 1.0.2).
#
#   make              build/AUTOEXEC.BIN (camera build) + forbidden-stub lint
#   make probe-build  build/probe/AUTOEXEC.BIN: camera build that also runs the M5 S0 probe (separate from the product build)
#   make qemu-build   build/qemu/AUTOEXEC.BIN with CONFIG_QEMU (hangs real cameras!)
#   make qemu-build QEMU_DISPLAY_ON=y   same, but the display always counts as on (idle-screen proof runs)
#   make qemu-build QEMU_SELFTEST=y      same, plus the M3 emulator proof run: apply every sample recipe, restore, dump to LOG.TXT
#   make sd-image     build/sd.img (emulator card with the qemu build, with the sample recipes; DCIM_JPEG=file.jpg adds it as DCIM/100CANON/IMG_0001.JPG); sd-image-safe adds T3IFILM/SAFE
#   make test         host unit tests + lint self-test + lint on the camera build
#   make jpeg-tool    build/host/t3i-jpeg: host CLI for the coefficient-domain JPEG codec (roundtrip, grain)
#   make qemu-image   build the qemu-eos Docker image (slow, once)
#   make clean
#
# The boot chain mirrors Magic Lantern's platform/Makefile (dev branch): ML removed its
# own "minimal" build in 2024, so we drive the same steps from here. See NOTICE.

PLATFORM_DIR := platform/600D.102
include $(PLATFORM_DIR)/platform.mk

ML       := vendor/ml
BUILD    ?= build
CONFIG_QEMU ?= n

CROSS   ?= arm-none-eabi-
CC      := $(CROSS)gcc
LD      := $(CROSS)ld
OBJCOPY := $(CROSS)objcopy
NM      := $(CROSS)nm
HOST_CC ?= gcc

# Toolchain runtime: libgcc + newlib from the installed toolchain (ML ships prebuilt
# copies of both; we use the system ones instead).
LIBGCC := $(shell $(CC) -march=$(PLATFORM_ARCH) -print-libgcc-file-name)
LIBC   := $(shell $(CC) -march=$(PLATFORM_ARCH) -print-file-name=libc.a)

# Typeface for the on-camera bitmap fonts (tools/mkfont.py, run by `make fonts`). Swap FONT / FONT_SIZES
# (name:pixels,...) to change the look without touching code; font_data.c is committed.
FONT       ?= vendor/fonts/Inter-SemiBold.ttf
FONT_SIZES ?= title:32,body:22,small:16
PYTHON     ?= build/venv/bin/python

GIT_ID  := $(shell git describe --always --dirty 2>/dev/null || echo nogit)
# M5 S0 body probe: `make probe-build`. Separate output dir, version shows "-probe", never the default.
PROBE ?= n
ifeq ($(PROBE),y)
    GIT_ID := $(GIT_ID)-probe
endif

# Compiler flags as in ML's Makefile.globals + platform/Makefile, with FATAL_WARNINGS=y.
CFLAGS := -Os -D__ARM__ -nostdlib -march=$(PLATFORM_ARCH) -std=gnu99 -ggdb3 \
    -Wall -Wextra -Werror -Werror-implicit-function-declaration -Wdouble-promotion \
    -Winline -Wundef -Wnull-dereference -Wno-unused-parameter -Wno-unused-function -Wno-format \
    -fomit-frame-pointer -fno-strict-aliasing -ffast-math -fsingle-precision-constant \
    -fno-builtin-printf -fno-common -fno-extended-identifiers \
    -DCONFIG_MAGICLANTERN=1 -DCONFIG_DEBUGMSG=0 \
    -DCONFIG_$(MODEL)=1 -DCONFIG_$(MODEL)_$(FW_VERSION)=1 \
    -DRESTARTSTART=$(RESTARTSTART) -DMAIN_FIRMWARE_ADDR=$(MAIN_FIRMWARE_ADDR) \
    -DCAMERA_MODEL=\"$(MODEL)\" -DCONFIG_FW_VERSION=$(FW_VERSION) \
    -DCURRENT_CAMERA_SIGNATURE=SIG_$(MODEL)_$(FW_VERSION) -DVERSION=\"$(GIT_ID)\" \
    -MMD -MP
# App code sees plat.h only (architecture §3); everything else also sees ML + platform headers.
APP_INC := -Isrc/plat
INC     := -I$(PLATFORM_DIR) -I$(ML)/src -I$(ML)/include $(APP_INC)
ifeq ($(PROBE),y)
    CFLAGS += -DT3I_PROBE
endif
ifeq ($(CONFIG_QEMU),y)
    CFLAGS += -DCONFIG_QEMU
    ifeq ($(QEMU_DISPLAY_ON),y)
        CFLAGS += -DT3I_FAKE_DISPLAY_ON
    endif
    ifeq ($(QEMU_SELFTEST),y)
        CFLAGS += -DT3I_SELFTEST
    endif
endif
# gcc 16 warns on one ML line (reboot.c busy_wait); keep vendor code byte-identical.
VENDOR_CFLAGS := -Wno-error=unused-but-set-variable

# --- payload ("magiclantern" in ML terms): relocated to RESTARTSTART, runs inside DryOS ---
# entry.o must be first so copy_and_restart is the first code.
PAYLOAD_OBJS := $(addprefix $(BUILD)/, entry.o stubs.o $(ML_BOOT_OBJ) cache_hacks.o plat_boot.o plat_gui.o plat_palette.o plat_prop.o plat_file.o propguard.o main.o ui.o palette.o gfx.o font_data.o fmt.o recipe.o cfg.o rcp.o dq.o dark_gate.o dark_text.o dark.o develop.o jpegc.o grain.o halation.o$(if $(filter y,$(QEMU_SELFTEST)), selftest.o)$(if $(filter y,$(PROBE)), probe.o))
# --- loader (autoexec.bin at AUTOEXEC_BASE): checks fw signature, copies payload ---
# footer.o must be last so xor_chk finds the footer at the end.
LOADER_OBJS  := $(addprefix $(BUILD)/, reboot.o disp_direct.o font_direct.o cache.o)

LINT_INPUTS = $(PLATFORM_DIR)/stubs.S $(PAYLOAD_OBJS) $(LOADER_OBJS) $(BUILD)/footer.o \
              $(BUILD)/magiclantern $(BUILD)/autoexec $(BUILD)/AUTOEXEC.BIN

.PHONY: probe-build jpeg-tool fonts preview all lint qemu-build sd-image sd-image-safe test test-host test-lint qemu-image qemu-help clean
.DELETE_ON_ERROR:

all: $(BUILD)/lint.ok

$(BUILD):
	@mkdir -p $@

# VERSION is baked in via -D, so every object depends on a stamp that changes
# only when GIT_ID changes. Without this, a commit leaves objects built from the
# dirty tree in place and the camera shows a stale "<hash>-dirty".
$(BUILD)/gitid.stamp: FORCE | $(BUILD)
	@echo '$(GIT_ID)' | cmp -s - $@ || echo '$(GIT_ID)' > $@

$(BUILD)/%.o: $(ML)/src/%.c $(BUILD)/gitid.stamp | $(BUILD)
	$(CC) $(CFLAGS) $(VENDOR_CFLAGS) $(INC) -c -o $@ $<
$(BUILD)/%.o: $(ML)/src/%.S $(BUILD)/gitid.stamp | $(BUILD)
	$(CC) $(CFLAGS) $(INC) -c -o $@ $<
$(BUILD)/%.o: src/plat/%.c $(BUILD)/gitid.stamp | $(BUILD)
	$(CC) $(CFLAGS) $(INC) -c -o $@ $<
$(BUILD)/%.o: src/app/%.c $(BUILD)/gitid.stamp | $(BUILD)
	$(CC) $(CFLAGS) $(APP_INC) -c -o $@ $<
# The codec is the hot code of the develop passes: -O2 there (the rest of the payload stays -Os for size).
$(BUILD)/%.o: src/codec/%.c $(BUILD)/gitid.stamp | $(BUILD)
	$(CC) $(subst -Os,-O2 -mtune=arm946e-s,$(CFLAGS)) -c -o $@ $<
$(BUILD)/stubs.o: $(PLATFORM_DIR)/stubs.S | $(BUILD)
	$(CC) $(CFLAGS) $(INC) -c -o $@ $<

$(BUILD)/magiclantern.lds: $(ML)/src/magiclantern.lds.S | $(BUILD)
	$(CC) -E $(filter-out -MMD -MP,$(CFLAGS)) $(INC) $< | grep -v '^#' > $@

$(BUILD)/magiclantern: $(BUILD)/magiclantern.lds $(PAYLOAD_OBJS)
	$(LD) -o $@ -N --no-warn-rwx-segments -T $(BUILD)/magiclantern.lds $(PAYLOAD_OBJS) $(LIBC) $(LIBGCC) -Map=$(BUILD)/magiclantern.map

$(BUILD)/magiclantern.bin: $(BUILD)/magiclantern
	$(OBJCOPY) -O binary $< $@

# Shown by the loader on errors; reboot.c .incbin's it from the build dir.
$(BUILD)/version.bin: FORCE | $(BUILD)
	@printf '\n\nt3i-film %s\nCamera   : %s\nFirmware : %s\n\n' '$(GIT_ID)' '$(MODEL)' '$(FW_VERSION)' > $@.tmp
	@cmp -s $@.tmp $@ && rm -f $@.tmp || mv $@.tmp $@

$(BUILD)/reboot.o: $(ML)/src/reboot.c $(BUILD)/magiclantern.bin $(BUILD)/version.bin | $(BUILD)
	$(CC) $(CFLAGS) $(VENDOR_CFLAGS) $(INC) -I$(BUILD) -c -o $@ $<

$(BUILD)/autoexec: $(LOADER_OBJS) $(BUILD)/footer.o
	$(LD) -o $@ -e _start -N --no-warn-rwx-segments -Ttext $(AUTOEXEC_BASE) $(LOADER_OBJS) $(LIBC) $(LIBGCC) $(BUILD)/footer.o --cref -Map=$(BUILD)/autoexec.map

$(BUILD)/xor_chk: $(ML)/build_tools/xor_chk.c | $(BUILD)
	$(HOST_CC) -O2 -o $@ $<

$(BUILD)/AUTOEXEC.BIN: $(BUILD)/autoexec $(BUILD)/xor_chk
	$(OBJCOPY) -O binary $< $@.tmp
	$(BUILD)/xor_chk $@.tmp
	mv $@.tmp $@
	@stat -c '%n: %s bytes' $@

# Runs on every build; the stamp keeps `make` idempotent.
$(BUILD)/lint.ok: $(LINT_INPUTS) tools/lint-forbidden-stubs.sh
	NM=$(NM) tools/lint-forbidden-stubs.sh $(LINT_INPUTS)
	@touch $@

lint:
	@rm -f $(BUILD)/lint.ok
	@$(MAKE) --no-print-directory $(BUILD)/lint.ok

# Body probe for M5 slice S0 (docs/m5-queue.md): build/probe/AUTOEXEC.BIN logs property deliveries, half-shutter and
# card-timing facts to T3IFILM/PROBE.TXT. A camera build (not qemu), off in every other target.
probe-build:
	$(MAKE) BUILD=build/probe PROBE=y

qemu-build:
	$(MAKE) BUILD=build/qemu CONFIG_QEMU=y

sd-image: qemu-build
	tools/make-sd-image.sh --recipes samples/RECIPES --recipes tests/fixtures/RECIPES $(if $(DCIM_JPEG),--dcim-jpeg $(DCIM_JPEG)) build/sd.img

sd-image-safe: qemu-build
	tools/make-sd-image.sh --safe --recipes samples/RECIPES build/sd-safe.img

# --- fonts and the menu preview (host only) ---
# Needs Pillow: python3 -m venv build/venv && build/venv/bin/pip install pillow
fonts:
	$(PYTHON) tools/mkfont.py --font $(FONT) --sizes $(FONT_SIZES) --out src/app/font_data.c

# Renders the real menu code on the host and writes build/menu-preview.png (Canon palette approximated).
preview:
	@mkdir -p build/host
	$(HOST_CC) -std=gnu99 -O1 -Wall -Wextra -Werror -DVERSION=\"$(GIT_ID)\" -Isrc/plat -Isrc/app -o build/host/menu-preview tools/menu-preview.c
	build/host/menu-preview build/menu-preview.ppm
	$(PYTHON) -c "from PIL import Image; Image.open('build/menu-preview.ppm').save('build/menu-preview.png')"
	@echo build/menu-preview.png

# --- JPEG codec host tool (src/codec; no camera build uses it yet) ---
jpeg-tool: $(BUILD)/host/t3i-jpeg
$(BUILD)/host/t3i-jpeg: tools/t3i-jpeg.c src/codec/jpegc.c src/codec/jpegc.h src/codec/grain.c src/codec/grain.h src/codec/halation.c src/codec/halation.h
	@mkdir -p $(BUILD)/host
	$(HOST_CC) -std=gnu99 -O2 -Wall -Wextra -Werror -o $@ tools/t3i-jpeg.c src/codec/jpegc.c src/codec/grain.c src/codec/halation.c -lm

# --- tests ---
test: test-host test-lint all
	@echo "make test: all passed"

test-host:
	$(MAKE) -C tests/host run

test-lint:
	NM=$(NM) tests/lint/test-lint.sh

# --- qemu-eos (Docker) ---
qemu-image:
	tools/qemu/build-image.sh

qemu-help:
	tools/qemu/run.sh --help

clean:
	rm -rf -- build

FORCE:

-include $(wildcard $(BUILD)/*.d)

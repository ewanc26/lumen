.SUFFIXES:

TOPDIR ?= $(CURDIR)

HOST_ONLY_GOALS := test clean cacert buildinfo setup setup-host
REQUESTED_GOALS := $(if $(MAKECMDGOALS),$(MAKECMDGOALS),all)

# `make setup` prepares the pinned dependency checkouts on any host. With
# devkitPro configured it also builds the Wii U libraries; without it, only the
# source needed by `make test` is checked out and verified.
ifeq ($(strip $(DEVKITPRO)),)
SETUP_ARGS := --check-only
else ifeq ($(strip $(DEVKITPPC)),)
SETUP_ARGS := --check-only
else
SETUP_ARGS :=
endif
ifneq ($(filter-out $(HOST_ONLY_GOALS),$(REQUESTED_GOALS)),)
ifeq ($(strip $(DEVKITPRO)),)
$(error Please set DEVKITPRO (for example export DEVKITPRO=/opt/devkitpro))
endif
ifeq ($(strip $(DEVKITPPC)),)
$(error Please set DEVKITPPC (for example export DEVKITPPC=/opt/devkitpro/devkitPPC))
endif
include $(DEVKITPRO)/wut/share/wut_rules
endif

TARGET := lumen
BUILD := build
SOURCES := src src/app src/api src/net src/playback src/ui src/input src/storage src/util
INCLUDES := src include
CONTENT := romfs

APP_NAME := Lumen
APP_SHORT_NAME := Lumen
APP_AUTHOR := Ewan C
ICON := assets/icon.png
TV_SPLASH := assets/tv_splash.png
DRC_SPLASH := assets/drc_splash.png

WIIU_PORTLIBS := $(PORTLIBS_PATH)/wiiu

# Wolfram is an essential, pinned dependency. The setup script checks out this
# exact commit; refuse to compile against any other revision or a dirty tree.
WOLFRAM_ROOT ?= $(TOPDIR)/external/wolfram
WOLFRAM_BUILD ?= $(WOLFRAM_ROOT)/build-wiiu
WOLFRAM_LIB := $(WOLFRAM_BUILD)/libwolfram.a
WOLFRAM_PIN := $(shell tr -d '[:space:]' < $(TOPDIR)/wolfram.ref 2>/dev/null)
WOLFRAM_HEAD := $(shell git -C $(WOLFRAM_ROOT) rev-parse HEAD 2>/dev/null)
WOLFRAM_DIRTY := $(shell git -C $(WOLFRAM_ROOT) status --porcelain 2>/dev/null)

ifneq ($(filter-out $(HOST_ONLY_GOALS),$(REQUESTED_GOALS)),)
ifeq ($(WOLFRAM_HEAD),)
$(error Wolfram not found at $(WOLFRAM_ROOT) - run ./tools/setup-wolfram.sh)
endif
ifneq ($(WOLFRAM_HEAD),$(WOLFRAM_PIN))
$(error Wolfram is $(WOLFRAM_HEAD), expected $(WOLFRAM_PIN) - run ./tools/setup-wolfram.sh)
endif
ifneq ($(strip $(WOLFRAM_DIRTY)),)
$(error Wolfram checkout is dirty - refusing to build against local modifications)
endif
ifeq ($(wildcard $(WOLFRAM_LIB)),)
$(error Wolfram library missing - run ./tools/setup-wolfram.sh)
endif
endif

# Debug-level logging is compiled in by default. Build with LUMEN_DEBUG_LOG=0
# to remove the DEBUG lines from the binary.
LUMEN_DEBUG_LOG ?= 1
LOG_CFLAGS := $(if $(filter 1,$(LUMEN_DEBUG_LOG)),-DLUMEN_DEBUG_LOG=1)

WOLFRAM_CFLAGS := -DLUMEN_HAS_WOLFRAM=1 \
                  -I$(WOLFRAM_ROOT)/include \
                  -I$(WOLFRAM_BUILD)/_deps/cjson-src
WOLFRAM_LIBS := $(WOLFRAM_LIB) \
               $(WOLFRAM_BUILD)/_deps/cjson-build/libcjson.a \
               $(WOLFRAM_BUILD)/_deps/libcbor-build/src/libcbor.a

# FFmpeg-wiiu is pinned too. Lumen uses only libavformat/libavcodec/libavutil;
# networking, protocols and filters stay disabled so Wolfram remains the only
# HTTPS layer.
FFMPEG_ROOT ?= $(TOPDIR)/external/ffmpeg
FFMPEG_BUILD ?= $(TOPDIR)/external/ffmpeg-build
FFMPEG_INSTALL ?= $(FFMPEG_BUILD)/install
FFMPEG_LIB := $(FFMPEG_INSTALL)/lib/libavformat.a
FFMPEG_PIN := $(shell tr -d '[:space:]' < $(TOPDIR)/ffmpeg.ref 2>/dev/null)
FFMPEG_HEAD := $(shell git -C $(FFMPEG_ROOT) rev-parse HEAD 2>/dev/null)
FFMPEG_DIRTY := $(shell git -C $(FFMPEG_ROOT) status --porcelain 2>/dev/null)

ifneq ($(filter-out $(HOST_ONLY_GOALS),$(REQUESTED_GOALS)),)
ifeq ($(FFMPEG_HEAD),)
$(error FFmpeg-wiiu not found at $(FFMPEG_ROOT) - run ./tools/setup-ffmpeg.sh)
endif
ifneq ($(FFMPEG_HEAD),$(FFMPEG_PIN))
$(error FFmpeg-wiiu is $(FFMPEG_HEAD), expected $(FFMPEG_PIN) - run ./tools/setup-ffmpeg.sh)
endif
ifneq ($(strip $(FFMPEG_DIRTY)),)
$(error FFmpeg checkout is dirty - refusing to build against local modifications)
endif
ifeq ($(wildcard $(FFMPEG_LIB)),)
$(error FFmpeg libraries missing - run ./tools/setup-ffmpeg.sh)
endif
endif

FFMPEG_CFLAGS := -DLUMEN_HAS_FFMPEG=1 -I$(FFMPEG_INSTALL)/include
FFMPEG_LIBS := $(FFMPEG_INSTALL)/lib/libavformat.a \
               $(FFMPEG_INSTALL)/lib/libavcodec.a \
               $(FFMPEG_INSTALL)/lib/libavutil.a

CFLAGS = -g -Wall -Wextra -O2 -ffunction-sections -fdata-sections \
         $(MACHDEP) $(INCLUDE) \
         -D__WIIU__ -DESPRESSO -DCURL_STATICLIB \
         -I$(WIIU_PORTLIBS)/include/SDL2 \
         $(WOLFRAM_CFLAGS) $(FFMPEG_CFLAGS) $(LOG_CFLAGS) -std=c11
ASFLAGS := -g $(MACHDEP)
LDFLAGS = $(RPXSPECS) -g $(MACHDEP) -Wl,-Map,$(notdir $*.map)

# Dependers first, dependees last. Wolfram contains C++ translation units, so
# the C++ driver links even though Lumen itself is C.
LIBS := -lSDL2_ttf -lSDL2_image -lSDL2 \
        $(FFMPEG_LIBS) \
        $(WOLFRAM_LIBS) \
        -lcurl -lmbedtls -lmbedx509 -lmbedcrypto \
        -lharfbuzz -lfreetype -ljpeg -lwebp -lpng16 -lbz2 \
        -lbrotlidec -lbrotlicommon -lz \
        -lwut -lm
LIBDIRS := $(WIIU_PORTLIBS) $(PORTLIBS_PATH)/ppc $(WUT_ROOT)

# Compute these from TOPDIR so the recursive make in build/ sees the sources.
CFILES := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(TOPDIR)/$(dir)/*.c)))
OFILES := $(CFILES:.c=.o)

ifneq ($(BUILD),$(notdir $(CURDIR)))
export OUTPUT := $(CURDIR)/$(TARGET)
export TOPDIR := $(CURDIR)
export VPATH := $(foreach dir,$(SOURCES),$(TOPDIR)/$(dir))
export DEPSDIR := $(CURDIR)/$(BUILD)
export INCLUDE := $(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
                  $(foreach dir,$(LIBDIRS),-I$(dir)/include) \
                  -I$(CURDIR)/$(BUILD)
export LIBPATHS := $(foreach dir,$(LIBDIRS),-L$(dir)/lib)
export LD := $(CXX)
ifneq ($(strip $(CONTENT)),)
export APP_CONTENT := $(TOPDIR)/$(CONTENT)
endif
export APP_ICON := $(TOPDIR)/$(ICON)
export APP_TV_SPLASH := $(TOPDIR)/$(TV_SPLASH)
export APP_DRC_SPLASH := $(TOPDIR)/$(DRC_SPLASH)
export APP_NAME
export APP_SHORTNAME := $(APP_SHORT_NAME)
export APP_AUTHOR

PHONY := all clean bundle stash-bundle buildinfo test run cacert setup setup-host
.PHONY: $(PHONY)
all: $(BUILD)

BUILDINFO := $(TOPDIR)/src/util/buildinfo_gen.h
buildinfo:
	@c=$$(git -C $(TOPDIR) describe --tags --always --dirty 2>/dev/null || echo unknown); \
	n=$$(git -C $(TOPDIR) rev-list --count HEAD 2>/dev/null || echo 0); \
	d=$$(date +%Y-%m-%d); \
	printf '#pragma once\n#define LUMEN_BUILD_COMMIT "%s"\n#define LUMEN_BUILD_NUMBER %s\n#define LUMEN_BUILD_DATE "%s"\n' "$$c" "$$n" "$$d" > $(BUILDINFO).tmp; \
	if cmp -s $(BUILDINFO).tmp $(BUILDINFO); then rm $(BUILDINFO).tmp; else mv $(BUILDINFO).tmp $(BUILDINFO); echo "buildinfo ... $$n $$c"; fi

$(BUILD): buildinfo
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

clean:
	@echo clean ...
	@$(MAKE) --no-print-directory -C tests clean
	@rm -fr $(BUILD) dist $(OUTPUT).elf $(OUTPUT).rpx $(OUTPUT).wuhb \
		$(OUTPUT).map $(OUTPUT).lst $(BUILDINFO)

test:
	@$(MAKE) --no-print-directory -C tests check

run: all
	@echo "Copy $(OUTPUT).wuhb to sd:/wiiu/apps/ or push it over Aroma's FTP server"

cacert:
	@./tools/update-cacert.sh

setup:
	@./tools/setup-wolfram.sh $(SETUP_ARGS)
	@./tools/setup-ffmpeg.sh $(SETUP_ARGS)

setup-host:
	@./tools/setup-wolfram.sh --check-only
	@./tools/setup-ffmpeg.sh --check-only

# Move an earlier package out of dist/ before building, so a failed compile or
# a refusal cannot leave it looking like the new one. The entropy seed stays.
stash-bundle:
	@if [ -f dist/wiiu/apps/$(TARGET).wuhb ]; then \
		mkdir -p $(BUILD) && mv -f dist/wiiu/apps/$(TARGET).wuhb $(BUILD)/$(TARGET).wuhb.previous && \
		echo "bundle ... moved the earlier package to $(BUILD)/$(TARGET).wuhb.previous"; \
	fi

bundle: stash-bundle all
	@grep -q -e '-----BEGIN CERTIFICATE-----' $(CONTENT)/cacert.pem 2>/dev/null || { \
		echo "bundle ... REFUSED: no usable trust store, so the app could not connect." >&2; \
		echo "bundle ... Run make cacert, then make bundle again." >&2; \
		exit 1; \
	}
	@mkdir -p dist/wiiu/apps/$(TARGET)
	@# The seed comes first, so dist/ never holds a package without a usable one.
	@# The app reads its first 64 bytes; a shorter file from an earlier run is
	@# refused rather than replaced, so nothing of the user's is overwritten.
	@seed="dist/wiiu/apps/$(TARGET)/entropy.bin"; \
	if [ -f "$$seed" ] && [ ! -r "$$seed" ]; then \
		echo "bundle ... REFUSED: $$seed cannot be read. Check its permissions." >&2; \
		exit 1; \
	fi; \
	if { [ -e "$$seed" ] || [ -L "$$seed" ]; } && [ ! -f "$$seed" ]; then \
		echo "bundle ... REFUSED: $$seed is not a file that can be read (a directory or broken link?)." >&2; \
		echo "bundle ... Restore what it points to, or move it aside, then run make bundle again." >&2; \
		exit 1; \
	fi; \
	if [ -f "$$seed" ] && ! [ "$$(wc -c < "$$seed")" -ge 64 ]; then \
		echo "bundle ... REFUSED: $$seed is not a usable entropy seed (needs 64 bytes)." >&2; \
		echo "bundle ... Delete it, then run make bundle again." >&2; \
		exit 1; \
	fi
	@# Written under $(BUILD) and moved into place, so a failed or short openssl
	@# leaves no short seed in dist/ for later runs to keep.
	@if [ ! -f "dist/wiiu/apps/$(TARGET)/entropy.bin" ]; then \
		mkdir -p $(BUILD) && \
		{ { openssl rand 64 > $(BUILD)/entropy.bin.tmp && \
			[ "$$(wc -c < $(BUILD)/entropy.bin.tmp)" -eq 64 ]; } || \
			{ rm -f $(BUILD)/entropy.bin.tmp; \
			  echo "bundle ... could not create the entropy seed" >&2; exit 1; }; } && \
		mv $(BUILD)/entropy.bin.tmp "dist/wiiu/apps/$(TARGET)/entropy.bin" && \
		echo bundle ... created a per-installation entropy seed; \
	fi
	@cp $(OUTPUT).wuhb dist/wiiu/apps/
	@echo bundle ... dist/wiiu/apps/$(TARGET).wuhb

else
DEPENDS := $(OFILES:.o=.d)
.PHONY: all
all: $(OUTPUT).wuhb
# wut packages everything in romfs/ but does not watch it, so a refreshed trust
# store or font has to be named for the .wuhb to be repacked.
$(OUTPUT).wuhb: $(OUTPUT).rpx $(wildcard $(APP_CONTENT)/*)
$(OUTPUT).rpx: $(OUTPUT).elf
$(OUTPUT).elf: $(OFILES)
-include $(DEPENDS)
endif

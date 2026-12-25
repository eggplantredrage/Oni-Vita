# Oni for the PS Vita. See README.md.
#   make            Oni.vpk
VITASDK ?= /usr/local/vitasdk
export PATH := $(VITASDK)/bin:$(PATH)
CC     := arm-vita-eabi-gcc
ROOT   := $(CURDIR)/..
XBOX   := $(ROOT)/xbox
PSP    := $(ROOT)/psp
OBJ    := build
TITLEID := ONIV00001
include $(XBOX)/sources.mk

# Oni's files store enums as 32 bits; on ARM they would be as small as possible
OPT    ?= -O2 -fno-short-enums -fno-strict-aliasing -fno-math-errno -fno-tree-vectorize -fno-tree-slp-vectorize -ffunction-sections -fdata-sections
CFLAGS := -MMD -MP $(OPT) -std=gnu11 -w -Werror=implicit-function-declaration -fcommon \
	-Wno-incompatible-pointer-types -Wno-int-conversion \
	-DONI_VITA=1 -DONI_CONSOLE=1 -DUUmPlatform=3 -DUUmCompiler=5 -DUUmSDL=1 -DUUmOpenAL=1 \
	-DTM_ALLOW_SIZE_MISMATCH=1 -DBINK_VIDEO=0 -DSHIPPING_VERSION=1 \
	'-DONI_MAP_FILE="oni.map"' '-DONI_BUILD_STAMP="vita"' '-DONI_VERSION="vita"' $(DEFS) \
	-I$(CURDIR)/compat -I$(CURDIR)/src -I$(PSP)/compat -I$(XBOX)/src -I$(XBOX)/pbgl/include -idirafter $(PSP)/src \
	-include $(CURDIR)/compat/vita_compat.h
ENGINE := $(addprefix -I$(ROOT)/,$(ENGINE_INC)) -include $(ROOT)/BungieFrameWork/BFW_Headers/BFW_MasterHeader.h

VITA_ENGINE := vita_input vita_platform vita_sound vita_filemap vita_gl_setup
VITA_PLAIN  := vita_main vita_gl $(TEST)
SHARED_ENG  := xb_menu
SHARED      := xb_mixer xb_prompt

OBJS := $(addprefix $(OBJ)/,$(ENGINE_SRCS:.c=.o)) \
	$(addprefix $(OBJ)/vita/,$(addsuffix .o,$(VITA_ENGINE) $(VITA_PLAIN) $(SHARED_ENG) $(SHARED)))

LIBS := -lSceGxm_stub -lSceDisplay_stub -lSceCtrl_stub -lSceAudio_stub -lScePower_stub -lm

all: Oni.vpk

$(OBJ)/BungieFrameWork/%.o: $(ROOT)/BungieFrameWork/%.c
	@mkdir -p $(@D); echo "[ONI] $*.c"
	@$(CC) $(CFLAGS) $(ENGINE) -c -o $@ $<
$(OBJ)/OniProj/%.o: $(ROOT)/OniProj/%.c
	@mkdir -p $(@D); echo "[ONI] $*.c"
	@$(CC) $(CFLAGS) $(ENGINE) -c -o $@ $<
$(addprefix $(OBJ)/vita/,$(addsuffix .o,$(VITA_ENGINE))): $(OBJ)/vita/%.o: src/%.c
	@mkdir -p $(@D); echo "[VITA] $*.c"
	@$(CC) $(CFLAGS) $(ENGINE) -c -o $@ $<
$(addprefix $(OBJ)/vita/,$(addsuffix .o,$(VITA_PLAIN))): $(OBJ)/vita/%.o: src/%.c
	@mkdir -p $(@D); echo "[VITA] $*.c"
	@$(CC) $(CFLAGS) -c -o $@ $<
$(addprefix $(OBJ)/vita/,$(addsuffix .o,$(SHARED_ENG))): $(OBJ)/vita/%.o: $(XBOX)/src/%.c
	@mkdir -p $(@D); echo "[VITA] $*.c"
	@$(CC) $(CFLAGS) $(ENGINE) -c -o $@ $<
$(addprefix $(OBJ)/vita/,$(addsuffix .o,$(SHARED))): $(OBJ)/vita/%.o: $(XBOX)/src/%.c
	@mkdir -p $(@D); echo "[VITA] $*.c"
	@$(CC) $(CFLAGS) -c -o $@ $<

oni.elf: $(OBJS)
	@echo "[LINK] $@"
	@$(CC) $(OPT) -Wl,-q -Wl,--gc-sections -Wl,--undefined=sceUserMainThreadStackSize -Wl,--no-enum-size-warning -Wl,-Map,oni.map -o $@ $(OBJS) $(LIBS)
	@arm-vita-eabi-size $@
.DELETE_ON_ERROR:

# the pictures of the bubble and its page, if there are any: sce_sys/README.md
PICTURES := $(wildcard sce_sys/*.png sce_sys/livearea/contents/*.png)
ifneq ($(wildcard sce_sys/livearea/contents/bg.png),)
PICTURES += sce_sys/livearea/contents/template.xml
endif
add = $(foreach f,$(PICTURES),-a $(f)=$(f))

Oni.vpk: oni.elf $(PICTURES)
	@cp oni.elf build/stripped.elf && arm-vita-eabi-strip -g build/stripped.elf
	@vita-elf-create build/stripped.elf build/oni.velf
	@vita-make-fself -c build/oni.velf build/eboot.bin
	@vita-mksfoex -s APP_VER=01.08 -s TITLE_ID=$(TITLEID) 'Oni' build/param.sfo
	@vita-pack-vpk -s build/param.sfo -b build/eboot.bin $(add) $@
clean:
	rm -rf build oni.elf oni.map Oni.vpk
.PHONY: all clean

-include $(OBJS:.o=.d)

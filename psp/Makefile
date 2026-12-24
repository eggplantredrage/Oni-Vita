# Oni for the PSP (PSP-2000 or later). See README.md.
#   make            EBOOT.PBP
PSPDEV ?= $(shell psp-config --pspdev-path)
export PSPDEV
PSPSDK := $(PSPDEV)/psp/sdk
CC     := $(PSPDEV)/bin/psp-gcc
ROOT   := $(CURDIR)/..
XBOX   := $(ROOT)/xbox
OBJ    := build
include $(XBOX)/sources.mk

OPT    ?= -O2 -G0 -ffast-math -fsingle-precision-constant -fno-strict-aliasing -ffunction-sections -fdata-sections
CFLAGS := -MMD -MP $(OPT) -Umips -std=gnu11 -w -Werror=implicit-function-declaration -fcommon \
	-Wno-incompatible-pointer-types -Wno-int-conversion \
	-DONI_PSP=1 -DONI_CONSOLE=1 -DUUmPlatform=3 -DUUmCompiler=5 -DUUmSDL=1 -DUUmOpenAL=1 \
	-DTM_ALLOW_SIZE_MISMATCH=1 -DBINK_VIDEO=0 -DSHIPPING_VERSION=1 -D_PSP_FW_VERSION=600 \
	'-DONI_MAP_FILE="oni.map"' '-DONI_BUILD_STAMP="psp"' '-DONI_VERSION="psp"' $(DEFS) \
	-I$(CURDIR)/compat -I$(CURDIR)/src -I$(XBOX)/src -I$(XBOX)/pbgl/include -I$(PSPSDK)/include \
	-include $(CURDIR)/compat/psp_compat.h
ENGINE := $(addprefix -I$(ROOT)/,$(ENGINE_INC)) -include $(ROOT)/BungieFrameWork/BFW_Headers/BFW_MasterHeader.h

PSP_ENGINE  := psp_input psp_platform psp_sound psp_filemap psp_gl_setup
PSP_PLAIN   := psp_main psp_raw psp_gl
SHARED_ENG  := xb_menu
SHARED      := xb_mixer xb_prompt

OBJS := $(addprefix $(OBJ)/,$(ENGINE_SRCS:.c=.o)) \
	$(addprefix $(OBJ)/psp/,$(addsuffix .o,$(PSP_ENGINE) $(PSP_PLAIN) $(SHARED_ENG) $(SHARED)))
HDRS := $(wildcard compat/*.h compat/*/*.h src/*.h $(XBOX)/src/*.h)

# the compiler adds the C library and the rest of the SDK after these
LIBS := -lpspgu -lpspge -lpspdisplay -lpspaudio -lpspctrl -lpsppower -lpspdebug

all: EBOOT.PBP

$(OBJ)/BungieFrameWork/%.o: $(ROOT)/BungieFrameWork/%.c $(HDRS)
	@mkdir -p $(@D); echo "[ONI] $*.c"
	@$(CC) $(CFLAGS) $(ENGINE) -c -o $@ $<
$(OBJ)/OniProj/%.o: $(ROOT)/OniProj/%.c $(HDRS)
	@mkdir -p $(@D); echo "[ONI] $*.c"
	@$(CC) $(CFLAGS) $(ENGINE) -c -o $@ $<
$(addprefix $(OBJ)/psp/,$(addsuffix .o,$(PSP_ENGINE))): $(OBJ)/psp/%.o: src/%.c $(HDRS)
	@mkdir -p $(@D); echo "[PSP] $*.c"
	@$(CC) $(CFLAGS) $(ENGINE) -c -o $@ $<
$(addprefix $(OBJ)/psp/,$(addsuffix .o,$(PSP_PLAIN))): $(OBJ)/psp/%.o: src/%.c $(HDRS)
	@mkdir -p $(@D); echo "[PSP] $*.c"
	@$(CC) $(CFLAGS) -c -o $@ $<
$(addprefix $(OBJ)/psp/,$(addsuffix .o,$(SHARED_ENG))): $(OBJ)/psp/%.o: $(XBOX)/src/%.c $(HDRS)
	@mkdir -p $(@D); echo "[PSP] $*.c"
	@$(CC) $(CFLAGS) $(ENGINE) -c -o $@ $<
$(addprefix $(OBJ)/psp/,$(addsuffix .o,$(SHARED))): $(OBJ)/psp/%.o: $(XBOX)/src/%.c $(HDRS)
	@mkdir -p $(@D); echo "[PSP] $*.c"
	@$(CC) $(CFLAGS) -c -o $@ $<

oni.elf: $(OBJS)
	@echo "[LINK] $@"
	@$(CC) $(OPT) -L$(PSPSDK)/lib -Wl,-zmax-page-size=128 -Wl,-Map,oni.map -o $@ $(OBJS) $(LIBS)
	@$(PSPDEV)/bin/psp-fixup-imports $@
	@$(PSPDEV)/bin/psp-size $@
.DELETE_ON_ERROR:

# what the PSP's menu shows and plays: 144x80, 480x272, and ATRAC3 under 500 KB
XMB = $(if $(wildcard xmb/$(1)),xmb/$(1),NULL)

EBOOT.PBP: oni.elf $(wildcard xmb/*)
	@$(PSPDEV)/bin/psp-strip oni.elf -o build/stripped.elf
	@$(PSPDEV)/bin/mksfoex -d MEMSIZE=1 'Oni' build/PARAM.SFO
	@$(PSPDEV)/bin/pack-pbp $@ build/PARAM.SFO $(call XMB,ICON0.PNG) NULL NULL $(call XMB,PIC1.PNG) $(call XMB,SND0.AT3) build/stripped.elf NULL
clean:
	rm -rf build oni.elf oni.map EBOOT.PBP
.PHONY: all clean

-include $(OBJS:.o=.d)

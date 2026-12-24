# Oni for the original Xbox. See README.md.
#
#   make                                  bin/default.xbe
#   make iso DATA=/path/to/GameDataFolder oni.iso (your own game data)
#   make clean-oni

ifeq ($(NXDK_DIR),)
NXDK_DIR := $(CURDIR)/nxdk
endif
export NXDK_DIR
export PATH := $(NXDK_DIR)/bin:$(PATH)

XBE_TITLE  = Oni
OUTPUT_DIR = bin
NXDK_SDL   = y
NXDK_CXX   = y

all:

include $(CURDIR)/sources.mk
include $(NXDK_DIR)/Makefile

ROOT := $(CURDIR)/..
OBJ  := build

ENGINE_FLAGS := -O2 -std=gnu11 -w -Werror=implicit-function-declaration \
	-Wno-incompatible-function-pointer-types \
	-DONI_XBOX=1 -DONI_CONSOLE=1 -DUUmPlatform=3 -DUUmCompiler=5 -DUUmSDL=1 -DUUmOpenAL=1 \
	-DTM_ALLOW_SIZE_MISMATCH=1 -DBINK_VIDEO=0 -DSHIPPING_VERSION=1 \
	'-DONI_MAP_FILE="oni.map"' '-DONI_BUILD_STAMP="xbox"' '-DONI_VERSION="xbox"' \
	-I$(CURDIR)/compat -I$(CURDIR)/src -I$(CURDIR)/pbgl/include \
	-include $(CURDIR)/compat/xbox_compat.h
ENGINE_ONLY  := $(addprefix -I$(ROOT)/,$(ENGINE_INC)) \
	-include $(ROOT)/BungieFrameWork/BFW_Headers/BFW_MasterHeader.h

# files that talk to the engine / to the console only
XB_ENGINE := xb_gl xb_input xb_platform xb_sound xb_filemap xb_menu
XB_PLAIN  := xb_main xb_compat xb_path xb_mixer xb_format xb_ac97 xb_prompt
XB_NOSSE  := xb_vm xb_vm_xbox

PBGL_SRC  := $(wildcard $(CURDIR)/pbgl/src/*.c)

ONI_OBJS := $(addprefix $(OBJ)/,$(ENGINE_SRCS:.c=.obj)) \
	$(addprefix $(OBJ)/xb/,$(addsuffix .obj,$(XB_ENGINE) $(XB_PLAIN) $(XB_NOSSE))) \
	$(patsubst $(CURDIR)/pbgl/src/%.c,$(OBJ)/pbgl/%.obj,$(PBGL_SRC))

HDRS := $(wildcard $(CURDIR)/compat/*.h $(CURDIR)/compat/*/*.h $(CURDIR)/src/*.h)

$(OBJ)/BungieFrameWork/%.obj: $(ROOT)/BungieFrameWork/%.c $(HDRS)
	@mkdir -p $(@D); echo "[ ONI      ] $*.c"
	$(VE) $(CC) $(NXDK_CFLAGS) $(ENGINE_FLAGS) $(ENGINE_ONLY) -c -o $@ $<

$(OBJ)/OniProj/%.obj: $(ROOT)/OniProj/%.c $(HDRS)
	@mkdir -p $(@D); echo "[ ONI      ] $*.c"
	$(VE) $(CC) $(NXDK_CFLAGS) $(ENGINE_FLAGS) $(ENGINE_ONLY) -c -o $@ $<

$(addprefix $(OBJ)/xb/,$(addsuffix .obj,$(XB_ENGINE))): $(OBJ)/xb/%.obj: $(CURDIR)/src/%.c $(HDRS)
	@mkdir -p $(@D); echo "[ XBOX     ] $*.c"
	$(VE) $(CC) $(NXDK_CFLAGS) $(ENGINE_FLAGS) $(ENGINE_ONLY) -c -o $@ $<

$(addprefix $(OBJ)/xb/,$(addsuffix .obj,$(XB_PLAIN))): $(OBJ)/xb/%.obj: $(CURDIR)/src/%.c $(HDRS)
	@mkdir -p $(@D); echo "[ XBOX     ] $*.c"
	$(VE) $(CC) $(NXDK_CFLAGS) $(ENGINE_FLAGS) -c -o $@ $<

$(addprefix $(OBJ)/xb/,$(addsuffix .obj,$(XB_NOSSE))): $(OBJ)/xb/%.obj: $(CURDIR)/src/%.c $(HDRS)
	@mkdir -p $(@D); echo "[ XBOX     ] $*.c"
	$(VE) $(CC) $(NXDK_CFLAGS) $(ENGINE_FLAGS) -mno-sse -mno-mmx -c -o $@ $<

$(OBJ)/pbgl/%.obj: $(CURDIR)/pbgl/src/%.c $(wildcard $(CURDIR)/pbgl/src/*.h $(CURDIR)/pbgl/include/*.h)
	@mkdir -p $(@D); echo "[ PBGL     ] $*.c"
	$(VE) $(CC) $(NXDK_CFLAGS) -O2 -w -DPBGL_VERSION=0.1 -DPBGL_GL_VERSION=1.2 -I$(CURDIR)/pbgl/include -c -o $@ $<

NXDK_LDFLAGS += -map:oni.map

main.exe: $(ONI_OBJS)

.PHONY: iso clean-oni
iso: $(OUTPUT_DIR)/default.xbe $(EXTRACT_XISO)
	@test -f "$(DATA)/level0_Final.dat" || { echo 'usage: make iso DATA=/path/to/GameDataFolder (the folder with level0_Final.dat)'; exit 1; }
	rm -rf iso_root && mkdir iso_root
	cp $(OUTPUT_DIR)/default.xbe iso_root/
	cp -rL "$(DATA)" iso_root/GameDataFolder
	$(EXTRACT_XISO) -c iso_root oni.iso
	rm -rf iso_root

clean-oni:
	rm -rf $(OBJ) $(OUTPUT_DIR) main.exe main.lib oni.map oni.iso iso_root

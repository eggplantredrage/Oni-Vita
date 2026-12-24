#!/bin/sh
# Relinks the game with a stub and runs it on the fake kernel.
#   run.sh game_stub|vmtest_stub|gltest_stub /path/to/disc /path/to/work_dir
# The disc folder holds GameDataFolder. Needs i686-linux-gnu-gcc, and a finished
# "make" with NXDK_DIR and PATH set as for the build.
set -e
[ $# = 3 ] || { sed -n '2,5p' "$0"; exit 1; }
H=$(cd "$(dirname "$0")" && pwd); DISC=$(cd "$2" && pwd); mkdir -p "$3"; W=$(cd "$3" && pwd)
: "${NXDK_DIR:?set NXDK_DIR}"
mkdir -p "$W/root/E"; ln -sfn "$DISC" "$W/root/D"
i686-linux-gnu-gcc -O1 -w -static -no-pie -Wl,-Ttext-segment=0x60000000 -DCTX_FLOAT_SIZE=516 "$H/hle.c" -lpthread -o "$W/hle"
cd "$H/../.."
nxdk-cc -O2 -w -Isrc -Ipbgl/include -I"$NXDK_DIR/lib/sdl/SDL2/include" -c "$H/$1.c" -o "$W/stub.obj"
nxdk-link -include:_automount_d_drive -map:"$W/test.map" -force:multiple -base:0x10000000 -out:"$W/test.exe" "$W/stub.obj" \
	"$NXDK_DIR"/lib/*.lib $(find build -name '*.obj') > "$W/link.log" 2>&1 || { tail "$W/link.log"; exit 1; }
cd "$W" && timeout -s KILL ${HLE_LIMIT:-120} ./hle test.exe "$W/root"

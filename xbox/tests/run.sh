#!/bin/sh
# Runs the PC tests. Needs gcc and ffmpeg.
set -e
cd "$(dirname "$0")"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
gcc -O1 -w test_format.c ../src/xb_format.c -lm -o "$T/format" && "$T/format"
for c in 1 2; do
	ffmpeg -v error -y -f lavfi -i "aevalsrc=exprs=$( [ $c = 1 ] && echo '0.6*sin(2*PI*t*(200+900*t))+0.2*random(0)' || echo '0.6*sin(2*PI*t*(200+900*t))|0.5*sin(3000*t)+0.3*random(1)'):s=22050:d=3" -c:a adpcm_ms -block_size 512 "$T/t$c.wav"
	ffmpeg -v error -y -i "$T/t$c.wav" -f s16le -c:a pcm_s16le "$T/t$c.pcm"
done
gcc -g -O1 -Wall -Wno-unused-function -fsanitize=undefined test_core.c ../src/xb_vm.c ../src/xb_mixer.c ../src/xb_path.c -lm -lpthread -o "$T/core"
"$T/core" "$T/t1.wav" "$T/t1.pcm" "$T/t2.wav" "$T/t2.pcm"

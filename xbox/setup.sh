#!/bin/sh
# Fetches nxdk (the open source Xbox SDK) at the version this port was built with.
#   Fedora: sudo dnf install clang lld llvm flex bison cmake make git gcc-c++
#   Arch:   sudo pacman -S --needed clang lld llvm flex bison cmake make git gcc
#   Ubuntu: sudo apt install clang lld llvm flex bison cmake make git g++
set -e
cd "$(dirname "$0")"
REV=112f0f4a52076a6db1f8f67c6ca7b118cc9341e9
[ -d nxdk/.git ] || git clone https://github.com/XboxDev/nxdk.git nxdk
git -C nxdk checkout -q "$REV"
git -C nxdk submodule update --init --depth 1
echo "nxdk is ready. Now run: make -j$(nproc)"

#!/bin/sh
# Builds build/dinput8.dll (32-bit) with MinGW-w64. On Linux/WSL: apt install gcc-mingw-w64-i686
set -e
cd "$(dirname "$0")"
mkdir -p build
i686-w64-mingw32-gcc -O2 -s -shared -static-libgcc -Wl,--no-insert-timestamp -o build/dinput8.dll src/lr2online.c src/dinput8.def \
  -lole32 -loleaut32 -lstrmiids -luuid -luser32 -lgdi32 -lwinmm -Wl,--enable-stdcall-fixup -Wl,--kill-at
echo "built build/dinput8.dll - copy it into the game folder"

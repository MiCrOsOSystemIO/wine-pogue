#!/bin/bash
# Cross-compiles windows.exe and graphics.exe, for 64 and 32 bit (needs scripts/build-wine.sh first, for the build image
# and Wine's Vulkan header).
set -euo pipefail
source "$(dirname "$0")/../../scripts/common.sh"
[ -f "$BUILD/src/wine/include/wine/vulkan.h" ] || die "build Wine first (scripts/build-wine.sh)"
mkdir -p "$BUILD/tests/overlay"
cp "$REPO"/tests/overlay/*.c "$BUILD/tests/overlay/"
docker run --rm -u "$(id -u):$(id -g)" -v "$BUILD:/build" -w /build/tests/overlay wine-pogue-build bash -c '
    set -e
    mkdir -p include && cp -r /build/src/wine/include/wine include/   # only wine/vulkan.h: the rest is MinGW'"'"'s own
    for t in x86_64:64 i686:32; do
        cc="${t%:*}-w64-mingw32-gcc -O1 -Wall"
        $cc -o "windows${t#*:}.exe" windows.c -lgdi32 -luser32
        $cc -idirafter include -o "graphics${t#*:}.exe" graphics.c graphics8.c graphics9.c -lgdi32 -luser32 -lopengl32 -luuid -ldxguid
    done'
info "built windows and graphics (64 and 32 bit) in $BUILD/tests/overlay"

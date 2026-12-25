#!/bin/bash
# Builds tests/linker/linker.c for 64- and 32-bit into the build folder's tests/linker.
set -euo pipefail
source "$(dirname "$0")/../../scripts/common.sh"
OUT="$BUILD/tests/linker"
mkdir -p "$OUT"
docker run --rm -u "$(id -u):$(id -g)" -v "$REPO/tests/linker:/src:ro" -v "$OUT:/out" -w /src wine-pogue-build bash -c '
  x86_64-w64-mingw32-gcc -O2 -Wall -Werror -o /out/linker64.exe linker.c &&
  i686-w64-mingw32-gcc -O2 -Wall -Werror -o /out/linker32.exe linker.c'
info "Built $OUT/linker64.exe and linker32.exe"

#!/bin/bash
# Builds tests/galaxy/galaxy.c for 64- and 32-bit into the build folder's tests/galaxy.
set -euo pipefail
source "$(dirname "$0")/../../scripts/common.sh"
OUT="$BUILD/tests/galaxy"
mkdir -p "$OUT"
docker run --rm -u "$(id -u):$(id -g)" -v "$REPO/tests/galaxy:/src:ro" -v "$OUT:/out" -w /src wine-pogue-build bash -c '
  x86_64-w64-mingw32-gcc -O2 -Wall -Werror -o /out/galaxy64.exe galaxy.c &&
  i686-w64-mingw32-gcc -O2 -Wall -Werror -o /out/galaxy32.exe galaxy.c'
info "Built $OUT/galaxy64.exe and galaxy32.exe"

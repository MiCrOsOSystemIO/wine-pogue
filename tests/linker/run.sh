#!/bin/bash
# Runs the shader linker's test, 64- and 32-bit, in a throwaway Wine prefix (never the shared one). Exit status 0 means every check passed.
set -uo pipefail
source "$(dirname "$0")/../../scripts/common.sh"
[ -x "$WINE_ROOT/bin/wine" ] || die "patched Wine not found in $WINE_ROOT"
[ -f "$BUILD/tests/linker/linker64.exe" ] || die "build the test first: tests/linker/build.sh"
TMP="$(mktemp -d)"
trap 'cd /; wineserver -k 2>/dev/null; rm -rf "${TMP:?}"' EXIT
export WINEPREFIX="$TMP/prefix" PATH="$WINE_ROOT/bin:$PATH" WINEDEBUG="${WINEDEBUG:--all}" WINEDLLOVERRIDES="mscoree,mshtml=d;winemenubuilder.exe=d"
wineboot -i >/dev/null 2>&1; wineserver -w
RC=0
for bits in 64 32; do
  echo "$bits-bit:"
  timeout 60 wine "$BUILD/tests/linker/linker$bits.exe" || RC=1
done
exit $RC

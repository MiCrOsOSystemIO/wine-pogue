#!/bin/bash
# Runs the offline Galaxy's test for the SDK versions whose interfaces differ, 64- and 32-bit, in a throwaway Wine prefix
# (never the shared one). Exit status 0 means every check passed.
set -uo pipefail
source "$(dirname "$0")/../../scripts/common.sh"
[ -x "$WINE_ROOT/bin/wine" ] || die "patched Wine not found in $WINE_ROOT"
[ -f "$BUILD/tests/galaxy/galaxy64.exe" ] || die "build the test first: tests/galaxy/build.sh"
TMP="$(mktemp -d)"
trap 'cd /; wineserver -k 2>/dev/null; rm -rf "${TMP:?}"' EXIT
export WINEPREFIX="$TMP/prefix" PATH="$WINE_ROOT/bin:$PATH" WINEDEBUG="${WINEDEBUG:-err+all}" WINE_UWP_GOG_DIR="$TMP/gog" WINE_UWP_GOG_LAN=0
export WINEDLLOVERRIDES="mscoree,mshtml=d;winemenubuilder.exe=d"
wineboot -i >/dev/null 2>&1; wineserver -w
RC=0
for bits in 64 32; do
  dll=Galaxy64.dll; [ $bits = 32 ] && dll=Galaxy.dll
  for sdk in 1.139.2 1.144.1 1.148.3 1.152.1 1.152.6 1.152.10 1.152.11; do
    dir="$TMP/$bits-$sdk"; mkdir "$dir"
    cp "$BUILD/tests/galaxy/galaxy$bits.exe" "$dir/galaxy.exe"
    { cat "$dir/galaxy.exe"; printf '\0%s.0\0%32s' "$sdk" ''; } > "$dir/$dll"   # only its version text is read
    IFS=. read -r _ minor patch <<< "$sdk"
    echo "SDK $sdk, $bits-bit:"
    ( cd "$dir" && timeout 30 wine galaxy.exe "$minor" "$patch" ) || RC=1
  done
done
exit $RC

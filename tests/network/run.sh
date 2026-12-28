#!/bin/bash
# What an app reaches with WINE_UWP_NET=lan, with WINE_UWP_BLOCK_NET=1 and without them, 64- and 32-bit, in a network made for it (net.sh) and a throwaway
# Wine prefix; then three apps of one prefix at once, one with each. Exit status 0 means every check passed.
set -uo pipefail
source "$(dirname "$0")/../../scripts/common.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
if [ "${1:-}" != --in ]; then
    [ -x "$WINE_ROOT/bin/wine" ] || die "patched Wine not found in $WINE_ROOT"
    [ -f "$BUILD/tests/network/lan64.exe" ] || die "build the test first: tests/network/build.sh"
    TMP="$(mktemp -d)"
    trap 'cd /; rm -rf "${TMP:?}"' EXIT
    env -u DISPLAY -u WAYLAND_DISPLAY -u WINE_UWP_BLOCK_NET -u WINE_UWP_NET -u WINE_UWP_OFFLINE TMP="$TMP" "$HERE/net.sh" "$TMP/log" "$HERE/run.sh" --in
    exit
fi
export WINEPREFIX="$TMP/prefix" PATH="$WINE_ROOT/bin:$PATH" WINEDEBUG="${WINEDEBUG:--all}" WINEDLLOVERRIDES="mscoree,mshtml=d;winemenubuilder.exe=d" WINE_NO_RUNTIME_DOWNLOADS=1
trap 'wineserver -k 2>/dev/null' EXIT
RC=0
test() { local net="$1" bits="$2" block=0; shift 2; [ "$net" != none ] || block=1; WINE_UWP_NET="$net" WINE_UWP_BLOCK_NET=$block WINE_UWP_NET_FAIL_MS=0 timeout 120 wine "$BUILD/tests/network/lan$bits.exe" "$net" "$@"; }
wineboot -i >/dev/null 2>&1; wineserver -w; : > "$TMP/log"
for bits in 64 32; do echo "local networks only, $bits-bit:"; test lan $bits || RC=1; done
grep OUTSIDE "$TMP/log" && { echo "FAIL something was sent outside"; RC=1; }
wineserver -w; : > "$TMP/log"
for bits in 64 32; do echo "this computer only, $bits-bit:"; test none $bits || RC=1; done
grep -aE 'OUTSIDE|DNS|HTTP' "$TMP/log" && { echo "FAIL something left this computer"; RC=1; }
for bits in 64 32; do echo "everything, $bits-bit:"; test open $bits || RC=1; done
grep -q OUTSIDE "$TMP/log" && grep -q DNS "$TMP/log" || { echo "FAIL the far side saw nothing"; RC=1; }
echo "both at once:"
test lan 64 one & test none 64 one & test open 32 one || RC=1
wait %1 || RC=1; wait %2 || RC=1
exit $RC

#!/bin/bash
# Opens windows of every kind in a throwaway Wine prefix (never the shared one), removed afterwards unless given:
# tests/overlay/run.sh [keep-prefix-dir]. A program must see the same sizes, places and styles with our title bar as
# without (WINE_OVERLAY_BAR=0), and each graphics interface there is must draw 200 frames in a window and full screen.
# Exit status 0 means every check passed. It opens many windows for a moment: use a display of its own (Xvfb).
set -uo pipefail
source "$(dirname "$0")/../../scripts/common.sh"
[ -x "$WINE_ROOT/bin/wine" ] || die "patched Wine not found in $WINE_ROOT"
EXES="$BUILD/tests/overlay"
[ -f "$EXES/windows64.exe" ] || die "build the tests first: tests/overlay/build.sh"
TMP="${1:-$(mktemp -d)}"
mkdir -p "$TMP"
export WINEPREFIX="$TMP/prefix" WINEARCH=win64 PATH="$WINE_ROOT/bin:$PATH"
export WINEDLLOVERRIDES="mscoree,mshtml,winemenubuilder.exe=d" WINEDEBUG="${WINEDEBUG:--all}"
KEEP="${1:-}"
over() { wineserver -k 2>/dev/null; [ -n "$KEEP" ] || { cd / && rm -rf "${TMP:?}"; }; }
trap over EXIT   # also when it is cut short
trap 'exit 143' HUP INT TERM
[ -d "$WINEPREFIX" ] || { info "Creating a test prefix in $WINEPREFIX"; wineboot -i >/dev/null 2>&1; wineserver -w; }
cd "$EXES" || exit 1
RC=0
check() { if [ "$1" = 0 ]; then echo "ok      $2"; else echo "FAILED  $2"; RC=1; fi; }
seen() { WINE_OVERLAY_BAR="$1" timeout 60 wine "$2" "$3" 3 2>/dev/null | tr -d '\r' | grep -E '^(shown|later|size)' | sort -u; }
for bits in 64 32; do
    for kind in resizable fixed small narrow closeonly noclose splash nosysmenu tool modal layered rtl clientedge menu \
                hiddenowner owned dialog dialog-minimise dialog-taskbar dialog-plain dialog-second dialog-message tiny tiniest own maximised borderless dpi permonitor permonitorsmall dark coloured; do
        seen 1 "windows$bits.exe" "$kind" > "$TMP/with" & seen 0 "windows$bits.exe" "$kind" > "$TMP/without"; wait $!
        with="$(<"$TMP/with")"; without="$(<"$TMP/without")"
        [ -n "$with" ] && [ "$with" = "$without" ]; check $? "$bits-bit $kind window"
        [ "$with" = "$without" ] || diff <(echo "$without") <(echo "$with")
    done
    for api in gdi ddraw7 d3d8 d3d9 d3d10 d3d11 d3d11flip d3d12 opengl vulkan; do
        [ "$bits$api" = 64d3d8 ] && continue   # there is no 64-bit Direct3D 8
        for mode in window borderless; do
            out="$(timeout 60 wine "graphics$bits.exe" "$api" "$mode" 200 2>/dev/null)"
            grep -q '^frames 200' <<< "$out"; check $? "$bits-bit $api $mode $(grep -o 'failed.*' <<< "$out" | tr -d '\r')"
        done
    done
done
exit $RC

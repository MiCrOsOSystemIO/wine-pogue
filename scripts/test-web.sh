#!/bin/bash
# Runs the web tests: every webengine/tests/t_*.py and t_*.sh, each with an Electron of your choice.
# A test gets, in its environment:
#   WINE_UWP_ELECTRON   the Electron folder to test (pogueweb.dll takes this one too)
#   WEB_TEST_WINE       a runner folder (bin/wine) for tests that start Windows programs
#   WEB_TEST_DIR        an empty folder of its own for its prefix and files (removed afterwards)
#   XDG_*, HOME         inside that folder, and a virtual display of its own: nothing reaches the desktop or the user's files
# It passes when it exits with 0; 77 means it can't run here (said, and not counted as passed).
# Usage: scripts/test-web.sh [--electron FOLDER] [--wine FOLDER] [--jobs N] [NAME...]
set -euo pipefail
source "$(dirname "$0")/common.sh"
ELECTRON="$WINE_ROOT/share/wine/electron" WINE="$WINE_ROOT" JOBS=2 LIMIT=300 NAMES=()
while [ $# -gt 0 ]; do
    case "$1" in
        --electron) ELECTRON="$(realpath "$2")"; shift ;;
        --wine) WINE="$(realpath "$2")"; shift ;;
        --jobs) JOBS="$2"; shift ;;
        -*) die "usage: $0 [--electron FOLDER] [--wine FOLDER] [--jobs N] [NAME...]" ;;
        *) NAMES+=("$1") ;;
    esac
    shift
done
[ -x "$ELECTRON/electron" ] || die "no Electron in $ELECTRON"
[ -x "$WINE/bin/wine" ] || die "no Wine in $WINE"
command -v xvfb-run >/dev/null || die "xvfb-run is required"
TESTS=()
for t in "$REPO"/webengine/tests/t_*; do
    [ -f "$t" ] || continue
    name="$(basename "$t")"; name="${name%.*}"
    [ ${#NAMES[@]} = 0 ] || [[ " ${NAMES[*]} " == *" $name "* ]] || continue
    TESTS+=("$t")
done
[ ${#TESTS[@]} -gt 0 ] || die "no web tests found in webengine/tests"
OUT="$(mktemp -d "$BUILD/web-tests.XXXXXX")"   # on disk: /tmp is memory
trap 'chmod -R u+rwX "$OUT" 2>/dev/null; rm -rf "$OUT"' EXIT
run_one() {
    local t="$1" name dir rc=0
    name="$(basename "$t")"; name="${name%.*}"; dir="$OUT/$name"
    mkdir -p "$dir"/{home,run,data,cache,config,work}; chmod 700 "$dir/run"
    local cmd=("$t"); case "$t" in *.py) cmd=(python3 "$t") ;; *.sh) cmd=(bash "$t") ;; esac
    env -u WAYLAND_DISPLAY -u DISPLAY WINE_UWP_ELECTRON="$ELECTRON" WEB_TEST_WINE="$WINE" WEB_TEST_DIR="$dir/work" HOME="$dir/home" \
        XDG_RUNTIME_DIR="$dir/run" XDG_DATA_HOME="$dir/data" XDG_CACHE_HOME="$dir/cache" XDG_CONFIG_HOME="$dir/config" XDG_SESSION_TYPE=x11 \
        WINE_NO_RUNTIME_DOWNLOADS=1 timeout -k 10 "$LIMIT" xvfb-run -a -s "-screen 0 1280x800x24" "${cmd[@]}" > "$dir.log" 2>&1 || rc=$?
    echo "$rc" > "$dir.rc"
    case "$rc" in 0) echo "  passed   $name" ;; 77) echo "  skipped  $name: $(tail -n 1 "$dir.log")" ;; *) echo "  FAILED   $name ($rc)"; tail -n 25 "$dir.log" | sed 's/^/    /' ;; esac
}
export -f run_one; export OUT ELECTRON WINE LIMIT
info "${#TESTS[@]} web tests with Electron $(cat "$ELECTRON/version")"
printf '%s\0' "${TESTS[@]}" | xargs -0 -P "$JOBS" -I{} bash -c 'run_one "$1"' _ {}
failed=0 skipped=0
for f in "$OUT"/*.rc; do case "$(cat "$f")" in 0) ;; 77) skipped=$((skipped + 1)) ;; *) failed=$((failed + 1)) ;; esac; done
[ "$failed" = 0 ] || die "$failed of ${#TESTS[@]} web tests failed"
[ "$skipped" -lt ${#TESTS[@]} ] || die "every web test was skipped"
info "$((${#TESTS[@]} - skipped)) web tests passed, $skipped skipped"

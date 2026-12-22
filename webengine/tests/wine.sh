# source wine.sh: a new prefix in $WEB_TEST_DIR, offline, and run SECONDS PROGRAM...: fails when the program does
[ -n "$WEB_TEST_DIR" ] && [ -d "$WEB_TEST_DIR" ] && [ ! -e "$WEB_TEST_DIR/prefix" ] && [ ! -L "$WEB_TEST_DIR/prefix" ] ||
  { echo "refused: WEB_TEST_DIR has to be a folder for this test alone, without a prefix in it (scripts/test-web.sh makes one)"; exit 97; }
export WINEPREFIX="$WEB_TEST_DIR/prefix" WINEDLLOVERRIDES="mscoree=d;mshtml=d;winedbg.exe=d" WINEDEBUG=-all WINE_UWP_BLOCK_NET=${WINE_UWP_BLOCK_NET-1}
trap '"$WEB_TEST_WINE/bin/wineserver" -k' EXIT; trap 'exit 143' TERM INT HUP
cd "$WEB_TEST_DIR"; "$WEB_TEST_WINE/bin/wineboot" -i >/dev/null 2>&1; "$WEB_TEST_WINE/bin/wineserver" -w
export WINEDEBUG=err+all,fixme-all,warn+webengine; bad=0
run() { echo "== ${*:2}"; timeout -k 3 "$1" "$WEB_TEST_WINE/bin/wine" "${@:2}" || { echo "failed ($?)"; bad=1; }; }

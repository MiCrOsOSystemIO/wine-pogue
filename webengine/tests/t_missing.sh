#!/bin/bash
# a runner without Electron: with nothing to fetch it with the page stays empty and nothing hangs; else it is fetched and the page shows
H="$(cd "$(dirname "$0")" && pwd)"; if [ -e "$WEB_TEST_WINE/share/wine/electron" ]; then     # a copy without its own, of links
  cp -al "$WEB_TEST_WINE" "$WEB_TEST_DIR/wine" 2>/dev/null || { echo "this Wine has Electron inside, and is on another disk than the tests"; exit 77; }
  rm -rf "$WEB_TEST_DIR/wine/share/wine/electron"; L="$(readlink -f "$WEB_TEST_WINE/share/wine/webengine")"; rm -rf "$WEB_TEST_DIR/wine/share/wine/webengine"; ln -s "$L" "$WEB_TEST_DIR/wine/share/wine/webengine"; WEB_TEST_WINE="$WEB_TEST_DIR/wine"
fi
bash "$H/programs.sh" wc || exit; source "$H/wine.sh"; export TEST_ELECTRON="$(realpath "$WINE_UWP_ELECTRON")"; unset WINE_UWP_ELECTRON
export XDG_DATA_HOME="$WEB_TEST_DIR/data"; mkdir -p "$XDG_DATA_HOME"
cat > "$WEB_TEST_DIR/tool.py" <<'P'
import os, time     # stands for uwptool.py fetch-electron
print("  42.0%", flush=True); time.sleep(2); e = os.environ['TEST_ELECTRON']; v = open(e + '/version').read().strip().lstrip('v')
d = os.environ['XDG_DATA_HOME'] + '/wine-pogue/electron/' + v + '-' + ('arm64' if os.uname().machine == 'aarch64' else 'x64'); os.makedirs(os.path.dirname(d), exist_ok=True); os.symlink(e, d); print("ELECTRON\t" + v + "\t" + d)
P
for a in x86_64 i686; do
  echo "== wc-$a.exe without Electron"; rm -rf "$XDG_DATA_HOME/wine-pogue"
  s=$SECONDS; WINE_NO_RUNTIME_DOWNLOADS=1 timeout -k 3 40 "$WEB_TEST_WINE/bin/wine" wc-$a.exe m; r=$?
  [ $r = 1 ] && [ $((SECONDS - s)) -lt 30 ] || { echo "FAIL the program should go on without its page ($r, $((SECONDS - s)) s)"; bad=1; }
  WINE_UWP_TOOL="$WEB_TEST_DIR/tool.py" run 60 wc-$a.exe m
done; exit $bad

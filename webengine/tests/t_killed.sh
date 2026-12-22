#!/bin/bash
# the helper dies: the app is told, the page comes back twice, and the third time only when the app opens one again
H="$(cd "$(dirname "$0")" && pwd)"; bash "$H/programs.sh" wc || exit; source "$H/wine.sh"
for a in x86_64 i686; do
  : > "$WEB_TEST_DIR/killed"; run 100 wc-$a.exe k > "$WEB_TEST_DIR/killed" 2>&1 & t=$!; n=0
  while kill -0 $t 2>/dev/null; do
    c=$(grep -ac KILL "$WEB_TEST_DIR/killed")
    if [ "$c" -gt $n ]; then n=$c; sleep 0.7
      for p in /proc/[0-9]*; do tr '\0' ' ' 2>/dev/null < "$p/cmdline" | grep -F -- "--user-data-dir=$WINEPREFIX/" | grep -qv -- --type= && kill -9 "${p#/proc/}"; done 2>/dev/null; fi
    sleep 0.25; done
  cat "$WEB_TEST_DIR/killed"; grep -q " 0 failed" "$WEB_TEST_DIR/killed" && [ $n = 3 ] || bad=1
done; exit $bad

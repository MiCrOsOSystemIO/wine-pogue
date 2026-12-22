#!/bin/bash
# mshtml on the web engine: an HTML application checks scripts of both languages, styles, frames, events, editing and requests
H="$(cd "$(dirname "$0")" && pwd)"; source "$H/wine.sh"; export WINEDLLOVERRIDES="mscoree=d;winedbg.exe=d"
cp -r "$H/mshtml" "$WINEPREFIX/drive_c/web"
for dir in system32 syswow64; do
    [ -f "$WINEPREFIX/drive_c/windows/$dir/mshta.exe" ] || { echo "no $dir"; continue; }
    rm -f "$WINEPREFIX/drive_c/mshtml.txt"
    run 60 "C:\\windows\\$dir\\mshta.exe" 'C:\web\test.hta'
    cat "$WINEPREFIX/drive_c/mshtml.txt"; grep -q "^all passed" "$WINEPREFIX/drive_c/mshtml.txt" || bad=1
done
exit $bad

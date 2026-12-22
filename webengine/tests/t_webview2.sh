#!/bin/bash
# Wine's WebView2 runtime through Microsoft's own loaders, which are not ours to ship: WEBVIEW2_LOADERS is a folder with
# x64.dll and x86.dll (WebView2Loader.dll of any program)
H="$(cd "$(dirname "$0")" && pwd)"; L="${WEBVIEW2_LOADERS:-$H/../../build/webengine/test/ldr}"
[ -f "$L/x64.dll" ] || { echo "no WebView2Loader.dll copies in WEBVIEW2_LOADERS"; exit 77; }; L="$(realpath "$L")"
bash "$H/programs.sh" rt || exit; source "$H/wine.sh"
run 60 rt-x86_64.exe "Z:$L/x64.dll"; run 60 rt-i686.exe "Z:$L/x86.dll"; exit $bad

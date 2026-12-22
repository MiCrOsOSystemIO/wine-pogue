#!/bin/bash
# programs.sh NAME...: builds src/NAME.c for 64-bit and 32-bit Windows into $WEB_TEST_DIR, in the container Wine is built in; 77: can't here
source "$(dirname "$0")/../../scripts/common.sh" >/dev/null; S="$(cd "$(dirname "$0")/src" && pwd)"; O="$(realpath "$WEB_TEST_DIR")"
I="$BUILD/src/wine/include"; G="$BUILD/obj/wine/include"
{ command -v docker && docker image inspect wine-pogue-build; } >/dev/null 2>&1 || { echo "no build container (scripts/build-wine.sh makes it)"; exit 77; }
[ -f "$I/wine/uwpweb.h" ] && [ -f "$G/webview2.h" ] || { echo "no Wine build with the web engine"; exit 77; }
mkdir -p "$O/h/wine"; cp "$I/wine/uwpweb.h" "$O/h/wine/"; cp "$G"/{webview2,eventtoken}.h "$O/h/"
docker run --rm -u "$(id -u):$(id -g)" -v "$S:/src:ro" -v "$O:/out" wine-pogue-build bash -c '
for n in "$@"; do for a in x86_64 i686; do u=; grep -q wmain /src/$n.c && u=-municode
  $a-w64-mingw32-gcc -O1 -w $u -I/out/h -o /out/$n-$a.exe /src/$n.c -lole32 -loleaut32 -luser32 -lgdi32 -lshlwapi -luuid -lws2_32 -limm32 -lcomdlg32 || exit 1; done; done' _ "$@"

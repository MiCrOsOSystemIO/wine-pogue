#!/bin/bash
# input methods, touch, dragging, the file window, sign-in, permissions, and that nothing leaves the computer offline
H="$(cd "$(dirname "$0")" && pwd)"; ln -sf "$H/src/wv.c" "$WEB_TEST_DIR/" ; bash "$H/programs.sh" wc || exit; source "$H/wine.sh"
for a in x86_64 i686; do run 60 wc-$a.exe; done; exit $bad

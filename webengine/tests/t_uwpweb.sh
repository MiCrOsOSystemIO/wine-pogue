#!/bin/bash
# web views as apps' code uses them (uwpweb.dll), 64-bit and 32-bit
H="$(cd "$(dirname "$0")" && pwd)"; bash "$H/programs.sh" wv || exit; WINE_UWP_BLOCK_NET=0; source "$H/wine.sh"
for a in x86_64 i686; do for p in a b; do run 140 wv-$a.exe $p; done; done; exit $bad

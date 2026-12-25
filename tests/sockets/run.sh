#!/bin/bash
# Runs sockets.exe in the wine-pogue prefix (needs build-wine.sh done)
TEST_PREFIX="${PREFIX:-}"
source "$(dirname "$0")/../../scripts/common.sh"
PREFIX="${TEST_PREFIX:-$PREFIX}"
export WINEPREFIX="$PREFIX" PATH="$WINE_ROOT/bin:$PATH" WINEDEBUG="${WINEDEBUG:--all}"
wine "$(dirname "$0")/sockets.exe"

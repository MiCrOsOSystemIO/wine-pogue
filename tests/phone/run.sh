#!/bin/bash
# Tests wine-pogue's Windows Phone runtime (phone/) with two small apps (phonetest.cs), packed as the .xap files of an
# XNA game and a Silverlight app and started by scripts/test-run.sh, with the build as a runner. Everything is in a
# folder of its own, removed afterwards; no sound is heard. Needs a display (or runs in a headless gamescope) and the .NET SDK.
# Usage: tests/phone/run.sh. Exit status 0 means every check passed.
set -uo pipefail
source "$(dirname "$0")/../../scripts/common.sh"
PHONE="$BUILD/phone/out" LIB="$BUILD/clr/ref/runtimes/win-x64/lib/netcoreapp3.1" OUT="$BUILD/tests/phone"
CORE="$BUILD/clr/ref/runtimes/win-x64/native/System.Private.CoreLib.dll"
[ -f "$PHONE/WinePogue.XapHost.exe" ] || die "build the phone runtime first: scripts/build-phone.sh"
CSC="$(ls -d /usr/lib/dotnet/sdk/*/Roslyn/bincore/csc.dll "$HOME"/.dotnet/sdk/*/Roslyn/bincore/csc.dll 2>/dev/null | tail -1 || true)"
[ -n "$CSC" ] || die "the .NET SDK (dotnet, for its C# compiler) is needed"
mkdir -p "$OUT"
refs=("-r:$CORE")
for f in "$LIB"/*.dll; do case "$f" in */System.Windows.dll|*/WindowsBase.dll|*/System.Runtime.WindowsRuntime*) ;; *) refs+=("-r:$f") ;; esac; done
for f in System.Windows Microsoft.Xna.Framework Microsoft.Phone; do refs+=("-r:$PHONE/$f.dll"); done
dotnet "$CSC" -nologo -noconfig -nostdlib -target:library -nowarn:1701,1702 -out:"$OUT/phonetest.dll" "${refs[@]}" \
    "$REPO/tests/phone/phonetest.cs" || die "could not compile the test apps"

TMP="$(mktemp -d)"
trap 'rm -rf "${TMP:?}"' EXIT
export UWP_DATA_DIR="$TMP/data" UWP_WINE_ROOT="$WINE_ROOT" WINE_CORE_WINDOWED=1
mkdir -p "$UWP_DATA_DIR/frameworks" && cp -r "$BUILD/clr/store/clr" "$UWP_DATA_DIR/frameworks/"   # no download again
if command -v gamescope >/dev/null; then HEADLESS=(env -u WAYLAND_DISPLAY gamescope --backend headless -W 480 -H 800 -w 480 -h 800 --)
else HEADLESS=(xvfb-run -a -s "-screen 0 480x800x24"); fi
# never the computer's own speakers: ALSA's null device, and for one run no device at all
export PIPEWIRE_REMOTE=none PULSE_SERVER=unix:/nonexistent
printf 'pcm.!default { type null }\nctl.!default { type null }\n' > "$TMP/silent.conf"
RC=0
for app in XnaTest:XNA:0 XnaTest:XNA:1 SilverlightTest:Silverlight:0; do
    IFS=: read -r type runtime nosound <<< "$app"
    export PHONETEST_NO_SOUND=$nosound ALSA_CONFIG_PATH="$TMP/silent.conf"
    [ $nosound = 1 ] && export ALSA_CONFIG_PATH=/nonexistent
    python3 -I - "$OUT/phonetest.dll" "$TMP/$type.xap" "$type" "$runtime" <<'PY'
import base64, sys, zipfile
dll, out, name, runtime = sys.argv[1:]
with zipfile.ZipFile(out, "w") as z:
    z.write(dll, "phonetest.dll")
    z.writestr("ApplicationIcon.png", base64.b64decode(
        "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg=="))
    z.writestr("AppManifest.xaml", '<Deployment xmlns="http://schemas.microsoft.com/client/2007/deployment" '
               'EntryPointAssembly="phonetest" EntryPointType="%s" RuntimeVersion="4.7.50308.0" />' % name)
    z.writestr("WMAppManifest.xml", '<Deployment xmlns="http://schemas.microsoft.com/windowsphone/2009/deployment" '
               'AppPlatformVersion="7.1"><App xmlns="" ProductID="{5f0b8bde-7c86-4c62-9d1c-2b1a0b6a8e42}" Title="%s" '
               'RuntimeType="%s" Version="1.0.0.0" Publisher="wine-pogue"><IconPath>ApplicationIcon.png</IconPath>'
               '<Tasks><DefaultTask Name="_default" /></Tasks></App></Deployment>' % (name, runtime))
PY
    rm -f "$OUT/$type.log"; touch "$TMP/started"
    info "$type$([ $nosound = 1 ] && echo " (no sound device)")"
    WINEPREFIX="$UWP_DATA_DIR/prefix" timeout 200 "${HEADLESS[@]}" timeout 180 "$REPO/scripts/test-run.sh" "$TMP/$type.xap" 90 > "$OUT/$type.out" 2>&1
    log="$(find "$UWP_DATA_DIR/logs" -name "run-*$type*.log" -newer "$TMP/started" 2>/dev/null | head -1)"   # this run's
    [ -n "$log" ] && cp "$log" "$OUT/$type.log"
    grep -aE "^(ok|FAIL) |checks? ?(passed|\(s\))|^phone: " "$OUT/$type.log" 2>/dev/null | sed 's/^/  /'
    grep -aq "^all checks passed" "$OUT/$type.log" 2>/dev/null || { RC=1; info "$type FAILED (output in $OUT/$type.log)"; }
done
WINEPREFIX="$UWP_DATA_DIR/prefix" "$WINE_ROOT/bin/wineserver" -k 2>/dev/null
[ $RC = 0 ] && info "all phone tests passed" || info "some phone tests FAILED"
exit $RC

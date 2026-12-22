#!/bin/bash
# Builds wine-pogue's Wine for ARM64 (aarch64) Linux, and what its runner needs besides, on an x86-64 computer.
# Usage: scripts/build-wine-arm64.sh [-j jobs]     then: scripts/make-runner.sh --arm64 OUTPUT_DIR
# Cross-compiles build/arm64/src/wine (a copy of build/src/wine-patched: the tag and every patch) in
# docker/Dockerfile.wine-arm64: the Unix side for aarch64 Linux, the PE side with llvm-mingw (build/arm64/llvm-mingw)
# for aarch64 and ARM64EC (x64 apps, with FEX), i386 (x86 apps, with FEX) and arm (32-bit ARM apps, with wowarmhw's
# JIT, scripts/build-dynarmic-arm64.sh). Wine's build tools come from the x86-64 build (build/obj/wine,
# scripts/build-wine.sh: run that first). Installs into build/arm64/wine-root, with FFmpeg in winedmo and Electron's arm64
# build. DXVK and OpenAL Soft are built as ARM64X DLLs; FEX, vkd3d-proton and two WinRT DLLs come from GE-Proton's aarch64
# build (GE_ARM64, common.sh).
set -euo pipefail
source "$(dirname "$0")/common.sh"
JOBS="$(nproc)"
[ "${1:-}" = "-j" ] && JOBS="$2"
export JOBS
A="$ARM64"
[ -x "$LLVM_MINGW/bin/aarch64-w64-mingw32-clang" ] || die "llvm-mingw is missing: unpack it into $LLVM_MINGW"
[ -x "$BUILD/obj/wine/tools/winebuild/winebuild" ] || die "the x86-64 build's tools are missing: run scripts/build-wine.sh"
[ -d "$GE_ARM64/files/lib/wine/aarch64-windows" ] || die "GE-Proton's aarch64 build is missing: unpack $GE_ARM64_VERSION-aarch64.tar.gz into $A/ge"
[ -f "$A/obj/dynarmic/libwowarmjit.a" ] || die "the aarch64 ARM JIT is missing: run scripts/build-dynarmic-arm64.sh"
"$REPO/scripts/build-ffmpeg.sh" --arm64 -j "$JOBS"
[ -f "$A/dxvk/d3d11.dll" ] && [ "$(cat "$A/dxvk/.commit" 2>/dev/null)" = "$DXVK_COMMIT" ] || "$REPO/scripts/build-dxvk.sh" --arm64
[ -f "$A/openal/openal32.dll" ] && [ "$(cat "$A/openal/.version" 2>/dev/null)" = "$OPENAL_VERSION" ] || "$REPO/scripts/build-openal.sh" --arm64
F="/build/arm64/obj/$(basename "$FFMPEG_ROOT_ARM64")"   # as the container sees it
# the patched source, without timestamps: only what changed is built again
mkdir -p "$A/src/wine"
rsync -rlc --exclude .git --exclude /dlls/wowarmhw/Makefile.in \
    "$BUILD/src/wine-patched/" "$A/src/wine/"
# Wine's version (wine-<tag>-pogue<N>) comes from the x86-64 source tree's git tag (build-wine.sh sets it)
ln -sfn ../../../src/wine/.git "$A/src/wine/.git"
# what differs on aarch64: wowarmhw for aarch64 with the aarch64 JIT
replace_if_changed() { if ! cmp -s "$1" "$2"; then cp "$1" "$2"; fi; }
sed -e 's/^ENABLE_ARCHS = x86_64$/ENABLE_ARCHS = aarch64/' -e 's|-L/build/obj/dynarmic|-L/build/arm64/obj/dynarmic|' \
    "$BUILD/src/wine-patched/dlls/wowarmhw/Makefile.in" > "$A/wowarmhw.Makefile.in"
replace_if_changed "$A/wowarmhw.Makefile.in" "$A/src/wine/dlls/wowarmhw/Makefile.in"
# the JIT is a library outside Wine's tree: link wowarmhw again when it changed
W="$A/obj/wine/dlls/wowarmhw/aarch64-windows/wowarmhw.dll"
[ ! -f "$W" ] || [ "$A/obj/dynarmic/libwowarmjit.a" -ot "$W" ] || rm -f "$W"
docker build -q -t wine-pogue-build-arm64 -f "$REPO/docker/Dockerfile.wine-arm64" "$REPO/docker" >/dev/null
mkdir -p "$A/obj/wine" "$A/obj/quickjs"
docker run --rm -u "$(id -u):$(id -g)" -v "$BUILD:/build" -v "$A/llvm-mingw:/opt/llvm-mingw:ro" -w /build/arm64/obj/wine \
    -e PATH=/opt/llvm-mingw/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin wine-pogue-build-arm64 bash -c "
    set -e
    Q=/build/arm64/obj/quickjs
    if [ ! -f \$Q/libqjs.a ]; then
        for f in dtoa libregexp libunicode quickjs; do
            aarch64-linux-gnu-gcc -O2 -fPIC -fvisibility=hidden -D_GNU_SOURCE -c /build/src/quickjs/\$f.c -o \$Q/\$f.o
        done
        aarch64-linux-gnu-ar rcs \$Q/libqjs.a \$Q/*.o
    fi
    if [ ! -f Makefile ] || [ /build/arm64/src/wine/configure -nt config.status ] || ! grep -q -- '$F/lib .*-lwinedmo_dl' config.status; then
        FFMPEG_CFLAGS='-I$F/include' \
        FFMPEG_LIBS='-L$F/lib -Wl,--exclude-libs,ALL -lavformat -lavcodec -lswscale -lswresample -lavutil -ldav1d -lwinedmo_dl -lz -lm -lpthread -ldl' \
            /build/arm64/src/wine/configure --host=aarch64-linux-gnu --with-wine-tools=/build/obj/wine \
            --enable-archs=arm64ec,aarch64,i386,arm arm_CFLAGS='-O2 -mfpu=neon-fp16' \
            --without-oss --without-gstreamer --with-ffmpeg > configure.log 2>&1 || { tail -30 configure.log; exit 1; }
        touch /build/arm64/src/wine/dlls/uwpweb/Makefile.in
    fi
    make -j$JOBS QUICKJS_CFLAGS=-I/build/src/quickjs QUICKJS_LIBS=\$Q/libqjs.a > make.log 2>&1 || { grep -E 'error|Error' make.log | head -40; exit 1; }
    make install DESTDIR=/build/arm64/wine-root QUICKJS_CFLAGS=-I/build/src/quickjs QUICKJS_LIBS=\$Q/libqjs.a > install.log 2>&1"
[ -f "$A/wine-root/usr/local/lib/wine/aarch64-unix/ntdll.so" ] || die "build finished but $A/wine-root has no Wine"
info "Adding Electron $ELECTRON_VERSION (web pages in apps)"
install_electron arm64 "$A/wine-root/usr/local/share/wine/electron"
install_webengine "$A/wine-root/usr/local/share/wine"
# the Windows Phone runtime is .NET assemblies, the same on every computer (scripts/build-phone.sh)
rm -rf "$A/wine-root/usr/local/share/wine/phone"
cp -a "$WINE_ROOT/share/wine/phone" "$A/wine-root/usr/local/share/wine/" || die "no Windows Phone runtime in $WINE_ROOT: run scripts/build-wine.sh"
info "aarch64 Wine installed in $A/wine-root: scripts/make-runner.sh --arm64 makes the runner"

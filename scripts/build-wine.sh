#!/bin/bash
# Builds Wine (WINE_TAG in common.sh) with the patches in patches/wine/ inside a Debian container and installs it to build/wine-root.
# Usage: scripts/build-wine.sh [-j jobs]
set -euo pipefail
source "$(dirname "$0")/common.sh"
JOBS="$(nproc)"
[ "${1:-}" = "-j" ] && JOBS="$2"
command -v docker >/dev/null || die "docker is required"

mkdir -p "$BUILD/src" "$BUILD/obj/wine"
if [ ! -d "$BUILD/src/wine/.git" ]; then
    info "Cloning $WINE_TAG"
    git clone --depth 1 --branch "$WINE_TAG" "$WINE_GIT" "$BUILD/src/wine"
fi
cd "$BUILD/src/wine"
# A tree from an older WINE_TAG (wine-pogue moved to a newer Wine): fetch the new tag and start again from it, unpatched
if [ "$(git rev-parse -q --verify "$WINE_TAG^{commit}" 2>/dev/null)" != "$(git rev-parse HEAD)" ]; then
    info "Switching the Wine source to $WINE_TAG"
    git rev-parse -q --verify "$WINE_TAG^{commit}" >/dev/null || git fetch -q --depth 1 origin tag "$WINE_TAG"
    git reset -q --hard && git clean -fdq && git checkout -q --detach "$WINE_TAG"
fi
# The patches are applied to a copy of the tag (build/src/wine-patched), and only the files whose content differs are
# copied into the source tree the build uses: files a change leaves alone keep their timestamps, so make rebuilds only
# what the changed patches touch. The source tree is updated only when it is unchanged since the last update (or the
# bare tag): edits made in it directly are built as they are, never overwritten.
tree_hash() {   # the git tree of a directory's working files, without touching its index
    local index; index="$(mktemp)"
    cp "$(git -C "$1" rev-parse --git-path index)" "$index" 2>/dev/null || true
    GIT_INDEX_FILE="$index" git -C "$1" add -A >/dev/null 2>&1 && GIT_INDEX_FILE="$index" git -C "$1" write-tree
    rm -f "$index"
}
PATCHED="$BUILD/src/wine-patched"
STAMP="$BUILD/src/wine-patched.tree"   # the tree the source was last updated to
[ -e "$PATCHED/.git" ] || git worktree add -q --detach "$PATCHED" HEAD
git -C "$PATCHED" reset -q --hard   # the last patches' changes first, or a checkout of a new Wine tag refuses
git -C "$PATCHED" clean -fdq
git -C "$PATCHED" checkout -q --detach "$(git rev-parse HEAD)"
for p in "$REPO"/patches/wine/*.patch; do git -C "$PATCHED" apply "$p" || die "patch failed: $p"; done
patches_hash > "$PATCHED.patches"   # what is in it, for build-wine-arm64.sh too
wanted="$(tree_hash "$PATCHED")"
current="$(tree_hash "$BUILD/src/wine")"
if [ "$current" = "$wanted" ]; then
    info "Wine source matches the patches"
    echo "$wanted" > "$STAMP"
elif [ "$current" = "$(git rev-parse 'HEAD^{tree}')" ] || [ "$current" = "$(cat "$STAMP" 2>/dev/null)" ]; then
    info "Updating the Wine source to the patches (changed files only)"
    rsync -rlc --delete --exclude=/.git "$PATCHED/" "$BUILD/src/wine/"
    echo "$wanted" > "$STAMP"
else
    info "Wine source has changes that are not in patches/wine: building it as it is"
    AS_IS=1
fi
rm -f "$BUILD/wine-root/patches"   # written again once this build is installed

# Wine's version (wine --version, winecfg) comes from git describe in the source tree: an annotated tag on the same
# commit, newer than Wine's own, makes it e.g. wine-12.0-rc1-pogue13
if [ "$(git describe HEAD 2>/dev/null)" != "wine-$RELEASE_VERSION" ]; then
    git -c user.name=wine-pogue -c user.email=wine-pogue@localhost tag -a -f "wine-$RELEASE_VERSION" -m "wine-pogue $RELEASE_VERSION" HEAD >/dev/null
fi

info "Building FFmpeg (once per version)"
"$REPO/scripts/build-ffmpeg.sh" -j "$JOBS"
FFMPEG_DIR="/build/obj/$(basename "$FFMPEG_ROOT")"   # as the container sees it

info "Building the build container"
docker build -q -t wine-pogue-build -f "$REPO/docker/Dockerfile.wine" "$REPO/docker" >/dev/null

info "Building the ARM JIT (dynarmic, for wowarmhw.dll)"
"$REPO/scripts/build-dynarmic.sh" -j "$JOBS"
# wowarmhw.dll links it as a static library, which make doesn't track
wowarmhw_dll="$BUILD/obj/wine/dlls/wowarmhw/x86_64-windows/wowarmhw.dll"
[ -e "$wowarmhw_dll" ] && [ "$BUILD/obj/dynarmic/libwowarmjit.a" -nt "$wowarmhw_dll" ] && rm -f "$wowarmhw_dll"
# objects made in another build container (another distribution, glibc or headers) are not reused: they could need a
# newer glibc than the container gives, or miss features its headers have
BUILD_ENV=$(cat "$REPO/docker/Dockerfile.wine" "$REPO"/docker/include/linux/*.h | sha256sum | cut -c1-16)
if [ "$(cat "$BUILD/obj/wine/.build-env" 2>/dev/null)" != "$BUILD_ENV" ]; then
    info "The build container changed: building Wine from the start"
    rm -rf "$BUILD/obj/wine" && mkdir -p "$BUILD/obj/wine"
    echo "$BUILD_ENV" > "$BUILD/obj/wine/.build-env"
fi
# nor does make track FFmpeg's headers and libraries: with another FFmpeg, winedmo's Unix side is built again
winedmo="$BUILD/obj/wine/dlls/winedmo"
if [ -d "$winedmo" ] && [ "$(cat "$winedmo/.ffmpeg" 2>/dev/null)" != "$(basename "$FFMPEG_ROOT")" ]; then
    rm -f "$winedmo"/winedmo.so "$winedmo"/unix*.o "$winedmo"/libavcodec/*.o "$winedmo"/media-converter/*.o
    basename "$FFMPEG_ROOT" > "$winedmo/.ffmpeg"
fi

info "Configuring and building Wine ($JOBS jobs; a first build takes a while)"
docker run --rm -u "$(id -u):$(id -g)" -v "$BUILD:/build" -w /build/obj/wine wine-pogue-build bash -c "
    set -e
    # 64-bit Wine with WoW64 (i386 PE DLLs in syswow64): 32-bit programs, such as most game installers, run too,
    # without any 32-bit libraries on the host; 32-bit ARM PE DLLs (sysarm32) for ARM apps, which wowarmhw runs. A build tree configured before (64-bit only) is configured again.
    # Configured again too when configure is newer (a new Wine version), or the tree was configured another way.
    # Audio and video are decoded by winedmo with FFmpeg (built by build-ffmpeg.sh), linked into winedmo.so as static
    # libraries with their symbols hidden: players need no FFmpeg or GStreamer of their own. --with-ffmpeg fails the
    # configure instead of leaving the decoders out. libwinedmo_dl loads the H.264 encoders' libraries (libva,
    # libopenh264) at run time, when one is used.
    if [ ! -f Makefile ] || ! grep -q -- '--enable-archs=i386,x86_64,arm' config.status || [ /build/src/wine/configure -nt config.status ] ||
       ! grep -q -- '--without-gstreamer --with-ffmpeg' config.status || ! grep -q -- 'arm_CFLAGS=-O2 -mfpu=neon-fp16' config.status || ! grep -q -- '$FFMPEG_DIR/lib .*-lwinedmo_dl' config.status; then
        # ARM PE DLLs without debug information (the host strip cannot take it out of ARM PE files), with NEON and half-float conversions as on
        # every Windows ARM device (FFmpeg has ARM code that needs it)
        FFMPEG_CFLAGS='-I$FFMPEG_DIR/include' \
        FFMPEG_LIBS='-L$FFMPEG_DIR/lib -Wl,--exclude-libs,ALL -lavformat -lavcodec -lswscale -lswresample -lavutil -ldav1d -lwinedmo_dl -lz -lm -lpthread -ldl' \
            /build/src/wine/configure --enable-archs=i386,x86_64,arm arm_CFLAGS='-O2 -mfpu=neon-fp16' --without-oss --without-gstreamer --with-ffmpeg > configure.log
    fi
    make -j$JOBS > make.log 2>&1 || { tail -30 make.log; exit 1; }
    make install DESTDIR=/build/wine-root > install.log 2>&1"
[ -x "$WINE_ROOT/bin/wine" ] || die "build finished but $WINE_ROOT/bin/wine is missing"
remove_old_web "$WINE_ROOT"
info "Adding Electron $ELECTRON_VERSION (web pages in apps)"
install_electron x64 "$WINE_ROOT/share/wine/electron"
install_webengine "$WINE_ROOT/share/wine"
info "Building the Windows Phone runtime (Silverlight and XNA apps, share/wine/phone)"
"$REPO/scripts/build-phone.sh" "$WINE_ROOT/share/wine/phone" || die "the Windows Phone runtime did not build"
info "Wine installed in $WINE_ROOT"
if [ -n "${AS_IS:-}" ]; then
    info "NOT a build of patches/wine: $BUILD/src/wine has other changes in it, or lacks some of the patches (compare it with $PATCHED)"
else
    cp "$PATCHED.patches" "$BUILD/wine-root/patches"
fi

# Shared settings for the wine-pogue scripts. Every path can be overridden from the environment.
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="${UWP_BUILD_DIR:-$REPO/build}"                        # sources, objects and installed builds (also where a release unpacks)
WINE_ROOT="${UWP_WINE_ROOT:-$BUILD/wine-root/usr/local}"   # patched Wine installed here (make install DESTDIR)
DXVK_DXGI="$BUILD/dxvk/dxgi.dll"                             # patched DXVK dxgi.dll
DXVK_D3D11="$BUILD/dxvk/d3d11.dll"                           # DXVK d3d11.dll: Wine's d3d11 needs Wine's dxgi
DXVK_D3D10CORE="$BUILD/dxvk/d3d10core.dll"                   # and d3d10core.dll, which Wine's d2d1 (XAML drawing) uses
DXVK32="$BUILD/dxvk32"                                       # the same three DLLs built for 32-bit (x86) apps
OPENAL64="$BUILD/openal"                                     # OpenAL Soft's openal32.dll for 64-bit apps (scripts/build-openal.sh)
OPENAL32="$BUILD/openal32"                                   # and for 32-bit apps
COMPONENTS="$BUILD/components"                               # d3d12, d3d12core, wintypes, windows.storage (from a release)
# wine-pogue was called wine-uwp until 12.0-rc1-pogue13: the first script run moves its data folder from
# ~/.local/share/wine-uwp (leaving wine-uwp linked to wine-pogue, for older builds, launchers and prefixes that name it)
# and renames its launchers. Pogue does the same.
migrate_wine_uwp() {
    local base="${XDG_DATA_HOME:-$HOME/.local/share}" old new l t f desktop
    old="$base/wine-uwp"; new="$base/wine-pogue"
    if [ -d "$old" ] && [ ! -L "$old" ] && [ ! -e "$new" ]; then
        mv "$old" "$new" 2>/dev/null || return 0
        ln -s wine-pogue "$old" 2>/dev/null || true
        # symbolic links that name the old folder (the prefixes' app data folders, kept versions)
        find "$new" -xdev -type l -lname "$old/*" 2>/dev/null | while IFS= read -r l; do
            t="$(readlink "$l")"; ln -sfn "$new/${t#"$old"/}" "$l"
        done
        echo "wine-uwp is now wine-pogue: moved $old to $new" >&2
    fi
    # launchers: wine-uwp-<package>.desktop -> wine-pogue-<package>.desktop (not Pogue's own, wine-uwp-gui*)
    desktop="$(xdg-user-dir DESKTOP 2>/dev/null || echo "$HOME/Desktop")"
    for f in "$base"/applications/wine-uwp-*.desktop "$desktop"/wine-uwp-*.desktop; do
        [ -f "$f" ] || continue
        case "${f##*/}" in wine-uwp-gui.desktop|wine-uwp-gui-*) continue ;; esac
        t="${f%/*}/wine-pogue-${f##*/wine-uwp-}"
        [ -e "$t" ] && { rm -f "$f"; continue; }
        sed -e "s#$old/#$new/#g" -e 's/run with wine-uwp)/run with wine-pogue)/' "$f" > "$t" && chmod +x "$t" && rm -f "$f"
    done
    rm -rf "${XDG_CACHE_HOME:-$HOME/.cache}/wine-uwp/js" 2>/dev/null
    rmdir "${XDG_CACHE_HOME:-$HOME/.cache}/wine-uwp" 2>/dev/null || true
}
[ -n "${UWP_DATA_DIR:-}" ] || migrate_wine_uwp
DATA="$(realpath -m "${UWP_DATA_DIR:-${XDG_DATA_HOME:-$HOME/.local/share}/wine-pogue}")"
PREFIX="${UWP_PREFIX:-$DATA/prefix}"                         # the Wine prefix the apps run in
LOGS="${UWP_LOGS:-$DATA/logs}"
APPS_DIR_NAME="UWP"                                          # apps are linked into C:\UWP\<package name> inside the prefix
FRAMEWORKS="$DATA/frameworks"   # framework packages (VCLibs, .NET Native, WinUI ...), one copy for every app
SOURCES="$DATA/apps"   # <package>.source: the package folder, its VCLibs package and its own prefix (empty: the shared one)
PACKAGES="$DATA/packages"   # apps set up from .appx/.msix files, unpacked: one folder per package name
VERSIONS="$DATA/versions"   # <package>/<version slot>/: versions kept apart (Pogue's version slots): source, data/
APPLICATIONS="${XDG_DATA_HOME:-$HOME/.local/share}/applications"   # where launchers go

WINE_TAG="wine-12.0-rc3"                                     # the upstream tag the patches apply to
POGUE_VERSION="19"                                           # wine-pogue's own version, a whole number: raise it by one for each GitHub release
RELEASE_VERSION="${WINE_TAG#wine-}-pogue$POGUE_VERSION"      # e.g. 12.0-rc1-pogue13: the release tag, and Wine's version as wine-12.0-rc1-pogue13
WINE_GIT="https://gitlab.winehq.org/wine/wine.git"
DXVK_COMMIT="83247ae03db742faee609d31619a86dcdbfe0a3e"     # DXVK v3.2.1
DXVK_GIT="https://github.com/doitsujin/dxvk.git"
# The ARM JIT in wowarmhw.dll (ARM apps): dynarmic, pristine in third_party/dynarmic (scripts/update-dynarmic.sh copies
# it from these commits; never edited by hand), our changes in patches/dynarmic/, built by scripts/build-dynarmic.sh.
# The externals' commits are the ones dynarmic's own submodules name at DYNARMIC_COMMIT.
DYNARMIC_GIT="https://github.com/azahar-emu/dynarmic.git"
DYNARMIC_COMMIT="a46601580d5512d324104f985b5f0209dc980ddc"
DYNARMIC_EXTERNALS="fmt:7b273fbb541c7c9058800bc613f4291274b2d26e mcl:5fc4beaf331037649b10625736b41365defb4f50 robin-map:054ec5ad67440fcd65e0497e5a27ef31f53fcc7f xbyak:8c0098b69f95d02dea47efcdd42ab5aa2d03c72d"
# OpenAL Soft (LGPL), built as openal32.dll / soft_oal.dll for games that import Creative's OpenAL without shipping it
OPENAL_VERSION="1.25.2"
OPENAL_URL="https://openal-soft.org/openal-releases/openal-soft-$OPENAL_VERSION.tar.bz2"
OPENAL_SHA256="1dbaac44e7579d5bc8847ca8db4b2e8b9fd3961041f35ee20def4958301e1089"
GE_PROTON_VERSION="GE-Proton11-19"
GECKO_VERSION="2.47.4"                                       # Wine Gecko (mshtml's HTML engine: WebView, WebView2), unpacked into share/wine/gecko
GECKO_URL="https://dl.winehq.org/wine/wine-gecko/$GECKO_VERSION"
GECKO_SHA256_x86_64="fd88fc7e537d058d7a8abf0c1ebc90c574892a466de86706a26d254710a82814"
GECKO_SHA256_x86="2cfc8d5c948602e21eff8a78613e1826f2d033df9672cace87fed56e8310afb6"
# Web pages in apps (WebView, WebView2, WebBrowser, Internet Explorer's control): Electron's official builds, whole and
# unmodified, run off-screen by Wine. In the runners' share/wine/electron; downloads.txt's electron/ lines can name a
# newer one, which uwptool.py fetch-electron puts into ~/.local/share/wine-pogue/electron/<version>-<arch>. Raised by
# scripts/update-electron.sh only (here, in downloads.txt and in uwptool.py together, after the web tests)
ELECTRON_VERSION="45.8.2"
ELECTRON_URL="https://github.com/electron/electron/releases/download"   # <this>/v<version>/electron-v<version>-linux-<arch>.zip
ELECTRON_SHA256_x64="fac4e412c83c71d4fe78c098aba46486db84e76e7511bce28dfe914ee2c737a3"
ELECTRON_SHA256_arm64="95495383472fad0dd0ad369db46ec53b59ec74b47ce44efc3f67011b8b31eecc"
# DOS games: wine-pogue's own DOSBox-X (scripts/build-dosbox-x.sh), DOSBOX_X_ASSET, published in DOWNLOADS_REPO as
# release DOSBOX_X_RELEASE (never as a wine-pogue release: it would become the repository's latest, which Pogue,
# Pogue and the README's links take to be Wine). win16rt downloads it into ~/.local/share/wine-pogue/dosbox-x;
# the build it knows is in its patch, and downloads.txt's dosbox-x line names the current one. A new build: raise
# DOSBOX_X_RELEASE's -pogueN, build, publish it there, then change downloads.txt's line (players get it within a day).
DOWNLOADS_REPO="geoffwoollams/wine-pogue-downloads"
DOSBOX_X_TAG="dosbox-x-v2026.12.01"
DOSBOX_X_COMMIT="9a9f97e98453ffc8fa5f270ad6a30b57c6f0a4fc"
DOSBOX_X_GIT="https://github.com/joncampbell123/dosbox-x.git"
DOSBOX_X_RELEASE="dosbox-x-2026.12.01-pogue6"                # the build, and its release tag in DOWNLOADS_REPO
DOSBOX_X_ASSET="wine-pogue-dosbox-x-x86_64.tar.xz"
FLUIDSYNTH_VERSION="2.6.4"
FLUIDSYNTH_URL="https://github.com/FluidSynth/fluidsynth/archive/refs/tags/v$FLUIDSYNTH_VERSION.tar.gz"
FLUIDSYNTH_SHA256="ee31ce876b17ab2d0e65f8f53269e99994e9b0621bf870dfdd1d2da750a10f9f"
# GeneralUser GS: its author asks that his download files are not linked to, so it travels in our own archive
SOUNDFONT_VERSION="2.0.3"
SOUNDFONT_FILE="GeneralUser-GS.sf2"
SOUNDFONT_URL="https://raw.githubusercontent.com/mrbumpy409/GeneralUser-GS/684543d5e5efaef08d02be50dcda8d552478fa60/GeneralUser-GS.sf2"
SOUNDFONT_SHA256="9575028c7a1f589f5770fccc8cff2734566af40cd26ed836944e9a5152688cfe"
SOUNDFONT_LICENSE_URL="https://raw.githubusercontent.com/mrbumpy409/GeneralUser-GS/684543d5e5efaef08d02be50dcda8d552478fa60/documentation/LICENSE.txt"
SOUNDFONT_LICENSE_SHA256="7b32efefdf95ce38a043799f0659853ddc00fbaa14d8c50f0aca16b9b8b405be"
# Web views: scripts written for current browsers are made into ES5 for Wine's jscript by Babel running in QuickJS
# (built into uwpweb's Unix side), and pages get polyfills (all MIT-licensed, pinned by hash)
QUICKJS_VERSION="0.18.0"                                     # QuickJS-ng
QUICKJS_URL="https://github.com/quickjs-ng/quickjs/archive/refs/tags/v$QUICKJS_VERSION.tar.gz"
QUICKJS_SHA256="28bcd89aa3683fd2a946537e5ce3f11cc46b5cbf3383c7561aaef3df5ff9f1dd"
# Audio and video decoding (winedmo): FFmpeg and dav1d (AV1), built by build-ffmpeg.sh as static libraries and linked
# into winedmo's Unix side, so players need no FFmpeg of their own and its library versions never have to match theirs
FFMPEG_COMMIT="9047fa1b084f76b1b4d065af2d743df1b40dfb56"     # FFmpeg 8.1
FFMPEG_URL="https://github.com/FFmpeg/FFmpeg/archive/$FFMPEG_COMMIT.tar.gz"
FFMPEG_SHA256="d77341a08192916d4e7a3c5ba2481097b42747be8d61a03d897a537e4973702a"
DAV1D_COMMIT="b546257f770768b2c88258c533da38b91a06f737"
DAV1D_URL="https://github.com/videolan/dav1d/archive/$DAV1D_COMMIT.tar.gz"
DAV1D_SHA256="c5b7428c3f5b28db0aee0c62f6ffb2b42f4b08e7be5ce49d7ad046aaf0dc151d"
# H.264 encoders, loaded only at run time (winedmo.so needs none of them): NVIDIA's codec headers (NVENC; FFmpeg loads
# the driver's library itself) and OpenH264's API headers (its library: the player's own libopenh264.so.8, or Cisco's
# build that first setup downloads, OPENH264_BINARY_* here and in downloads.txt). VA-API's headers come from the
# build container; libva is loaded at run time too.
NV_CODEC_HEADERS_TAG="n13.0.19.0"
NV_CODEC_HEADERS_URL="https://github.com/FFmpeg/nv-codec-headers/archive/refs/tags/$NV_CODEC_HEADERS_TAG.tar.gz"
NV_CODEC_HEADERS_SHA256="86d15d1a7c0ac73a0eafdfc57bebfeba7da8264595bf531cf4d8db1c22940116"
OPENH264_COMMIT="1bca62311e447fd9c39fc93de2c4b96cd5ce971c"   # OpenH264 2.7.0
OPENH264_HEADERS="codec_api.h:21f29b20c24f7c7946f2e243d0bc2532fb3542f6c28af338209477e70d9036c9
codec_app_def.h:a40581a24263866dca19911928f7bc4eb354ff78d9dd56dbf0f55fc4fd923726
codec_def.h:f974d269b5935e8dc7265b8bfc02f60e5185b4d6165d30541d2758a4506f1979
codec_ver.h:7064ce53c15b1ed4295740a01293865c3306c23845562fe40bb11c1cea481f36"
OPENH264_BINARY_URL="https://ciscobinary.openh264.org/libopenh264-2.7.0-linux64.8.so.bz2"
OPENH264_BINARY_SHA256="44ad0dd2c5af2bac84d26f89f2eb4e268708b8739323d15d33837f7221ce4980"
FFMPEG_ROOT="$BUILD/obj/ffmpeg-${FFMPEG_COMMIT:0:12}-${DAV1D_COMMIT:0:12}-enc2"   # where build-ffmpeg.sh installs them
# The aarch64 (ARM64 Linux) runner's own pieces, in build/arm64 (scripts/build-wine-arm64.sh, and --arm64 of build-dxvk.sh,
# build-openal.sh and build-ffmpeg.sh). Windows DLLs are ARM64X: one file for ARM64 programs and for x64 ones (ARM64EC,
# whose own x64 code FEX runs). FEX, vkd3d-proton, wintypes and windows.storage come from GE-Proton's aarch64 build, which may
# be another release than GE_PROTON_VERSION (it is downloaded by hand)
ARM64="$BUILD/arm64"
LLVM_MINGW="$ARM64/llvm-mingw"                               # llvm-mingw, unpacked here by hand
GE_ARM64_VERSION="GE-Proton11-17"
GE_ARM64="${GE_ARM64:-$ARM64/ge/$GE_ARM64_VERSION-aarch64}"
FFMPEG_ROOT_ARM64="$ARM64/obj/$(basename "$FFMPEG_ROOT")"
WEB_PACKAGES="@babel/standalone@7.29.17@60d01d1fd6ee5cbb4dde9b27b9a3cc6c528d6f729b30a9c2e2fd26ea61be4067
core-js-bundle@3.51.0@58e1d3628b091c4cfac29f2d466838c65313c9d9e4498585fddafc41a65d9b58
whatwg-fetch@3.6.20@a5c77df8df7e140794763c4558954d50f04b5ff7fa80b0a0eec6b95f15b021af
abortcontroller-polyfill@1.7.8@c01bf67061e50dd968e578f3b63d11230e27fc727c89d64382819bd550380e2d"
RELEASE_REPO="${UWP_RELEASE_REPO:-geoffwoollams/wine-pogue}"   # GitHub repository whose releases Pogue downloads
RELEASE_ASSET="wine-pogue-x86_64.tar.xz"
OLD_RELEASE_ASSET="wine-uwp-x86_64.tar.xz"                   # its name before 12.0-rc1-pogue13; neither is made since pogue15 (runners only)
# the same Wine as a runner for Pogue, Lutris, Heroic and other launchers (make-runner.sh), one for each kind of computer,
# with everything in it; each archive has one folder, the name launchers list it under
RUNNER_ASSET="wine-pogue-runner-x86_64.tar.xz"               # wine-12.0-rc3-pogue19: 64-bit, 32-bit and ARM apps, web pages (Electron)
RUNNER_ARM64_ASSET="wine-pogue-runner-aarch64.tar.xz"        # wine-12.0-rc3-pogue19-aarch64: the same for ARM64 Linux
# Pogue 0.8 and older look for the runner with web pages under this name, which no release has since the -gecko and
# -64only runners became one. 1 publishes the x86_64 runner under it too (the same archive), with an empty
# share/wine/gecko, by which those Pogues tell that web pages work. Without it they stay on the wine-pogue they have until
# Pogue itself is updated (its games on the normal runner get the new one either way)
OLD_RUNNER_ASSET="wine-pogue-runner-gecko-x86_64.tar.xz"
OLD_RUNNER_NAME=0
RUNNER_NAME="wine-$RELEASE_VERSION"
RUNNER_ARM64_NAME="$RUNNER_NAME-aarch64"
COMPONENT_DLLS="d3d12.dll d3d12core.dll wintypes.dll windows.storage.dll"

# Wine Gecko for 64-bit and 32-bit apps, unpacked where Wine's mshtml looks first (<datadir>/gecko/wine-gecko-<ver>-<arch>),
# so no prefix needs it installed. The archives are kept in build/gecko and checked against the pinned hashes.
install_gecko() {   # install_gecko SHARE_WINE_DIR
    local a f sum dest="$1/gecko"
    mkdir -p "$BUILD/gecko" "$dest"
    for a in x86_64 x86; do
        [ -d "$dest/wine-gecko-$GECKO_VERSION-$a" ] && continue
        f="$BUILD/gecko/wine-gecko-$GECKO_VERSION-$a.tar.xz"
        if [ ! -f "$f" ]; then
            curl -sSfL -o "$f.part" "$GECKO_URL/wine-gecko-$GECKO_VERSION-$a.tar.xz" || die "could not download wine-gecko $a"
            mv "$f.part" "$f"
        fi
        sum="GECKO_SHA256_$a"
        echo "${!sum}  $f" | sha256sum -c --quiet - || { rm -f "$f"; die "wine-gecko $a: checksum mismatch"; }
        tar -C "$dest" -xJf "$f"
    done
}

# the pinned Electron for ARCH (x64, arm64), unpacked whole into DEST; the archives are kept in build/electron/dl
install_electron() {   # install_electron ARCH DEST
    local arch="$1" dest="$2" sum="ELECTRON_SHA256_$1" file="electron-v$ELECTRON_VERSION-linux-$1.zip" new
    [ "$(cat "$dest/.pinned" 2>/dev/null)" = "${!sum}" ] && return 0
    mkdir -p "$BUILD/electron/dl" "$(dirname "$dest")"
    fetch_pinned "$ELECTRON_URL/v$ELECTRON_VERSION/$file" "$BUILD/electron/dl/$file" "${!sum}"
    new="$dest.new.$$"
    rm -rf "$new"
    python3 -I "$REPO/scripts/uwptool.py" unpack-electron "$BUILD/electron/dl/$file" "$new" || die "could not unpack $file"
    [ "$(cat "$new/version")" = "$ELECTRON_VERSION" ] || die "$file holds Electron $(cat "$new/version"), not $ELECTRON_VERSION"
    echo "${!sum}" > "$new/.pinned"
    rm -rf "$dest"
    mv "$new" "$dest"
}
# install_webengine SHARE_WINE: our side of Electron (webengine/*.js: what pogueweb.dll starts it with) into share/wine/webengine
install_webengine() {
    rm -rf "$1/webengine"
    mkdir -p "$1/webengine"
    cp "$REPO"/webengine/*.js "$1/webengine/" || die "webengine/ has no scripts"
}

# a pinned download, checked against its hash: fetch_pinned URL FILE SHA256
fetch_pinned() {
    if [ ! -f "$2" ]; then
        curl -sSfL -o "$2.part" "$1" || die "could not download $1"
        mv "$2.part" "$2"
    fi
    echo "$3  $2" | sha256sum -c --quiet - || { rm -f "$2"; die "$2: checksum mismatch"; }
}

# QuickJS's source (unpacked into build/src/quickjs, built by build-wine.sh), and Babel and the polyfills, unpacked
# into build/web-tools/<package>
fetch_web_tools() {
    local line name version sum base file
    mkdir -p "$BUILD/web-tools"
    fetch_pinned "$QUICKJS_URL" "$BUILD/web-tools/quickjs-ng-$QUICKJS_VERSION.tar.gz" "$QUICKJS_SHA256"
    if [ ! -f "$BUILD/src/quickjs/VERSION-$QUICKJS_VERSION" ]; then
        rm -rf "$BUILD/src/quickjs" && mkdir -p "$BUILD/src/quickjs"
        tar -C "$BUILD/src/quickjs" --strip-components=1 -xzf "$BUILD/web-tools/quickjs-ng-$QUICKJS_VERSION.tar.gz"
        touch "$BUILD/src/quickjs/VERSION-$QUICKJS_VERSION"
    fi
    while read -r line; do
        [ -n "$line" ] || continue
        sum="${line##*@}"; line="${line%@*}"; version="${line##*@}"; name="${line%@*}"
        base="${name##*/}"; file="$BUILD/web-tools/$base-$version.tgz"
        fetch_pinned "https://registry.npmjs.org/$name/-/$base-$version.tgz" "$file" "$sum"
        if [ ! -d "$BUILD/web-tools/$base-$version" ]; then
            mkdir -p "$BUILD/web-tools/$base-$version"
            tar -C "$BUILD/web-tools/$base-$version" --strip-components=1 -xzf "$file"
        fi
    done <<< "$WEB_PACKAGES"
}

# Babel, the polyfills (one file, in the order they must run) and their licences in SHARE_WINE_DIR/uwp-web
install_web_tools() {   # install_web_tools SHARE_WINE_DIR
    local t="$BUILD/web-tools" dest="$1/uwp-web"
    mkdir -p "$dest/licenses"
    cp "$t/standalone-7.29.17/babel.min.js" "$dest/babel.min.js"
    # core-js is ES5 already; the fetch and AbortController polyfills aren't quite, so they go through Babel too
    # (QuickJS's command line, built by build-wine.sh)
    local qjs="$BUILD/obj/quickjs-$QUICKJS_VERSION/qjs" f
    [ -x "$qjs" ] || die "no $qjs: build with scripts/build-wine.sh"
    # Promise callbacks: core-js would run them from a MutationObserver, which Wine's mshtml has but never calls;
    # given queueMicrotask, it uses that instead (here a task of its own, a little later than a microtask)
    printf '%s\n' "if(typeof window.queueMicrotask!=='function'){window.queueMicrotask=function(f){window.setTimeout(f,0);};}" > "$dest/polyfills.js"
    cat "$t/core-js-bundle-3.51.0/minified.js" >> "$dest/polyfills.js"
    for f in "$t/whatwg-fetch-3.6.20/dist/fetch.umd.js" "$t/abortcontroller-polyfill-1.7.8/dist/abortcontroller-polyfill-only.js"; do
        echo >> "$dest/polyfills.js"
        "$qjs" --std "$REPO/scripts/js-to-es5.js" "$t/standalone-7.29.17/babel.min.js" "$f" >> "$dest/polyfills.js" ||
            die "could not convert $f"
    done
    cp "$t/standalone-7.29.17/LICENSE" "$dest/licenses/babel-MIT.txt"
    cp "$t/core-js-bundle-3.51.0/LICENSE" "$dest/licenses/core-js-MIT.txt"
    cp "$t/whatwg-fetch-3.6.20/LICENSE" "$dest/licenses/whatwg-fetch-MIT.txt"
    cp "$t/abortcontroller-polyfill-1.7.8/LICENSE" "$dest/licenses/abortcontroller-polyfill-MIT.txt"
    cp "$BUILD/src/quickjs/LICENSE" "$dest/licenses/quickjs-MIT.txt"
}

die() { echo "error: $*" >&2; exit 1; }
info() { echo "==> $*"; }

# Find the GE-Proton install that supplies vkd3d-proton and the extra WinRT DLLs (only needed when building from source).
find_ge_proton() {
    local d
    shopt -s nullglob
    for d in "${GE_PROTON:-}" \
             "$HOME"/.local/share/Steam/compatibilitytools.d/"$GE_PROTON_VERSION"{,-*} \
             "$HOME"/.steam/root/compatibilitytools.d/"$GE_PROTON_VERSION"{,-*} \
             "$HOME"/.var/app/com.valvesoftware.Steam/data/Steam/compatibilitytools.d/"$GE_PROTON_VERSION"{,-*} \
             "$HOME"/.local/share/lutris/runners/proton/"$GE_PROTON_VERSION"{,-*}; do
        [ -n "$d" ] && [ -f "$d/files/lib/wine/x86_64-windows/wintypes.dll" ] && { echo "$d"; return 0; }
    done
    return 1
}

# Print "<vkd3d-proton dir> <wine dll dir>", the directories holding the four component DLLs.
# A release provides them in $COMPONENTS; otherwise they come from GE-Proton.
find_components() {
    local ge
    if [ -f "$COMPONENTS/d3d12.dll" ] && [ -f "$COMPONENTS/wintypes.dll" ]; then echo "$COMPONENTS $COMPONENTS"; return 0; fi
    ge="$(find_ge_proton)" || return 1
    echo "$ge/files/lib/wine/vkd3d-proton/x86_64-windows $ge/files/lib/wine/x86_64-windows"
}

# The same for 32-bit (x86) apps: "<vkd3d-proton i386 dir> <wine i386 dll dir>".
find_components32() {
    local ge
    if [ -f "$COMPONENTS/i386/d3d12.dll" ] && [ -f "$COMPONENTS/i386/wintypes.dll" ]; then echo "$COMPONENTS/i386 $COMPONENTS/i386"; return 0; fi
    ge="$(find_ge_proton)" || return 1
    [ -f "$ge/files/lib/wine/i386-windows/wintypes.dll" ] || return 1
    echo "$ge/files/lib/wine/vkd3d-proton/i386-windows $ge/files/lib/wine/i386-windows"
}

# The prefix an app was set up in: the one recorded for it by Pogue (its own prefix), or the shared one.
app_prefix() {
    local p=""
    [ -f "$SOURCES/$1.source" ] && p="$(sed -n 3p "$SOURCES/$1.source")"
    echo "${p:-$PREFIX}"
}

# The version slot an app was set up in (Pogue's version slots), or nothing.
app_slot() {
    [ -f "$SOURCES/$1.source" ] && sed -n 4p "$SOURCES/$1.source"
    return 0
}

# The per-user settings file Pogue and scripts/test-run.sh read for an app: one per version slot when it has them.
app_settings_file() {
    local slot
    slot="$(app_slot "$1")"
    echo "$SOURCES/$1${slot:+@$slot}.env"
}

# The folder under drive_c/users the prefix's Windows user has: Wine names it after the Unix user.
prefix_user() { echo "${USER:-$(id -un)}"; }

# Every app set up: those in the shared prefix, and those recorded with a prefix of their own.
list_apps() {
    local a f p
    for a in "$PREFIX/drive_c/$APPS_DIR_NAME"/*/; do if [ -d "$a" ]; then basename "$a"; fi; done
    for f in "$SOURCES"/*.source; do
        [ -f "$f" ] || continue
        p="$(sed -n 3p "$f")"
        if [ -n "$p" ] && [ -d "$p/drive_c/$APPS_DIR_NAME/$(basename "$f" .source)" ]; then basename "$f" .source; fi
    done
    return 0   # a false test above is no failure (set -e callers, pipefail)
}

wine_env() {
    export WINEPREFIX="$PREFIX" WINEARCH=win64
    export PATH="$WINE_ROOT/bin:$PATH"
}

# Time zones without their MUI names: .NET resolves "@tzres.dll,-n" through Environment.SystemDirectory, which IL2CPP
# refuses in a UWP app ("Failed getting the path of a special folder"), so DateTime.Now threw in the start-up of Microsoft
# Sudoku and Wordament and they stayed black (see uwptool.py timezone-mui). Wine puts the names back whenever it updates
# the prefix (a new build), so this runs at set-up and before every start; it only does anything while they are there.
# Needs wine_env.
strip_timezone_mui() {
    local root="$PREFIX/drive_c"
    WINEDEBUG=-all wine reg query 'HKLM\Software\Microsoft\Windows NT\CurrentVersion\Time Zones\Pacific Standard Time' \
        /v MUI_Std >/dev/null 2>&1 || return 0
    WINEDEBUG=-all wine regedit /E "C:\\uwp-timezones.reg" "HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows NT\\CurrentVersion\\Time Zones" >/dev/null 2>&1
    python3 -I "$REPO/scripts/uwptool.py" timezone-mui "$root/uwp-timezones.reg" > "$root/uwp-timezones-mui.reg"
    WINEDEBUG=-all wine regedit /S "C:\\uwp-timezones-mui.reg" >/dev/null 2>&1
    rm -f "$root/uwp-timezones.reg" "$root/uwp-timezones-mui.reg"
    wineserver -w
}

# Registers an app's WinRT classes in the prefix (for an x86 app in its own registry view too) and writes the description of
# its managed components that wpnapps.dll builds them from. Needs wine_env. Usage: register_app NAME PACKAGE-DIR
register_app() {
    local name="$1" pkg="$2" root="$PREFIX/drive_c"
    python3 -I "$REPO/scripts/uwptool.py" registry "$pkg" "C:\\$APPS_DIR_NAME\\$name" "$FRAMEWORKS" > "$root/uwp-$name.reg"
    # regedit itself always exits with 0, so a failure here is Wine not running at all: the app can't start either
    WINEDEBUG=-all wine regedit /S "C:\\uwp-$name.reg" ||
        { echo "error: Wine failed to run regedit (exit status $?), so the WinRT classes of $name are not registered" >&2; return 1; }
    python3 -I "$REPO/scripts/uwptool.py" components "$pkg" > "$root/uwp-$name.components"
    [ -s "$root/uwp-$name.components" ] || rm -f "$root/uwp-$name.components"
    # a 32-bit (x86) app reads its own registry view
    if [ -f "$root/windows/syswow64/regedit.exe" ]; then
        WINEDEBUG=-all wine "C:\\windows\\syswow64\\regedit.exe" /S "C:\\uwp-$name.reg" ||
            echo "warning: Wine failed to run the 32-bit regedit (exit status $?): a 32-bit (x86) app may not find its WinRT classes" >&2
    fi
    return 0
}

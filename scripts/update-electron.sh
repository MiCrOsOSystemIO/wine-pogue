#!/bin/bash
# Raises the Electron that shows web pages in apps (WebView, WebView2, WebBrowser, Internet Explorer's control), which is
# pinned in three places: scripts/common.sh (what the runners carry), downloads.txt (what players are brought up to
# without a new wine-pogue) and scripts/uwptool.py (the built-in fallback).
# It downloads Electron's x64 and arm64 builds, checks them against the release's SHASUMS256.txt and GitHub's own
# checksums, looks inside, runs the web tests with the new x64 build, and only when all of it passed changes the pins.
# Nothing is committed or pushed: players get it once downloads.txt is on wine-pogue-downloads' (and wine-pogue's) main branch.
# Usage: scripts/update-electron.sh --check           is there a newer supported version? (exit 1 when there is)
#        scripts/update-electron.sh VERSION | latest  raise the pins (latest: the newest patch of the pinned major version,
#                                                     or of the newest major once Electron stops supporting that one)
#        --jobs N  web tests at a time (default 2)
set -euo pipefail
source "$(dirname "$0")/common.sh"
JOBS=2 WANT=""
while [ $# -gt 0 ]; do
    case "$1" in
        --check) WANT=check ;;
        --jobs) JOBS="$2"; shift ;;
        -*) die "unknown option $1" ;;
        *) WANT="${1#v}" ;;
    esac
    shift
done
[ -n "$WANT" ] || die "usage: $0 --check | VERSION | latest"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

# Electron supports its newest three stable major versions. Prints: <newest of the pinned major> <newest of all> <supported: yes|no>
releases() {
    curl -sSfL --retry 2 -A wine-pogue "https://registry.npmjs.org/electron" -o "$TMP/npm.json" || die "can't reach Electron's list of versions"
    python3 -I - "$TMP/npm.json" "$ELECTRON_VERSION" <<'PY'
import json, re, sys
key = lambda v: tuple(map(int, v.split(".")))
versions = sorted((v for v in json.load(open(sys.argv[1]))["versions"] if re.fullmatch(r"\d+\.\d+\.\d+", v)), key=key)
major = key(sys.argv[2])[0]
majors = sorted({key(v)[0] for v in versions})[-3:]
print([v for v in versions if key(v)[0] == major][-1], versions[-1], "yes" if major in majors else "no")
PY
}
if [ "$WANT" = check ] || [ "$WANT" = latest ]; then
    found="$(releases)"
    read -r same newest supported <<< "$found"
    next="$same"
    [ "$supported" = yes ] || next="$newest"
    if [ "$WANT" = check ]; then
        if [ "$next" = "$ELECTRON_VERSION" ]; then
            echo "ok    Electron $ELECTRON_VERSION is the newest $(cut -d. -f1 <<< "$same").x and still supported (the newest of all is $newest)"
            exit 0
        fi
        [ "$supported" = yes ] && why="a newer build of the same major version" || why="Electron no longer supports $(cut -d. -f1 <<< "$ELECTRON_VERSION").x"
        echo "NEWER Electron $next is out ($why; pinned: $ELECTRON_VERSION, the newest of all: $newest): scripts/update-electron.sh $next"
        exit 1
    fi
    WANT="$next"
fi
[[ "$WANT" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || die "$WANT is not a stable Electron version (like 45.8.2)"
if [ "$WANT" = "$ELECTRON_VERSION" ]; then info "Electron $WANT is pinned already"; exit 0; fi

info "Electron $ELECTRON_VERSION -> $WANT: downloading and checking"
curl -sSfL --retry 2 -o "$TMP/SHASUMS256.txt" "$ELECTRON_URL/v$WANT/SHASUMS256.txt" || die "there is no Electron $WANT release"
curl -sSfL --retry 2 -A wine-pogue -o "$TMP/release.json" "https://api.github.com/repos/electron/electron/releases/tags/v$WANT" || die "can't read the release's details"
mkdir -p "$BUILD/electron/dl"
declare -A SUM
for arch in x64 arm64; do
    file="electron-v$WANT-linux-$arch.zip"
    SUM[$arch]="$(sed -n "s/^\([0-9a-f]\{64\}\) [ *]$file\$/\1/p" "$TMP/SHASUMS256.txt")"
    [ ${#SUM[$arch]} = 64 ] || die "SHASUMS256.txt has no $file"
    github="$(python3 -I -c 'import json, sys
print(next((a.get("digest") or "" for a in json.load(open(sys.argv[1]))["assets"] if a["name"] == sys.argv[2]), "missing"))' "$TMP/release.json" "$file")"
    [ -z "$github" ] || [ "$github" = "sha256:${SUM[$arch]}" ] || die "$file: GitHub's checksum ($github) is not SHASUMS256.txt's (${SUM[$arch]})"
done
fetch() {   # fetch ARCH: a subshell of its own (both at a time)
    fetch_pinned "$ELECTRON_URL/v$WANT/electron-v$WANT-linux-$1.zip" "$BUILD/electron/dl/electron-v$WANT-linux-$1.zip" "${SUM[$1]}"
}
(fetch x64) & first=$!
(fetch arm64) || { wait "$first" || true; die "the arm64 build was not had"; }
wait "$first" || die "the x64 build was not had"

declare -A MACHINE=([x64]=x86-64 [arm64]=aarch64)
for arch in x64 arm64; do
    python3 -I "$REPO/scripts/uwptool.py" unpack-electron "$BUILD/electron/dl/electron-v$WANT-linux-$arch.zip" "$TMP/$arch" || die "$arch: can't be unpacked"
    [ "$(cat "$TMP/$arch/version")" = "$WANT" ] || die "$arch: the archive holds Electron $(cat "$TMP/$arch/version")"
    file -b "$TMP/$arch/electron" | grep -qi "${MACHINE[$arch]}" || die "$arch: electron is for another processor"
    for f in LICENSE LICENSES.chromium.html libffmpeg.so icudtl.dat resources.pak; do [ -s "$TMP/$arch/$f" ] || die "$arch: no $f"; done
    # the newest glibc it asks for: the runners promise 2.35
    need="$(objdump -T "$TMP/$arch/electron" 2>/dev/null | grep -o 'GLIBC_[0-9.]*' | sort -Vu | tail -1)"
    [ "$(printf '%s\nGLIBC_2.35\n' "$need" | sort -V | tail -1)" = GLIBC_2.35 ] || die "$arch: needs ${need/_/ }, newer than the runners' 2.35"
done
[ "$(env -u DISPLAY -u WAYLAND_DISPLAY "$TMP/x64/electron" --version)" = "v$WANT" ] || die "the x64 build doesn't start"

info "Testing: fetching"
"$REPO/scripts/test-electron-fetch.py" > "$TMP/fetch.log" 2>&1 || { cat "$TMP/fetch.log"; die "the fetching tests failed: nothing changed"; }
info "Testing: web pages with Electron $WANT"
"$REPO/scripts/test-web.sh" --electron "$TMP/x64" --jobs "$JOBS" || die "the web tests failed with Electron $WANT: nothing changed"

info "Changing the pins"
python3 -I - "$REPO" "$ELECTRON_VERSION" "$WANT" "$ELECTRON_SHA256_x64" "${SUM[x64]}" "$ELECTRON_SHA256_arm64" "${SUM[arm64]}" <<'PY'
import os, re, sys
repo, old, new, ox, nx, oa, na = sys.argv[1:]
texts = {}
for name in ("scripts/common.sh", "scripts/uwptool.py", "downloads.txt"):
    text = open(os.path.join(repo, name)).read()
    for a, b in ((ox, nx), (oa, na)):
        if text.count(a) != 1:
            sys.exit("%s: expected Electron's checksum once, found it %d times: nothing changed" % (name, text.count(a)))
        text = text.replace(a, b)
    lines = text.split("\n")
    for i, line in enumerate(lines):
        # only the pins themselves: the version line of common.sh, uwptool.py's table and downloads.txt's lines
        if line.startswith("ELECTRON_VERSION=") or line.startswith("electron/") or re.match(r'\s+"(x64|arm64)": \("%s", "https://github.com/electron/' % re.escape(old), line):
            lines[i] = line.replace(old, new)
    texts[name] = "\n".join(lines)
    if texts[name].count(new) < 1:
        sys.exit("%s: Electron's version not found: nothing changed" % name)
for name, text in texts.items():
    path = os.path.join(repo, name)
    with open(path + ".new", "w") as f:
        f.write(text)
    os.chmod(path + ".new", os.stat(path).st_mode)
    os.replace(path + ".new", path)
PY
info "Pinned Electron $WANT in scripts/common.sh, scripts/uwptool.py and downloads.txt. Commit them; players get it when downloads.txt is pushed to both repositories"

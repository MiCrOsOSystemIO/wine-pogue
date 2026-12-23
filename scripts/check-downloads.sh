#!/bin/bash
# Checks that everything wine-pogue downloads on players' machines can still be downloaded and still matches its
# SHA-256: every source of every entry of downloads.txt (which players fetch from the main branch of
# wine-pogue-downloads, and releases before pogue17 from this repository's: both copies are compared with this one), the Windows 3.x
# runtimes and DOSBox-X built into win16rt.exe (read from its patches), and the framework packages and CoreCLR
# downloads built into uwptool.py (FRAMEWORK_DOWNLOADS, CLR_DOWNLOADS, CODEC_DOWNLOADS, ELECTRON_DOWNLOADS). Run before each release and after changing downloads.txt; exits non-zero on any
# failure.
# Usage: scripts/check-downloads.sh
set -uo pipefail
source "$(dirname "$0")/common.sh"
command -v curl >/dev/null || die "curl is required"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
fail=0

# downloads.txt: each source of each entry, a ZIP member read out the way uwptool.py does it
python3 -I - "$REPO/scripts" "$REPO/downloads.txt" "$TMP" <<'EOF' || fail=1
import concurrent.futures, hashlib, os, sys
sys.path.insert(0, sys.argv[1])
import uwptool
entries = uwptool.parse_downloads(open(sys.argv[2]).read())
if not entries:
    sys.exit("FAIL  downloads.txt has no entries")
def check(job):
    n, e, url, member = job
    out = os.path.join(sys.argv[3], "download%d" % n)
    digest = hashlib.sha256()
    try:
        uwptool.fetch_source(url, member, out)
        with open(out, "rb") as f:
            for chunk in iter(lambda: f.read(1 << 20), b""):
                digest.update(chunk)
    except Exception as ex:
        return "FAIL  %s: cannot be downloaded from %s%s (%s)" % (e["name"], url, "#" + member if member else "", ex)
    finally:
        if os.path.exists(out):
            os.remove(out)
    if digest.hexdigest() != e["sha256"]:
        return "FAIL  %s: %s no longer matches its checksum" % (e["name"], url)
    return "ok    %s %s (%s)" % (e["name"], e["version"], url)


bad = 0
jobs = [(e, url, member) for e in entries for url, member in e["sources"]]
with concurrent.futures.ThreadPoolExecutor(4) as pool:   # a few at a time: most of the wait is the servers'
    for line in pool.map(check, [(n,) + j for n, j in enumerate(jobs)]):
        print(line, flush=True)
        bad |= line.startswith("FAIL")
sys.exit(bad)
EOF

# win16rt's built-in sources table: L"<url>", L"<cache name>", "<sha256>", the last of each name in the patches
python3 -I - "$REPO"/patches/wine/*-win16rt-*.patch > "$TMP/win16" <<'EOF' || die "could not read the win16rt sources from its patches"
import re, sys
found = {}
for patch in sys.argv[1:]:
    text = "".join(l[1:] for l in open(patch) if l.startswith("+") and not l.startswith("+++"))
    for url, name, sha in re.findall(r'L"(https://[^"]+)",\s*L"([^"]+)",\s*"([0-9a-f]{64})"', text):
        key = ("dosbox-x/arm64" if "-aarch64." in url else "dosbox-x") if name.startswith("wine-pogue-dosbox-x") else name
        found[key] = (url, name, sha)
found = list(found.values())
if not found:
    sys.exit(1)
for url, name, sha in found:
    print(url, name, sha)
EOF
while read -r url name sha; do
    if ! curl -sSfL --retry 2 --max-time 300 -o "$TMP/$name" "$url"; then
        echo "FAIL  $name: cannot be downloaded from $url"; fail=1
    elif [ "$(sha256sum < "$TMP/$name" | cut -d' ' -f1)" != "$sha" ]; then
        echo "FAIL  $name: $url no longer matches its checksum"; fail=1
    else
        echo "ok    $name ($url)"
    fi
    rm -f "$TMP/$name"
done < "$TMP/win16"

# DOSBox-X: downloads.txt names the same build for both processors, each its own archive
python3 -I - "$REPO/scripts" "$REPO/downloads.txt" "$DOSBOX_X_ASSET" "$DOSBOX_X_ASSET_ARM64" <<'EOF' || fail=1
import sys
sys.path.insert(0, sys.argv[1])
import uwptool
listed = {e["name"]: e for e in uwptool.parse_downloads(open(sys.argv[2]).read())}
bad = 0
for name, asset in (("dosbox-x", sys.argv[3]), ("dosbox-x/arm64", sys.argv[4])):
    e = listed.get(name)
    if not e and name == "dosbox-x/arm64":
        print("WARN  downloads.txt has no dosbox-x/arm64: DOS games on ARM64 computers need the system's DOSBox")
    elif not e or not all(url.endswith("/" + asset) for url, _ in e["sources"]):
        print("FAIL  %s: downloads.txt must name %s" % (name, asset))
        bad = 1
    elif name != "dosbox-x" and e["version"] != listed["dosbox-x"]["version"]:
        print("FAIL  %s is %s, but dosbox-x is %s" % (name, e["version"], listed["dosbox-x"]["version"]))
        bad = 1
sys.exit(bad)
EOF

# uwptool.py's framework packages, each downloaded and checked by uwptool itself
python3 -I -c '
import sys
sys.path.insert(0, sys.argv[1])
import uwptool
for name, archs in uwptool.FRAMEWORK_DOWNLOADS.items():
    for arch in archs:
        print(name, arch)
' "$REPO/scripts" > "$TMP/frameworks" || die "could not read FRAMEWORK_DOWNLOADS from uwptool.py"
while read -r name arch; do
    mkdir -p "$TMP/store"
    if out=$(python3 -I "$REPO/scripts/uwptool.py" download-framework "$name" "$TMP/store" "$arch" 2>&1); then
        echo "ok    $name ($arch)"
    else
        echo "FAIL  $name ($arch): $out"; fail=1
    fi
    rm -rf "$TMP/store"
done < "$TMP/frameworks"

# uwptool.py's CoreCLR runtimes and WinRT metadata (CLR_DOWNLOADS), each downloaded and checked by uwptool itself
python3 -I - "$REPO/scripts" "$TMP/clr" <<'EOF' || fail=1
import shutil, sys
sys.path.insert(0, sys.argv[1])
import uwptool
uwptool.load_downloads = lambda: []   # the built-in entries only: downloads.txt's were checked above
bad = 0
for key in uwptool.CLR_DOWNLOADS:
    try:
        version, _ = uwptool.fetch_clr(key, sys.argv[2])
        print("ok    clr/%s %s" % (key, version))
    except Exception as e:
        print("FAIL  clr/%s: %s" % (key, e))
        bad = 1
    shutil.rmtree(sys.argv[2], ignore_errors=True)
sys.exit(bad)
EOF

# uwptool.py's codecs (CODEC_DOWNLOADS: OpenH264), downloaded, checked and unpacked by uwptool itself
python3 -I - "$REPO/scripts" "$TMP/codecs" <<'EOF' || fail=1
import shutil, sys
sys.path.insert(0, sys.argv[1])
import uwptool
uwptool.load_downloads = lambda: []   # the built-in entries only: downloads.txt's were checked above
bad = 0
for name in uwptool.CODEC_DOWNLOADS:
    try:
        version, _, _ = uwptool.fetch_codec(name, sys.argv[2])
        print("ok    codec/%s %s" % (name, version))
    except Exception as e:
        print("FAIL  codec/%s: %s" % (name, e))
        bad = 1
    shutil.rmtree(sys.argv[2], ignore_errors=True)
sys.exit(bad)
EOF

# Electron: uwptool.py's built-in pins (ELECTRON_DOWNLOADS), common.sh's and downloads.txt's are the same (downloads.txt's
# are downloaded above), as scripts/update-electron.sh sets them; and whether that version is still the newest supported
python3 -I - "$REPO/scripts" "$REPO/downloads.txt" "$ELECTRON_VERSION" "$ELECTRON_SHA256_x64" "$ELECTRON_SHA256_arm64" "$ELECTRON_URL" <<'EOF' || fail=1
import sys
sys.path.insert(0, sys.argv[1])
import uwptool
version, sums, base = sys.argv[3], {"x64": sys.argv[4], "arm64": sys.argv[5]}, sys.argv[6]
listed = {e["name"]: e for e in uwptool.parse_downloads(open(sys.argv[2]).read())}
bad = 0
for arch, sha in sums.items():
    want = (version, "%s/v%s/electron-v%s-linux-%s.zip" % (base, version, version, arch), sha)
    e = listed.get("electron/" + arch)
    if uwptool.ELECTRON_DOWNLOADS.get(arch) != want or not e or (e["version"], e["sources"][0][0], e["sha256"]) != want:
        print("FAIL  electron/%s: common.sh, uwptool.py and downloads.txt differ: run scripts/update-electron.sh" % arch)
        bad = 1
    else:
        print("ok    electron/%s %s is pinned the same everywhere" % (arch, version))
sys.exit(bad)
EOF
"$REPO/scripts/update-electron.sh" --check || true   # a newer one is news, not a failed download

# uwptool.py's runtimes (Visual C++ 2005-2022, Visual Basic, PhysX, Wine Mono, DirectX June 2010), downloaded and
# checked by uwptool itself, then what is unpacked from each tried (the MFC DLLs, the VB runtime and controls, PhysX's
# files, a DirectX DLL)
python3 -I - "$REPO/scripts" "$TMP/runtimes" <<'EOF' || fail=1
import os, shutil, sys, tempfile
sys.path.insert(0, sys.argv[1])
import uwptool
uwptool.load_downloads = lambda: []   # the built-in entries only: downloads.txt's were checked above
bad = 0
for name in sorted(uwptool.runtime_table()):
    try:
        version, path, _ = uwptool.fetch_runtime(name, sys.argv[2])
        with tempfile.TemporaryDirectory() as tmp:
            drive_c = os.path.join(tmp, "drive_c")
            os.makedirs(os.path.join(drive_c, "windows", "system32"))
            os.makedirs(os.path.join(drive_c, "windows", "syswow64"))
            kind = name.split("/")[0]
            if kind == "vcredist":
                year, arch = name.split("/")[1:]
                mfc = [n for n, y in uwptool.VCREDIST_MFC.items() if y == year and not n.startswith("mfcm")][:2]
                got = uwptool.vcredist_extract(path, year, arch, mfc)
                if sorted(d for d in got if not d.endswith(".manifest")) != sorted(mfc):
                    raise OSError("the MFC DLLs are not in the redistributable")
            elif name == "vb/controls6":
                if not uwptool.install_vb(drive_c, sys.argv[2], ["mscomctl.ocx"]):
                    raise OSError("mscomctl.ocx is not in the download")
            elif name in ("vb/vbrun60", "vb/msvbvm50"):
                dll = [d for d, e in uwptool.VB_RUNTIMES.items() if e == name][0]
                if not uwptool.install_vb(drive_c, sys.argv[2], [dll]):
                    raise OSError("%s is not in the download" % dll)
            elif kind == "physx":
                if not uwptool.install_physx(drive_c, sys.argv[2]):
                    raise OSError("PhysX cannot be unpacked")
            elif kind == "directx":
                if not uwptool.install_directx(drive_c, sys.argv[2], "x86", ["d3dx9_43.dll"]):
                    raise OSError("d3dx9_43.dll is not in the redistributable")
        print("ok    %s %s" % (name, version))
    except Exception as e:
        print("FAIL  %s: %s" % (name, e))
        bad = 1
    shutil.rmtree(sys.argv[2], ignore_errors=True)
sys.exit(bad)
EOF

# the copy players fetch first (wine-pogue-downloads' main branch) and the one releases before pogue17 fetch (this
# repository's main branch) must say the same: both are this file once pushed
for url in https://raw.githubusercontent.com/geoffwoollams/wine-pogue-downloads/main/downloads.txt \
           https://raw.githubusercontent.com/geoffwoollams/wine-pogue/main/downloads.txt; do
    if ! curl -fsSL "$url?check=$(date +%s)" -o "$TMP/published.txt"; then
        echo "FAIL  $url can't be downloaded"
        fail=1
    elif ! cmp -s "$TMP/published.txt" "$REPO/downloads.txt"; then
        echo "WARN  $url differs from downloads.txt here: push it (to both repositories)"
    else
        echo "ok    $url"
    fi
done

[ $fail = 0 ] && echo "All downloads are available and match their checksums." || echo "Some downloads failed: fix their addresses or checksums before releasing." >&2
exit $fail

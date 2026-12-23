#!/bin/bash
# Wine's WebView2 runtime through Microsoft's own loaders, which are not ours to ship: WEBVIEW2_LOADERS is a folder with
# x64.dll and x86.dll (WebView2Loader.dll of any program)
H="$(cd "$(dirname "$0")" && pwd)"; L="${WEBVIEW2_LOADERS:-$H/../../build/webengine/test/ldr}"
[ -f "$L/x64.dll" ] || { echo "no WebView2Loader.dll copies in WEBVIEW2_LOADERS"; exit 77; }; L="$(realpath "$L")"
bash "$H/programs.sh" rt || exit; source "$H/wine.sh"
run 140 rt-x86_64.exe "Z:$L/x64.dll"; run 140 rt-i686.exe "Z:$L/x86.dll"
# an app that doesn't say where its data goes: beside the program, and for a package, here in a folder that can't be written, its LocalState
for x in x86_64:x64 i686:x86; do a=${x%:*} d=${x#*:}; mkdir -p "plain-$a" "package-$a"; cp rt-$a.exe "plain-$a/"; cp rt-$a.exe "package-$a/"
  cat > "package-$a/AppxManifest.xml" <<X
<?xml version="1.0" encoding="utf-8"?>
<Package xmlns="http://schemas.microsoft.com/appx/manifest/foundation/windows10" xmlns:rescap="http://schemas.microsoft.com/appx/manifest/foundation/windows10/restrictedcapabilities">
<Identity Name="Test.WebView2" Publisher="CN=Test" Version="1.0.0.0" ProcessorArchitecture="$d"/>
<Properties><DisplayName>Test</DisplayName><PublisherDisplayName>Test</PublisherDisplayName><Logo>a.png</Logo></Properties>
<Applications><Application Id="App" Executable="rt-$a.exe" EntryPoint="Windows.FullTrustApplication"/></Applications></Package>
X
  run 140 "plain-$a/rt-$a.exe" "Z:$L/$d.dll" exe; chmod a-w "package-$a"
  F="$(python3 -c 'import hashlib; h = hashlib.sha256("CN=Test".encode("utf-16-le")).digest()[:8]; b = "".join(f"{x:08b}" for x in h) + "0"; print("".join("0123456789abcdefghjkmnpqrstvwxyz"[int(b[i:i+5], 2)] for i in range(0, 65, 5)))')"
  run 140 "package-$a/rt-$a.exe" "Z:$L/$d.dll" "Packages\\Test.WebView2_$F\\LocalState"
  ls "package-$a" | grep WebView2 && { echo "FAIL something was made in the package's folder"; bad=1; }; chmod u+w "package-$a"; done; exit $bad

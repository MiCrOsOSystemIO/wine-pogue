#!/bin/bash
# mshtml on the web engine: an HTML application checks scripts of both languages, styles, frames, events, editing and requests; .hta files open with
# mshta; the page's process is in Chromium's sandbox, or the user is told that it isn't; and a web page gets at neither local files nor the engine
H="$(cd "$(dirname "$0")" && pwd)"; source "$H/wine.sh"; export WINEDLLOVERRIDES="mscoree=d;winedbg.exe=d"
C="$WINEPREFIX/drive_c"; cp -r "$H/mshtml" "$C/web"; dirs=(); TOLD="without Chromium's sandbox"
fail() { echo "FAIL $*"; bad=1; }
for dir in system32 syswow64; do [ -f "$C/windows/$dir/mshta.exe" ] && dirs+=($dir) || echo "no $dir"; done
# a system may keep user namespaces from programs, and qemu has no sandbox
usual=1; unshare -U true 2>/dev/null || usual=0; [ -n "$WINE_UWP_WEBENGINE_NO_SANDBOX" ] && usual=0
[ $usual = 1 ] || echo "note: Chromium's sandbox can't start here, so only what happens without it is tested"
application() { # DIR [PROGRAM...]: the application with its checks, and through a program
    rm -f "$C/mshtml.txt"; echo "== $1 ${*:2}"
    timeout -k 3 60 "${@:2}" "$WEB_TEST_WINE/bin/wine" "C:\\windows\\$1\\mshta.exe" 'C:\web\test.hta' 2> said.txt || fail "ended with $?"
    cat said.txt "$C/mshtml.txt"; grep -q "^all passed" "$C/mshtml.txt" || bad=1
}
told() { if [ "$1" = 1 ]; then grep -q "$TOLD" said.txt || fail "nobody was told that there is no sandbox"; else ! grep -q "$TOLD" said.txt || fail "the sandbox should have started"; fi; }
for dir in "${dirs[@]}"; do application $dir; told $((1 - usual)); done

# the page's process, while a page is shown
sandboxed() { # DIR EXPECTED [PROGRAM...]
    local p f pid= args; rm -f "$C/ready.txt" "$C/go.txt"; echo "== the page's process, $1 ${*:3}"
    "${@:3}" "$WEB_TEST_WINE/bin/wine" "C:\\windows\\$1\\mshta.exe" 'C:\web\wait.hta' 2> said.txt & local app=$!
    for ((i = 0; i < 300; i++)); do [ -s "$C/ready.txt" ] && break; sleep 0.2; done; grep -q shown "$C/ready.txt" || fail "no page"
    for f in /proc/[0-9]*/cmdline; do
        args="$({ tr '\0' ' ' < "$f"; } 2>/dev/null)"; [[ $args == *"$XDG_RUNTIME_DIR/wine-page-"* ]] || continue
        p="${f%/cmdline}"; [[ $args == *--type=renderer* ]] && pid=${p#/proc/}
        [ "$2" = 0 ] || [[ $args != *--no-sandbox* ]] || fail "--no-sandbox: $args"
    done
    if [ -z "$pid" ]; then fail "no page process"; else
        local seccomp ns user; seccomp=$(awk '/^Seccomp:/ { print $2 }' /proc/$pid/status); ns=$(awk '/^NSpid:/ { print NF - 1 }' /proc/$pid/status)
        user="$(readlink /proc/$pid/ns/user 2>/dev/null || echo "not ours to read")"
        echo "Seccomp: $seccomp, process namespaces: $ns, user namespace: $user (ours: $(readlink /proc/self/ns/user))"
        if [ "$2" = 1 ]; then { [ "$seccomp" = 2 ] && [ "$ns" -gt "$(awk '/^NSpid:/ { print NF - 1 }' /proc/self/status)" ] && [ "$user" != "$(readlink /proc/self/ns/user)" ]; } || fail "not in the sandbox"; fi
    fi
    : > "$C/go.txt"; for ((i = 0; i < 100; i++)); do kill -0 $app 2>/dev/null || break; sleep 0.2; done; kill $app 2>/dev/null && fail "it didn't end"; wait $app; told $((1 - $2))
}
for dir in "${dirs[@]}"; do sandboxed $dir $usual; done
# where the system refuses the sandbox: pages are shown all the same, and the user is told
if python3 "$H/mshtml/refuse.py" true 2>/dev/null; then application system32 python3 "$H/mshtml/refuse.py"; told 1; sandboxed system32 0 python3 "$H/mshtml/refuse.py"
else echo "note: no filter here to refuse the sandbox with"; fi

# a web page, which isn't to be trusted
for dir in "${dirs[@]}"; do run 60 "C:\\windows\\$dir\\regsvr32.exe" /s mshtml.dll; done      # wine.sh made the prefix without it
mkdir "$C/secret"; printf TOPSECRET > "$C/secret/secret.txt"; echo '<s>TOPSECRET</s>' > "$C/secret/secret.xml"; echo '<body>TOPSECRET</body>' > "$C/secret/secret.html"; echo '#p{color:rgb(1,2,3)}' > "$C/secret/s.css"
python3 -c "import struct,sys;open(sys.argv[1],'wb').write(b'BM'+struct.pack('<IHHIIiiHHIIiiII',150,0,0,54,40,4,8,1,24,0,96,0,0,0,0)+b'\x10'*96)" "$C/secret/pic.bmp"
python3 "$H/mshtml/web.py" "$H/mshtml/web.html" port.txt web.txt & site=$!; for ((i = 0; i < 50; i++)); do [ -s port.txt ] && break; sleep 0.1; done
for ie in "Program Files" "Program Files (x86)"; do
    [ -f "$C/$ie/Internet Explorer/iexplore.exe" ] || continue
    rm -f web.txt; echo "== a web page, $ie"
    timeout -k 3 90 "$WEB_TEST_WINE/bin/wine" "C:\\$ie\\Internet Explorer\\iexplore.exe" "http://127.0.0.1:$(cat port.txt)/" & app=$!
    for ((i = 0; i < 400; i++)); do [ -s web.txt ] && break; sleep 0.2; done; sleep 0.2
    cat web.txt || fail "the page didn't report"; [ "$(grep -c '^ok' web.txt)" = 25 ] && ! grep -v '^ok' web.txt || bad=1
    "$WEB_TEST_WINE/bin/wineserver" -k; wait $app
done
kill $site

# an ActiveX control goes where its element goes
if bash "$H/programs.sh" moves; then
    for dir in "${dirs[@]}"; do
        exe=moves-x86_64.exe; [ $dir = syswow64 ] && exe=moves-i686.exe; echo "== a control that moves, $dir"
        timeout -k 3 60 "$WEB_TEST_WINE/bin/wine" $exe "C:\\windows\\$dir\\mshta.exe" 'C:\web\moves.hta' 2>/dev/null | tr -d '\r' > moves.txt || fail "the control didn't show"
        tr '\n' ';' < moves.txt; echo
        [ "$(grep -xE '0 0|0 -40|0 60|30 60|120 60' moves.txt | tr '\n' ';')" = "0 0;0 -40;0 60;30 60;120 60;" ] || fail "the control isn't where its element is"
        [ "$(wc -l < moves.txt)" -gt 8 ] || fail "the control jumped where its element moved slowly"
    done
else echo "note: the moving control isn't tested"; fi

# a double click on an HTML application, and one started with arguments
mkdir -p "$C/a b"; cp "$H/mshtml/args.hta" "$C/a b/x y.hta"
run 60 start /wait 'C:\a b\x y.hta' one "two three"
cat "$C/args.txt"; [ "$(tr -d '\r' < "$C/args.txt")" = '"C:\a b\x y.hta" one "two three"' ] || fail "wrong command line"
exit $bad

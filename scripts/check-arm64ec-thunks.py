#!/usr/bin/env python3
"""check-arm64ec-thunks.py OBJDUMP DLL...: fails when an ARM64X DLL (with its symbols) has an ARM64EC entry thunk named as
one of functions returning a plain value whose code is that of functions returning an object through a hidden pointer: x64
code calling such a function would pass its arguments one place off (scripts/arm64ec-thunks.c)."""
import re
import subprocess
import sys

failed = False
for dll in sys.argv[2:]:
    code = subprocess.run([sys.argv[1], "-d", "--no-show-raw-insn", dll], capture_output=True, text=True, check=True).stdout
    thunks = re.findall(r"<(\$ientry_thunk\$cdecl\$(\w+)[^>]*)>:\n((?:.+\n)+)", code)
    if not thunks:
        sys.exit("%s: no ARM64EC entry thunks with their names found" % dll)
    for name, result, body in thunks:
        if result in ("v", "i8", "f", "d") and re.search(r"mov\s+x19, x0\n.*mov\s+x8, x0\n", body):
            print("%s: %s takes a hidden return pointer" % (dll, name), file=sys.stderr)
            failed = True
sys.exit(failed)

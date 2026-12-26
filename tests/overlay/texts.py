#!/usr/bin/env python3
"""Every text is translated into every language, with its placeholders, and the menu's fonts have every character of the
menu's. usage: tests/overlay/texts.py   (needs build/src/wine-patched with the patches applied, for the fonts)"""
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
import texts  # noqa: E402


def characters(path):
    """The characters a font has, from its cmap table."""
    data, found = path.read_bytes(), set()
    count = struct.unpack_from(">H", data, 4)[0]
    tables = {data[12 + 16 * i:16 + 16 * i]: struct.unpack_from(">I", data, 20 + 16 * i)[0] for i in range(count)}
    cmap = tables[b"cmap"]
    for i in range(struct.unpack_from(">H", data, cmap + 2)[0]):
        at = cmap + struct.unpack_from(">I", data, cmap + 8 + 8 * i)[0]
        kind = struct.unpack_from(">H", data, at)[0]
        if kind == 4:
            half = struct.unpack_from(">H", data, at + 6)[0] // 2
            ends = struct.unpack_from(f">{half}H", data, at + 14)
            starts = struct.unpack_from(f">{half}H", data, at + 16 + 2 * half)
            for first, last in zip(starts, ends):
                found.update(range(first, last + 1))
        elif kind == 12:
            for g in range(struct.unpack_from(">I", data, at + 12)[0]):
                first, last = struct.unpack_from(">II", data, at + 16 + 12 * g)
                found.update(range(first, last + 1))
    return found


failed = subprocess.run([sys.executable, ROOT / "scripts/texts.py", "--check"]).returncode != 0
print("FAILED  the translations" if failed else "ok      every text in every language")
fonts = ROOT / "build/src/wine-patched/programs/pogueoverlay"
for language in texts.LANGUAGES:
    own = language if language in ("zh-CN", "zh-TW", "ja", "ko", "hi", "th", "ar") else "latin"
    wanted = [t for groups, t in texts.read(language).values() if "menu" in groups] if language != "en" else \
        [t for t, (groups, _) in texts.read("mi").items() if "menu" in groups]
    for style in ("regular", "bold"):
        # a line is drawn in one font: the language's, or else the Latin one
        has = [characters(next(fonts.glob(f"menu-{name}-{style}.?tf"))) for name in dict.fromkeys((own, "latin"))]
        missing = [t for t in wanted if not any({ord(c) for c in t if c >= " "} <= each for each in has)]
        failed |= bool(missing)
        print(f"FAILED  {language} {style} can't draw {missing}" if missing else f"ok      {language} {style}")
sys.exit(failed)

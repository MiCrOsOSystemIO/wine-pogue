#!/usr/bin/env python3
"""Make the in-game menu's fonts (programs/pogueoverlay/menu-*.ttf and .otf in Wine) from the full Noto fonts, and the
patch that adds them. Run it after changing the menu's texts in Chinese, Japanese or Korean (i18n/): only the
characters they use are in the fonts.

usage: scripts/overlay-fonts.py <folder of NotoSans*.ttf> <folder of NotoSansCJK-*.ttc>
Needs fonttools (pip install fonttools).
"""
import io, pathlib, subprocess, sys, tempfile
from fontTools import merge, subset
from fontTools.ttLib import TTCollection, TTFont
sys.dont_write_bytecode = True
from texts import read

root = pathlib.Path(__file__).resolve().parent.parent
wine = root / "build/src/wine"
out = wine / "programs/pogueoverlay"
patch = root / "patches/wine/1737-overlay-fonts.patch"
HEADER = """Subject: pogueoverlay: Fonts for the menu, in every language it has

Cut-down Noto fonts (SIL Open Font License 1.1, licences/noto-fonts.txt), so the menu is drawn the same everywhere,
whatever fonts a computer has. Made by scripts/overlay-fonts.py.
"""


def every(*ranges):
    return {c for a, b in ranges for c in range(a, b + 1)}


ASCII = every((0x20, 0x7E), (0xA0, 0xFF), (0x2010, 0x2027), (0x202F, 0x203A), (0xFFFD, 0xFFFD))
# Latin with its extensions (Māori, Turkish, Polish, Vietnamese ...), Greek, Cyrillic, punctuation, currency
LATIN = ASCII | every((0x100, 0x24F), (0x2B0, 0x36F), (0x370, 0x3FF), (0x400, 0x52F), (0x1E00, 0x1EFF), (0x20A0, 0x20BF),
                      (0x2100, 0x2122), (0x2212, 0x2212))
JOINERS = every((0x200C, 0x200F), (0x25CC, 0x25CC))
ALPHABETS = {"hi": ("Devanagari", every((0x900, 0x97F))), "th": ("Thai", every((0xE00, 0xE7F))),
             "ar": ("Arabic", every((0x600, 0x6FF)))}
CJK = {"zh-CN": ("Noto Sans CJK SC", "上午下午年月日"), "zh-TW": ("Noto Sans CJK TC", "上午下午年月日"),
       "ja": ("Noto Sans CJK JP", "午前午後年月日"), "ko": ("Noto Sans CJK KR", "오전오후년월일")}


def cut(font, chars):
    o = subset.Options(hinting=False, glyph_names=False, notdef_outline=True, name_IDs=[0, 1, 2, 13, 14],
                       drop_tables=["vhea", "vmtx", "VORG", "BASE"])
    s = subset.Subsetter(o)
    s.populate(unicodes=chars)
    s.subset(font)
    return font


def save(font, lang, bold):
    """Under a name of its own, so no font of the computer's is taken for it."""
    names, family, style = font["name"], "Pogue Menu " + lang, "Bold" if bold else "Regular"
    for number, text in ((1, family), (2, style), (3, f"{family} {style}"), (4, f"{family} {style}"),
                         (6, f"PogueMenu{lang.replace('-', '')}-{style}")):
        names.removeNames(nameID=number)
        names.setName(text, number, 3, 1, 0x409)
    font["head"].modified = font["head"].created
    font.recalcTimestamp = False
    name = f"menu-{lang}-{style.lower()}." + ("otf" if "CFF " in font else "ttf")
    font.save(out / name)
    print(f"{name}: {len(font.getBestCmap())} characters, {(out / name).stat().st_size} bytes")
    return "programs/pogueoverlay/" + name


def main(folder, cjk):
    folder, cjk = pathlib.Path(folder), pathlib.Path(cjk)
    files = []
    for bold in (False, True):
        style = "Bold" if bold else "Regular"
        latin = folder / f"NotoSans-{style}.ttf"
        files.append(save(cut(TTFont(latin), LATIN), "latin", bold))
        for lang, (script, chars) in ALPHABETS.items():
            with tempfile.TemporaryDirectory() as tmp:
                cut(TTFont(latin), ASCII - JOINERS).save(f"{tmp}/latin.ttf")
                cut(TTFont(folder / f"NotoSans{script}-{style}.ttf"), (chars | JOINERS)).save(f"{tmp}/script.ttf")
                font = merge.Merger(merge.Options(drop_tables=["vhea", "vmtx"])).merge([f"{tmp}/script.ttf", f"{tmp}/latin.ttf"])
            # both fonts' notices
            old = TTFont(latin)["name"].getDebugName(0)
            if old not in (font["name"].getDebugName(0) or ""):
                font["name"].setName(f"{font['name'].getDebugName(0)}; {old}", 0, 3, 1, 0x409)
            files.append(save(font, lang, bold))
        for lang, (face, more) in CJK.items():
            texts = "".join(t for groups, t in read(lang).values() if "menu" in groups)
            font = next(f for f in TTCollection(cjk / f"NotoSansCJK-{style}.ttc", lazy=True).fonts
                        if f["name"].getDebugName(1) == face)
            files.append(save(cut(font, {ord(c) for c in texts + more} | ASCII), lang, bold))
    # the patch, against an empty tree: git's own binary form
    with tempfile.TemporaryDirectory() as tmp:
        git = lambda *a: subprocess.run(["git", "-C", tmp, *a], check=True, capture_output=True).stdout
        git("init", "-q")
        for name in files:
            target = pathlib.Path(tmp, name)
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes((wine / name).read_bytes())
        git("add", ".")
        patch.write_bytes(HEADER.encode() + git("diff", "--cached", "--binary", "--no-color", "4b825dc642cb6eb9a060e54bf8d69288fbee4904"))
    print(f"{patch.name}: {patch.stat().st_size} bytes")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])

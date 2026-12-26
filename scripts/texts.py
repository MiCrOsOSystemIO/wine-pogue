#!/usr/bin/env python3
"""wine-pogue's own texts (i18n/*.po, one file per language; English is the key) into what uses them:
include/wine/poguetext.h in the Wine source (build/src/wine) and webengine/texts.js.

usage: scripts/texts.py           write both
       scripts/texts.py --check   say whether both are current, and whether the .po files are whole
"""
import ast, json, pathlib, re, sys

root = pathlib.Path(__file__).resolve().parent.parent
HEADER = root / "build/src/wine/include/wine/poguetext.h"
SCRIPT = root / "webengine/texts.js"
# in the menus' order; right to left: Arabic
LANGUAGES = ["en", "mi", "zh-CN", "zh-TW", "fr", "ru", "es", "pt-BR", "de", "ja", "ko", "it", "pl", "uk", "tr", "hi", "id", "vi", "th", "ar",
             "en-x-pirate"]
GROUPS = ("menu", "web", "system")   # "page" is the script's


def read(language):
    """{English: (groups, text)}"""
    texts, groups, key, value, into = {}, [], None, None, None

    def end():
        if key:
            texts[key] = (groups, value)
    for line in (root / f"i18n/{language}.po").read_text(encoding="utf8").splitlines() + [""]:
        if line.startswith("#."):
            groups = line[2:].replace(" ", "").split(",")
        elif line.startswith("msgid "):
            key, value, into = ast.literal_eval(line[6:]), "", "key"
        elif line.startswith("msgstr "):
            value, into = ast.literal_eval(line[7:]), "value"
        elif line.startswith('"'):
            if into == "key":
                key += ast.literal_eval(line)
            else:
                value += ast.literal_eval(line)
        elif not line:
            end()
            key = None
    return texts


def c(text):
    return 'L"' + text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'


def header(all_texts):
    first = all_texts["mi"]
    lines = ["/*", " * wine-pogue's own texts in every language it has, and which language to show",
             " * Made by scripts/texts.py from the .po files in wine-pogue's i18n: change those.", " *"]
    lines += (" " + ("* " + l if l else "*") for l in """This library is free software; you can redistribute it and/or
modify it under the terms of the GNU Lesser General Public
License as published by the Free Software Foundation; either
version 3 of the License, or (at your option) any later version.

This library is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
Lesser General Public License for more details.

An attribution must be kept, under section 7(b) of the GNU General
Public License 3 (see NOTICE in wine-pogue): "Based on wine-pogue by
Geoff Woollams, https://github.com/geoffwoollams/wine-pogue\"""".split("\n"))
    lines += [" */", "", "/* Define POGUE_TEXT_MENU, POGUE_TEXT_WEB or POGUE_TEXT_SYSTEM before including it: the texts wanted.",
              " * pogue_text() gives the translation of an English text, or the text itself. */", "",
              "#ifndef __WINE_POGUETEXT_H", "#define __WINE_POGUETEXT_H", "",
              "enum pogue_language", "{"]
    lines += [f"    POGUE_{l.upper().replace('-', '_')}," for l in LANGUAGES] + ["    POGUE_LANGUAGES", "};", ""]
    lines += ["static const WCHAR *const pogue_language_codes[POGUE_LANGUAGES] =", "{",
              "    " + ", ".join(f'L"{l}"' for l in LANGUAGES), "};", "",
              "/* the English text, then the others in the languages' order */",
              "static const WCHAR *const pogue_texts[][POGUE_LANGUAGES] =", "{"]
    done = set()
    # a text two groups have is there once
    for english, (groups, _) in first.items():
        used = [g for g in GROUPS if g in groups]
        if not used:
            continue
        lines.append("#if " + " || ".join(f"defined(POGUE_TEXT_{g.upper()})" for g in used))
        lines.append("    { " + c(english) + ",")
        lines += ["      " + c(all_texts[l][english][1]) + ("," if l != LANGUAGES[-1] else " },") for l in LANGUAGES[1:]]
        lines.append("#endif")
        done.add(english)
    lines += ["};", "", LOOKUP]
    return "\n".join(lines)


LOOKUP = r"""/* the best language for a locale: "pt_BR.UTF-8", "zh-Hant-HK", "de"; -1: none of ours */
static inline int pogue_match_language( const WCHAR *locale )
{
    WCHAR name[32];
    BOOL simplified, traditional;
    int i, len;

    for (i = 0; i < ARRAY_SIZE(name) - 1 && locale[i] && locale[i] != '.' && locale[i] != '@' && locale[i] != ':'; i++)
        name[i] = locale[i] == '_' ? '-' : locale[i];
    name[i] = 0;
    for (i = 0; i < POGUE_LANGUAGES; i++) if (!wcsicmp( name, pogue_language_codes[i] )) return i;
    for (len = 0; name[len] && name[len] != '-'; len++) {}
    if (len == 2 && !wcsnicmp( name, L"zh", 2 ))
    {
        for (i = 0; name[i]; i++) name[i] = towlower( name[i] );
        simplified = wcsstr( name, L"-hans" ) != NULL;
        traditional = wcsstr( name, L"-hant" ) || wcsstr( name, L"-tw" ) || wcsstr( name, L"-hk" ) || wcsstr( name, L"-mo" );
        return traditional && !simplified ? POGUE_ZH_TW : POGUE_ZH_CN;
    }
    if (len == 2 && !wcsnicmp( name, L"in", 2 )) return POGUE_ID;   /* its old code */
    for (i = 0; len && i < POGUE_LANGUAGES; i++)
        if (!wcsnicmp( name, pogue_language_codes[i], len ) && (!pogue_language_codes[i][len] || pogue_language_codes[i][len] == '-')) return i;
    return -1;
}

/* the language: WINE_UWP_LANGUAGE (a launcher's), else the computer's; env reads a variable */
static inline int pogue_find_language( BOOL (*env)( const WCHAR *name, WCHAR *value, DWORD size ) )
{
    static const WCHAR *const names[] = { L"LC_ALL", L"LC_MESSAGES", L"LANG" };
    WCHAR value[256], *p;
    int i, found;

    if (env( L"WINE_UWP_LANGUAGE", value, ARRAY_SIZE(value) ) && (found = pogue_match_language( value )) >= 0) return found;
    if (env( L"LANGUAGE", value, ARRAY_SIZE(value) ))
        for (p = value; p; p = wcschr( p, ':' ) ? wcschr( p, ':' ) + 1 : NULL)
            if ((found = pogue_match_language( p )) >= 0) return found;
    for (i = 0; i < ARRAY_SIZE(names); i++)
        if (env( names[i], value, ARRAY_SIZE(value) ))
            return (found = pogue_match_language( value )) >= 0 ? found : POGUE_EN;
    if (GetUserDefaultLocaleName( value, LOCALE_NAME_MAX_LENGTH ) && (found = pogue_match_language( value )) >= 0) return found;
    return POGUE_EN;
}

static inline BOOL pogue_own_env( const WCHAR *name, WCHAR *value, DWORD size )
{
    DWORD len = GetEnvironmentVariableW( name, value, size );
    return len && len < size;
}

static int pogue_language = -1;

static inline int pogue_get_language(void)
{
    if (pogue_language < 0) pogue_language = pogue_find_language( pogue_own_env );
    return pogue_language;
}

static inline const WCHAR *pogue_text( const WCHAR *english )
{
    int language = pogue_get_language(), i;

    if (language != POGUE_EN)
        for (i = 0; i < ARRAY_SIZE(pogue_texts); i++)
            if (!wcscmp( pogue_texts[i][0], english )) return pogue_texts[i][language];
    return english;
}

/* what MessageBox is given beside its other flags */
static inline UINT pogue_box_flags(void)
{
    return pogue_get_language() == POGUE_AR ? MB_RTLREADING | MB_RIGHT : 0;
}

#endif /* __WINE_POGUETEXT_H */
"""


def script(all_texts):
    table = {l: {k: v[1] for k, v in t.items() if "page" in v[0]} for l, t in all_texts.items()}
    return ("'use strict';\n/* the web engine's own texts, made by scripts/texts.py from i18n/*.po: change those */\n"
            f"const TEXTS = {json.dumps(table, ensure_ascii=False, indent=1)};\n" + """
/* the best of them for a locale ("pt_BR.UTF-8", "zh-Hant-HK"); undefined: none of ours */
function match(locale) {
  const name = String(locale || '').split(/[.@:]/)[0].replace(/_/g, '-').toLowerCase(), base = name.split('-')[0];
  const codes = ['en', ...Object.keys(TEXTS)], exact = codes.find(c => c.toLowerCase() === name);
  if (exact) return exact;
  if (base === 'zh') return /-(hant|tw|hk|mo)/.test(name) && !name.includes('-hans') ? 'zh-TW' : 'zh-CN';
  if (base === 'in') return 'id';
  return codes.find(c => c.split('-')[0] === base);
}

/* WINE_UWP_LANGUAGE (a launcher's), else the computer's */
function language(env) {
  for (const l of [env.WINE_UWP_LANGUAGE, ...String(env.LANGUAGE || '').split(':')]) { const found = l && match(l); if (found) return found; }
  return match(env.LC_ALL || env.LC_MESSAGES || env.LANG) || 'en';
}

const shown = language(process.env);
module.exports = { match, language, code: shown, rtl: shown === 'ar', text: english => (TEXTS[shown] || {})[english] || english };
""")


def main():
    all_texts = {l: read(l) for l in LANGUAGES[1:]}
    faults = 0
    marks = lambda s: [m for m in re.findall(r"%[sd%]", s) if m != "%%"]
    for l, texts in all_texts.items():
        for english, (groups, _) in all_texts["mi"].items():
            text = texts.get(english, ((), ""))
            if not text[1] or text[0] != groups or marks(text[1]) != marks(english):
                print(f"{l}: {english!r} has no translation, or one with other % signs or groups")
                faults += 1
        faults += len(texts.keys() - all_texts["mi"].keys())
    if faults:
        sys.exit(f"{faults} faults")
    for path, text in ((HEADER, header(all_texts)), (SCRIPT, script(all_texts))):
        if "--check" not in sys.argv:
            path.write_text(text, encoding="utf8")
        elif path.read_text(encoding="utf8") != text:
            sys.exit(f"{path.relative_to(root)} is not current: run scripts/texts.py")


if __name__ == "__main__":
    main()

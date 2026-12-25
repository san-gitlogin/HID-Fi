#!/usr/bin/env python3
"""Makes hid_fi/km_tables.h: the keyboard layouts the board knows without asking the computer (D-56).

    python3 tools/keymaps/make.py --linux linux.json --windows win.json --mac mac.json

A table comes from xkeyboard-config (free to use, notice below) and is then held against what a real Windows and a real
macOS do with every key. Where a system gives another character on a key, that one key follows the system; how many keys
that were is printed and kept in the header. The inputs are readings of whole layouts (Apple's and Microsoft's too), so
they stay out of this repository; the output holds only which key makes which of the 94 ASCII characters.

linux.json    [{layout, variant, levels: 4 rows of 48}]                 libxkbcommon
win.json      {layouts: [{id, levels: 6 rows of 49}]}                   ToUnicodeEx: plain, Shift, AltGr, both, Caps, Caps+Shift
mac.json      [{id, levels: 8 rows of 48}]                              UCKeyTranslate, ANSI keyboard: plain, Shift, Option,
                                                                        both, Cmd, Cmd+Shift, Caps, Caps+Shift
A cell is the character, or U+25CC and what the accent key gives when Space follows.
"""
import argparse
import json
from pathlib import Path

SHIFT, ALTGR, SPACE, CAPS = 1, 2, 4, 8
USAGES = ([0x35] + list(range(0x1E, 0x28)) + [0x2D, 0x2E, 0x14, 0x1A, 0x08, 0x15, 0x17, 0x1C, 0x18, 0x0C, 0x12, 0x13, 0x2F, 0x30, 0x31,
          0x04, 0x16, 0x07, 0x09, 0x0A, 0x0B, 0x0D, 0x0E, 0x0F, 0x33, 0x34, 0x64, 0x1D, 0x1B, 0x06, 0x19, 0x05, 0x11, 0x10, 0x36, 0x37, 0x38, 0x87])
XKB_DEAD = {"fe50": "`", "fe51": "'", "fe52": "^", "fe53": "~", "fe57": '"', "fe5b": ","}
CHARS = [chr(c) for c in range(33, 127)]
WINDOWS, MAC, LINUX = 1, 2, 3                       # HostOS in hid_fi.ino

# id, name, Windows layout, Mac layout, xkeyboard-config layout[:variant]
LAYOUTS = [
    ("gb", "British", "00000809", "British", "gb"),
    ("us-intl", "US International", "00020409", "USInternational-PC", "us:intl"),
    ("fr", "French (AZERTY)", "0000040c", "French", "fr"),
    ("fr-bepo", "French (BÉPO)", "0002040c", None, "fr:bepo"),
    ("be", "Belgian (AZERTY)", "0001080c", "Belgian", "be"),
    ("ca-fr", "Canadian French", "00001009", "CanadianFrench-PC", "ca"),
    ("ca-multi", "Canadian Multilingual", "00011009", "Canadian-CSA", "ca:multix"),
    ("de", "German (QWERTZ)", "00000407", "German", "de"),
    ("ch-de", "Swiss German", "00000807", "SwissGerman", "ch"),
    ("ch-fr", "Swiss French", "0000100c", "SwissFrench", "ch:fr"),
    ("es", "Spanish", "0000040a", "Spanish-ISO", "es"),
    ("latam", "Latin American Spanish", "0000080a", "LatinAmerican", "latam"),
    ("pt", "Portuguese (Portugal)", "00000816", "Portuguese", "pt"),
    ("br", "Portuguese (Brazil, ABNT2)", "00010416", "Brazilian-ABNT2", "br"),
    ("it", "Italian", "00000410", "Italian-Pro", "it"),
    ("nl", "Dutch", "00000413", None, "nl"),
    ("se", "Swedish", "0000041d", "Swedish-Pro", "se"),
    ("fi", "Finnish", "0000040b", "Finnish", "fi"),
    ("no", "Norwegian", "00000414", "Norwegian", "no"),
    ("dk", "Danish", "00000406", "Danish", "dk"),
    ("is", "Icelandic", "0000040f", "Icelandic", "is"),
    ("ee", "Estonian", "00000425", "Estonian", "ee"),
    ("lv", "Latvian", "00020426", "Latvian", "lv"),
    ("lt", "Lithuanian", "00010427", None, "lt"),
    ("pl", "Polish (Programmers)", "00000415", None, "pl"),
    ("cz", "Czech (QWERTZ)", "00000405", "Czech", "cz"),
    ("cz-qwerty", "Czech (QWERTY)", "00010405", "Czech-QWERTY", "cz:qwerty"),
    ("sk", "Slovak (QWERTZ)", "0000041b", "Slovak", "sk"),
    ("sk-qwerty", "Slovak (QWERTY)", "0001041b", "Slovak-QWERTY", "sk:qwerty"),
    ("hu", "Hungarian", "0000040e", "Hungarian", "hu"),
    ("ro", "Romanian", "00010418", "Romanian-Standard", "ro"),
    ("hr", "Croatian", "0000041a", "Croatian-PC", "hr"),
    ("si", "Slovenian", "00000424", "Slovenian", "si"),
    ("rs-latin", "Serbian (Latin)", "0000081a", "Serbian-Latin", "rs:latin"),
    ("al", "Albanian", "0000041c", "Albanian", "al"),
    ("mt", "Maltese", "0001043a", "Maltese", "mt"),
    ("tr", "Turkish Q", "0000041f", "Turkish-QWERTY-PC", "tr"),
    ("tr-f", "Turkish F", "0001041f", "Turkish-Standard", "tr:f"),
    ("vn", "Vietnamese", "0000042a", None, "vn"),
    ("dvorak", "Dvorak", "00010409", "Dvorak", "us:dvorak"),
    ("colemak", "Colemak", "00060409", "Colemak", "us:colemak"),
]
NOTICE = """// Which key makes which character: from xkeyboard-config (https://www.freedesktop.org/wiki/Software/XKeyboardConfig),
// whose authors permit use, copying, modification and distribution without fee as long as this notice stays:
//   Copyright 1996 by Joseph Moss; (C) 2002-2007 Free Software Foundation, Inc.; (C) Dmitry Golubev, 2003-2004;
//   (C) 2004, Gregory Mokhin; (C) 2006 Erdal Ronahi, and others. Provided "as is", without warranty of any kind.
// Keys on which a real Windows or macOS gave another character follow that system (tools/keymaps/make.py)."""


def grid(levels, xkb=False):
    """(usage, shift|altgr) -> (character, needs Space after it)."""
    g = {}
    for mods, row in enumerate(levels[:4]):
        for u, cell in zip(USAGES, row):
            if cell.startswith("\u25cc"):
                c = XKB_DEAD.get(cell[1:]) if xkb else cell[1:]
                g[u, mods] = (c if c and len(c) == 1 else None, SPACE)
            else:
                g[u, mods] = (cell if len(cell) == 1 else None, 0)
    return g


def text(g):
    """character -> (usage, flags): a plain key before an accent key, fewer modifiers first."""
    out = {}
    for f in (0, SPACE):
        for mods in range(4):
            for u in USAGES:
                c, dead = g.get((u, mods), (None, 0))
                if c in CHARS and c not in out and dead == f:
                    out[c] = (u, mods | f)
    return out


def with_caps(table, caps):
    return {c: (u, f | (CAPS if u in caps else 0)) for c, (u, f) in table.items()}


def caps_keys(plain, shift, cplain):
    return {u for u, a, b, c in zip(USAGES, plain, shift, cplain) if a != b and c == b}


def follow(base, real):
    """base, with every key that the real system disagrees about taken from the system."""
    want = text(real)
    out, changed = {}, []
    for c in want:
        k = base.get(c)
        if k and real.get((k[0], k[1] & 3)) == (c, k[1] & SPACE):
            out[c] = k
        else:
            out[c] = want[c]
            changed.append(c)
    return out, changed


def row(t):
    return ",".join("{0x%02x,%d}" % t.get(c, (0, 0)) for c in CHARS)


def main():
    ap = argparse.ArgumentParser()
    for a in ("linux", "windows", "mac"):
        ap.add_argument("--" + a, required=True)
    ap.add_argument("--out", default=str(Path(__file__).resolve().parents[2] / "hid_fi" / "km_tables.h"))
    a = ap.parse_args()
    lin = {o["layout"] + (":" + o["variant"] if o["variant"] else ""): o["levels"] for o in json.load(open(a.linux, encoding="utf-8"))}
    win = {o["id"]: o["levels"] for o in json.load(open(a.windows, encoding="utf-8"))["layouts"]}
    mac = {o["id"].split(".")[-1]: o["levels"] for o in json.load(open(a.mac, encoding="utf-8"))}
    rows = []
    for id_, name, w, m, x in LAYOUTS:
        xg = grid(lin[x], xkb=True)
        base = text(xg)
        letters = {u for u in USAGES if (xg.get((u, 0), ("", 0))[0] or "").isalpha()}
        tables = {LINUX: (with_caps(base, letters), [])}
        for os_, src, key, ci in ((WINDOWS, win, w, 4), (MAC, mac, m, 6)):
            if not key:
                continue
            lv = src[key]
            t, changed = follow(base, grid(lv))
            tables[os_] = (with_caps(t, caps_keys(lv[0], lv[1], lv[ci])), changed)
        merged = []
        for os_, (t, changed) in sorted(tables.items()):
            for e in merged:
                if e[1] == t:
                    e[0].append(os_)
                    break
            else:
                merged.append([[os_], t, changed])
        for oses, t, changed in merged:
            if len(t) < 90:                          # Vietnamese on Linux has no digits without AltGr states we do not press
                print(f"{id_:10} left out on {oses}: only {len(t)} of 94")
                continue
            rows.append((id_, name, sum(1 << o for o in oses), t))
            gone = "".join(c for c in CHARS if c not in t)
            print(f"{id_:10} {'+'.join({1: 'windows', 2: 'mac', 3: 'linux'}[o] for o in oses):20} {len(t):3} of 94"
                  f"{'  no key: ' + gone if gone else ''}{'  follows the system for: ' + ''.join(changed) if changed else ''}")
    out = ["// km_tables.h - made by tools/keymaps/make.py; do not edit.", "//", NOTICE, "#pragma once", '#include "keymap.h"', "",
           "namespace km {", "// id, name, the systems it is right on (bits 1 << HostOS), then '!'..'~': {usage, flags}",
           "static const Builtin BUILTIN[] = {"]
    out += ['{"%s","%s",%d,{%s}},' % (i, n.replace("É", "\\xc3\\x89\" \""), o, row(t)) for i, n, o, t in rows]
    out += ["};", "}  // namespace km", ""]
    Path(a.out).write_text("\n".join(out), encoding="utf-8")
    print(len(rows), "tables")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""tests/vectors/languages.json: every language there is a real text or an alphabet for, one entry each (D-58).

    python3 -I tools/langs/make.py <folder with misc/, core/ and udhr/ unpacked>

Sources, not kept in the repo: Unicode CLDR 48 (npm cldr-misc-full, cldr-localenames-full; Unicode License v3) - the letters
a language is written with; the Universal Declaration of Human Rights, article 1 (npm udhr 6; the UN's translations) - real
sentences. An entry: name, "a": its letters (a mark stands on a letter), "t": its sentence.
"""
import html
import json
import pathlib
import re
import sys
import unicodedata as u

OUT = pathlib.Path(__file__).resolve().parents[2] / "tests" / "vectors" / "languages.json"


def members(s):
    """The letters of a CLDR set such as [a b {ch} \\u200C क-ह]."""
    out, i, s = [], 0, s.strip()[1:-1]

    def one(i):
        if s[i] == "\\":
            m = re.match(r"u([0-9A-Fa-f]{4})|U([0-9A-Fa-f]{8})|x\{([0-9A-Fa-f]+)\}", s[i + 1:])
            return (chr(int(m[1] or m[2] or m[3], 16)), i + 1 + m.end()) if m else (s[i + 1], i + 2)
        return s[i], i + 1
    while i < len(s):
        if s[i] == " ":
            i += 1
        elif s[i] == "{":
            j, t = i + 1, ""
            while s[j] != "}":
                c, j = one(j)
                t += c
            out.append(t)
            i = j + 1
        else:
            c, i = one(i)
            if i < len(s) - 1 and s[i] == "-":
                d, i = one(i + 1)
                out += [chr(x) for x in range(ord(c), ord(d) + 1)]
            else:
                out.append(c)
    return out


def letters(d):
    main = members(d["exemplarCharacters"])
    whole = [x for x in main if len(x) == 1 and u.category(x).startswith("L") and "VOWEL" not in u.name(x, "")]
    base = whole[len(whole) // 2] if whole else "a"         # an ordinary letter: marks do not join the first one everywhere
    out = []
    for x in main + [y for y in members(d.get("auxiliary", "[]")) if len(main) < 2000]:
        if u.category(x[0]) == "Cf":
            continue                                    # joiners alone are nothing; the sentences have them in place
        out += [base + x if u.category(x[0]).startswith("M") else x]
        if len(x) == 1 and x.upper() != x and len(x.upper()) == 1:
            out.append(x.upper())
    digits = "".join(c for x in members(d.get("numbers", "[]")) for c in x if u.category(c) == "Nd" and not c.isascii())
    seen = dict.fromkeys(out)
    return " ".join(seen) + (" " + digits if digits else "")


def article(t):
    body = re.sub(r"\s+", " ", t)
    m = re.search(r"<article[^>]*data-number=\"1\"[^>]*>(.*?)</article>", body) or re.search(r"<article[^>]*>(.*?)</article>", body)
    paras = re.findall(r"<p>(.*?)</p>", m[1] if m else body)
    s = html.unescape(re.sub(r"<[^>]+>", "", " ".join(paras))).strip()
    return re.sub(r"\s+", " ", s)


def main(src):
    src, all_ = pathlib.Path(src), {}
    for f in sorted((src / "udhr/package/declaration").glob("*.html")):
        t = f.read_text(encoding="utf8")
        s = article(t)
        if len(s) < 10:
            print("no text:", f.stem, repr(s[:40]))
            continue
        cut = s[:400]
        if len(s) > 400 and " " in cut:
            cut = cut[:cut.rfind(" ")]
        name = html.unescape(re.search(r"<title>(.*?)</title>", t)[1])
        lang = re.search(r'\blang="([^"]+)"', t)
        all_["t:" + f.stem] = {"name": name, "lang": lang[1] if lang else "", "t": cut}
    names = json.loads((src / "core/package/main/en/languages.json").read_text(encoding="utf8"))["main"]["en"]["localeDisplayNames"]["languages"]
    had = {}
    for f in sorted((src / "misc/package/main").glob("*/characters.json"), key=lambda f: (len(f.parent.name), f.parent.name)):
        loc = f.parent.name
        a = letters(json.loads(f.read_text(encoding="utf8"))["main"][loc]["characters"])
        lang = loc.split("-")[0]
        if len(a) < 3 or a in had.get(lang, ()):
            continue                                    # a country that writes the language with the same letters
        had.setdefault(lang, []).append(a)
        all_["a:" + loc] = {"name": names.get(lang, lang) + (f" ({loc})" if "-" in loc else ""), "lang": loc, "a": a}
    OUT.write_text("{\n" + ",\n".join(json.dumps(k) + ": " + json.dumps(v, ensure_ascii=False, separators=(",", ":")) for k, v in all_.items()) + "\n}\n",
                   encoding="utf8")
    print(len(all_), "entries,", OUT.stat().st_size, "bytes")


if __name__ == "__main__":
    main(sys.argv[1])

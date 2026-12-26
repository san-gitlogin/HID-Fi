"""Every language into a real window (D-57, D-58): each one its own case, letter for letter, and how fast.

    python3 companion/tests/languages_real.py [chromium|webkit|firefox|chrome] [--only tam,hi] [--part 1/2]

One case is one language (tests/vectors/languages.json, tools/langs/make.py), and each goes in five ways:
  sentence  its real sentence, or its letters, into a text box
  letters   every letter it is written with, capitals and its own digits too, into a text area
  mixed     with English, digits, an emoji and a line end, as people write, into a text area
  apart     letters and marks as separate characters (NFD) - what some keyboards and Mac file names hold - into an editor
  secret    into a password box
Then every letter Unicode has (every script there is, historic ones too). Types only into the window it opened, only when it is in front, only on a
Mac nobody has touched for two minutes. A text that must not arrive proves that the check can fail.
"""
import argparse
import json
import pathlib
import statistics
import subprocess
import sys
import time
import unicodedata as u

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from insert_real import INSERT, MAC, bring, idle, in_front  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parents[2]
PAGE = ('<meta charset=utf8><title>HID-Fi languages</title><input id=i style="width:90%"><input id=p type=password style="width:90%">'
        '<textarea id=t rows=8 style="width:90%"></textarea><div id=d contenteditable style="min-height:3em;border:1px solid"></div>')
GET = "i=>{const e=document.getElementById(i);return e.isContentEditable?e.innerText:e.value}"
CLEAR = "i=>{const e=document.getElementById(i);if(e.isContentEditable)e.innerText='';else e.value='';e.focus()}"


# Chromium on Linux leaves out typed letters beyond U+FFFF, from any keyboard (Firefox takes them; both tried 2026-12-26).
SHORT = [False]


def ways(v):
    w = every_way(v)
    return {k: (b, "".join(c for c in t if c <= "\uffff").strip()) for k, (b, t) in w.items() if any("\x21" < c <= "\uffff" for c in t)} if SHORT[0] else w


def every_way(v):
    s, a = v.get("t") or v["a"], v.get("a") or v["t"]
    s, a = s[:900].strip(), a[:900].strip()                # Chinese has thousands: the every-letter part has them all
    short = " ".join(s.split(" ")[:6])[:60].strip()
    return {"sentence": ("i", s), "letters": ("t", a), "mixed": ("t", f"{short} and English 2026 🙂\n{short}, (50%) \"OK\"! end"),
            "apart": ("d", u.normalize("NFD", s[:160]).strip()), "secret": ("p", short + "9$")}


class Typist:
    def __init__(self, pid):
        self.p = subprocess.Popen([INSERT, str(pid), "lines"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, encoding="utf8")

    def put(self, text):
        self.p.stdin.write(json.dumps(text) + "\n")
        self.p.stdin.flush()
        return json.loads(self.p.stdout.readline())


def arrive(pg, box, want, within=2.5):
    """What is in the box, once it is right - or no letter has come for a while (a busy computer shows rare ones slowly)."""
    last, end = None, time.time() + within
    while True:
        got = pg.evaluate(GET, box).replace("\xa0", " ")
        if got == want or got.rstrip("\n") == want:
            return want
        if got != last:
            last, end = got, time.time() + within
        if time.time() > end:
            return got.rstrip("\n")
        time.sleep(.01)


def every_letter():
    """Every letter, mark, digit and symbol Unicode has given out, by hundreds; a mark on a circle that is there for it."""
    now = []
    for c in range(0x21, 0x110000):
        k = u.category(chr(c))
        if k[0] in "LMNSP" and not 0xF900 <= c <= 0xFAFF and not 0x2F800 <= c <= 0x2FA1F:
            now.append(("\u25cc" if k[0] == "M" else "") + chr(c))
            if len(now) == 250:
                yield "".join(now)
                now = []
    yield "".join(now)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("engine", nargs="?", default="chromium")
    ap.add_argument("--only", default="")
    ap.add_argument("--part", default="1/1")
    ap.add_argument("--no-every", action="store_true")
    ap.add_argument("--pieces", default="", help="of every letter only the pieces that begin with these: 2E0B3,25CC")
    ap.add_argument("--now", action="store_true", help="do not wait for two quiet minutes")
    ap.add_argument("--out", default="")
    o = ap.parse_args()
    SHORT[0] = sys.platform == "linux" and o.engine == "chromium"
    langs = json.loads((ROOT / "tests/vectors/languages.json").read_text(encoding="utf8"))
    k, n = map(int, o.part.split("/"))
    names = [x for i, x in enumerate(langs) if i % n == k - 1 and (not o.only or x.split(":")[1] in o.only.split(","))]
    kept = pathlib.Path(o.out) if o.out else None
    have = json.loads(kept.read_text(encoding="utf8")) if kept and kept.exists() else {}
    out, wrong, speed, every = have.get("right", {}), have.get("wrong", []), have.get("speed", []), have.get("every", 0)
    pieces = [] if o.no_every or o.only else [t for i, t in enumerate(every_letter()) if i % n == k - 1 and not (SHORT[0] and t[-1] > "\uffff")]
    if o.pieces:
        pieces = [t for t in every_letter() if f"{ord(t[0]):04X}" in o.pieces.split(",")]
    names = [x for x in names if x not in out]
    from playwright.sync_api import sync_playwright

    class Interrupted(Exception):
        pass

    def keep():
        if kept:
            kept.write_text(json.dumps({"right": out, "wrong": wrong, "speed": speed, "every": every}, ensure_ascii=False), encoding="utf8")

    def sitting():
        """One window, until all is done or somebody wants the computer."""
        nonlocal every
        with sync_playwright() as p:
            before = in_front()
            kw = {"channel": "chrome"} if o.engine == "chrome" else {}
            b = getattr(p, "chromium" if o.engine == "chrome" else o.engine).launch(headless=False, **kw)
            try:
                pg = b.new_page()
                pg.set_content(PAGE)
                time.sleep(1.5)
                pg.bring_to_front()
                time.sleep(.7)
                pid = bring(before)
                if not pid:
                    raise Interrupted("its window did not come to the front")
                typist = Typist(pid)

                def one(box, text):
                    pg.evaluate(CLEAR, box)
                    said = typist.put(text)
                    if said["why"].startswith("not_ours") or said["why"] == "front":
                        raise Interrupted(f"another window came to the front ({said['why']}): nothing typed there")
                    return arrive(pg, box, text), said
                got, said = one("i", "\u0ba4\u0bae\u0bbf\u0bb4\u0bcd")
                assert got == "\u0ba4\u0bae\u0bbf\u0bb4\u0bcd" and got != "\u0ba4\u0bae\u0bbf\u0bb4", (got, said)
                for x in list(names):
                    res, bad, ms = {}, [], []
                    for way, (box, text) in ways(langs[x]).items():
                        got, said = one(box, text)
                        res[way] = got == text and not said["why"]
                        if len(text) > 40:
                            ms.append([said["ms"] / len(text), x, way])
                        if not res[way]:
                            bad.append([x, langs[x]["name"], way, text, got, said["why"]])
                    out[x] = res
                    wrong.extend(bad)
                    speed.extend(ms)
                    names.remove(x)
                while every < len(pieces):
                    t = pieces[every]
                    got, said = one("t", t)
                    if got != t:
                        wrong.append([f"U+{ord(t[0]):04X}", "every letter", "letters", t, got, said["why"]])
                    every += 1
            finally:
                keep()
                b.close()
    for _ in range(40):
        while not o.now and idle() < 120:
            time.sleep(5)
        t0 = time.time()
        try:
            sitting()
            break
        except Interrupted as e:
            print(f"  {e}; {len(out)} languages done, going on when it is quiet again", flush=True)
        finally:
            print(f"  ({time.time() - t0:.0f} s of typing)", flush=True)
    total, lost = sum(map(len, pieces[:every])), sum(w[1] == "every letter" for w in wrong)
    if names or every < len(pieces):
        print("NOT FINISHED")
    good = sum(all(r.values()) for r in out.values())
    ms = sorted(s[0] for s in speed)
    print(f"{o.engine}: {good} of {len(out)} languages right in all five ways ({sum(sum(r.values()) for r in out.values())} of {sum(map(len, out.values()))} texts)" + (" - without letters beyond U+FFFF, which this browser takes from no keyboard" if SHORT[0] else ""))
    if total:
        print(f"every letter of Unicode {u.unidata_version}: {total} characters, {lost} pieces of 250 wrong")
    if ms:
        print(f"speed: median {1000 / statistics.median(ms):.0f} characters a second, slowest language {1000 / ms[-1]:.0f} ({max(speed)[1]} {max(speed)[2]})")
    for w in wrong[:12]:
        at = next((i for i, (a, c) in enumerate(zip(w[3], w[4])) if a != c), min(len(w[3]), len(w[4])))
        print(f"  WRONG {w[0]} {w[1]} {w[2]} {w[5]}: at {at}: wanted {ascii(w[3][max(0, at - 3):at + 6])} got {ascii(w[4][max(0, at - 3):at + 6])}")
    return 1 if wrong or names else 0


if __name__ == "__main__":
    assert MAC or sys.platform in ("win32", "linux")
    sys.exit(main())

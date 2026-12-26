"""Every layout Linux has (xkeyboard-config), read by the Companion's own code and then typed: the keys and modifiers its table
names, pressed through the X server as a USB keyboard's would be, must give those very characters in a browser. Shortcuts
too: Ctrl and the key the table names must arrive as that letter. In the container (languages.sh), on a desktop of its own.

    python3 layouts.py [--only de,fr:azerty] [--part 1/3]
"""
import argparse
import json
import re
import subprocess
import sys
import time

from playwright.sync_api import sync_playwright
from Xlib import X, display
from Xlib.ext import xtest

LAYOUT = "/work/companion/target/release/examples/layout"
CHARS = [chr(c) for c in range(33, 127)]
SHIFT, ALTGR, SPACE = 1, 2, 4
EV = {**dict(zip(range(4, 30), [30, 48, 46, 32, 18, 33, 34, 35, 23, 36, 37, 38, 50, 49, 24, 25, 16, 19, 31, 20, 22, 47, 17, 45, 21, 44])),
      **{0x1E + i: 2 + i for i in range(10)}, 0x2D: 12, 0x2E: 13, 0x2F: 26, 0x30: 27, 0x31: 43, 0x33: 39, 0x34: 40, 0x35: 41,
      0x36: 51, 0x37: 52, 0x38: 53, 0x64: 86, 0x87: 89, 0x89: 124}


def layouts():
    out, part = [], ""
    for line in open("/usr/share/X11/xkb/rules/evdev.lst", encoding="utf8"):
        if line.startswith("!"):
            part = line.split()[1]
        elif part == "layout" and line.strip():
            out.append((line.split()[0], ""))
        elif part == "variant" and line.strip():
            v, rest = line.split(None, 1)
            out.append((rest.split(":")[0].strip(), v))
    return [x for x in out if x[0] != "custom"]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", default="")
    ap.add_argument("--part", default="1/1")
    o = ap.parse_args()
    k, n = map(int, o.part.split("/"))
    todo = [x for i, x in enumerate(layouts()) if i % n == k - 1 and (not o.only or ":".join(x).rstrip(":") in o.only.split(","))]
    d = display.Display()

    def press(code, down):
        xtest.fake_input(d, X.KeyPress if down else X.KeyRelease, code)

    def strike(usage, flags, ctrl=False):
        mods = [m for m, on in ((37, ctrl), (50, flags & SHIFT), (108, flags & ALTGR)) if on]
        for m in mods:
            press(m, True)
        press(8 + EV[usage], True)
        press(8 + EV[usage], False)
        for m in reversed(mods):
            press(m, False)
        if flags & SPACE:
            press(65, True)
            press(65, False)
        d.sync()
        time.sleep(.002)
    bad, right, none, names = [], 0, 0, set()
    with sync_playwright() as p:
        b = p.chromium.launch(headless=False)
        pg = b.new_page()
        pg.set_content("<textarea id=t rows=8 cols=80></textarea><script>K=[];onkeydown=e=>{if(e.ctrlKey&&e.key!='Control'){K.push(e.key);e.preventDefault()}}</script>")
        pg.bring_to_front()
        pg.focus("#t")
        time.sleep(1)
        for lay, var in todo:
            r = subprocess.run(["setxkbmap", "-layout", lay, "-variant", var, "-option", ""], capture_output=True, text=True)
            tag = f"{lay}:{var}".rstrip(":")
            if r.returncode:
                bad.append((tag, "setxkbmap: " + r.stderr.strip()[:80]))
                continue
            time.sleep(.12)
            said = subprocess.run([LAYOUT], capture_output=True, text=True)
            if "\t" not in said.stdout:
                bad.append((tag, f"the reader says {said.stdout.strip()!r} {said.stderr.strip()[:100]}"))
                continue
            name, table = said.stdout.rstrip("\n").split("\t")
            names.add(name)
            cells = [(int(u, 16), int(f, 16)) for u, f in re.findall("(..)(.)", table)]
            text, cuts = dict(zip(CHARS, cells[:94])), dict(zip(CHARS, cells[94:]))
            has = [c for c in CHARS if text[c][0]]
            none += not has
            pg.evaluate("()=>{t.value='';K=[]}")
            for c in has:
                strike(*text[c])
            want, end = "".join(has), time.time() + 3
            while (got := pg.evaluate("t.value")) != want and time.time() < end:
                time.sleep(.02)
            if got != want:
                at = next((i for i, (x, y) in enumerate(zip(want, got)) if x != y), min(len(want), len(got)))
                bad.append((tag, f"text at {at}: wanted {want[at:at + 5]!r} got {got[at:at + 5]!r}"))
                continue
            # The browser keeps Ctrl+N, T and W for itself (a new window took all keys after it): those by the table.
            letters = [c for c in "abcdefghijklmnopqrsuvxyz" if c != "n" and cuts[c][0] and text[c][0]]
            if any(cuts[c][0] != text[c][0] for c in "ntw" if cuts[c][0] and text[c][0]):
                bad.append((tag, "n, t or w: another key for the shortcut than for the letter"))
                continue
            for c in letters:
                strike(cuts[c][0], 0, ctrl=True)
            end = time.time() + 3
            while len(keys := pg.evaluate("K")) < len(letters) and time.time() < end:
                time.sleep(.02)
            if [x.lower() for x in keys] != letters:
                bad.append((tag, f"shortcuts {[(a, b) for a, b in zip(letters, keys) if a != b.lower()][:4]}"))
                continue
            right += 1
        b.close()
    subprocess.run(["setxkbmap", "us"])
    print(f"linux layouts: {right} of {len(todo)} right ({none} have no Latin letter or sign on any key), {len(names)} names")
    for t in bad[:40]:
        print("  WRONG", *t)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())

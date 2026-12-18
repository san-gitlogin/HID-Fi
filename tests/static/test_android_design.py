"""HID-Fi Pocket for Android looks like HID-Fi, and reads for everyone (owner 2026-12-18: "make sure that they are
visually appealing too and doesn't look like AI slop"). What a static check can hold:

- every text colour on every background it is drawn on meets WCAG AA (4.5:1), computed from android/.../Ui.java;
- the icons are the dashboard's own (android/tools/icons.py --check against hid_fi/web_ui.h's sprite);
- feedback is never a Toast (unreadable by screen readers and gone before it is read), labels are never ALL CAPS,
  and colours come from Ui's tokens, not numbers scattered through the screens.
The look itself is held by tests/android's approved screenshots.
"""
import re
import subprocess
import sys

import pytest

from support import paths

pytestmark = pytest.mark.static
SRC = paths.REPO / "android" / "src" / "in" / "hidfi" / "pocket"


def _tokens():
    return {k: int(v, 16) & 0xFFFFFF for k, v in re.findall(r"static final int (\w+) = 0x([0-9A-Fa-f]{8});",
                                                            (SRC / "Ui.java").read_text(encoding="utf-8"))}


def _lum(c):
    def ch(v):
        v /= 255
        return v / 12.92 if v <= 0.03928 else ((v + 0.055) / 1.055) ** 2.4
    return 0.2126 * ch(c >> 16 & 255) + 0.7152 * ch(c >> 8 & 255) + 0.0722 * ch(c & 255)


def contrast(a, b):
    la, lb = sorted((_lum(a), _lum(b)), reverse=True)
    return (la + 0.05) / (lb + 0.05)


# (text, background) pairs the screens actually draw
PAIRS = [("FG", "BG"), ("FG", "CARD"), ("FG2", "BG"), ("FG2", "CARD"), ("FG3", "BG"), ("FG3", "CARD"),
         ("FG", "TONAL"), ("ON_ACC", "ACC"), ("OK", "CARD"), ("WARN", "CARD"), ("BAD", "CARD"), ("FG", "SNACK"),
         ("ACC", "TONAL")]


@pytest.mark.parametrize("fg,bg", PAIRS, ids=[f"{a}-on-{b}" for a, b in PAIRS])
def test_every_text_colour_reads_on_its_background(fg, bg):
    t = _tokens()
    c = contrast(t[fg], t[bg])
    assert c >= 4.5, f"{fg} on {bg} is {c:.2f}:1 - WCAG AA needs 4.5:1 for text"


def test_the_icons_are_the_dashboards_own():
    r = subprocess.run([sys.executable, str(paths.REPO / "android" / "tools" / "icons.py"), "--check"],
                       capture_output=True, text=True)
    assert r.returncode == 0, r.stderr or r.stdout


def test_no_toasts_no_all_caps_and_colours_only_from_the_tokens():
    for f in SRC.glob("*.java"):
        s = f.read_text(encoding="utf-8")
        assert "Toast" not in s, f"{f.name}: a Toast - use the snackbar (announced, readable)"
        assert "setAllCaps(true)" not in s, f"{f.name}: ALL CAPS"
        if f.name != "Ui.java":
            # Colours are Ui's tokens; only ripple/scrim alphas (0x22/0x33 over white or ON_ACC) and pure white masks.
            for c in re.findall(r"0x[0-9A-Fa-f]{8}", s):
                assert c.upper() in ("0X22FFFFFF", "0X33001018", "0XFFFFFFFF"), f"{f.name}: a raw colour {c} - add it to Ui"
    styles = (paths.REPO / "android" / "res" / "values" / "styles.xml").read_text(encoding="utf-8")
    assert '<item name="android:textAllCaps">false</item>' in styles, "dialog buttons in sentence case"

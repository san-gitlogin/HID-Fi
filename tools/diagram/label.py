"""Writes the words on the rendered scene: python3 tools/diagram/label.py <scene.png>  ->  docs/assets/architecture-light.png, architecture-dark.png
The scene is rendered in Blender from models of the real boards, traced from photos; those models are not part of this repository.
macOS only (its own typeface). Every sentence here is a promise: what it says has to be true and tested."""
import json
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

SRC = sys.argv[1]
POINT = json.load(open(SRC + ".json"))
PICTURE = Image.open(SRC)
W, H = PICTURE.size
OUT = Path(sys.argv[2]) if len(sys.argv) > 2 else Path(__file__).resolve().parents[2] / "docs" / "assets"


def font(size, weight):
    f = ImageFont.truetype("/System/Library/Fonts/SFNS.ttf", size)
    want = {"Optical Size": 28, "Width": 100, "GRAD": 400, "Weight": weight}
    names = [a["name"].decode() if isinstance(a["name"], bytes) else a["name"] for a in f.get_variation_axes()]
    f.set_variation_by_axes([want.get(n, a["default"]) for n, a in zip(names, f.get_variation_axes())])
    return f


TITLE, BODY = font(42, 680), font(33, 430)
# part: where the words stand, the corners of its line after the part, title, lines, in colour?
LABELS = {
    "mini": ((90, 70), [(None, 222)], "HID-Fi Mini", ["Hears \u201cHi ESP\u201d in any room.", "One button, one light. Up to 47"], True),
    "radio": ((90, 1150), [(None, 1140)], "Its own radio", ["Encrypted, straight to your HID-Fi.", "No WiFi password, no cloud"], False),
    "phone": ((575, 70), [(690, None), (None, 222)], "Your phone", ["The dashboard,", "in any browser"], False),
    "hidfi": ((640, 1150), [(None, 1140)], "HID-Fi", ["Types and clicks for you, and", "passes on what you say"], True),
    "usb": ((1110, 1150), [(None, 1140)], "USB", ["Just a keyboard and a mouse: no driver,", "and it works on the lock screen"], False),
    "computer": ((1270, 70), [(None, 222)], "Your computer", ["HID-Fi Companion understands you,", "and asks your AI if you allow it"], False),
}
for mode, ground, ink, soft, hot in (("light", "#F4F2EE", "#16151A", "#5D5A63", "#0B6FBE"), ("dark", "#1E1D23", "#F4F2EE", "#A9A6B0", "#35C6FF")):
    i = Image.new("RGB", (W, H), ground)
    i.paste(PICTURE, (0, 0), PICTURE)
    d = ImageDraw.Draw(i)
    for part, ((x, y), corners, title, body, coloured) in LABELS.items():
        at = (POINT[part][0] * W, POINT[part][1] * H)
        line = [at]
        for cx, cy in corners:
            line.append((line[-1][0] if cx is None else cx, line[-1][1] if cy is None else cy))
        d.line(line, fill=ink, width=3)
        d.ellipse((at[0] - 8, at[1] - 8, at[0] + 8, at[1] + 8), fill=ink, outline=ground, width=2)
        d.text((x, y), title, font=TITLE, fill=hot if coloured else ink)
        for n, t in enumerate(body):
            d.text((x, y + 54 + 42 * n), t, font=BODY, fill=soft)
    i.save(OUT / f"architecture-{mode}.png", optimize=True)

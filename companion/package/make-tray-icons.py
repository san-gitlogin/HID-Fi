#!/usr/bin/env python3
"""Every picture of a device and of the app in the menu bar, from one drawing (docs/COMPANION_WINDOW.md).

- The app is HID-Fi's logo, as it is in docs/assets/logo.svg: read from there, never drawn again. Its light sits in the corner that the
  logo leaves free. macOS: one colour, that the system chooses for the menu bar as it is now (desktop.rs `show_icon`). Windows and Linux:
  on its cyan tile, which can be seen on a light and on a dark taskbar.
- A HID-Fi and a Mini are drawn in oblique projection: the end with the USB-C ports faces the person as it is, the body runs back, so that
  its top is seen too. A HID-Fi is long, has two ports and the logo; a Mini is small, has one port, and the logo's dial round a dot:
  it senses or switches something, whatever that is, and has no pointer.

    python3 companion/package/make-tray-icons.py [--preview file.png]   # needs Playwright's Chromium; also writes window.html's two drawings
    python3 companion/package/make-tray-icons.py --check                # are those in window.html these? (tests/static/test_companion_icons.py)
"""
import io, math, pathlib, re, sys

HERE = pathlib.Path(__file__).resolve().parent
OUT = HERE.parent / "crates" / "hidfi-companion" / "assets"
PAGE = HERE.parent / "crates" / "hidfi-companion" / "src" / "window.html"
LOGO = "".join(re.findall(r"<path[^>]*/>", (HERE.parents[1] / "docs" / "assets" / "logo.svg").read_text(encoding="utf-8"), re.S))
DIAL = re.search(r"<path[^>]*/>", LOGO).group(0)
MIDDLE = 12.59    # of the dial, in the logo's box of 24
TILE = {"core": ("#00d2ff", "#3a7bd5"), "mini": ("#cdb4ff", "#7f57e6")}


def logo(colour, marks=LOGO, width=2.2):
    marks = re.sub(r"\s+", " ", marks).replace("currentColor", colour)
    return f'<g fill="none" stroke="{colour}" stroke-width="{width}" stroke-linecap="round" stroke-linejoin="round">{marks}</g>'


def device(wide, high, deep, ports, marks, fill, angle=68, box=48):
    """A box in oblique projection, in a square of `box`: front as it is, depth along `angle`."""
    a, e = math.radians(angle), 1.1                      # e: half the round of its edges
    dx, dy = deep * math.cos(a), deep * math.sin(a)
    x, y = (box - wide - dx) / 2, (box - high - dy) / 2 + dy
    at = lambda px, py, back=0: f"{x + px + dx * back:.2f} {y + py - dy * back:.2f}"
    face = lambda c, *p: f'<path d="M{"L".join(p)}z" fill="{c}" stroke="{c}" stroke-width="{2 * e:.1f}" stroke-linejoin="round"/>'
    lt, rt, lb, rb = (e, e), (wide - e, e), (e, high - e), (wide - e, high - e)
    s = face("#050b12", at(*rt), at(*rb), at(*rb, 1), at(*rt, 1))                                    # side
    s += face("#1d3145", at(*lt), at(*rt), at(*rt, 1), at(*lt, 1))                                   # top
    s += face("#0b1622", at(*lt), at(*rt), at(*rb), at(*lb))                                         # front
    s += f'<path d="M{at(e, .35)}H{x + wide - e:.2f}" stroke="#3f6280" stroke-width=".7" stroke-linecap="round"/>'      # light on the edge
    count, pw, ph = ports
    gap = (wide - count * pw) / (count + 1)
    for k in range(count):
        px, py = x + gap + k * (pw + gap), y + (high - ph) / 2 + .2
        s += f'<rect x="{px:.2f}" y="{py:.2f}" width="{pw}" height="{ph}" rx="{ph / 2}" fill="#ffe9b8"/>'
        s += f'<rect x="{px + 1.9:.2f}" y="{py + ph / 2 - .55:.2f}" width="{pw - 3.8:.2f}" height="1.1" rx=".55" fill="#0b1622"/>'
    k = min(wide, deep) * fill / 24                      # the mark lies on the top: across as it is, its height along the depth
    c, d = -math.cos(a) * k, math.sin(a) * k
    mx, my = x + wide / 2 + dx / 2 - MIDDLE * (k + c), y - dy / 2 - MIDDLE * d
    return s + f'<g transform="matrix({k:.3f} 0 {c:.3f} {d:.3f} {mx:.2f} {my:.2f})">{logo("#fff", marks, 2.5)}</g>'


DEVICE = {"core": device(24.4, 9.2, 27, (2, 8.2, 3.8), LOGO, .74),
          "mini": device(19, 9.2, 18, (1, 9.2, 3.8), DIAL + f'<circle cx="{MIDDLE}" cy="{MIDDLE}" r="3.3" fill="currentColor" stroke="none"/>', .78)}
SYMBOLS = "\n".join(f'<symbol id="d-{k}" viewBox="0 0 48 48">{v}</symbol>' for k, v in DEVICE.items())
SPOT = re.compile(r'<symbol id="d-core".*?</symbol>\n<symbol id="d-mini".*?</symbol>', re.S)

# The app's light, in a square of 22: a shape for each state, not only a colour
LIGHT = {"idle": '<circle cx="18.500" cy="3.600" r="2.350" fill="none" stroke="#8e8e93" stroke-width="1.400"/>',
         "ready": '<circle cx="18.500" cy="3.600" r="3.200" fill="#2fd158"/>',
         "live": '<circle cx="18.400" cy="3.700" r="3.500" fill="#0a9fe0"/><path d="M17.400 2v3.400l2.800-1.700z" fill="#fff"/>',
         "attention": '<path d="M18.300 1.300 21.200 6.200H15.400z" fill="#ff9f0a" stroke="#ff9f0a" stroke-width="1.300" stroke-linejoin="round"/>'
                      '<path d="M18.300 2.800v1.500M18.300 5.700v.05" stroke="#231300" stroke-width="1.100" stroke-linecap="round"/>'}


def svg(inner, px, box=22):
    return f'<svg xmlns="http://www.w3.org/2000/svg" width="{px}" height="{px}" viewBox="0 0 {box} {box}">{inner}</svg>'


def put(cx, cy, k, colour):
    return f'<g transform="translate({cx - MIDDLE * k:.3f} {cy - MIDDLE * k:.3f}) scale({k})">{logo(colour)}</g>'


def tile(x, y, side, round_, kind="core"):
    a, b = TILE[kind]
    return (f'<defs><linearGradient id="g" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="{a}"/><stop offset="1" stop-color="{b}"/></linearGradient></defs>'
            f'<rect x="{x}" y="{y}" width="{side}" height="{side}" rx="{round_}" fill="url(#g)"/>')


def on_tile(state):
    hole = '<mask id="m"><rect width="22" height="22" fill="#fff"/><circle cx="18.300" cy="3.800" r="4.900" fill="#000"/></mask>'
    return f'{hole}<g mask="url(#m)">{tile(.5, 1.5, 20, 5.4)}</g>{put(9.9, 12.1, .74, "#04121a")}{LIGHT[state].replace("#8e8e93", "#7d8b98")}'


def in_menu(kind, how):
    """A device for the menu's list: its tile, and the window's own badge."""
    badge = re.search(rf'<symbol id="b-{how}"[^>]*>(.*?)</symbol>', PAGE.read_text(encoding="utf-8")).group(1)
    colour = {"ok": "#22c98f", "live": "#0aa5e0", "busy": "#5b9bff", "warn": "#ff9f0a", "bad": "#ff4d5e", "none": "#8e99a3"}[how]
    return (f'<mask id="m"><rect width="56" height="56" fill="#fff"/><circle cx="45" cy="45" r="13" fill="#000"/></mask><g mask="url(#m)">{tile(0, 0, 52, 14, kind)}'
            f'<g transform="translate(1.500 1.500) scale(1.020)">{DEVICE[kind]}</g></g><g transform="translate(35 35) scale(1.250)" color="{colour}">{badge}</g>')


def main():
    page = PAGE.read_text(encoding="utf-8")
    here = SPOT.search(page).group(0) == SYMBOLS
    if "--check" in sys.argv:
        if not here:
            sys.exit("window.html has other drawings than this script: run python3 companion/package/make-tray-icons.py")
        return
    if not here:
        PAGE.write_text(SPOT.sub(lambda _: SYMBOLS, page), encoding="utf-8")
    from PIL import Image
    from playwright.sync_api import sync_playwright
    with sync_playwright() as p:
        b = p.chromium.launch()

        def draw(inner, px, box=22):
            g = b.new_page(viewport={"width": px, "height": px})
            g.set_content(f"<style>*{{margin:0}}svg{{display:block}}</style>{svg(inner, px, box)}")
            im = Image.open(io.BytesIO(g.screenshot(omit_background=True))).convert("RGBA")
            g.close()
            return im
        body = lambda colour: put(9, 12.9, .84, colour)
        draw(body("#000"), 44).save(OUT / "mac-logo-44.png", optimize=True)
        for s in LIGHT:
            draw(LIGHT[s], 44).save(OUT / f"mac-{s}-light-44.png", optimize=True)
            draw(on_tile(s), 64).save(OUT / f"color-{s}-64.png", optimize=True)
        for k in DEVICE:
            for how in ("ok", "live", "busy", "warn", "bad", "none"):
                draw(in_menu(k, how), 36, 56).save(OUT / f"menu-{k}-{how}-36.png", optimize=True)
        if "--preview" in sys.argv:
            backs = ["#1c1c1e", "#f2f2f7", "#2f5d3a", "#c9b7e8"]
            sheet = Image.new("RGBA", (980, len(backs) * 60))
            for y, back in enumerate(backs):
                sheet.paste(Image.new("RGBA", (980, 60), back), (0, y * 60))
                ink = "#fff" if y in (0, 2) else "#000"
                row = [draw(body(ink) + LIGHT[s], 44) for s in LIGHT] + [draw(on_tile(s), 44) for s in LIGHT] + [draw(on_tile(s), 16) for s in LIGHT]
                row += [draw(in_menu(k, h), 36, 56) for k in DEVICE for h in ("ok", "live", "warn", "none")]
                x = 10
                for im in row:
                    sheet.alpha_composite(im, (x, y * 60 + 8))
                    x += im.width + 14
            sheet.resize((1960, len(backs) * 120), Image.LANCZOS).save(sys.argv[sys.argv.index("--preview") + 1])
        b.close()


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Every picture of a device and of the app in the menu bar, from one drawing (docs/COMPANION_WINDOW.md).

- The app is HID-Fi's logo, as it is in docs/assets/logo.svg: read from there, never drawn again. Its light sits at the lower right, in
  the gap that the logo leaves open behind the pointer, and covers nothing of it. macOS: one colour, that the system chooses for the menu bar as it is now (desktop.rs `show_icon`). Windows and Linux:
  on its cyan tile, which can be seen on a light and on a dark taskbar.
- A HID-Fi and a Mini are line drawings in one colour, that of the text around them, from the angle the owner sketched: the end with the USB-C
  ports faces the person as it is, the body runs back to the left. A HID-Fi is wide, with the logo and two ports; a Mini is small, with the
  logo's dial round a dot and one port: it senses or switches something, whatever that is, and has no pointer. In the menu, where the logo
  would be a smudge, only the body and its ports.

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


def logo(colour, marks=LOGO, width=2.2):
    marks = re.sub(r"\s+", " ", marks).replace("currentColor", colour)
    return f'<g fill="none" stroke="{colour}" stroke-width="{width}" stroke-linecap="round" stroke-linejoin="round">{marks}</g>'


def device(wide, high, back, up, ports, marks=None, line=1.6, box=(48, 30)):
    """A box in oblique projection: its front as it is, at the lower right; its depth runs `back` to the left and `up`."""
    n, pw, ph = ports
    x, y = (box[0] - wide - back) / 2 + back, (box[1] - high - up) / 2 + up
    a, b, c, d = (x, y), (x + wide, y), (x + wide, y + high), (x, y + high)
    far = lambda p: (p[0] - back, p[1] - up)

    def shape(*points, round_=1.8):
        s = ""
        for i, q in enumerate(points):
            def towards(z):
                k = min(round_ / math.dist(q, z), .45)
                return f"{q[0] + (z[0] - q[0]) * k:.2f} {q[1] + (z[1] - q[1]) * k:.2f}"
            s += f'{"L" if i else "M"}{towards(points[i - 1])}Q{q[0]:.2f} {q[1]:.2f} {towards(points[(i + 1) % len(points)])}'
        return s + "Z"
    e, long = far(a), math.hypot(back, up)
    edge = f"M{e[0] + back / long * .7:.2f} {e[1] + up / long * .7:.2f}L{a[0]:.2f} {a[1]:.2f}"
    s = (f'<path d="{shape(e, far(b), b, c, d, far(d))}{shape(a, b, c, d)}{edge}" fill="none" stroke="currentColor" stroke-width="{line}" '
         'stroke-linecap="round" stroke-linejoin="round"/>')
    side = high * .62 if marks else 0                    # of the mark, on the front beside the ports
    gap = (wide - side - n * pw) / (n + 1 + bool(marks))
    first = x + gap + (side + gap if marks else 0)
    for k in range(n):
        s += f'<rect x="{first + k * (pw + gap):.2f}" y="{y + (high - ph) / 2:.2f}" width="{pw}" height="{ph}" rx="{ph / 2}" fill="currentColor"/>'
    if marks:
        k = side / 20
        s += f'<g transform="translate({x + gap + side / 2 - MIDDLE * k:.2f} {y + high / 2 - MIDDLE * k:.2f}) scale({k:.3f})">{logo("currentColor", marks)}</g>'
    return s


DOT = f'<circle cx="{MIDDLE}" cy="{MIDDLE}" r="3.2" fill="currentColor" stroke="none"/>'
DEVICE = {"core": device(33, 12.5, 13, 9.5, (2, 7.4, 3.4), LOGO), "mini": device(23.5, 12.5, 8.5, 7, (1, 7.8, 3.4), DIAL + DOT)}
SMALL = {"core": device(29, 14, 13, 9, (2, 8.2, 4.4), line=2.9), "mini": device(19, 14, 10, 9, (1, 9, 4.4), line=2.9)}      # for the menu
SYMBOLS = "\n".join(f'<symbol id="d-{k}" viewBox="0 0 48 30">{v}</symbol>' for k, v in DEVICE.items())
SPOT = re.compile(r'<symbol id="d-core".*?</symbol>\n<symbol id="d-mini".*?</symbol>', re.S)
# How a thing is: the window's badges (#b-...), a shape and a colour for each state. In tones that can be seen on light and on dark.
HOWS = {"ok": "#27c05f", "near": "#1d9bf0", "live": "#9a6bff", "busy": "#e8b400", "warn": "#ff8a00", "bad": "#ff3b4a", "none": "#8e8e93"}
APP = {"idle": "none", "busy": "busy", "ready": "ok", "live": "live", "attention": "warn", "problem": "bad"}      # menu.rs, Icon


def badge(how, x, y, side):
    shape = re.search(rf'<symbol id="b-{how}"[^>]*>(.*?)</symbol>', PAGE.read_text(encoding="utf-8")).group(1)
    return f'<g transform="translate({x - side / 2:.3f} {y - side / 2:.3f}) scale({side / 16:.4f})" color="{HOWS[how]}">{shape}</g>'


def svg(inner, wide, high, box="0 0 22 22"):
    return f'<svg xmlns="http://www.w3.org/2000/svg" width="{wide}" height="{high}" viewBox="{box}">{inner}</svg>'


def put(cx, cy, k, colour):
    return f'<g transform="translate({cx - MIDDLE * k:.3f} {cy - MIDDLE * k:.3f}) scale({k})">{logo(colour)}</g>'


def on_tile(state):
    return ('<defs><linearGradient id="g" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#00d2ff"/><stop offset="1" stop-color="#3a7bd5"/></linearGradient></defs>'
            '<mask id="m"><rect width="22" height="22" fill="#fff"/><circle cx="17.600" cy="17.600" r="5" fill="#000"/></mask>'
            f'<g mask="url(#m)"><rect x=".5" y=".5" width="20" height="20" rx="5.400" fill="url(#g)"/></g>{put(9.4, 9.9, .74, "#04121a")}{badge(APP[state], 17.6, 17.6, 8.6)}')


MENU = "0 0 54 36"          # a line of the menu: the device, and its light at the lower right


def small(kind, colour):
    """The device, with room left open for the light."""
    x = {"core": 45.500, "mini": 39}[kind]
    return (f'<mask id="m"><rect width="54" height="36" fill="#fff"/><circle cx="{x}" cy="29" r="7.700" fill="#000"/></mask>'
            f'<g mask="url(#m)" color="{colour}"><g transform="translate(-1 1)">{SMALL[kind]}</g></g>')


def light(kind, how):
    return badge(how, {"core": 45.500, "mini": 39}[kind], 29, 11.2)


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

        def draw(inner, wide, high=None, box="0 0 22 22"):
            g = b.new_page(viewport={"width": wide, "height": high or wide})
            g.set_content(f"<style>*{{margin:0}}svg{{display:block}}</style>{svg(inner, wide, high or wide, box)}")
            im = Image.open(io.BytesIO(g.screenshot(omit_background=True))).convert("RGBA")
            g.close()
            return im
        body = lambda colour: put(9.6, 9.8, .84, colour)
        draw(body("#000"), 44).save(OUT / "mac-logo-44.png", optimize=True)
        for s in APP:
            draw(badge(APP[s], 17.8, 17.8, 8.2), 44).save(OUT / f"mac-{s}-light-44.png", optimize=True)
            draw(on_tile(s), 64).save(OUT / f"color-{s}-64.png", optimize=True)
        for k in SMALL:
            draw(small(k, "#000"), 54, 36, MENU).save(OUT / f"mac-menu-{k}.png", optimize=True)
            for how in HOWS:
                draw(light(k, how), 54, 36, MENU).save(OUT / f"mac-menu-{k}-{how}.png", optimize=True)
                # Windows and Linux: a square, and a grey that can be read on a light menu and on a dark one
                draw(small(k, "#78818b") + light(k, how), 36, 36, "0 -9 54 54").save(OUT / f"menu-{k}-{how}-36.png", optimize=True)
        if "--preview" in sys.argv:
            backs = ["#1c1c1e", "#f2f2f7", "#2f5d3a", "#c9b7e8"]
            sheet = Image.new("RGBA", (1400, len(backs) * 60))
            for y, back in enumerate(backs):
                sheet.paste(Image.new("RGBA", (1400, 60), back), (0, y * 60))
                ink = "#fff" if y in (0, 2) else "#000"
                row = [draw(body(ink) + badge(APP[s], 17.8, 17.8, 8.2), 44) for s in APP] + [draw(on_tile(s), 44) for s in APP] + [draw(on_tile(s), 16) for s in APP]
                row += [draw(small(k, ink) + light(k, h), 54, 36, MENU) for k in SMALL for h in ("ok", "near", "live", "busy", "bad")] + [draw(small(k, "#78818b") + light(k, "ok"), 36, 36, "0 -9 54 54") for k in SMALL]
                x = 10
                for im in row:
                    sheet.alpha_composite(im, (x, y * 60 + 8))
                    x += im.width + 14
            sheet.resize((2100, len(backs) * 120), Image.LANCZOS).save(sys.argv[sys.argv.index("--preview") + 1])
        b.close()


if __name__ == "__main__":
    main()

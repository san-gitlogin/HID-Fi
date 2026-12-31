#!/usr/bin/env python3
"""The icons in the menu bar and the taskbar: a HID-Fi as the window draws it, and a badge that says how it is by its shape as
well as its colour (docs/COMPANION_WINDOW.md).

macOS: the body is one colour, that the system chooses for the menu bar as it is now (desktop.rs `mac_icon`), and the badge keeps
its own. Windows and Linux: the body on its cyan tile, which can be seen on a light and on a dark taskbar.

    python3 companion/package/make-tray-icons.py [preview.png]     # needs Playwright's Chromium
"""
import io, pathlib, re, sys
from PIL import Image
from playwright.sync_api import sync_playwright

HERE = pathlib.Path(__file__).resolve().parent
OUT = HERE.parent / "crates" / "hidfi-companion" / "assets"
PAGE = (HERE.parent / "crates" / "hidfi-companion" / "src" / "window.html").read_text(encoding="utf-8")
BODY = re.search(r'id="d-core" viewBox="0 0 28 28">(<path[^>]*/>)', PAGE).group(1)      # one drawing for both
# in a square of 22: the badge at the lower right
BADGE = {"idle": '<circle cx="17" cy="17" r="3.1" fill="none" stroke="{grey}" stroke-width="1.7"/>',
         "ready": '<circle cx="17" cy="17" r="4" fill="#1fc98e"/>',
         "live": '<circle cx="17" cy="17" r="4" fill="#0a9fe0"/><path d="M15.9 15.1v3.8l3.100-1.900z" fill="#fff"/>',
         "attention": '<path d="M17 12.900 21.300 20.700H12.700z" fill="#ff9f0a" stroke="#ff9f0a" stroke-width="1" stroke-linejoin="round"/><path d="M17 15.700v2.200M17 19.400v.1" stroke="#231300" stroke-width="1.150" stroke-linecap="round"/>'}
HOLE = {k: '<circle cx="17" cy="17" r="5.300"/>' for k in BADGE} | {
    "attention": '<path d="M17 12.900 21.300 20.700H12.700z" stroke="#000" stroke-width="3.200" stroke-linejoin="round"/>'}


def svg(inner, px):
    return f'<svg xmlns="http://www.w3.org/2000/svg" width="{px}" height="{px}" viewBox="0 0 22 22">{inner}</svg>'


def body(state, colour):
    return (f'<mask id="m"><rect width="22" height="22" fill="#fff"/><g fill="#000">{HOLE[state]}</g></mask>'
            f'<g mask="url(#m)"><g transform="translate(-1.800 -.300) scale(.8)" fill="{colour}">{BODY}</g></g>')


def tile(state):
    return ('<defs><linearGradient id="g" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#00d2ff"/><stop offset="1" stop-color="#3a7bd5"/></linearGradient></defs>'
            f'<mask id="m"><rect width="22" height="22" fill="#fff"/><g fill="#000">{HOLE[state]}</g></mask><g mask="url(#m)"><rect x="1" y="1" width="18.500" height="18.500" rx="5" fill="url(#g)"/>'
            f'<g transform="translate(1.200 1.200) scale(.65)" fill="#04121a">{BODY}</g></g>' + BADGE[state].format(grey="#7d8b98"))


def main():
    with sync_playwright() as p:
        b = p.chromium.launch()

        def draw(inner, px):
            g = b.new_page(viewport={"width": px, "height": px})
            g.set_content(f"<style>*{{margin:0}}svg{{display:block}}</style>{svg(inner, px)}")
            im = Image.open(io.BytesIO(g.screenshot(omit_background=True))).convert("RGBA")
            g.close()
            return im
        for s in BADGE:
            draw(body(s, "#000"), 44).save(OUT / f"mac-{s}-44.png")
            draw(BADGE[s].format(grey="#8e8e93"), 44).save(OUT / f"mac-{s}-badge-44.png")
            draw(tile(s), 64).save(OUT / f"color-{s}-64.png")
        if len(sys.argv) > 1:
            backs = ["#1c1c1e", "#f2f2f7", "#2f5d3a", "#c9b7e8"]
            sheet = Image.new("RGBA", (8 * 70, len(backs) * 60))
            for y, back in enumerate(backs):
                sheet.paste(Image.new("RGBA", (560, 60), back), (0, y * 60))
                dark = back in ("#1c1c1e", "#2f5d3a")
                for x, s in enumerate(BADGE):
                    for k, inner in enumerate([body(s, "#fff" if dark else "#000") + BADGE[s].format(grey="#8e8e93"), tile(s)]):
                        im = draw(inner, 44)
                        sheet.alpha_composite(im, (x * 70 + k * 280 + 13, y * 60 + 8))
            sheet.resize((1680, len(backs) * 180), Image.LANCZOS).save(sys.argv[1])
        b.close()


if __name__ == "__main__":
    main()

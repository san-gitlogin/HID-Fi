"""The Companion's icons (D-76): the app is HID-Fi's logo, and the window's devices are the drawings the menu's are made from.

In v6.1's first drafts the menu bar had a new drawing in place of the logo; the owner: "the old one is what HID-Fi Logo is".
"""
import re, subprocess, sys
import pytest
from support import paths

pytestmark = pytest.mark.static

SCRIPT = paths.REPO / "companion" / "package" / "make-tray-icons.py"
SRC = paths.REPO / "companion" / "crates" / "hidfi-companion" / "src"


def test_the_window_has_the_scripts_drawings():
    r = subprocess.run([sys.executable, str(SCRIPT), "--check"], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr


def test_the_logo_is_the_brands_own():
    """Every line of docs/assets/logo.svg, unchanged, in the window's header and on top of the HID-Fi in its cards."""
    lines = re.findall(r'<path d="([^"]+)"', (paths.REPO / "docs/assets/logo.svg").read_text(encoding="utf-8"))
    page = (SRC / "window.html").read_text(encoding="utf-8")
    header, core = page[page.index("<header>"):page.index("</header>")], re.search(r'id="d-core".*?</symbol>', page, re.S).group(0)
    assert len(lines) == 2
    assert all(d in header and d in core for d in lines)
    assert "logo.svg" in SCRIPT.read_text(encoding="utf-8")


def test_a_hidfi_and_a_mini_differ_by_more_than_colour():
    page = (SRC / "window.html").read_text(encoding="utf-8")
    drawing = {k: re.search(rf'id="d-{k}".*?</symbol>', page, re.S).group(0) for k in ("core", "mini")}
    assert {k: d.count("<rect") for k, d in drawing.items()} == {"core": 2, "mini": 1}, "its USB-C ports"


def test_the_drawings_have_no_colours_of_their_own():
    """The owner on gradient tiles in cyan and violet: "clearly AI slop". Colour is for how a thing is, never for what it is."""
    page = (SRC / "window.html").read_text(encoding="utf-8")
    for k in ("core", "mini"):
        assert not re.search(r"#[0-9a-f]{3,6}\b|gradient|url\(", re.search(rf'id="d-{k}".*?</symbol>', page, re.S).group(0)), k
    assert "gradient" not in "".join(re.findall(r"^\.dev[^\n]*", page, re.M))


def test_every_state_has_a_colour_and_a_shape_of_its_own():
    """The owner: "use different colours for different states; for in reach you are using same colour"."""
    page = (SRC / "window.html").read_text(encoding="utf-8")
    states = ("ok", "near", "live", "busy", "warn", "bad", "none")
    shapes = [re.search(rf'<symbol id="b-{s}"[^>]*>(.*?)</symbol>', page).group(1) for s in states]
    assert len(set(shapes)) == len(states)
    value = lambda c: re.search(rf"{c[4:-1]}:(#\w+)", page).group(1) if c.startswith("var(") else c
    window = [value(re.search(rf"\.dev \.bdg\.{s}{{color:([^}}]+)}}", page).group(1)) for s in states]
    assert len(set(window)) == len(states), window
    menu = re.search(r"^HOWS = (\{.*\})", SCRIPT.read_text(encoding="utf-8"), re.M).group(1)
    menu = dict(re.findall(r'"(\w+)": "(#\w+)"', menu))
    assert set(menu) == set(states) and len(set(menu.values())) == len(states), menu

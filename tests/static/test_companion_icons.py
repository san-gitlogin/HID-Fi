"""The Companion's icons (D-76): the app is HID-Fi's logo, and the window's devices are the drawings the menu's are made from.

In v6.1's first drafts the menu bar had a new drawing in place of the logo; the owner: "the old one is what HID-Fi Logo is".
"""
import re, subprocess, sys
from support import paths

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
    ports = {k: re.search(rf'id="d-{k}".*?</symbol>', page, re.S).group(0).count('fill="#ffe9b8"') for k in ("core", "mini")}
    assert ports == {"core": 2, "mini": 1}

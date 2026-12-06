"""A document app's Open panel is named, with the way to a blank document (2026-12-07: 37% of the agent's
calls went to getting past it). Python and Rust say the same words."""
import re
import sys

import pytest

from support import paths

pytestmark = pytest.mark.unit
ROOT = paths.TESTS.parent


def test_both_servers_say_the_same_words():
    src = (ROOT / "tools" / "agent" / "eyes.py").read_text(encoding="utf-8")
    py = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', src[src.index("OPEN_PANEL_HINT = ("):src.index("def panel_hint")]))
    rs = (ROOT / "companion" / "crates" / "hidfi-eyes" / "src" / "agent.rs").read_text(encoding="utf-8")
    m = re.search(r'pub const OPEN_PANEL_HINT: &str =\s*"((?:[^"\\]|\\.)*)";', rs, re.S)
    rust = re.sub(r"\\\n\s*", "", m.group(1))
    assert py.replace('\\"', '"') == rust.replace('\\"', '"')


def test_the_panel_is_found_by_its_identifier_not_its_title():
    sys.path.insert(0, str(ROOT / "tools" / "agent"))
    try:
        import eyes
    except ImportError:
        pytest.skip("pyobjc not installed")

    class W:
        pass
    real = eyes.mac_ax.attr
    try:
        eyes.mac_ax.attr = lambda el, name: {"AXIdentifier": "open-panel", "AXTitle": "Öffnen"}.get(name)
        assert "New Document" in eyes.panel_hint(W())
        eyes.mac_ax.attr = lambda el, name: {"AXIdentifier": "_NS:34", "AXTitle": "Open"}.get(name)
        assert eyes.panel_hint(W()) == ""
    finally:
        eyes.mac_ax.attr = real


def test_the_menu_list_is_the_menu_bar_not_the_apple_menu():
    # "menus: About This Mac, System Information, ... Restart" was listed before the app's own (2026-12-07)
    src = (ROOT / "tools" / "agent" / "eyes.py").read_text(encoding="utf-8")
    body = src[src.index("def menu_search"):src.index("_texts = {}")]
    assert "menu_bar_titles(pid)" in body
    rs = (ROOT / "companion" / "crates" / "hidfi-eyes" / "src" / "bin" / "hidfi-agent-mcp.rs").read_text(encoding="utf-8")
    assert "menu_bar_titles(pid)" in rs

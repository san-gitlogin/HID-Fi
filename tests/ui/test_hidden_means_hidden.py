"""An element marked `hidden` is never shown - on every tab, at phone and desktop widths.

Found 2026-12-17: the top bar's new voice mic was `hidden` but showed for everyone, because `.iconbtn`
sets `display:grid` and the dashboard has no global `[hidden]` rule (each class carries its own). A class of bug,
so a check over the whole page rather than one element.
"""
import pytest

from support.board_sim import BoardSim
from support.ui import Dashboard

pytestmark = pytest.mark.ui

VIEWS = ["pad", "screen", "keys", "short", "ai", "media", "game", "power", "setup", "minis"]
SHOWN_ANYWAY = """() => [...document.querySelectorAll('[hidden]')]
  .filter(e => getComputedStyle(e).display !== 'none')
  .map(e => e.id || (e.className && e.className.baseVal === undefined ? e.className : e.tagName))"""


@pytest.mark.parametrize("device", ["phone", "desktop"])
def test_nothing_marked_hidden_is_shown_on_any_tab(browser, device):
    ui = Dashboard(browser, BoardSim(), device=device).open()
    try:
        bad = {}
        for v in VIEWS:
            ui.page.evaluate(f"go('{v}')")
            ui.idle(150)
            shown = ui.page.evaluate(SHOWN_ANYWAY)
            if shown:
                bad[v] = sorted(set(shown))
        assert not bad, f"marked hidden but displayed: {bad} - give its class a [hidden]{{display:none}} rule"
    finally:
        ui.close()

"""Every text box the person can reach is styled like the dashboard and never makes an iPhone zoom.

2026-12-17 walkthrough at the owner's iPhone SE size: "Open an app" (Keys) and "Run your own command" (AI) had the
browser's own grey square box - and text under 16 px, which makes iOS Safari zoom the whole page on focus.
"""
import pytest

from support.board_sim import BoardSim
from support.ui import Dashboard

pytestmark = pytest.mark.ui

VIEWS = ["pad", "screen", "keys", "short", "ai", "media", "game", "power", "setup", "minis"]
SCAN = """v => [...document.querySelectorAll('#v-' + v + ' input:not([type=range]):not([type=checkbox]):not([type=radio]),'
  + '#v-' + v + ' textarea, #v-' + v + ' select')].filter(e => e.offsetParent).map(e => {
    const c = getComputedStyle(e);
    return {id: e.id, font: parseFloat(c.fontSize), plain: c.borderRadius === '0px' && c.backgroundColor !== 'rgba(0, 0, 0, 0)'};
  }).filter(x => x.font < 16 || x.plain)"""


def test_every_text_box_is_styled_and_16px(browser):
    ui = Dashboard(browser, BoardSim(), device="phone").open()
    try:
        ui.page.set_viewport_size({"width": 375, "height": 667})
        bad = {}
        for v in VIEWS:
            ui.page.evaluate(f"go('{v}')")
            ui.page.evaluate("document.querySelectorAll('details').forEach(d => d.open = true)")
            found = ui.page.evaluate(SCAN, v)
            if found:
                bad[v] = found
        assert not bad, f"unstyled or under 16 px (iOS zooms on focus): {bad}"
    finally:
        ui.close()

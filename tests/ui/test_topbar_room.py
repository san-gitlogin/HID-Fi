"""The top bar never cuts the tab's title - at any width, with the voice mic shown, with one dashboard or two.

2026-12-17: adding the voice mic cut 8 of 9 titles at 360-390 px ("Trac..."); "Gamepad" was already cut at
360 px before it. Phones now get compact pills (the round trip as its colour, the dashboard count only when
there are two), and this test holds it.
"""
import pytest

from support.board_sim import BoardSim
from support.ui import Dashboard

pytestmark = pytest.mark.ui

VIEWS = ["pad", "screen", "keys", "short", "ai", "media", "game", "power", "setup", "minis"]
WIDTHS = [320, 340, 360, 375, 390, 414, 430, 768, 1024, 1400]


def test_no_title_is_ever_cut(browser):
    ui = Dashboard(browser, BoardSim(), device="phone").open()
    try:
        cut = []
        for w in WIDTHS:
            ui.page.set_viewport_size({"width": w, "height": 760})
            ui.page.wait_for_timeout(400)           # the buttons shrink over a moment: measured in the middle, a title was 3 px short
            for multi in (False, True):
                ui.page.evaluate("m => { document.getElementById('btnVoiceTop').hidden = false;"
                                 "document.getElementById('btnMinis').hidden = false; document.getElementById('miniN').textContent = '47';"
                                 "document.getElementById('connPill').classList.toggle('multi', m); }", multi)
                for v in VIEWS:
                    ui.page.evaluate(f"go('{v}')")
                    t = ui.page.evaluate("(() => { const t = document.getElementById('vtitle');"
                                         "return t.offsetParent === null ? null : [t.textContent, t.scrollWidth > t.clientWidth + 1]; })()")
                    if t and t[1]:
                        cut.append(f"{w}px {'2 dashboards' if multi else '1 dashboard'}: {t[0]}")
        assert not cut, cut
    finally:
        ui.close()

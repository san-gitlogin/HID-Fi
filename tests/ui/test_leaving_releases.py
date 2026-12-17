"""Leaving the dashboard (an app switch, the phone locking) never leaves a button held on the computer.

Found 2026-12-17 by the monkey's new held-key check: Grab / drag on, then the page hidden, left the left button
down - every click on the computer then dragged. Now it is let go, and the person is told when they come back.
"""
import pytest

from support.board_sim import BoardSim
from support.ui import Dashboard

pytestmark = pytest.mark.ui
HIDE = ("v => { Object.defineProperty(document, 'hidden', {get: () => v, configurable: true});"
        "document.dispatchEvent(new Event('visibilitychange')); }")


def _left(sim):
    held = 0
    with sim.lock:
        for _, c in list(sim.log):
            if isinstance(c, tuple) and c and c[0] == "button" and c[1] == 1:
                held = 1 if c[2] == 1 else 0 if c[2] == 0 else held
    return held


def test_grab_is_let_go_when_the_page_is_left_and_the_person_is_told(browser):
    sim = BoardSim()
    ui = Dashboard(browser, sim).open()
    try:
        ui.page.evaluate("go('pad')")
        ui.page.evaluate("setGrab(true)")
        ui.idle(200)
        assert _left(sim) == 1, "grab holds the left button"
        ui.page.evaluate(HIDE, True)
        ui.idle(300)
        assert _left(sim) == 0, "left held after leaving the page"
        ui.page.evaluate(HIDE, False)
        ui.wait_toast("Grab / drag was let go while you were away")
        assert not ui.page.evaluate("grabLock"), "the Grab button shows off"
    finally:
        ui.close()

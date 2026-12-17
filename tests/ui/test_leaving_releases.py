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
        ui.wait_toast("let go while you were away")
        assert not ui.page.evaluate("grabLock"), "the Grab button shows off"
    finally:
        ui.close()


def test_a_latched_modifier_is_let_go_when_the_page_is_left(browser):
    """Monkey seed 4 (2026-12-17): Alt latched on the keyboard, the page left - Alt stayed down on the computer."""
    sim = BoardSim()
    ui = Dashboard(browser, sim).open()
    try:
        ui.page.evaluate("go('keys')")
        ui.page.evaluate("keyDown('ALT')")
        ui.idle(200)
        def alt_down():
            down = False
            with sim.lock:
                for _, c in list(sim.log):
                    if isinstance(c, tuple) and c and c[0] == "key" and c[2] == "ALT":
                        down = c[1]
                    elif isinstance(c, dict) and c.get("cmd") in ("key_down", "key_up") and c.get("key") == "ALT":
                        down = c["cmd"] == "key_down"
            return down
        assert alt_down()
        ui.page.evaluate(HIDE, True)
        ui.idle(300)
        assert not alt_down(), "Alt left held after leaving the page"
        ui.page.evaluate(HIDE, False)
        ui.wait_toast("let go while you were away")
    finally:
        ui.close()

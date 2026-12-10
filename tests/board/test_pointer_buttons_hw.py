"""D-23 on the board itself: a press reaches the computer whichever pointer moved last.

The v4.6 release run found relative clicks lost on macOS (buttons declared in both pointer collections). Here the
board holds the left button and macOS's own button state is read - no page, and every press lands where the
cursor already is (the absolute leg aims at it), released at once. macOS only (Quartz); the e2e tier covers the page.
"""
import platform
import time

import pytest

pytestmark = pytest.mark.board

Quartz = pytest.importorskip("Quartz") if platform.system() == "Darwin" else None


def _down():
    return bool(Quartz.CGEventSourceButtonState(Quartz.kCGEventSourceStateHIDSystemState, 0))


@pytest.fixture
def host(board):
    if platform.system() != "Darwin":
        pytest.skip("reads macOS's button state")
    board.wait_host()
    yield board
    board.cmd({"cmd": "key_release_all"})


@pytest.mark.parametrize("pointer", ["relative", "absolute"])
def test_a_press_reaches_the_mac_from_either_pointer(host, pointer):
    for _ in range(3):
        if pointer == "relative":
            host.cmd({"cmd": "mouse_move", "dx": 2, "dy": 0}, None)
        else:
            # where the cursor already is: the press lands on nothing new
            here = Quartz.CGEventGetLocation(Quartz.CGEventCreate(None))
            b = Quartz.CGDisplayBounds(Quartz.CGMainDisplayID())
            host.cmd({"cmd": "mouse_abs", "x": int(here.x / b.size.width * 32767),
                      "y": int(here.y / b.size.height * 32767)}, None)
        time.sleep(0.25)
        host.cmd({"cmd": "mouse_press", "button": "left"}, None)
        time.sleep(0.35)
        down = _down()
        host.cmd({"cmd": "mouse_release", "button": "left"}, None)
        time.sleep(0.35)
        assert down, f"a press after a {pointer} move did not reach macOS"
        assert not _down(), f"the button stayed down after a {pointer} move"

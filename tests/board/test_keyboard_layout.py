"""D-56 on a real board: the layout is kept over a restart, passwords need a confirmed one, nothing is typed here.
Every setting is put back. (What is typed on a computer with that layout: e2e/test_layouts_e2e.py.)"""
import time

import pytest

from support.board import BoardError

pytestmark = pytest.mark.board


@pytest.fixture
def layout(board):
    before = board.cmd({"cmd": "kb_layout"}, "kb_layout")
    os_ = board.wait_host()["host_os"]   # also after the restart below
    if os_ not in ("mac", "windows", "linux"):
        pytest.skip("the board does not know what computer it is in")
    yield board
    r = board.cmd({"cmd": "kb_layout", "use": before["use"], "places": before["layout_places"]}, "kb_layout")
    assert (r["use"], r["layout_places"]) == (before["use"], before["layout_places"])


def test_a_layout_is_picked_listed_and_said_in_status(layout):
    r = layout.cmd({"cmd": "kb_layout", "use": "de"}, "kb_layout")
    assert (r["layout"], r["layout_from"]) == ("German (QWERTZ)", "hand") and len(r["known"]) > 25
    st = layout.status()
    assert (st["layout"], st["layout_from"]) == ("German (QWERTZ)", "hand")
    assert layout.cmd({"cmd": "kb_layout", "use": "us"}, "kb_layout")["layout"] == "US"


def test_every_known_layout_loads(layout):
    """Each table goes through the board's own flash and check once."""
    for k in layout.cmd({"cmd": "kb_layout"}, "kb_layout")["known"]:
        assert layout.cmd({"cmd": "kb_layout", "use": k["id"]}, "kb_layout")["layout"] == k["name"]


def test_it_survives_a_restart(layout):
    layout.cmd({"cmd": "kb_layout", "use": "fr", "places": True}, "kb_layout")
    while (up := layout.status()["uptime_sec"]) < 15:
        time.sleep(1)                     # so that a smaller number afterwards can only be a new start
    layout.ser.rts = True                 # the COM cable's reset line, DTR left alone: a plain start, no network needed
    time.sleep(0.2)
    layout.ser.rts = False
    end, now = time.time() + 30, None
    while now is None and time.time() < end:
        try:
            now = layout.cmd({"cmd": "status"}, "status", timeout=2).get("uptime_sec")
        except BoardError:
            pass                          # still starting
    assert now is not None and now < up, "the board did not restart"
    r = layout.cmd({"cmd": "kb_layout"}, "kb_layout", timeout=20)
    assert (r["use"], r["layout_places"]) == ("fr", True)


def test_a_password_is_not_saved_with_an_untested_layout(layout):
    layout.cmd({"cmd": "kb_layout", "use": "fr"}, "kb_layout")
    if layout.cmd({"cmd": "kb_layout"}, "kb_layout")["layout_ok"] or not layout.status()["auth_set"]:
        pytest.skip("this board has French confirmed already, or no PIN")
    r = layout.cmd({"cmd": "pc_save", "name": "x", "password": "x", "keys": "here"})
    assert r["reply"] == "layout_not_tested"

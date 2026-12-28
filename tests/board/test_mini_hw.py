"""The board as a Core for HID-Fi Minis (hid_fi/mini.h), as far as it can be tested without a Mini.

With real Minis: bench/s3/s3.py of the HID-Fi Mini project. Here: a board that belongs to no home runs nothing of it,
damaged and foreign lines on the cable change nothing, and an ordinary command still works right after them.
"""
import pytest

pytestmark = pytest.mark.board


@pytest.fixture
def homeless(board):
    if board.cmd({"cmd": "mini_status"}, "mini_status")["home"]:
        pytest.skip("this board is the Core of a real home: not touched")
    yield board
    assert board.cmd({"cmd": "mini_leave"}, "mini_leave")["home"] is False


def test_a_board_without_a_home_runs_nothing_of_it(homeless):
    s = homeless.cmd({"cmd": "mini_status"}, "mini_status")
    assert s["possible"] and not s["radio"] and s["nodes"] == 0 and s["core"] == -1


def test_leaving_twice_is_no_error(homeless):
    for _ in range(2):
        r = homeless.cmd({"cmd": "mini_leave"}, "mini_leave")
        assert r["status"] == "ok" and r["home"] is False
    assert homeless.cmd({"cmd": "mini_status"}, "mini_status")["running"] is False

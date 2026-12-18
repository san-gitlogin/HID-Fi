"""A board's name on real hardware (owner 2026-12-18: "people can't remember MAC much").

Over the network alone (no cable needed): a board on firmware from before names answers the Companion's `name` op
"Unknown op" - what the Companion turns into "too old to be named from here - update it first" (the Rust model test
a_board_on_firmware_from_before_names_says_to_update_it). Measured on esp-hid-4c39ec at v4.8.1, 2026-12-18.
Over USB serial, on firmware with names: the name is set, shown in status, cleaned, refused when too long, and the
board's own name put back. Names are compared as hashes, never printed (tests never hold board data).
"""
import hashlib
import json
import urllib.error
import urllib.request

import pytest

pytestmark = pytest.mark.board


def _h(s):
    return hashlib.sha256(s.encode()).hexdigest()[:10]


def _status(host):
    try:
        with urllib.request.urlopen(f"http://{host}/api/status", timeout=6) as r:
            return json.loads(r.read())
    except OSError:
        pytest.skip(f"{host} is not reachable on this network")


@pytest.mark.parametrize("host", ["esp-hid-4c39ec.local", "esp-hid-09f7c8.local"])
def test_firmware_from_before_names_refuses_the_op_as_the_companion_expects(host):
    st = _status(host)
    if "name" in st:
        pytest.skip(f"{host} runs {st.get('firmware')}, which has names - the serial test covers it")
    req = urllib.request.Request(f"http://{host}/api/companion", method="POST",
                                 headers={"Content-Type": "application/json"},
                                 data=json.dumps({"op": "name", "id": "0" * 32, "name_hex": "", "chal": "00",
                                                  "mac": "00"}).encode())
    try:
        urllib.request.urlopen(req, timeout=6)
        pytest.fail("an op the firmware does not know was accepted")
    except urllib.error.HTTPError as e:
        assert e.code == 400
        body = json.loads(e.read())
        assert body["reply"] == "bad_request" and body["message"] == "Unknown op", body


def test_a_name_set_over_usb_shows_in_status_is_cleaned_and_the_old_one_comes_back(board):
    st = board.status()
    if "name" not in st:
        pytest.skip(f"this board runs {st.get('firmware')}, from before names - flash it first")
    before = st["name"]
    try:
        r = board.cmd({"cmd": "board_name", "name": "  HID-Fi test ✓  "}, want="board_name")
        assert r["status"] == "ok" and r["name"] == "HID-Fi test ✓", "trimmed, non-ASCII kept"
        assert _h(board.status()["name"]) == _h("HID-Fi test ✓")
        bad = board.cmd({"cmd": "board_name", "name": "x" * 33})
        assert bad.get("reply") == "bad_name", bad
        bad = board.cmd({"cmd": "board_name", "name": "two\nlines"})
        assert bad.get("reply") == "bad_name", bad
        assert _h(board.status()["name"]) == _h("HID-Fi test ✓"), "a refused name changes nothing"
        assert board.cmd({"cmd": "board_name"}, want="board_name")["name"] == "HID-Fi test ✓", "read only"
    finally:
        board.cmd({"cmd": "board_name", "name": before}, want="board_name")
        assert _h(board.status()["name"]) == _h(before), "the board's own name is back"

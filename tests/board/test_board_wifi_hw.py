"""The board's WiFi as HID-Fi Companion shows it, against what the board says over its USB cable.

Owner 2026-12-18: "I want the companion to show which wifi network the board is connected to ... This must be tested
thoroughly." The Companion reads GET /api/status over the network (service::wifi_of); this compares every field with
the board's own status read over serial, and checks the Companion never takes another board's answer. Network names
and addresses are compared, never printed (tests/... never hold board data).
"""
import hashlib
import json
import subprocess
import time

import pytest

from support import paths

pytestmark = pytest.mark.board
EXE = paths.REPO / "companion" / "target" / "debug" / "examples" / "board_wifi"


def _h(s):
    return hashlib.sha256(s.encode()).hexdigest()[:10]


@pytest.fixture(scope="module")
def reader():
    r = subprocess.run(["cargo", "build", "-q", "-p", "hidfi-companion", "--example", "board_wifi"],
                       cwd=paths.REPO / "companion", capture_output=True, text=True, timeout=1800)
    assert r.returncode == 0, r.stderr[-600:]
    return lambda url, mac: subprocess.run([str(EXE), url, mac], capture_output=True, text=True, timeout=30).stdout.strip()


def _online(board, timeout=90):
    end = time.time() + timeout
    while time.time() < end:
        s = board.status()
        if s.get("wifi_connected") and s.get("wifi_ip"):
            return s
        time.sleep(2)
    pytest.skip("the board is not on a home network")


def test_the_companion_reads_the_same_wifi_the_board_reports_over_usb(board, reader):
    st = _online(board)
    mac = st["mac"].replace(":", "")
    got = reader(f"http://{st['wifi_ip']}", mac)
    assert got != "none", "the Companion could not read this board's WiFi"
    w = json.loads(got)
    assert w["joined"] is True
    assert _h(w["ssid"]) == _h(st["wifi_ssid"]), "the network name differs from the board's own"
    assert w["ip"] == st["wifi_ip"]
    assert abs(w["rssi"] - st["wifi_rssi"]) <= 15, "the signal is the board's (it moves a little between reads)"
    assert w["signal"] in ("strong signal", "good signal", "fair signal", "weak signal")
    if st.get("ap_running", True):
        assert _h(w["own"]) == _h(st["ap_ssid"]), "its own WiFi name"


def test_an_answer_from_another_board_is_never_taken(board, reader):
    st = _online(board)
    assert reader(f"http://{st['wifi_ip']}", "000000000000") == "none"


@pytest.mark.parametrize("name", ["esp-hid-4c39ec", "esp-hid-09f7c8"])
def test_over_the_network_alone_the_companion_reads_each_board_as_it_says(reader, name):
    """No USB serial needed (the COM cable may be out): the board's own JSON, read here, against the Companion's
    reading of the same address - every field, and the right board."""
    import urllib.request
    url = f"http://{name}.local"
    try:
        with urllib.request.urlopen(url + "/api/status", timeout=6) as r:
            st = json.loads(r.read())
    except OSError:
        pytest.skip(f"{name} is not reachable on this network")
    mac = st["mac"].replace(":", "")
    w = json.loads(reader(url, mac))
    assert w["joined"] == bool(st.get("wifi_connected"))
    if w["joined"]:
        assert _h(w["ssid"]) == _h(st["wifi_ssid"]) and w["ip"] == st["wifi_ip"]
        assert abs(w["rssi"] - st["wifi_rssi"]) <= 15
    assert reader(url, "000000000000") == "none", "another board's answer is never taken"

"""D-35 on the real board: Wake-on-LAN goes out as the standard magic packet for a paired computer.

The board learns a paired computer's MAC from its ARP table when that computer's HID-Fi Companion beats
right on the board's home network. This needs a paired Companion running on THIS computer (on the board's
subnet); it waits for the board to say it can wake it, listens on UDP 9 and 7, sends `wol`, and checks every
packet is six 0xFF then this computer's MAC sixteen times. Nothing wakes or sleeps: this computer is awake.
"""
import re
import socket
import subprocess
import sys
import threading
import time

import pytest

pytestmark = pytest.mark.board


def _my_macs():
    out = subprocess.run(["ifconfig"] if sys.platform != "win32" else ["ipconfig", "/all"],
                         capture_output=True, text=True).stdout
    return {m.lower().replace("-", ":") for m in re.findall(r"(?:ether|Physical Address[ .]*:)\s*([0-9A-Fa-f:-]{17})", out)}


def _online(board):
    end = time.time() + 90                 # opening the COM port restarted it: back on the home network first
    while time.time() < end:
        if board.cmd({"cmd": "status"}, "status").get("wifi_connected"):
            return
        time.sleep(2)
    pytest.skip("the board is not on a home network")


def test_the_board_sends_the_magic_packet_for_a_paired_computer(board):
    _online(board)
    end, me = time.time() + 150, None
    while time.time() < end:
        pcs = board.cmd({"cmd": "companion_list"}, "companion_list").get("paired", [])
        me = next((p for p in pcs if p.get("wake")), None)
        if me:
            break
        time.sleep(5)
    if not me:
        pytest.skip("no paired Companion has run on the board's network from this computer yet: nothing to wake")
    got = []

    def listen(port):
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        s.bind(("0.0.0.0", port))
        s.settimeout(0.5)
        stop = time.time() + 8
        while time.time() < stop:
            try:
                got.append(s.recvfrom(2048)[0])
            except socket.timeout:
                pass
    ts = [threading.Thread(target=listen, args=(p,), daemon=True) for p in (9, 7)]
    [t.start() for t in ts]
    time.sleep(0.5)
    r = board.cmd({"cmd": "wol", "id": me["id"]}, "wol")
    [t.join() for t in ts]
    assert r.get("status") == "ok" and r.get("sent") == 1, r
    assert got, "no wake packet reached this computer"
    macs = {":".join(f"{b:02x}" for b in d[6:12]) for d in got}
    assert all(d[:6] == b"\xff" * 6 and len(d) == 102 and d[6:] == d[6:12] * 16 for d in got), "not a magic packet"
    assert macs & _my_macs(), f"the packet names {macs}, not this computer ({_my_macs()})"


def test_a_computer_the_board_does_not_know_is_not_woken(board):
    _online(board)
    r = board.cmd({"cmd": "wol", "id": "0" * 32}, "wol")
    assert r.get("status") == "error", r

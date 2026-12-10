"""The AI agent link on the board itself (D-20, D-21; hid_fi/agent_link.h).

With the link on, the board's own USB cable carries a serial port beside the keyboard and mouse, and it obeys
only commands signed with a computer's Companion pairing - typing, keys, the pointer and status, never settings,
the PIN, the vault or WiFi. Until the v4.6 release run nothing tested this on hardware, and a board with the link
on broke 13 recovery tests and the Companion's view of it (D-22).

The board must have its native USB plugged into this computer too. The signed checks use this computer's own
Companion pairing (as tools/agent/broker.py does) and skip when it is not paired with the board. Nothing here
types or moves anything: the only signed command run is status.
"""
import json
import os
import sys
import time

import pytest
import serial
import serial.tools.list_ports

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "tools", "agent"))
import agent_link  # noqa: E402  the host side, as the broker uses it

pytestmark = pytest.mark.board


def _mac(board):
    return board.status()["mac"].replace(":", "").upper()


def _links(mac):
    return [p.device for p in serial.tools.list_ports.comports()
            if p.vid == 0x303A and (p.serial_number or "").replace(":", "").upper() == mac]


def _wait(pred, secs, step=0.25):
    end = time.time() + secs
    while time.time() < end:
        v = pred()
        if v:
            return v
        time.sleep(step)
    return None


@pytest.fixture(scope="module")
def link_on(_board_holder):
    """The link switched on for this file, and back as it was after."""
    b = _board_holder.get()
    was = bool(b.status().get("agent_link"))
    if not was:
        b.set_agent_link(True)
    m = _mac(b)
    if not _wait(lambda: _links(m), 20):
        if not was:
            b.set_agent_link(False)
        pytest.skip("the board's native USB is not plugged into this computer")
    yield m
    if not was:
        _board_holder.get().set_agent_link(False)


class Port:
    def __init__(self, device):
        self.s = serial.Serial()
        self.s.port, self.s.baudrate, self.s.timeout = device, 115200, 0.3
        self.s.dtr = True                       # the board's USB serial answers with DTR raised
        # The Companion, when running, opens a newly appeared board port once to ask whether it is in recovery
        # (D-22): wait out that moment; anything longer is a real failure.
        end = time.time() + 10
        while True:
            try:
                self.s.open()
                break
            except serial.SerialException as e:
                if "busy" not in str(e).lower() or time.time() > end:
                    raise
                time.sleep(0.3)
        time.sleep(0.2)
        self.s.reset_input_buffer()

    def ask(self, line, secs=3.0):
        self.s.write((line + "\n").encode())
        end = time.time() + secs
        while time.time() < end:
            raw = self.s.readline().decode("utf-8", "replace").strip()
            if raw.startswith("{"):
                try:
                    d = json.loads(raw)
                except json.JSONDecodeError:
                    continue
                if "event" not in d:
                    return d
        raise AssertionError(f"no answer on the agent link to {line[:40]!r}")

    def close(self):
        self.s.close()


@pytest.fixture
def port(link_on):
    p = Port(_links(link_on)[0])
    yield p
    p.close()


def test_the_link_is_one_serial_port_beside_the_keyboard(board, link_on):
    assert len(_links(link_on)) == 1
    st = board.status()
    assert st.get("agent_link") is True and st.get("usb_mounted") and st.get("hid_ready", True)


def test_nothing_is_obeyed_before_a_session(port):
    r = port.ask(json.dumps({"cmd": "status"}))
    assert r.get("reply") == "no_session"


def test_a_session_gives_a_fresh_nonce_each_time(port):
    a = port.ask(json.dumps({"op": "hello"}))
    b = port.ask(json.dumps({"op": "hello"}))
    assert a.get("reply") == b.get("reply") == "agent_hello"
    assert len(a.get("nonce", "")) == 32 and a["nonce"] != b["nonce"]


def test_a_computer_that_is_not_paired_is_refused(port):
    s = agent_link.Signer("00" * 16, bytes(32))
    s.start(port.ask(s.hello())["nonce"])
    r = port.ask(s.wrap({"cmd": "status"}))
    assert r.get("reply") == "unknown_pc"


def _paired(mac):
    try:
        return agent_link.identity(mac)
    except (OSError, KeyError, ValueError):
        pytest.skip("this computer's Companion is not paired with the board - the signed checks need its pairing")


def test_a_paired_computer_is_obeyed_for_status_only(port, link_on):
    cid, key = _paired(link_on)
    s = agent_link.Signer(cid, key)
    s.start(port.ask(s.hello())["nonce"])
    st = port.ask(s.wrap({"cmd": "status"}))
    assert st.get("reply") == "status" and st.get("agent_link") is True
    # never settings, the vault or WiFi - even signed
    for body in ({"cmd": "vault_list"}, {"cmd": "ap_password"}, {"cmd": "agent_link", "on": False}):
        r = port.ask(s.wrap(body))
        assert r.get("reply") == "not_on_agent_link", (body["cmd"], r.get("reply"))


def test_a_recorded_command_cannot_be_replayed_or_forged(port, link_on):
    cid, key = _paired(link_on)
    s = agent_link.Signer(cid, key)
    s.start(port.ask(s.hello())["nonce"])
    line = s.wrap({"cmd": "status"})
    assert port.ask(line).get("reply") == "status"
    assert port.ask(line).get("reply") == "stale_seq"
    wrong = agent_link.Signer(cid, bytes(32))
    wrong.start(s.nonce)
    wrong.seq = s.seq
    assert port.ask(wrong.wrap({"cmd": "status"})).get("reply") == "bad_mac"


def test_switching_it_off_takes_the_port_away(board, link_on):
    board.set_agent_link(False)
    try:
        assert _wait(lambda: not _links(link_on), 20), "the agent link's port stayed after switching it off"
        assert board.status().get("agent_link") is False
    finally:
        board.set_agent_link(True)
    assert _wait(lambda: _links(link_on), 20), "the agent link's port did not come back"


def test_a_person_can_pause_the_ai_and_it_shows_who(board, port, link_on):
    """D-25: a signed command marks the AI active by its computer's name; paused, the link refuses all but status."""
    cid, key = _paired(link_on)
    s = agent_link.Signer(cid, key)
    s.start(port.ask(s.hello())["nonce"])
    assert port.ask(s.wrap({"cmd": "key_release_all"})).get("status") == "ok"
    assert board.status().get("agent_active"), "the AI's command did not show on the board's status"
    board.cmd({"cmd": "agent_hold", "on": True}, "agent_hold")
    try:
        assert port.ask(s.wrap({"cmd": "key_release_all"})).get("reply") == "paused_by_person"
        assert port.ask(s.wrap({"cmd": "status"})).get("reply") == "status", "status must still answer while paused"
        st = board.status()
        assert st.get("agent_held") is True and st.get("agent_who"), st
    finally:
        board.cmd({"cmd": "agent_hold", "on": False}, "agent_hold")
    assert port.ask(s.wrap({"cmd": "key_release_all"})).get("status") == "ok"


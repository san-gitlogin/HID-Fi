"""D-20: the agent link - signed input commands from a paired Companion over the native USB.

The firmware side is read from source (the unit tier cannot run TinyUSB); the host side is
tools/agent/agent_link.py, and both must build the very same proof message. Proven on a real
board in docs/NIGHT_LOG.md.
"""
import hashlib
import hmac
import re
import sys

import pytest

from support import paths
from support.board_sim import BoardSim

pytestmark = pytest.mark.unit
FW = paths.TESTS.parent / "hid_fi"
sys.path.insert(0, str(paths.TESTS.parent / "tools" / "agent"))


def header():
    return (FW / "agent_link.h").read_text(encoding="utf-8")


def test_only_input_commands_are_allowed():
    allowed = set(re.findall(r'"([a-z_]+)"', header()[header().index("AGENT_ALLOWED[]"):header().index("nullptr };")]))
    assert {"type", "press", "mouse_abs", "mouse_click", "status", "type_stop"} <= allowed
    for never in ("auth", "set_pin", "vault_get", "vault_type", "vault_save", "wifi_configure", "ap_password",
                  "recovery_exit", "factory_reset", "agent_link", "macro_save", "set_host_os", "pointer_mode",
                  "companion_pair", "ota_check", "net_sim"):
        assert never not in allowed, f"{never} must never be reachable over the agent link"


def test_the_link_is_off_by_default_and_signed():
    ino = (FW / "hid_fi.ino").read_text(encoding="utf-8")
    assert 'preferences.getBool("agentl", false)' in ino, "off unless switched on"
    assert "agentSerial->enableReboot(false)" in ino, "opening the link must never restart the board"
    h = header()
    assert "compFindPaired(id)" in h and "comp_ct_equal(want, mac, 32)" in h and "seq <= agentSeq" in h
    r = BoardSim().handle({"cmd": "agent_link", "on": True}, "serial")[0]
    assert r["reply"] == "agent_link" and r["changed"] and r["rebooting"]


def test_the_host_signs_exactly_what_the_board_checks():
    import agent_link
    key, nonce, seq, cmd = bytes(range(32)), "00" * 16, 7, '{"cmd":"status"}'
    want = hmac.new(key, f"agent|{nonce}|{seq}|{cmd}".encode(), hashlib.sha256).hexdigest()
    assert agent_link.proof(key, nonce, seq, cmd) == want
    assert 'String("agent|") + nh + "|" + String(seq) + "|" + cmd' in header()

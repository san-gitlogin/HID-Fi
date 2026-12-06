"""The host side of the agent link (D-20, hid_fi/agent_link.h): sign commands with this
computer's Companion pairing and send them down the keyboard's own USB cable.

The identity is the Companion's: its install id (state.json) and the pairing key it shares with
that board (pairing-<MAC>.key, owner-only). Nothing here can drive a board this computer is not
paired with, and nothing recorded can be replayed (a fresh nonce per session, a rising seq).
"""
import hashlib
import hmac
import json
import os
import sys

COMPANION_DIR = os.path.expanduser(
    "~/Library/Application Support/HID-Fi Companion" if sys.platform == "darwin" else "~/.config/hidfi-companion")


def proof(key, nonce_hex, seq, cmd_text):
    """HMAC-SHA256(key, "agent|nonce|seq|cmd") as hex - exactly what the board checks."""
    return hmac.new(key, f"agent|{nonce_hex}|{seq}|{cmd_text}".encode(), hashlib.sha256).hexdigest()


def identity(mac, folder=COMPANION_DIR):
    """(companion id hex, pairing key bytes) for the board with this MAC (12 hex digits)."""
    mac = mac.replace(":", "").upper()
    with open(os.path.join(folder, "state.json"), encoding="utf-8") as f:
        cid = json.load(f)["id"]
    with open(os.path.join(folder, f"pairing-{mac}.key"), encoding="utf-8") as f:
        key = bytes.fromhex(f.read().strip())
    return cid, key


def native_port(mac):
    """The board's own serial link (the agent link), found by its USB serial number = its MAC."""
    from serial.tools import list_ports
    want = mac.replace(":", "").upper()
    for p in list_ports.comports():
        if (p.serial_number or "").replace(":", "").upper() == want:
            return p.device
    return None


class Signer:
    def __init__(self, cid, key):
        self.cid, self.key, self.nonce, self.seq = cid, key, None, 0

    def hello(self):
        return json.dumps({"op": "hello"})

    def start(self, nonce):
        self.nonce, self.seq = nonce, 0

    def wrap(self, body):
        cmd = json.dumps(body, separators=(",", ":"), ensure_ascii=False)
        self.seq += 1
        return json.dumps({"id": self.cid, "seq": self.seq, "cmd": cmd, "mac": proof(self.key, self.nonce, self.seq, cmd)},
                          ensure_ascii=False)

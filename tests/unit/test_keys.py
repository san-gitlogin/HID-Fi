"""Every way the firmware presses keys, run for real on the computer (support/keys.py) and held to v5.0's bytes.

K3, K6, S6 and P5 of docs/TEST_PLAN_KEYBOARD.md: with a US layout - or none known - no report and no wait may differ from
v5.0, whatever is added for other keyboards. golden/keys_v5.json was recorded from v5.0's own code.
"""
import re

import pytest

from support import keys, paths
from support.board_sim import ACTIONS

pytestmark = pytest.mark.unit
OSES = ["mac", "windows", "linux"]
PC = {"pcprof/n0": "Home", "pcprof/p0": "Aa1!@#\"'\\/^~`{", "pcprof/o0": "\x02"}
VAULT = {"vault/l0": "Mail", "vault/s0": "s3cr3t!Z"}


def _page():
    return (paths.REPO / "hid_fi" / "web_ui.h").read_text(encoding="utf-8")


def _shortcuts():
    body = _page().split("const SC=[", 1)[1].split("\n];", 1)[0]
    rows = re.findall(r"^\['((?:[^'\\]|\\.)*)','([^']*)','([^']*)','([^']*)'", body, re.M)
    assert len(rows) > 150, "the shortcut table was not read"
    return sorted({k for r in rows for k in r[1:] if k})


def everything():
    """label -> command: all that the map names, on each kind of computer."""
    c = {}
    for o in OSES:
        for a in ACTIONS:
            c[f"do {a} {o}"] = {"cmd": "do", "a": a, "_os": o}
        for g in ("switch_app task_view desktop_left desktop_right show_desktop back forward close_tab new_tab copy paste "
                  "undo zoom_in zoom_out").split():
            c[f"gesture {g} {o}"] = {"cmd": "gesture", "name": g, "_os": o}
        c[f"lock {o}"] = {"cmd": "lock", "_os": o}
        c[f"unlock typed {o}"] = {"cmd": "unlock", "password": PC["pcprof/p0"], "_os": o}
        c[f"unlock ctrl-alt-del {o}"] = {"cmd": "unlock", "password": "a", "ctrl_alt_del": True, "_os": o}
        c[f"unlock saved mac {o}"] = {"cmd": "unlock", "profile": 0, "_os": o, "_nvs": PC}
        c[f"unlock saved, no OS kept {o}"] = {"cmd": "unlock", "profile": 0, "_os": o, "_nvs": {k: v for k, v in PC.items() if k[-2] != "o"}}
        c[f"open app {o}"] = {"cmd": "open", "app": "System Settings", "_os": o}
        c[f"open run {o}"] = {"cmd": "open", "run": "https://a.b/?q=~x", "_os": o}
        c[f"steps {o}"] = {"cmd": "steps", "_os": o, "s": ["do copy", "type a@b", "key CTRL+/", "wait 5", "click right"]}
    for k in _shortcuts():
        c[f"press {k}"] = {"cmd": "press", "keys": k}
    for a in "next prev start end black white".split():
        c[f"presenter {a}"] = {"cmd": "presenter", "action": a}
    # S6: the Mac's Keyboard Setup Assistant asks for the key beside Shift: a position, on any layout
    for k in ("Z", "/"):
        c[f"press {k}"] = {"cmd": "press", "keys": k}
    for name in ["ESC", "TAB", "CAPSLOCK", "SHIFT", "RALT", "KP5", "PLUS", "MINUS", "SPACE", "F12"] + [chr(i) for i in range(33, 127)]:
        c[f"key {name} down"] = {"cmd": "_frame", "key": name, "down": True}
        c[f"key {name} up"] = {"cmd": "_frame", "key": name, "_keep": True}
    for line in ("key CTRL+SHIFT+T", "Text Hello, World", "no verb: ~/x", "click middle", "delay 30"):
        c[f"macro {line}"] = {"cmd": "_line", "line": line}
    c["vault"] = {"cmd": "vault_type", "slot": 0, "enter": True, "_nvs": VAULT}
    c["click ctrl+shift"] = {"cmd": "mouse_click", "modifiers": "CTRL+SHIFT"}
    c["type"] = {"cmd": "type", "text": "He said: \"{x} ~ y\"\nb", "enter": True}
    c["type caps"] = {"cmd": "type", "text": "aB1", "_caps": True}
    c["test_hid"] = {"cmd": "test_hid"}
    return c


@pytest.fixture(scope="module")
def exe():
    return keys.build()


def _record(exe):
    cmds = everything()
    out = keys.run(exe, list(cmds.values()))
    return {k: r["keys"] + ("  STILL HELD" if r["held"] else "") for k, r in zip(cmds, out)}


def test_every_key_press_is_exactly_v5(exe, golden):
    got = _record(exe)
    assert got == _record(exe), "not the same twice"
    golden("keys_v5", got)
    stuck = [k for k, v in got.items() if v.endswith("HELD") and not re.match(r"key .* down", k)]
    assert not stuck, stuck


@pytest.mark.parametrize("cmd", ["_frame", "key_down"])
def test_a_raw_byte_is_never_a_key(exe, cmd):
    """K6: a byte of 0x80 or more is a raw key code to the core: 0xB0 pressed Enter, 0x83 the Windows key."""
    rows = [{"cmd": cmd, "byte": b, "down": True} for b in range(0x80, 0x100)] if cmd == "_frame" else \
           [{"cmd": cmd, "key": k} for k in ("\u00e9", "\u0b85", "\U0001f600")]
    assert [r["keys"] for r in keys.run(exe, rows)] == [""] * len(rows)


FAULTS = {
    "undo is another key": ('"GUI+Z",           "CTRL+Z",          "CTRL+Z"', '"GUI+W",           "CTRL+Z",          "CTRL+Z"'),
    "a shortcut's keys stay down": ('else if (a == combo::RELEASE) Keyboard.releaseAll();', 'else if (a == combo::RELEASE) {}'),
    "modifiers with the key": ("if (comboKeys(comboStr, true)) delay(combo::MOD_MS);", "comboKeys(comboStr, true);"),
    "lock is another key": ('"CTRL+GUI+Q" : "GUI+L"', '"CTRL+GUI+Q" : "GUI+K"'),
    "a saved Mac is woken with Esc": ("bool mac = (slotOs != OS_UNKNOWN) ? (slotOs == OS_MAC) : hostIsMac();", "bool mac = hostIsMac();"),
    "the password loses its Enter": ('COM_SERIAL.println("[UNLOCK] Step 4: Enter");\n    Keyboard.press(KEY_RETURN);', ''),
    "an up is a down": ("if (isDown) Keyboard.press(k); else Keyboard.release(k);", "Keyboard.press(k);"),
    "text loses a wait": ("km::LSHIFT);\n    kbWait(kbCharMs);\n", "km::LSHIFT);\n"),
}


@pytest.mark.slow
@pytest.mark.parametrize("name", FAULTS)
def test_the_recording_notices(name):
    import json
    want = json.loads((paths.GOLDEN / "keys_v5.json").read_text(encoding="utf-8"))
    assert _record(keys.build([FAULTS[name]], tag="keys_mutant")) != want, f"not noticed: {name}"


def test_f13_to_f24_are_the_keys_no_keyboard_has(exe):
    """Added after v5.1 for a Mini's button: free on every computer. HID usages 0x68-0x73, one press and one release each."""
    names = [f"F{n}" for n in range(12, 25)]
    out = [r["keys"] for r in keys.run(exe, [{"cmd": "press", "keys": k} for k in names])]
    assert len(set(out)) == len(names), "two of them press the same key"
    for k, line in zip(names, out):
        assert f"{0x45 + int(k[1:]) - 12 if k == 'F12' else 0x68 + int(k[1:]) - 13:02x}" in line.lower(), (k, line)
    unknown = [r["keys"] for r in keys.run(exe, [{"cmd": "press", "keys": k} for k in ("F25", "F99", "F1X")])]
    assert all(u == "120 00:" for u in unknown), unknown     # nothing down, only the usual "all up"

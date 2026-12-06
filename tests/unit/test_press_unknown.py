"""`press` says which key names it did not know (they were not pressed), still answering ok.

Found by R11 (docs/AI_CONTROL_RESEARCH.md): a model sent "⌘+⇧+F"; the board answered ok and
pressed nothing, four turns running. The model is the firmware read by board_sim.
"""
import pytest

from support.board_sim import BoardSim

pytestmark = pytest.mark.unit


def press(keys):
    return BoardSim().handle({"cmd": "press", "keys": keys}, "serial")[0]


def test_known_combos_report_nothing_unknown():
    for k in ("GUI+T", "CTRL+SHIFT+ESC", "ALT+F4", "ENTER", "GUI+SHIFT+4", "a"):
        r = press(k)
        assert r["status"] == "ok" and "unknown" not in r, (k, r)


def test_symbols_and_typos_are_named():
    r = press("⌘+⇧+F")
    assert r["status"] == "ok" and r["unknown"] == ["⌘", "⇧"]
    assert press("CTRL+ENTRE")["unknown"] == ["ENTRE"]


def test_the_firmware_builds_the_same_field():
    from support import firmware
    t = firmware.ino_text()
    body = t[t.index("void handlePress(const JsonDocument& inDoc) {"):]
    body = body[:body.index("\n}\n")]
    assert 'createNestedArray("unknown")' in body and "mapKeyName(tokens[i]) == 0" in body

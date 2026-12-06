"""D-19: both pointers always exist, so switching never reboots and nothing stays held.

The firmware side is checked by reading the source (the unit tier cannot run TinyUSB);
the board model must answer as the firmware does. Measured on a real Mac in D-19.
"""
import re

import pytest

from support import paths
from support.board_sim import BoardSim

pytestmark = pytest.mark.unit
FW = paths.TESTS.parent / "hid_fi"


def test_mouse_abs_works_in_relative_mode():
    sim = BoardSim()
    assert sim.pointer_mode == "relative"
    r = sim.handle({"cmd": "mouse_abs", "x": 16384, "y": 40000}, "serial")[0]
    assert r["status"] == "ok" and (r["x"], r["y"]) == (16384, 32767)


def test_switching_the_pointer_mode_never_reboots():
    sim = BoardSim()
    r = sim.handle({"cmd": "pointer_mode", "mode": "absolute", "reboot": True}, "serial")[0]
    assert r["changed"] is True and r["rebooting"] is False and sim.pointer_mode == "absolute"


def test_the_firmware_carries_both_pointers_in_one_device():
    ino = (FW / "hid_fi.ino").read_text(encoding="utf-8")
    cpp = (FW / "pointer.cpp").read_text(encoding="utf-8")
    assert "new DualPointer()" in ino
    assert not re.search(r"new USBHID(Relative|Absolute)Mouse", ino), "a core mouse would take the report ID again"
    assert "TUD_HID_REPORT_DESC_MOUSE(HID_REPORT_ID(HID_REPORT_ID_MOUSE))" in cpp
    assert "TUD_HID_REPORT_DESC_ABSMOUSE(HID_REPORT_ID(REPORT_ID_ABS_POINTER))" in cpp
    assert cpp.index("TUD_HID_REPORT_DESC_MOUSE") < cpp.index("TUD_HID_REPORT_DESC_ABSMOUSE"), \
        "the relative mouse must come first: BIOS/UEFI take the first mouse they find"
    assert "pendingRestartAt" not in ino[ino.index("void handlePointerMode(const JsonDocument& inDoc) {"):ino.index("void handleGamepadEnable(const JsonDocument& inDoc) {")]


def test_a_held_button_is_released_before_the_other_pointer_reports():
    cpp = (FW / "pointer.cpp").read_text(encoding="utf-8")
    hand = cpp[cpp.index("void DualPointer::handOver"):]
    assert "last != to && btn" in hand and "{ 0," in hand, "the old pointer must report the buttons up"
    ino = (FW / "hid_fi.ino").read_text(encoding="utf-8")
    pm = ino[ino.index("void handlePointerMode(const JsonDocument& inDoc) {"):ino.index("void handleGamepadEnable(const JsonDocument& inDoc) {")]
    assert "pointer->buttons(0)" in pm, "a mode switch must not leave a button down"

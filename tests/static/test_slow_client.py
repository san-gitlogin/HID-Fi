"""The main loop never waits for a phone (D-69, hid_fi/slow_client.h). On a real board: tests/board/test_gone_phone.py."""
import re

import pytest

from support import paths

pytestmark = pytest.mark.static
INO = (paths.REPO / "hid_fi" / "hid_fi.ino").read_text(encoding="utf-8")


def test_nothing_is_sent_to_a_page_without_a_look():
    """What the board has to say of itself, and every answer: only after takes(). The few bytes a page gets for its first word are no danger: its line is empty."""
    sends = [line.strip() for line in INO.splitlines() if re.search(r"webSocket\.(sendTXT|sendBIN|broadcast)", line) and not line.strip().startswith("//")]
    bare = [line for line in sends if "webSocket.takes(" not in line]
    assert len(sends) - len(bare) == 2 and all("num, " in line for line in bare), bare


def test_the_page_never_goes_out_in_one_piece():
    assert "WEB_INTERFACE" in INO and not re.search(r"webServer\.send(_P|Content(_P)?)?\([^;]*WEB_INTERFACE", INO)
    loop = INO[INO.index("\nvoid loop() {"):]
    assert loop.index("webServer.handleClient();") < loop.index("pageOut.tick();") < loop.index("webSocket.tick();")
    assert re.search(r"^PatientServer +webServer\(80\);\nPatientSockets +webSocket\(81\);", INO, re.M)


def test_the_calls_that_must_not_wait_do_not():
    s = (paths.REPO / "hid_fi" / "slow_client.cpp").read_text(encoding="utf-8")
    assert "send(fd, b, n, MSG_DONTWAIT)" in s and "MSG_PEEK | MSG_DONTWAIT" in s

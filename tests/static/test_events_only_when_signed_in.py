"""Events go to the pages that have signed in, and to nobody else.

2026-12-29, found while a bench test listened like a page without the PIN: every open socket was told every event, so a
device on the same network that did not know the PIN read what terminal tasks printed (v5.1 and before)."""
import re

import pytest

from support import paths

pytestmark = pytest.mark.static
FW = paths.REPO / "hid_fi"


def code(f):
    return re.sub(r"//.*", "", f.read_text(encoding="utf-8"))


def test_nothing_is_sent_to_every_open_socket():
    files = [*FW.glob("*.ino"), *FW.glob("*.h")]
    assert len(files) > 10
    for f in files:
        assert "broadcastTXT" not in code(f) and "broadcastBIN" not in code(f), f"{f.name}: use wsTell()"


def test_an_event_goes_only_to_sockets_that_have_signed_in():
    t = code(FW / "hid_fi.ino")
    i = t.index("void wsTell(String& out) {")
    body = t[i:t.index("\n}", i)]
    assert re.search(r"if \(wsAuthed\[i\] && webSocket\.clientIsConnected\(i\)\) webSocket\.sendTXT\(i, out\);", body)
    assert body.count("sendTXT") == 1

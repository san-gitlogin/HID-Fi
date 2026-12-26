"""An HTTPClient must be destroyed before the connection it uses (2026-12-26).

~HTTPClient() calls stop() on its connection when the server dropped it. Declared before the connection it was destroyed after it:
a second release of freed memory. That damaged the heap and showed up as a stuck WiFi driver and panics in places that had nothing
to do with it (docs/TESTING.md, wifi_tx_panic). So: in a block, no connection is declared after an HTTPClient.
"""
import re

import pytest

from support import paths

pytestmark = pytest.mark.static
FIRMWARE = paths.TESTS.parent / "hid_fi"
DECL = re.compile(r"^\s*(HTTPClient|NetworkClientSecure|NetworkClient|WiFiClientSecure|WiFiClient)\s+\w+\s*;")


def wrong_order(text):
    """Line numbers of the connections declared after an HTTPClient in the same block."""
    bad, depth, http_at = [], 0, []
    for n, line in enumerate(text.splitlines(), 1):
        code = line.split("//")[0]
        m = DECL.match(code)
        if m and m[1] == "HTTPClient":
            http_at.append(depth)
        elif m and http_at and http_at[-1] == depth:
            bad.append(n)
        depth += code.count("{") - code.count("}")
        while http_at and http_at[-1] > depth:
            http_at.pop()
    return bad


def test_no_connection_is_declared_after_its_http_client():
    seen = 0
    for f in [*FIRMWARE.glob("*.h"), *FIRMWARE.glob("*.ino")]:
        text = f.read_text(encoding="utf-8")
        seen += len(re.findall(r"^\s*HTTPClient\s+\w+\s*;", text, re.M))
        assert not wrong_order(text), f"{f.name}: declare the connection before the HTTPClient, lines {wrong_order(text)}"
    assert seen >= 2, "no HTTPClient found: this check looks at nothing"


def test_the_check_sees_the_old_order():
    old = "void f() {\n  while (1) {\n    HTTPClient http;\n    NetworkClientSecure tls;\n    NetworkClient plain;\n  }\n}\n"
    assert wrong_order(old) == [4, 5]
    assert wrong_order("void f() {\n  HTTPClient http;\n}\nvoid g() {\n  NetworkClient probe;\n}\n") == []

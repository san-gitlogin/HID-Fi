"""The dashboard goes out compressed, and only once to each browser (D-74): 628 KB on every visit took up to 29 s on a busy WiFi."""
import pathlib
import sys

import pytest

pytestmark = pytest.mark.static

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import build_page  # noqa: E402


def test_what_is_sent_is_the_page_as_it_is_edited():
    page, mark = build_page.written()
    assert page == build_page.page(), "web_ui.h was edited: python3 tools/build_page.py"
    assert mark == build_page.mark(page), "a browser would keep the old page"


def test_a_visit_fits_through_a_busy_wifi():
    s = build_page.OUT.read_text(encoding="utf-8")
    size = sum(1 for x in s[s.index("{") + 1:s.index("}")].split(",") if x.strip())
    assert size < 230_000, f"{size} bytes on the first visit"


def test_the_board_sends_that_one_and_says_so():
    ino = (ROOT / "hid_fi" / "hid_fi.ino").read_text(encoding="utf-8")
    assert '#include "web_ui.h"' not in ino, "436 KB of the program for nothing"
    assert 'header("If-None-Match") == WEB_PAGE_MARK' in ino and "webServer.send(304)" in ino
    head = (ROOT / "hid_fi" / "slow_client.h").read_text(encoding="utf-8")
    assert "Content-Encoding: gzip" in head and "ETag: %s" in head and "Cache-Control: no-cache" in head

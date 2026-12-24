"""One Chromium per test process for the whole ui tier.

Playwright's sync API allows one running instance per process; under
pytest-xdist the BDD scenarios, the responsive matrix and the older dashboard
tests share a worker, so they share this browser. Each test opens its own
context, which is what isolates them.
"""
import pytest


@pytest.fixture(scope="session")
def pw():
    """The one Playwright of this process (the Companion window tests launch
    WebKit from it too)."""
    from playwright.sync_api import sync_playwright
    with sync_playwright() as p:
        yield p


OPENED = []       # the session's browser, once some test asked for it


@pytest.fixture(scope="session")
def browser(pw):
    # HIDFI_UI_BROWSER=webkit: the same tier in Safari's engine (an iPhone's behaviour
    # that Chromium does not have - "Tap for sound" froze the picture, 2026-11-26).
    import os
    b = pw.webkit.launch() if os.environ.get("HIDFI_UI_BROWSER") == "webkit" else pw.chromium.launch()
    OPENED.append(b)
    yield b
    b.close()


def pages_left(before):
    """Closes what was opened since `before` and is still open; returns its addresses, one list per context."""
    left = [c for b in OPENED for c in b.contexts if c not in before]
    urls = [[p.url for p in c.pages] for c in left]
    for c in left:
        c.close()
    return urls


@pytest.fixture(autouse=True)
def no_page_left_open():
    """A test closes every page it opened. A forgotten page keeps asking the simulated board ten times a second; while
    a later test runs without the browser (69 s of speech recognition) nobody answers, Playwright throws the oldest
    questions away, and that error landed in two voice tests that never opened the page (2026-12-24).
    Not by `request.fixturenames`: a scenario asks for its browser only while it runs, so it is not named there."""
    before = {c for b in OPENED for c in b.contexts}
    yield
    left = pages_left(before)
    assert not left, f"left {len(left)} browser context(s) open: {left}"

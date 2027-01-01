"""The page of the Companion's window says when it is there. What the app sends before that comes to nobody (2027-01-01)."""
import pytest

pytestmark = pytest.mark.ui


def test_the_page_says_when_it_is_there(win):
    p = win.open()
    assert p.evaluate("window.__sent") == ["ready"], "once, and only when it can draw"
    assert p.evaluate("typeof window.render") == "function"

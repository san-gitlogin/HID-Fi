"""The guard that every dashboard test closes its pages (tests/ui/conftest.py) must see a forgotten one."""
import pytest

pytestmark = pytest.mark.ui


def test_a_forgotten_page_is_seen_and_closed(browser, request):
    guard = request.config.pluginmanager.get_plugin(str(request.path.parent / "conftest.py"))
    before = set(browser.contexts)
    browser.new_context().new_page()
    assert guard.pages_left(before) == [["about:blank"]]
    assert set(browser.contexts) == before
    assert guard.pages_left(before) == []

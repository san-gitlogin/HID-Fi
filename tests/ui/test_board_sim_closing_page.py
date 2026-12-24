"""The simulated board and a page that closes while it is being answered (2026-12-24)."""
import types

import pytest
from playwright.sync_api import Error

from support import board_sim

pytestmark = pytest.mark.ui


class _Page:
    def __init__(self):
        self.handlers = []

    def add_init_script(self, *_a, **_k): pass
    def route_web_socket(self, *_a): pass
    def route(self, _url, fn): self.handlers.append(fn)


def _tick(error):
    def fulfill(**_k):
        raise Error(error)
    page = _Page()
    board_sim.BoardSim().attach(page, "<p></p>")
    page.handlers[0](types.SimpleNamespace(fulfill=fulfill), types.SimpleNamespace(url=board_sim.URL + "__sim_tick"))


def test_an_answer_to_a_page_that_closed_ends_there():
    _tick("Route.fulfill: Target page, context or browser has been closed")


def test_any_other_error_of_an_answer_still_fails():
    with pytest.raises(Error, match="already handled"):
        _tick("Route.fulfill: Route is already handled!")

"""tools/agent - the focus guard that decides whether the board may type.

Found live on 2026-12-05: NSWorkspace.frontmostApplication is cached and refreshed
only when the calling thread's run loop turns, so the guard's watcher thread kept
reading "iTerm2 is in front" while TextEdit was. A guard that reads a stale answer
lets the board type into the wrong app, so the cached call is banned here.
"""
import ast
import pathlib

import pytest

from support import paths

pytestmark = pytest.mark.unit

AGENT = paths.TESTS.parent / "tools" / "agent"


def _func(src, name):
    for node in ast.walk(ast.parse(src)):
        if isinstance(node, ast.FunctionDef) and node.name == name:
            return ast.get_source_segment(src, node)
    raise AssertionError(f"{name} not found")


def test_front_app_is_asked_of_the_window_server_not_a_cached_value():
    body = _func((AGENT / "mac_ax.py").read_text(encoding="utf-8"), "front_pid")
    code = "\n".join(l for l in body.splitlines() if not l.strip().startswith(("#", '"""')) and "NSWorkspace" not in l.split("#")[0] or "CGWindowList" in l)
    assert "frontmostApplication" not in code
    assert "CGWindowListCopyWindowInfo" in body


def test_typing_is_watched_and_stopped_when_focus_moves():
    src = (AGENT / "term.py").read_text(encoding="utf-8")
    body = _func(src, "_type_guarded")
    assert "type_stop" in body and "in_front" in body, "the watcher must stop the board's typing"
    assert "ensure_front" in body, "typing starts only with the agent's window in front"


def test_the_broker_socket_is_private():
    src = (AGENT / "broker.py").read_text(encoding="utf-8")
    assert "0o600" in src and "AF_UNIX" in src, "a socket others can reach lets them type through real hardware"

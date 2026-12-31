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


def test_front_app_is_the_app_the_keys_go_to_not_the_top_window():
    # 2026-12-06: a TextEdit copy with no window was the active app; the window list still showed the
    # terminal on top, so the guard let the board type - into TextEdit, where every key was lost
    body = _func((AGENT / "mac_ax.py").read_text(encoding="utf-8"), "front_pid")
    assert body.index("_front_process()") < body.index("CGWindowListCopyWindowInfo"), \
        "the live active app first; the window list is only the fallback"


@pytest.mark.skipif(not __import__("sys").platform == "darwin", reason="macOS LaunchServices")
def test_front_pid_matches_what_launchservices_says_is_active():
    import subprocess
    import sys
    sys.path.insert(0, str(AGENT))
    try:
        import mac_ax
    except ImportError:
        pytest.skip("pyobjc not installed")

    def expected():
        out = subprocess.run(["lsappinfo", "info", "-only", "pid", subprocess.run(
            ["lsappinfo", "front"], capture_output=True, text=True).stdout.strip()], capture_output=True, text=True).stdout
        return int(out.split("=")[-1]) if "=" in out else None

    # Somebody may change the app between the questions: only an answer with the same app before and after it counts
    for _ in range(10):
        before, got, after = expected(), mac_ax.front_pid(), expected()
        if before is None:
            pytest.skip("no front app (login window)")
        if before == after:
            break
    assert got == before == after


def test_typing_is_watched_and_stopped_when_focus_moves():
    src = (AGENT / "term.py").read_text(encoding="utf-8")
    body = _func(src, "_type_guarded")
    assert "type_stop" in body and "in_front" in body, "the watcher must stop the board's typing"
    assert "ensure_front" in body, "typing starts only with the agent's window in front"


def test_the_broker_socket_is_private():
    src = (AGENT / "broker.py").read_text(encoding="utf-8")
    assert "0o600" in src and "AF_UNIX" in src, "a socket others can reach lets them type through real hardware"


def test_presence_counts_a_person_but_not_the_agents_own_input():
    import sys
    sys.path.insert(0, str(AGENT))
    from broker import Broker
    seen = Broker.human_seen
    assert seen(last_hid=100.0, agent_busy_until=90.0, last_human=50.0)        # a person, after the agent stopped
    assert not seen(last_hid=100.0, agent_busy_until=101.0, last_human=50.0)   # the board typing: not a person
    assert not seen(last_hid=40.0, agent_busy_until=0.0, last_human=50.0)      # older than the last person seen


def test_commands_are_typed_never_pasted():
    # a paste checked the focus once, then delivered a whole command to the owner's browser
    src = (AGENT / "term.py").read_text(encoding="utf-8")
    assert "PASTE_OVER = 10**9" in src
    body = _func(src, "ensure_front")
    assert "settle" in body, "the terminal must stay in front for a moment before keys go out"


def test_no_tool_asks_the_cached_app_list():
    # NSWorkspace.runningApplications never shows an app started after the process: a long-running
    # server missed TextEdit copies and could miss a permission dialog (2026-12-07)
    for f in list(AGENT.glob("*.py")) + [AGENT.parent / "ai_research" / "bench.py"]:
        code = "\n".join(l.split("#")[0] for l in f.read_text(encoding="utf-8").splitlines()
                         if not l.strip().startswith(('"""', "#")))
        if f.name == "mac_ax.py":
            code = code.replace("NSWorkspace's runningApplications", "")
        assert "runningApplications()" not in code, f.name

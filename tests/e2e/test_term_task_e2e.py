"""D-24 on a real computer: the board opens a terminal, types a command, and the output and exit code come back
down its own USB cable (docs/TERMINAL_TASKS.md).

macOS here (Terminal, by Spotlight and a new window). It types on this computer - hands off, as the rest of the
e2e tier. The board needs the agent link on (its USB serial carries the output back) and its native USB on this
computer. The Terminal window the board opens is closed afterwards, found by a marker made at run time.
"""
import json
import platform
import secrets
import subprocess
import time

import pytest

pytestmark = pytest.mark.e2e


def _events_until(board, phases_end, secs):
    """Collect term events from the board until one of phases_end (or the time runs out)."""
    seen = [e for e in board.events if e.get("event") == "term"]     # what arrived while a command waited
    board.events[:] = [e for e in board.events if e.get("event") != "term"]
    if any(e.get("phase") in phases_end for e in seen):
        return seen
    end = time.time() + secs
    while time.time() < end:
        line = board._readline()
        if not line.startswith("{"):
            continue
        try:
            d = json.loads(line)
        except ValueError:
            continue
        if d.get("event") == "term":
            seen.append(d)
            if d.get("phase") in phases_end:
                break
    return seen


def _terminal_with(marker):
    script = ('tell application "Terminal" to count (every window whose busy is false and name does not contain "claude" and history of selected tab '
              'contains "' + marker + '")')
    r = subprocess.run(["osascript", "-e", script], capture_output=True, text=True, timeout=20)
    return int((r.stdout or "0").strip() or 0)


def _close_terminal_with(marker):
    script = ('tell application "Terminal" to close (every window whose contents of selected tab contains "'
              + marker + '") saving no')
    subprocess.run(["osascript", "-e", script], capture_output=True, timeout=20)


@pytest.fixture
def mac_link(board):
    if platform.system() != "Darwin":
        pytest.skip("this test drives macOS Terminal")
    st = board.wait_host()
    if not st.get("agent_link"):
        pytest.skip("the agent link is off - its USB serial carries the output back (Settings > AI agent link)")
    # The task brings Terminal to the front; what was in front before (the e2e tier's own test page) goes back
    # in front after - the typing tests after these lost their page to it (2026-12-11, 8 failures).
    front = subprocess.run(["osascript", "-e", 'tell application "System Events" to get name of first process '
                            'whose frontmost is true'], capture_output=True, text=True, timeout=20).stdout.strip()
    yield board
    if front and front != "Terminal":
        subprocess.run(["osascript", "-e", f'tell application "System Events" to set frontmost of process "{front}" to true'],
                       capture_output=True, timeout=20)
        time.sleep(0.5)


def test_a_task_brings_its_output_and_exit_code_back(mac_link):
    board = mac_link
    marker = "hidfi-e2e-" + secrets.token_hex(4)
    line = f"echo {marker}; echo second line café; ( exit 7 )"
    r = board.cmd({"cmd": "term_run", "line": line, "title": "e2e", "os": "mac", "timeout_s": 60}, "term_run")
    try:
        assert r["status"] == "ok", r
        ev = _events_until(board, ("done", "timeout", "no_result", "stopped"), 70)
        phases = [e["phase"] for e in ev]
        outs = [ln for e in ev if e["phase"] == "out" for ln in e.get("lines", [])]
        assert phases[:3] == ["typing", "typed", "running"], phases
        assert outs == [marker, "second line café"], outs     # any text: the command goes base64-encoded
        assert ev[-1]["phase"] == "done" and ev[-1]["code"] == 7, ev[-1]
        assert board.status().get("term") is None, "the task is still listed after it ended"
        # the task closes the window it opened (owner: "you have to clean up the terminals after you use")
        end = time.time() + 10                # Terminal closes it a moment after the shell exits
        while _terminal_with(marker) and time.time() < end:
            time.sleep(0.5)
        assert not _terminal_with(marker), "the task's Terminal window is still open after it ended"
    finally:
        board.cmd({"cmd": "term_stop"}, "term_stop")
        _close_terminal_with(marker)


def test_a_second_task_is_refused_while_one_runs(mac_link):
    board = mac_link
    marker = "hidfi-e2e-" + secrets.token_hex(4)
    r = board.cmd({"cmd": "term_run", "line": f"echo {marker}; sleep 3", "title": "first", "os": "mac"}, "term_run")
    try:
        assert r["status"] == "ok", r
        r2 = board.cmd({"cmd": "term_run", "line": "echo no", "os": "mac"}, "term_run")
        assert r2["status"] == "error" and r2["error"] == "busy" and r2["title"] == "first", r2
        ev = _events_until(board, ("done", "timeout", "no_result"), 40)
        assert ev and ev[-1]["phase"] == "done" and ev[-1]["code"] == 0, ev[-1:]
    finally:
        board.cmd({"cmd": "term_stop"}, "term_stop")
        _close_terminal_with(marker)


def test_stop_ends_the_task_and_closes_its_window(mac_link):
    """Stop types Ctrl+C: the command ends and the task's window still closes (fuzzing left 13 open, 2026-12-11)."""
    board = mac_link
    marker = "hidfi-e2e-" + secrets.token_hex(4)
    r = board.cmd({"cmd": "term_run", "line": f"echo {marker}; sleep 30", "title": "stop", "os": "mac"}, "term_run")
    try:
        assert r["status"] == "ok", r
        ev = _events_until(board, ("running",), 40)
        assert ev and ev[-1]["phase"] == "running", ev[-1:]
        time.sleep(1.5)
        board.cmd({"cmd": "term_stop"}, "term_stop")
        end = time.time() + 12
        while _terminal_with(marker) and time.time() < end:
            time.sleep(0.5)
        assert not _terminal_with(marker), "the stopped task's window is still open"
    finally:
        _close_terminal_with(marker)


def _terminal_ids():
    r = subprocess.run(["osascript", "-e", 'tell application "Terminal" to get id of every window'], capture_output=True, text=True)
    return {x.strip() for x in r.stdout.split(",") if x.strip()}


def test_stop_while_still_typing_never_runs_it_and_closes_the_window(mac_link):
    """Stop before the command is typed whole: it must never run, and the window it opened must still close
    (fuzzing left nine open, 2026-12-11)."""
    board = mac_link
    marker = "hidfi-e2e-" + secrets.token_hex(4)
    before = _terminal_ids()
    long_line = f"echo {marker} " + "x" * 1400              # ~2,300 characters: about 6 s of typing at the fast pace
    r = board.cmd({"cmd": "term_run", "line": long_line, "title": "stop-typing", "os": "mac"}, "term_run")
    try:
        assert r["status"] == "ok", r
        # "typed" means the last key has gone out (D-31), so Stop is timed from "typing": the Mac takes about 4 s
        # to open Terminal, then the keys start - Stop lands about 1 s into them.
        _events_until(board, ("typing",), 10)
        time.sleep(5.0)
        board.cmd({"cmd": "term_stop"}, "term_stop")
        later = _events_until(board, ("running", "done"), 6)
        assert not any(e["phase"] in ("running", "done") for e in later), f"the stopped command ran: {later}"
        end = time.time() + 15
        while _terminal_with("HIDFI") and _terminal_with(marker[:6]) and time.time() < end:
            time.sleep(0.5)
        # Its own window: one that was not there before. Counting every idle window blamed the owner's (2026-12-26).
        while (left := _terminal_ids() - before) and time.time() < end:
            time.sleep(0.5)
        assert not left, "the stopped task's window is still open"
    finally:
        _close_terminal_with(marker)

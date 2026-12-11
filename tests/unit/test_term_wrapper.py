"""D-24: the wrapper the board types runs here, in real shells, exactly as typed (support.board_sim.term_wrapped is
byte-checked against term_task.h by tests/board/test_sim_contract.py).

The command travels in base64 with its byte count: it runs only if it arrived whole. A key the computer missed must
never become another command - so a wrapper with a character dropped from (or added to) its base64 must say
HIDFI-GARBLED and run nothing. No board here: the port the wrapper tees to does not exist, so its lines are on stdout.
"""
import re
import shutil
import subprocess

import pytest

from support.board_sim import term_wrapped

pytestmark = pytest.mark.unit
SHELLS = [s for s in ("bash", "zsh") if shutil.which(s)]


def _run(shell, wrapped, tmp_path):
    r = subprocess.run([shell, "-c", wrapped], capture_output=True, text=True, timeout=30, cwd=tmp_path)
    lines = r.stdout.splitlines()
    end = next((ln for ln in lines if ln.startswith("HIDFI-END tok ")), None)
    body = [ln for ln in lines if not ln.startswith(("HIDFI-OUT", "HIDFI-END"))]
    return ("HIDFI-OUT tok" in lines), (int(end.split()[-1]) if end else None), body


def _sigint_as_a_terminal_gives_it():
    """A terminal starts its shell with SIGINT at its default. Test workers may run with it ignored, and a
    non-interactive shell that starts with a signal ignored cannot trap it (POSIX) - bash then never saw the
    Ctrl+C inside the full suite, while it passed alone."""
    import signal
    signal.signal(signal.SIGINT, signal.SIG_DFL)


def _wrap(line):
    return term_wrapped(line, "linux", "NOSUCHBOARD", "tok", close=False)


def _tamper(wrapped, how):
    b64 = re.search(r"c=\$\(echo ([A-Za-z0-9+/=]+)\|base64 -d\)", wrapped).group(1)
    bad = b64[:5] + b64[6:] if how == "drop" else b64[:5] + "Q" + b64[5:]
    return wrapped.replace(b64, bad, 1)


@pytest.mark.parametrize("shell", SHELLS)
def test_output_and_exit_code_come_back(shell, tmp_path):
    started, code, body = _run(shell, _wrap("echo one; echo two; ( exit 7 )"), tmp_path)
    assert started and code == 7 and body == ["one", "two"], (started, code, body)


@pytest.mark.parametrize("shell", SHELLS)
@pytest.mark.parametrize("line, want", [
    ("echo café 🚀", ["café 🚀"]),
    ("echo \"it's \\\"quoted\\\" & fine\"", ["it's \"quoted\" & fine"]),
    ("printf '%s\\n' 'a  b'", ["a  b"]),
])
def test_any_text_arrives_as_written(shell, tmp_path, line, want):
    started, code, body = _run(shell, _wrap(line), tmp_path)
    assert started and code == 0 and body == want, (started, code, body)


@pytest.mark.parametrize("shell", SHELLS)
@pytest.mark.parametrize("how", ["drop", "extra"])
def test_a_command_that_arrived_changed_never_runs(shell, tmp_path, how):
    marker = tmp_path / "ran"
    wrapped = _tamper(_wrap(f"touch {marker}; echo ran"), how)
    started, code, body = _run(shell, wrapped, tmp_path)
    assert started and code != 0 and body == ["HIDFI-GARBLED"], (started, code, body)
    assert not marker.exists(), "the changed command ran"


@pytest.mark.parametrize("shell", SHELLS)
def test_stop_ends_the_command_and_the_window_still_closes(shell, tmp_path):
    """Stop types Ctrl+C: the terminal sends SIGINT to the whole foreground group. The command must end, and the
    rest of the line - the part that closes the window - must still run (fuzzing left 13 windows open, 2026-12-11)."""
    import os
    import signal
    import time
    script = _wrap("sleep 5; echo NOT-STOPPED") + "; echo AFTER-STOP"
    p = subprocess.Popen([shell, "-c", script], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                         cwd=tmp_path, start_new_session=True,
                         preexec_fn=_sigint_as_a_terminal_gives_it)
    end = time.time() + 10                  # the command must be running: on a busy machine 1 s was not enough
    while time.time() < end and subprocess.run(["pgrep", "-g", str(p.pid), "-x", "sleep"], capture_output=True).returncode:
        time.sleep(0.05)
    os.killpg(p.pid, signal.SIGINT)
    out, _ = p.communicate(timeout=15)
    assert "NOT-STOPPED" not in out, out
    assert "AFTER-STOP" in out, f"the rest of the line did not run after Ctrl+C: {out!r}"



@pytest.mark.parametrize("shell", SHELLS)
def test_a_stop_before_the_command_starts_means_it_never_runs(shell, tmp_path):
    """Ctrl+C landing between 'typed' and 'started' must not let the command run afterwards (it did: the trap
    swallowed it, 2026-12-11)."""
    import os
    import signal
    marker = tmp_path / "ran"
    # the command waits a moment before it would start (a busy computer), and the Stop lands in that moment
    wrapped = _wrap(f"touch {marker}; echo RAN")
    head, rest = wrapped.split("{ echo HIDFI-OUT", 1)
    delayed = head + "sleep 1;{ echo HIDFI-OUT" + rest + "; echo AFTER-STOP"
    p = subprocess.Popen([shell, "-c", delayed], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                         cwd=tmp_path, start_new_session=True,
                         preexec_fn=_sigint_as_a_terminal_gives_it)
    import time
    time.sleep(0.4)
    os.killpg(p.pid, signal.SIGINT)
    out, _ = p.communicate(timeout=15)
    assert not marker.exists() and "RAN" not in out, f"a stopped command ran: {out!r}"
    assert "AFTER-STOP" in out, out


def test_the_typed_text_stays_short():
    """D-31: every character is typed (about 2-4 ms each with its release), so the wrapper is a speed budget. v4.7
    typed 601 characters on a Mac to run a 48-character command; the owner timed 'ip addr' and found it slow."""
    cmd = "ipconfig getifaddr en0 || ipconfig getifaddr en1"
    budget = {"mac": 480, "linux": 345, "windows": 1020}   # v4.7: 601, 441, 1165
    sizes = {o: len(term_wrapped(cmd, o, "B81F3FDA1A2C", "a1b2")) for o in budget}
    assert all(sizes[o] <= budget[o] for o in budget), f"the typed text grew: {sizes} (budget {budget})"

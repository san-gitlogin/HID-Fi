"""The serial scripts' send() takes only the answer to its own command (D-31 release run:
a stray line was read as the status reply and every status field came back None)."""
import importlib.util
import pathlib
import sys

import pytest

pytestmark = pytest.mark.unit

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))   # the scripts import serial_answer from beside them

# Every script that talks to the board over its COM port, and the name of its send.
SCRIPTS = {
    "test_power_health.py": "send", "test_memory_soak.py": "send", "test_host_os.py": "send",
    "test_secrets.py": "send", "test_vault.py": "send", "test_v34_features.py": "send",
    "test_wifi_join.py": "send", "test_mouse_led.py": "send_cmd",
}


def load(name):
    spec = importlib.util.spec_from_file_location(name[:-3], ROOT / name)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


@pytest.fixture(scope="module")
def ph():
    return load("test_power_health.py")


@pytest.mark.parametrize("line", [
    {"status": "ok", "reply": "net_fault", "kind": "clear"},
    {"status": "ok", "reply": "pong"},
    {"event": "sta_online", "status": "ok"},
    {"status": "ok"},
])
def test_a_line_for_something_else_is_not_the_status(ph, line):
    assert not ph.is_answer({"cmd": "status"}, line)


def test_the_status_reply_and_an_error_are_answers(ph):
    assert ph.is_answer({"cmd": "status"}, {"status": "ok", "reply": "status", "power_mode": "balanced"})
    assert ph.is_answer({"cmd": "status"}, {"status": "error", "reply": "busy"})
    assert ph.is_answer({"cmd": "ping"}, {"status": "ok", "reply": "pong"})


class Fake:
    """A COM port that, once written to, gives the planted lines in order."""
    def __init__(self, lines):
        self.lines = [l.encode() + b"\n" for l in lines]
        self.drained = False
    @property
    def in_waiting(self):
        return len(self.lines) if self.drained else 0
    def readline(self):
        return self.lines.pop(0) if self.drained and self.lines else b""
    def write(self, b):
        self.drained = True
    def flush(self):
        pass


def answer(script, cmd, lines):
    mod = load(script)
    got = getattr(mod, SCRIPTS[script])(Fake(lines), cmd, timeout=1)
    return got[0] if isinstance(got, tuple) else got


@pytest.mark.parametrize("script", SCRIPTS)
def test_every_script_reads_past_a_stray_line(script):
    stray = ['{"status":"ok","reply":"net_fault"}', '{"event":"boot"}', '{"status":"ok","reply":"pong"}']
    got = answer(script, {"cmd": "status"}, stray + ['{"status":"ok","reply":"status","power_mode":"saver"}'])
    assert got and got.get("power_mode") == "saver"
    got = answer(script, {"cmd": "macro_save", "slot": 1},
                 ['{"event":"sta_online","status":"ok"}', '{"status":"ok","reply":"status"}',
                  '{"status":"ok","reply":"macro_saved"}'])
    assert got and got.get("reply") == "macro_saved"


def test_a_varying_reply_still_takes_its_own_answer_or_an_error():
    from serial_answer import is_answer
    assert is_answer({"cmd": "unlock"}, {"status": "ok", "reply": "unlock_done"})
    assert is_answer({"cmd": "vault_get"}, {"status": "error", "reply": "vault_locked"})
    assert not is_answer({"cmd": "unlock"}, {"status": "ok", "reply": "wifi_status"})


def test_an_error_for_a_garbled_command_is_not_the_answer():
    # 2026-12-13: "status" sent during the boot arrived as "stats".
    from serial_answer import is_answer
    assert not is_answer({"cmd": "status"}, {"status": "error", "message": "Unknown command", "cmd": "stats"})
    assert is_answer({"cmd": "status"}, {"status": "error", "message": "Unknown command", "cmd": "status"})


def test_no_script_takes_any_reply_or_status_as_its_answer():
    import re
    loose = re.compile(r'(\w+)\.get\("reply"\) or \1\.get\("status"\)')
    found = [str(p.relative_to(ROOT.parent)) for d in (ROOT, ROOT.parent / "tools")
             for p in d.rglob("*.py") if p.name != "serial_answer.py" and loose.search(p.read_text(errors="replace"))]
    assert not found, f"use serial_answer.is_answer: {found}"

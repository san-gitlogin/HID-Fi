"""The serial scripts' send() takes only the answer to its own command (D-31 release run:
a stray line was read as the status reply and every status field came back None)."""
import importlib.util
import pathlib

import pytest

pytestmark = pytest.mark.unit

ROOT = pathlib.Path(__file__).resolve().parents[1]


@pytest.fixture(scope="module")
def ph():
    spec = importlib.util.spec_from_file_location("power_health", ROOT / "test_power_health.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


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


def test_the_script_reads_past_a_stray_line(ph):
    class Fake:
        def __init__(self):
            self.lines = [b'{"status":"ok","reply":"net_fault"}\n', b'{"event":"boot"}\n',
                          b'{"status":"ok","reply":"status","power_mode":"saver"}\n']
            self.drained = False
        @property
        def in_waiting(self):
            if not self.drained:
                return 0
            return len(self.lines)
        def readline(self):
            return self.lines.pop(0)
        def write(self, b):
            self.drained = True
        def flush(self):
            pass
    assert ph.send(Fake(), {"cmd": "status"}, timeout=1)["power_mode"] == "saver"

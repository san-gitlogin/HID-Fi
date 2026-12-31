"""tests/support/spoken.py: a `say` that hangs is stopped and tried once more, and no test calls `say` without that."""
import os
import re
import subprocess
import sys
import time

import pytest

from support import paths, spoken

pytestmark = [pytest.mark.unit, pytest.mark.skipif(sys.platform == "win32", reason="a stand-in for macOS's say, as a shell script")]


def stand_in(tmp_path, monkeypatch, hangs):
    """A `say` that hangs the first `hangs` times, and counts its calls."""
    calls, me = tmp_path / "calls", tmp_path / "say"
    me.write_text(f'#!/bin/sh\necho "$@" >> "{calls}"\n[ $(wc -l < "{calls}") -le {hangs} ] && exec sleep 60\necho made\n', encoding="utf-8")
    me.chmod(0o755)
    monkeypatch.setenv("PATH", f"{tmp_path}{os.pathsep}{os.environ['PATH']}")
    return lambda: calls.read_text(encoding="utf-8").splitlines()


def test_one_that_hangs_is_asked_again(tmp_path, monkeypatch):
    calls = stand_in(tmp_path, monkeypatch, hangs=1)
    assert spoken.say("-r", 200, "hello", seconds=2) == "made\n"
    assert calls() == ["-r 200 hello"] * 2


def test_one_that_always_hangs_ends_in_an_error(tmp_path, monkeypatch):
    calls, t = stand_in(tmp_path, monkeypatch, hangs=99), time.monotonic()
    with pytest.raises(subprocess.TimeoutExpired):
        spoken.say("hello", seconds=3)
    assert len(calls()) == spoken.TRIES and time.monotonic() - t < 30


def test_nobody_calls_say_without_an_end():
    direct = re.compile(r"""\[\s*['"](?:/usr/bin/)?say['"]""")
    assert direct.search('run(["say", "-v"')
    found = [str(f.relative_to(paths.REPO)) for d in ("tests", "tools", "mini") for f in sorted((paths.REPO / d).rglob("*.py"))
             if f.name not in ("spoken.py", "test_spoken.py") and direct.search(f.read_text(encoding="utf-8"))]
    assert found == [], "use support/spoken.py"

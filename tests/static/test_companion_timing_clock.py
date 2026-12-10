"""The Companion's timing tests measure with a clock that never jumps.

2026-12-10, Windows VM: overload.py reported "keyframes in -28757 s" and a burst at -0 fps - Windows moved its
wall clock back about 8 hours mid-test, and time.time() moved with it. Durations and deadlines use
time.monotonic(); only a log line's stamp is wall-clock time.
"""
import re
from pathlib import Path

import pytest

pytestmark = pytest.mark.static
TESTS = Path(__file__).resolve().parents[2] / "companion" / "tests"


@pytest.mark.parametrize("name", ["overload.py", "multi_view.py"])
def test_timing_tests_use_the_monotonic_clock(name):
    lines = (TESTS / name).read_text(encoding="utf-8").splitlines()
    wall = [f"{name}:{i}: {l.strip()}" for i, l in enumerate(lines, 1)
            if "time.time()" in l and not re.search(r"f\.write\(f\"\{time\.time\(\)", l)]
    assert not wall, "a duration on the wall clock jumps when the system corrects its time:\n" + "\n".join(wall)

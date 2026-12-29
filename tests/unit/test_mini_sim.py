"""The Minis' rules in simulated homes, each planted fault caught (mini/sim/run.py): one test for each part."""
import os
import sys

import pytest

from support import paths

pytestmark = pytest.mark.unit
sys.path.insert(0, str(paths.REPO / "mini" / "sim"))
import run as sim  # noqa: E402

needs = pytest.mark.skipif(os.name == "nt" or not sim.compiler(), reason="needs a C++ compiler and OpenSSL's headers (macOS, Linux)")


@needs
@pytest.mark.parametrize("part", list(sim.PARTS))
def test_the_rules_hold_and_every_planted_fault_is_caught(part):
    assert not sim.run([part], workers=2)


def test_no_fault_number_is_used_twice_and_each_is_planted_somewhere():
    import re
    numbers = [n for p in sim.PARTS.values() for n in p[3]]
    assert len(numbers) == len(set(numbers)) >= 228
    code = "".join(f.read_text(encoding="utf-8") for d in (sim.RULES, sim.HERE) for f in [*d.glob("*.h"), *d.glob("*.cpp")])
    planted = {int(n) for n in re.findall(r"(?:HM_FAULT\s*[=!]=\s*|fault\()(\d+)", code)}
    assert planted == set(numbers), f"planted but never tried: {sorted(planted - set(numbers))}; tried but not there: {sorted(set(numbers) - planted)}"


def test_each_simulation_is_run():
    assert {p[0] for p in sim.PARTS.values()} == {f.name for f in sim.HERE.glob("*.cpp")}


@needs
def test_a_fault_that_nobody_finds_is_reported(monkeypatch):
    monkeypatch.setitem(sim.PARTS, "sign", (*sim.PARTS["sign"][:3], [999]))
    assert sim.run(["sign"]) == ["NOT CAUGHT: fault 999 (sign)"]

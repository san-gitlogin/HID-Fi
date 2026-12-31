"""docs/TEST_PLAN_MINI_VOICE.md is a map, not a claim: what it calls AUTO is a test that exists, and each conversation test is on it."""
import re

import pytest
from support import paths

pytestmark = pytest.mark.static
MAP = (paths.REPO / "docs" / "TEST_PLAN_MINI_VOICE.md").read_text(encoding="utf-8")
MINIS = paths.REPO / "companion" / "crates" / "hidfi-companion" / "src" / "minis"


def test_every_conversation_test_is_on_the_map_and_the_other_way_round():
    there = set(re.findall(r"^fn ([a-h]\d)_", (MINIS / "talks.rs").read_text(encoding="utf-8"), re.M))
    named = {n for part in re.findall(r"talks ((?:[a-h]\d(?:, )?)+)", MAP) for n in re.findall(r"[a-h]\d", part)}
    assert there and named == there, f"only on the map: {named - there}; not on it: {there - named}"


def test_what_the_map_names_exists():
    tests = (MINIS / "tests.rs").read_text(encoding="utf-8")
    for name in ("one_voice_at_two_minis", "a_lamp_that_is_not_there", "half_a_sentence", "stop_is_quick",
                 "a_one_word_answer"):
        assert name in MAP and f"fn {name}" in tests, name
    assert "a_voice_in_the_room" in MAP and "fn a_voice_in_the_room" in (
        paths.REPO / "companion/crates/hidfi-stream/src/task.rs").read_text(encoding="utf-8")
    for f in ("tests/perf/test_mini_hears.py", "tests/static/test_mini_microphone.py", "tests/board/test_minis_with_companion.py",
              "tests/board/test_two_minis_at_once.py", "tests/support/say_to_mini.py"):
        assert f.rsplit("/", 1)[1].removesuffix(".py") in MAP and (paths.REPO / f).is_file(), f

"""tools/agent/lessons.py - lessons from surprises come back where they apply, earn or lose
weight by what happens next, and the bad ones go."""
import sys

import pytest

from support import paths

pytestmark = pytest.mark.unit
sys.path.insert(0, str(paths.TESTS.parent / "tools" / "agent"))
import lessons  # noqa: E402


@pytest.fixture
def L(tmp_path):
    return lessons.Lessons(str(tmp_path / "lessons.jsonl"))


def test_a_lesson_comes_back_only_where_its_words_match(L):
    L.learn("zsh sed -i", "macOS sed needs an argument after -i: sed -i '' 's/a/b/' file")
    assert [it["id"] for it in L.recall("zsh mac sed -i 's/x/y/' notes.txt")] == [1]
    assert L.recall("zsh mac grep -r foo") == []


def test_learning_the_same_thing_twice_strengthens_it(L):
    L.learn("zsh ls", "use ls -la")
    assert "already known" in L.learn("zsh  LS", "use ls -la")
    assert L.items[0]["weight"] == 2 and len(L.items) == 1


def test_a_lesson_that_keeps_failing_is_dropped(L, tmp_path):
    L.learn("zsh foo", "do bar")
    for _ in range(3):
        L.outcome([1], ok=False)
    assert L.items == []
    assert lessons.Lessons(L.path).items == []          # and it stays gone on disk


def test_helpful_lessons_rise_to_the_top(L):
    L.learn("zsh git", "first")
    L.learn("zsh git", "second")
    L.outcome([2], ok=True)
    assert [it["lesson"] for it in L.recall("zsh mac git status")] == ["second", "first"]


def test_lessons_are_kept_short_and_private(L):
    L.learn("zsh x", "y" * 1000)
    assert len(L.items[0]["lesson"]) == lessons.MAX_LEN
    import os, stat
    assert stat.S_IMODE(os.stat(L.path).st_mode) == 0o600

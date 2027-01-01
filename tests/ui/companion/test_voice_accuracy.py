"""Voice accuracy on what people say to a computer, in six voices and five accents (incl. Indian English), and two requests in one breath.

2026-12-17 walkthrough: "how much space is left on my disk" came back with another last word - embarrassing, and it matched no task.
2027-01-02, TinyASR: 180 of 192 requests exactly right without any hint, and on 300 recordings of two requests with a pause between
them half of it was lost once; Whisper base.en, up to v6.0, lost half of 6 of them without a word.
"""
import shutil

import pytest

from support import hearing, paths

pytestmark = pytest.mark.ui


@pytest.fixture(scope="module")
def heard(tmp_path_factory):
    if not shutil.which("say"):
        pytest.skip("needs macOS's say")
    rec = hearing.recordings(tmp_path_factory.mktemp("accuracy"), ("page", "pair"))
    return hearing.hear(hearing.build(paths.REPO), rec)


def _missed(heard, kind):
    return [(r["voice"], r["text"], r["heard"]) for r in heard if r["kind"] == kind and hearing.plain(r["text"]) != hearing.plain(r["heard"])]


def test_requests_in_many_accents(heard):
    n = hearing.count(heard)["page"]
    print(f"\n{n}")
    assert n["exactly right"] >= .90 * n["of"] and n["wrong words %"] <= 3 and n["half lost"] == 0, (n, _missed(heard, "page"))


def test_nothing_is_lost_behind_a_pause(heard):
    n = hearing.count(heard)["pair"]
    print(f"\n{n}")
    assert n["half lost"] == 0 and n["exactly right"] >= .80 * n["of"], (n, _missed(heard, "pair"))

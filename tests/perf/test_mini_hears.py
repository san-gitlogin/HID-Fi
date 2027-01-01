"""What a Mini's sentence is worth after the real speech engine (docs/TEST_PLAN_MINI_VOICE.md, part 2): computer voices, slow to quick,
with the hum of a room; silent, no board. The words that are checked are this computer's own voices, nobody's.

Measured on 2027-01-02 (TinyASR 82df8aa): 376 of 378 calls, 332 sentences exactly right, none of 96 others taken; Whisper base.en, up to
v6.0: 369 and 334. The floors are a little under that: they fall when somebody makes it worse."""
import sys

import pytest

from support import hearing, paths

pytestmark = pytest.mark.perf


@pytest.fixture(scope="module")
def heard(tmp_path_factory):
    if sys.platform != "darwin":
        pytest.skip("the voices of these tests are macOS's")
    rec = hearing.recordings(tmp_path_factory.mktemp("said"), ("mini", "none"), every=2)
    return hearing.hear(hearing.build(paths.REPO), rec)


def test_requests_are_understood_by_many_voices(heard):
    n = hearing.count(heard)["mini"]
    print(f"\n{n}")
    missed = [(r["voice"], r["pace"], r["text"], r["heard"]) for r in heard if r["kind"] == "mini" and hearing.plain(r["text"]) != hearing.plain(r["heard"])]
    assert n["calls"] >= .97 * n["of"] and n["exactly right"] >= .82 * n["of"] and n["wrong words %"] <= 8, (n, missed[:20])


def test_a_request_is_never_half_lost(heard):
    """Up to v6.0 "How much space is left on my disk?" could come out as "left on my desk."."""
    assert hearing.count(heard)["mini"]["half lost"] <= 3, [(r["text"], r["heard"]) for r in heard if r["kind"] == "mini"
                                                            and hearing.gone(hearing.plain(r["text"]), hearing.plain(r["heard"])) >= 2]


def test_talk_that_is_no_call_does_nothing(heard):
    assert hearing.count(heard)["none"]["taken for a call"] == 0, [(r["text"], r["heard"]) for r in heard if r["kind"] == "none" and r["call"]]

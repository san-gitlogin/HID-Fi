"""mini/mini.py flash: only the port that was named, only a C3, and what esptool accepts (a stand-in for it notes how it is called)."""
import argparse
import sys

import pytest

from support import paths

pytestmark = pytest.mark.unit
sys.path.insert(0, str(paths.REPO / "mini"))
import mini  # noqa: E402


@pytest.fixture
def calls(monkeypatch, tmp_path):
    got = []
    out = tmp_path / "program-build-bench"
    out.mkdir()
    (out / "firmware.ino.merged.bin").write_bytes(bytes(0x400000))
    (tmp_path / "models.bin").write_bytes(bytes(0x40000))
    monkeypatch.setattr(mini, "OUT", tmp_path)
    monkeypatch.setattr(mini, "ear", lambda _=None: (tmp_path, tmp_path / "models.bin"))
    monkeypatch.setattr(mini, "esptool", lambda: "esptool")
    monkeypatch.setattr(mini, "call", lambda *a, **k: got.append([str(x) for x in a]))
    return got


def args(**k):
    return argparse.Namespace(**{"port": "PORT-7", "bench": True, "as_": None, **k})


def test_the_program_then_its_ear_never_overlapping_in_one_call(calls):
    mini.flash(args())
    assert len(calls) == 2
    for c in calls:
        assert c[c.index("--port") + 1] == "PORT-7" and c[c.index("--chip") + 1] == "esp32c3"
        at = c[c.index("write-flash") + 1:]
        pieces = sorted((int(a, 16), int(a, 16) + len(open(f, "rb").read())) for a, f in zip(at[::2], at[1::2]))
        assert all(x[1] <= y[0] for x, y in zip(pieces, pieces[1:])), "esptool refuses pieces that overlap (2026-12-29)"
    assert [c[c.index("write-flash") + 1] for c in calls] == ["0x0", "0x290000"], "the ear last: the program's image is as large as the flash"


def test_a_program_that_was_not_built_is_not_flashed(calls):
    with pytest.raises(SystemExit):
        mini.flash(args(bench=False))
    assert not calls


def test_only_the_test_build_is_another_version_or_a_bad_one():
    for k in ({"as_": "0.2.0", "bad": None}, {"as_": None, "bad": 1}):
        with pytest.raises(SystemExit):
            mini.build(argparse.Namespace(bench=False, **k))

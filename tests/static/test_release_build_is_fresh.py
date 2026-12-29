"""tools/make_release.sh refuses a build older than its source. 2026-12-23: the last build said v4.9, so the version
check passed, but it was made before a dashboard fix - the release would have shipped without it."""
import os
import shutil
import subprocess

import pytest

from support import paths

pytestmark = pytest.mark.static


def _env():
    """Without git's own variables: a push from a linked work tree sets GIT_DIR for its hook, and with it `git commit` and
    `git tag` in a throwaway folder went into the real repository (2026-12-27: two commits and a tag, undone)."""
    return {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}


def _repo(tmp, ready=0):
    (tmp / "tools").mkdir()
    (tmp / "hid_fi" / "build").mkdir(parents=True)
    shutil.copy(paths.REPO / "tools" / "make_release.sh", tmp / "tools")
    (tmp / "tools" / "release_ready.py").write_text(f"print('asked');raise SystemExit({ready})\n", encoding="utf-8")
    (tmp / ".gitignore").write_text("hid_fi/build/\n", encoding="utf-8")
    (tmp / "hid_fi" / "web_ui.h").write_text("// page\n", encoding="utf-8")
    (tmp / "hid_fi" / "src" / "mini").mkdir(parents=True)
    (tmp / "hid_fi" / "src" / "mini" / "link.h").write_text("// rules\n", encoding="utf-8")
    (tmp / "hid_fi" / "build" / "hid_fi.ino.bin").write_text("hid_fi_v9.9", encoding="utf-8")
    git = lambda *a: subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@t", *a], cwd=tmp, check=True,
                                    capture_output=True, env=_env())
    git("init", "-q"); git("add", "-A"); git("commit", "-qm", "x"); git("tag", "v9.9")
    return tmp


def _run(tmp):
    r = subprocess.run(["bash", "tools/make_release.sh", "v9.9"], cwd=tmp, capture_output=True, text=True, timeout=60, env=_env())
    return r.returncode, r.stdout + r.stderr


@pytest.mark.skipif(os.name == "nt", reason="the release is made on a Mac or Linux")
def test_a_build_older_than_its_source_is_refused_and_a_newer_one_is_not(tmp_path):
    tmp = _repo(tmp_path)
    page, image = tmp / "hid_fi" / "web_ui.h", tmp / "hid_fi" / "build" / "hid_fi.ino.bin"
    rule = tmp / "hid_fi" / "src" / "mini" / "link.h"
    os.utime(rule, (1000, 1000))
    os.utime(image, (1000, 1000)); os.utime(page, (2000, 2000))
    code, out = _run(tmp)
    assert code != 0 and "older than its source" in out and "web_ui.h" in out, out
    os.utime(image, (3000, 3000))
    os.utime(rule, (4000, 4000))
    code, out = _run(tmp)
    assert code != 0 and "older than its source" in out and "link.h" in out, "a file in a folder of hid_fi: " + out      # 2026-12-29
    os.utime(rule, (1000, 1000))
    code, out = _run(tmp)
    assert "older than its source" not in out, out      # stops later: this stand-in has no deps.json


@pytest.mark.skipif(os.name == "nt", reason="the release is made on a Mac or Linux")
def test_code_that_is_not_tested_enough_is_refused(tmp_path):
    """tools/release_ready.py says no (its rules: tests/unit/test_release_evidence.py), and nothing is made."""
    tmp = _repo(tmp_path, ready=1)
    code, out = _run(tmp)
    assert code != 0 and "asked" in out and not (tmp / "dist").exists(), out


@pytest.mark.skipif(os.name == "nt", reason="the release is made on a Mac or Linux")
def test_the_throwaway_repository_never_touches_the_one_a_hook_names(tmp_path, monkeypatch):
    outer, inner = tmp_path / "outer", tmp_path / "inner"
    outer.mkdir(); inner.mkdir()
    subprocess.run(["git", "init", "-q", str(outer)], check=True, env=_env())
    before = sorted((str(f), f.read_bytes()) for f in outer.rglob("*") if f.is_file())
    monkeypatch.setenv("GIT_DIR", str(outer / ".git"))
    _run(_repo(inner))
    assert sorted((str(f), f.read_bytes()) for f in outer.rglob("*") if f.is_file()) == before
    assert (inner / ".git").is_dir()


@pytest.mark.skipif(os.name == "nt", reason="the release is made on a Mac or Linux")
def test_a_build_with_somebodys_path_in_it_is_refused(tmp_path):
    tmp = _repo(tmp_path)
    image = tmp / "hid_fi" / "build" / "hid_fi.ino.bin"
    image.write_bytes(b"hid_fi_v9.9\0\xff//Users/" + b"somebody/Library/core.c\0")
    code, out = _run(tmp)
    assert code != 0 and "a path of the computer" in out, out

"""tools/make_release.sh refuses a build older than its source. 2026-12-23: the last build said v4.9, so the version
check passed, but it was made before a dashboard fix - the release would have shipped without it."""
import os
import shutil
import subprocess

import pytest

from support import paths

pytestmark = pytest.mark.static


def _repo(tmp):
    (tmp / "tools").mkdir()
    (tmp / "hid_fi" / "build").mkdir(parents=True)
    shutil.copy(paths.REPO / "tools" / "make_release.sh", tmp / "tools")
    (tmp / ".gitignore").write_text("hid_fi/build/\n", encoding="utf-8")
    (tmp / "hid_fi" / "web_ui.h").write_text("// page\n", encoding="utf-8")
    (tmp / "hid_fi" / "build" / "hid_fi.ino.bin").write_text("hid_fi_v9.9", encoding="utf-8")
    git = lambda *a: subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@t", *a], cwd=tmp, check=True,
                                    capture_output=True)
    git("init", "-q"); git("add", "-A"); git("commit", "-qm", "x"); git("tag", "v9.9")
    return tmp


def _run(tmp):
    r = subprocess.run(["bash", "tools/make_release.sh", "v9.9"], cwd=tmp, capture_output=True, text=True, timeout=60)
    return r.returncode, r.stdout + r.stderr


@pytest.mark.skipif(os.name == "nt", reason="the release is made on a Mac or Linux")
def test_a_build_older_than_its_source_is_refused_and_a_newer_one_is_not(tmp_path):
    tmp = _repo(tmp_path)
    page, image = tmp / "hid_fi" / "web_ui.h", tmp / "hid_fi" / "build" / "hid_fi.ino.bin"
    os.utime(image, (1000, 1000)); os.utime(page, (2000, 2000))
    code, out = _run(tmp)
    assert code != 0 and "older than its source" in out and "web_ui.h" in out, out
    os.utime(image, (3000, 3000))
    code, out = _run(tmp)
    assert "older than its source" not in out, out      # stops later: this stand-in has no deps.json

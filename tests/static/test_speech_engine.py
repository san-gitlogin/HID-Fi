"""The speech engine is an exact copy of TinyASR at one commit, and nothing but hidfi-stt knows it: so a newer one slides in (D-90)."""
import json
import re
import subprocess
import sys

import pytest

from support import paths

pytestmark = pytest.mark.static
ROOT = paths.REPO
sys.path.insert(0, str(ROOT / "tools"))
import speech  # noqa: E402


def test_the_engine_is_the_copy_that_speech_json_names():
    assert speech.fingerprint() == speech.pin()["source"], "companion/vendor/tinyasr was edited by hand: only tools/speech.py update changes it"


def test_one_changed_letter_is_found(tmp_path):
    (tmp_path / "src").mkdir()
    (tmp_path / "src/a.rs").write_bytes(b"fn a() {}\n")
    a = speech.fingerprint(tmp_path)
    (tmp_path / "src/a.rs").write_bytes(b"fn a() {}\r\n")
    b = speech.fingerprint(tmp_path)
    (tmp_path / "src/a.rs").rename(tmp_path / "src/b.rs")
    assert len({a, b, speech.fingerprint(tmp_path)}) == 3


def test_the_pin_is_whole():
    p = speech.pin()
    assert re.fullmatch("[0-9a-f]{40}", p["commit"]) and re.fullmatch("[0-9a-f]{40}", p["weights"])
    assert p["version"] == speech.version_of((speech.SOURCE / "src/lib.rs").read_text(encoding="utf-8"))
    assert set(p["models"]) == {"en.tzf", "vad.onnx"}
    for m in p["models"].values():
        assert re.fullmatch("[0-9a-f]{64}", m["sha256"]) and m["bytes"] > 1_000_000
    for m in p["models"].values():
        for url in speech.places(p, m):
            assert url.startswith("https://") and (p["commit"] in url or p["weights"] in url), "a place that can change"


def test_its_licence_lets_us_ship_it():
    t = (speech.SOURCE / "LICENSE").read_text(encoding="utf-8")
    assert "Apache License" in t and "Version 2.0" in t
    assert 'license = "Apache-2.0"' in (speech.SOURCE / "Cargo.toml").read_text(encoding="utf-8")


def test_it_needs_nothing_else():
    """No other crate comes in with it unseen, and it runs no code while it is built."""
    t = (speech.SOURCE / "Cargo.toml").read_text(encoding="utf-8")
    assert t.split("[dependencies]", 1)[1].split("[", 1)[0].strip() == "" and "build-dependencies" not in t
    assert not (speech.SOURCE / "build.rs").exists() and "proc-macro" not in t


def test_only_one_crate_knows_the_engine():
    files = subprocess.run(["git", "ls-files", "--", "companion/crates"], cwd=ROOT, capture_output=True, text=True, check=True).stdout.split()
    knows = {f.split("/")[2] for f in files if f.endswith((".rs", ".toml")) and "tinyasr" in re.sub(r"//.*", "", (ROOT / f).read_text(encoding="utf-8")).lower()}
    assert knows == {"hidfi-stt"}


def test_the_model_for_english_is_chosen_by_their_rule():
    m = lambda langs, name, v: {"languages": langs, "model": f"https://x/models/{name}.tzf.gz", "version": v}  # noqa: E731
    l = [m(["tinylid"], "lid", 10), m(["en", "ru"], "first", 10), m(["en"], "second", 10), m(["en"], "newer", 11), m(["de"], "other", 12)]
    assert speech.english(l, 10) == "first.tzf" and speech.english(l, 11) == "newer.tzf" and speech.english(l, 99) == "newer.tzf"


def test_nothing_of_the_old_engine_is_left():
    out = subprocess.run(["git", "grep", "-liE", "whisper|ggml", "--", "companion", "tools", ".github", ".gitignore", ".gitattributes"],
                         cwd=ROOT, capture_output=True, text=True).stdout.split()
    # They say what was there before, and clean it up
    assert set(out) <= {"companion/crates/hidfi-companion/src/voice.rs", "companion/vendor/tinyasr/src/lid/mod.rs", "companion/vendor/tinyasr/src/lid/ffi.rs"}, out

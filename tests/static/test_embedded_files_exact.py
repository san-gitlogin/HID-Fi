"""Every data file the Companion embeds with include_str!/include_bytes! must be
checked out byte-for-byte on Windows too (.gitattributes `-text`). A CRLF
conversion changed the vendored flasher stub's SHA-256 and failed every cable
update test on the Windows runner."""
import json, re, subprocess

import pytest

from support import paths

pytestmark = pytest.mark.static
ROOT = paths.TESTS.parent
EMBED = re.compile(r'include_(?:str|bytes)!\("([^"]+)"\)')
BINARY = {".png", ".bin", ".ico", ".icns", ".tzf", ".onnx"}


def _embedded(all_of_them=False):
    for rs in (ROOT / "companion" / "crates").rglob("*.rs"):
        if "target" in rs.parts:
            continue
        for m in EMBED.finditer(rs.read_text(encoding="utf-8")):
            p = (rs.parent / m.group(1)).resolve()
            if all_of_them or (p.suffix not in BINARY and p.suffix != ".rs"):
                yield p.relative_to(ROOT).as_posix()


def test_embedded_data_files_are_never_line_converted():
    files = sorted(set(_embedded()))
    assert files, "found no embedded files - the pattern is wrong"
    out = subprocess.run(["git", "check-attr", "text", "--", *files], cwd=ROOT,
                         capture_output=True, text=True, check=True).stdout
    loose = [ln.split(":")[0] for ln in out.splitlines() if not ln.endswith(": unset")]
    assert not loose, f"add these to .gitattributes as -text: {loose}"


def test_every_embedded_file_is_in_git():
    """2026-12-29: `*.bin` in .gitignore kept a speech model out of every commit. It lay in the working copy, so everything
    passed there, and a fresh copy did not build."""
    files = sorted(set(_embedded(all_of_them=True)))
    # The one exception: the speech model (38 MB for every new one). A build stops without exactly the file that speech.json names.
    fetched = {"companion/crates/hidfi-stt/models/" + n for n in json.loads((ROOT / "companion/speech.json").read_text(encoding="utf-8"))["models"]}
    assert fetched <= set(files), "speech.json names a model that is not in the app"
    files = [f for f in files if f not in fetched]
    known = set(subprocess.run(["git", "ls-files", "--", *files], cwd=ROOT, capture_output=True, text=True, check=True).stdout.splitlines())
    assert len(files) > 5, files
    assert not [f for f in files if f not in known]

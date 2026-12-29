"""The Mini's program builds with the pinned core, fits its place, and what is packed of it is what people may get."""
import re
import subprocess
import sys

import pytest

from support import paths

pytestmark = [pytest.mark.build, pytest.mark.xdist_group("mini-build")]
TOOL = paths.REPO / "mini" / "mini.py"
SLOT = 0x140000              # partition table of the C3 core with 4 MB (app0, app1)
MOST = 0.90                  # an update has to fit too, also the next one
sys.path.insert(0, str(paths.REPO / "tools"))


def mini(*a, out):
    import os
    env = {**os.environ, "HIDFI_MINI_BUILD": str(out)}
    return subprocess.run([sys.executable, str(TOOL), *a], capture_output=True, text=True, env=env, timeout=1800)


@pytest.fixture(scope="module")
def out():
    return paths.CACHE / "mini"


@pytest.fixture(scope="module")
def people(out):
    r = mini("build", out=out)
    assert r.returncode == 0, r.stdout[-3000:] + r.stderr[-3000:]
    return out / "program-build"


@pytest.fixture(scope="module")
def bench(out):
    r = mini("build", "--bench", out=out)
    assert r.returncode == 0, r.stdout[-3000:] + r.stderr[-3000:]
    return out / "program-build-bench"


def test_it_fits_its_place_and_an_update_does(people):
    n = (people / "firmware.ino.bin").stat().st_size
    assert n < MOST * SLOT, f"{n} of {SLOT} bytes"


def test_the_two_builds_are_told_apart(people, bench):
    a, b = (people / "firmware.ino.bin").read_bytes(), (bench / "firmware.ino.bin").read_bytes()
    assert b'"bench":true' not in a and b'"bench":true' in b


def test_nothing_of_the_computer_it_was_built_on_is_in_it(people):
    b = (people / "firmware.ino.bin").read_bytes()
    assert not re.search(rb"/(Users|home)/(?!runner|esp)[a-z]", b), "a path with somebody's name"


def test_packed_and_signed_it_passes_the_release_check_and_the_test_build_does_not(out, people, bench, tmp_path):
    pytest.importorskip("cryptography")
    import mini_check
    from cryptography.hazmat.primitives import serialization
    from cryptography.hazmat.primitives.asymmetric import ec
    key = ec.generate_private_key(ec.SECP256R1())
    pem = tmp_path / "k.pem"
    pem.write_bytes(key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))
    pub = key.public_key().public_bytes(serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint).hex()
    r = mini("pack", "--key", str(pem), "--to", str(tmp_path / "p"), out=out)
    assert r.returncode == 0, r.stderr
    assert mini_check.problems(tmp_path / "p", [pub]) == []
    r = mini("pack", "--bench", "--key", str(pem), "--to", str(tmp_path / "b"), out=out)
    assert r.returncode == 0, r.stderr
    assert "test build" in " ".join(mini_check.problems(tmp_path / "b", [pub]))
    assert mini("build", "--as", "9.9.9", out=out).returncode, "another version of the program for people is not made by a flag"

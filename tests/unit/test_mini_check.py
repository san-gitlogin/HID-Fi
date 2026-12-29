"""tools/mini_check.py: what may not reach people is found, each fault for itself. With a key made for the test."""
import hashlib
import struct
import sys

import pytest

from support import paths

pytestmark = pytest.mark.unit
sys.path.insert(0, str(paths.REPO / "tools"))
import mini_check as M  # noqa: E402

ec = pytest.importorskip("cryptography.hazmat.primitives.asymmetric.ec")


@pytest.fixture
def folder(tmp_path):
    from cryptography.hazmat.primitives import serialization
    key = ec.generate_private_key(ec.SECP256R1())
    app = b"x" * 9000 + b'{"hidfi_mini":"1.2.3"}' + bytes(500)
    for n in M.PARTS:
        (tmp_path / n).write_bytes(b"part")
    (tmp_path / "app.bin").write_bytes(app)
    (tmp_path / "version").write_text("1.2.3\n", encoding="utf-8")
    (tmp_path / "news").write_text("It hears better.", encoding="utf-8")
    sign(tmp_path, key, app, 0x010203)
    sign_model(tmp_path, key, bytes([2, 0, 0, 0]) + b"m" * 9000)
    pub = key.public_key().public_bytes(serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint).hex()
    return tmp_path, key, pub, app


def sign(d, key, app, number, chip=1):
    from cryptography.hazmat.primitives import hashes
    from cryptography.hazmat.primitives.asymmetric.utils import decode_dss_signature
    t = b"".join(hashlib.sha256(app[i:i + 4096]).digest()[:16] for i in range(0, len(app), 4096))
    s = b"HFU1" + struct.pack("<BBHII", chip, 1, 0, number, len(app)) + hashlib.sha256(t).digest()
    r, z = decode_dss_signature(key.sign(s, ec.ECDSA(hashes.SHA256())))
    (d / "sheet.bin").write_bytes(s + r.to_bytes(32, "big") + z.to_bytes(32, "big"))


def sign_model(d, key, model, said=None):
    from cryptography.hazmat.primitives import hashes
    from cryptography.hazmat.primitives.asymmetric.utils import decode_dss_signature
    h = bytes(32)
    for i in range(0, len(model), 4096):
        h = hashlib.sha256(h + model[i:i + 4096]).digest()
    s = b"HFM1" + struct.pack("<III", 0, 1, len(model)) + h
    r, z = decode_dss_signature(key.sign(s, ec.ECDSA(hashes.SHA256())))
    (d / "model.bin").write_bytes(said or model)
    (d / "model-sheet.bin").write_bytes(s + r.to_bytes(32, "big") + z.to_bytes(32, "big"))


def test_the_speech_model_is_checked_too(folder):
    d, key, pub, _ = folder
    said = lambda: " | ".join(M.problems(d, [pub]))  # noqa: E731
    sign_model(d, key, b"m" * 9000, said=b"m" * 8999 + b"x")
    assert said() == "the speech model is not the one that was signed"
    sign_model(d, ec.generate_private_key(ec.SECP256R1()), b"m" * 9000)
    assert said() == "the speech model is not signed with a release key"
    sign_model(d, key, b"m" * (M.MODEL_ROOM + 1))
    assert said() == "the speech model does not fit its place in the flash"
    (d / "model.bin").unlink()
    assert said() == "missing: model.bin"


def test_a_signed_program_is_fine(folder):
    d, _, pub, _ = folder
    assert M.problems(d, [pub]) == []


def test_each_fault_is_said(folder):
    d, key, pub, app = folder
    said = lambda: " | ".join(M.problems(d, [pub]))  # noqa: E731
    assert "not signed with a release key" in " | ".join(M.problems(d, ["04" + "6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296"
                                                                       "4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5"]))
    (d / "app.bin").write_bytes(app.replace(b"xxxx", b"xxxy", 1))
    assert "not the one that was signed" in said()
    bench = app + b'"bench":true'
    (d / "app.bin").write_bytes(bench)
    sign(d, key, bench, 0x010203)
    assert "test build" in said()
    (d / "sources").write_text("a1b2", encoding="utf-8")
    assert "other code" in " | ".join(M.problems(d, [pub], "c3d4")) and "other code" not in " | ".join(M.problems(d, [pub], "a1b2"))
    (d / "app.bin").write_bytes(app)
    sign(d, key, app, 0x010204)
    assert "another program" in said()
    sign(d, key, app, 0x010203, chip=2)
    assert "another chip" in said()
    sign(d, key, app, 0x010203)
    (d / "news").write_text(" ", encoding="utf-8")
    assert said() == "nobody is told what is new"
    (d / "news").write_text("x", encoding="utf-8")
    (d / "sheet.bin").unlink()
    (d / "model-sheet.bin").unlink()
    assert "only go over the cable" in said()


def test_the_release_script_asks():
    s = (paths.REPO / "tools" / "make_release.sh").read_text(encoding="utf-8")
    assert "tools/mini_check.py" in s and s.index("tools/mini_check.py") < s.index("python3 tools/ota_release.py release --version")

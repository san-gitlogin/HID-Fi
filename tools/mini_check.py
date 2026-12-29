#!/usr/bin/env python3
"""Is this the Mini's program that people may get?   python3 tools/mini_check.py companion/mini-program

HID-Fi Companion embeds that folder (or what HIDFI_MINI_DIR points to). Every reason why not is said; exit 1. Checked: all parts are there, it is not the test build,
version, sheet and program belong together, the sheet is signed with one of HID-Fi's release keys (tools/release_keys.json), and a
person is told what is new. The sheet: hid_fi/src/mini/update.h."""
import hashlib
import json
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PARTS = ("boot.bin", "table.bin", "choice.bin", "app.bin", "ear.bin", "version", "news", "sources", "LICENSE-esp-sr.txt", "sheet.bin", "model.bin", "model-sheet.bin")
SECTOR, ROOM, MODEL_ROOM = 4096, 0x140000, 0x2BF000


def signed_by(sheet: bytes, sig: bytes, keys) -> bool:
    from cryptography.exceptions import InvalidSignature
    from cryptography.hazmat.primitives import hashes
    from cryptography.hazmat.primitives.asymmetric import ec
    from cryptography.hazmat.primitives.asymmetric.utils import encode_dss_signature
    der = encode_dss_signature(int.from_bytes(sig[:32], "big"), int.from_bytes(sig[32:], "big"))
    for k in keys:
        try:
            ec.EllipticCurvePublicKey.from_encoded_point(ec.SECP256R1(), bytes.fromhex(k)).verify(der, sheet, ec.ECDSA(hashes.SHA256()))
            return True
        except InvalidSignature:
            pass
    return False


def problems(folder: Path, keys, sources=None) -> list:
    """`sources`: the fingerprint of the code there is now (mini/mini.py sources)."""
    gone = [n for n in PARTS if not (folder / n).is_file()]
    if gone:
        return [f"missing: {', '.join(gone)}" + (" (not signed: it would only go over the cable)" if set(gone) == {"sheet.bin", "model-sheet.bin"} else "")]
    app, version = (folder / "app.bin").read_bytes(), (folder / "version").read_text(encoding="utf-8").strip()
    out = []
    if not re.fullmatch(r"\d{1,3}\.\d{1,3}\.\d{1,3}", version):
        return [f"not a version: {version!r}"]
    if b'"bench":true' in app:
        out.append("it is the test build: it obeys whoever holds its cable")
    if f'"hidfi_mini":"{version}"'.encode() not in app:
        out.append(f"the program does not call itself {version}")
    if len(app) > ROOM:
        out.append("the program is larger than its place in the flash")
    if not (folder / "news").read_text(encoding="utf-8").strip():
        out.append("nobody is told what is new")
    if sources and (folder / "sources").read_text(encoding="utf-8").strip() != sources:
        out.append("it was made of other code than there is now: python3 mini/mini.py release --key ...")
    b = (folder / "sheet.bin").read_bytes()
    if len(b) != 112 or b[:4] != b"HFU1":
        return out + ["that is no sheet"]
    chip, line, _, number, size = struct.unpack("<BBHII", b[4:16])
    if (chip, line) != (1, 1):
        out.append("the sheet is for another chip")
    a, c, d = map(int, version.split("."))
    if number != a << 16 | c << 8 | d or size != len(app):
        out.append("the sheet is of another program")
    table = b"".join(hashlib.sha256(app[i:i + SECTOR]).digest()[:16] for i in range(0, len(app), SECTOR))
    if hashlib.sha256(table).digest() != b[16:48]:
        out.append("the program is not the one that was signed")
    if not signed_by(b[:48], b[48:], keys):
        out.append("not signed with a release key")
    return out + model_problems((folder / "model.bin").read_bytes(), (folder / "model-sheet.bin").read_bytes(), keys)


def model_problems(model: bytes, b: bytes, keys) -> list:
    """The speech model for the HID-Fi's own ear (hid_fi/src/mini/stock.h)."""
    if len(b) != 112 or b[:4] != b"HFM1":
        return ["the speech model's sheet is no sheet"]
    out, h = [], bytes(32)
    for i in range(0, len(model), SECTOR):
        h = hashlib.sha256(h + model[i:i + SECTOR]).digest()
    _, number, size = struct.unpack("<III", b[4:16])
    if not number or size != len(model) or h != b[16:48]:
        out.append("the speech model is not the one that was signed")
    if not SECTOR < len(model) <= MODEL_ROOM:
        out.append("the speech model does not fit its place in the flash")
    if not signed_by(b[:48], b[48:], keys):
        out.append("the speech model is not signed with a release key")
    return out


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    keys = [k["public_key"] for k in json.loads((ROOT / "tools" / "release_keys.json").read_text(encoding="utf-8"))["keys"]]
    sys.path.insert(0, str(ROOT / "mini"))
    import mini
    bad = problems(Path(sys.argv[1]), keys, mini.sources())
    print("the Mini's program: " + ("fine" if not bad else "NOT FOR PEOPLE\n  " + "\n  ".join(bad)))
    sys.exit(bool(bad))

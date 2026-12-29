#!/usr/bin/env python3
"""The Mini's program: get its ear, build it, put it on a board, pack it for HID-Fi Companion.

    python3 mini/mini.py ear                      fetch Espressif's wake-word engine for the C3 (once; it is not ours and not in this repo)
    python3 mini/mini.py build                    the program for people
    python3 mini/mini.py build --bench            for the automatic tests: obeys whoever holds its cable, believes the tests' key
    python3 mini/mini.py flash <port> [--bench]   onto one ESP32-C3. The port has to be named: nothing is ever chosen for you
    python3 mini/mini.py pack [--key key.pem]     what HIDFI_MINI_DIR points to when the Companion is built; signed only with a key
    python3 mini/mini.py release --key key.pem    build it and pack it into companion/mini-program, which every Companion carries (RELEASING.md)

Only for tests, with --bench: --as 0.2.0 (the same source as another version), --bad 1|2|3 (one that must not stay, firmware.ino).
Everything goes to HIDFI_MINI_BUILD, or mini/.build. The rules are hid_fi/src/mini, shared with the board and the Companion."""
import argparse
import glob
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
import urllib.request
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
RULES = HERE.parent / "hid_fi" / "src" / "mini"
SKETCH = HERE / "firmware"
OUT = Path(os.environ.get("HIDFI_MINI_BUILD") or HERE / ".build")
FQBN = "esp32:esp32:esp32c3:CDCOnBoot=cdc,FlashSize=4M"
# Pinned: another engine is another ear, and was not measured.
ESP_SR = ("https://github.com/espressif/esp-sr.git", "5233ce7")
DL_FFT = "https://components-file.espressif.com/components/espressif/dl_fft/0.8.1/espressif__dl_fft-v0.8.1.zip"
MODELS = ("wn9s_hiesp",)              # the one word it knows; nothing else goes to people
NOBODY = f"-ffile-prefix-map={Path.home()}=~"          # the core writes its own path into the program, and with it whose computer it was
# The HID-Fi's own ear: these two models of the speech library that comes with the board's Arduino core, as version HEARS. Another
# model needs a higher number, or no HID-Fi takes it.
HEARS, HEARS_MODELS = 1, ("mn7_en", "fst")
EAR_AT, SECTOR, STACK = 0x290000, 4096, 3000


def stop(why):
    sys.exit(f"mini.py: {why}")


def call(*a, **k):
    subprocess.run([str(x) for x in a], check=True, **k)


def ear(_=None):
    """The library as Arduino wants it, and the models in one file."""
    lib, models = OUT / "ear" / "lib" / "EspSrC3", OUT / "ear" / "models.bin"
    made = OUT / "ear" / "made-of"
    what = " ".join((ESP_SR[1], DL_FFT, *MODELS))
    if models.is_file() and (lib / "library.properties").is_file() and made.is_file() and made.read_text(encoding="utf-8") == what:
        return lib, models
    sr, fft = OUT / "ear" / "esp-sr", OUT / "ear" / "dl_fft"
    (OUT / "ear").mkdir(parents=True, exist_ok=True)
    if not sr.is_dir():
        call("git", "clone", "-q", "--filter=blob:none", "--sparse", "--no-checkout", ESP_SR[0], sr, env={**os.environ, "GIT_LFS_SKIP_SMUDGE": "1"})
        call("git", "-C", sr, "sparse-checkout", "set", "lib/esp32c3", "include/esp32c3", "src", *(f"model/wakenet_model/{m}" for m in MODELS))
        call("git", "-C", sr, "checkout", "-q", ESP_SR[1], env={**os.environ, "GIT_LFS_SKIP_SMUDGE": "1"})
    if not fft.is_dir():
        z = OUT / "ear" / "dl_fft.zip"
        urllib.request.urlretrieve(DL_FFT, z)
        zipfile.ZipFile(z).extractall(fft)
    shutil.rmtree(lib, ignore_errors=True)
    src = lib / "src"
    (src / "esp32c3").mkdir(parents=True)
    names = ("wakenet", "dl_lib", "c_speech_features", "hufzip", "esp_audio_processor")
    for n in names:
        shutil.copy(sr / "lib" / "esp32c3" / f"lib{n}.a", src / "esp32c3")
    for pattern in ("include/esp32c3/*.h", "src/include/*.h"):
        for f in sr.glob(pattern):
            shutil.copy(f, src)
    for n in ("model_path.c", "esp_sr_debug.c"):
        shutil.copy(sr / "src" / n, src)
    (src / "esp_wn_models.c").write_text("#define ESP_SR_WN_LINK_WN9S 1\n" + (sr / "src" / "esp_wn_models.c").read_text(encoding="utf-8"), encoding="utf-8")
    for pattern in ("*.h", "*.c", "base/*.h", "base/*.c", "base/isa/*.h"):
        for f in fft.glob(pattern):
            t = re.sub(r'"(\.\./)?(base/)?(isa/)?(dl_[a-z0-9_]+\.h)"', r'"\4"', f.read_text(encoding="utf-8"))      # all in one folder now
            (src / f.name).write_text(t, encoding="utf-8")
    (lib / "library.properties").write_text(
        "name=EspSrC3\nversion=3.0.0\nauthor=Espressif\nmaintainer=HID-Fi\nsentence=WakeNet9s for the C3\nparagraph=\ncategory=Other\n"
        "url=https://github.com/espressif/esp-sr\narchitectures=esp32\nprecompiled=true\nldflags=" + " ".join(f"-l{n}" for n in names) + "\n", encoding="utf-8")
    all_ = {m: {f.name: f.read_bytes() for f in sorted((sr / "model" / "wakenet_model" / m).iterdir())} for m in MODELS}
    models.write_bytes(packed(all_))
    made.write_text(what, encoding="utf-8")
    return lib, models


def packed(all_):
    """Espressif's pack_model.py: count; for each model its name, how many files, for each file name, start, length; then the data."""
    at, head, data = 4 + sum(36 + 40 * len(fs) for fs in all_.values()), struct.pack("<I", len(all_)), b""
    for m, fs in all_.items():
        head += m.encode().ljust(32, b"\0") + struct.pack("<I", len(fs))
        for n, b in fs.items():
            head += n.encode().ljust(32, b"\0") + struct.pack("<II", at + len(data), len(b))
            data += b
    return head + data


def hears():
    """The speech model for the HID-Fi itself, out of the installed Arduino core."""
    found = sorted(Path(esptool()).parents[2].glob("esp32s3-libs/*/esp_sr/srmodels.bin"))
    if not found:
        stop("the Arduino core has no speech models for the ESP32-S3")
    b, all_, at = found[-1].read_bytes(), {}, 4
    for _ in range(struct.unpack_from("<I", b)[0]):
        m, k = b[at:at + 32].split(b"\0")[0].decode(), struct.unpack_from("<I", b, at + 32)[0]
        at += 36
        all_[m] = {}
        for _ in range(k):
            start, n = struct.unpack_from("<II", b, at + 32)
            all_[m][b[at:at + 32].split(b"\0")[0].decode()] = b[start:start + n]
            at += 40
    return packed({m: all_[m] for m in HEARS_MODELS})


def chained(b):
    """stock.h Sum: every sector is hashed together with the sum so far."""
    h = bytes(32)
    for i in range(0, len(b), SECTOR):
        h = hashlib.sha256(h + b[i:i + SECTOR]).digest()
    return h


def sources():
    """The fingerprint of everything the program is made of: a packed one that is older than the code is noticed (tools/mini_check.py)."""
    h = hashlib.sha256(" ".join((FQBN, ESP_SR[1], DL_FFT, *MODELS)).encode())
    for f in sorted([*RULES.glob("*.h"), *(f for f in SKETCH.iterdir() if f.suffix in (".ino", ".h", ".cpp", ".c"))]):
        h.update(f.name.encode() + b"\0" + f.read_bytes().replace(b"\r\n", b"\n"))
    return h.hexdigest()


def version(a):
    if a.as_:
        return a.as_
    src = (SKETCH / "firmware.ino").read_text(encoding="utf-8")
    return ".".join(re.search(rf"#define MINI_{q} (\d+)", src)[1] for q in "ABC")


def place(a):
    return OUT / ("program-build" + ("-bench" if a.bench else "") + (f"-{a.as_}" if a.as_ else ""))


def build(a):
    if (a.as_ or a.bad) and not a.bench:
        stop("--as and --bad are only for the test build")
    lib, _ = ear()
    flags = [f"-I{RULES}", f"-I{SKETCH}", f"-Werror=frame-larger-than={STACK}"]
    if a.bench:
        flags += ["-DMINI_BENCH", "-DHM_BENCH_KEY"]
    if a.as_:
        flags += [f"-DMINI_{q}={n}" for q, n in zip("ABC", a.as_.split("."))]
    if a.bad:
        flags += [f"-DMINI_BAD={a.bad}"]
    if os.environ.get("HM_TRIAL_MS") and a.bench:
        flags += [f"-DHM_TRIAL_MS={os.environ['HM_TRIAL_MS']}"]
    out = place(a)
    out.mkdir(parents=True, exist_ok=True)
    (out / "firmware.ino.merged.bin").unlink(missing_ok=True)
    r = subprocess.run(["arduino-cli", "compile", "--fqbn", FQBN, "--build-property", "compiler.cpp.extra_flags=" + " ".join(flags + [NOBODY]),
                        "--build-property", f"compiler.c.extra_flags={NOBODY}",
                        "--build-path", str(out), "--library", str(lib), str(SKETCH)], capture_output=True, text=True)
    text = r.stdout + r.stderr
    print("\n".join(ln for ln in text.splitlines() if re.search(r"error|undefined|Sketch uses|Global variables|fatal", ln)))
    if r.returncode or not (out / "firmware.ino.merged.bin").is_file():
        stop("not built")
    return out


def esptool():
    for root in ("~/Library/Arduino15", "~/.arduino15", "~/AppData/Local/Arduino15"):
        found = sorted(glob.glob(os.path.expanduser(f"{root}/packages/esp32/tools/esptool_py/*/esptool*")))
        if found:
            return found[-1]
    stop("esptool is missing: arduino-cli core install esp32:esp32")


def flash(a):
    image, (_, models) = place(a) / "firmware.ino.merged.bin", ear()
    if not image.is_file():
        stop("build it first: python3 mini/mini.py build" + (" --bench" if a.bench else ""))
    # --chip: esptool refuses any other chip, a HID-Fi (S3) too
    # Two calls: the image is as large as the whole flash, and esptool refuses two pieces that overlap in one
    for at, what, after in (("0x0", image, "no-reset"), (hex(EAR_AT), models, "hard-reset")):
        call(esptool(), "--chip", "esp32c3", "--port", a.port, "--baud", "921600", "--after", after, "write-flash", at, what)


def pack(a):
    out, v, built = Path(a.to or OUT / ("program" + ("-bench" if a.bench else "") + (f"-{a.as_}" if a.as_ else ""))), version(a), place(a)
    read = lambda n: (built / n).read_bytes()  # noqa: E731
    app = read("firmware.ino.bin")
    if (b'"bench":true' in app) != a.bench:
        stop("that is the test build" if not a.bench else "that is not the test build")
    if f'"hidfi_mini":"{v}"'.encode() not in app:
        stop(f"the program there is not version {v}: build it")
    news = next((ln[len(v):].strip() for ln in (SKETCH / "NEWS").read_text(encoding="utf-8").splitlines() if ln.startswith(v + " ")), "")
    if not news and not a.bench:
        stop(f"NEWS has no line for {v}: what is new in it, for a person?")
    out.mkdir(parents=True, exist_ok=True)
    core = sorted(Path(esptool()).parents[3].glob("hardware/esp32/*/tools/partitions/boot_app0.bin"))[-1]
    for n, b in {"boot.bin": read("firmware.ino.bootloader.bin"), "table.bin": read("firmware.ino.partitions.bin"), "choice.bin": core.read_bytes(),
                 "app.bin": app, "ear.bin": ear()[1].read_bytes(), "version": v.encode(), "news": news.encode(),
                 "sources": sources().encode(), "LICENSE-esp-sr.txt": (OUT / "ear" / "esp-sr" / "LICENSE").read_bytes()}.items():
        (out / n).write_bytes(b)
    model = hears()
    (out / "model.bin").write_bytes(model)
    model_sheet = b"HFM1" + struct.pack("<III", 0, HEARS, len(model)) + chained(model)
    x, y, z = map(int, v.split("."))
    table = b"".join(hashlib.sha256(app[i:i + SECTOR]).digest()[:16] for i in range(0, len(app), SECTOR))
    sheet = b"HFU1" + struct.pack("<BBHII", 1, 1, 0, x << 16 | y << 8 | z, len(app)) + hashlib.sha256(table).digest()
    (out / "sheet.bin").unlink(missing_ok=True)
    (out / "model-sheet.bin").unlink(missing_ok=True)
    if a.key:
        from cryptography.hazmat.primitives import hashes, serialization
        from cryptography.hazmat.primitives.asymmetric import ec
        from cryptography.hazmat.primitives.asymmetric.utils import decode_dss_signature
        key = serialization.load_pem_private_key(Path(a.key).read_bytes(), None)
        for name, what in (("sheet.bin", sheet), ("model-sheet.bin", model_sheet)):
            r, s = decode_dss_signature(key.sign(what, ec.ECDSA(hashes.SHA256())))
            (out / name).write_bytes(what + r.to_bytes(32, "big") + s.to_bytes(32, "big"))
    print(f"Mini {v}{' (test build)' if a.bench else ''}, {len(app)} bytes, {'signed' if a.key else 'not signed: only over the cable'}, in {out}")
    return out


def release(a):
    a.bench = a.as_ = a.bad = None
    a.bench, a.to = False, HERE.parent / "companion" / "mini-program"
    shutil.rmtree(place(a), ignore_errors=True)
    build(a)
    pack(a)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="what", required=True)
    for name, do in (("ear", ear), ("build", build), ("flash", flash), ("pack", pack), ("release", release)):
        p = sub.add_parser(name)
        p.set_defaults(do=do)
        if name == "flash":
            p.add_argument("port")
        if name == "release":
            p.add_argument("--key", required=True)
        if name not in ("ear", "release"):
            p.add_argument("--bench", action="store_true")
            p.add_argument("--as", dest="as_", metavar="0.2.0")
        if name == "build":
            p.add_argument("--bad", type=int, choices=(1, 2, 3))
        if name == "pack":
            p.add_argument("--key")
            p.add_argument("--to")
    a = ap.parse_args()
    a.do(a)


if __name__ == "__main__":
    main()

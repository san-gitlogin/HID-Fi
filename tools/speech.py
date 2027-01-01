#!/usr/bin/env python3
"""The speech engine of HID-Fi Companion (TinyASR), its model, and how a newer one comes in (docs/SPEECH.md, D-90).

    python3 tools/speech.py fetch              the model files of companion/speech.json, checked (a build needs them once)
    python3 tools/speech.py check              is everything here exactly what companion/speech.json names?
    python3 tools/speech.py news               is there a newer engine or model? (exit 3: yes)
    python3 tools/speech.py update [commit]    take the newest (or this) engine and its English model; then run `compare`
    python3 tools/speech.py compare [git ref]  the same recordings to the engine of that ref (default HEAD) and to the one here

The engine's source is an exact copy (companion/vendor/tinyasr), never edited by hand: `check` compares it with its fingerprint. Only
companion/crates/hidfi-stt knows the engine; everything else calls that crate.
"""
import gzip
import hashlib
import json
import os
import shutil
import sys
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PIN = ROOT / "companion" / "speech.json"
SOURCE = ROOT / "companion" / "vendor" / "tinyasr"
MODELS = ROOT / "companion" / "crates" / "hidfi-stt" / "models"
REPO, WEIGHTS = "dkaraush/tinyasr", "TelegramMessenger/TinyASR"
# What is taken of the engine: what it is built from, and its licence. No models, web pages or C headers.
TAKEN = ("src/", "Cargo.toml", "LICENSE")
LANGUAGE = "en"


def get(url):
    r = urllib.request.Request(url, headers={"User-Agent": "hidfi-speech"})
    with urllib.request.urlopen(r, timeout=120) as f:
        return f.read()


def sha(b):
    return hashlib.sha256(b).hexdigest()


def pin():
    return json.loads(PIN.read_text(encoding="utf-8"))


def write_pin(p):
    PIN.write_text(json.dumps(p, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")


def fingerprint(folder=SOURCE):
    """One number for every file of the engine and its name."""
    h = hashlib.sha256()
    for f in sorted((f for f in folder.rglob("*") if f.is_file()), key=lambda f: f.relative_to(folder).as_posix()):
        h.update(f"{f.relative_to(folder).as_posix()}\0{sha(f.read_bytes())}\n".encode())
    return h.hexdigest()


def places(p, m):
    """Where a model file is: two places that do not depend on each other, both at a fixed version."""
    return (f"https://huggingface.co/{WEIGHTS}/resolve/{p['weights']}/models/{m['from']}.gz",
            f"https://raw.githubusercontent.com/{REPO}/{p['commit']}/models/{m['from']}.gz")


def fetch(p=None, say=print):
    p = p or pin()
    MODELS.mkdir(parents=True, exist_ok=True)
    for name, m in p["models"].items():
        f = MODELS / name
        if f.is_file() and sha(f.read_bytes()) == m["sha256"]:
            continue
        why = []
        for url in places(p, m):
            try:
                b = gzip.decompress(get(url))
            except OSError as e:
                why.append(f"{url}: {e}")
                continue
            if sha(b) == m["sha256"]:
                tmp = f.with_suffix(f".{os.getpid()}.part")
                tmp.write_bytes(b)
                tmp.replace(f)
                say(f"{name}: here, {len(b)} bytes, checked")
                break
            why.append(f"{url}: not the file that companion/speech.json names")
        else:
            raise SystemExit(f"{name} could not be fetched:\n  " + "\n  ".join(why))


def check():
    p, bad = pin(), []
    if fingerprint() != p["source"]:
        bad.append("companion/vendor/tinyasr is not the copy that companion/speech.json names (it is never edited by hand)")
    for name, m in p["models"].items():
        f = MODELS / name
        if not f.is_file():
            bad.append(f"{name} is missing: python3 tools/speech.py fetch")
        elif sha(f.read_bytes()) != m["sha256"]:
            bad.append(f"{name} is not the file that companion/speech.json names")
    return bad


def version_of(source):
    """The number the engine gives itself; a model says from which one on it can be read."""
    t = source.split("pub fn version() -> u32 {", 1)[1]
    return int(t.split("}", 1)[0].strip())


def english(models, version):
    """The model for English by TinyASR's own rule (INTEGRATION.md): the highest version this engine reads, the first of equals."""
    best = None
    for e in models:
        if LANGUAGE in e["languages"] and e["version"] <= version and (best is None or e["version"] > best["version"]):
            best = e
    return best["model"].rsplit("/", 1)[1].removesuffix(".gz")


def newest(commit=None):
    c = json.loads(get(f"https://api.github.com/repos/{REPO}/commits/{commit or 'main'}"))
    w = json.loads(get(f"https://huggingface.co/api/models/{WEIGHTS}"))["sha"]
    return c["sha"], c["commit"]["committer"]["date"][:10], w


def news():
    p = pin()
    c, day, w = newest()
    if c != p["commit"]:
        d = json.loads(get(f"https://api.github.com/repos/{REPO}/compare/{p['commit']}...{c}"))
        mine = [x["commit"]["message"].splitlines()[0] for x in d["commits"]]
        print(f"TinyASR has {d['total_commits']} newer changes (here: {p['commit'][:7]} of {p['day']}, newest {c[:7]} of {day}):")
        print("\n".join("  - " + m[:150] for m in mine[-40:]))
    version = version_of(get(f"https://raw.githubusercontent.com/{REPO}/{c}/src/lib.rs").decode())
    name = english(json.loads(get(f"https://huggingface.co/{WEIGHTS}/resolve/{w}/models.json")), version)
    got = {}
    for here, m in p["models"].items():
        theirs = name if here == "en.tzf" else m["from"]
        got[here] = sha(gzip.decompress(get(f"https://huggingface.co/{WEIGHTS}/resolve/{w}/models/{theirs}.gz"))) != m["sha256"]
        if got[here]:
            print(f"There is a new model: {theirs} for {here}")
    if c == p["commit"] and not any(got.values()):
        print("This is the newest TinyASR, and its newest models.")
        return 0
    print("To try it: python3 tools/speech.py update && python3 tools/speech.py compare")
    return 3


def update(commit=None):
    c, day, w = newest(commit)
    new = SOURCE.with_name("tinyasr.new")
    shutil.rmtree(new, ignore_errors=True)
    # Only the code: the whole archive has 1.3 GB of models in it.
    tree = json.loads(get(f"https://api.github.com/repos/{REPO}/git/trees/{c}?recursive=1"))
    assert not tree["truncated"], "the list of its files is not whole"
    for e in tree["tree"]:
        if e["type"] != "blob" or not e["path"].startswith(TAKEN):
            continue
        b = get(f"https://raw.githubusercontent.com/{REPO}/{c}/{e['path']}")
        if hashlib.sha1(f"blob {len(b)}\0".encode() + b).hexdigest() != e["sha"]:
            raise SystemExit(f"{e['path']} did not arrive whole")
        f = new / e["path"]
        f.parent.mkdir(parents=True, exist_ok=True)
        f.write_bytes(b)
    licence = (new / "LICENSE").read_text(encoding="utf-8")
    if "Apache License" not in licence or "Version 2.0" not in licence:
        raise SystemExit("its licence is another one now: read it before anything is taken")
    version = version_of((new / "src/lib.rs").read_text(encoding="utf-8"))
    name = english(json.loads(get(f"https://huggingface.co/{WEIGHTS}/resolve/{w}/models.json")), version)
    p = {"engine": "TinyASR", "from": f"https://github.com/{REPO}", "commit": c, "day": day, "version": version, "source": fingerprint(new),
         "weights": w, "models": {}}
    for here, theirs in (("en.tzf", name), ("vad.onnx", "silero_vad.onnx")):
        b = gzip.decompress(get(f"https://huggingface.co/{WEIGHTS}/resolve/{w}/models/{theirs}.gz"))
        p["models"][here] = {"from": theirs, "sha256": sha(b), "bytes": len(b)}
        MODELS.mkdir(parents=True, exist_ok=True)
        (MODELS / here).write_bytes(b)
    shutil.rmtree(SOURCE, ignore_errors=True)
    new.rename(SOURCE)
    write_pin(p)
    print(f"Taken: TinyASR {c[:7]} of {day}, version {version}, English model {name}. Now: python3 tools/speech.py compare")


def compare(ref="HEAD"):
    """The engine of `ref` and the one here, on the same recordings. Exit 1: the new one is worse."""
    sys.path.insert(0, str(ROOT / "tests"))
    from support import hearing
    return hearing.compare(ref)


if __name__ == "__main__":
    what = sys.argv[1] if len(sys.argv) > 1 else ""
    if what == "fetch":
        fetch()
    elif what == "check":
        b = check()
        print("\n".join(b) or "the engine and its models are exactly the ones of companion/speech.json")
        sys.exit(1 if b else 0)
    elif what == "news":
        sys.exit(news())
    elif what == "update":
        update(*sys.argv[2:3])
    elif what == "compare":
        sys.exit(compare(*sys.argv[2:3]))
    else:
        sys.exit(__doc__)

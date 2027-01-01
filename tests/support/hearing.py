"""How well HID-Fi Companion hears: the same recordings for every engine, and one way to count (docs/SPEECH.md).

The recordings are this computer's own voices, made on the spot, silently. `people` adds sentences of real people from a public research
set (SLURP: requests to a home assistant, many speakers, many accents; CC BY-NC 4.0). They are fetched for the measurement, lie in a
temporary folder for its length, and are deleted: nobody's voice is kept, here or in git.
"""
import concurrent.futures
import difflib
import json
import os
import random
import re
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.request
import wave
from pathlib import Path

from support import paths, spoken

RATE = 16000
VOICES = ["Samantha", "Daniel", "Karen", "Moira", "Tessa", "Rishi"]         # four accents and more; the robots of the 1980s are left out
COMPUTER = ["show me my IP address", "how much space is left on my disk", "is the internet working", "what wifi am I on", "lock the computer",
            "empty the trash", "take a screenshot", "what is using the most memory", "show my public IP", "open Safari", "turn the volume down",
            "put the computer to sleep", "which DNS servers am I using", "what is my battery level", "restart the computer", "check for updates",
            "who is using port 8080", "show the disk usage of my downloads folder", "mute the sound", "open Terminal",
            "how hot is the computer running", "close all the windows", "make the screen brighter", "connect my bluetooth headphones",
            "what apps are running right now", "how fast is my network", "show the files in my documents folder", "what time is it",
            "when did the computer last restart", "find large files on my computer", "switch to dark mode", "show me the clipboard"]
MINI = ["open Chrome", "open the calculator", "play some music", "what is the weather tomorrow", "take a screenshot", "open my downloads folder",
        "set a timer for ten minutes", "how much space is left on this computer", "how much space is left on my disk", "turn the volume down",
        "search the web for a pasta recipe", "turn on the light", "turn off the bedroom fan", "turn everything off", "stop", "yes",
        "set the kitchen light to fifty percent", "turn on the kitchen light and turn off the fan", "close the curtains in the living room",
        "the second one", "dim the desk lamp to twenty one percent"]
CALLS = ["Hi, E S P.", "Hi E S P,", "Hey E S P,"]
NO_CALL = ["I had a nice cup of tea this morning.", "He said the ship leaves at eight.", "Hi Jessie, how are you today?", "Hey, is he here yet?",
           "A crisp apple and some cheese, please.", "He is keeping the light on at night.", "I asked him to turn off the light.",
           "The hi-fi speaker is on the shelf.", "Is he sleeping? Then turn it down.", "Hi espresso, please.", "High speed is fine.",
           "Hi Lizzie, turn off the light.", "Hey, especially the blue one.", "He expects a letter.", "My USB port is broken.", "Hi, he is paid."]
NAMES = ["kitchen light", "bedroom fan", "desk lamp", "living room curtains", "kitchen", "bedroom", "living room", "turn on", "turn off",
         "turn everything off", "set the", "set a timer", "open the", "close the", "downloads folder", "Chrome", "Safari", "Spotify", "calculator",
         "screenshot"]


# ------------------------------------------------------------ recordings --

def _voice(folder, key, voice, pace, text):
    import numpy as np
    f = folder / f"say-{key}.wav"
    spoken.say("-v", voice, "-r", pace, "--file-format=WAVE", f"--data-format=LEI16@{RATE}", "-o", f, text)
    b = f.read_bytes()
    f.unlink()
    b = b[b.index(b"data") + 8:]
    x = np.frombuffer(b[:len(b) // 2 * 2], np.int16).astype(float)
    loud = np.nonzero(np.abs(x) > .02 * np.abs(x).max())[0]
    return x[loud[0]:loud[-1] + 1]


def _write(f, x):
    import numpy as np
    with wave.open(str(f), "wb") as w:
        w.setparams((1, 2, RATE, 0, "NONE", ""))
        w.writeframes(np.clip(x, -32000, 32000).astype("<i2").tobytes())


def recordings(folder, kinds=("page", "pair", "mini", "none"), seed=7, every=1):
    """-> [{file, kind, text, ...}]. page: said to the phone. pair: two requests in one recording, with a pause between them.
    mini: after the call, with the hum of a room. none: no call. `every`: only each n-th of them."""
    import numpy as np
    pick, cases = random.Random(seed), []
    for v in VOICES:
        cases += [("page", v, 175, "", (t,), 0) for t in COMPUTER]
        cases += [("pair", v, 175, "", tuple(pick.sample(COMPUTER, 2)), pick.choice([.3, .5, .75, 1, 1.5, 2.5])) for _ in range(32)]
        for t in MINI:
            cases += [("mini", v, pick.choice(p), pick.choice(CALLS), (t,), db) for p, db in (([120, 140], 20), ([170, 185], 20), ([205, 225], 12))]
        cases += [("none", v, 170, "", (t,), 20) for t in NO_CALL]
    cases = [c for c in cases if c[0] in kinds][::every]

    def make(i):
        kind, v, pace, call, said, much = cases[i]
        rng = np.random.default_rng(i)
        parts = [_voice(folder, f"{i}-{n}", v, pace, t) for n, t in enumerate([*filter(None, [call]), *said])]
        q = np.zeros
        if kind in ("page", "pair"):
            x = np.concatenate([q(RATE // 4), parts[0], *sum(([q(int(RATE * much)), p] for p in parts[1:]), []), q(RATE // 4)])
            x, at = x * 9000 / np.abs(x).max() + rng.normal(0, 30, len(x)), 0
        else:
            at = .5 + (len(parts[0]) / RATE if call else .75)
            x = np.concatenate([parts[0], q(RATE // 5), *parts[1:]])
            x = np.concatenate([q(RATE // 2), x * 3000 / np.sqrt(np.mean(x ** 2)), q(RATE * 3 // 4)])
            x += rng.normal(0, 3000 / 10 ** (much / 20), len(x))
        f = folder / f"{kind}-{i:04d}@{at:.2f}.wav"
        _write(f, x)
        return {"file": str(f), "kind": kind, "voice": v, "pace": pace, "text": " ".join(said)}
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        return list(pool.map(make, range(len(cases))))


def people(folder, n=600):
    """Requests of real people (SLURP's test part, spread over all of it). Needs the network and ffmpeg."""
    base = "https://datasets-server.huggingface.co/rows?dataset=qmeeus/slurp&config=default&split=test"

    def get(url):
        for i in range(5):
            try:
                with urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "hidfi-speech"}), timeout=60) as f:
                    return f.read()
            except OSError:
                if i == 4:
                    raise
                time.sleep(3 * (i + 1))
    total = json.loads(get(f"{base}&offset=0&length=1"))["num_rows_total"]
    rows = []
    for k in range(n // 50):
        rows += json.loads(get(f"{base}&offset={k * (total // (n // 50))}&length=50"))["rows"]

    def one(i):
        r, f = rows[i]["row"], folder / f"people-{i:04d}@0.00.wav"
        raw = f.with_suffix(".raw")
        raw.write_bytes(get(r["audio"][0]["src"]))
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", str(raw), "-ar", str(RATE), "-ac", "1", "-c:a", "pcm_s16le", "-bitexact", str(f)], check=True)
        raw.unlink()
        return {"file": str(f), "kind": "people", "voice": "", "pace": 0, "text": r["sentence"]}
    with concurrent.futures.ThreadPoolExecutor(6) as pool:
        return list(pool.map(one, range(len(rows))))


# --------------------------------------------------------------- counting --

ONES = dict(zip("zero one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen seventeen eighteen nineteen".split(), range(20)))
TENS = dict(zip("twenty thirty forty fifty sixty seventy eighty ninety".split(), range(20, 100, 10)))
NTH = {"first": "1", "second": "2", "third": "3", "fourth": "4", "fifth": "5", "sixth": "6", "seventh": "7", "eighth": "8", "ninth": "9", "tenth": "10"}


def plain(t):
    """The words, without what is only another way of writing: 50% is fifty percent, disc is disk."""
    t = t.lower().replace("’", "'").replace("o'clock", "").replace("wi-fi", "wifi").replace("e-mail", "email").replace("%", " percent").replace("disc", "disk")
    t = re.sub(r"\b([api])\.? ?([mp])\b\.?", r"\1\2", t)
    t = re.sub(r"(\d)([ap]m)\b", r"\1 \2", t)
    t = re.sub(r"(\d),(\d{3})\b", r"\1\2", t)
    t = re.sub(r"(\d):(\d\d)", r"\1 \2", re.sub(r"(\d+)(st|nd|rd|th)\b", r"\1", t)).replace(" 00", "")
    w, out, i = re.sub(r"[^a-z0-9 ]", " ", t.replace("'", "")).split(), [], 0
    while i < len(w):
        if w[i] in TENS and i + 1 < len(w) and 0 < ONES.get(w[i + 1], 0) < 10:
            out.append(str(TENS[w[i]] + ONES[w[i + 1]]))
            i += 1
        else:
            out.append(str(TENS.get(w[i], ONES.get(w[i], NTH.get(w[i], w[i])))))
        i += 1
    return out


def wrong(said, heard):
    """How many words are wrong, missing or too many."""
    d = list(range(len(heard) + 1))
    for i, x in enumerate(said, 1):
        p, d[0] = d[0], i
        for j, y in enumerate(heard, 1):
            p, d[j] = d[j], min(d[j] + 1, d[j - 1] + 1, p + (x != y))
    return d[-1]


def gone(said, heard):
    """Words that were said and of which there is no trace."""
    return sum(b - a for tag, a, b, _, _ in difflib.SequenceMatcher(None, said, heard, False).get_opcodes() if tag == "delete")


def count(rows):
    """rows: the recordings with what was heard (`heard`, `call`, `ms`) -> numbers for each kind"""
    out = {}
    for kind in dict.fromkeys(r["kind"] for r in rows):
        q = [r for r in rows if r["kind"] == kind]
        if kind == "none":
            out[kind] = {"of": len(q), "taken for a call": sum(r["call"] for r in q)}
            continue
        pairs = [(plain(r["text"]), plain(r["heard"])) for r in q]
        ms = sorted(r["ms"] for r in q)
        out[kind] = {"of": len(q), "exactly right": sum(a == b for a, b in pairs),
                     "wrong words %": round(100 * sum(wrong(a, b) for a, b in pairs) / sum(len(a) for a, _ in pairs), 1),
                     "half lost": sum(gone(a, b) >= max(2, .4 * len(a)) for a, b in pairs), "ms": round(ms[len(ms) // 2])}
        if kind == "mini":
            out[kind]["calls"] = sum(r["call"] for r in q)
    return out


# -------------------------------------------------------------- measuring --

def build(checkout, target=None):
    subprocess.run([sys.executable, "tools/speech.py", "fetch"], cwd=checkout, check=True)
    env = {**os.environ, **({"CARGO_TARGET_DIR": str(target)} if target else {})}
    subprocess.run(["cargo", "build", "--release", "-q", "-p", "hidfi-stt", "-p", "hidfi-companion", "--example", "stt_bench", "--example", "judge_files"],
                   cwd=Path(checkout) / "companion", check=True, env=env)
    return Path(target or Path(checkout) / "companion" / "target") / "release" / "examples"


def hear(programs, rec):
    """The recordings with what the engine of these programs made of them."""
    got = {}

    def run(name, files, **env):
        for i in range(0, len(files), 400):
            r = subprocess.run([str(programs / name), *files[i:i + 400]], capture_output=True, text=True, check=True, env={**os.environ, **env})
            yield from r.stdout.splitlines()
    for line in run("stt_bench", [r["file"] for r in rec if r["kind"] not in ("mini", "none")]):
        if m := re.match(r'(\d+) ms .*? audio  (/.+?\.wav): "(.*)"$', line):
            got[m[2]] = {"heard": m[3], "ms": int(m[1]), "call": False}
    for line in run("judge_files", [r["file"] for r in rec if r["kind"] in ("mini", "none")], NAMES="\n".join(NAMES)):
        j = json.loads(line)
        if "file" in j:
            got[j["file"]] = {"heard": j["text"], "ms": 0, "call": j["call"]}
    return [{**r, **got[r["file"]]} for r in rec]


# Chance alone moves these numbers a little: so much, as a share of the recordings, is no difference yet.
MORE_IS_BETTER = {"exactly right": .02, "calls": .01}
LESS_IS_BETTER = {"half lost": .005, "taken for a call": 0}


def worse(old, new):
    """What the new engine does worse than the old one, in words. Nothing: it can be taken."""
    bad = []
    for kind, o in old.items():
        n = new[kind]
        lost = [k for k, room in MORE_IS_BETTER.items() if k in o and o[k] - n[k] > room * o["of"]]
        lost += [k for k, room in LESS_IS_BETTER.items() if k in o and n[k] - o[k] > room * o["of"]]
        lost += [k for k in ("wrong words %",) if k in o and n[k] - o[k] > .5]
        lost += [k for k in ("ms",) if k in o and n[k] > 1.5 * o[k] + 10]
        bad += [f"{kind}: {k} was {o[k]}, is {n[k]} (of {o['of']})" for k in lost]
    return bad


def compare(ref="HEAD", with_people=True):
    commit = subprocess.run(["git", "rev-parse", "--verify", f"{ref}^{{commit}}"], cwd=paths.REPO, capture_output=True, text=True, check=True).stdout.strip()
    work = Path(tempfile.mkdtemp(prefix="hidfi-hearing-", dir=paths.CACHE if paths.CACHE.is_dir() else None))
    try:
        subprocess.run(["git", "worktree", "add", "--detach", "-q", str(work / "old"), commit], cwd=paths.REPO, check=True)
        print(f"Building the engine of {ref} ({commit[:7]}) and the one here ...", flush=True)
        old, new = build(work / "old", work / "target"), build(paths.REPO)
        (work / "sound").mkdir()
        print("Making the recordings ...", flush=True)
        rec = recordings(work / "sound")
        if with_people:
            try:
                rec += people(work / "sound")
            except (OSError, subprocess.CalledProcessError) as e:
                print(f"NOT MEASURED with real people ({e}): what follows is only half an answer")
        a, b = hear(old, rec), hear(new, rec)
        x, y = count(a), count(b)
        for kind in x:
            print(f"{kind}, {x[kind]['of']} recordings")
            for k in x[kind]:
                if k != "of":
                    print(f"    {k:18} {x[kind][k]:>8} -> {y[kind][k]}")
        bad = worse(x, y)
        print("\n".join(["WORSE than before:", *bad]) if bad else "Nothing is worse. It can be taken: now the whole test suite.")
        return 1 if bad else 0
    finally:
        subprocess.run(["git", "worktree", "remove", "--force", str(work / "old")], cwd=paths.REPO, capture_output=True)
        shutil.rmtree(work, ignore_errors=True)

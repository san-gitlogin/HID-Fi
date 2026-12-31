"""What a Mini's sentence is worth after the real speech model (docs/TEST_PLAN_MINI_VOICE.md, part 2): many computer voices, slow to quick, high and low,
with the hum of a room; silent, no board. The words that are checked are this computer's own voices, nobody's.

Measured on 2026-12-31: 100 of 100 calls, 86 of 100 sentences right, none of 90 other sentences taken. The floors are a little under that: they fall when somebody makes it worse."""
import difflib
import json
import os
import random
import re
import subprocess
import sys
import wave
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import pytest

from support import mini_bench as mb
from support import paths

pytestmark = pytest.mark.perf
RATE = 16000
VOICES = ["Samantha", "Daniel", "Karen", "Moira", "Tessa", "Rishi", "Fred", "Kathy", "Junior", "Ralph"]
ASKED = ["open Chrome", "open the calculator", "play some music", "what is the weather tomorrow", "take a screenshot", "open my downloads folder",
         "set a timer for ten minutes", "how much space is left on this computer", "search the web for a pasta recipe", "turn the volume down",
         "turn on the light", "turn off the bedroom fan", "turn everything off", "set the kitchen light to fifty percent"]
NO_CALL = ["I had a nice cup of tea this morning.", "He said the ship leaves at eight.", "Hi Jessie, how are you today?", "Hey, is he here yet?",
           "A crisp apple and some cheese, please.", "He is keeping the light on at night.", "I asked him to turn off the light.",
           "The hi-fi speaker is on the shelf.", "Is he sleeping? Then turn it down."]


def words(t):
    return re.sub(r"[^a-z0-9 ]", "", t.lower().replace("50%", "fifty percent").replace("10", "ten")).split()


@pytest.fixture(scope="module")
def judge(tmp_path_factory):
    if sys.platform != "darwin" or not mb.MODEL.is_file():
        pytest.skip("the voices of these tests are macOS's, and HID-Fi Companion's speech model has to be here")
    subprocess.run(["cargo", "build", "--release", "-q", "-p", "hidfi-companion", "--example", "judge_files"], cwd=paths.REPO / "companion", check=True)
    here = tmp_path_factory.mktemp("said")

    def run(cases):
        """cases: (voice, words a minute, the call, the sentence) -> for each, whether it was a call, and its words"""
        import numpy as np

        def sound(i):
            voice, pace, call, text = cases[i]
            parts = []
            for t in filter(None, [call, text]):
                f = here / f"{i}-{len(parts)}.wav"
                subprocess.run(["say", "-v", voice, "-r", str(pace), "--file-format=WAVE", f"--data-format=LEI16@{RATE}", "-o", str(f), t], check=True)
                b = f.read_bytes()
                x = np.frombuffer(b[b.index(b"data") + 8:][:len(b) // 2 * 2 - 200], np.int16).astype(float)
                loud = np.nonzero(np.abs(x) > .02 * np.abs(x).max())[0]
                parts.append(x[loud[0]:loud[-1] + 1])
                f.unlink()
            word = len(parts[0]) / RATE if call else .75
            x = np.concatenate([parts[0], np.zeros(RATE // 5), *parts[1:]])
            x = np.concatenate([np.zeros(RATE), x * 3000 / np.sqrt(np.mean(x ** 2)), np.zeros(RATE // 4)])
            x += np.random.default_rng(i).normal(0, 300, len(x))              # 20 dB under the voice
            f = here / f"{i:03d}@{1 + word:.2f}.wav"
            with wave.open(str(f), "wb") as w:
                w.setparams((1, 2, RATE, 0, "NONE", ""))
                w.writeframes(np.clip(x, -32000, 32000).astype("<i2").tobytes())
            return str(f)
        with ThreadPoolExecutor(4) as pool:
            files = list(pool.map(sound, range(len(cases))))
        names = "On the computer: Chrome, calculator, music, volume, screenshot, downloads folder, timer, weather, recipe. " \
                "Hi ESP, what time is it? Things at home: light, fan. Rooms: kitchen, bedroom."
        r = subprocess.run([str(paths.REPO / "companion/target/release/examples/judge_files"), str(mb.MODEL.parent), *files],
                           capture_output=True, text=True, check=True, env={**os.environ, "NAMES": names})
        got = {j["file"]: j for j in map(json.loads, r.stdout.splitlines()) if "file" in j}
        for f in files:
            Path(f).unlink()
        return [(got[f]["call"], got[f]["text"]) for f in files]
    return run


def test_requests_are_understood_by_many_voices(judge):
    pick = random.Random(31)
    cases = [(v, pick.choice([130, 170, 200]), pick.choice(["Hi, E S P.", "Hi E S P,", "Hey E S P,"]), t) for v in VOICES for t in pick.sample(ASKED, 10)]
    got = judge(cases)
    calls = sum(c for c, _ in got)
    right = sum(difflib.SequenceMatcher(None, words(c[3]), words(t)).ratio() > .85 for c, (_, t) in zip(cases, got))
    missed = [(c[0], c[3], t) for c, (_, t) in zip(cases, got) if words(c[3]) != words(t)]
    print(f"\ncalls {calls}, understood {right} of {len(cases)}; e.g. {missed[:8]}")
    assert calls >= 0.95 * len(cases) and right >= 0.78 * len(cases), (calls, right, missed[:20])


def test_talk_that_is_no_call_does_nothing(judge):
    cases = [(v, 170, "", t) for v in VOICES for t in NO_CALL]
    taken = [(c[0], c[3], t) for c, (call, t) in zip(cases, judge(cases)) if call and t]
    print(f"\ntaken for a request: {taken}")
    assert len(taken) <= 0.02 * len(cases), taken

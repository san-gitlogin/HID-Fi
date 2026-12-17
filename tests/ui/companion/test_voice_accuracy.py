"""Voice accuracy on what people actually say to a computer, in four English accents (incl. Indian English).

2026-12-17 walkthrough: "how much space is left on my disk" came back as "...my dick" - embarrassing, and it
matched no task. Measured on 80 task commands (20 x Samantha US, Daniel GB, Rishi IN, Karen AU): 72/80 right
without a hint, 77/80 with the task vocabulary as whisper's initial prompt (hidfi_stt::VOCABULARY); on 48 commands
the hint never mentions, 47/48 either way (no harm); silence still returns nothing. This holds those numbers.
"""
import re
import shutil
import subprocess

import pytest

from support import paths

pytestmark = pytest.mark.ui

VOICES = ["Samantha", "Daniel", "Rishi", "Karen"]
TASKS = ["show me my IP address", "how much space is left on my disk", "is the internet working", "what wifi am I on",
         "lock the computer", "empty the trash", "take a screenshot", "what is using the most memory",
         "show my public IP", "open Safari", "turn the volume down", "put the computer to sleep",
         "which DNS servers am I using", "what is my battery level", "restart the computer", "check for updates",
         "who is using port 8080", "show the disk usage of my downloads folder", "mute the sound", "open Terminal"]
UNSEEN = ["how hot is the computer running", "close all the windows", "make the screen brighter",
          "connect my bluetooth headphones", "what apps are running right now", "how fast is my network",
          "show the files in my documents folder", "what time is it", "when did the computer last restart",
          "find large files on my computer", "switch to dark mode", "show me the clipboard"]
BENCH = paths.REPO / "companion" / "target" / "release" / "examples" / "stt_bench"


def _norm(t):
    t = t.lower().replace("wi-fi", "wifi").replace("i.p.", "ip").replace("8,080", "8080")
    return re.sub(r"[^a-z0-9 ]", "", t).split()


@pytest.fixture(scope="module")
def heard(tmp_path_factory):
    if not shutil.which("say"):
        pytest.skip("needs macOS's say")
    import os
    d = next((x for x in [os.environ.get("HIDFI_STT_MODEL_DIR", ""), "/Volumes/HIDFi-Build/voice-e2e"]
              if x and (paths.REPO / x / "models" / "ggml-base.en.bin").exists()), None)
    if not d:
        pytest.skip("needs the speech model (HIDFI_STT_MODEL_DIR)")
    voices = subprocess.run(["say", "-v", "?"], capture_output=True, text=True).stdout
    missing = [v for v in VOICES if not re.search(rf"^{v}\s", voices, re.M)]
    if missing:
        pytest.skip(f"macOS voices not installed: {missing}")
    r = subprocess.run(["cargo", "build", "--release", "-q", "-p", "hidfi-stt", "--example", "stt_bench"],
                       cwd=paths.REPO / "companion", capture_output=True, text=True, timeout=1800)
    assert r.returncode == 0, r.stderr[-600:]
    tmp = tmp_path_factory.mktemp("accuracy")
    files = {}
    for kind, phrases in (("task", TASKS), ("unseen", UNSEEN)):
        for i, ph in enumerate(phrases):
            for v in VOICES:
                f = tmp / f"{kind}_{v}_{i}.wav"
                subprocess.run(["say", "-v", v, "-o", str(f), "--data-format=LEI16@16000", ph], check=True)
                files[str(f)] = ph
    silence = tmp / "silence.wav"
    import wave
    with wave.open(str(silence), "wb") as w:
        w.setnchannels(1), w.setsampwidth(2), w.setframerate(16000), w.writeframes(b"\0\0" * 48000)
    files[str(silence)] = ""
    model = paths.REPO / d / "models" / "ggml-base.en.bin"      # an absolute d stays itself
    out = subprocess.run([str(BENCH), str(model), *files], capture_output=True, text=True).stdout
    got = {m.group(1): m.group(2) for m in re.finditer(r'(/\S+\.wav): "(.*)"$', out, re.M)}
    return files, got


def _right(files, got, kind):
    ok, wrong = 0, []
    for f, ph in files.items():
        if f"/{kind}_" not in f:
            continue
        miss = [w for w in _norm(ph) if w not in _norm(got.get(f, ""))]
        if miss:
            wrong.append((f.rsplit("/", 1)[1], got.get(f)))
        else:
            ok += 1
    return ok, wrong


def test_task_commands_in_four_accents(heard):
    files, got = heard
    ok, wrong = _right(files, got, "task")
    assert ok >= 76, f"{ok}/80 right (77 measured): {wrong}"


def test_commands_the_hint_never_mentions_are_not_harmed(heard):
    files, got = heard
    ok, wrong = _right(files, got, "unseen")
    assert ok >= 46, f"{ok}/48 right (47 measured with and without the hint): {wrong}"


def test_silence_is_still_nothing(heard):
    files, got = heard
    sil = [f for f in files if f.endswith("silence.wav")][0]
    assert got.get(sil, None) == "", f"silence came back as {got.get(sil)!r} - the hint must never be repeated"

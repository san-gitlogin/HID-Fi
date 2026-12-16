"""D-36 end to end on this computer: the Companion's HTTPS voice page, the real model, a browser.

The real voice server (hidfi_companion::voice::setup + hidfi_stream::voice::serve, built as the
voice_check example: its own certificate, a stand-in board ticket "ok"), the real page, Chromium
with a fake microphone playing speech made by macOS, and whisper base.en. Proves: the page is a
secure context over the Companion's own certificate, a spoken command comes back as its words,
silence comes back as nothing (no made-up "thank you"), a bad ticket never reaches the engine.

Needs the model (HIDFI_STT_MODEL_DIR, holding models/ggml-base.en.bin) and macOS's `say`; skips
saying which is missing.
"""
import os
import pathlib
import shutil
import subprocess
import time
import wave

import pytest

from support import paths

pytestmark = pytest.mark.ui
ROOT = paths.REPO / "companion"
EXE = ROOT / "target" / "release" / "examples" / "voice_check"


def _model_dir():
    for d in [os.environ.get("HIDFI_STT_MODEL_DIR", ""), "/Volumes/HIDFi-Build/voice-e2e",
              str(pathlib.Path.home() / "Library/Application Support/HID-Fi Companion")]:
        if d and (pathlib.Path(d) / "models" / "ggml-base.en.bin").exists():
            return d
    return None


@pytest.fixture(scope="module")
def server(tmp_path_factory):
    if not shutil.which("say"):
        pytest.skip("needs macOS's say to make the speech")
    d = _model_dir()
    if not d:
        pytest.skip("needs the speech model: set HIDFI_STT_MODEL_DIR to a folder holding models/ggml-base.en.bin")
    r = subprocess.run(["cargo", "build", "--release", "-q", "-p", "hidfi-companion", "--example", "voice_check"],
                       cwd=ROOT, capture_output=True, text=True, timeout=1800)
    assert r.returncode == 0, r.stderr[-800:]
    # the server's own folder: the model linked in, a fresh certificate
    home = tmp_path_factory.mktemp("voice")
    (home / "models").mkdir()
    (home / "models" / "ggml-base.en.bin").symlink_to(pathlib.Path(d) / "models" / "ggml-base.en.bin")
    p = subprocess.Popen([str(EXE), str(home)], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    port = int(p.stdout.readline().split()[1])
    audio = tmp_path_factory.mktemp("audio")
    subprocess.run(["say", "-o", str(audio / "ip.wav"), "--data-format=LEI16@44100", "show me my IP address"], check=True)
    with wave.open(str(audio / "silence.wav"), "wb") as w:
        w.setnchannels(1), w.setsampwidth(2), w.setframerate(16000), w.writeframes(b"\0\0" * 48000)
    yield port, audio
    p.kill()


def _hold(browser_type, port, wav, ticket="6f6b", hold_s=2.4):
    b = browser_type.launch(args=["--use-fake-ui-for-media-stream", "--use-fake-device-for-media-stream",
                                  f"--use-file-for-fake-audio-capture={wav}"])
    try:
        pg = b.new_context(ignore_https_errors=True, permissions=["microphone"]).new_page()
        errs = []
        pg.on("pageerror", lambda e: errs.append(str(e)))
        pg.goto(f"https://127.0.0.1:{port}/voice#tn=aa&vn=bb&ticket={ticket}")
        pg.wait_for_function("!document.getElementById('talk').disabled || /Open voice again|not plugged/.test(document.getElementById('state').textContent)", timeout=15000)
        if pg.locator("#talk").is_disabled():
            return {"secure": pg.evaluate("isSecureContext"), "heard": "", "state": pg.inner_text("#state"), "errors": errs}
        box = pg.locator("#talk").bounding_box()
        pg.mouse.move(box["x"] + box["width"] / 2, box["y"] + box["height"] / 2)
        pg.mouse.down()
        time.sleep(hold_s)
        pg.mouse.up()
        pg.wait_for_function("document.getElementById('heard').textContent.length>0 || /Nothing|Not understood|Could not/.test(document.getElementById('state').textContent)", timeout=60000)
        return {"secure": pg.evaluate("isSecureContext"), "heard": pg.inner_text("#heard"), "state": pg.inner_text("#state"),
                "url": pg.url, "errors": errs}
    finally:
        b.close()


def test_a_spoken_command_comes_back_as_its_words(server):
    from playwright.sync_api import sync_playwright
    port, audio = server
    with sync_playwright() as p:
        r = _hold(p.chromium, port, audio / "ip.wav")
    assert r["secure"], "the Companion's certificate makes the page secure: the microphone is allowed"
    assert "ip address" in r["heard"].lower(), r
    assert "ticket" not in r["url"], "the used ticket is wiped from the address"
    assert not r["errors"], r["errors"]


def test_silence_comes_back_as_nothing(server):
    from playwright.sync_api import sync_playwright
    port, audio = server
    with sync_playwright() as p:
        r = _hold(p.chromium, port, audio / "silence.wav")
    assert r["heard"] == "" and "Nothing was heard" in r["state"], r


def test_a_bad_ticket_never_reaches_the_engine(server):
    from playwright.sync_api import sync_playwright
    port, audio = server
    with sync_playwright() as p:
        r = _hold(p.chromium, port, audio / "ip.wav", ticket="6e6f")
    assert r["heard"] == "" and "Open voice again" in r["state"], r

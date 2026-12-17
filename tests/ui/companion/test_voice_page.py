"""D-36 end to end on this computer: the Companion's HTTPS voice page, the real model, a browser.

The real voice server (hidfi_companion::voice::setup + hidfi_stream::voice::serve, built as the
voice_check example: its own certificate, a stand-in board ticket "ok"), the real page, Chromium
with a fake microphone playing speech made by macOS, and whisper base.en. Proves: the page is a
secure context over the Companion's own certificate, a spoken command comes back as its words,
silence comes back as nothing (no made-up "thank you"), a bad ticket never reaches the engine.

Needs the model (HIDFI_STT_MODEL_DIR, holding models/ggml-base.en.bin) and macOS's `say`; skips
saying which is missing.
"""
import contextlib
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


@contextlib.contextmanager
def _shared(pw):
    """The ui tier's one Playwright (tests/ui/conftest.py): a second sync_playwright() in the same process
    fails once another test has started one ("Sync API inside the asyncio loop" - the 2026-12-17 board run)."""
    yield pw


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
        pg.wait_for_function("!document.getElementById('talk').disabled || /tap the microphone again|not plugged/.test(document.getElementById('state').textContent)", timeout=15000)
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


def test_a_spoken_command_comes_back_as_its_words(pw, server):
    port, audio = server
    with _shared(pw) as p:
        r = _hold(p.chromium, port, audio / "ip.wav")
    assert r["secure"], "the Companion's certificate makes the page secure: the microphone is allowed"
    assert "ip address" in r["heard"].lower(), r
    assert "ticket" not in r["url"], "the used ticket is wiped from the address"
    assert not r["errors"], r["errors"]


def test_silence_comes_back_as_nothing(pw, server):
    port, audio = server
    with _shared(pw) as p:
        r = _hold(p.chromium, port, audio / "silence.wav")
    assert r["heard"] == "" and "Nothing was heard" in r["state"], r


def test_a_bad_ticket_never_reaches_the_engine(pw, server):
    port, audio = server
    with _shared(pw) as p:
        r = _hold(p.chromium, port, audio / "ip.wav", ticket="6e6f")
    assert r["heard"] == "" and "tap the microphone again" in r["state"], r


def _browser(p, wav):
    return p.chromium.launch(args=["--use-fake-ui-for-media-stream", "--use-fake-device-for-media-stream",
                                   f"--use-file-for-fake-audio-capture={wav}"])


def test_opened_from_the_dashboard_the_words_go_back_and_the_voice_tab_closes(pw, server):
    """The whole round trip a person makes: tap the mic on the dashboard, hold, let go - the words land in the
    dashboard and voice gets out of the way by itself (the default)."""
    port, audio = server
    with _shared(pw) as p:
        b = _browser(p, audio / "ip.wav")
        ctx = b.new_context(ignore_https_errors=True, permissions=["microphone"])
        dash = ctx.new_page()
        dash.goto(f"https://127.0.0.1:{port}/voice")              # stands in for the dashboard tab (an opener)
        dash.evaluate("window.__got=[];window.addEventListener('message',e=>window.__got.push(e.data))")
        with ctx.expect_page() as w:
            dash.evaluate(f"window.__w=window.open('https://127.0.0.1:{port}/voice#tn=aa&vn=bb&ticket=6f6b','hidfi-voice')")
        v = w.value
        v.wait_for_function("!document.getElementById('talk').disabled", timeout=15000)
        box = v.locator("#talk").bounding_box()
        v.mouse.move(box["x"] + box["width"] / 2, box["y"] + box["height"] / 2)
        v.mouse.down()
        time.sleep(2.4)
        v.mouse.up()
        dash.wait_for_function("window.__got.length>0", timeout=60000)
        got = dash.evaluate("window.__got")
        assert got[0]["type"] == "hidfi-voice" and "ip address" in got[0]["text"].lower(), got
        assert got[0].get("back") is True, "asked to go back by itself (the default)"
        # the browser's own word for it (Playwright's page tracker does not see a script close)
        dash.wait_for_function("window.__w.closed", timeout=5000)
        b.close()


def test_tap_to_start_and_tap_to_stop_works_as_well_as_holding(pw, server):
    port, audio = server
    with _shared(pw) as p:
        b = _browser(p, audio / "ip.wav")
        v = b.new_context(ignore_https_errors=True, permissions=["microphone"]).new_page()
        v.goto(f"https://127.0.0.1:{port}/voice#tn=aa&vn=bb&ticket=6f6b")
        v.wait_for_function("!document.getElementById('talk').disabled", timeout=15000)
        v.locator("#talk").click()                       # a tap: starts and keeps listening
        time.sleep(0.6)
        assert "Listening" in v.inner_text("#state")
        time.sleep(1.8)
        v.locator("#talk").click()                       # a second tap: done
        v.wait_for_function("document.getElementById('heard').textContent.length>0", timeout=60000)
        assert "ip address" in v.inner_text("#heard").lower()
        assert v.locator("#recent .chip").count() == 1, "the command is kept under Recent"
        b.close()


def test_the_dashboard_button_goes_back_even_without_an_opener(pw, server):
    port, _ = server
    with _shared(pw) as p:
        b = p.chromium.launch()
        ctx = b.new_context(ignore_https_errors=True)
        ctx.route("http://192.168.77.7/**", lambda r: r.fulfill(status=200, content_type="text/html", body="<p>dashboard</p>"))
        v = ctx.new_page()
        v.goto(f"https://127.0.0.1:{port}/voice#tn=aa&vn=bb&ticket=6f6b&back=http%3A%2F%2F192.168.77.7%2F%23ai")
        v.wait_for_function("!document.getElementById('talk').disabled", timeout=15000)
        v.get_by_role("button", name="Dashboard").click()
        v.wait_for_url("http://192.168.77.7/**", timeout=5000)
        b.close()


@pytest.mark.perf
def test_recognition_is_fast_enough_to_feel_instant(pw, server):
    """D-36 performance: base.en on this computer, through the real HTTPS endpoint. Measured on the M3 Pro
    (2026-12-17): ~130 ms per spoken command. Fails when the median passes 1 s or any one 2.5 s - a
    person holding a phone notices that (the first, which loads the model, is not counted)."""
    import json
    import ssl
    import statistics
    import urllib.request
    port, audio = server
    tls = ssl.create_default_context()
    tls.check_hostname, tls.verify_mode = False, ssl.CERT_NONE

    def post(path, body, ctype):
        r = urllib.request.Request(f"https://127.0.0.1:{port}{path}", data=body, headers={"Content-Type": ctype})
        with urllib.request.urlopen(r, context=tls, timeout=60) as resp:
            return json.loads(resp.read())

    s = post("/voice/session", json.dumps({"tn": "aa", "vn": "bb", "ticket": "6f6b"}).encode(), "application/json")["session"]
    phrases = ["lock the computer", "how much space is left on my disk", "is the internet working",
               "take a screenshot", "what wifi am I on"]
    times = []
    for i, ph in enumerate(["show me my IP address"] + phrases):
        wav = audio / f"p{i}.wav"
        subprocess.run(["say", "-o", str(wav), "--data-format=LEI16@16000", ph], check=True)
        t = time.perf_counter()
        text = post(f"/voice/stt?s={s}", wav.read_bytes(), "audio/wav")["text"]
        took = time.perf_counter() - t
        if i:
            times.append(took)
            assert ph.split()[0].lower() in text.lower(), (ph, text)
    med = statistics.median(times)
    print(f"recognition: median {med * 1000:.0f} ms, worst {max(times) * 1000:.0f} ms over {len(times)}")
    assert med < 1.0 and max(times) < 2.5, times


@pytest.mark.parametrize("w,h", [(320, 568), (390, 844), (844, 390), (568, 320), (820, 1180), (1440, 900)])
def test_the_button_and_what_is_happening_are_both_in_view_at_every_size(pw, server, w, h):
    """A phone of any size, upright or on its side: no sideways scroll, and the talk button, the status line and the
    way back all on the first screen - a person must never scroll to see that it is listening."""
    port, _ = server
    with _shared(pw) as p:
        b = p.chromium.launch()
        pg = b.new_context(ignore_https_errors=True, viewport={"width": w, "height": h}, has_touch=True).new_page()
        pg.goto(f"https://127.0.0.1:{port}/voice#tn=aa&vn=bb&ticket=6f6b")
        pg.wait_for_function("!document.getElementById('talk').disabled", timeout=15000)
        assert pg.evaluate("document.documentElement.scrollWidth") <= w, "no sideways scroll"
        for sel in ("#talk", "#state", "#back"):
            bb = pg.locator(sel).bounding_box()
            assert bb and bb["x"] >= 0 and bb["x"] + bb["width"] <= w and bb["y"] + bb["height"] <= h, (sel, bb)
        assert pg.locator("#back").bounding_box()["height"] >= 44, "a finger-sized way back"
        b.close()


def test_a_ticket_that_ran_out_is_replaced_by_the_dashboard_without_the_person_doing_anything(pw, server):
    """The owner's iPhone, 2026-12-17: accepting the certificate the first time took long enough that the page
    said "This voice link was used already or has run out". Now the page asks the dashboard that opened it for
    a fresh ticket (only that window answers) and goes on: Ready."""
    port, _ = server
    with _shared(pw) as p:
        b = p.chromium.launch()
        ctx = b.new_context(ignore_https_errors=True)
        dash = ctx.new_page()
        dash.goto(f"https://127.0.0.1:{port}/voice")              # stands in for the dashboard tab (an opener)
        dash.evaluate("""() => { window.__asked = 0; addEventListener('message', ev => {
            if (ev.data && ev.data.type === 'hidfi-voice-ticket') { window.__asked++;
              ev.source.postMessage({type: 'hidfi-voice-ticket', tn: 'aa', vn: 'cc', ticket: '6f6b'}, '*'); } }); }""")
        with ctx.expect_page() as w:
            dash.evaluate(f"window.open('https://127.0.0.1:{port}/voice#tn=aa&vn=bb&ticket=6e6f','hidfi-voice')")
        v = w.value
        v.wait_for_function("!document.getElementById('talk').disabled", timeout=15000)
        assert dash.evaluate("window.__asked") == 1
        assert "Ready" in v.inner_text("#state")
        b.close()

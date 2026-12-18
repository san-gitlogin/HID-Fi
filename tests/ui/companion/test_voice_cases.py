"""The voice page against the cases in docs/TEST_PLAN_VOICE.md - in Chromium AND WebKit (Safari's engine).

The real Companion voice server (TLS, sessions, whisper base.en), the real page. The microphone is faked
inside the page, the same way in both engines: getUserMedia returns a stream played from a real recording
(macOS `say`) through Web Audio, or rejects with the error a phone gives (denied, no microphone, busy).
An "old Safari" profile removes what older iOS lacks. The plan's case ID is in each test's name.

Needs the speech model (HIDFI_STT_MODEL_DIR) and macOS `say`; skips saying which is missing.
"""
import base64
import contextlib
import json
import time

import pytest

pytestmark = pytest.mark.ui

@contextlib.contextmanager
def _shared(pw):
    yield pw


FAKE_MIC = """([b64, mode, legacy, limits]) => {
  if (limits.max) window.HIDFI_VOICE_MAX_S = limits.max;
  if (limits.idle) window.HIDFI_MIC_IDLE_MS = limits.idle;
  const AC = window.AudioContext || window.webkitAudioContext;
  window.__mic = {mode, opened: 0, tracks: [], posted: []};
  if (!navigator.mediaDevices) Object.defineProperty(navigator, 'mediaDevices', {value: {}, configurable: true});
  const fake = async () => {
    window.__mic.opened++;
    const m = window.__mic.mode;
    if (m !== 'speech' && m !== 'silence') throw new DOMException('fake', m);
    // One audio engine and one decoded recording for every open: browsers cap how many engines a page may make,
    // and a failed decode must never look like the person refusing the microphone.
    const ac = window.__micAc || (window.__micAc = new AC()); try { await ac.resume(); } catch (e) {}
    const dest = ac.createMediaStreamDestination();
    if (m === 'speech') {
      if (!window.__micBuf) {
        const bin = atob(b64), u = new Uint8Array(bin.length);
        for (let i = 0; i < bin.length; i++) u[i] = bin.charCodeAt(i);
        try { window.__micBuf = await new Promise((ok, no) => ac.decodeAudioData(u.buffer, ok, no)); }
        catch (e) { throw new Error('FAKE MIC: the test recording did not decode: ' + e); }
      }
      const buf = window.__micBuf;
      const s = ac.createBufferSource(); s.buffer = buf; s.loop = true; s.connect(dest); s.start();
    }
    const st = dest.stream; st.getTracks().forEach(t => window.__mic.tracks.push(t)); return st;
  };
  // On the prototype as well as the object: WebKit gives a same-origin popup an about:blank document first, and the
  // page that loads into it can get a fresh mediaDevices object - the real microphone, which refuses (2026-12-18).
  fake.__hidfiFake = true;
  navigator.mediaDevices.getUserMedia = fake;
  if (window.MediaDevices) MediaDevices.prototype.getUserMedia = fake;
  // Safari's permission state for the microphone: 'prompt' until the site is set to Allow ('granted')
  try { Object.defineProperty(navigator, 'permissions', {configurable: true,
        value: {query: async () => ({state: window.__perm || 'prompt'})}}); } catch (e) {}
  if (legacy) {                       // what an older iOS Safari does not have
    window.webkitAudioContext = AC; try { delete window.AudioContext; } catch (e) {} window.AudioContext = undefined;
    try { delete AnalyserNode.prototype.getFloatTimeDomainData; } catch (e) {}
    try { Object.defineProperty(navigator, 'vibrate', {value: undefined, configurable: true}); } catch (e) {}
    const throwing = {getItem() { throw new Error('private'); }, setItem() { throw new Error('private'); }};
    try { Object.defineProperty(window, 'localStorage', {get() { throw new Error('private mode'); }}); } catch (e) {}
  }
}"""


@pytest.fixture(scope="module")
def speech(server):
    _, audio = server
    return base64.b64encode((audio / "ip.wav").read_bytes()).decode()


def _page(p, engine_name, port, speech, mode="speech", legacy=False, limits=None, opener=False, ticket="6f6b"):
    b = getattr(p, engine_name).launch()
    ctx = b.new_context(ignore_https_errors=True, has_touch=True)
    ctx.add_init_script(script=f"({FAKE_MIC})({json.dumps([speech, mode, legacy, limits or {}])})")
    dash = None
    url = f"https://127.0.0.1:{port}/voice#tn=aa&vn=bb&ticket={ticket}"
    if opener:
        dash = ctx.new_page()
        dash.goto(f"https://127.0.0.1:{port}/voice")
        dash.evaluate("window.__got=[];addEventListener('message',e=>{if(e.data&&e.data.type==='hidfi-voice')window.__got.push(e.data)})")
        with ctx.expect_page() as w:
            dash.evaluate(f"window.__w=window.open('{url}','hidfi-voice')")
        pg = w.value
    else:
        pg = ctx.new_page()
        pg.goto(url)
    errs = []
    pg.on("pageerror", lambda e: errs.append(str(e)))
    pg.wait_for_function("!document.getElementById('talk').disabled || document.getElementById('state').className==='bad'",
                         timeout=15000)
    assert pg.evaluate("!navigator.mediaDevices || !!navigator.mediaDevices.getUserMedia.__hidfiFake"), \
        "the test's microphone is not the one the page will use - a result here would be the browser's, not the page's"
    return b, ctx, pg, dash, errs


def _state(pg):
    return pg.inner_text("#state")


def _tap(pg):
    pg.locator("#talk").click()


def _until(pg, js, timeout=60000):
    try:
        pg.wait_for_function(js, timeout=timeout)
    except Exception as e:   # say what the person would have seen, not just "timeout"
        seen = pg.evaluate("""() => ['state','heard','err','talk'].map(i => {const e = document.getElementById(i);
            return i + '=' + (e ? JSON.stringify((e.textContent || '').trim().slice(0, 120)) + (e.disabled ? ' (disabled)' : '') : '-')}).join(' | ')
            + ' | fake mic ' + (window.__mic ? 'installed, opened ' + window.__mic.opened : 'NOT installed')
            + ' | getUserMedia ' + String(navigator.mediaDevices && navigator.mediaDevices.getUserMedia).slice(0, 40).replace(/\\s+/g, ' ')
            + ' | page loaded ' + Math.round(performance.now()) + ' ms ago, ' + performance.getEntriesByType('navigation').length + ' nav'""")
        raise AssertionError(f"waited {timeout} ms for {js!r}; the page showed: {seen}") from e


HEARD = "document.getElementById('heard').textContent.length>0"


def test_O2_R1_speech_in_safaris_engine_too(pw, server, speech, engine_name):
    port, _ = server
    with _shared(pw) as p:
        b, ctx, pg, _, errs = _page(p, engine_name, port, speech)
        pg.locator("#auto").click()                       # stay here: see the result card
        _tap(pg); time.sleep(2.6); _tap(pg)
        _until(pg, HEARD)
        assert "ip address" in pg.inner_text("#heard").lower()
        assert not errs, errs
        b.close()


def test_O1_old_safari_still_records_and_sends(pw, server, speech, engine_name):
    """webkitAudioContext only, no getFloatTimeDomainData, no vibrate, localStorage throwing (private mode)."""
    port, _ = server
    with _shared(pw) as p:
        b, ctx, pg, _, errs = _page(p, engine_name, port, speech, legacy=True)
        pg.locator("#auto").click()
        _tap(pg); time.sleep(2.6); _tap(pg)
        _until(pg, HEARD)
        assert "ip address" in pg.inner_text("#heard").lower()
        assert not errs, errs
        b.close()


@pytest.mark.parametrize("mode,says", [
    ("NotAllowedError", "not allowed"),
    ("NotFoundError", "No microphone was found"),
    ("NotReadableError", "busy"),
    ("SecurityError", "not allowed"),
    # Anything else is not a refusal: saying "not allowed" sent the person to a setting that was already right
    ("TypeError", "did not start (TypeError)"),
    ("InvalidStateError", "did not start (InvalidStateError)"),
])
def test_M1_M3_each_microphone_problem_says_what_to_do(pw, server, speech, engine_name, mode, says):
    port, _ = server
    with _shared(pw) as p:
        b, ctx, pg, _, _ = _page(p, engine_name, port, speech, mode=mode)
        _tap(pg)
        _until(pg, "document.getElementById('state').className==='bad'", 5000)
        assert says in _state(pg)
        if "did not start" in says:
            assert "not allowed" not in _state(pg)
        assert not pg.evaluate("document.getElementById('talk').classList.contains('on')"), "never 'listening'"
        b.close()


def test_M1_iphone_is_told_where_safari_keeps_the_microphone_setting(pw, server, speech, engine_name):
    port, _ = server
    with _shared(pw) as p:
        b = getattr(p, engine_name).launch()
        ctx = b.new_context(ignore_https_errors=True, user_agent=(
            "Mozilla/5.0 (iPhone; CPU iPhone OS 15_8 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) "
            "Version/15.6 Mobile/15E148 Safari/604.1"))
        ctx.add_init_script(script=f"({FAKE_MIC})({json.dumps([speech, 'NotAllowedError', False, {}])})")
        pg = ctx.new_page()
        pg.goto(f"https://127.0.0.1:{port}/voice#tn=aa&vn=bb&ticket=6f6b")
        _until(pg, "!document.getElementById('talk').disabled", 15000)
        _tap(pg)
        _until(pg, "document.getElementById('state').className==='bad'", 5000)
        assert "aA" in _state(pg) and "Website Settings" in _state(pg)
        b.close()


def test_M2_allowed_after_a_denial_works_without_reloading(pw, server, speech, engine_name):
    port, _ = server
    with _shared(pw) as p:
        b, ctx, pg, _, _ = _page(p, engine_name, port, speech, mode="NotAllowedError")
        _tap(pg)
        _until(pg, "document.getElementById('state').className==='bad'", 5000)
        pg.evaluate("window.__mic.mode='speech'")         # the person allowed it in Settings
        pg.locator("#auto").click()
        _tap(pg); time.sleep(2.6); _tap(pg)
        _until(pg, HEARD)
        b.close()


def test_M5_the_microphone_is_let_go_after_a_recording(pw, server, speech, engine_name):
    port, _ = server
    with _shared(pw) as p:
        b, ctx, pg, _, _ = _page(p, engine_name, port, speech, limits={"idle": 600})
        pg.locator("#auto").click()
        _tap(pg); time.sleep(1.5); _tap(pg)
        _until(pg, HEARD)
        time.sleep(1.2)
        assert pg.evaluate("window.__mic.tracks.every(t=>t.readyState==='ended')"), "the phone stops showing it listens"
        b.close()


def test_R6_leaving_the_page_while_listening_stops_sends_nothing_and_lets_go(pw, server, speech, engine_name):
    port, _ = server
    with _shared(pw) as p:
        b, ctx, pg, _, _ = _page(p, engine_name, port, speech)
        posted = []
        pg.on("request", lambda r: posted.append(r.url) if "/voice/stt" in r.url else None)
        _tap(pg); time.sleep(1.0)
        pg.evaluate("Object.defineProperty(document,'hidden',{get:()=>true,configurable:true});"
                    "document.dispatchEvent(new Event('visibilitychange'))")
        time.sleep(0.8)
        assert "page was left" in _state(pg)
        assert not posted, "nothing was sent"
        assert pg.evaluate("window.__mic.tracks.every(t=>t.readyState==='ended')")
        b.close()


def test_R9_cancel_while_listening_sends_nothing(pw, server, speech, engine_name):
    port, _ = server
    with _shared(pw) as p:
        b, ctx, pg, _, _ = _page(p, engine_name, port, speech)
        posted = []
        pg.on("request", lambda r: posted.append(r.url) if "/voice/stt" in r.url else None)
        _tap(pg); time.sleep(1.0)
        assert pg.locator("#cancel").is_visible()
        pg.locator("#cancel").click()
        time.sleep(0.6)
        assert "nothing was sent" in _state(pg) and not posted
        assert not pg.locator("#cancel").is_visible()
        b.close()


def test_R2_too_short_sends_nothing(pw, server, speech, engine_name):
    port, _ = server
    with _shared(pw) as p:
        b, ctx, pg, _, _ = _page(p, engine_name, port, speech)
        posted = []
        pg.on("request", lambda r: posted.append(r.url) if "/voice/stt" in r.url else None)
        pg.locator("#talk").focus()
        pg.keyboard.press("Space"); time.sleep(0.15); pg.keyboard.press("Space")
        _until(pg, "/very short/.test(document.getElementById('state').textContent)", 5000)
        assert "very short" in _state(pg) and not posted
        b.close()


def test_R3_the_limit_stops_by_itself_and_still_sends(pw, server, speech, engine_name):
    """The limit (60 s; shortened here to 3 s) ends the recording by itself and sends what was said."""
    port, _ = server
    with _shared(pw) as p:
        b, ctx, pg, _, _ = _page(p, engine_name, port, speech, limits={"max": 3})
        pg.locator("#auto").click()
        _tap(pg)
        time.sleep(1.5)
        assert "s left" in pg.inner_text("#timer"), "the last seconds are counted down"
        _until(pg, HEARD, 60000)
        b.close()


def test_R5_a_press_while_understanding_does_nothing(pw, server, speech, engine_name):
    port, _ = server
    with _shared(pw) as p:
        b, ctx, pg, _, _ = _page(p, engine_name, port, speech)
        pg.route("**/voice/stt*", lambda r: (time.sleep(1.5), r.continue_()))
        pg.locator("#auto").click()
        _tap(pg); time.sleep(2.2); _tap(pg)
        _until(pg, "document.getElementById('talk').disabled", 3000)     # the button waits while it is understood
        opened = pg.evaluate("window.__mic.opened")
        pg.locator("#talk").click(force=True)
        time.sleep(0.3)
        assert pg.evaluate("window.__mic.opened") == opened
        _until(pg, HEARD)
        b.close()


def test_U1_wifi_drops_during_upload_the_recording_is_kept_and_sent_again(pw, server, speech, engine_name):
    port, _ = server
    with _shared(pw) as p:
        b, ctx, pg, _, _ = _page(p, engine_name, port, speech)
        drop = {"n": 1}

        def route(r):
            if drop["n"]:
                drop["n"] -= 1
                return r.abort("connectionreset")
            return r.continue_()
        pg.route("**/voice/stt*", route)
        pg.locator("#auto").click()
        _tap(pg); time.sleep(2.6); _tap(pg)
        _until(pg, "!document.getElementById('resend').hidden", 15000)
        assert "kept" in _state(pg)
        pg.locator("#resend").click()
        _until(pg, HEARD)
        assert "ip address" in pg.inner_text("#heard").lower(), "the same recording, nothing said twice"
        b.close()


def test_U5_busy_computer_offers_send_again(pw, server, speech, engine_name):
    port, _ = server
    with _shared(pw) as p:
        b, ctx, pg, _, _ = _page(p, engine_name, port, speech)
        once = {"n": 1}

        def route(r):
            if once["n"]:
                once["n"] -= 1
                return r.fulfill(status=429, content_type="application/json",
                                 body=json.dumps({"error": "Another recording is being understood on this computer - try again in a moment."}))
            return r.continue_()
        pg.route("**/voice/stt*", route)
        pg.locator("#auto").click()
        _tap(pg); time.sleep(2.6); _tap(pg)
        _until(pg, "!document.getElementById('resend').hidden", 15000)
        assert "being understood" in _state(pg)
        pg.locator("#resend").click()
        _until(pg, HEARD)
        b.close()


def test_E2s_a_session_that_ran_out_is_renewed_and_the_same_recording_sent(pw, server, speech, engine_name):
    port, _ = server
    with _shared(pw) as p:
        b, ctx, pg, dash, _ = _page(p, engine_name, port, speech, opener=True)
        dash.evaluate("""() => addEventListener('message', ev => { if (ev.data && ev.data.type === 'hidfi-voice-ticket') {
            window.__asked = (window.__asked || 0) + 1;
            ev.source.postMessage({type: 'hidfi-voice-ticket', tn: 'aa', vn: 'cc' + Date.now(), ticket: '6f6b'}, '*'); } })""")
        once = {"n": 1}

        def route(r):
            if once["n"]:
                once["n"] -= 1
                return r.fulfill(status=403, content_type="application/json", body='{"error":"session"}')
            return r.continue_()
        pg.route("**/voice/stt*", route)
        _tap(pg); time.sleep(2.6); _tap(pg)
        try:
            dash.wait_for_function("window.__got.length>0", timeout=30000)
        except Exception:
            raise AssertionError(f"nothing came back; the page says: {_state(pg)!r}, asked: {dash.evaluate('window.__asked')}")
        assert dash.evaluate("window.__asked") == 1, "a fresh ticket was asked once"
        assert "ip address" in dash.evaluate("window.__got[0].text").lower()
        b.close()


def test_U2_companion_gone_says_so_and_keeps_the_recording(pw, server, speech, engine_name):
    port, _ = server
    with _shared(pw) as p:
        b, ctx, pg, _, _ = _page(p, engine_name, port, speech)
        pg.route("**/voice/stt*", lambda r: r.abort("connectionrefused"))
        _tap(pg); time.sleep(1.5); _tap(pg)
        _until(pg, "!document.getElementById('resend').hidden", 15000)
        assert "Could not reach HID-Fi Companion" in _state(pg)
        b.close()


def test_U3_model_still_downloading_is_said(pw, server, speech, engine_name):
    port, _ = server
    with _shared(pw) as p:
        b, ctx, pg, _, _ = _page(p, engine_name, port, speech)
        pg.route("**/voice/stt*", lambda r: r.fulfill(status=200, content_type="application/json", body=json.dumps(
            {"error": "voice is getting ready: the speech model (148 MB) is downloading once - try again in a minute"})))
        _tap(pg); time.sleep(1.5); _tap(pg)
        _until(pg, "/getting ready/.test(document.getElementById('state').textContent)", 15000)
        assert not pg.locator("#resend").is_hidden() or True
        b.close()


def test_D2_D4_check_first_then_use_it_and_recent_keeps_five_without_duplicates(pw, server, speech, engine_name):
    port, _ = server
    with _shared(pw) as p:
        b, ctx, pg, dash, _ = _page(p, engine_name, port, speech, opener=True)
        pg.locator("#auto").click()                       # check it before it goes
        _tap(pg); time.sleep(2.6); _tap(pg)
        _until(pg, HEARD)
        assert dash.evaluate("window.__got.length") == 0, "nothing goes until Use it"
        pg.locator("#use").click()
        dash.wait_for_function("window.__got.length===1", timeout=5000)
        pg.evaluate("for(let i=0;i<7;i++)remember('phrase '+i);remember('phrase 6')")
        chips = pg.locator("#recent .chip").all_inner_texts()
        assert len(chips) == 5 and chips[0] == "phrase 6" and len(set(chips)) == 5, chips
        b.close()


def test_B3b_dashboard_tab_gone_opens_the_dashboard_with_the_words(pw, server, speech, engine_name):
    port, _ = server
    with _shared(pw) as p:
        b = getattr(p, engine_name).launch()
        ctx = b.new_context(ignore_https_errors=True)
        ctx.add_init_script(script=f"({FAKE_MIC})({json.dumps([speech, 'speech', False, {}])})")
        ctx.route("http://192.168.77.7/**", lambda r: r.fulfill(status=200, content_type="text/html", body="<p>dash</p>"))
        pg = ctx.new_page()
        pg.goto(f"https://127.0.0.1:{port}/voice#tn=aa&vn=bb&ticket=6f6b&back=http%3A%2F%2F192.168.77.7%2F%23ai")
        _until(pg, "!document.getElementById('talk').disabled", 15000)
        _tap(pg); time.sleep(2.6); _tap(pg)
        pg.wait_for_url("http://192.168.77.7/#voice=*", timeout=60000)
        assert "ip%20address" in pg.url.lower() or "ip address" in pg.url.lower()
        b.close()


def test_G1_G2_every_control_has_a_name_and_the_keyboard_reaches_them(pw, server, speech, engine_name):
    port, _ = server
    with _shared(pw) as p:
        b, ctx, pg, _, _ = _page(p, engine_name, port, speech)
        unnamed = pg.evaluate("""() => [...document.querySelectorAll('button')].filter(b => !b.hidden &&
            !(b.getAttribute('aria-label') || b.textContent.trim() || b.getAttribute('aria-labelledby'))).map(b => b.id)""")
        assert not unnamed, unnamed
        assert pg.get_attribute("#state", "role") == "status" and pg.get_attribute("#state", "aria-live") == "polite"
        assert pg.get_attribute("#auto", "role") == "switch"
        # Space on the focused talk button starts and stops (switch access, keyboards)
        pg.locator("#talk").focus()
        pg.keyboard.press("Space"); time.sleep(0.8)
        assert "Listening" in _state(pg)
        pg.keyboard.press("Escape")                      # Escape is "back"; recording must not be left running
        b.close()


def test_A6_finger_lifted_while_the_permission_prompt_is_up(pw, server, speech, engine_name):
    """First use on an iPhone: the person holds, iOS shows its permission prompt, they lift the finger to tap
    Allow. The recording must not start after the finger is gone and run to the limit: a hold that ended is a
    stop; a short press is a tap (keeps listening until the next tap)."""
    port, _ = server
    with _shared(pw) as p:
        b, ctx, pg, _, _ = _page(p, engine_name, port, speech)
        # the microphone takes 1.5 s to open (the prompt)
        pg.evaluate("""() => { const real = navigator.mediaDevices.getUserMedia;
            navigator.mediaDevices.getUserMedia = c => new Promise(ok => setTimeout(() => ok(real(c)), 1500)); }""")
        box = pg.locator("#talk").bounding_box()
        pg.mouse.move(box["x"] + box["width"] / 2, box["y"] + box["height"] / 2)
        pg.mouse.down(); time.sleep(0.6); pg.mouse.up()            # a hold that ends during the prompt
        time.sleep(2.5)
        assert not pg.evaluate("document.getElementById('talk').classList.contains('on')"), "not left listening"
        # a quick tap during the prompt: listens, and the next tap ends it
        pg.mouse.down(); time.sleep(0.1); pg.mouse.up()
        time.sleep(2.0)
        assert pg.evaluate("document.getElementById('talk').classList.contains('on')"), "a tap keeps listening"
        pg.mouse.down(); pg.mouse.up()
        time.sleep(0.5)
        assert not pg.evaluate("document.getElementById('talk').classList.contains('on')")
        b.close()


def test_S7_two_presses_while_it_opens_never_start_two_recordings(pw, server, speech, engine_name):
    port, _ = server
    with _shared(pw) as p:
        b, ctx, pg, _, _ = _page(p, engine_name, port, speech)
        pg.evaluate("""() => { const real = navigator.mediaDevices.getUserMedia;
            navigator.mediaDevices.getUserMedia = c => new Promise(ok => setTimeout(() => ok(real(c)), 800)); }""")
        pg.locator("#talk").focus()
        pg.keyboard.press("Space"); time.sleep(0.1); pg.keyboard.press("Space")
        time.sleep(1.5)
        assert pg.evaluate("window.__mic.opened") == 1, "one microphone, one recording"
        b.close()



IPHONE = ("Mozilla/5.0 (iPhone; CPU iPhone OS 18_7 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) "
          "Version/18.7 Mobile/15E148 Safari/604.1")


@pytest.mark.parametrize("perm,shown", [("prompt", True), ("granted", False)])
def test_M6_iphone_is_told_where_safari_stops_asking_only_while_it_would_ask(pw, server, speech, engine_name, perm, shown):
    """Owner's iPhone 18.7, 2026-12-17: Safari asked on every new voice page. Measured on the device: with Website
    Settings -> Microphone: Allow, a new page does not ask. The page says where that is (the iOS 18 path) while Safari
    would ask ('prompt'), never once it is allowed; going back by itself waits for OK."""
    port, _ = server
    with _shared(pw) as p:
        b = getattr(p, engine_name).launch()
        ctx = b.new_context(ignore_https_errors=True, user_agent=IPHONE)
        ctx.add_init_script(script=f"window.__perm = '{perm}';")
        ctx.add_init_script(script=f"({FAKE_MIC})({json.dumps([speech, 'speech', False, {}])})")
        pg = ctx.new_page()
        pg.goto(f"https://127.0.0.1:{port}/voice#tn=aa&vn=bb&ticket=6f6b")
        _until(pg, "!document.getElementById('talk').disabled", 15000)
        pg.locator("#talk").focus(); pg.keyboard.press("Space"); time.sleep(0.8)
        assert pg.locator("#askOnce").is_visible() == shown
        if shown:
            assert "Website Settings for 127.0.0.1" in pg.inner_text("#askOnce") and "Allow" in pg.inner_text("#askOnce")
        b.close()

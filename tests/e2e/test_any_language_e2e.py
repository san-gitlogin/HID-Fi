"""D-57 and D-58, nothing made up: each language there is, sent

  by a person   typed into the real dashboard the board serves (a browser that stands in for the phone), through the board's
                ticket to the installed HID-Fi Companion, into a real window
  by an AI      in one call to the installed Companion's MCP server, after the yes its person gives in the AI app
  by both ways  keys and text mixed: the real board presses the keys, the Companion puts in the words, in order

One test per language (tests/vectors/languages.json), letter for letter, with the time it took (.reports/languages_e2e.json).

    HIDFI_PIN=... python3 tests/run.py run --tier e2e --port <COM> -k any_language_e2e

Needs the Companion of this version, paired with the board, allowed under Accessibility; for the AI, "Other AI apps" on in it.
"""
import json
import os
import queue
import subprocess
import sys
import threading
import time

import pytest

from support import paths

pytestmark = [pytest.mark.e2e, pytest.mark.skipif(sys.platform != "darwin", reason="the installed Mac app")]
APP = "/Applications/HID-Fi Companion.app/Contents/MacOS/hidfi-companion"
LANGS = json.loads((paths.TESTS / "vectors" / "languages.json").read_text(encoding="utf-8"))
TOOK = {}
PLAIN = str.maketrans({**dict.fromkeys("\u2018\u2019\u201a", "'"), **dict.fromkeys("\u201c\u201d\u201e\u00ab\u00bb", '"'), **dict.fromkeys("\u2010\u2011\u2013\u2014", "-"), "\u2026": "...", "\u00a0": " "})


def words(v):
    return (v.get("t") or v["a"])[:400].strip()


@pytest.fixture(scope="module", autouse=True)
def report():
    yield
    if TOOK:
        (paths.TESTS / ".reports" / "languages_e2e.json").write_text(json.dumps(TOOK, indent=0), encoding="utf-8")


def idle():
    out = subprocess.run(["ioreg", "-c", "IOHIDSystem", "-r", "-d", "1", "-k", "HIDIdleTime"], capture_output=True, text=True).stdout
    return min([int(x.split("=")[1]) for x in out.splitlines() if '"HIDIdleTime"' in x] or [0]) / 1e9


@pytest.fixture(autouse=True)
def quiet(sink):
    """Nearly two thousand tests take a while. Somebody who wants the computer has it: this waits for two quiet minutes, brings
    its own window back and goes on."""
    from support.sink_auto import activate
    end = time.time() + 4 * 3600
    while sink.auto and not (sink.auto.in_front() and sink.info().get("focused")):
        assert time.time() < end, "the computer was in use for four hours"
        if idle() >= 120:
            activate(sink.auto.pid)
            time.sleep(1.5)
            if not (sink.auto.in_front() and sink.info().get("focused")):
                raise pytest.fail.Exception("its window does not take the focus back", pytrace=False)
        else:
            time.sleep(5)


@pytest.fixture(scope="module")
def phone(_board_holder, sink):
    if not os.environ.get("HIDFI_PIN"):
        pytest.skip("needs HIDFI_PIN")
    ip = _board_holder.get().status().get("wifi_ip")
    from playwright.sync_api import sync_playwright
    with sync_playwright() as p:
        b = p.chromium.launch(args=["--disable-features=LocalNetworkAccessChecks,BlockInsecurePrivateNetworkRequests,PrivateNetworkAccessSendPreflights"])
        c = b.new_context(viewport={"width": 390, "height": 844}, has_touch=True)
        c.add_init_script(f"try{{sessionStorage.setItem('pin',{json.dumps(os.environ['HIDFI_PIN'])})}}catch(e){{}}")
        pg = c.new_page()
        pg.errors = []
        pg.on("pageerror", lambda e: pg.errors.append(str(e)))
        pg.goto(f"http://{ip}/")
        pg.wait_for_function("()=>document.getElementById('ltext').textContent==='live'&&wsUp&&authOK", timeout=45000)
        pg.evaluate("go('keys')")
        yield pg
        b.close()


def arrives(sink, want, within):
    end = time.time() + within
    while time.time() < end:
        got = sink.info().get("value") or ""
        if got == want:
            return got
        time.sleep(.02)
    return sink.info().get("value") or ""


def said(pg):
    return pg.evaluate("()=>[...document.querySelectorAll('.toast,#sheet:not([hidden])')].map(e=>e.innerText).join(' | ')")


@pytest.mark.parametrize("lang", list(LANGS))
def test_by_a_person(phone, sink, lang):
    text = words(LANGS[lang])
    sink.set_mode("text")
    sink.clear()
    sink.assert_focused()
    # The quotes a phone makes by itself go in plain when a key makes all the rest: a pasted command has to work.
    plain = text.translate(PLAIN)
    text = plain if plain.isascii() else text
    t0 = time.time()
    phone.evaluate("t=>{const e=document.getElementById('typeText');e.value=t;e.dispatchEvent(new Event('input',{bubbles:true}));document.getElementById('btnType').click()}", words(LANGS[lang]))
    got = arrives(sink, text, 12)
    TOOK.setdefault("person", {})[lang] = round(time.time() - t0, 3)
    assert got == text, (LANGS[lang]["name"], said(phone))
    assert not phone.errors, phone.errors
    phone.wait_for_function("()=>!INS", timeout=5000)


class Ai:
    """An AI app: speaks MCP to the installed Companion, and its person says yes."""

    def __init__(self):
        self.p = subprocess.Popen([APP, "--mcp"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, encoding="utf-8")
        self.q, self.n, self.calls, self.asked = queue.Queue(), 0, 0, []
        threading.Thread(target=lambda: [self.q.put(json.loads(x)) for x in self.p.stdout], daemon=True).start()
        self.ask("initialize", {"protocolVersion": "2025-06-18", "capabilities": {"elicitation": {}}, "clientInfo": {"name": "HID-Fi language test"}})

    def send(self, m):
        self.p.stdin.write(json.dumps({"jsonrpc": "2.0", **m}) + "\n")
        self.p.stdin.flush()

    def ask(self, method, params, meanwhile=lambda: None):
        self.n += 1
        self.send({"id": self.n, "method": method, "params": params})
        end = time.time() + 60
        while time.time() < end:
            meanwhile()
            try:
                m = self.q.get(timeout=.05)
            except queue.Empty:
                continue
            if m.get("method") == "elicitation/create":
                self.asked.append(m["params"]["message"])
                self.send({"id": m["id"], "result": {"action": "accept", "content": {"allow": True}}})
            elif m.get("id") == self.n:
                return m["result"]
        raise AssertionError("the Companion did not answer")

    def press(self, todo, meanwhile=lambda: None):
        self.calls += 1
        r = self.ask("tools/call", {"name": "press", "arguments": {"do": todo, "why": "language test"}}, meanwhile)
        return r["content"][0]["text"]

    def close(self):
        self.p.stdin.close()
        self.p.wait(10)


@pytest.fixture(scope="module")
def ai(sink):
    box = [Ai()]
    t = box[0].ask("tools/call", {"name": "run", "arguments": {"command": "echo ready", "why": "test"}})["content"][0]["text"]
    if "ready" not in t:
        box[0].close()
        pytest.skip("switch on Other AI apps in HID-Fi Companion: " + t[:120])

    def get():
        if box[0].calls >= 30:                     # 40 steps are the most in one conversation
            box[0].close()
            box[0] = Ai()
        return box[0]
    yield get
    box[0].close()


@pytest.mark.parametrize("lang", list(LANGS))
def test_by_an_ai(ai, sink, lang):
    text = words(LANGS[lang])
    sink.set_mode("text")
    sink.clear()
    sink.assert_focused()
    a, t0 = ai(), time.time()
    r = a.press([{"text": text}])
    TOOK.setdefault("ai", {})[lang] = round(time.time() - t0, 3)
    assert r.startswith("Pressed"), (LANGS[lang]["name"], r)
    assert text in a.asked[-1], "its person was shown exactly what is typed"
    got = arrives(sink, text, 5)
    assert got == text, LANGS[lang]["name"]


@pytest.mark.parametrize("lang", ["t:tam", "t:arb", "t:jpn", "t:khm", "t:hin", "t:rus", "t:tha", "t:heb", "t:cmn_hans", "t:kor", "t:amh", "t:eng"])
def test_keys_and_words_mixed_come_in_order(ai, sink, phone, lang):
    """With a dashboard open: it asks its person, the board presses, the Companion puts in what no key makes."""
    text = words(LANGS[lang])[:40].strip()
    sink.set_mode("text")
    sink.clear()
    sink.assert_focused()
    phone.evaluate("go('ai')")
    a = ai()

    def tap():
        phone.evaluate("()=>{const b=[...document.querySelectorAll('#talkCard button')].find(b=>b.textContent==='Allow this once');if(b)b.click()}")
    try:
        r = a.press([{"text": "one "}, {"text": text}, {"keys": "ENTER"}, {"text": "x"}, {"keys": "BACKSPACE"}, {"text": text + " 🙂"}, {"keys": "ENTER"}, {"text": "end"}], tap)
    finally:
        phone.evaluate("go('keys')")
    want = f"one {text}\n{text} 🙂\nend"
    got = arrives(sink, want, 8)
    assert r.startswith("Pressed"), r
    assert got == want

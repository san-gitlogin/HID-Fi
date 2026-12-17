"""Exploration, not a script: random taps on every tab, hostile text in every field, random yes/no to every
question, the board pushing task output and AI events in between - many seeds, each replayable by number.

What a person must never meet, whatever they do in whatever order:
  - a script error on the page (it would leave a control dead)
  - a frozen page (it stops answering)
  - text shown as "undefined", "NaN" or "[object Object]"
  - a command the board model refuses as malformed JSON
A failure names its seed: HIDFI_MONKEY_SEEDS=<n> reruns it alone.
"""
import json
import os
import random

import pytest

from support.board_sim import BoardSim
from support.ui import Dashboard

pytestmark = pytest.mark.ui

CLICKABLES = "button, [data-k], [data-key], .key, .tile, .chip"
NASTY = ["", " ", "a" * 600, "'; rm -rf ~ #", "$(reboot)", "`id`", "\"\\\"", "<img src=x onerror=alert(1)>",
         "café 🚀 中文", "‮‭", "\x00\x01", "%s%n%x", "../../etc/passwd", "1e309", "-1", "0", "9" * 40,
         "{\"cmd\":\"factory_reset\"}", "\n\n\n", "Calculator", "df -h /", "what is slowing my mac"]
SEEDS = [int(s) for s in os.environ.get("HIDFI_MONKEY_SEEDS", "1,2,3,4,5,6").replace("\n", ",").split(",") if s.strip()]
STEPS = int(os.environ.get("HIDFI_MONKEY_STEPS", "160"))


def _push_board_events(sim, rng):
    """The board talking while the person taps: task output, an AI at work, a task ending."""
    with sim.lock:
        if sim.term is not None:
            k = rng.random()
            if k < 0.4:
                sim.term_output([rng.choice(NASTY)[:80] or "line"])
            elif k < 0.6:
                sim.term_output([], code=rng.choice([0, 1, 127]))
            elif k < 0.7:
                sim.term_silence()
            elif k < 0.8:
                sim.term_garbled(rng.random() < 0.5)
    if rng.random() < 0.15:
        sim.agent_used(rng.choice(["Studio PC", "<b>x</b>", "café"]))


def _held(sim):
    """Keys and mouse buttons still down at the end, from the board's log in order."""
    keys, buttons = set(), 0
    with sim.lock:
        log = list(sim.log)
    for _, c in log:
        if isinstance(c, tuple) and c and c[0] == "key":
            (keys.add if c[1] else keys.discard)(c[2])
        elif isinstance(c, tuple) and c and c[0] == "button":     # (mask, action: 0 up, 1 down, 2 click, count)
            if c[2] == 1:
                buttons |= c[1]
            elif c[2] == 0:
                buttons &= ~c[1]
        elif isinstance(c, dict):
            if c.get("cmd") == "key_down":
                keys.add(c.get("key"))
            elif c.get("cmd") == "key_up":
                keys.discard(c.get("key"))
            elif c.get("cmd") == "mouse_press":
                buttons |= {"left": 1, "right": 2, "middle": 4}.get(c.get("button"), 0)
            elif c.get("cmd") == "mouse_release":
                buttons &= ~{"left": 1, "right": 2, "middle": 4}.get(c.get("button"), 0)
            elif c.get("cmd") == "key_release_all":
                keys.clear()
                buttons = 0
    return sorted(keys) + ([f"mouse buttons {buttons:#x}"] if buttons else [])


def _voice_event(ui, rng):
    """Voice from any tab, in any state (D-36): words arriving - hostile text included, from the Companion's
    page or from a stranger's - a fresh-ticket request, the top bar's mic tapped."""
    k = rng.random()
    origin = "https://192.168.1.50:47800" if rng.random() < 0.8 else "https://evil.example"
    if k < 0.55:
        ui.page.evaluate("""([o, t, back]) => { if (!VOICE_ORIGIN) VOICE_ORIGIN = 'https://192.168.1.50:47800';
            VOICE_FROM = curView;
            window.dispatchEvent(new MessageEvent('message', {origin: o, data: {type: 'hidfi-voice', text: t, back}})); }""",
                         [origin, rng.choice(NASTY) or "lock the computer", rng.random() < 0.5])
    elif k < 0.75:
        ui.page.evaluate("""o => { window.dispatchEvent(new MessageEvent('message', {origin: o, source: window,
            data: {type: 'hidfi-voice-ticket'}})); }""", origin)
    else:
        ui.page.evaluate("() => { const b = document.getElementById('btnVoiceTop'); b.hidden = false; b.click(); }")


@pytest.mark.parametrize("seed", SEEDS)
def test_random_use_never_breaks_the_page(browser, seed):
    rng = random.Random(seed)
    sim = BoardSim()
    sim.agent_link = rng.random() < 0.7
    sim.host_detected = rng.choice(["mac", "windows", "linux", "unknown"])
    ui = Dashboard(browser, sim).open()
    try:
        views = ui.page.evaluate("[...document.querySelectorAll('[data-v]')].map(b=>b.dataset.v)")
        for step in range(STEPS):
            ui.default_answer = rng.random() < 0.6
            r = rng.random()
            if r < 0.12 and views:
                ui.page.evaluate("v=>{const b=document.querySelector('[data-v=\"'+v+'\"]'); b&&b.click();}", rng.choice(views))
            elif r < 0.55:
                n = ui.page.evaluate("sel=>[...document.querySelectorAll(sel)].filter(e=>e.offsetParent&&!e.disabled).length", CLICKABLES)
                if n:
                    ui.page.evaluate("""([sel,i])=>{const el=[...document.querySelectorAll(sel)].filter(e=>e.offsetParent&&!e.disabled)[i];
                      if(!el) return; const r=el.getBoundingClientRect(),x=r.left+r.width/2,y=r.top+r.height/2;
                      const o={bubbles:true,cancelable:true,clientX:x,clientY:y,pointerId:1,isPrimary:true,pointerType:'touch'};
                      el.dispatchEvent(new PointerEvent('pointerdown',o));el.dispatchEvent(new PointerEvent('pointerup',o));el.click();}""",
                                     [CLICKABLES, rng.randrange(n)])
            elif r < 0.8:
                n = ui.page.evaluate("[...document.querySelectorAll('input:not([type=range]):not([type=checkbox]),textarea')].filter(e=>e.offsetParent&&!e.disabled).length")
                if n:
                    ui.page.evaluate("""([i,t,enter])=>{const el=[...document.querySelectorAll('input:not([type=range]):not([type=checkbox]),textarea')]
                      .filter(e=>e.offsetParent&&!e.disabled)[i]; if(!el) return; el.focus(); el.value=t;
                      el.dispatchEvent(new Event('input',{bubbles:true}));
                      if(enter) el.dispatchEvent(new KeyboardEvent('keydown',{key:'Enter',bubbles:true}));}""",
                                     [rng.randrange(n), rng.choice(NASTY), rng.random() < 0.5])
            elif r < 0.86:
                _voice_event(ui, rng)
            elif r < 0.95:
                _push_board_events(sim, rng)
            else:
                ui.page.keyboard.press("Escape")
            ui.idle(rng.choice([20, 40, 80]))
            assert not ui.errors, f"seed {seed}, step {step}: a script error: {ui.errors[:3]}"
        assert ui.page.evaluate("1+1") == 2, f"seed {seed}: the page stopped answering"
        # Anything held must be releasable (CLAUDE.md 8): leaving the page (an app switch, the screen locking)
        # leaves no key and no mouse button down on the computer.
        ui.page.evaluate("Object.defineProperty(document,'hidden',{get:()=>true,configurable:true});"
                         "document.dispatchEvent(new Event('visibilitychange'))")
        ui.idle(300)
        held = _held(sim)
        assert not held, f"seed {seed}: left held on the computer after leaving the page: {held}"
        shown = ui.page.evaluate("document.body.innerText")
        for bad in ("undefined", "NaN", "[object Object]"):
            assert bad not in shown, f"seed {seed}: the page shows {bad!r}: ...{shown[max(0, shown.find(bad) - 80):shown.find(bad) + 40]}..."
        malformed = [m for m in sim.received() if isinstance(m, dict) and m.get("_bad_json")]
        assert not malformed, f"seed {seed}: malformed commands reached the board: {malformed[:3]}"
    finally:
        ui.page.context.close()

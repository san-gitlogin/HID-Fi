"""A home with all the Minis there can be (47), on a slow phone: the page is there in under a second, and its look every
two seconds stays unnoticed while somebody uses it."""
import statistics

import pytest

from support import responsive as R, responsive_run as RR
from ui.responsive.test_layout_perf import PAINTED, _metrics, _slower, _work

pytestmark = [pytest.mark.ui, pytest.mark.timing, pytest.mark.xdist_group("ui-perf")]
ROOMS = ["Hall", "Kitchen", "Bedroom", "Garden", "Attic", "Office", "Bath"]


def full_house():
    def light(i):
        return {"no": 1, "kind": "light", "name": "Lamp", "value": i, "from": 0, "to": 100, "set": True}

    def mic():
        return {"no": 0, "kind": "mic", "name": "Microphone", "value": 1, "from": 0, "to": 1, "set": True}

    def button():
        return {"no": 2, "kind": "button", "name": "Button", "keys": "ctrl+c", "core": 0}
    return {"core": 0, "unsaved": False, "blind": False,
            "nodes": [{"node": i, "name": f"Mini {i}", "room": ROOMS[i % 7], "is": "there", "ago": i,
                       "things": [mic(), light(i), button()]} for i in range(1, 48)]}


def test_47_minis_open_in_under_a_second_and_their_news_cost_little(browser):
    ctx, page, sim, errs = RR.open_page(browser, R.Viewport("iPhone 14", 390, 844, True, 3, (47, 0, 34, 0)))
    try:
        with sim.lock:
            sim.minis = full_house()
        page.reload()
        page.wait_for_function("() => document.getElementById('ltext').textContent === 'live' && !document.getElementById('btnMinis').hidden", timeout=15000)
        cdp = ctx.new_cdp_session(page)
        cdp.send("Performance.enable")
        cdp.send("Emulation.setCPUThrottlingRate", {"rate": 4})
        slower = _slower(cdp, page, 4)[0]
        opened, work, news = [], [], []
        for _ in range(5):
            page.evaluate("() => { go('pad'); MINIS = []; miniDrawn = ''; document.getElementById('miniRooms').innerHTML = ''; }")
            m0 = _metrics(cdp)
            opened.append(page.evaluate("""() => new Promise(done => { const t = performance.now();
                const look = () => document.querySelectorAll('#miniRooms [data-mini-box]').length === 47
                    ? requestAnimationFrame(() => setTimeout(() => done(performance.now() - t), 0)) : setTimeout(look, 5);
                setTimeout(() => { go('minis'); look(); }, 0); })"""))
            work.append(_work(m0, _metrics(cdp)))
            for k in range(3):                       # one lamp somewhere has changed
                m0 = _metrics(cdp)
                page.evaluate("k => new Promise(r => setTimeout(() => { MINIS[20].things[1].value = 50 + k; miniPaint(); r(); }, 0))", k)
                page.evaluate(PAINTED)
                news.append(_work(m0, _metrics(cdp)))
        o, w, n = (statistics.median(x) / slower for x in (opened, work, news))
        said = f"open {o:.0f} ms, work {w:.0f} ms, news {n:.0f} ms (machine {slower:.2f} times slower)"
        print(said)
        assert o < 1000 and w < 400, said
        assert n < 50, said                          # more than that is felt under a finger that moves the pointer
        assert not errs, errs
    finally:
        ctx.close()

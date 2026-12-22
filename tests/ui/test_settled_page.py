"""A tab is drawn as it stays, and nothing sits under the floating screen for good. Both were found by CI's slow runner
(2026-12-23): help text was shortened 60 ms after a tab opened, so the page jumped, and fast machines measured it
before the jump; and with Reduce Motion the scroll room for the floating window went to the wrong end of the page."""
import pytest

from support import responsive as R, responsive_run as RR

pytestmark = pytest.mark.ui

PHONE = next(d for d in R.devices() if (d.w, d.h) == (360, 628))
TABS = ["pad", "screen", "keys", "short", "ai", "media", "power", "setup"]


@pytest.fixture
def phone(browser):
    ctx, page, _sim, errors = RR.open_page(browser, PHONE)
    yield page
    ctx.close()
    assert not errors, errors


def test_no_long_help_text_is_ever_drawn_and_then_shortened(phone):
    """Every frame for a third of a second after each tab opens, replies from the board included."""
    late = phone.evaluate("""async tabs => { const out = new Set();
      const long = () => [...document.querySelectorAll('.view.on .hint')].filter(h => h.offsetParent && !h.closest('#sheet') &&
        h.dataset.open !== '1' && !h.classList.contains('clamp') && h.scrollHeight > parseFloat(getComputedStyle(h).lineHeight) * 3.4);
      for (const t of tabs) { go(t); const end = performance.now() + 330;
        while (performance.now() < end)
          // What this frame is about to paint: a new ResizeObserver reports after every frame callback, before the
          // paint. (A task after the frame could read text that arrived since and is not drawn yet.)
          await new Promise(r => requestAnimationFrame(() => { const o = new ResizeObserver(() => { o.disconnect();
            long().forEach(h => out.add(t + ': ' + h.textContent.slice(0, 40))); r(); }); o.observe(document.body); })); }
      return [...out]; }""", TABS)
    assert not late, f"drawn in full first, then shortened under the finger: {late}"


@pytest.mark.parametrize("enter", ["scrFloat(true)", "scrFloat(true);scrMinimise()"], ids=["floating", "minimised"])
def test_the_page_scrolls_clear_of_the_floating_screen(phone, enter):
    got = phone.evaluate("""async enter => { go('screen'); (new Function(enter))(); go('media');
      await new Promise(r => setTimeout(r, 250)); const m = $('main'); m.scrollTop = 1e6;
      await new Promise(r => setTimeout(r, 50));
      const last = [...document.querySelectorAll('.view.on button')].filter(b => b.offsetParent).pop().getBoundingClientRect();
      const f = $('scrFloat').getBoundingClientRect(); return {last: last.bottom, float: f.top}; }""", enter)
    assert got["last"] <= got["float"], f"the last button stays under the floating screen: {got}"

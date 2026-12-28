"""docs/DESIGN_REVIEW.md's rules, checked on what is rendered - every tab, at the owner's iPhone SE, with a board in
daily use (macros, a vault password, saved PCs). Owner 2026-12-18: "visually appealing ... doesn't look like AI slop".
A rule here fails on the thing a person would see, named, so a new screen cannot bring the old habits back."""
import pytest

from support.board_sim import BoardSim
from support.ui import Dashboard

pytestmark = pytest.mark.ui
VIEWS = ["pad", "screen", "keys", "short", "ai", "media", "power", "setup", "minis"]

LOOK = r"""() => {
  const vis = e => { const r = e.getBoundingClientRect(), s = getComputedStyle(e);
    return r.width > 0 && r.height > 0 && s.visibility !== 'hidden' && s.display !== 'none' && !e.closest('[hidden]'); };
  const inSheet = e => !!e.closest('#sheet');
  const rgb = c => (c.match(/[\d.]+/g) || []).map(Number);
  const name = e => (e.getAttribute('aria-label') || e.textContent || e.placeholder || e.id || '').trim().replace(/\s+/g, ' ').slice(0, 50);
  const out = {green: [], redFilled: [], twoPrimaries: [], walls: [], internals: [], cut: [], placeholderCut: []};
  const view = document.querySelector('.view.on') || document.querySelector('.view:not([hidden])') || document.body;
  const btns = [...view.querySelectorAll('button, .btn')].filter(vis).filter(b => !inSheet(b));
  for (const b of btns) {
    const [r, g, bl, a = 1] = rgb(getComputedStyle(b).backgroundColor);
    const img = getComputedStyle(b).backgroundImage;
    if (a > 0.5 && g > 150 && r < 120 && bl < 190 && Math.abs(g - bl) > 30) out.green.push(name(b));
    if (img.includes('15, 155, 108') || img.includes('34, 211, 154')) out.green.push(name(b));
    if (a > 0.5 && r > 180 && g < 110 && bl < 110) out.redFilled.push(name(b));
  }
  for (const c of view.querySelectorAll('.card')) {
    if (!vis(c)) continue;
    const p = [...c.querySelectorAll('.btn.pri, .btn.ok')].filter(vis).filter(b => b.closest('.card') === c);
    if (p.length > 1) out.twoPrimaries.push((c.querySelector('h2') || {}).textContent + ': ' + p.map(name).join(' / '));
  }
  for (const h of view.querySelectorAll('.hint, p')) {
    if (!vis(h) || inSheet(h)) continue;
    const lh = parseFloat(getComputedStyle(h).lineHeight) || 18;
    if (h.getBoundingClientRect().height > lh * 3.5) out.walls.push(name(h) + ' (' + Math.round(h.getBoundingClientRect().height / lh) + ' lines)');
  }
  const txt = view.innerText;
  for (const w of ['SET_IDLE', 'indices ', 'string reads', 'lock-key reports']) if (txt.includes(w)) out.internals.push(w);
  for (const e of view.querySelectorAll('*')) {
    if (!vis(e) || inSheet(e) || e.children.length > 2) continue;
    const s = getComputedStyle(e);
    if (s.textOverflow === 'ellipsis' && e.scrollWidth > e.clientWidth + 1) out.cut.push(name(e));
  }
  const cv = document.createElement('canvas').getContext('2d');
  for (const i of view.querySelectorAll('input[placeholder], textarea[placeholder]')) {
    if (!vis(i) || inSheet(i) || i.value) continue;
    const s = getComputedStyle(i);
    cv.font = s.fontSize + ' ' + s.fontFamily;
    const room = i.clientWidth - parseFloat(s.paddingLeft) - parseFloat(s.paddingRight);
    if (cv.measureText(i.placeholder).width > room + 1) out.placeholderCut.push(i.placeholder);
  }
  return out;
}"""


@pytest.fixture(scope="module")
def tour(browser):
    sim = BoardSim()
    sim.macros.update({0: {"name": "Open Photos", "steps": ["type:Photos"]}, 1: {"name": "Lock & sleep", "steps": []},
                       2: {"name": "Morning standup notes", "steps": []}, 3: {"name": "Zoom: mute / unmute", "steps": []}})
    sim.pcs.update({0: {"name": "Studio Mac", "os": "macos", "password": "x"},
                    1: {"name": "Office PC (Windows 11)", "os": "windows", "password": "y"}})
    sim.vault[0] = {"label": "Work laptop", "type": "password", "secret": "z"}
    ui = Dashboard(browser, sim, device="iPhone SE").open()
    seen = {}
    try:
        for v in VIEWS:
            ui.page.evaluate(f"go('{v}')")
            ui.idle(400)
            seen[v] = ui.page.evaluate(LOOK)
    finally:
        ui.close()
    return seen


RULES = {
    "green": "Rule 1: green is a status, never a button",
    "redFilled": "Rule 1: filled red only in the sheet that confirms it",
    "twoPrimaries": "Rule 1: one filled accent action per card",
    "walls": "Rule 2: one short line of help; the reasoning behind More",
    "internals": "Rule 3: internals behind Technical details",
    "cut": "Rule 4: nothing a person needs is cut off",
    "placeholderCut": "Rule 4: placeholders fit their field",
}


@pytest.mark.parametrize("rule", list(RULES))
def test_every_tab_follows_the_design_rules(tour, rule):
    bad = {v: r[rule] for v, r in tour.items() if r[rule]}
    assert not bad, f"{RULES[rule]} (docs/DESIGN_REVIEW.md) - " + "; ".join(f"{v}: {x}" for v, x in bad.items())


def test_a_notice_has_no_coloured_edge_and_room_to_breathe(browser):
    """Owner, 2026-12-23: a stripe down one side of a notice "looks pure AI design". The colour is in the round seal."""
    from support import responsive as R, responsive_run as RR
    vp = next(d for d in R.devices() if (d.w, d.h) == (360, 628))
    ctx, page, _sim, errors = RR.open_page(browser, vp)
    try:
        for kind in ("ok", "bad", "info", "warn"):
            got = page.evaluate("""k => { document.getElementById('toasts').innerHTML = '';
              toast('SANTHOSH\\u2019s MacBook Pro wants to share its screen with this phone now', k);
              const t = document.querySelector('.toast'), c = getComputedStyle(t), s = t.querySelector('span'),
                    b = t.getBoundingClientRect(), x = s.getBoundingClientRect(), i = t.querySelector('.seal').getBoundingClientRect();
              return {edges: new Set(['Left','Right','Top','Bottom'].map(e => c['border'+e+'Width'] + c['border'+e+'Color'])).size,
                      radius: parseFloat(c.borderTopLeftRadius), right: b.right - x.right, gap: x.left - i.right,
                      font: parseFloat(getComputedStyle(s).fontSize), inside: b.left >= 0 && b.right <= innerWidth,
                      cut: s.scrollWidth > s.clientWidth + 1}; }""", kind)
            assert got["edges"] == 1, f"{kind}: one edge differs from the others"
            assert got["radius"] >= 20 and got["right"] >= 16 and got["gap"] >= 10 and got["font"] >= 14, (kind, got)
            assert got["inside"] and not got["cut"], (kind, got)
    finally:
        ctx.close()
    assert not errors, errors

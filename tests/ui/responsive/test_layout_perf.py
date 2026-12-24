"""How fast the dashboard lays itself out, on the screens people use.

Measured in the page with Chromium's clock, on four profiles - a phone with its
CPU slowed four times (a mid-range Android, roughly), a tablet slowed twice, a
1080p desktop and a 4K display. Each number is the median of several tries.

Two limits apply to every number:
  - a budget a person would notice (100 ms feels instant; a rotation may take
    a little longer; load includes connecting to the board), and
  - a baseline per OS in tests/golden/ui_responsive_perf.<os>.json: slower than
    REGRESSION x baseline (and by more than NOISE_MS) fails, so a change that
    makes the layout twice as expensive is caught long before it is noticed.

The table is written to tests/.reports/responsive_perf.md.
"""
import json
import platform
import statistics

import pytest

from support import paths, responsive as R, responsive_run as RR

# One profile at a time, never alongside each other: they share the GPU.
# timing: run.py runs these after the parallel phase, alone - with three other
# workers driving Chromium they measured 2-2.6x slower and failed on load alone.
pytestmark = [pytest.mark.ui, pytest.mark.timing, pytest.mark.xdist_group("ui-perf")]

PROFILES = {
    "phone (4x slower CPU)": (R.Viewport("iPhone 14", 390, 844, True, 3, (47, 0, 34, 0)), 4),
    "tablet (2x slower CPU)": (R.Viewport("iPad Air", 820, 1180, True, 2), 2),
    "desktop 1080p": (R.Viewport("1080p", 1920, 1080), 1),
    "display 4K": (R.Viewport("4K", 3840, 2160), 1),
}
# Main-thread work (script + style + layout, as Chromium accounts it), in ms. It
# barely moves when other tests share the machine, where wall time can triple.
BUDGET_MS = {"load (work)": 400, "tab switch, slowest (work)": 60, "keyboard deck (work)": 60,
             "fullscreen pad (work)": 80, "sheet (work)": 60, "rotate (work)": 120, "all tabs (work)": 300}
CLS_BUDGET = 0.1
REGRESSION, NOISE_MS = 2.0, 20
TRIES = 5
# Committed for macOS only: it always runs on the same Mac. Linux runs on
# machines of very different speed (a VM, GitHub's runners - 2.4x apart, which a
# baseline recorded on one failed on the other), so there it is the budgets
# above that apply, and each run records its own baseline in its workspace.
BASE = paths.GOLDEN / f"ui_responsive_perf.{platform.system().lower()}.json"

PAINTED = "() => new Promise(r => requestAnimationFrame(() => setTimeout(r, 0)))"
TIME = """async (code) => {
  const t = performance.now();
  // As a task of the page's own: Chromium does not count script the debugger runs, so 45 ms of JavaScript added to a
  // tab switch went unseen (2026-12-23) - only its layout was ever measured.
  await new Promise(r => setTimeout(() => { (new Function(code))(); r(); }, 0));
  await new Promise(r => requestAnimationFrame(() => setTimeout(r, 0)));
  return performance.now() - t;
}"""


WORK = ("ScriptDuration", "LayoutDuration", "RecalcStyleDuration")


def _metrics(cdp):
    return {x["name"]: x["value"] for x in cdp.send("Performance.getMetrics")["metrics"]}


def _work(m0, m1):
    return 1000 * sum(m1[k] - m0[k] for k in WORK)


# How fast is this machine? The same fixed page, laid out under the same throttle, next to every measurement. GitHub's
# runners differ enough that one page (what shipped as v4.8.1) took 66 ms on one and passed 60 ms on another the same
# day. The budgets are milliseconds on the Mac these were measured on (REFERENCE_MS, by throttle); a slower machine's
# results are divided by how much slower it laid out this page. A faster one gets nothing extra.
REFERENCE_MS = {1: 10.3, 2: 21.0, 4: 40.0}
CALIBRATE = """() => { const d = document.createElement('div'); d.style.cssText = 'position:absolute;left:0;top:0;width:340px';
  let h = ''; for (let i = 0; i < 700; i++) h += '<div style="display:flex;gap:6px;padding:4px"><b>Row ' + i +
    '</b><span>some words that wrap over a line or two on a phone</span><i>end</i></div>';
  d.innerHTML = h; document.body.appendChild(d); const v = d.offsetHeight; d.remove(); return v; }"""


def _slower(cdp, page, slow):
    """1.0 on the reference Mac or a faster machine; 2.0 on one half as fast."""
    took = []
    for _ in range(3):
        m0 = _metrics(cdp)
        page.evaluate(CALIBRATE)
        took.append(_work(m0, _metrics(cdp)))
    return max(1.0, statistics.median(took) / REFERENCE_MS[slow]), statistics.median(took)


def _measure(browser, vp, slow):
    runs, wall, cls, fcp, machine = {k: [] for k in BUDGET_MS}, {}, [], [], []
    for _ in range(TRIES):
        ctx, page, sim, errs = RR.open_page(browser, vp)
        cdp = ctx.new_cdp_session(page)
        cdp.send("Performance.enable")
        try:
            cdp.send("Emulation.setCPUThrottlingRate", {"rate": slow})     # as slow as the device, from here on

            def act(key, code):
                m0 = _metrics(cdp)
                w = page.evaluate(TIME, code)
                runs[key].append(_work(m0, _metrics(cdp)))
                wall.setdefault(key.replace("(work)", "(wall)"), []).append(w)

            m0 = _metrics(cdp)
            page.reload()
            page.wait_for_function("() => document.getElementById('ltext').textContent === 'live'", timeout=15000)
            page.evaluate(PAINTED)
            runs["load (work)"].append(_work(m0, _metrics(cdp)))
            wall.setdefault("load to connected (wall)", []).append(page.evaluate("performance.now()"))
            p = page.evaluate("() => (performance.getEntriesByName('first-contentful-paint')[0] || {}).startTime ?? null")
            if p:
                fcp.append(p)
            cls.append(page.evaluate("""() => new Promise(r => { let s = 0;
                new PerformanceObserver(l => l.getEntries().forEach(e => { if (!e.hadRecentInput) s += e.value; }))
                  .observe({type: 'layout-shift', buffered: true});
                setTimeout(() => r(s), 50); })"""))

            m0 = _metrics(cdp)
            per = []
            for v in RR.VIEWS:
                a = _metrics(cdp)
                page.evaluate(TIME, f"go('{v}')")
                per.append(_work(a, _metrics(cdp)))
            runs["tab switch, slowest (work)"].append(max(per))
            runs["all tabs (work)"].append(_work(m0, _metrics(cdp)))
            page.evaluate("go('pad')")
            act("keyboard deck (work)", "$('btnDeck').click()")
            page.evaluate(TIME, "$('btnDeck').click()")
            act("fullscreen pad (work)", "$('btnFs').click()")
            page.evaluate(TIME, "$('btnFsExitTop').click()")
            act("sheet (work)", "showHelp()")
            page.evaluate("closeSheet()")
            m0 = _metrics(cdp)
            page.set_viewport_size({"width": vp.h, "height": vp.w})
            page.evaluate(PAINTED)
            runs["rotate (work)"].append(_work(m0, _metrics(cdp)))
            machine.append(_slower(cdp, page, slow))       # last: it must not disturb what it is there to judge
            page.set_viewport_size({"width": vp.w, "height": vp.h})
        finally:
            ctx.close()
    slower = statistics.median(m[0] for m in machine)
    out = {k: round(statistics.median(v) / slower, 1) for k, v in runs.items()}
    out["reference page (raw)"] = round(statistics.median(m[1] for m in machine), 1)
    out["this machine, times slower"] = round(slower, 2)
    out.update({k: round(statistics.median(v), 1) for k, v in wall.items()})
    out["first paint (wall)"] = round(statistics.median(fcp), 1) if fcp else "n/a"
    out["layout shift on load"] = round(max(cls), 3)
    return out


def _report(results):
    keys = list(BUDGET_MS) + sorted({k for r in results.values() for k in r if "(wall)" in k}) + ["layout shift on load", "reference page (raw)", "this machine, times slower"]
    md = ["# Dashboard layout performance", "",
          f"Median of {TRIES} tries. Budgets apply to main-thread work: " +
          ", ".join(f"{k} {v} ms" for k, v in BUDGET_MS.items()) + f", layout shift {CLS_BUDGET}. "
          "Wall times are shown for reference; they move with whatever else the machine is doing.", "",
          "| | " + " | ".join(results) + " |", "|---|" + "---|" * len(results)]
    for k in keys:
        md.append(f"| {k} | " + " | ".join(str(r.get(k, "")) for r in results.values()) + " |")
    (paths.REPORTS / "responsive_perf.md").write_text("\n".join(md) + "\n", encoding="utf-8")


def _problems(got, base):
    out = [f"{k}: {got[k]} ms, budget {b} ms" for k, b in BUDGET_MS.items() if got[k] > b]
    if got["layout shift on load"] > CLS_BUDGET:
        out.append(f"layout shift on load {got['layout shift on load']}, budget {CLS_BUDGET}")
    out += [f"{k}: {got[k]} ms, was {b} ms - more than {REGRESSION}x slower" for k, b in base.items()
            if k in BUDGET_MS and got[k] > b * REGRESSION and got[k] - b > NOISE_MS]
    return out


def _confirmed(first, second):
    """A page that became slower is slow both times; a computer that was busy for a moment is not (37.8 ms once in
    a run of 2 h 43 min, 2026-12-24, and in none of the three runs after it). Only the times are taken from the better
    measurement: a layout that jumped once did jump."""
    return {**second, **{k: min(first[k], second[k]) for k in BUDGET_MS},
            "layout shift on load": max(first["layout shift on load"], second["layout shift on load"])}


def test_a_slow_moment_is_measured_again_and_a_slow_page_still_fails():
    base = {k: 17.4 for k in BUDGET_MS}
    fine = {**base, "layout shift on load": 0.0}
    key = "tab switch, slowest (work)"
    slow = {**fine, key: 37.8}
    assert _problems(slow, base) and not _problems(_confirmed(slow, fine), base)
    assert _problems(_confirmed(slow, slow), base), "slower both times is a slower page"
    assert _problems(_confirmed({**fine, key: 61}, {**fine, key: 61}), {}), "the budget holds without a baseline"
    assert _problems(_confirmed({**fine, "layout shift on load": 0.5}, fine), base), "a jump is never measured away"


@pytest.mark.parametrize("profile", list(PROFILES))
def test_layout_is_fast_enough(browser, profile, request):
    vp, slow = PROFILES[profile]
    base = json.loads(BASE.read_text(encoding="utf-8")) if BASE.exists() else {}
    got = _measure(browser, vp, slow)
    if _problems(got, base.get(profile, {})):
        got = _confirmed(got, _measure(browser, vp, slow))
    part = paths.REPORTS / "responsive_perf"
    part.mkdir(parents=True, exist_ok=True)
    (part / f"{profile.split()[0]}.json").write_text(json.dumps({profile: got}), encoding="utf-8")
    _report({k: v for f in sorted(part.glob("*.json")) for k, v in json.loads(f.read_text(encoding="utf-8")).items()})

    if request.config.getoption("--update-golden") or profile not in base:
        base[profile] = got
        BASE.write_text(json.dumps(base, indent=1, sort_keys=True) + "\n", encoding="utf-8")
    problems = _problems(got, base[profile])
    assert not problems, f"{profile}:\n  " + "\n  ".join(problems)

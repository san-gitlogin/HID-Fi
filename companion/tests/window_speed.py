"""How fast the Companion's page is with many Minis, in WebKit (the Mac's engine) and Chromium (Windows').

    cargo run --release -p hidfi-companion --example window_bench 47 1000 5000 DIR
    python3 companion/tests/window_speed.py DIR [picture-dir]

For each number: the first draw (until the picture is there), drawing the same again, one Mini changing, one key in the search."""
import json, pathlib, sys
from playwright.sync_api import sync_playwright

ROOT = pathlib.Path(__file__).resolve().parents[1]
PAGE = (ROOT / "crates/hidfi-companion/src/window.html").read_text()
JS = """async m => {
  const shown = () => new Promise(r => requestAnimationFrame(() => setTimeout(r, 0)));
  const time = async f => { const t = performance.now(); f(); document.body.offsetHeight; await shown(); return Math.round((performance.now() - t) * 10) / 10; };
  const med = async f => { const a = []; for (let i = 0; i < 5; i++) a.push(await time(() => f(i))); return a.sort((x, y) => x - y)[2]; };
  const out = {first: await time(() => window.render(m))};
  out.same = await med(() => window.render(m));
  out.one = await med(i => { const c = structuredClone(m); c.minis.nodes[0].minutes = 100 + i; window.render(c); });
  const f = document.getElementById('mfind');
  if (f && !f.hidden) out.search = await med(i => { f.value = 'mini 1'.slice(0, 2 + i); f.dispatchEvent(new Event('input', {bubbles: true})); });
  out.elements = document.querySelectorAll('*').length;
  return out; }"""
d = pathlib.Path(sys.argv[1])
pics = pathlib.Path(sys.argv[2]) if len(sys.argv) > 2 else None
with sync_playwright() as p:
    for engine in ("webkit", "chromium"):
        b = getattr(p, engine).launch()
        for f in sorted(d.glob("*.json"), key=lambda f: int(f.stem)):
            g = b.new_page(viewport={"width": 920, "height": 680})
            g.add_init_script("window.ipc={postMessage(){}}")
            g.route("http://localhost/w", lambda r: r.fulfill(status=200, content_type="text/html; charset=utf-8", body=PAGE))
            g.goto("http://localhost/w")
            print(engine, f.stem, "Minis:", json.dumps(g.evaluate(JS, json.loads(f.read_text()))), flush=True)
            if pics and engine == "webkit":
                g.screenshot(path=str(pics / f"{f.stem}.png"))
            g.close()
        b.close()

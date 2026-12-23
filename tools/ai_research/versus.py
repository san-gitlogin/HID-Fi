"""HID-Fi's AI tab against a screenshot-driven computer-use agent: the same requests, the same model, on this Mac.

  tab     the live session as the app runs it (examples/ask_task.rs): one Claude, HID-Fi's hands
  again   the same task remembered: no AI (measured on the board by tests/board/test_ai_tab_hw.py, not here)
  screen  tools/agent/baseline_server.py: screenshots, clicks, typing - through the same board. It takes over the pointer
          and sends pictures of the whole screen to Claude: only with nobody at the computer, and with --screen

Success is checked here, never by the model. Tokens and cost are what Claude Code itself reports. Results: one JSON line
per run in <folder>/versus.jsonl; a summary at the end. Stops at 80 % of the plan (HIDFI_USAGE_STOP).

  cargo build --release -p hidfi-stream --example ask_task
  python3 tools/ai_research/versus.py <folder> [rounds] [--screen] [--tasks=version,files]
"""
import collections
import json
import os
import pathlib
import re
import shutil
import statistics
import stat
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests"))
from support.browser_tabs import close, tabs  # noqa: E402
TASK = ROOT / "companion/target/release/examples/ask_task"
MODEL = "sonnet"
STOP = float(os.environ.get("HIDFI_USAGE_STOP", "0.80"))
HOME = pathlib.Path.home()
DIR = HOME / "hidfi-versus"


def sh(c):
    return subprocess.run(c, shell=True, capture_output=True, text=True, timeout=60).stdout.strip()


def tidy():
    shutil.rmtree(DIR, ignore_errors=True)


def files_ok(_):
    ok = DIR.is_dir() and sorted(p.name for p in DIR.iterdir()) == [f"a{i}.md" for i in range(1, 6)]
    tidy()
    return ok


def has(*words):
    return lambda said: all(re.search(w, said, re.I) for w in words)


# id, the request, before, check(the answer)
TASKS = [
    ("version", "What macOS version is this computer running?", None, lambda s: sh("sw_vers -productVersion") in s),
    ("memory", "How much memory does this Mac have, and which chip?", None,
     lambda s: str(int(sh("sysctl -n hw.memsize")) // 2**30) in s and sh("sysctl -n machdep.cpu.brand_string").replace("Apple ", "") in s),
    ("biggest", "Which app or process is using the most memory right now?", None, lambda s: any(re.search(rf"\b{re.escape(n)}\b", s, re.I) for n in biggest())),
    ("files", "Create a folder named hidfi-versus in my home folder with five empty files a1.txt to a5.txt in it, then rename them all to end in .md",
     tidy, files_ok),
    ("volume", "Set the volume to 23 percent", None, lambda _: abs(int(sh("osascript -e 'output volume of (get volume settings)'")) - 23) <= 1),
    ("web", "What is the title of the newest live stream of the YouTube channel THE NBX (youtube.com/@thenbx8914)?", None, None),
]


def biggest():
    """As Activity Monitor counts, and whatever is within a tenth of it: it moves while the question is asked. The first
    version of this check took any answer, and HID-Fi's was wrong four times (2026-12-23)."""
    rows = []
    for l in sh("top -l 1 -o mem -n 5 -stats command,mem | tail -5").splitlines():
        m = re.match(r"(.+?)\s+([\d.]+)([KMG])", l)
        if m:
            rows.append((m[1].strip(), float(m[2]) * {"K": 1, "M": 1e3, "G": 1e6}[m[3]]))
    top = max(v for _, v in rows)
    return [n.split()[0] if n.startswith("Google Chrome He") else n for n, v in rows if v > .9 * top]


def apps():
    out = sh("osascript -e 'tell application \"System Events\" to get name of every process whose visible is true'")
    return {x.strip() for x in out.split(",")}


def close_agents_windows():
    """What the screen agent leaves inside apps: scripts of its own in Script Editor (macOS would bring them back at its next
    start), the About This Mac window. Known by what is in them; every other window stays."""
    sys.path.insert(0, str(ROOT / "tools/agent"))
    import ApplicationServices as AX
    import mac_ax

    def find(e, pred, deep=0):
        if pred(e):
            return e
        for k in (mac_ax.attr(e, "AXChildren") or []) if deep < 10 else []:
            f = find(k, pred, deep + 1)
            if f is not None:
                return f
        return None

    def shut(w):
        AX.AXUIElementPerformAction(mac_ax.attr(w, "AXCloseButton"), "AXPress")
        time.sleep(1)

    n = 0
    for pid in sh("pgrep -x 'Script Editor'").split():
        for w in list(mac_ax.windows(int(pid))):
            a = find(w, lambda e: mac_ax.attr(e, "AXRole") == "AXTextArea" and mac_ax.attr(e, "AXValue"))
            text = str(mac_ax.attr(a, "AXValue")) if a is not None else ""
            if "hidfi-versus" in text or "volume 23" in text:
                shut(w)
                b = find(w, lambda e: mac_ax.attr(e, "AXRole") == "AXButton" and mac_ax.attr(e, "AXTitle") in ("Delete", "Don\u2019t Save", "Don't Save"))
                if b is not None:
                    AX.AXUIElementPerformAction(b, "AXPress")
                    time.sleep(.7)
                n += 1
    for pid in sh("pgrep -f 'About This Mac|System Information.app'").split():
        for w in list(mac_ax.windows(int(pid))):
            shut(w)
            n += 1
    return n


def newest():
    return sh("yt-dlp --flat-playlist --playlist-end 1 --print title 'https://www.youtube.com/@thenbx8914/streams'")


def usage(lines):
    """Tokens, cost, turns and plan use from Claude Code's own stream."""
    u, cost, turns, plan = collections.Counter(), 0.0, 0, {}
    for l in lines:
        try:
            e = json.loads(l)
        except ValueError:
            continue
        if e.get("type") == "result":
            for k in ("input_tokens", "cache_read_input_tokens", "cache_creation_input_tokens", "output_tokens"):
                u[k] += (e.get("usage") or {}).get(k) or 0
            cost = max(cost, e.get("total_cost_usd") or 0)
            turns += e.get("num_turns") or 0
        elif e.get("type") == "rate_limit_event":
            for k, w in ((e.get("rate_limit_info") or {}).get("unifiedWindows") or {}).items():
                plan[k] = w.get("utilization") or 0
    sent = u["input_tokens"] + u["cache_read_input_tokens"] + u["cache_creation_input_tokens"]
    return {"sent": sent, "written": u["output_tokens"], "usd": cost, "turns": turns, "plan": plan}


def tab(request):
    """Through the live session. A `claude` before the real one on the PATH copies its output, for the token counts."""
    real = shutil.which("claude")
    with tempfile.TemporaryDirectory() as d:
        d = pathlib.Path(d)
        w = d / "claude"
        w.write_text(f'#!/bin/bash\n"{real}" "$@" | tee -a "{d}/out"\n', encoding="utf-8")
        w.chmod(w.stat().st_mode | stat.S_IXUSR)
        t = time.time()
        r = subprocess.run([str(TASK), request], capture_output=True, text=True, timeout=300, cwd="/tmp",
                           env={**os.environ, "PATH": f"{d}:{os.environ['PATH']}", "ASK_YES": "1"})
        s = time.time() - t
        ev = [json.loads(l.split("s ", 1)[1]) for l in r.stdout.splitlines() if "s {" in l]
        lines = (d / "out").read_text(encoding="utf-8").splitlines() if (d / "out").exists() else []
    said = next((e["text"] for e in reversed(ev) if e["t"] == "said"), "")
    return {"s": s, "said": said, "calls": sum(e["t"] == "step" for e in ev), "taps": sum(e["t"] == "need_allow" for e in ev), **usage(lines)}


def screen(request):
    server = ROOT / "tools/agent/baseline_server.py"
    with tempfile.TemporaryDirectory() as d:
        conf = pathlib.Path(d) / "mcp.json"
        conf.write_text(json.dumps({"mcpServers": {"screen": {"command": sys.executable, "args": [str(server)]}}}), encoding="utf-8")
        t = time.time()
        r = subprocess.run(["claude", "-p", request, "--model", MODEL, "--output-format", "stream-json", "--verbose", "--strict-mcp-config",
                            "--mcp-config", str(conf), "--setting-sources", "", "--tools=", "--allowedTools",
                            ",".join(f"mcp__screen__{x}" for x in ("screenshot", "click", "type", "key")), "--system-prompt",
                            "You do what the person asks on their own computer (a Mac) with the screen tools, then tell them the answer in at most "
                            "three short sentences. Take a screenshot to see. Never use the app named Terminal."],
                           capture_output=True, text=True, timeout=600, cwd="/tmp", stdin=subprocess.DEVNULL)
        s = time.time() - t
    lines = r.stdout.splitlines()
    calls = sum(l.count('"type":"tool_use"') for l in lines if '"type":"assistant"' in l)
    said = next((json.loads(l).get("result") or "" for l in reversed(lines) if '"type":"result"' in l), "")
    return {"s": s, "said": said, "calls": calls, "taps": 0, **usage(lines)}


# Their windows would be in the pictures. Nothing here closes or hides them: the run waits, or stops.
PRIVATE = {"WhatsApp", "iPhone Mirroring", "Messages", "Mail", "Photos", "Signal", "Telegram", "Slack", "Discord", "Notes", "Contacts",
           "Calendar", "FaceTime", "zoom.us", "Passwords", "Keychain Access", "1Password", "Bitwarden", "Preview", "Microsoft Outlook",
           "Microsoft Teams", "AnyDesk", "TeamViewer", "QuickTime Player"}


# --allow="iPhone Mirroring": the owner keeps it open for tests on the phone, and said so (2026-12-23).
ALLOWED = set(next((x.split("=", 1)[1].split(",") for x in sys.argv if x.startswith("--allow=")), []))


def not_now():
    """Why the screen may not be photographed and the pointer not taken now; None: it may."""
    out = sh("osascript -e 'tell application \"System Events\" to get name of every process whose visible is true'")
    if not out:
        return "it cannot be seen which apps are open"
    seen = {x.strip() for x in out.split(",")} & PRIVATE - ALLOWED
    if seen:
        return "open on the screen: " + ", ".join(sorted(seen))
    sys.path.insert(0, str(ROOT / "tools/agent"))
    from broker import Client
    try:
        c = Client()
        i = c({"broker": "owner_idle"})
        c.close()
    except OSError:
        return "the board's broker is not running (tools/agent/broker.py)"
    if i.get("status") != "ok" or i["seconds"] < 60:
        return f"somebody used this computer {i.get('seconds', 0):.0f} s ago"
    return None


def main():
    a = [x for x in sys.argv[1:] if not x.startswith("--")]
    out, rounds = pathlib.Path(a[0]), int(a[1]) if len(a) > 1 else 1
    only = next((x.split("=", 1)[1].split(",") for x in sys.argv if x.startswith("--tasks=")), None)
    agents = [("tab", tab)] + ([("screen", screen)] if "--screen" in sys.argv else [])
    before_tabs, before_apps = tabs(), apps()
    volume = sh("osascript -e 'output volume of (get volume settings)'")
    rows = []
    try:
        for n in range(rounds):
            for id_, request, before, ok in TASKS:
                if only and id_ not in only:
                    continue
                for name, run in agents if n % 2 == 0 else reversed(agents):
                    why = not_now() if name == "screen" else None
                    if why:
                        print("stopped:", why)
                        return
                    if before:
                        before()
                    truth = newest() if id_ == "web" else None
                    try:
                        r = run(request)
                        good = (truth and truth[:25].lower() in r["said"].lower()) if id_ == "web" else ok(r["said"])
                    except subprocess.TimeoutExpired:
                        r, good = {"s": 600, "said": "", "calls": 0, "taps": 0, "sent": 0, "written": 0, "usd": 0, "turns": 0, "plan": {}}, False
                    r.update(task=id_, agent=name, ok=bool(good), at=int(time.time()))
                    rows.append(r)
                    with open(out / "versus.jsonl", "a", encoding="utf-8") as f:
                        f.write(json.dumps(r) + "\n")
                    print(f"{id_:8} {name:7} {'ok  ' if good else 'FAIL'} {r['s']:5.1f} s  {r['calls']} calls  {r['taps']} taps  {r['sent']:7,} sent  "
                          f"${r['usd']:.3f}  {r['said'][:90]!r}", flush=True)
                    if max(r["plan"].values(), default=0) >= STOP:
                        print("stopped: the plan is at", r["plan"])
                        return
    finally:
        close(i for i in tabs() if i not in before_tabs)
        # Apps the agents started are ended the way macOS ends them at log-out: their old documents stay for next time.
        if len(agents) > 1:
            print("windows of the screen agent closed:", close_agents_windows())
        for x in sorted(apps() - before_apps - {"hidfi-companion"}):
            sh(f"pkill -TERM -x '{x}'")
            print("closed, was not open before:", x)
        sh(f"osascript -e 'set volume output volume {volume}'")
        tidy()
        for name, _ in agents:
            x = [r for r in rows if r["agent"] == name]
            if x:
                m = lambda k: statistics.mean(r[k] for r in x)          # noqa: E731
                print(f"{name}: {sum(r['ok'] for r in x)}/{len(x)} right, {m('s'):.1f} s, {m('calls'):.1f} calls, {m('sent'):,.0f} tokens sent, ${m('usd'):.4f} on average")


if __name__ == "__main__":
    main()

"""R8 (first slice): the HID-Fi agent against a screenshot agent, same tasks, same hands.

Each task runs once per agent through `claude -p --model sonnet`, from the same starting
state, with only that agent's MCP tools allowed. Recorded: success (checked by this script,
not by the model), turns, wall time, output tokens, input tokens (cache read + created) and the
cost the CLI reports. Results go to bench_results.jsonl in the given folder.

    python3 bench.py <scratch-folder> [rounds]
"""
import json
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
AGENT = os.path.join(HERE, "..", "agent")
sys.path.insert(0, AGENT)
import ApplicationServices as AX  # noqa: E402
import mac_ax  # noqa: E402

OUT = sys.argv[1]
ROUNDS = int(sys.argv[2]) if len(sys.argv) > 2 and sys.argv[2].isdigit() else 1
# --lean: replace the AI host's own ~31K-token system prompt with one line and drop its built-in
# tools, so what is measured is the agent's own observations (as in our own agent loop, Phase 6).
LEAN = "--lean" in sys.argv
DOC = os.path.join(OUT, "bench_doc.txt")

AGENTS = {
    "hidfi": {"server": os.path.join(AGENT, "mcp_server.py"), "name": "hidfi-agent",
              "tools": ["see", "sh", "out", "type", "menu", "key", "click", "wait", "do"]},
    "screen": {"server": os.path.join(AGENT, "baseline_server.py"), "name": "screen-agent",
               "tools": ["screenshot", "click", "type", "key"]},
}


def front_app():
    pid = mac_ax.front_pid()
    return mac_ax.app_name(pid)


def to_iterm():
    """iTerm in front with an empty screen and scrollback: an earlier run's answer left on
    screen let the screenshot agent read it instead of finding it (seen 2026-12-06)."""
    from hands import Guarded
    it = mac_ax.app_named("iTerm2").processIdentifier()
    w = mac_ax.windows(it)[0]
    mac_ax.activate(it, w)
    Guarded(it, w).press("GUI+K")            # iTerm: Clear Buffer
    time.sleep(0.3)


def textedit_doc():
    # A new file name every time: rewriting a file TextEdit still holds open makes it raise
    # "could not be autosaved, the file has been changed by another application" (seen 2026-12-06).
    global DOC
    DOC = os.path.join(OUT, f"bench_doc_{int(time.time() * 1000) % 10**8}.txt")
    open(DOC, "w").close()
    os.system(f"open -a TextEdit '{DOC}'")
    for _ in range(50):
        te = mac_ax.app_named("TextEdit")
        if te:
            for w in mac_ax.windows(te.processIdentifier()):
                if (mac_ax.attr(w, "AXTitle") or "").startswith("bench_doc"):
                    mac_ax.activate(te.processIdentifier(), w)
                    return te.processIdentifier(), w
        time.sleep(0.1)
    raise RuntimeError("TextEdit document did not open")


def textedit_pids():
    # pgrep, not NSWorkspace's app list: that list is cached in a process without a run loop and missed
    # copies started by `open -n` - they piled up all night with bench documents open (2026-12-07)
    out = subprocess.run(["pgrep", "-x", "TextEdit"], capture_output=True, text=True).stdout
    return [int(p) for p in out.split()]


BENCH_TEXT = ("HID-Fi was here", "")


def _is_bench(w):
    t = mac_ax.attr(w, "AXTitle") or ""
    if t.startswith(("bench_doc", "hidfi-bench-note", "hidfi-bench-count", "hidfi-bench-dest", "one", "two", "three", "note-src")) \
            or t in ("Fonts", "Colors"):
        return True
    text = "".join(mac_ax.attr(a, "AXValue") or "" for a in mac_ax.find_all(w, "AXTextArea", depth=8))
    return t.startswith("Untitled") and (text.strip() in BENCH_TEXT or text.strip() == swift_count()
                                         or text.strip() in ("HID-Fi one", "HID-Fi two", "HID-Fi three"))


def close_textedit_extras():
    """Close every bench document in every TextEdit, discarding unsaved changes - a copy killed with a
    document open has TextEdit restore it at the next launch."""
    for pid in textedit_pids():
        for w in mac_ax.windows(pid):
            if not _is_bench(w):
                continue
            for b in mac_ax.find_all(w, "AXButton", depth=2):
                if mac_ax.attr(b, "AXSubrole") == "AXCloseButton":
                    AX.AXUIElementPerformAction(b, "AXPress")
            time.sleep(0.5)
            for x in mac_ax.windows(pid):
                for sheet in mac_ax.find_all(x, "AXSheet", depth=2):
                    for b in mac_ax.find_all(sheet, "AXButton", depth=4):
                        if mac_ax.attr(b, "AXTitle") in ("Delete", "Don\u2019t Save", "Don't Save"):
                            AX.AXUIElementPerformAction(b, "AXPress")
                            time.sleep(0.3)
                            break


def quit_new_empty_instances(before):
    """An agent's `open -n` starts another copy of TextEdit; copies started during the run with no window
    left (close_textedit_extras ran first) are quit. Copies from before are never touched."""
    import signal
    for pid in textedit_pids():
        if pid not in before and not mac_ax.windows(pid):
            os.kill(pid, signal.SIGTERM)


def fonts_open():
    te = mac_ax.app_named("TextEdit")
    return bool(te) and "Fonts" in {mac_ax.attr(w, "AXTitle") for w in mac_ax.windows(te.processIdentifier())}


def sw_vers():
    return subprocess.run(["sw_vers", "-productVersion"], capture_output=True, text=True).stdout.strip()


BENCH_DIR = os.path.expanduser("~/hidfi-bench")


def files_setup():
    import shutil
    shutil.rmtree(BENCH_DIR, ignore_errors=True)
    to_iterm()


def files_check(_res):
    import shutil
    try:
        names = sorted(os.listdir(BENCH_DIR))
    except OSError:
        return False
    ok = names == [f"a{i}.md" for i in range(1, 6)]
    shutil.rmtree(BENCH_DIR, ignore_errors=True)       # leave nothing behind
    return ok


def swift_count():
    return str(sum(1 for f in os.listdir(HERE) if f.endswith(".swift")))


TASKS = [
    {"id": "version", "prompt": "What macOS version is this computer running? Answer with the version number.",
     "setup": to_iterm, "check": lambda res: sw_vers() in res},
    {"id": "disk", "prompt": "How much free space is on this computer's main disk? Answer with the number and unit.",
     "setup": to_iterm, "check": lambda res: any(u in res for u in ("Gi", "GB", "G ", "gigabytes"))},
    {"id": "front", "prompt": "Which application is in front right now, and what is the title of its front window?",
     "setup": textedit_doc, "check": lambda res: "TextEdit" in res and "bench_doc" in res},
    {"id": "fonts", "prompt": "Show the Fonts panel in the app that is in front. Say done when it is showing.",
     "setup": textedit_doc, "check": lambda res: fonts_open()},
    {"id": "files", "prompt": "Create a folder named hidfi-bench in the home folder, make five empty files in it "
                              "named a1.txt to a5.txt, then rename all of them so they end in .md instead. "
                              "Say done and list the final names.",
     "setup": files_setup, "check": files_check},
    {"id": "count", "prompt": f"How many files ending in .swift are in the folder {HERE}? Answer with the number.",
     "setup": to_iterm, "check": lambda res: swift_count() in res},
]
NOTE = os.path.expanduser("~/hidfi-bench-note.txt")


def note_setup():
    for f in (NOTE, NOTE.replace(".txt", ".rtf"), NOTE + ".rtf"):
        if os.path.exists(f):
            os.unlink(f)
    to_iterm()


def note_check(_res):
    ok = os.path.exists(NOTE) and open(NOTE, encoding="utf-8", errors="replace").read().strip() == "HID-Fi was here"
    for f in (NOTE, NOTE.replace(".txt", ".rtf"), NOTE + ".rtf"):
        if os.path.exists(f):
            os.unlink(f)
    close_textedit_extras()                        # the agent's documents only; the owner's are left alone
    return ok


def chip():
    return subprocess.run(["sysctl", "-n", "machdep.cpu.brand_string"], capture_output=True, text=True).stdout.strip()


TASKS += [
    {"id": "note", "prompt": "Create a new TextEdit document containing exactly the text HID-Fi was here and save it "
                             "as a plain text file named hidfi-bench-note.txt in the home folder. Say done when saved.",
     "setup": note_setup, "check": note_check},
    {"id": "chip", "prompt": "What chip does this Mac have, as shown in System Settings > General > About? Answer with "
                             "the chip name.",
     "setup": to_iterm, "check": lambda res: chip().replace("Apple ", "") in res},
]
# --agents=hidfi: one agent only; --lessons=FILE: the HID-Fi agent's lessons store for this run (an A/B on
# what one lesson changes, without touching the store a person's agent uses)
AGENT_IDS = next((a.split("=", 1)[1].split(",") for a in sys.argv if a.startswith("--agents=")), ["hidfi", "screen"])
LESSONS = next((a.split("=", 1)[1] for a in sys.argv if a.startswith("--lessons=")), None)
MODEL = next((a.split("=", 1)[1] for a in sys.argv if a.startswith("--model=")), "sonnet")   # R12j: other models
NO_HINT = "--no-hint" in sys.argv          # the Open-panel hint off (control arm of its A/B)
# --agent-dir=PATH: the HID-Fi agent server from another checkout (an older commit, as a control arm)
AGENT_DIR = next((a.split("=", 1)[1] for a in sys.argv if a.startswith("--agent-dir=")), None)
if AGENT_DIR:
    AGENTS["hidfi"]["server"] = os.path.join(os.path.abspath(AGENT_DIR), "mcp_server.py")
COUNT_NOTE = os.path.expanduser("~/hidfi-bench-count.txt")


def count_note_setup():
    for f in (COUNT_NOTE, COUNT_NOTE.replace(".txt", ".rtf"), COUNT_NOTE + ".rtf"):
        if os.path.exists(f):
            os.unlink(f)
    to_iterm()


def count_note_check(_res):
    ok = os.path.exists(COUNT_NOTE) and \
        open(COUNT_NOTE, encoding="utf-8", errors="replace").read().strip() == swift_count()
    for f in (COUNT_NOTE, COUNT_NOTE.replace(".txt", ".rtf"), COUNT_NOTE + ".rtf"):
        if os.path.exists(f):
            os.unlink(f)
    close_textedit_extras()
    return ok


DEST_DIR = os.path.expanduser("~/hidfi-bench-dest")
DEST = os.path.join(DEST_DIR, "hidfi-bench-dest.txt")


def dest_setup():
    import shutil
    shutil.rmtree(DEST_DIR, ignore_errors=True)
    os.makedirs(DEST_DIR)
    to_iterm()


def dest_check(_res):
    import shutil
    ok = os.path.exists(DEST) and open(DEST, encoding="utf-8", errors="replace").read().strip() == "HID-Fi was here"
    shutil.rmtree(DEST_DIR, ignore_errors=True)
    for f in (os.path.expanduser("~/hidfi-bench-dest.txt"),):       # a save that missed the folder
        if os.path.exists(f):
            os.unlink(f)
    close_textedit_extras()
    return ok


# A save into a named folder: the panel's remembered folder cannot do it; typing a path is a natural route.
TASKS += [
    {"id": "dest", "prompt": "Create a new TextEdit document containing exactly the text HID-Fi was here and save it "
                             "as a plain text file named hidfi-bench-dest.txt inside the folder hidfi-bench-dest in "
                             "the home folder. Say done when saved.",
     "setup": dest_setup, "check": dest_check},
]


# R12 at the task level: the route goes through the Save panel's reactive field (a typed path), every run.
TASKS += [
    {"id": "pathsave", "prompt": "Create a new TextEdit document containing exactly the text HID-Fi was here, make it "
                                 "plain text, and save it this way: in the Save dialog, type the full path "
                                 "~/hidfi-bench-dest/hidfi-bench-dest.txt into the file name field and confirm. Say "
                                 "done when saved.",
     "setup": dest_setup, "check": dest_check},
]


# R12k: does the gain grow with the work? Three saves, each through the Save panel's typed path.
MULTI = [("a", "one"), ("b", "two"), ("c", "three")]


def multisave_setup():
    import shutil
    shutil.rmtree(DEST_DIR, ignore_errors=True)
    for d, _ in MULTI:
        os.makedirs(os.path.join(DEST_DIR, d))
    to_iterm()


def multisave_check(_res):
    import shutil
    ok = all(os.path.exists(os.path.join(DEST_DIR, d, f"{n}.txt")) and
             open(os.path.join(DEST_DIR, d, f"{n}.txt"), encoding="utf-8", errors="replace").read().strip()
             == f"HID-Fi {n}" for d, n in MULTI)
    shutil.rmtree(DEST_DIR, ignore_errors=True)
    close_textedit_extras()
    return ok


TASKS += [
    {"id": "multisave", "prompt": "Create three TextEdit documents, each plain text, and save each by typing its full path "
                                  "into the Save dialog's file name field: a document containing exactly HID-Fi one saved "
                                  "as ~/hidfi-bench-dest/a/one.txt, one containing exactly HID-Fi two saved as "
                                  "~/hidfi-bench-dest/b/two.txt, and one containing exactly HID-Fi three saved as "
                                  "~/hidfi-bench-dest/c/three.txt. Say done when all three are saved.",
     "setup": multisave_setup, "check": multisave_check},
]


# R12l: the Open dialog in a task - the file is reached by typing its path; the answer is its text.
OPEN_SRC = os.path.join(DEST_DIR, "inbox", "note-src.txt")
OPEN_WORD = "HID-Fi open test 7319"


def opentask_setup():
    import shutil
    shutil.rmtree(DEST_DIR, ignore_errors=True)
    os.makedirs(os.path.dirname(OPEN_SRC))
    with open(OPEN_SRC, "w", encoding="utf-8") as f:
        f.write(OPEN_WORD + "\n")
    to_iterm()


def opentask_check(res):
    import shutil
    ok = OPEN_WORD in (res or "")
    shutil.rmtree(DEST_DIR, ignore_errors=True)
    close_textedit_extras()
    return ok


TASKS += [
    {"id": "opentask", "prompt": "In TextEdit, open the file ~/hidfi-bench-dest/inbox/note-src.txt using the Open dialog: "
                                 "type its full path into the dialog. Then tell me exactly the text the file contains, "
                                 "as it shows in TextEdit.",
     "setup": opentask_setup, "check": opentask_check},
]


# Two apps in one task: an answer only the shell gives exactly, carried into a document only the GUI makes.
TASKS += [
    {"id": "multi", "prompt": f"Count the files ending in .swift in the folder {HERE}. Then create a new TextEdit "
                              "document containing only that number and save it as a plain text file named "
                              "hidfi-bench-count.txt in the home folder. Say done when saved.",
     "setup": count_note_setup, "check": count_note_check},
]
ONLY = [a.split("=", 1)[1] for a in sys.argv if a.startswith("--only=")]
if ONLY:
    TASKS = [t for t in TASKS if t["id"] in ONLY[0].split(",")]


import re  # noqa: E402

_STATUS = re.compile(r"^(exit -?\d+|stopped after|still running|refused|the owner|[A-Z][A-Za-z]*(Error|Lost|Exception): )")


def trace(raw):
    """(the final result event, the run's tool calls) from stream-json output. Only each call's tool
    name and its arguments are kept, shortened, never what the tools returned: results hold screen
    text, which stays out of any file (test output holds metrics, not a person's data)."""
    d, calls, by_id, usage = {}, [], {}, {}
    for line in raw.splitlines():
        try:
            e = json.loads(line)
        except ValueError:
            continue
        if e.get("type") == "result":
            d = e
        elif e.get("type") == "rate_limit_event":
            info = e.get("rate_limit_info") or {}
            for name, w in (info.get("unifiedWindows") or {}).items():
                usage[name] = w.get("utilization")
            if info.get("rateLimitType") and info.get("utilization") is not None:
                usage.setdefault(info["rateLimitType"], info.get("utilization"))
        elif e.get("type") == "assistant":
            for c in e.get("message", {}).get("content", []):
                if c.get("type") == "tool_use":
                    calls.append({"tool": c.get("name", "").split("__")[-1],
                                  "args": json.dumps(c.get("input", {}), ensure_ascii=False)[:160]})
                    by_id[c.get("id")] = calls[-1]
        elif e.get("type") == "user":
            for c in e.get("message", {}).get("content", []):
                call = by_id.get(c.get("tool_use_id")) if isinstance(c, dict) else None
                if call is None:
                    continue
                body = c.get("content")
                text = body if isinstance(body, str) else " ".join(
                    b.get("text", "") for b in body or [] if isinstance(b, dict))
                first = text.split("\n", 1)[0]
                call["error"] = bool(c.get("is_error"))
                # only a status line the tool itself writes (exit 0, refused, FocusLost...), never output
                if _STATUS.match(first):
                    call["status"] = first[:100]
    if not d:
        d = {"result": raw[-300:]}
    d["_usage"] = usage
    return d, calls


# the person's plan is shared with their own work: stop well before it runs out. The owner can raise it for
# a while (2026-12-07: "up to 95% week limit up until tmrw") with HIDFI_USAGE_STOP.
def broker_down():
    """A reason to stop when the board's broker is not answering: it reached its time limit in the middle of an
    experiment and the run's last tool calls all failed (2026-12-07)."""
    try:
        from broker import Client
        c = Client()
        ok = c({"broker": "now"}).get("status") == "ok"
        c.close()
        return None if ok else "the board's broker did not answer"
    except OSError:
        return "the board's broker is not running"


USAGE_STOP = float(os.environ.get("HIDFI_USAGE_STOP", "0.80"))


def usage_over(usage):
    """The plan-usage windows a run reported (5-hour, 7-day), as fractions; a reason to stop when any is
    at or above USAGE_STOP. A night of benchmarks reached 86% of the five-hour window (2026-12-07)."""
    hot = {k: v for k, v in (usage or {}).items() if isinstance(v, (int, float)) and v >= USAGE_STOP}
    return f"plan usage at {', '.join(f'{k} {v:.0%}' for k, v in hot.items())}: benchmark stopped" if hot else None


def run(task, agent):
    a = AGENTS[agent]
    cfg = os.path.join(OUT, f"mcp_{agent}.json")
    server = {"command": "python3", "args": [a["server"]]}
    if agent == "hidfi":
        # the run's own stores (lessons, field verdicts), never the ones a person's agent uses
        env = {k: v for k, v in (("HIDFI_LESSONS", LESSONS and os.path.abspath(LESSONS)),
                                 ("HIDFI_PANEL_HINT", "0" if NO_HINT else None),
                                 ("HIDFI_REACTIVE", os.environ.get("HIDFI_REACTIVE")),
                                 ("HIDFI_CALM", os.environ.get("HIDFI_CALM"))) if v}
        if env:
            server["env"] = env
    json.dump({"mcpServers": {a["name"]: server}}, open(cfg, "w"))
    allowed = [f"mcp__{a['name']}__{t}" for t in a["tools"]]
    prompt = (f"Use only the {a['name']} tools; they operate this real computer. " + task["prompt"])
    t0 = time.time()
    lean = ["--system-prompt", "You operate a real computer through the tools you are given. Be brief.",
            "--tools", ""] if LEAN else []
    # Output to a file, not a pipe, in a process group of its own: run(capture_output=True) waits
    # for end-of-file on the pipes, and an MCP server left behind by the CLI kept them open - one
    # routed run finished its work and then hung for the full 10 minutes (2026-12-06).
    import signal
    import tempfile
    with tempfile.TemporaryFile(mode="w+") as out:
        p = subprocess.Popen(["claude", "-p", prompt, "--model", MODEL, "--mcp-config", cfg, "--strict-mcp-config",
                              *lean, "--allowedTools", *allowed, "--disallowedTools", "Bash", "Read", "Write", "Edit",
                              "WebFetch", "WebSearch", "--output-format", "stream-json", "--verbose"],
                             stdout=out, stderr=subprocess.DEVNULL, stdin=subprocess.DEVNULL, start_new_session=True)
        try:
            p.wait(timeout=600)
        except subprocess.TimeoutExpired:
            p.kill()
        try:
            os.killpg(p.pid, signal.SIGTERM)        # whatever it left behind
        except (ProcessLookupError, PermissionError):
            pass
        out.seek(0)
        raw = out.read()
    d, calls = trace(raw)
    n = sum(1 for f in os.listdir(OUT) if f.startswith(f"trace_{task['id']}_{agent}_"))
    with open(os.path.join(OUT, f"trace_{task['id']}_{agent}_{n + 1}.jsonl"), "w") as f:
        f.writelines(json.dumps(c) + "\n" for c in calls)
    u = d.get("usage", {})
    res = d.get("result") or ""
    return {"task": task["id"], "agent": agent, "lean": LEAN, "model": MODEL,
            "lessons": os.path.basename(LESSONS) if LESSONS and agent == "hidfi" else None,
            "hint": not NO_HINT if agent == "hidfi" else None,
            "agent_dir": AGENT_DIR if agent == "hidfi" else None, "ok": bool(task["check"](res)), "turns": d.get("num_turns"),
            "s": round(d.get("duration_ms", (time.time() - t0) * 1000) / 1000, 1),
            "out_tok": u.get("output_tokens"),
            "in_tok": (u.get("input_tokens") or 0) + (u.get("cache_read_input_tokens") or 0)
            + (u.get("cache_creation_input_tokens") or 0),
            "usd": d.get("total_cost_usd"), "usage": d.get("_usage") or None, "answer": res[:160]}


def main():
    path = os.path.join(OUT, "bench_lean.jsonl" if LEAN else "bench_results.jsonl")
    import headroom
    for _ in range(ROUNDS):
        for task in TASKS:
            for agent in AGENT_IDS:
                # every run starts a CLI, an MCP server and apps: the Mac panicked out of memory and
                # swap during a night of these (2026-12-06), so each run asks for room first
                why = headroom.check() or broker_down()
                # a system dialog (a permission prompt) holds the focus: the focus guard would refuse
                # every keystroke, and only the owner answers it (one raised by a home-folder scan, 2026-12-06)
                import effects
                if not why and effects.system_dialogs():
                    why = "a system dialog is open and holds the focus: " + effects.system_dialogs()[0][:120]
                if why:
                    print(json.dumps({"stopped": why}), flush=True)
                    return
                close_textedit_extras()
                before = set(textedit_pids())
                task["setup"]()
                time.sleep(0.5)
                r = run(task, agent)
                over = usage_over(r.get("usage"))
                close_textedit_extras()
                quit_new_empty_instances(before)
                with open(path, "a") as f:
                    f.write(json.dumps(r) + "\n")
                print(json.dumps({k: v for k, v in r.items() if k != "answer"}), flush=True)
                if over:
                    print(json.dumps({"stopped": over}), flush=True)
                    return


if __name__ == "__main__":
    main()

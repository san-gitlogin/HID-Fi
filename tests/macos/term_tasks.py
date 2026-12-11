"""D-24 on macOS: every Mac command in the dashboard's task library, run here in zsh as the board's wrapper runs
it (support.board_sim.term_wrapped, no port: its lines on stdout), and judged: exit 0 and it printed something -
or, for a task given a name that does not exist, a plain "No ..." and a non-zero code.

Never run here: what would lock, sleep, restart or shut down this Mac, empty the person's trash, or raise a
permission prompt (login items ask for Automation). Quit/force-quit get a made-up app name. What could be
private (the clipboard, the public IP) is reported as line counts only, never its text.

    python3 tests/macos/term_tasks.py
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tests"))
from support.board_sim import term_wrapped  # noqa: E402
from support.task_library import tasks  # noqa: E402

SKIP = {"lock": "would lock this Mac", "sleep": "would sleep this Mac", "restart": "would restart this Mac",
        "shutdown": "would shut down this Mac", "trash": "would empty the person's trash",
        "startup": "asks macOS for Automation permission"}
ARGS = {"find": "hidfi-no-such-file-xyz", "quit": "hidfi-no-such-app", "forcequit": "hidfi-no-such-app",
        "whoport": "8080", "svc": "hidfi-no-such-service"}
WANT_FAIL = {"quit", "forcequit"}
PRIVATE = {"clip", "pubip", "ip", "users", "wifi"}


def run(line):
    w = term_wrapped(line, "mac", "NOSUCHBOARD", "tok", close=False)
    r = subprocess.run(["zsh", "-c", w], capture_output=True, text=True, timeout=120, cwd=os.path.expanduser("~"))
    lines = r.stdout.splitlines()
    end = next((ln for ln in lines if ln.startswith("HIDFI-END tok ")), None)
    body = [ln for ln in lines if not ln.startswith(("HIDFI-OUT", "HIDFI-END")) and ln.strip()]
    return (int(end.split()[-1]) if end else None), body


def main():
    fails = 0
    for t in tasks():
        tid = t["id"]
        if "key" in t or "mac" not in t:
            continue
        if tid in SKIP:
            print(f"skip {tid:10s} {SKIP[tid]}")
            continue
        code, body = run(t["mac"].replace("{a}", ARGS.get(tid, "x")))
        ok = code is not None and ((code != 0) if tid in WANT_FAIL else (code == 0 and body))
        fails += not ok
        shown = f"{len(body)} line(s)" if tid in PRIVATE else f"{len(body)} line(s): {body[:1]}"
        print(f"{'ok  ' if ok else 'FAIL'} {tid:10s} code {code}, {shown}", flush=True)
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()

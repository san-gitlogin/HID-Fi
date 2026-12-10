"""R15: how good are the commands "Ask in your own words" gets (D-26)? Everyday requests for each OS, asked with the
dashboard's own system prompt (read from web_ui.h, so this tests what people get), answered by the model the
dashboard defaults to. Writes the answers; ask_quality_run.py runs them on each OS and judges the output.

    python3 tools/ai_research/ask_quality.py [model]      (claude -p; spends the owner's plan - read usage first)
"""
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..")
MODEL = sys.argv[1] if len(sys.argv) > 1 else "claude-haiku-4-5-20251001"
REQUESTS = [
    ("space", "how much space is left on my disk"),
    ("memory", "what is using the most memory right now"),
    ("bigdocs", "show the 10 largest files in my Documents folder"),
    ("recentpdf", "find pdf files in my home folder changed in the last 7 days"),
    ("uptime", "how long has the computer been on"),
    ("startup", "list the apps that start when I log in"),
    ("photos", "count how many jpg or png photos are in my Pictures folder"),
    ("port", "which program is using port 8080"),
    ("osver", "what version of the operating system is this"),
    ("zip", "zip my Desktop folder into desktop-backup.zip in my Downloads folder"),
    ("cpu", "what processor does this computer have and how many cores"),
    ("dns", "what DNS servers is this computer using"),
]
SHELLS = {"mac": "zsh on macOS", "windows": "Windows PowerShell 5.1", "linux": "bash on Linux"}


def system_prompt(os_):
    """askSystem() of the dashboard, from its own data: ASK_BASE with the shell and that OS's ASK_RULES."""
    js = open(os.path.join(ROOT, "hid_fi", "web_ui.h"), encoding="utf-8").read()
    base = json.loads(re.search(r'const ASK_BASE=("(?:[^"\\]|\\.)*");', js).group(1))
    rules = json.loads(re.search(r"const ASK_RULES=(\{.*?\n\});", js, re.S).group(1))
    return base.replace("{shell}", SHELLS[os_]).replace("{rules}", rules[os_])


def ask(os_, request):
    # the bare model as the dashboard calls it: its system prompt in place of Claude Code's, no tools, none of
    # Claude Code's per-session sections (they say which machine this is - the first run answered for this Mac)
    r = subprocess.run(["claude", "-p", "--model", MODEL, "--exclude-dynamic-system-prompt-sections",
                        "--system-prompt", system_prompt(os_), "--tools", ""],      # --tools takes a list: last
                       input="Request: " + request, capture_output=True, text=True, timeout=180,
                       cwd="/tmp")     # not inside HID-Fi: its project settings (a Stop hook running tests) hung it
    t = r.stdout.strip()
    try:
        return json.loads(t[t.index("{"):t.rindex("}") + 1])
    except ValueError:
        return {"raw": t[:300]}


def main():
    out = {}
    for os_, shell in SHELLS.items():
        for rid, req in REQUESTS:
            a = ask(os_, req)
            out[f"{os_}:{rid}"] = a
            print(f"{os_:7s} {rid:9s} {json.dumps(a)[:150]}", flush=True)
    path = os.path.join(ROOT, "tests", ".reports", "ask_quality.json")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    json.dump({"model": MODEL, "answers": out}, open(path, "w"), indent=1)


if __name__ == "__main__":
    main()

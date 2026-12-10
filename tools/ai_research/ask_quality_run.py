"""R15 runner: each command ask_quality.py collected, run on its own OS and judged.

  works   - exit 0 and it printed something
  env     - failed only because this test machine lacks the folder/program (a fresh VM has no Pictures, no
            listener on 8080): not the command's fault
  silent  - ran, printed nothing (exit 0 or not): "nothing found" must be said, or the person cannot tell
  broken  - the shell could not run it: command not found, a syntax error, a Unix tool on Windows, not one line

macOS runs here in zsh (read-only requests; the zip request is only parsed, never run - it writes a file);
Windows in the VM's PowerShell 5.1 through the board's own wrapper (companion/tests/windows/term_tasks.py);
Linux in the Ubuntu test image (tests/docker), as a non-root user.

    python3 tools/ai_research/ask_quality_run.py mac|windows|linux
"""
import importlib.util
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
WRITES = {"zip"}                    # parsed only
BROKEN = re.compile(r"command not found|not recognized as the name of a cmdlet|is not recognized as an internal|"
                    r"syntax error|parse error|ParserError|Unexpected token|Missing expression|unexpected EOF|"
                    r"No such option|illegal option|unrecognized option|invalid option", re.I)
ENV = re.compile(r"No such file or directory|cannot find path|does not exist|not found|No matching|"
                 r"Permission denied|Access is denied|Operation not permitted", re.I)


def judge(code, out, cmd):
    if not cmd or "\n" in cmd:
        return "broken", "not one line"
    if BROKEN.search(out):
        return "broken", BROKEN.search(out).group(0)
    if code == 0 and out.strip():
        return "works", ""
    if not out.strip():
        return "silent", f"code {code}, printed nothing - the person cannot tell 'none found' from a failure"
    if ENV.search(out) or code == 0:
        return "env", (out.strip().splitlines() or ["(no output)"])[-1][:120]
    return "broken", f"code {code}: " + (out.strip().splitlines() or [""])[-1][:120]


HOME_WALK = re.compile(r"\b(find|du|ls\s+-R|grep\s+-r)\s+(~|\$HOME|/Users/)\S*(\s|$)")


def run_mac(rid, cmd):
    # Never walk the owner's home folder here: slow, and it can raise privacy prompts (memory: never find ~).
    if rid in WRITES or HOME_WALK.search(cmd):
        r = subprocess.run(["zsh", "-n", "-c", cmd], capture_output=True, text=True)
        return (0 if r.returncode == 0 else 2), (r.stderr or "parsed ok")
    r = subprocess.run(["zsh", "-c", cmd], capture_output=True, text=True, timeout=60)
    return r.returncode, r.stdout + r.stderr


def run_linux(rid, cmd):
    env = dict(os.environ, DOCKER_HOST="unix:///Volumes/HIDFi-Linux/colima/default/docker.sock",
               DOCKER_CONFIG="/Volumes/HIDFi-Linux/docker-config")
    inner = ("useradd -m sam >/dev/null 2>&1; mkdir -p /home/sam/Documents /home/sam/Pictures /home/sam/Desktop "
             "/home/sam/Downloads; chown -R sam /home/sam; su - sam -c " + json.dumps(("bash -n -c " if rid in WRITES else "bash -c ") + json.dumps(cmd)))
    r = subprocess.run(["docker", "run", "--rm", "hidfi-linux-tests", "bash", "-c", inner], capture_output=True,
                       text=True, timeout=120, env=env)
    out = r.stdout + r.stderr
    return r.returncode, (out or ("parsed ok" if rid in WRITES and r.returncode == 0 else ""))


def run_windows(rid, cmd):
    spec = importlib.util.spec_from_file_location("tt", os.path.join(ROOT, "companion", "tests", "windows", "term_tasks.py"))
    tt = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(tt)
    if rid in WRITES:
        line = ("$e=$null; [void][System.Management.Automation.Language.Parser]::ParseInput(" + json.dumps(cmd).replace('"', "'")
                + ", [ref]$null, [ref]$e); if ($e) { $e | %{ $_.Message }; exit 2 } else { 'parsed ok' }")
    else:
        line = cmd
    ok, why = tt.run(rid, line)
    m = re.search(r"code (-?\d+), \d+ line\(s\): (.*)", why)
    code = int(m.group(1)) if m else 1
    return code, (m.group(2) if m else why)


def main():
    os_ = sys.argv[1]
    data = json.load(open(os.path.join(ROOT, "tests", ".reports", "ask_quality.json")))
    runner = {"mac": run_mac, "windows": run_windows, "linux": run_linux}[os_]
    tally = {"works": 0, "env": 0, "silent": 0, "broken": 0}
    rows = []
    for key, a in data["answers"].items():
        o, rid = key.split(":")
        if o != os_:
            continue
        cmd = (a.get("command") or "").strip()
        if not cmd:
            verdict, why = ("broken", "no command: " + json.dumps(a)[:100])
        else:
            code, out = runner(rid, cmd)
            verdict, why = judge(code, out, cmd)
        tally[verdict] += 1
        rows.append({"id": rid, "command": cmd, "verdict": verdict, "why": why, "danger": a.get("danger")})
        print(f"{verdict:7s} {rid:9s} {cmd[:90]}  {why}", flush=True)
    print(os_, tally)
    path = os.path.join(ROOT, "tests", ".reports", f"ask_quality_{os_}.json")
    json.dump({"model": data["model"], "tally": tally, "rows": rows}, open(path, "w"), indent=1)


if __name__ == "__main__":
    main()

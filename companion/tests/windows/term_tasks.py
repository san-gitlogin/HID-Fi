"""D-24 on real Windows PowerShell 5.1 (the Windows VM, companion/tests/windows/vm.sh): the board's wrapper and
every Windows command in the dashboard's task library, run as the board would type them.

The wrapper is term_task.h's own (support.board_sim.term_wrapped, byte-checked against the firmware by
tests/board/test_sim_contract.py). Only the serial port is a stand-in - no board reaches the VM's drivers -
an object whose WriteLine appends to a file, so what the board would receive is read back and checked:
HIDFI-OUT <tok>, the output lines, HIDFI-END <tok> <exit code>.

    HIDFI_WIN_VM_HOME=... python3 companion/tests/windows/term_tasks.py      (the VM up; prints one line per task)
"""
import json
import os
import re
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
sys.path.insert(0, os.path.join(ROOT, "tests"))
from support.board_sim import term_wrapped  # noqa: E402

VM = os.path.join(ROOT, "companion", "tests", "windows", "vm.sh")
TOK = "0123456789abcdef"
SKIP = {"lock": "would lock the VM's session", "sleep": "would sleep the VM", "restart": "would restart the VM", "shutdown": "would shut down the VM"}
ARGS = {"find": "hosts", "quit": "hidfi-no-such-app", "forcequit": "hidfi-no-such-app", "whoport": "8080", "svc": "spooler"}
WANT_FAIL = {"quit", "forcequit"}
STUB = ("$hp=[pscustomobject]@{DtrEnable=$false}; "
        "$hp | Add-Member ScriptMethod Open {} ; $hp | Add-Member ScriptMethod Close {} ; "
        "$hp | Add-Member ScriptMethod WriteLine { param($l) Add-Content -Path $env:HF_OUT -Value $l -Encoding UTF8 }")


def library():
    from support.task_library import tasks
    return [(t["id"], t["windows"]) for t in tasks() if "windows" in t]


def _tampered(script):
    """One wrong key in the base64: as long as it was, so its length says nothing (D-84). Nothing may run."""
    b64 = re.search(r"FromBase64String\('([A-Za-z0-9+/=]+)'\)", script).group(1)
    return script.replace(b64, b64[:5] + ("Q" if b64[5] != "Q" else "R") + b64[6:], 1)


def stubbed(line):
    w = term_wrapped(line, "windows", "TESTBOARD0001", TOK, close=False)   # the harness reads the port after it
    head, rest = w.split("$hp.DtrEnable=1;$hp.Open();", 1)
    assert head.startswith("try{$u=[Text.Encoding]::UTF8;$hf=(Get-PnpDevice"), "the wrapper changed shape - update this harness"
    return "try{$u=[Text.Encoding]::UTF8;" + STUB + ";" + rest


def run(task_id, line, tamper=False):
    script = ("$ErrorActionPreference='Continue'; $env:HF_OUT='C:\\hidfi\\term_out.txt'; "
              "Remove-Item $env:HF_OUT -ErrorAction SilentlyContinue; " + (_tampered(stubbed(line)) if tamper else stubbed(line)) +
              "; Get-Content $env:HF_OUT -Encoding UTF8")
    with tempfile.NamedTemporaryFile("w", suffix=".ps1", delete=False, encoding="utf-8-sig") as f:
        f.write(script)
        path = f.name
    try:
        subprocess.run(["bash", VM, "ssh", "New-Item -ItemType Directory -Force C:/hidfi | Out-Null"],
                       capture_output=True, timeout=60)
        for attempt in range(4):           # right after boot the VM's sshd can drop a copy (seen 2026-12-10)
            cp = subprocess.run(["scp", "-q", "-i", os.path.expanduser("~/.hidfi-win-vm/id_ed25519"), "-P", "2222",
                                 "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                                 "-o", "LogLevel=ERROR", path, "hidfi@127.0.0.1:C:/hidfi/term_task.ps1"], timeout=60)
            if cp.returncode == 0:
                break
            time.sleep(5)
        else:
            return False, "could not copy the script into the VM"
        r = subprocess.run(["bash", VM, "ssh",
                            "powershell.exe -NoProfile -ExecutionPolicy Bypass -File C:/hidfi/term_task.ps1"],
                           capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=180)
    finally:
        os.unlink(path)
    lines = [ln.rstrip("\r") for ln in r.stdout.splitlines()]
    try:
        start = lines.index("HIDFI-OUT " + TOK)
    except ValueError:
        return False, f"no HIDFI-OUT reached the port; stderr: {r.stderr.strip()[:300]}"
    end = next((ln for ln in lines[start:] if ln.startswith("HIDFI-END " + TOK + " ")), None)
    if end is None:
        return False, "no HIDFI-END reached the port"
    code = int(end.split()[-1])
    body = [ln for ln in lines[start + 1:lines.index(end)] if ln.strip()]
    ok = (code != 0) if task_id in WANT_FAIL else (code == 0 and (task_id == "trash" or body))
    return ok, f"code {code}, {len(body)} line(s): {body[:2]}"


def main():
    # The VM must answer first: a refused start (vm.sh's memory gate) once looked like a dozen copy failures.
    r = subprocess.run(["bash", VM, "ssh", "echo ready"], capture_output=True, text=True, encoding="utf-8",
                       errors="replace", timeout=60)
    if "ready" not in r.stdout:
        sys.exit("the Windows VM does not answer over ssh - start it: companion/tests/windows/vm.sh up "
                 "(it refuses when memory is short; see its message)")
    fails = 0
    tasks = library()
    assert tasks, "no Windows commands found in the dashboard's task library"
    for tid, cmd in tasks:
        if tid in SKIP:
            print(f"skip {tid:10s} {SKIP[tid]}")
            continue
        line = cmd.replace("{a}", ARGS.get(tid, "x"))
        ok, why = run(tid, line)
        fails += not ok
        print(f"{'ok  ' if ok else 'FAIL'} {tid:10s} {why}", flush=True)
    # The wrapper itself: a failing native command's exit code, and a thrown error, come back as codes.
    for name, line, want in (("native exit 3", "cmd /c exit 3", 3), ("throw", "throw 'boom'", 1),
                             ("quotes", "echo \"it's \"\"quoted\"\" & fine\"", 0), ("unicode", "Write-Output 'caf\u00e9'", 0),
                             ("ps exit", "Write-Output before; exit 4", 4)):
        ok, why = run(name, line)
        got = re.search(r"code (-?\d+)", why)
        ok = bool(got) and int(got.group(1)) == want
        fails += not ok
        print(f"{'ok  ' if ok else 'FAIL'} {name:10s} {why}", flush=True)
    # A command whose typing arrived changed never runs: the computer says HIDFI-GARBLED.
    ok, why = run("garbled", "New-Item -ItemType File C:\\hidfi\\garbled-ran.txt -Force; 'ran'", tamper=True)
    check = run("check", "if (Test-Path C:\\hidfi\\garbled-ran.txt) { 'RAN' } else { 'not run' }")
    good = "HIDFI-GARBLED" in why and "not run" in check[1]
    fails += not good
    print(f"{'ok  ' if good else 'FAIL'} garbled    {why} / {check[1]}", flush=True)
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()

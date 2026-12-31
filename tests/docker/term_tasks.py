"""D-24 on Linux (the Ubuntu test image, tests/docker): the board's own bash wrapper and every Linux command in the
dashboard's task library, as a person's user with real home folders.

The wrapper is term_task.h's (support.board_sim.term_wrapped, byte-checked against the firmware). The board's
serial port is a file at the path the board types (/dev/serial/by-id/*<serial>*), so what the board would
receive is read back: HIDFI-OUT <tok>, the lines, HIDFI-END <tok> <exit code>.

    HIDFI_VM_HOME=/Volumes/HIDFi-Linux python3 tests/docker/term_tasks.py      (tests/docker/vm.sh up first)
"""
import base64
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tests"))
from support.board_sim import term_wrapped  # noqa: E402

SN, TOK = "TESTBOARD0001", "0123456789abcdef"
PORT = f"/dev/serial/by-id/usb-Espressif_ESP32S3_DEV_{SN}-if00"
SKIP = {"lock": "no desktop session in a container", "trash": "would empty nothing real; covered on macOS/Windows", "sleep": "no systemd in a container", "restart": "no systemd in a container", "shutdown": "no systemd in a container"}
ARGS = {"find": "notes", "quit": "hidfi-no-such-app", "forcequit": "hidfi-no-such-app", "whoport": "8080", "svc": "cron"}
WANT_FAIL = {"quit", "forcequit"}


def library():
    from support.task_library import tasks
    return [(t["id"], t["linux"]) for t in tasks() if "linux" in t]


def run(line, tamper=False):
    wrapped = term_wrapped(line, "linux", SN, TOK, close=False)   # the harness reads the port after it
    if tamper:                       # one wrong key, as long as it was (D-84) - nothing may run
        b64 = re.search(r"c=\$\(echo ([A-Za-z0-9+/=]+)\|base64 -d\)", wrapped).group(1)
        wrapped = wrapped.replace(b64, b64[:5] + ("Q" if b64[5] != "Q" else "R") + b64[6:], 1)
    setup = (f"useradd -m sam >/dev/null 2>&1; mkdir -p /dev/serial/by-id; : > {PORT}; chown sam {PORT}; "
             "su - sam -c 'mkdir -p ~/Documents ~/Downloads ~/Pictures; echo hi > ~/Documents/notes.txt; "
             "head -c 2000000 /dev/zero > ~/Downloads/big.bin'; ")
    # The wrapper goes to the user's bash as a file: quoted inline, the outer shell expanded its $? and $HOME
    # first (the first run read every exit code as 0).
    b64 = base64.b64encode(wrapped.encode()).decode()
    inner = (setup + f"echo {b64} | base64 -d > /tmp/task.sh; chmod 644 /tmp/task.sh; "
             f"su - sam -c 'bash /tmp/task.sh' >/dev/null 2>&1; cat {PORT}")
    env = dict(os.environ)
    home = os.environ.get("HIDFI_VM_HOME", "/Volumes/HIDFi-Linux")
    env.update(DOCKER_HOST=f"unix://{home}/colima/default/docker.sock", DOCKER_CONFIG=f"{home}/docker-config")
    r = subprocess.run(["docker", "run", "--rm", "hidfi-linux-tests", "bash", "-c", inner],
                       capture_output=True, text=True, timeout=180, env=env)
    lines = [ln.rstrip("\r") for ln in r.stdout.splitlines()]
    if "HIDFI-OUT " + TOK not in lines:
        return None, [], r.stderr.strip()[:200]
    start = lines.index("HIDFI-OUT " + TOK)
    end = next((ln for ln in lines[start:] if ln.startswith("HIDFI-END " + TOK + " ")), None)
    if end is None:
        return None, lines[start + 1:], "no HIDFI-END"
    return int(end.split()[-1]), [ln for ln in lines[start + 1:lines.index(end)] if ln.strip()], ""


def main():
    fails = 0
    for tid, cmd in library():
        if tid in SKIP:
            print(f"skip {tid:10s} {SKIP[tid]}")
            continue
        code, body, err = run(cmd.replace("{a}", ARGS.get(tid, "x")))
        ok = code is not None and ((code != 0) if tid in WANT_FAIL else (code == 0 and body))
        fails += not ok
        print(f"{'ok  ' if ok else 'FAIL'} {tid:10s} code {code}, {len(body)} line(s): {body[:2]} {err}", flush=True)
    for name, line, want in (("exit 3", "( exit 3 )", 3), ("quotes", "echo \"it's \\\"quoted\\\" & fine\"", 0),
                             ("unicode", "echo caf\u00e9", 0)):
        code, body, err = run(line)
        ok = code == want
        fails += not ok
        print(f"{'ok  ' if ok else 'FAIL'} {name:10s} code {code}, {body[:1]} {err}", flush=True)
    code, body, err = run("touch /tmp/garbled-ran; echo ran", tamper=True)
    good = code not in (None, 0) and body == ["HIDFI-GARBLED"]
    fails += not good
    print(f"{'ok  ' if good else 'FAIL'} garbled    code {code}, {body} {err}", flush=True)
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()

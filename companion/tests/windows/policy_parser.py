"""The policy's PowerShell reader (hidfi-core/src/policy/powershell.rs) against Windows' own parser, in the VM.

For every text the reader accepts and PowerShell can parse: each command, method call, .NET member and file redirection
PowerShell finds must have been seen by the reader - one missed is a command that would run without being judged. The
texts are tests/vectors/ask_policy_ps.json, each wrapped, spliced and scrambled, and the lines of the repo's own .ps1
files. They are parsed, never run.

  HIDFI_WIN_VM_HOME=... companion/tests/windows/vm.sh up
  ("contains a virus": Windows Defender took a scrambled text for malware. Leave it on; use another seed.)
  --freeze: writes tests/vectors/ps_reader.json, what cargo test checks every time
  python3 companion/tests/windows/policy_parser.py [how many scrambled ones, default 6000] [seed]
"""
import collections
import json
import os
import pathlib
import random
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent.parent
REPO = ROOT.parent
STATE = pathlib.Path(os.environ.get("HIDFI_WIN_VM_STATE", pathlib.Path.home() / ".hidfi-win-vm"))
OPT = ["-i", str(STATE / "id_ed25519"), "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
       "-o", "LogLevel=ERROR"]
PORT = os.environ.get("HIDFI_WIN_VM_SSH", "2222")
WRAPS = ["ls; {}", "ls | % {{ {} }}", "$x = {}", "@{{ a = {} }}", "echo \"a $({}) b\"", "if ({}) {{ 1 }} else {{ 2 }}", "echo ({})",
         "foreach ($i in {}) {{ $i }}", "function f($a) {{ {} }}", "switch ({}) {{ 1 {{ 2 }} }}", "[int]({})", "$x[({})]",
         "try {{ {} }} catch {{ throw }}", "& {{ {} }}", "{} > a.txt", "$a.Trim(({}))"]
BITS = ["'", '"', "`", "$", "(", ")", "{", "}", "@", ";", "|", "&", "#", ".", "::", "[", "]", ",", "\n", " ", "=", "-", ">", "$(", "@(",
        "@{", "<#", "#>", "%", "?", "\\", "+", "..", "2>", "--%", "''", '""', "&&", "in ", "if(1)", ".Delete()", "rm x", "*>", "${", ":",
        "@{a=rm x}", "@{b=1}", "@(1)", "(1)", "{1}", "-a:", "$x"]                   # glued to one another they hid a command (2027-01-01)


def texts(n, seed):
    v = json.loads((REPO / "tests/vectors/ask_policy_ps.json").read_text(encoding="utf-8"))
    base = [c for k, l in v.items() if not k.startswith("_") for c in l]
    out = base + [w.format(c) for c in base for w in WRAPS]
    for f in REPO.rglob("*.ps1"):
        if "target" not in f.parts:
            out += [x.strip() for x in f.read_text(encoding="utf-8", errors="replace").splitlines() if x.strip()]
    rnd = random.Random(seed)
    for _ in range(n):
        t = rnd.choice(base)
        if rnd.random() < .4:
            u = rnd.choice(base)
            t = t[:rnd.randrange(len(t) + 1)] + u[rnd.randrange(len(u) + 1):]
        for _ in range(rnd.randint(1, 3)):
            i = rnd.randrange(len(t) + 1)
            t = t[:i] + (rnd.choice(BITS) if rnd.random() < .7 else "") + t[i + rnd.randint(0, 1):]
        if t.strip():
            out.append(t)
    return list(dict.fromkeys(out))


def vm(*a):
    subprocess.run(a, check=True)


def main():
    freeze = "--freeze" in sys.argv
    given = [x for x in sys.argv[1:] if x != "--freeze"]
    n, seed = (int(x) for x in given + ["6000", "1"][len(given):])
    ours = json.loads(subprocess.run(["cargo", "run", "-q", "-p", "hidfi-core", "--example", "ps_commands"], cwd=ROOT, check=True,
                                     input=json.dumps(texts(n, seed)), capture_output=True, text=True).stdout)
    with tempfile.TemporaryDirectory() as d:
        d = pathlib.Path(d)
        (d / "in.json").write_text(json.dumps([{"t": x["t"]} for x in ours]), encoding="utf-8")
        ssh = ["ssh", *OPT, "-p", PORT, "hidfi@127.0.0.1"]
        vm(*ssh, f"New-Item -ItemType Directory -Force C:/hidfi/policy/{os.getpid()} | Out-Null")
        vm("scp", "-q", *OPT, "-P", PORT, str(d / "in.json"), str(HERE / "policy_parser.ps1"), f"hidfi@127.0.0.1:C:/hidfi/policy/{os.getpid()}/")
        vm(*ssh, f"powershell -NoProfile -ExecutionPolicy Bypass -File C:/hidfi/policy/{os.getpid()}/policy_parser.ps1 "
                 f"-In C:/hidfi/policy/{os.getpid()}/in.json -Out C:/hidfi/policy/{os.getpid()}/out.json")
        vm("scp", "-q", *OPT, "-P", PORT, f"hidfi@127.0.0.1:C:/hidfi/policy/{os.getpid()}/out.json", str(d / "out.json"))
        vm(*ssh, f"Remove-Item -Recurse C:/hidfi/policy/{os.getpid()}")      # its own folder: rounds may run side by side
        real = json.loads((d / "out.json").read_text(encoding="utf-8-sig"))
    assert len(real) == len(ours), (len(real), len(ours))
    bad, count = [], collections.Counter()
    for o, w in zip(ours, real):
        if w["errors"]:
            count["PowerShell itself refuses it"] += 1
            continue
        if o["seen"] is None:
            count["not read, so asked about"] += 1
            continue
        count["compared"] += 1
        names = collections.Counter(x.lower() for x in o["seen"]["commands"])
        lost = []
        for c in w["cmds"]:
            c = c.lower()
            if c == "<run time>":            # only known when it runs, or a block
                hit = next((k for k in names if names[k] and ("\x01" in k or "$" in k or "{" in k)), None)
            else:
                hit = c if names[c] else None
            if hit is None and c == ">" and o["seen"]["files"]:
                continue                     # `do { } until (1) > a.txt`: Windows looks for a program named >; the reader took it for a file written
            if hit is None:
                lost.append("command " + c)
            else:
                names[hit] -= 1
        members = collections.Counter(o["seen"]["members"])
        for m in w["calls"]:
            if not members[m.lower()]:
                lost.append("call " + m)
            members[m.lower()] -= 1
        if w["files"] > o["seen"]["files"]:
            lost.append("a file it writes")
        if lost:
            bad.append((o["kind"], o["t"], lost))
    print(dict(count))
    if freeze and not any(b[0] in ("look", "show", "change") for b in bad):
        wrong = {b[1] for b in bad}
        read = [{"t": o["t"], "seen": o["seen"]} for o, w in zip(ours, real)
                if not w["errors"] and o["seen"] is not None and o["t"] not in wrong and len(o["t"]) < 200]
        unread = [o["t"] for o, w in zip(ours, real) if not w["errors"] and o["seen"] is None and len(o["t"]) < 200]
        pick = random.Random(7)
        out = {"_about": "PowerShell texts and what is in them, as Windows' own parser and the policy's reader both see it; and texts the "
                         "reader does not read. Made by companion/tests/windows/policy_parser.py --freeze.",
               "read": pick.sample(read, 900), "unread": pick.sample(unread, 300)}
        f = REPO / "tests/vectors/ps_reader.json"
        f.write_text(json.dumps(out, indent=0, ensure_ascii=False) + "\n", encoding="utf-8")
        print("wrote", f.name)
    harmless = [b for b in bad if b[0] in ("look", "show", "change")]
    for k, t, lost in harmless[:40]:
        print("MISSED", k, repr(t[:300]), lost)
    # The others were asked about anyway: the name was only spelled another way (`ipco$fig.exe`).
    print(f"missed something in {len(harmless)} it would run without asking each time, and in {len(bad) - len(harmless)} it asks about")
    assert count["compared"] > 1000
    return 1 if harmless else 0


if __name__ == "__main__":
    sys.exit(main())

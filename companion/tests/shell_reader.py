"""The policy's reader for zsh, bash and sh (hidfi-core/src/policy.rs) against another shell parser, shfmt's.

For every text the reader accepts and shfmt can parse: each command shfmt finds must have been seen by the reader - one
missed is a command that would run without being judged. The texts are tests/vectors/ask_policy_sh.json, each wrapped,
spliced and scrambled. They are parsed, never run. PowerShell's counterpart: windows/policy_parser.py.

  brew install shfmt   (Ubuntu: apt install shfmt)
  --freeze: writes tests/vectors/shell_reader.json, what cargo test checks every time
  python3 companion/tests/shell_reader.py [how many scrambled ones, default 6000] [seed]
"""
import collections
import concurrent.futures
import json
import os
import pathlib
import random
import re
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
WRAPS = ["ls; {}", "echo $({})", "echo \"$({})\"", "X=$({}); echo $X", "if {}; then ls; fi", "for i in 1; do {}; done", "f() {{ {}; }}; f",
         "function f {{ {}; }}; f", "( {} )", "{{ {}; }}", "ls | {}", "ls && {}", "{} > a.txt", "echo `{}`", "cat <({})", "! {}", "while {}; do ls; done",
         "echo ${{A:-$({})}}", "case a in a) {};; esac", "echo $(ls; {})", "[[ -n $({}) ]]", "echo $((1 + $({})))", "A=1 {}", "ls\n{}", "ls &\n{}",
         "2>a case x in a | {}", "2>&1 if {}", "(>a case x in a | {})", "2>a {{ {}; }}", "2>&1 ! {}", "ls | 2>a while {}", "<a B=1 {}",
         "(2>a case x in a | reboot); {}", "(2>&1 case x in a | reboot) | {}"]       # a keyword behind a redirection
BITS = ["'", '"', "`", "$", "(", ")", "{", "}", ";", "|", "&", "#", "<", ">", "\n", " ", "=", "\\", "$(", "${", "((", "))", ";;", "&&", "||", "<(", "<<<", ">|",
        "2>", "&>", "case a in a) ", " esac", "if ", "then ", "fi", "do ", "done", "!", "rm x", "function f ", "[[ ", " ]]", "$'", "$\"", "\\\n", "*", "~", "[", "]"]


# Words the reader passes over to judge what follows as the command. bash refuses the lone keywords; the rest are zsh's.
PASSED = ("!", "-", "}", "{", "noglob", "nocorrect", "then", "do", "done", "fi", "esac", "in", "else", "elif", "if", "while", "until", "function")


def texts(n, seed):
    v = json.loads((ROOT.parent / "tests/vectors/ask_policy_sh.json").read_text(encoding="utf-8"))
    base = [c for k, l in v.items() if not k.startswith("_") for c in l]
    rnd = random.Random(seed)
    out = base + [w.format(c) for c in base for w in WRAPS]
    for _ in range(n):
        t = rnd.choice(base)
        if rnd.random() < .4:
            u = rnd.choice(base)
            t = t[:rnd.randrange(len(t) + 1)] + u[rnd.randrange(len(u) + 1):]
        for _ in range(rnd.randint(1, 3)):
            i = rnd.randrange(len(t) + 1)
            t = t[:i] + (rnd.choice(BITS) if rnd.random() < .75 else "") + t[i + rnd.randint(0, 1):]
        if t.strip() and "\0" not in t:
            out.append(t)
    return list(dict.fromkeys(out))


def word(w):
    """What a word says, or None when it is only known at run time."""
    out = ""
    for p in w.get("Parts", []):
        k = p["Type"]
        if k == "Lit":
            v, i = p["Value"], 0
            while i < len(v):
                if v[i] == "\\" and i + 1 < len(v):
                    i += 1
                    if v[i] == "\n":
                        i += 1
                        continue
                out += v[i]
                i += 1
        elif k == "SglQuoted" and not p.get("Dollar"):
            out += p.get("Value", "")
        elif k == "DblQuoted" and not p.get("Dollar"):
            for q in p.get("Parts", []):
                if q["Type"] != "Lit":
                    return None
                out += re.sub(r'\\(\n|[$`"\\])', lambda m: "" if m.group(1) == "\n" else m.group(1), q["Value"])
        else:
            return None
    return out


def commands(t):
    """[(name or None)] of every command in it; None: shfmt cannot parse it."""
    r = subprocess.run(["shfmt", "--to-json", "-ln", "bash"], input=t, capture_output=True, text=True)
    if r.returncode:
        return None
    found = []

    def walk(o):
        if isinstance(o, list):
            for x in o:
                walk(x)
        elif isinstance(o, dict):
            if o.get("Type") == "CallExpr" and o.get("Args"):
                found.append(word(o["Args"][0]))
            for x in o.values():
                walk(x)
    walk(json.loads(r.stdout))
    return found


def main():
    if not shutil.which("shfmt"):
        sys.exit("shell_reader.py: needs shfmt (brew install shfmt; apt install shfmt)")
    freeze = "--freeze" in sys.argv
    given = [x for x in sys.argv[1:] if x != "--freeze"]
    n, seed = (int(x) for x in given + ["6000", "1"][len(given):])
    ours = json.loads(subprocess.run(["cargo", "run", "-q", "-p", "hidfi-core", "--example", "sh_commands"], cwd=ROOT, check=True,
                                     input=json.dumps(texts(n, seed)), capture_output=True, text=True).stdout)
    with concurrent.futures.ThreadPoolExecutor(max(2, (os.cpu_count() or 4) // 2)) as ex:
        real = list(ex.map(lambda x: commands(x["t"]), ours))
    count, bad = collections.Counter(), []
    for o, w in zip(ours, real):
        if w is None:
            count["shfmt itself refuses it"] += 1
            continue
        if o["names"] is None or o["kind"] in ("danger", "never"):
            count["asked about every time anyway"] += 1
            continue
        count["compared"] += 1
        names = collections.Counter(o["names"])
        lost = []
        for c in w:
            # `coproc 2>x cmd`: the 2 belongs to the redirection (bash's grammar), shfmt 3.8 takes it for the command.
            if c and c.isdigit() and re.search(rf"\bcoproc\s+{c}[<>]", o["t"]):
                continue
            # `coproc a=b`: sets a value, for the shells; for shfmt 3.15 a command named so.
            if c and re.fullmatch(r"[A-Za-z_]\w*\+?=.*", c) and re.search(rf"\bcoproc\s+{re.escape(c)}", o["t"]):
                continue
            if c in PASSED:          # passed over, and what follows is judged as the command: more careful, not less
                continue
            if c is None:
                hit = next((k for k in names if names[k] and ("\x01" in k or "$" in k)), None)
            else:
                hit = c if names[c] else None
            if hit is None:
                lost.append(c or "<run time>")
            else:
                names[hit] -= 1
        if lost:
            bad.append((o["kind"], o["t"], lost, o["names"]))
    print(dict(count))
    if freeze and not bad:
        good = [{"t": o["t"], "names": o["names"]} for o, w in zip(ours, real)
                if w is not None and o["names"] is not None and sorted(o["names"]) == sorted(x for x in w if x) and len(o["t"]) < 160]
        unread = [o["t"] for o, w in zip(ours, real) if w is not None and o["names"] is None and len(o["t"]) < 160]
        pick = random.Random(7)
        out = {"_about": "Shell texts and the commands in them, as shfmt and the policy's reader both see them; and texts the reader does not read. "
                         "Made by companion/tests/shell_reader.py --freeze.",
               "read": pick.sample(good, 700), "unread": pick.sample(unread, 200)}
        f = ROOT.parent / "tests/vectors/shell_reader.json"
        f.write_text(json.dumps(out, indent=0, ensure_ascii=False) + "\n", encoding="utf-8")
        print("wrote", f.name)
    for b in bad[:40]:
        print("MISSED", b[0], repr(b[1][:200]), "lost", b[2], "saw", b[3][:6])
    print(f"missed a command in {len(bad)} it would run without asking each time")
    assert count["compared"] > 500
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())

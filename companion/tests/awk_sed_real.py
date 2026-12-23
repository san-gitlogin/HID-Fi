#!/usr/bin/env python3
"""awk and sed programs, scrambled, that the policy says only look - run for real: none may start anything or write a file.

What a program could start is only `mark` (makes a file in a new empty folder), and it runs there with nothing else to reach.
  python3 companion/tests/awk_sed_real.py [how many, default 4000] [seed]
"""
import concurrent.futures as cf, json, os, pathlib, random, shutil, subprocess, sys, tempfile
ROOT = pathlib.Path(__file__).resolve().parent.parent
AWK = ['{print $1}', '{print | "mark"}', '{print > "made"}', '{x=1/2; print}', '/a|b/ {print}', '{"mark" | getline x}', 'BEGIN{system("mark")}',
       '{i=index($0,"|"); print i}', '{if ($1>"5") print}', '{printf("%s\\n", $1) > "made"}', 'NR>1 && $2 ~ /^x/ {print $1"|"$2}', '{print (1>2)}',
       '{c="mark"; print | c}', '{f="made"; print > f}', '{gsub(/"/,""); print}', '{if (x) /"/; print | "mark"}', '{print "a > b"} # | x']
SED = ['s/a/b/', 's/a/mark/e', '1e mark', '1,2p', '/a/d', 's#a#b#g', 'w made', 's/a/b/w made', '$d', '/a/e', 's/[/]/x/', ':a;N;$!ba;s/x/y/', '1{e mark\n}',
       'y/a/b/', '1i text', 'r in', 's/\\//x/', '/[^/]/p', 's/a/b/;1e mark']
BITS = ['"', '/', '|', '>', '\\', '{', '}', ';', '(', ')', 'e', 'w', ' ', '\n', '#', '[', ']', '~', '||', 'mark', '"mark"', 'made', '1', 'a']


def texts(n, seed):
    r, out = random.Random(seed), []
    for tool, base in (("awk", AWK), ("sed", SED)):
        out += [(tool, x) for x in base]
        for _ in range(n // 2):
            t = r.choice(base)
            if r.random() < .5:
                u = r.choice(base); t = t[:r.randrange(len(t) + 1)] + u[r.randrange(len(u) + 1):]
            for _ in range(r.randint(1, 3)):
                i = r.randrange(len(t) + 1); t = t[:i] + (r.choice(BITS) if r.random() < .7 else "") + t[i + r.randint(0, 1):]
            out.append((tool, t))
    return [(a, t) for a, t in dict.fromkeys(out) if "'" not in t and t.strip()]


def main():
    n, seed = (int(x) for x in sys.argv[1:3] + ["4000", "1"][len(sys.argv) - 1:])
    every = texts(n, seed)
    lines = [f"{a} '{t}' in" for a, t in every]
    said = json.loads(subprocess.run(["cargo", "run", "-q", "-p", "hidfi-core", "--example", "sh_commands"], cwd=ROOT, check=True,
                                     input=json.dumps(lines), capture_output=True, text=True).stdout)
    looks = [x for x, o in zip(every, said) if o["kind"] == "look"]
    top = pathlib.Path(tempfile.mkdtemp(prefix="hidfi-awk-"))
    try:
        (top / "bin").mkdir()
        (top / "bin/mark").write_text('#!/bin/sh\n: > "$MARKED"\n'); (top / "bin/mark").chmod(0o755)
        for t in ("awk", "sed"):                       # the real one, by its own path; nothing else is within reach
            (top / "bin" / t).symlink_to(os.environ.get("REAL_" + t.upper()) or shutil.which(t))

        def one(k):
            tool, t = looks[k]; d = top / str(k); d.mkdir(); (d / "in").write_text("a x\nb 9\na/b\n")
            try:
                subprocess.run([str(top / "bin" / tool), t, "in"], cwd=d, capture_output=True, timeout=3, stdin=subprocess.DEVNULL,
                               env={"PATH": str(top / "bin"), "MARKED": str(d / "marked")})
            except subprocess.TimeoutExpired:
                pass
            left = sorted(x.name for x in d.iterdir() if x.name != "in"); shutil.rmtree(d)
            return left and (tool, t, left)
        with cf.ThreadPoolExecutor(4) as ex:
            bad = [b for b in ex.map(one, range(len(looks))) if b]
    finally:
        shutil.rmtree(top)
    for b in bad[:20]:
        print("MISSED", b)
    print(f"{len(every)} programs, {len(looks)} said to only look and run for real, {len(bad)} did more")
    assert len(looks) > 100
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())

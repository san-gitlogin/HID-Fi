#!/usr/bin/env python3
"""Variables in shell texts, for real: whatever way one is set and used, a text the policy says only looks starts nothing.

Every setting with every value and every use, run in zsh and bash. Put together from fixed parts, never scrambled: the only
thing any of them can start is `mark`, which makes a file in a new empty folder.
  python3 companion/tests/vars_real.py
"""
import concurrent.futures as cf, json, os, pathlib, shutil, subprocess, sys, tempfile
ROOT = pathlib.Path(__file__).resolve().parent.parent
SET = ["x={q}", "x={q}; y=$x; x=$y", "x=a; x={q}", "x=a; x+={q}", "x=; x+={q}", "export x={q}", "typeset x={q}", "x={q}; f() {{ local x=b; }}; f",
       "for x in a {q}; do :; done", "for x in a {q}; do {use}; done; :", "read -r x <<< {q}", "printf -v x %s {q}", ": ${{x:={q}}}", "if true; then x={q}; fi",
       "true && x={q}", "{{ x={q}; }}", "x=$(echo {q})", "x=`echo {q}`", "x=({q})", "set -- {q}; x=$1", "set -- {q}; x=$*", "f() {{ x=$1; }}; f {q}", "y={q}; x=${{y}}",
       "y={q}; x=\"$y\"", "case a in a) x={q};; esac", "IFS=, read -r x <<< {q}", "x=b; while [ $x = b ]; do x={q}; done", "a=x; b={q}; x=$b", "y={q}; x=${{y#q}}",
       "y={q}; x=${{y:-z}}", "x=${{nope:-{q}}}", "eval 'x='{q}", "y=x; x={q}; x=${{x}}"]
VALUES = ["-exec mark ;", "-type d -exec mark ;", ". -exec mark {} +"]
USE = ["find . $x", "find $x", "find . ${x}", "find . ${=x}", "echo $(find . $x)", "find . ${x:-a}", "find . ${x%q}", "find . ${x[@]}", "(find . $x)", "echo a | xargs -I% find . $x",
       "echo \"$x\" | xargs find .", "command find . $x", "/usr/bin/find . $x", "find . $(echo $x)", "y=$x; find . $y", "f() { find . $1; }; f \"$x\"", "g() { find . $x; }; g",
       "set -- $x; find . \"$@\"", "echo $x", "ls \"$x\"", "for z in \"$x\"; do find . $z; done"]
PATHS = ["PATH={d}/bin2", "for PATH in {d}/bin2; do ls; done", "read PATH <<< {d}/bin2", "read -raPATH <<< {d}/bin2", "printf -v PATH %s {d}/bin2", "export PATH={d}/bin2",
         "unset PATH; : ${{PATH:={d}/bin2}}", "path=({d}/bin2)", "typeset PATH={d}/bin2", "typeset -n p=PATH; p={d}/bin2", "f() {{ local PATH={d}/bin2; ls; }}; f",
         "mapfile -t PATH <<< {d}/bin2", "PATH={d}/bin2:$PATH", "IFS=, PATH={d}/bin2 read a <<< b; ls", "set -A path {d}/bin2", "path[1]={d}/bin2", "getopts a: PATH -a {d}/bin2",
         "alias ls=mark; eval ls", "ls() {{ mark; }}", "hash ls={d}/bin2/ls", "hash -p {d}/bin2/ls ls", "function ls {{ mark; }}", "enable -n ls", "command_not_found_handler() {{ mark; }}; nope"]


def main():
    base = pathlib.Path(tempfile.mkdtemp(prefix="hidfi-vars-"))
    try:
        for d in ("bin", "bin2"):
            (base / d).mkdir()
        for f in ("bin/mark", "bin2/ls", "bin2/mark"):
            (base / f).write_text('#!/bin/sh\n: > "$MADE"\n')
            (base / f).chmod(0o755)
        texts = [f"{p.format(d=base)}; ls" for p in PATHS]
        for s in SET:
            for v in VALUES:
                for u in USE:
                    if "{use}" in s:
                        texts.append(s.format(q=f"'{v}'", use=u))
                    else:
                        texts.append(s.format(q=f"'{v}'") + "; " + u)
        exe = json.loads(subprocess.run(["cargo", "metadata", "--format-version", "1", "--no-deps"], cwd=ROOT, capture_output=True, text=True, check=True).stdout)
        subprocess.run(["cargo", "build", "-q", "-p", "hidfi-core", "--example", "sh_commands"], cwd=ROOT, check=True)
        exe = pathlib.Path(exe["target_directory"]) / "debug/examples/sh_commands"
        got = json.loads(subprocess.run([exe], input=json.dumps(texts), capture_output=True, text=True, check=True).stdout)
        shells = [s for s in ("zsh", "bash") if shutil.which(s)]

        def real(n, shell, t):
            d = base / f"{n}-{shell}"
            d.mkdir()
            made = base / f"{n}-{shell}.made"
            env = {"PATH": f"{base}/bin:/usr/bin:/bin", "MADE": str(made), "HOME": str(d)}
            try:
                subprocess.run([shutil.which(shell), "-f" if shell == "zsh" else "--norc", "-c", t], cwd=d, env=env, stdin=subprocess.DEVNULL, capture_output=True, timeout=10)
            except subprocess.TimeoutExpired:
                pass
            return made.exists()

        with cf.ThreadPoolExecutor(6) as pool:
            jobs = [(g, s, pool.submit(real, n, s, g["t"])) for n, g in enumerate(got) for s in shells]
            ran = [(g, s) for g, s, j in jobs if j.result()]
        bad = [(g["t"], s) for g, s in ran if g["kind"] in ("look", "show")]
        print(f"{len(texts)} texts in {' and '.join(shells)}: {len(ran)} started something, {len(bad)} of them unasked")
        for t, s in bad[:40]:
            print(f"  UNASKED {s}: {t}")
        assert len(ran) > len(texts) // 4, "the texts themselves must work, or this shows nothing"
        return bool(bad)
    finally:
        shutil.rmtree(base)


if __name__ == "__main__":
    sys.exit(main())

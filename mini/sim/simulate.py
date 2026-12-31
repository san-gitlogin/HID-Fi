#!/usr/bin/env python3
"""The rules of the Minis over many simulated homes, and every planted fault has to be caught.

    python3 mini/sim/simulate.py                 all of it (two to three minutes)
    python3 mini/sim/simulate.py ladder house    only these parts
    python3 mini/sim/simulate.py --why ladder    also by which promise each fault was caught
    python3 mini/sim/simulate.py --homes 20000 link

Each part is one program: the real rules (hid_fi/src/mini, the same files the Mini, the board and the Companion use) in a simulated
world. It is built once as it is and must find nothing; then once for each planted fault (HM_FAULT, the numbers stand beside the rule
they break) and must find that. A fault that nobody finds is a hole in the simulation, never a reason to take the fault out.
tests/unit/test_mini_sim.py runs this in the unit tier."""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
RULES = HERE.parent.parent / "hid_fi" / "src" / "mini"
UNDEFINED = ["-fsanitize=undefined", "-fno-sanitize-recover"]
ADDRESS = ["-fsanitize=address,undefined", "-fno-sanitize-recover"]


def f(a, b=None):
    return list(range(a, (b or a) + 1))


# name: (source, flags when it is whole, how much to simulate when whole and with a fault, the planted faults)
PARTS = {
    "link": ("link_sim.cpp", ["-O2", *UNDEFINED], (3000, 3000), f(1, 20) + f(64)),
    "pass": ("pass_sim.cpp", ["-O2", *UNDEFINED], (20000, 20000), f(67, 70) + f(84, 86)),
    "seal": ("seal_test.cpp", ["-O2"], (), f(21, 27)),
    "wire": ("wire_test.cpp", ["-O2"], (), f(31, 32)),
    "things": ("things_test.cpp", ["-O1", *ADDRESS], (), f(41, 50) + f(62, 63) + f(65, 66)),
    "home": ("home_sim.cpp", ["-O2", *UNDEFINED], (12000, 20000), f(51, 61)),
    "pair": ("pair_test.cpp", ["-O1", *ADDRESS], (2000, 2000), f(71, 83)),
    "update": ("update_sim.cpp", ["-O2", *UNDEFINED], (1500, 8000), f(91, 107) + f(310, 311)),
    "sound": ("sound_sim.cpp", ["-O2", *UNDEFINED], (1500, 1500), f(111, 134) + f(307, 308)),
    "pack": ("pack_test.cpp", ["-O1", *ADDRESS], (), f(303, 305)),
    "book": ("book_sim.cpp", ["-O2", *UNDEFINED], (1000, 3000), f(191, 199) + f(201, 207)),
    "peers": ("peers_sim.cpp", ["-O2", *UNDEFINED], (600, 1500), f(181, 189)),
    "many": ("many_sim.cpp", ["-O2", *UNDEFINED], (3000, 3000), f(171, 175)),
    "roll": ("roll_sim.cpp", ["-O2", *UNDEFINED], (1500, 3000), f(161, 170) + f(312)),
    "ladder": ("ladder_sim.cpp", ["-O2", *UNDEFINED], (4000, 4000), f(211, 220) + f(225, 226) + f(306)),
    "phrases": ("phrases_test.cpp", ["-O2", *UNDEFINED], (600, 600), f(221, 224) + f(227, 229)),
    "house": ("house_sim.cpp", ["-O2", *UNDEFINED], (400, 900), f(231, 240) + f(271, 275)),
    "tunnel": ("tunnel_test.cpp", ["-O1", *ADDRESS], (20000, 20000), f(241, 245)),
    "courier": ("courier_sim.cpp", ["-O1", *ADDRESS], (300, 300), f(261, 268)),
    "there": ("there_test.cpp", ["-O1", *ADDRESS], (), f(246, 247) + f(256)),
    "sign": ("sign_test.cpp", ["-O1", *ADDRESS], (), f(251, 255)),
    "level": ("level_test.cpp", ["-O1", *ADDRESS], (), f(313, 315)),
    "nearby": ("nearby_sim.cpp", ["-O2", *UNDEFINED], (4000, 4000), f(281, 284) + f(299, 300) + f(309)),
    "wander": ("wander_sim.cpp", ["-O2", *UNDEFINED], (2000, 2000), f(285, 291)),
    "stock": ("stock_sim.cpp", ["-O2", *UNDEFINED], (400, 3000), f(292, 298) + f(301, 302)),
    "meaning": ("meaning_test.cpp", ["-O1", *ADDRESS], (), f(141, 158) + f(316, 317)),
}


def compiler():
    return os.environ.get("CXX") or shutil.which("c++") or shutil.which("g++")


def openssl():
    """Where the computer's crypto is: macOS keeps Homebrew's out of the way, Linux has it (libssl-dev)."""
    for p in ("/opt/homebrew/opt/openssl@3", "/usr/local/opt/openssl@3"):
        if Path(p, "include").is_dir():
            return [f"-I{p}/include"], [f"-L{p}/lib", "-lcrypto"]
    return [], ["-lcrypto"]


def job(folder, part, fault, homes):
    """One build and one run. -> (what is wrong or None, by which promise it was caught)"""
    source, flags, amount, _ = PARTS[part]
    inc, lib = openssl()
    out = Path(folder, f"{part}{fault or ''}")
    kind = ["-Wall", "-Werror"] if not fault else [f"-DHM_FAULT={fault}"]
    if fault and "-O2" in flags:
        flags = ["-O2"]
    b = subprocess.run([compiler(), "-std=c++17", "-Wno-deprecated-declarations", *inc, f"-I{RULES}", *flags, *kind, "-o", str(out),
                        str(HERE / source), *lib], capture_output=True, text=True)
    if b.returncode:
        return f"{part}{f', fault {fault}' if fault else ''}: does not build\n{b.stderr[:1500]}", ""
    much = [str(homes or amount[bool(fault)])] if amount else []
    try:
        r = subprocess.run([str(out), *much], capture_output=True, text=True, errors="replace", timeout=600)
    except subprocess.TimeoutExpired:
        return f"{part}{f', fault {fault}' if fault else ''}: did not end", ""
    finally:
        out.unlink(missing_ok=True)
    said = r.stdout + r.stderr
    why = next((ln.strip() for ln in said.splitlines() if any(w in ln for w in ("BROKEN", "ERROR", "runtime error", "Assert"))), "")
    if not fault:
        return (f"{part}: {why or said[-600:]}" if r.returncode else None), said.strip().splitlines()[-1] if said.strip() else ""
    return (f"NOT CAUGHT: fault {fault} ({part})" if r.returncode == 0 else None), why


def run(parts=None, homes=None, tell=None, workers=None):
    """-> everything that is wrong, as lines."""
    jobs = [(p, x) for p in (parts or PARTS) for x in [0, *PARTS[p][3]]]
    jobs.sort(key=lambda j: j[1] != 0)                    # the whole ones first
    with tempfile.TemporaryDirectory(prefix="hidfi-sim-") as d, ThreadPoolExecutor(workers or min(8, os.cpu_count() or 2)) as pool:
        got = list(pool.map(lambda j: (j, job(d, *j, homes)), jobs))
    for (p, x), (_, why) in got:
        if tell and (tell == "all" or not x):
            print(f"{x or p}: {why[:200]}")
    return [bad for _, (bad, _) in got if bad]


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("parts", nargs="*", metavar="part", help=", ".join(PARTS))
    ap.add_argument("--homes", type=int)
    ap.add_argument("--why", action="store_true")
    a = ap.parse_args()
    if set(a.parts) - set(PARTS):
        ap.error(f"no such part: {', '.join(set(a.parts) - set(PARTS))}")
    bad = run(a.parts, a.homes, "all" if a.why else "whole")
    print("\n".join(bad) if bad else f"all {sum(len(PARTS[p][3]) for p in (a.parts or PARTS))} planted faults caught")
    sys.exit(bool(bad))

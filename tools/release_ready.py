#!/usr/bin/env python3
"""Is this code tested enough to be released? (tests/support/evidence.py has the rules.)

    python3 tools/release_ready.py                                  yes (exit 0) or every reason why not (exit 1)
    python3 tools/release_ready.py --record windows-vm "78 of 78"   write down a check that run.py does not run
    python3 tools/release_ready.py --ci                             ask GitHub about this commit, and write it down
"""
import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tests"))
from support import evidence  # noqa: E402

if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--record", nargs=2, metavar=("CHECK", "RESULT"))
    ap.add_argument("--ci", action="store_true", help="ask GitHub how its tests on this commit went, and write it down when all are green")
    args = ap.parse_args()
    name, dirty = evidence.code()
    if dirty:
        print("NOT READY: uncommitted changes in " + ", ".join(evidence.CODE) + " - commit them, then test")
        sys.exit(1)
    if args.ci:
        good, said = evidence.ci(name)
        print(said)
        if good:
            print(evidence.record(name, "ci", said))
        sys.exit(not good)
    if args.record:
        print(evidence.record(name, *args.record))
        sys.exit(0)
    files, again = evidence.load(name)
    problems, lines = evidence.verdict(files)
    problems += again
    print(f"commit {name[:9]}\n  " + "\n  ".join(lines))
    if problems:
        print("NOT READY:\n  " + "\n  ".join(problems))
        sys.exit(1)
    print("READY")

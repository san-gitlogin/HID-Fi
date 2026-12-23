#!/bin/bash
# Plants bugs in the code on purpose, one at a time (cargo-mutants), and lists those no test notices.
#   tests/plant.sh <folder for the result, on the build disk> <crate> [more for cargo mutants: -f '**/task.rs' -F 'in awk$' ...]
# Everything is the committed state, tests too: with the live tests folder an example added during the run failed on the old
# code, and every bug after that counted as noticed (2026-12-24).
set -euo pipefail
out=${1:?folder for the result}; crate=${2:?crate}; shift 2
root=$(cd "$(dirname "$0")/../.." && pwd)
[ -e "$out" ] && { echo "$out is there already"; exit 2; }
mkdir -p "$out/tmp" "$out/src"
out=$(cd "$out" && pwd)
git -C "$root" archive HEAD companion tests hid_fi | tar -x -C "$out/src"
ln -s "$out/src/tests" "$out/tmp/tests"
trap 'rm -rf "$out/tmp" "$out/src"' EXIT
cd "$out/src/companion"
code=0
TMPDIR="$out/tmp" cargo mutants -p "$crate" -o "$out" "$@" > "$out/log" 2>&1 || code=$?
# 0 all noticed, 2 some not, 3 time limits; anything else is no result.
echo "exit $code"; tail -1 "$out/log"; cat "$out/mutants.out/missed.txt"
[ "$code" -le 3 ] && [ "$code" -ne 1 ]

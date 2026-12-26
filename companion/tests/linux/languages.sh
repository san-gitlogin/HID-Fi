#!/usr/bin/env bash
# Every keyboard layout and every language on a real Linux desktop (X11, in Docker): layouts.py, and languages_real.py with the
# Companion's own typing.   companion/tests/linux/languages.sh [layouts|insert] [arguments for that test]
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
repo="$(cd "$here/../../.." && pwd)"
what="${1:-all}"; [ $# -gt 0 ] && shift
if [ -n "${HIDFI_VM_HOME:-}" ] && [ -z "${DOCKER_HOST:-}" ]; then eval "$("$repo/tests/docker/vm.sh" env)"; fi
docker build -q -t hidfi-companion-linux "$here" >/dev/null
exec docker run --rm -v "$repo:/src:ro" -v hidfi-companion-cargo:/root/.cargo/registry \
  -v hidfi-companion-target:/work/companion/target -e HIDFI_PARTS -e HIDFI_ENGINE hidfi-companion-linux bash -euc '
what=$1; shift
tar -C /src --exclude=./companion/target --exclude=./tests/.build --exclude=./tests/.cache --exclude=./hid_fi/build --exclude=./.git \
    --exclude="*/node_modules" -cf - . | tar -C /work -xf -
cd /work/companion
export CARGO_BUILD_JOBS=3
cargo build --release -q -p hidfi-keys --example layout
cargo build --release -q -p hidfi-stream --example insert
export HIDFI_INSERT=/work/companion/target/release/examples/insert
P=${HIDFI_PARTS:-3}; pids=
for n in $(seq $P); do (          # each part on a desktop of its own
  sleep $((n * 2))                # not two at the same instant; -noreset: it forgets its layout when a program leaves
  export DISPLAY=:$((98 + n)); Xvfb $DISPLAY -noreset -screen 0 1400x1000x24 >/dev/null 2>&1 &
  for i in $(seq 20); do xdpyinfo >/dev/null 2>&1 && break; sleep .3; done
  openbox >/dev/null 2>&1 & sleep 1; bad=0
  if [ $what != insert ]; then python3 tests/linux/layouts.py --part $n/$P "$@" || bad=1; fi
  if [ $what != layouts ]; then python3 tests/languages_real.py ${HIDFI_ENGINE:-chromium} --part $n/$P "$@" || bad=1; fi
  exit $bad ) & pids="$pids $!"; done
bad=0; for p in $pids; do wait $p || bad=1; done
exit $bad' _ "$what" "$@"

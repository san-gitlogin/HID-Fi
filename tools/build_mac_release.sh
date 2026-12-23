#!/usr/bin/env bash
# The Mac installer, built and tested on this Mac: GitHub sometimes has no Mac to lend (v4.9, 2026-12-23: twice in a row).
#
#   tools/build_mac_release.sh <commit> <work folder, not on the internal disk>
#
# The same steps as .github/workflows/companion.yml on macOS, from a clean copy of the commit, plus what a personal Mac
# needs and a runner does not: the M1 as the oldest chip (whisper.cpp otherwise compiles for the chip it is built on,
# and an M3's instructions stop an M1), and no path of this Mac in the app. Windows open for a minute while it tests.
# Then sign it: tools/sign_mac_release.sh <the .dmg it prints>.
set -euo pipefail
commit="${1:?usage: tools/build_mac_release.sh <commit> <work folder>}"; work="${2:?a work folder, such as /Volumes/HIDFi-Build}"
repo="$(cd "$(dirname "$0")/.." && pwd)"
[ "$(uname -sm)" = "Darwin arm64" ] || { echo "needs a Mac with Apple silicon"; exit 2; }
src="$work/mac-release-$(git -C "$repo" rev-parse --short "$commit^{commit}")"
[ -d "$src" ] || git -C "$repo" worktree add --detach "$src" "$commit"
[ -z "$(git -C "$src" status --porcelain)" ] || { echo "$src has local changes - not a clean copy"; exit 1; }
cd "$src/companion"
export CARGO_TARGET_DIR="$src/companion/target" GGML_NATIVE=OFF
export RUSTFLAGS="--remap-path-prefix=$HOME/.cargo=/cargo --remap-path-prefix=$src=/src"
map="-ffile-prefix-map=$src=/src -ffile-prefix-map=$HOME/.cargo=/cargo"; export CFLAGS="$map" CXXFLAGS="$map"
rustc --version
cargo fmt --check
cargo clippy -q --workspace --all-targets -- -D warnings
cargo test -q --workspace
cargo build --release -p hidfi-companion -p hidfi-stream --bins --examples
python3 vectors/check.py >/dev/null; vectors/check_board.sh >/dev/null
for t in e2e_view system boards window_real window_life opened_again permissions_mac; do
  echo "== $t"; python3 "tests/$t.py" | { grep -v '^ok' || true; }
done
cargo run -q --release -p hidfi-stream --example rate_check -- --check | tail -1
RATE_JITTER=1 cargo run -q --release -p hidfi-stream --example rate_check -- --check | tail -1
package/macos.sh >/dev/null
app="target/package/HID-Fi Companion.app/Contents/MacOS/hidfi-companion"
newer=$(otool -tvV "$app" | awk '$2 ~ /^(smmla|ummla|usmmla|bfmmla|bfdot|bfmlalb|bfmlalt|smstart|ptrue)$/ {n++} END {print n+0}')
[ "$newer" = 0 ] || { echo "$newer instructions an M1 does not have - it would crash there"; exit 1; }
paths=$(strings "$app" | grep -cF -e "$HOME" -e "$work" || true)
[ "$paths" = 0 ] || { echo "the app holds $paths paths of this Mac"; exit 1; }
python3 - "$app" tests/../../tests/vectors/ota_v1.json <<'PY'
import json, pathlib, sys
b = pathlib.Path(sys.argv[1]).read_bytes()
k = json.load(open(sys.argv[2]))["test_public_key"][-128:].lower()
sys.exit("the app trusts the public TEST key - never to be shipped" if k.encode() in b.lower() or bytes.fromhex(k) in b else 0)
PY
ls "$src"/companion/target/package/*.dmg

#!/usr/bin/env bash
# The Companion's lint as GitHub runs it, for macOS, Linux and Windows, on this Mac: the newest stable Rust (a runner
# installs that; this Mac's own may be older) and the code each system alone compiles. v5.0's first push failed on all
# four machines over three such lines.
#
#   tools/lint_all_systems.sh <work folder, not on the internal disk> [mac|linux|windows ...]
#
# Needs rustup; zig for Linux's C code (brew install zig); cargo-xwin, llvm and the HIDFi-WinBuild disk for Windows.
# A system that cannot be checked here fails the run: it is never counted as clean.
set -uo pipefail
work="${1:?usage: tools/lint_all_systems.sh <work folder> [mac|linux|windows ...]}"; shift
[ $# -gt 0 ] || set -- mac linux windows
cd "$(dirname "$0")/../companion"
export RUSTUP_HOME="$work/rustup-ci"; mkdir -p "$RUSTUP_HOME"
unset CARGO_TARGET_DIR
rustup toolchain install stable --no-self-update --profile minimal -c clippy,rustfmt \
    -t x86_64-unknown-linux-gnu,x86_64-pc-windows-msvc >/dev/null 2>&1 || { echo "no toolchain"; exit 1; }
export RUSTUP_TOOLCHAIN=stable
cargo --version
cargo fmt --check || exit 1
lint() { CARGO_TARGET_DIR="$work/lint-$1" "${@:2}" --workspace --all-targets -- -D warnings; }
mac() { lint mac cargo clippy; }
linux() {
    local bin="$work/lint-bin" t; mkdir -p "$bin"
    for t in cc c++; do     # zig is the C compiler; it names the system its own way
        printf '%s\n' '#!/bin/bash' 'a=(); for x in "$@"; do case "$x" in --target=*) ;; *) a+=("$x") ;; esac; done' \
            "exec zig $t -target x86_64-linux-gnu.2.31 \"\${a[@]}\"" > "$bin/$t"
    done
    printf '%s\n' '#!/bin/bash' 'exec zig ar "$@"' > "$bin/ar"; chmod +x "$bin"/*
    ZIG_GLOBAL_CACHE_DIR="$work/zig-cache" CC_x86_64_unknown_linux_gnu="$bin/cc" CXX_x86_64_unknown_linux_gnu="$bin/c++" \
        AR_x86_64_unknown_linux_gnu="$bin/ar" lint linux cargo clippy --target x86_64-unknown-linux-gnu
}
windows() {
    PATH="$(brew --prefix llvm)/bin:$PATH" XWIN_CACHE_DIR="${HIDFI_WIN_XWIN_CACHE:-/Volumes/HIDFi-WinBuild/xwin-cache}" \
        lint windows cargo xwin clippy --target x86_64-pc-windows-msvc
}
bad=0
for s in "$@"; do
    log="$work/lint-$s.log"
    if "$s" > "$log" 2>&1; then echo "$s: clean"; else bad=1; echo "$s: FAILED ($log)"; grep -A8 -E '^error' "$log" | head -40; fi
done
# The newest cargo also runs the tests here: 1.101 moved the test programs, and 48 tests no longer found their helper.
if [ $bad = 0 ] && [[ " $* " == *" mac "* ]]; then
    if CARGO_TARGET_DIR="$work/lint-mac" cargo test --workspace > "$work/lint-tests.log" 2>&1; then
        echo "tests: $(awk '/^test result/ {n += $4} END {print n}' "$work/lint-tests.log") passed"
    else bad=1; echo "tests: FAILED ($work/lint-tests.log)"; grep -E '^test result: FAILED|panicked' "$work/lint-tests.log" | head -20; fi
fi
exit $bad

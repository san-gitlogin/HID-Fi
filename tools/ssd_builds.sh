#!/usr/bin/env bash
# Put this checkout's build output on an external drive instead of the internal disk (opt-in, per machine).
#
#   tools/ssd_builds.sh "/Volumes/Extreme SSD"      mount (or create, once) <drive>/HIDFi-Build.sparsebundle and link
#                                                    companion/target, tests/.build, hid_fi/build and the Arduino
#                                                    build cache into it
#   tools/ssd_builds.sh --status                     where each one points now
#
# A disk image, not the drive itself: an exFAT drive cannot hold Rust's linker output (it came out as zeros) and
# has no symlinks or permissions. The image is APFS, grows as needed (up to 150 GB) and lives on the drive.
# Without the drive plugged in, the links point nowhere and builds stop with "No such file" - plug it in and
# run this again; nothing falls back to the internal disk silently. (The owner's 460 GB Mac filled up with
# 30 GB of companion/target, 2026-12-10.)
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
VOL=/Volumes/HIDFi-Build
LINKS=("companion/target:companion-target" "tests/.build:tests-build" "hid_fi/build:hid_fi-build")

status() {
    for l in "${LINKS[@]}"; do
        p="$HERE/${l%%:*}"
        if [ -L "$p" ]; then echo "${l%%:*} -> $(readlink "$p")$([ -e "$p" ] || echo '  (drive not mounted)')"
        else echo "${l%%:*}: on the internal disk"; fi
    done
    arduino-cli config get build_cache.path 2>/dev/null | sed 's/^/arduino build cache: /' || true
}

if [ "${1:-}" = "--status" ]; then status; exit 0; fi
DRIVE="${1:?give the drive, e.g. \"/Volumes/Extreme SSD\"}"
[ -d "$DRIVE" ] || { echo "$DRIVE is not mounted - plug in the drive"; exit 1; }
IMG="$DRIVE/HIDFi-Build.sparsebundle"
[ -e "$IMG" ] || hdiutil create -size 150g -type SPARSEBUNDLE -fs APFS -volname HIDFi-Build "$IMG" >/dev/null
[ -d "$VOL" ] || hdiutil attach "$IMG" -nobrowse >/dev/null

for l in "${LINKS[@]}"; do
    rel="${l%%:*}"; dst="$VOL/${l##*:}"; src="$HERE/$rel"
    mkdir -p "$dst"
    if [ -d "$src" ] && [ ! -L "$src" ]; then
        rsync -a "$src/" "$dst/" && rm -rf "$src"     # what was built stays usable
    fi
    [ -L "$src" ] || ln -s "$dst" "$src"
done
mkdir -p "$VOL/arduino-cache"
arduino-cli config set build_cache.path "$VOL/arduino-cache" >/dev/null 2>&1 || true
status

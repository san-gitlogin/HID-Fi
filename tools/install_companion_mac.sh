#!/usr/bin/env bash
# Puts a built, release-signed HID-Fi Companion into /Applications on this Mac - safely.
#
#   tools/install_companion_mac.sh companion/target/package/HID-Fi-Companion-X.Y.Z-macos.dmg
#
# 2026-12-17: an install step removed the owner's app before checking the new one could be read (a stale attached
# copy of the disk image made the mount fail), leaving the Mac without a Companion. Now: nothing is removed until the
# new app is mounted, signed with HID-Fi's certificate and copied aside; the old one is kept until the new one runs.
set -euo pipefail
dmg="${1:?usage: tools/install_companion_mac.sh <the .dmg>}"
root="$(cd "$(dirname "$0")/.." && pwd)"
app="/Applications/HID-Fi Companion.app"
want="$(python3 -c "import json,sys;print(json.load(open(sys.argv[1]))['macos_signing']['sha1'].lower())" "$root/tools/release_keys.json")"

# A copy of this image still attached from an earlier step makes a new attach fail: detach it first.
for d in $(hdiutil info | awk -v p="$(cd "$(dirname "$dmg")" && pwd)/$(basename "$dmg")" \
           '$0 ~ "image-path" { f = (index($0, p) > 0) } f && /^\/dev\/disk[0-9]+\t/ { print $1; f = 0 }'); do
  hdiutil detach -quiet "$d" || true
done

work="$(mktemp -d)"; mnt="$work/mnt"; mkdir -p "$mnt"
cleanup() { hdiutil detach -quiet "$mnt" 2>/dev/null || true; rm -rf "$work"; }
trap cleanup EXIT
hdiutil attach -quiet -nobrowse -readonly -mountpoint "$mnt" "$dmg"
[ -d "$mnt/HID-Fi Companion.app" ] || { echo "no app in $dmg - nothing changed"; exit 1; }
dr="$(codesign -d -r- "$mnt/HID-Fi Companion.app" 2>&1 | sed -n 's/^designated => //p')"
[ "$dr" = "identifier \"in.hidfi.companion\" and certificate root = H\"$want\"" ] \
  || { echo "not signed with HID-Fi's certificate ($dr) - run tools/sign_mac_release.sh first; nothing changed"; exit 1; }
ditto "$mnt/HID-Fi Companion.app" "$work/new.app"

# Only now: stop the running app (by its PID), keep the old one aside, put the new one in place, start it.
pid="$(pgrep -x hidfi-companion || true)"
if [ -n "$pid" ]; then
  osascript -e 'tell application "HID-Fi Companion" to quit' 2>/dev/null || true
  for _ in $(seq 1 20); do kill -0 "$pid" 2>/dev/null || break; sleep 0.5; done
  kill -0 "$pid" 2>/dev/null && kill "$pid" || true
fi
[ -d "$app" ] && mv "$app" "$work/old.app"
if ! ditto "$work/new.app" "$app"; then
  [ -d "$work/old.app" ] && mv "$work/old.app" "$app"
  echo "copy failed - the previous app is back"; exit 1
fi
open "$app"
for _ in $(seq 1 20); do pgrep -x hidfi-companion >/dev/null && break; sleep 0.5; done
if ! pgrep -x hidfi-companion >/dev/null; then
  rm -rf "$app"; [ -d "$work/old.app" ] && mv "$work/old.app" "$app" && open "$app"
  echo "the new app did not start - the previous app is back"; exit 1
fi
echo "installed $(defaults read "$app/Contents/Info" CFBundleShortVersionString) - running (pid $(pgrep -x hidfi-companion))"

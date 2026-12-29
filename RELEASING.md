# Releasing HID-Fi

Every release is a version number, a tag, a changelog entry and a GitHub
Release - all four saying the same thing. A test fails if they disagree.

## Version numbers

| Part | Example | Changes when |
|---|---|---|
| `vMAJOR.MINOR` | `v3.11` | anything the board does differently: firmware, dashboard, commands |
| `vMAJOR.MINOR.PATCH` | `v3.11.1` | a fix to a released version that people should take; firmware reports the new number |

The firmware reports its version in `status` as `firmware` (`hid_fi_v3.11`), set
by `FW_VERSION` in `hid_fi/hid_fi.ino`.

**Published tags never move.** A tag that reached GitHub is permanent, even if a
fix lands a minute later: that fix is the next version.

## The lock

`tools/make_release.sh` refuses unless `python3 tools/release_ready.py` says READY for exactly the committed code of `hid_fi/`,
`companion/`, `android/` and `tests/`:

- every tier ran whole on it (`static,unit,build,ui`, `board`, `e2e`, `perf`), and the newest result of every test is not a failure;
- the tests that stand for something that once went wrong passed, not skipped (`MUST_PASS` in `tests/support/evidence.py`);
- lint for all systems, the command rules against the real shells, Linux and the Windows VM are written down: `python3 tools/release_ready.py --record windows-vm "what ran, result"`.

`tests/run.py` keeps the evidence by itself. So: version number first, commit, then test, then release. A change of the product or of
what the tests share starts it all over; a changed test file runs again with the ones that import it; the static tier runs on the very
commit that is released. A test that failed once and passed on a second run is named: find out why before going on. **A fault found by a person
or by measuring gets a test, and a line in `MUST_PASS`, in the same change as its fix.**

## Checklist

- **The AI tab on a real board** (macOS, the app installed, nobody at the computer for two minutes; it presses keys, opens
  YouTube quietly and closes its own tabs):
  `HIDFI_PIN=... HIDFI_AI_BOARD=esp-hid-xxxxxx.local HIDFI_REAL_AI=youtube python3 -m pytest tests/board/test_ai_tab_hw.py -s --board --port <COM>`
  Three times in a row: a task that opens another video on one run in three passed once, twice.
- The lint GitHub runs, for all three systems, with the newest Rust as there: `tools/lint_all_systems.sh /Volumes/HIDFi-Build`
  before pushing. v5.0's first push failed on four machines over three lines this Mac's older Rust, or a Mac at all, never sees.
- awk and sed judged harmless, run for real: `python3 companion/tests/awk_sed_real.py 8000 <a new seed>`.
- Variables set and used in every way, run for real in zsh and bash: `python3 companion/tests/vars_real.py`.
- Bugs planted in what changed, to see whether a test notices: `companion/tests/plant.sh` (says how; an hour and more).
- The permission rules: `python3 companion/tests/shell_reader.py 12000 <a new seed>`, and in the Windows VM
  `policy_parser.py` and `recipe_check.py` (companion/tests/windows/README.md).

| # | Step | Command |
|---|---|---|
| 1 | Version: `FW_VERSION` and the top `## vX.Y - date` in CHANGELOG.md agree | `python tests/run.py --tier static` checks it |
| 1b | The Mini, when anything of it changed: a line in `mini/firmware/NEWS` for its version, then its program, signed, into `companion/mini-program`; commit it. Every Companion carries it | `python3 mini/mini.py release --key ~/.hidfi-release/<the release key>.pem`, `python3 tools/mini_check.py companion/mini-program` |
| 2 | Every no-board test | `python tests/run.py` |
| 3 | The gate at GitHub, on the pushed commit: Actions > tests > Run workflow. Linux, Windows, the Mini and the Companion on every system | `python3 tools/release_ready.py --ci` asks how it went and writes it down |
| 4 | A board and two Minis on this computer: the hardware tiers | `./flash_esp.sh -c`, then `python tests/run.py --all -- --mini-port <port> --second-mini-port <port>` (it types and moves the mouse) |
| 5 | Commit, then tag the commit that passed | `git tag -a vX.Y -m "HID-Fi vX.Y: <one line>"` |
| 6 | Push the branch and the tag | `git push origin main vX.Y` |
| 7 | The firmware zip | `tools/make_release.sh vX.Y` - the four flash files, `FLASH.md`, `SHA256SUMS`, the license |
| 7b | The Android app | `HIDFI_APK_KEYSTORE=~/.hidfi-release/hidfi-android.keystore HIDFI_APK_KS_PASS_FILE=~/.hidfi-release/hidfi-android.pw android/build.sh`, then copy `android/out/hidfi-pocket.apk` to `HID-Fi-Pocket-<companion version>.apk`; `apksigner verify --print-certs` must show `tools/release_keys.json` "android_signing" |
| 8 | The GitHub Release | `gh release create vX.Y --verify-tag --latest --notes-file <changelog section> <zip>` |
| 9 | Check it | download the zip from the release page and `shasum -a 256 -c SHA256SUMS` |

### HID-Fi Companion (from v4.0)

The app ships in the same GitHub Release, so the installers' "latest" links find
it. Run the manual `companion` workflow on the release commit; its artifacts are
the files the installers expect:

| File | From |
|---|---|
| `HID-Fi-Companion-<ver>-macos.dmg` | macos-14 (Developer ID signed and notarized when the secrets exist; otherwise ad hoc) |
| `hidfi-companion-windows-x86_64.exe` | windows-2022 |
| `hidfi-companion-linux-x86_64`, `hidfi-companion-linux-aarch64` | ubuntu-24.04, ubuntu-24.04-arm |

**A new or changed key is backed up the same day**, by whoever made it: into the encrypted key backup, both copies, each
opened and compared with the originals.

**No Mac free at GitHub** (the macOS job is cancelled after 15 minutes, "not acquired by Runner"): do not wait or
retry. `tools/build_mac_release.sh <commit> /Volumes/HIDFi-Build` runs the same steps on the owner's Mac in about ten
minutes and prints the disk image (first used for v4.9).

**The macOS app is signed with HID-Fi's certificate before anything else**
(`tools/sign_mac_release.sh <the .dmg>`, from v4.2): the workflow signs it ad
hoc, and macOS then treats every version as a new app - Screen Recording and
System Audio Recording asked again after each update. The certificate (its SHA-1
in `tools/release_keys.json`, `macos_signing`) lives with the release keys in
`~/.hidfi-release` (its keychain, password file and `.p12` backup); the script
refuses any other one, and `make_release.sh` refuses a disk image not signed
with it.

Put them in the release with the firmware zip and **one** `SHA256SUMS` covering
all of them - `install-windows.ps1` and `install-linux.sh` refuse a download whose
line in it is missing or wrong:

```bash
gh run download <run-id> -D dist && cd dist && cp */dist/* . 2>/dev/null
cp ../hidfi-vX.Y-firmware.zip . && shasum -a 256 HID-Fi-Companion-* hidfi-companion-* hidfi-*.zip > SHA256SUMS
gh release upload vX.Y HID-Fi-Companion-* hidfi-companion-* SHA256SUMS --clobber
```

The GitHub test workflow is manual (Actions > tests > Run workflow); run it by
hand if a release needs a clean Windows or Linux machine you do not have.

## Releases so far

`v3.5`, `v3.6`, `v3.8`, `v3.9`, `v3.10` - each with its changelog notes and a
source zip; `v3.10` onwards also with the firmware zip.

`v4.0` (2026-10-22): the firmware zip and HID-Fi Companion for macOS, Windows and
Linux (x86-64, ARM64), with one `SHA256SUMS` for all of them.

`v4.0.1` (2026-10-22) and `v4.0.2` (2026-10-23): the same set. v4.0.2 was the
first release whose `pinned` job (the whole suite on Ubuntu, about 75 minutes)
passed, with the Linux layout baselines in `tests/golden/`.

`v4.1` (2026-10-29): the first **signed** release. Besides the set above, the
over-the-air files at the root of the release - `hidfi-ota.json`, its
`hidfi-ota.sig` (primary key `fa48e032c618628f`), `hid_fi-4.1.bin`,
`partitions.bin` and the two SBOMs - all in the one `SHA256SUMS`. Made with
`HIDFI_RELEASE_KEY=~/.hidfi-release/hidfi-release-primary.pem HIDFI_MIN_FROM=4.0.4
HIDFI_COMPANION_DIR=<the companion workflow's files> HIDFI_SECURITY_RISK="..."
tools/make_release.sh v4.1`. The manifest's Companion part lists macOS and Windows
only: the self-update asks by system, and Linux ships two architectures under
one name (docs/OTA.md, open items). Each workflow `SHA256SUMS-<os>` carries a
line for itself hashed while empty - check the other lines.

`v4.2` (2026-10-29): the Companion's card window and Install and restart; the
first release whose Mac app carries HID-Fi's certificate
(`tools/sign_mac_release.sh` after downloading the workflow's files, before
`make_release.sh`). Firmware unchanged apart from its number. Two things met on
the way: GitHub refused an artifact download once ("Egress is over the account
limit") - download the missing ones one at a time (`gh run download <id> -n
<name>`), a minute apart; and a known timing test (two displays encode in
parallel) failed once on the macOS runner - re-run the failed job
(`gh run rerun <id> --failed`) rather than the whole workflow.

`v4.2.1` (2026-10-30): a Companion fix release - the window comes back from any
state, opening the app again shows it, a release is found after the computer
slept; firmware number only. The workflow ran on `main` before the tag, so a
failure on GitHub's runners (the two new window tests had never run there)
could not leave a published tag behind. Met on the way: `tests/docker/run.sh`
copied `companion/target` (26 GB) into the Linux VM and filled its disk - now
excluded; and the release-key board test failed its setup once when the board
was still restarting from the rollback scenarios before it - `_settle` now
waits for the board to answer.

`v4.2.2` (2026-10-31): the Companion on macOS asks for Screen Recording once
and it sticks (a grant kept for an older signature is cleared once); watching
never raises a system dialog. Firmware number only. Met on the way: the macOS
runner failed `two_displays_encode_in_parallel_not_one_after_the_other` once
more (10 and 10 fps against 14 alone on its virtual GPU) and passed on
`gh run rerun --failed`; after publishing, 09F7C8 could not reach the internet
at all (plain HTTP to github.com too) while it reached this Mac and DA1A2C, on
identical WiFi, gateway and DNS, checked the live release - a per-device rule
on the router, not the release (DA1A2C: "checked: up to date 4.2.2").

`v5.0` (2026-12-25): the AI tab. `tools/lint_all_systems.sh` before the first push (GitHub's Rust is newer). After publishing, a board was put back to
the version before and updated itself from the release: do that every time, it is what people go through. The Windows VM needs a minute after its start
until its clock is right.

Do not name a working branch like a tag (`v4.0.2`): `git push origin v4.0.2`
then refuses as ambiguous. Push `refs/tags/vX.Y` explicitly if one exists.

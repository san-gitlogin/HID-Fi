# Roadmap - decided plans, not built yet

Each item records what was decided and why, so work can resume without
re-researching. Order is the owner's current priority.

## 1. Updates over the air (next)

See [OTA.md](OTA.md).

## 2. Heat: measure the Core closed and open, then decide (TODO, 2026-11-22)

The first printed Core was hot to the touch after 4-5 hours plugged in and idle.
The firmware now reports the chip's temperature (`temp_c`, `temp_log`,
DECISIONS.md D-13) and `tools/thermal_watch.py` logs it and finds the moments the
shell went on or off by itself. What to measure, on a board flashed with that
firmware (COM cable needed to flash a build that is not a signed release):

1. Open, idle, no dashboard tab anywhere, 1 h: the baseline.
2. Open, idle, a dashboard tab left open, 1 h: the radio held awake.
3. In the rev C shell (or the first print, taped shut), idle, 1-4 h: what the
   shell adds.
4. Screen sharing for 1 h, open and closed: the worst case.
5. The access point off (Settings > auto-off), idle, 1 h: Espressif's modem sleep
   works only when the board is a station alone, so this is the radio really
   sleeping. Put the setting back.

Then, with numbers: vents in the base (intake low, the blades exhaust high), a
default for the access point on a board that is on a home network (a decision
entry: it changes how phones reach the board), PSRAM ECC (the datasheet's way to
lift the module from 65 to 85 °C ambient, for 1/16 of the PSRAM; HID-Fi uses PSRAM
only for the update manifest buffer), and a dashboard warning with a
threshold taken from the measurements. A thermocouple taped to the module's can,
its wire out of the seam, tells how far the die reading sits above the air the
module's 65 °C rating is about.

Also waiting on the rev C print: the coupons (tabs in with no force, a click, 20
open/close cycles), then the shell; the drop and pocket tests on the build guide.

## 2b. Open after v4.5 (2026-11-25)

The three items found while releasing v4.4 shipped in v4.5 (D-16 router identity, the
"No data on its USB" card, the Auto-Join tip). Still open, owner's call 2026-11-25:
"keep it as TODO" while Wi-Live starts.

- **Typing pace for macros.** The same Typing speed controls, per macro, with every
  default kept exactly as now. A macro runs inside one call today, so a slow pace
  would hold the board's loop: it needs the macro runner moved onto typer.h's
  one-character-per-tick engine (D-18), and `macro_done` sent when the last step
  ends instead of in the reply. Rule tests, a planted-bug set and an e2e timing test
  like `tests/e2e/test_typing_pace.py`.
- **Screen tab: playout delay 0/0 (found building Wi-Live, its D-07).** Chrome smooths
  WebRTC video by holding decoded frames: measured 28 ms decode-to-display of a 42 ms
  total at 1080p60, and only 44 of 60 frames shown. str0m can send the RTP
  playout-delay extension (`writer.playout_delay(ZERO, ZERO)` + `PlayoutDelay` in the
  extension map); Wi-Live went to p99 28 ms with every frame shown. Port it with
  Wi-Live's latency probe (a time strip in the test pattern) as the gate.
- **Layout matrix "sheet macro did not open within 15 s".** Seen only under the full
  parallel ui tier; alone and module-wide it passes (68/68). Make the wait follow the
  board model's reply instead of a fixed timeout, then prove it under load.

## 2c. After the AI release (owner, 2026-12-24)

- **Every language on the keyboard** - criticality HIGHEST, it touches everything that types:
  [KEYBOARD_LANGUAGES.md](KEYBOARD_LANGUAGES.md). Read it whole before the first line of code. Built, not released: the computer's
  own layout for text, shortcuts and passwords (D-56), any language from the phone's keyboard (D-57). Left: languages on our own
  on-screen keyboard, Linux, voice.
- **Easier for people with a disability**, and so for everyone:
  [EASIER_FOR_EVERYONE.md](EASIER_FOR_EVERYONE.md).

## 3. Jev / Laya: say what you want, the board does it

**Decision (2026-10-23):** the **board calls the decision model itself** - no
Companion needed for one-shot commands, so it works on any computer with
nothing installed, and the board stays the authority.

- **The model is a decider, not a writer.** Jev (TypeSafe, `POST
  https://api.typesafe.ai/v1/systemone`, question types `choice` (≤255 options),
  `noul` (yes/no probability), `score` (≤10 levels), `box`; 70-500 ms;
  $0.042 per million input tokens; cloud only, closed weights, data retention
  undocumented) picks from menus the board builds. Laya (Convai, Apache-2.0,
  ~421M ModernBERT, local, same three question types) is the open, offline
  alternative.
- **The menu already exists:** `actions` (the ~80 action names valid on the
  detected OS), `do`, `open`, `steps` (docs/COMMANDS.md, docs/AGENT_CONTROL.md).
- **Phase 1 (board only):** a command box on the dashboard (typed, or the
  phone keyboard's dictation). The board asks ~10 questions in one request:
  kind of request, which action, which words name the app, which words to type
  (spans of the person's own sentence only - never text from the model or the
  screen), is it a command, is it complete, is it destructive. Confident and
  safe: run; unsure or destructive: confirm on the phone. Shows what it
  understood and the confidence, with Stop.
- **Board work:** HTTPS client in its own FreeRTOS task (never on the input hot
  path); TLS with the core's CA bundle and SNTP time; the API key stored like
  the WiFi password (set over USB or WiFi with the PIN, never readable back);
  a configurable endpoint so a **Companion or LAN host running Laya behind the
  same API shape** works unchanged (sold boards: Jev with the buyer's own key,
  or fully offline with Laya). Says so when there is no internet.
- **Phase 2 (needs the Companion):** planned in full in
  [AI_CONTROL_PLAN.md](AI_CONTROL_PLAN.md) (2026-12-04). Multi-step goals that must see the screen:
  the Companion reads the OS accessibility tree (UIA, AX, AT-SPI), offers
  "click element N" candidates, the board executes with `mouse_abs`; verify
  each step; step budget. Multi-monitor coordinate mapping is the risk.
- **Tests:** a fake decider in board_sim; recorded real answers replayed; an
  instruction benchmark per OS for Jev and Laya; safety scenarios (wrong
  certificate, no key, no internet, low confidence, destructive, hostile screen
  text); an opt-in live run with the key from the environment.
- References: typesafe.ai, docs.typesafe.ai, github.com/ZJU-REAL/CUA-JEV,
  github.com/moritzkremb/jev-voice-browser,
  madewithjev.com/builds/computer-use-without-screenshots.

## 4. Voice

- **The microphone is the phone** (a mic on the board defeats remote control).
  Browsers allow the mic (getUserMedia) only on secure pages; the dashboard is
  plain http on a LAN address.
- **Step 1:** the phone keyboard's own dictation into the command box (works on
  http, no license question) - feeds item 3.
- **Step 2:** HTTPS with a publicly trusted certificate per board (Plex-style
  name like `09f7c8.<domain>` resolving to the LAN IP, Let's Encrypt via a small
  service the vendor runs) so the page can stream audio; the board relays to the
  Companion for transcription. Self-signed certificates are ruled out (warning
  on every phone). A phone app is the alternative.
- **Speech to text in the Companion:** Moonshine (MIT code and models; avoid
  its legacy non-streaming non-English models, non-commercial) first -
  streaming, Windows/macOS/Linux, command recognition. Cactus Whistle (Apache
  model, runs on the Apache `needle` engine; Windows x64 unconfirmed) as a
  candidate to benchmark. **Never ship the main Cactus engine**
  (github.com/cactus-compute/cactus: free only under $2M funding and revenue).
- **INMP441 (desk use only):** VDD 3V3, GND, L/R GND, SCK GPIO5, WS GPIO6,
  SD GPIO4 (free on the N16R8: avoid 0/3/45/46, 19/20, 26-32, 35-37, 43/44, 48).

## 5. Ten-year upkeep

- Upgrade the ESP32 core deliberately (the red `latest-dependencies` job: core
  3.3.12 adds ~16 KB static RAM; the board has ~217 KB free) - skill
  `hidfi-dependency-upgrade`.
- Settings schema version + in-place migration; tests that upgrade from the
  previous release with data and check it survives.
- Archive the exact core and libraries with each release (rebuildable later).
- Companion: Developer ID signing + notarization (macOS), Authenticode
  (Windows), an "update available" notice; CI on each new OS release.
- Check Espressif's ESP32-S3 longevity commitment before selling boards.

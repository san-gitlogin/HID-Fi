# HID-Fi Pocket - your boards on your phone

D-40 (docs/DECISIONS.md) has the why. This page is how it works, what each phone gets, and how it is tested.

## For people

1. On the computer a board is plugged into, open **HID-Fi Companion** and tap **Add to your phone**.
2. Point the phone's camera at the code and open the page. It works for 10 minutes, on the same WiFi as the board.
3. Follow the page - it is written for the phone it opens on.

| Phone | What it gets |
|---|---|
| iPhone / iPad, iOS 15+ | The **HID-Fi Shortcut**: Open, How is it? (firmware, WiFi, address), Ask your AI. Siri ("Hey Siri, HID-Fi"), the Home Screen, and Apple's **Shortcuts widget** (Home Screen, Edit, Add Widget, Shortcuts). Made when the Companion runs on a Mac signed in to iCloud (Apple's rule); otherwise the page says so. |
| iPhone / iPad, iOS 12+ | A **Home Screen icon** per board (a profile: Settings, Profile Downloaded, Install). |
| Android 8+ | The **HID-Fi app** (`HID-Fi-Pocket-<version>.apk`, signed with HID-Fi's key - `tools/release_keys.json` "android_signing"): boards and their state, Open, Ask (typed or spoken), a **Home screen widget**, long-press shortcuts, a Quick Settings tile. Without the app: each dashboard, added to the Home screen from Chrome. |
| Anything else | Each board's dashboard, to bookmark. |

**Nothing secret goes to the phone**: no PIN, no WiFi password, no pairing key. The dashboard asks for the PIN as
always. Ask only puts your words in the dashboard's AI tab; nothing runs until you tap Run.

**Setting up again on an iPhone** gives "HID-Fi 2": in Shortcuts touch and hold the old one, Delete; touch and hold
the new one, Rename. A Shortcuts widget showing the deleted one spins: touch and hold it, Edit Widget, choose HID-Fi.

## How it is built

- `companion/crates/hidfi-companion/src/pocket.rs` - the Shortcut (XML plist, signed by `shortcuts sign --mode
  anyone`), the profile (Web Clip), the setup page, the Android hand-off link (`hidfi://add?v=1&...` in an
  `intent://`), the QR path, and a 128-bit-code server that stops when the code runs out.
- `android/` - the app in Java on the plain SDK, built by `android/build.sh` (no Gradle, no libraries).
- Measured facts that shaped them (each in D-40): an unreachable board stops a Shortcut after 40-75 s, so the
  Shortcut asks only the board picked; text fields need a text token; Android before 12 has no `.local`, so the
  board's address travels too; glyph 59446 is the keyboard icon.

## How it is tested

| What | Where |
|---|---|
| Builders, server, contrast in dark and light | `pocket.rs` tests, `service.rs::the_phone_setup_is_prepared_served_and_says_why_when_it_cannot_be` |
| The Companion window's panel, the drawn code decoded from pixels | `tests/ui/companion/features/window.feature` (Chromium + WebKit) |
| The Android app on Android 8, 10, 13, 16: hand-off, refusals, reachability, fit, approved looks, the Chrome-to-app chain | `tests/android/test_pocket_android.py` (`python tests/run.py --tier android`) |
| Colours, icons from the dashboard's sprite, no toasts | `tests/static/test_android_design.py` |
| On real phones | Owner's iPhone SE (iOS 18.7), 2026-12-18/19: setup page, Shortcut, widget, How is it? against a real v4.9 board, Open, Ask - docs/NIGHT_LOG.md |

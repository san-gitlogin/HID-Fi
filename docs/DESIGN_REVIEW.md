# Design review - the dashboard, the Companion window, HID-Fi Pocket

Owner, 2026-12-18: *"Fit checks didn't mean you just see whether buttons or text are visible. You need to make sure
that they are visually appealing too and don't look like AI slop. Check all our screens and tabs, not just view
- scroll, add values and see how it's presenting."*

How this review is made: `tests/ui/bdd/features/design_tour.feature` fills a simulated board with a week of real use
(macros, a vault password, two saved PCs, a paired computer with Claude) and screenshots every tab top to bottom at the
owner's iPhone SE (375 x 667) and on a desktop into `tests/.reports/tour/`. Each screen is then judged as a product
designer would, against HID-Fi's own look (the `:root` tokens and the SVG sprite in `hid_fi/web_ui.h`).

## The rules (each held by a guard once fixed)

1. **Colour means something.** The accent is the one action colour: a filled accent button is *the* thing to do
   on a card, at most one. Everything else is a quiet (tonal) button. Red is only for what cannot be undone, and is
   filled only inside the sheet that confirms it. Green is a status ("on", "online"), never a button.
2. **Say it in a line.** A control gets one short line of help at most; the reasoning lives behind "More". No
   paragraph walls under controls.
3. **People see words, not internals.** Counters, descriptor indices and protocol names go behind "Technical
   details", closed by default.
4. **Nothing is cut off.** A name, label or placeholder that a person needs is never truncated at the phone size;
   when space runs out, the layout changes (wraps, stacks), the words do not lose their ends.
5. **Grids are even.** Rows of keys and tiles divide evenly (no 7 + 5); chips in a key combination never split
   across lines; tiles in a row put their parts in the same place.
6. **Feedback is calm and in the right place.** A notice never covers the header or the thing being used, uses an
   icon that means what it says (info is not a check), and goes away on its own.

## Findings (iPhone SE, 2026-12-18) and status

| # | Where | What a person sees | Rule | Status |
|---|---|---|---|---|
| 1 | Everywhere | Green and red filled buttons beside blue ones: Unlock / Lock / Unlock, Start / End, Start / Stop, Set PIN / Turn off, Save, Send, Type, Open, Run | 1 | fixed |
| 2 | Every tab, Settings most | 106 help paragraphs, some 10+ lines; Settings is 8 screens on a phone | 2 | fixed |
| 3 | Settings > Computer | "Signals seen: string reads x10 (re-reads x5) - SET_IDLE x1 - ... indices 0,0,0,..." | 3 | fixed |
| 4 | Session > Saved PCs; AI > Terminal; Settings | "Office PC (Win...", "SANTHOSH's Ma...", "Recommended: choose your own pass...", "switching is inst...", placeholder "Name, as the computer's sear..." | 4 | fixed |
| 5 | Keyboard | F1-F12 as 7 + 5; a full-width green Enter louder than the keyboard | 1, 5 | fixed |
| 6 | Keys > shortcuts | Combos split mid-way ("Cmd + Shift +" / "G"); chips sit high in one tile, low in the next | 5 | fixed |
| 7 | Trackpad | "...wants to share its screen" sits over the header for seconds, with a success tick | 6 | fixed |
| 8 | Keyboard > Macros | The same terminal icon on every tile | 5 | fixed - each macro shows its initials in a tint from its name |
| 9 | Keys > Text shortcuts (empty) | A big "+ Add" box and a "+" in the header: two ways to say one thing | 2 | fixed - empty, one dashed "Add a text shortcut" |
| 10 | Settings > Pointer mode | A lowercase internal word ("relative") as a title | 3 | fixed |

## What changed (2026-12-18)

- **Colour:** one accent primary per card (Send, Unlock PC, Save, Open); green buttons gone (Enter, Type,
  Unlock, Start become quiet); Lock, End and Stop (stay awake) are not destructive and are quiet; red is an outline
  outside a confirming sheet and filled only inside it. Guarded by `tests/ui/test_design_rules.py`.
- **Help text:** any help line over three lines shows two and a quiet "More"; the full text stays for screen
  readers. Board-name, terminal and placeholder copy shortened. USB detection counters behind "Technical details".
- **Nothing cut:** list names and descriptions wrap; placeholders fit (checked by measuring the text).
- **Keyboard:** Esc spanning two rows beside F1-F6 / F7-F12.
- **Shortcuts:** on a Mac, ⌘ ⌥ ⇧ ⌃ as macOS's menus show them, one line, read aloud by name.
- **Notices:** above the tab bar, never over the header; an info icon for a request, a tick only for done; time
  on screen grows with the length (2.3-6 s).
- **Pocket for Android:** rebuilt in HID-Fi's tokens and the dashboard's own icons (generated from the sprite,
  checked in static tests), one primary per card, Remove behind the card's menu, status as dot + word + quiet hint,
  snackbar feedback; contrast of every text colour checked (WCAG AA); approved looks per Android version and width
  (`tests/golden/android`).

## Popups (2026-12-18, `design_tour.feature`: 20 popups opened with real content)

| # | Popup | What a person saw | Status |
|---|---|---|---|
| 11 | Knob, quick action | Icon picker listing internal ids ("vol", "bolt") | fixed - names ("Volume", "Lightning") and the chosen icon shown beside |
| 12 | Macro, knob, action, text, vault editors | Delete as a filled red button as loud as Save | fixed - quiet; filled red stays for the confirming popups (factory reset, a dangerous task) |
| 13 | Any popup | A notice already up sat over the popup's buttons | fixed - notices move above an open popup |
| 14 | Dangerous task | A non-text warning would show raw ("1", "true") | fixed - any non-text warning reads as the standard sentence |

## Companion window (2026-12-18)

| # | Where | What a person saw | Status |
|---|---|---|---|
| 15 | Card details, name | "Use this computer's name: ..." and "Clear name" as big bold accent links | fixed - small quiet links; the full sentence kept for screen readers |
| 16 | Card details | "Last answer 72154 min ago" | fixed - "50 days ago" |
| 17 | Card corner | The select box read as a stray dark square | fixed - visible edge and a faint tick |

## iPhone / Android setup page (2026-12-18)

| # | What a person saw | Status |
|---|---|---|
| 18 | No HID-Fi mark - a generic page, unlike the dashboard and the app | fixed - the mark on its gradient, as the dashboard draws it |
| 19 | "This code is not the one..." as a bare sentence on black, at the moment someone needs reassurance | fixed - the same page style, a titled card that says what to do |
| 20 | Light mode: the main button dark blue with dark text | fixed - white text; `pocket::the_setup_page_reads_in_dark_and_light` checks every text colour in both modes |
| 21 | "· 2 boards" breaking across lines | fixed - kept together |

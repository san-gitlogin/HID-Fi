# Keyboards for every language: research (stage 0)

2026-12-25. Research only: no product code changed. The plan and its rules are in `KEYBOARD_LANGUAGES.md`.
**Status: proposal, waiting for the owner's yes.**

## Measured on the owner's Mac (macOS 15, read only, no setting changed)

| Question | Result |
|---|---|
| Can a program read the computer's keyboard layouts? | Yes. 244 layouts, 143 main languages, 49 keys x 4 levels each, all in 0.1 s, also those not switched on |
| How big is that? | about 1 KB a layout; all 244 together 237 KB, 40 KB compressed. The firmware uses 2.08 MB of a 6.5 MB slot |
| Which layout is in use? | Read at once (here: ABC - India, same letters as US) |
| Does macOS accept inserted letters? | 14 of 14 samples right in a text box and in a password box: Tamil, Hindi, Arabic, Hebrew, Thai, Russian, Chinese, Korean, emoji, symbols |

The insertion test handed events to Apple's own text boxes inside a hidden test program. It does **not** prove Chrome, Word,
Terminal or a game, nor delivery through the system, nor the login screen.

### What is wrong today on a computer not set to US

Characters, of the 94 on a US keyboard, that come out different when the board types them. Read from the layouts, not typed;
a keyboard with the extra European key may differ by a character or two.

| Layout | Wrong | | Layout | Wrong |
|---|---|---|---|---|
| French | 52 | | Spanish, Italian, Swedish | 27 |
| French - PC | 50 | | Portuguese | 24 |
| Swiss German | 33 | | Brazilian ABNT2 | 15 |
| German, Turkish Q | 31 | | British | 1 |
| Russian | 75 | | US, ABC - India, Polish | 0 |

This hits passwords, macros and terminal commands, so it comes before any new language on the screen. Most of it is fixed by
pressing the right position; a few characters (`^`, `~`, a backtick) need an accent key and then Space. On Russian or Tamil
computers over 50 English characters are on no key: they need inserted letters or a switch of the computer's language.

## Found in other people's work

- Chrome Remote Desktop's host reads the layout of the window in front (once a second on Windows) and has a message that
  carries it to the other side. On Windows it goes through `GetForegroundWindow`, `GetKeyboardLayout`, `MapVirtualKeyEx` and
  `ToUnicodeEx`, and clears waiting accent keys, because reading can disturb them.
  So reading the layout is **not new**; do not claim it.
- Windows inserts letters with `SendInput` + `KEYEVENTF_UNICODE`. Windows blocks it for programs run as administrator
  and does not say that it did (Microsoft's documentation).
- macOS: about 20 units per event reported by developers; send in pieces, never cutting a letter.
- Linux: no single way on Wayland was confirmed. Our Ctrl+Shift+U entry stays the way there for now.
- The boot, disk-unlock and login screens can use another layout than the desktop (Fedora report).

### Layout data we could ship

| Source | Finding |
|---|---|
| xkeyboard-config (Linux) | free to use and change with its notices kept: first choice |
| Unicode CLDR keyboards 3.0 | free licence, but only 13 files today: too few |
| Keyman | 967 keyboard packages, 900 touch layouts; no licence found for the whole collection: check each one before use |
| Apple's and Microsoft's own layouts | read on the person's computer while in use; never copied into HID-Fi |
| Board library (arduino-esp32 3.3.12) | 11 European and Japanese tables besides US; not enough, and fixed at start |

## Proposed design: two ways, chosen openly

1. **Press the right key.** The Companion reads the computer's layout and gives the board a small table "character -> position
   and modifiers". The board types by it. No Companion: the person picks the computer's layout in Settings. This is also the
   only way at the login screen.
2. **Insert the letter.** For a character on no key of the computer's layout, the Companion inserts it. On a Mac this needs the
   person's permission for the HID-Fi app (Accessibility).

Rules that follow:

- One text goes one way from start to end. Board keys and inserted letters travel separately and could swap places.
- Companion lost in the middle: stop, say how much was typed, never continue another way.
- Shortcuts follow the letter: Ctrl+Z presses the key that means Z on that computer.
  Today, on a French Mac, Select all quits the app and Lock does not lock (`TEST_PLAN_KEYBOARD.md`): shortcuts go first.
- The table is tied to a computer and a layout; when the layout changes, it is read again before the next text.
- The password keeps today's way until the person has seen a test text come out right in a visible box.
- Chinese, Japanese and Korean: finished characters can be inserted; composing stays with the computer or the phone's own
  keyboard.

## Changed order of stages (the plan's stage 4 moves up)

1. Lock today's behaviour with tests. No change for anyone.
2. Right letters on other computers (way 1); the password last.
3. Inserted letters (way 2), first for the text box, where the phone's own keyboard already has every language.
4. Languages on our own keyboard: Settings, globe key, then the scripts in the plan's order.
5. Voice in other languages: its own decision.

Stage 3 gives every language early, without touching the on-screen keyboard's layout.

## Still to prove, before the stage that needs it

- Stage 2: reading the layout on a real Windows (terminal, Store apps, administrator windows); every key typed and read back
  on French and German; which layout the Mac and Windows login screens use.
- Stage 3: insertion in Chrome, Word, Terminal, password boxes and administrator windows; order and speed over WiFi; Linux.
- Stage 4: letters on old iPads; long labels; right to left; screen readers.
- arduino-esp32 `press()` cannot hold a table that changes; use positions (`pressRaw`) and prove US bytes stay identical.

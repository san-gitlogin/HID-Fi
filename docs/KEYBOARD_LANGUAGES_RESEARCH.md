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

## The open questions, answered (2026-12-26)

Asked by the owner: "research and get to know and be confident ... universal and support all languages". Every layout of all three
systems was read; on Windows a simulated USB keyboard (what the board is to a computer) typed on all of them in the Windows 11 VM.

### Shortcuts: solved for every layout

| System | Layouts | Result |
|---|---|---|
| Windows 11 | 218 | All have every A-Z shortcut key. Typed as a USB keyboard: right on 218 of 218 |
| macOS 15 | 244 | 233 give all of A-Z with Cmd held, also Russian, Arabic, Tamil. 11 (Akan, Azeri, the Sami layouts, Turkmen) lack 1 to 4 letters |
| Linux | 597 | Read, not typed. Latin ones: the letter's key. Others: GTK, Qt and Firefox look for a Latin layout second in the person's list (their source). With none, a normal keyboard fails there too |

So shortcuts need the computer's layout and nothing else. On most non-Latin layouts the letters sit where US has them; not on all
(Windows: Latvian, two Bulgarian ones, Macedonian; Mac: Tifinagh). macOS also moves some **symbol** shortcuts by itself (Cmd+[ is
Cmd+o-umlaut on German; Apple does not publish the list): letters first, symbols each measured or left out and said so.

### Text by pressing keys

- Windows, typed and read back: **210 of 218 layouts exact** for every character the layout has. Seven Chinese, Japanese and Korean
  entries were not active (language not installed), which the test noticed. One, Tamil Anjal, types Tamil although Windows' own table
  says Latin letters; the reason was not found.
- All 94 US characters can be typed by keys on 103 of 244 Mac layouts and 342 of 597 Linux ones (computed) and 95 of 218
  Windows ones. The others need inserted letters for some or most of English.
- The first run had 26 wrong. Three lessons: accent key + Space does not always give the accent (read the result, never assume it);
  a layout switch takes time and can fail (ask which one is active, before the text); the recorder itself could not show all scripts.

### Inserted letters (18 samples: 15 scripts, emoji families, symbols)

| Where | Result |
|---|---|
| Windows: Chrome text, password, text area, editor; Windows Terminal; old console | 18 of 18 each |
| Windows Notepad | loses or repeats letters at 4 ms on a cold computer and when a word goes at once; right at 15 ms and slower, cold and warm |
| Mac: Chromium and WebKit, text, password, editor | 107 of 108. Khmer in Chromium's password box comes out in the wrong order letter by letter (every time), right as a whole word (every time) |
| Mac: Terminal, Word, Firefox | not run |

So the two systems need **opposite** ways: Windows one letter at a time, 15 ms apart; Mac whole words, up to about 20 units.
Windows does not say when it blocks insertion into a window run as administrator (Microsoft): compare rights first, and say so.

### Chinese, Japanese and Korean typing helpers (IME) on Windows

A new danger, for today's product too. With the helper on, keys for `hello` became Korean or Japanese letters; insertion lost a Chinese
comma and turned a Japanese word wrong. Password boxes were safe. With the helper closed for the length of the text and then put
back: 18 of 18 in all three. macOS: others report insertion passes an active helper; not measured here.

### Lock and sign-in screens

- **Windows**: the lock screen and the sign-in screen after a restart both used the layout of the person's own list and show its name;
  the old registry value under `.DEFAULT` that guides name did not decide it. On a French Windows after a restart, a 24-character test
  password typed the way v5.0 does was refused; typed by the French table it signed in at the first try.
- **Mac**: `nvram prev-lang:kbd` holds the start-up layout (here the same number as the layout in use, -3), so the Companion can
  read it and warn when they differ. People report a US start-up screen on Macs with FileVault. Not tried: needs a restart of the Mac.
- **BitLocker** start screen: a guide says it follows the Windows installation language. Linux disk unlock: its own setting.
  For these a person chooses "layout at start-up" for the Saved PC.

### Linux: inserted letters depend on the desktop

KDE Plasma 6.8 takes finished text from a program (merged 2026-07-01, read in KWin's source). GNOME: proposed, not found in its main
code. Sway and similar: through a virtual keyboard with its own table. Elsewhere Ctrl+Shift+U stays, and the page says so.

### What "every language" can honestly mean

- Any character in Unicode 18 (175 scripts) can be **inserted**; the person types it with the phone's own keyboard or ours.
- **Our own keyboard** can only show languages somebody made a layout for: about 60 scripts are on keys in the three systems together,
  Keyman names over 2,000 languages (licence checked one by one).
- Ethnologue: about 7,168 living languages, about 4,178 with a writing system. For the rest no keyboard exists anywhere: that is
  voice, later.

### Decisions this gives

1. Ask the computer for its layout just before typing; never remember it blindly.
2. Prove a layout with a visible test line before a password uses it. This also catches a table that lies (Tamil Anjal).
3. Insertion: Windows by letter at 15 ms, Mac by word, helper closed and put back, rights compared first.
4. A Saved PC keeps its start-up layout apart from the desktop one.
5. No Companion: the person picks the layout from the free Linux collection; the test line proves it.

Sources: Microsoft Learn (SendInput), Apple Developer Forums 810390, the source of GTK, Qt, Firefox and KWin, xkeyboard-config,
zed.dev/blog/keyboard-localization, who-t.blogspot.com 2026/07, github.com/AFK-surf/monoid pull 14602, ctrl.blog (BitLocker),
unicode.org, ethnologue.com, keyman.com. Tools and raw results: the owner's SSD, `HIDFi-backups/keyboard-research-2026-12-26`; they
become the automated tests of stage 2. The layouts' own data stays out of this public repository.

## Still to prove, before the stage that needs it

- Stage 2: real Linux desktops; the Mac's start-up screen; symbol shortcuts on a Mac; why Tamil Anjal differs; the real board, not
  the simulated keyboard, on French and German.
- Stage 3: insertion into Word, the Mac's Terminal, Firefox and administrator windows; an IME on a Mac; order and speed over WiFi.
- Stage 4: letters on old iPads; long labels; right to left; screen readers.
- arduino-esp32 `press()` cannot hold a table that changes; use positions (`pressRaw`) and prove US bytes stay identical.

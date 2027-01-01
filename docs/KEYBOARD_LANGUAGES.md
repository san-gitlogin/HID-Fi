# TODO: every language on the keyboard

**Status 2026-12-26: stages 1 to 3 built and tested on this Mac and the Windows VM, typing and shortcuts also on a real board (not yet the Companion's part), not released (D-56,
D-57; order of stages in `KEYBOARD_LANGUAGES_RESEARCH.md`). Left: stage 4, languages on our own on-screen keyboard; Linux on Wayland; voice.**

**Criticality: HIGHEST. The keyboard is the core of HID-Fi.** Unlocking, macros, terminal tasks, shortcuts and the AI all
type through the same code. A mistake here does not look like a bug in "languages": it is a wrong password, a changed
terminal command, or a key that stays down. Build it slowly, one stage per release, each with its own way back.

## What the owner wants

- Every language in the world, not one or two. English is always there and is the default.
- Languages are picked in Settings; the Keyboard tab switches between the picked ones quickly.
- Pick Tamil on the phone, type, and Tamil appears, whatever language the computer is set to.
- The layout and responsiveness of the dashboard must not get worse.

## The facts to design around

1. A USB keyboard sends key **positions**. The computer's own language setting decides the letter. A keyboard with Tamil
   printed on it types English on a computer set to English.
2. Today the board types US layout only. On a computer set to another layout, some letters and symbols come out wrong, also in
   passwords. The dashboard has one English keyboard in four sizes (`KB_TIERS` in `web_ui.h`).
3. Two ways to get the right letter:
   - **The Companion inserts the letter itself.** Independent of the computer's setting. Not built.
   - **The board presses the position** that means this letter in the computer's layout. The computer must be set to that
     language. The only way without the Companion; assume it is also the only way at the login screen.
4. The board can type any character by its code on macOS and Linux after a setting on that computer (`typeUnicode`). There is
   no such way on Windows without changing Windows.
5. Chinese, Japanese and Korean are composed by the computer's input method. We show the keys; the computer shows choices.

## What depends on the keyboard (check every one, every stage)

The full map, every situation and its test: [TEST_PLAN_KEYBOARD.md](TEST_PLAN_KEYBOARD.md). In short:

| Part | What goes wrong if this is careless |
|---|---|
| Unlock (password) | wrong password, the account locks after a few tries |
| Terminal and AI commands | a changed command runs: `/`, `-`, `\|`, `"` sit elsewhere on other layouts |
| Shortcuts and the remote's actions | Ctrl+Z becomes Ctrl+Y or Ctrl+W: must follow the letter, not the position |
| Macros, `steps`, Open app | saved ones must keep doing exactly what they do now |
| Typing pace (D-18), Pause, Stop | a letter made of several characters must never be cut in the middle |
| Held and latched Shift/Ctrl/Alt | a language switch while a key is held must release it first (`releaseAllHeld`) |
| Both keyboards | the Keyboard tab and the deck under the trackpad share one state |
| Four sizes, rotation, fullscreen, old iPads | long labels, right-to-left, fonts missing on old devices |

## Rules that may not be broken

- With only English picked, the dashboard looks the same and the board sends **exactly** the same bytes as before.
- The unlock password never changes its way of typing by itself. Any change is tried in a visible text box first.
- Never guess silently. When the keys shown and the computer's language differ, say so and offer the fix.
- What cannot be typed is reported, never replaced by something else.
- Commands from the terminal and the AI are proven to have arrived unchanged before Enter (D-28).
- Only the picked languages are loaded. The key path stays as fast as now: measured against the last release.
- A language is listed only when it passed on a real macOS and a real Windows. No "should work".

## Stages (one release each)

0. **Research.** Layout data: Unicode CLDR keyboards and others - licence, coverage, size. Reading the computer's layout:
   macOS known (`TISCopyCurrentKeyboardLayoutInputSource`, `UCKeyTranslate`), Windows to be confirmed. Inserting text: which
   apps refuse it, password fields, Tamil and emoji in one piece. The extra key of European keyboards. A decision entry.
1. **Lock today's behaviour.** Record the bytes of every key, every shortcut, a macro, a password and a terminal command, and
   pictures of all four sizes. These tests stay for good and must pass before any language code is written.
2. **Right letters without a new keyboard.** French and German computers: typed text, macros, shortcuts, commands; the
   password last.
3. **Choose and switch.** Languages in Settings (search, add, remove, order), a globe key that is hidden with English alone.
4. **The Companion inserts letters**, and tells the dashboard which language the computer is set to.
5. **More kinds, in this order:** Russian and Greek; Arabic and Hebrew (right to left); Tamil, Hindi and Thai (joined letters);
   Chinese, Japanese and Korean. Then the rest in batches.
6. **Voice in other languages**, as a download per language (today: English only; TinyASR has models for 75 languages, docs/SPEECH.md). Its own decision.

## Tests each language must pass

- Every key, plain and with Shift, AltGr and accent keys, on real macOS and Windows: typed, read back, compared.
- The computer set to the same language, to another one, and changed in the middle of a text.
- Companion there, gone, and lost in the middle of a text.
- Shortcuts, a macro, a terminal command and a password (a test account, never the owner's) in that language.
- Every size and rotation: nothing cut, nothing smaller to hit than now, readable by a screen reader.
- Planted bugs: two swapped keys, a lost Shift, a letter cut in half must each be noticed.

## Before release

Off for everyone who does not pick a language. A trial on 4C39EC first, never on the owner's personal board. Back to English
with one tap, and an update back to the version before must keep working with the saved settings.

# Everything in HID-Fi that types: the map, the rules and the tests

Owner, 2026-12-25: "Pay attention to each and every tab and minute details and get to know what depends on what how who when
why where and have the plan to not miss out anything ... automated tests ... all use cases, edge cases, failure scenarios,
NFRs". For [KEYBOARD_LANGUAGES.md](KEYBOARD_LANGUAGES.md); facts and numbers in
[KEYBOARD_LANGUAGES_RESEARCH.md](KEYBOARD_LANGUAGES_RESEARCH.md).

This is a map, not a claim. **AUTO**: a test proves it today. **STAGE n**: the test is written in that stage, before the
code it guards. **HANDS**: only a person or a real login screen can show it.

Risks, worst first: **R1** a wrong shortcut destroys or closes something; **R2** a wrong password locks an account, or a secret
lands in the wrong place; **R3** HID-Fi says "locked" and the computer is open; **R4** a key stays down; **R5** a changed command
runs; **R6** a silent wrong letter; **R7** slower or less responsive; **R8** the page looks or works worse.

## What the audit found (2026-12-25)

Worked out from the layouts macOS has, for our own list of 141 Mac and 142 Windows shortcuts. Letters only; not yet typed on such
a computer.

| Computer | We send | It receives | So |
|---|---|---|---|
| Mac, French | Select all, Cmd+A | Cmd+Q | **the app quits** |
| Mac, French | Lock the screen, Ctrl+Cmd+Q | Ctrl+Cmd+A | **not locked, while the board says "locked"** |
| French | Undo | Cmd/Ctrl+W | **the window closes** |
| French | Close window | Cmd/Ctrl+Z | undoes the last change |
| German | Undo / Redo (Windows) | swapped | |

14 Mac and 10 Windows shortcuts press a wrong letter on French, 4 and 3 on German; shortcuts with symbols add more. On Russian, Tamil
and similar computers the system may use the Latin letter for shortcuts by itself: measure first, never assume.

Also: `hidKeyFor` still lets one raw byte >= 0x80 through (an open item in AGENTS.md); fixed in stage 1.

## The map

Kinds: **TEXT** the character must arrive. **SHORTCUT** the key that means this letter on that computer. **POSITION** the physical
place, never translated. **SAME** keys that are alike on every layout (Enter, arrows, F-keys, modifiers). **SECRET** as TEXT, never
shown or logged, changed last. **INNER** used by the others. `tests/static/test_keyboard_map.py` fails when the code has a typing
function, command or dashboard sender that is not here.

<!-- map:begin -->
| Function | Where a person meets it | Kind |
|---|---|---|
| `handleType` | Keys: Type box, text shortcuts; the phone-keyboard box under the trackpad and beside the screen; voice text; the AI's text; `hidfi.py`, MCP | TEXT |
| `handlePress` | Keys: custom combo; the shortcut list; Media: knobs and quick actions; the AI's keys; Settings: Mac setup | SHORTCUT, but Mac setup is POSITION |
| `miniKeys` | A Mini's button (the home's book says which shortcut): same queue and rules as `handlePress`, unknown names press nothing | SHORTCUT |
| `handleKeyDown` | On-screen keyboards and app switcher when the fast channel is down | see "On-screen keys" |
| `handleKeyUp` | Letting go of one: the position that was pressed, not the letter's new one | see "On-screen keys" |
| `onWsEvent` | On-screen keyboards (Keys tab, trackpad deck) and app switcher, the fast channel | see "On-screen keys" |
| `runMacroLine` | Keys: macros; `key` lines SHORTCUT, `text` and bare lines TEXT | TEXT, SHORTCUT |
| `handleSteps` | `steps` from agents and tools: do, open, run, type, key | TEXT, SHORTCUT |
| `handleDo` | The board's 83 named actions | SHORTCUT |
| `handleGesture` | Trackpad gestures, pinch zoom, quick actions, back/forward | SHORTCUT |
| `handlePresenter` | Session: Next, Prev, Start, End are SAME; Black and White type b and w | SHORTCUT |
| `handleLock` | Session: Lock, Lock then unlock | SHORTCUT |
| `handleUnlock` | Session: Unlock PC, Saved PCs, Lock then unlock | SECRET |
| `handleVaultType` | Keys: Passwords | SECRET |
| `handleOpen` | Keys: Open an app | TEXT, SHORTCUT |
| `openApp` | The computer's search, the app's name, Enter | TEXT, SHORTCUT |
| `runLine` | The run box: Win+R, Alt+F2 | TEXT, SHORTCUT |
| `termOpen` | AI: a terminal task opens its window | TEXT, SHORTCUT |
| `termType` | AI: the command in its wrapper, base64 and symbols | TEXT, exact or not run (D-28) |
| `handleTermStop` | AI: Stop, Ctrl+C and closing the window | SHORTCUT, TEXT |
| `handleMouseClick` | A click with modifiers, from agents and tools | SAME |
| `pressModifiersOnly` | A click with Ctrl, Shift, Alt or Cmd held | SAME |
| `handleUnicodeTest` | Settings: Test on macOS / Linux | TEXT |
| `handleKbTest` | Settings: the test line for the computer's keyboard layout | TEXT |
| `screenKey` | One key of the on-screen keyboards, both channels | see "On-screen keys" |
| `handleTestHid` | Settings: test the keyboard; `test_hid` | TEXT |
| `loop` | The BOOT button types "HID OK" | TEXT |
| `typeUnicode` | Emoji and symbols: Option + hex, Ctrl+Shift+U + hex. The digits and a-f are keys too: wrong on AZERTY | INNER |
| `typeHex` | as above | INNER |
| `typeOneAt` | One character of any text | INNER |
| `typeAscii` | One plain character | INNER |
| `typerAddCombo` | A shortcut asked for while text types: keeps its place in the text | INNER |
| `typerKey` | Plays a planned key | INNER |
| `kbPress` | Press or record | INNER |
| `comboKeys` | Presses one half of a shortcut | INNER |
| `pressKeyCombo` | A whole shortcut | INNER |
| `pressQueued` | A shortcut without waiting | INNER |
| `pressAct` | Plays the queue | INNER |

Commands: `type` `press` `key_down` `key_up` `macro_run` `steps` `do` `gesture` `presenter` `lock` `unlock` `vault_type` `open`
`term_run` `term_stop` `unicode_test` `kb_test` `test_hid` `mouse_click`
<!-- map:end -->

Not keys, unchanged by any layout: Media, Sleep/Wake, mouse, gamepad, stay awake. HID-Fi Pocket (phone) opens the dashboard; it types
nothing itself. Boxes typed into on the **phone** (names, WiFi, PIN digits, search) are not sent as keys; they only need to accept every
language, and the PIN boxes stay digits.

## Who decides what, and when

| Question | Rule |
|---|---|
| Which layout? | 1. set by hand for this computer; 2. read by the paired Companion on **this** USB; 3. US, exactly as today |
| Several computers | Kept per computer. A board moved to another one never uses the last one's layout |
| A Saved PC | Carries its own login layout beside its OS: the login screen can differ from the desktop |
| Two layouts on one computer | The one in use when the text starts. Changed in the middle: stop between characters and say so |
| Two phones | The layout belongs to the computer, not to a phone; both show the same |
| Not sure | Shortcuts and text as today; the page says it is not sure. Never a guess in silence |

**On-screen keys.** The label is what arrives. The board remembers which position it pressed for a finger and lifts exactly that one, also
when the layout changes in between. Keys that need AltGr or a lifted Shift put the person's own held modifiers back afterwards. For
games and remote desktops a "by position" choice stays possible.

## Situations and tests

Every row runs on US first: **no byte may differ from v5.0**.

| ID | Situation | Expected | Risk | Proof |
|---|---|---|---|---|
| K1 | Plain text on US, every character, every OS mode | same reports and times as v5.0 | R6 | AUTO test_typing golden |
| K2 | Every language's text, bad UTF-8 | right or counted as skipped | R6 | AUTO test_typing corpus |
| K3 | Every built-in shortcut, action, gesture, presenter key, lock, unlock, open: the bytes | recorded from v5.0 | R1 | AUTO test_keys golden keys_v5 |
| K4 | A new way of typing appears in the code | this map must name it | all | AUTO test_keyboard_map |
| K5 | Every screen size of both keyboards with English alone | same picture and controls as v5.0 | R8 | AUTO layout matrix; compared with v5.0 picture by picture 2026-12-26 |
| K6 | Raw bytes >= 0x80 as a key name, on every channel | refused | R4 | AUTO test_keys |
| S1 | Each shortcut on French, German, Spanish, Turkish, Dvorak | the letter's key | R1 | AUTO test_keymap |
| S2 | Each shortcut on Russian, Greek, Arabic, Hebrew, Tamil | whatever that system really needs, measured | R1 | AUTO test_keymap (the table; measured on Windows and macOS) |
| S3 | Cmd+Shift+3, Ctrl+1, zoom with = and - | what that system needs: digit row moves on AZERTY | R1 | AUTO test_keymap |
| S4 | Lock on a layout where the key moved | locks; "locked" is never said on a wrong key | R3 | AUTO test_keymap; HANDS |
| S5 | A shortcut whose letter is on no key | not pressed, and said | R1 | AUTO test_keymap |
| S6 | Mac setup's two keys on any layout | the same two positions | R6 | AUTO test_keys |
| S7 | A symbol shortcut that macOS moves by itself (Cmd+[ on German) | measured key, or not pressed and said | R1 | AUTO test_keymap: said, not guessed |
| S8 | A layout with no key for the letter (11 Mac layouts) | not pressed, and said; other shortcuts work | R1 | AUTO test_keymap |
| T1 | All 94 characters on each layout, typed and read back | exact | R6 | AUTO test_keymap |
| T2 | Accent keys: ^ ~ and backtick alone, before a vowel, last in the text | exact; none left waiting | R6 | AUTO test_keymap |
| T3 | Caps Lock on, Shift held by a real keyboard | exact, and put back | R6 | AUTO test_keymap (Caps Lock); a second real keyboard HANDS |
| T4 | A slow pace, natural rhythm, pause, stop, a shortcut in the middle | never inside a character | R4 | AUTO test_typer, test_keymap |
| T5 | 4096 bytes of Tamil (about 1365 letters), Hindi joined letters, a family emoji | whole, or refused; the count is in what a person sees as characters | R6 | AUTO insert.rs, talk.rs, insert_real.py |
| T6 | Layout changed in the middle of a text | stops between characters, says how far | R6 | AUTO test_keymap |
| T7 | Text no key and no app can type | reported, nothing replaced | R6 | AUTO test_keymap, any_language.feature |
| T8 | Chinese, Japanese or Korean helper on, English text or a macro sent | exact; the helper is put back as it was | R6 | AUTO insert_ime.py (Windows); by keys: refused, test_keymap; macOS open |
| T9 | The computer's table is wrong (Tamil Anjal) or the layout did not really switch | the test line notices; nothing secret typed | R2, R6 | the test line; HANDS for Tamil Anjal |
| T10 | Accent + Space gives something else than the accent | the table holds what really arrives | R6 | AUTO test_keymap |
| P1 | Password with / @ # " ^ ~ on another layout | exact in a visible test first | R2 | AUTO test_keymap |
| P2 | Password that cannot be typed there | **not typed at all**, said why, no Enter | R2 | AUTO test_keymap |
| P3 | Login screen's layout differs from the desktop | the Saved PC's own layout | R2 | AUTO test_keymap; HANDS |
| P4 | Vault secret into a text box, a terminal, the wrong window | typed as now; never sent to the Companion or a log | R2 | AUTO test_keymap |
| P5 | An old Saved PC from v5.0 | types exactly as in v5.0 | R2 | AUTO test_keys |
| P6 | A freshly started French Windows, sign-in screen | signs in at the first try; US positions stay refused | R2 | STAGE 2 (done by hand in the VM 2026-12-26) |
| P7 | The Mac's start-up layout differs from the desktop's | warned before the password is saved | R2 | open: needs a Mac restart |
| C1 | Terminal task on each layout, bash, zsh, PowerShell | arrives exact, or never runs | R5 | AUTO US; dry run on every system; a layout on a real board HANDS |
| C2 | The AI presses keys or types | same rules; "not done" when it could not | R5 | AUTO test_keymap |
| C3 | Open an app: search box, app names in another language | the right name | R6 | AUTO test_keymap; another language STAGE 4 |
| C4 | Emoji entry on a Mac or Linux with AZERTY | right hex digits | R6 | AUTO test_keymap |
| A1 | Companion missing, older, busy, restarted, not paired, no permission | keys only, and the page says what is missing | R6 | AUTO model.rs, any_language.feature |
| A2 | Companion lost in the middle of a text | stops, says how much arrived, never finishes another way | R6 | AUTO any_language.feature, talk.rs |
| A3 | The paired Companion is on another computer than the USB cable | never used for text | R2 | AUTO: a ticket counts only where the board is plugged in (server.rs), any_language.feature |
| A4 | A false or broken layout table, a replayed or forged letter message | refused; US stays | R1, R2 | AUTO test_companion, test_keymap |
| A5 | A window run as administrator, a password box, a terminal, a game | right, or said that it did not arrive | R6 | AUTO insert_real.py; an administrator's window, tried by hand in the VM 2026-12-26: recognised, nothing sent, said |
| A6 | Insertion on a cold, busy computer (Notepad) | exact: Windows one letter per 15 ms | R6 | AUTO insert_ime.py |
| A7 | Joined scripts in a password box (Khmer in Chromium on a Mac) | exact: whole words | R2 | AUTO insert_real.py |
| A8 | The program inserting letters dies with the helper closed | the helper comes back on the next start | R6 | it is put back also after a crash inside; a killed program leaves it off: open |
| H1 | Language, tab, size or rotation changes while a key or modifier is held | released first | R4 | AUTO test_keymap; languages STAGE 4 |
| H2 | Phone asleep, WiFi lost, board unplugged with a key down | released | R4 | AUTO US; layouts test_keymap (release-all) |
| U1 | Languages: search, add, remove, order, last one removed, saving refused, storage nearly full | English always stays; nothing lost | R8 | STAGE 4 |
| U2 | Globe key with English alone | not there | R8 | STAGE 4 |
| U3 | Long labels, right to left, old iPad fonts, largest text, high contrast, VoiceOver, TalkBack, Reduce Motion | readable, named, nothing cut, nothing smaller to hit | R8 | STAGE 4 |
| U4 | One finger only: Shift, AltGr, accent keys | by plain taps, never only by a hold | R8 | STAGE 4 |
| V1 | Update from v5.0, back to v5.0, factory reset, a lost power supply while saving | settings kept, ignored, erased, whole | R2 | AUTO test_keymap (left-over keys); a real update HANDS |
| V2 | A dashboard kept open from before an update | still types as before | R6 | the page comes from the board: it changes with it |
| X1 | Random use: languages, layouts, keys, texts, unplugging, two phones | promises: no key left down, no wrong shortcut, no secret elsewhere | all | AUTO test_keymap, grows |

Every guard gets a planted fault that it must notice: two keys swapped, a lost Shift, a lost lift, a letter cut in half, a wrong
computer's table.

## Limits (NFRs)

Measured against v5.0 on the same machine, on a quiet computer and under load.

| What | Limit |
|---|---|
| Key to computer, p95 | the test's 60 ms limit, and no slower than v5.0 beyond the noise |
| Typing speed at every pace | the same on US |
| The board's loop | no new wait in it; pointer and dashboard as smooth as v5.0 while typing |
| Looking up a character on the board | constant time; no allocation per key |
| Board memory and storage | the table has a fixed greatest size; set from measurement in stage 2, checked by the build test |
| Dashboard | the page's size and drawing budgets hold; only chosen languages are loaded |
| Without internet | everything keeps working |
| Privacy | the Companion reads the layout, never what is typed; no text or secret in a log |
| Safety | tables and letters only over the paired, signed link |
| Way back | one tap to "as before" (US); an update back to v5.0 works |

## How each stage is finished

1. A decision entry in DECISIONS.md, before the behaviour changes.
2. Tests first, seen to fail; then the code; then planted faults.
3. `COMMANDS.md`, the simulated board and its contract, scenarios, the coverage contract, all 500+ screens.
4. Real computers: macOS and the Windows VM for each layout that is listed; Linux in its own tier.
5. Desk with the COM cable: board, e2e, soak; compared with v5.0. DA1A2C is never used.
6. Looked at as a person on every size. Then the owner tries it; a release only on the owner's word.

| Stage | Contains | Done when |
|---|---|---|
| 1 | K3, K5, K6, S6, P5: today is recorded. The only behaviour change is K6 | green twice, planted faults seen |
| 2a | Reading the layout, showing it in Settings; typing unchanged | right on macOS and Windows |
| 2b | Shortcuts and Lock | S1-S5, S7, S8 |
| 2c | Text, macros, commands, emoji entry, on-screen keys | T, C, H |
| 2d | Passwords | P1-P7 |
| 3 | Letters inserted by the Companion, from the text box | T5, A1-A8 |
| 4 | Languages on our own keyboard, one group of scripts at a time | U1-U4 |

## Not known yet

Most questions of 2026-12-25 were measured on 2026-12-26: see "The open questions, answered" in the research. Left: a real Linux
desktop, the Mac's start-up screen, symbol shortcuts on a Mac, typing helpers on a Mac, Word, the Mac's Terminal, Firefox and
administrator windows. Each is measured before the stage that needs it, and a bad answer changes the plan.

# Voice from the dashboard: the whole flow, what can go wrong at each hop, and what is proven

Owner, 2026-12-17: "look at failure cases, interruption cases, disruption cases, sudden change cases, unintentional
action, intentional action, MITM attacks, DOS attacks ... the new feature involves lots of other applications ...
have a map on the entire flow and work upon it." And: "why do you sound confident with just those cases, I myself
can't be that confident."

So this file is a map, not a claim. Each case has a status, and only **AUTO** means a test proves it:
- **AUTO** - an automated test proves it (the test is named).
- **BUILT** - the behaviour exists but nothing proves it yet (a gap in testing).
- **GAP** - not handled yet (a gap in the product).
- **MANUAL** - only a real phone can show it (and why).

Risks, worst first: **R1** something runs that nobody asked for; **R2** the microphone listens when it should not;
**R3** someone else gets the text, a ticket or the screen; **R4** a dead end with no way back; **R5** a wrong or
silent failure; **R6** it slows the board, the screen or the computer; **R7** it looks or works badly on a small,
old or assistive-tech phone.

## The flow

```
 H0  phone: the dashboard (http://board), on some tab, maybe the Screen live, maybe a task running
  |  tap the mic (AI tab, or the floating mic on any tab)
 H1  dashboard -> board (WebSocket): companion_list          (signed in? which computers are online with voice?)
 H2  board <- Companion heartbeats every 20 s                (voice flag, address, nonce)
 H3  dashboard -> board: voice ticket                        (board-signed, one use, names the Companion's nonce)
 H4  a new tab opens (named hidfi-voice)                     (blocked? already open? the dashboard keeps its handle)
 H5  phone -> Companion: TLS on the screen port              (its own certificate, accepted once per phone)
 H6  page -> Companion: POST /voice/session (ticket)         (a 15-minute session)
 H7  page: the microphone                                    (permission, hardware, other apps)
 H8  page: recording                                         (hold or tap; level, timer; limits)
 H9  page -> Companion: POST /voice/stt (WAV)                (upload over WiFi)
 H10 Companion: speech to text (TinyASR, docs/SPEECH.md)     (the model, the CPU, other work on the computer)
 H11 page -> dashboard: postMessage(text)                    (only to the tab that opened it)
 H12 dashboard: back to where the person was; the text in "Find a task"; the matches shown
 H13 the person taps a task (dangerous ones ask twice); arguments filled or asked
 H14 the board types / the Companion runs it; the banner on every tab; Stop
 H15 the result shown where the person is; voice can be used again
```

## H0-H1: starting
| ID | Case | Kind | Status |
|---|---|---|---|
| S1 | Signed out: the mic asks for the PIN, never "no Companion" | unintended | AUTO computer_tasks E7 |
| S2 | PIN prompt closed: the next tap asks again (was stuck until reload) | unintended | AUTO computer_tasks E7 |
| S3 | No Companion online: says so, opens nothing | failure | AUTO computer_tasks E8 |
| S4 | Companion from before voice: "update", opens nothing | failure | AUTO computer_tasks A1 |
| S5 | Two computers, one with voice: that one | sudden change | AUTO computer_tasks E6 |
| S6 | Two computers both with voice: the one this board is plugged into | ambiguity | GAP (first online is used) |
| S7 | Mic tapped twice quickly: one voice tab, one ticket | unintended | AUTO computer_tasks S7; test_voice_cases S7 (two presses while it opens: one recording - a real bug, fixed) |
| S8 | Floating mic on every tab, covering nothing, at every size | owner ask | AUTO computer_tasks S8/S8b; layout matrix 'top bar voice mic'. A bottom-right floating mic was measured to cover something on 6 of 9 tabs, so the mic is in the top bar |
| S9 | Board connection drops between tap and reply | disruption | BUILT (send timeout) - not proven |

## H2-H3: ticket
| ID | Case | Kind | Status |
|---|---|---|---|
| T1 | Ticket used twice | attack/replay | AUTO voice.rs, test_voice_page bad ticket |
| T2 | Ticket from another board / forged | attack | AUTO voice.rs gate |
| T3 | Ticket runs out during the certificate step: fresh one from the dashboard, no action | interruption | AUTO test_voice_page, computer_tasks fresh ticket |
| T4 | Fresh ticket asked by any other page: nothing sent | attack | AUTO computer_tasks |
| T5 | **A voice ticket is also a screen ticket** - a man in the middle who passes the warning could watch the screen | attack (MITM) | AUTO server gate (each refused for the other); computer_tasks (the board was asked for a voice ticket) |
| T6 | Board restarted / Companion restarted between ticket and use (nonce unknown) | sudden change | BUILT (fresh ticket) - not proven |
| T7 | Why a ticket was refused is logged, never the ticket | diagnosis | AUTO server gate |

## H4-H5: the tab and the secure connection
| ID | Case | Kind | Status |
|---|---|---|---|
| N1 | Browser blocks the tab: one more tap, handle kept | failure | AUTO computer_tasks |
| N2 | Certificate warning in the phone's words | first use | AUTO computer_tasks |
| N3 | Companion has no voice page (TLS fails) | failure | AUTO (S4 prevents it) |
| N4 | The certificate changed (app folder reset): warned again | sudden change | MANUAL (Safari's own page) |
| N5 | MITM with another certificate: Safari warns; the ticket would be exposed | attack | GAP - T5 limits the damage to voice |
| N6 | An old voice tab is reused for a new tap | unintended | BUILT (named tab) - not proven |
| N7 | TLS flood / slow handshake (slowloris) on the screen port | DoS | BUILT (20 s timeouts, 10 connections) - not proven |

## H6: session
| ID | Case | Kind | Status |
|---|---|---|---|
| E1s | Audio only with a live session | attack | AUTO voice.rs |
| E2s | Session runs out (15 min) while the page stays open: renewed by itself, the recording kept | interruption | AUTO test_voice_cases E2s (renewed, same recording) - failed once in WebKit, not reproduced in 6 runs; diagnostics added |
| E3s | Companion restarts: sessions gone; renewed by itself | sudden change | BUILT (same path as E2s) - not proven with a real restart |
| E4s | Session flood: at most 32, oldest forgotten | DoS | AUTO? partial - not proven by a test |

## H7: microphone
| ID | Case | Kind | Status |
|---|---|---|---|
| M1 | Denied: where to allow it (iOS words on an iPhone) | first use | AUTO test_voice_cases M1 (Chromium + WebKit; iPhone words) |
| M2 | Allowed after a denial: works without reload | recovery | AUTO test_voice_cases M2 |
| M3 | No microphone / busy (a call): its own message | failure | AUTO test_voice_cases M1_M3 |
| M4 | Headset unplugged / Bluetooth gone mid-recording (track ends) | sudden change | GAP |
| M5 | Mic let go when idle (20 s) and when the page is left | R2 | AUTO test_voice_cases M5, R6 |
| M6 | iOS permission prompt and the mic indicator | first use | MANUAL |

## H8: recording
| ID | Case | Kind | Status |
|---|---|---|---|
| R1r | Hold / tap-tap | normal | AUTO test_voice_page |
| R2r | Too short (<0.4 s) | unintended | AUTO test_voice_cases R2 |
| R3r | Someone who speaks slowly (disability, thinking): no 30 s wall; the limit is what the upload allows (~60 s), shown counting down | accessibility | AUTO test_voice_cases R3 (60 s, last 15 s counted down) |
| R4r | Silence | normal | AUTO test_voice_page |
| R5r | Second press while understanding | unintended | AUTO test_voice_cases R5 |
| R6r | Page left / call comes in while listening: stops, nothing sent | interruption | AUTO test_voice_cases R6 |
| R7r | Touch cancelled by the OS (scroll, notification) | interruption | BUILT - test pending |
| R8r | Keyboard / switch control / VoiceOver | accessibility | BUILT (keys) - test pending |
| R9r | Cancel a recording without sending | intentional | AUTO test_voice_cases R9 (Cancel) |

## H9-H10: upload and recognition
| ID | Case | Kind | Status |
|---|---|---|---|
| U1 | WiFi drops during upload: says so, the recording kept, Try again resends | disruption | AUTO test_voice_cases U1 (Send again, the same recording) |
| U2 | Companion closed mid-upload | sudden change | AUTO test_voice_cases U2 |
| U3 | A fault in the speech engine: one sentence is lost, it is said, the next one works | failure | AUTO test_voice_cases U3 |
| U4 | Model file damaged or exchanged: cannot be, it is part of the app; a build takes only the one of speech.json | attack/failure | AUTO hidfi-stt build.rs, test_speech_engine |
| U5 | **Speech-engine flood: one session posting recordings back to back starves the screen stream** | DoS | AUTO voice.rs flood test (10/min per session, one at a time, 429); engine on half the cores |
| U6 | Recognition while the screen is shared: the screen keeps its frame rate | R6 | GAP (not measured) |
| U7 | Speed: median < 1 s | R6 | AUTO --perf |
| U8 | Oversized / malformed body | attack | AUTO voice.rs |

## H11-H12: back to the dashboard
| ID | Case | Kind | Status |
|---|---|---|---|
| B1b | Words back, the tab closes, the dashboard shows them | normal | AUTO |
| B2b | Back to the tab the person came from (Screen stays on screen) | owner ask | AUTO computer_tasks B2b (Screen stays; a 'You said' card with the matches) |
| B3b | The dashboard tab was closed or reloaded meanwhile: the page says so and offers the dashboard | interruption | AUTO test_voice_cases B3b; computer_tasks B3b (#voice= opens the dashboard with the words) |
| B4b | Text from another page never taken | attack | AUTO |
| B5b | Text with markup shown as text | attack | AUTO computer_tasks E4 |
| B6b | Something was typed in the search already | unintended | BUILT (replaced) - not proven |

## H13-H15: doing it and seeing it
| ID | Case | Kind | Status |
|---|---|---|---|
| D1d | Nothing runs by itself | R1 | AUTO computer_tasks E1 |
| D2d | Dangerous task asks twice | R1 | AUTO computer_tasks E2 |
| D3d | Nothing matches: Ask offered, never sent | R1 | AUTO computer_tasks E3 |
| D4d | A task is already running when voice is used again: says so, offers Stop or wait | sudden change | AUTO computer_tasks D4d (says it, Stop in the bar) |
| D5d | Stop from any tab | intentional | BUILT (banner on every tab) - voice path not proven |
| D6d | Long-running command: progress where the person is | owner ask | BUILT (banner) - not proven from Screen |
| D7d | The result shown where the person is (Screen tab: a small card, not a jump) | owner ask | BUILT (the task's own sheet shows its live result where the person is) - from Screen proven up to the sheet, not to the result |
| D8d | See and change the command before it runs (arguments, the exact line) | intentional | BUILT (task sheet) - voice path not proven |

## Old and small phones, assistive tech
| ID | Case | Status |
|---|---|---|
| O1 | Old Safari APIs (webkitAudioContext only, no getFloatTimeDomainData, no vibrate, storage throws) | AUTO test_voice_cases O1 (Chromium + WebKit) |
| O2 | WebKit engine end to end | AUTO test_voice_cases (every case in WebKit too) |
| O3 | 320 px / on its side | AUTO test_voice_page sizes |
| O4 | The owner's iPhone SE 2020 | MANUAL - the Companion logs its browser version |

## Found by this plan (2026-12-17) and fixed

- Closing the PIN prompt left it "open" inside the page: nothing asked for the PIN again until a reload (whole
  dashboard, not only voice). computer_tasks E7.
- Two presses while the microphone opens started two recordings. test_voice_cases S7.
- First use on iOS: a finger lifted while the permission prompt was up left it recording to the limit.
  test_voice_cases A6.
- The microphone stayed open after recording (the phone's indicator on). M5.
- The first recording after the permission prompt could be silence (audio started outside the tap).
- A voice ticket was a screen ticket (T5). Recognition had no flood limit and used up to 8 cores (U5).
- `hidden` did not hide the top bar's mic or the Wake-on-LAN row (no `[hidden]` rule for their classes) - and a
  page-wide check now covers every element: tests/ui/test_hidden_means_hidden.py.

## Still open (honest list)

S6 (two computers both with voice: the one plugged in), S9, N4-N7, E3s (a real Companion restart), M4 (headset
gone mid-recording), U6 (screen frame rate measured during recognition), B6b, D5d-D8d end to end from another tab,
and everything MANUAL on the owner's iPhone.

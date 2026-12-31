# Voice at a Mini: the whole way, what can go wrong at each step, and what is proven

The owner, 2026-12-31: "Did you test out complete workflow using voice? ... The same tests and much more added must be performed and part of suite for the HID-Fi Mini too."
This is the Mini's counterpart of [TEST_PLAN_VOICE.md](TEST_PLAN_VOICE.md) (the dashboard's microphone). A map, not a claim:

- **AUTO** a test proves it, without a board, with the normal suites (named).
- **BOARD** a test proves it on real boards (`tests/run.py --tier board --board -- --mini-port ...`), with sound over the cable.
- **AIR** measured through the loudspeaker in a room, by hand (`tests/support/say_to_mini.py`); not repeated by a suite.
- **BUILT** it is there and nothing proves it. **GAP** it is not handled.

`talks` = `companion/crates/hidfi-companion/src/minis/talks.rs`: the real ear, home and task engine, which runs real commands; only the speech model's words and the AI are scripted.
`hears` = `tests/perf/test_mini_hears.py` (`--perf`): the real speech model, ten voices.

## The way

```
 V1 somebody says "Hi ESP, ..."      V2 the Mini's microphone      V3 its wake word (WakeNet on the ESP32-C3)
 V4 over the air to the HID-Fi, sealed; two Minis: the nearer one  V5 over WiFi to the Companion
 V6 was it a call? the words (whisper)                             V7 what it means: the home, the computer, stop, an answer
 V8 the home: done at once, or asked back                          V9 the computer: a remembered task, or the AI
 V10 questions: which one? may I?                                  V11 done, failed, stopped: the Mini's light, its card, the dashboard
 V12 more in the same conversation
```

## V1-V3: being heard

| ID | Case | Status |
|---|---|---|
| H1 | The microphone's sound arrives whole (L/R wire at pin 10) | AUTO test_mini_microphone (the program); AIR 72 % was missing, now none (D-79) |
| H2 | Slow and normal speech, 95 to 170 words a minute | AIR 84 to 96 % wake; 210 to 230: 51 to 65 % |
| H3 | Very quick speech, 260 and more | GAP almost never: the wake word model |
| H4 | Too loud, shouted | AUTO mini/sim level; cable: 23 of 25 voices instead of 14 (D-78). A real person who shouts: not measured |
| H5 | "Hey ESP" instead of "Hi ESP" | AIR about as often when near; clearly less when quiet or far |
| H6 | Muted, also after a restart | BOARD test_minis_with_companion |
| H7 | A game or television beside it | GAP often not understood (measured 2026-12-28) |
| H8 | People's own voices, children, accents | GAP only computer voices so far |

## V4-V5: two Minis, two people, the line

| ID | Case | Status |
|---|---|---|
| T1 | One voice, two Minis: done once | AUTO minis tests one_voice_at_two_minis; BOARD test_two_minis_at_once; AIR 0 of 200 twice |
| T2 | The one that heard it did not understand: the other does it | AUTO minis tests one_voice_at_two_minis |
| T3 | Two people at the same moment, different requests: both | AUTO the same; BOARD test_two_minis_at_once |
| T4 | Two voices from one place less than a second apart | GAP one blur |
| T5 | Each Mini has its own light | AUTO talks h1 |
| T6 | The app is ended and started again, 1 to 40 s | BOARD. In the middle of a task too |
| T7 | Two computers: the one that may, whose USB it is | BOARD; AUTO talks a2, a3 |
| T8 | No computer: the HID-Fi's own ear, simple sentences only | BOARD |

## V6-V7: the words and what they mean

| ID | Case | Status |
|---|---|---|
| W1 | Requests by ten voices | AUTO `--perf` hears: 100 of 100 calls, 86 of 100 sentences right; AIR 63 % (computer), 50 % (home) |
| W2 | Plain talk is no request | AUTO `--perf` hears: 0 of 90; AIR 1 of 62 switched a lamp |
| W3 | A time in the sentence ("the weather tomorrow", "a timer for ten minutes") does not make it the home's | AUTO talks a5 (it did: such requests were lost) |
| W4 | A lamp this home does not have is not sent to the AI | AUTO minis tests a_lamp_that_is_not_there |
| W5 | Nothing, "um", one word | AUTO talks g2 |
| W6 | Words that look like commands or markup stay words | AUTO talks g1 |
| W7 | Pauses while speaking, half a sentence | AUTO judge tests, minis tests half_a_sentence, stop_is_quick |
| W8 | Other languages than English | GAP |

## V8: the home

| ID | Case | Status |
|---|---|---|
| L1 | On, off, percent, two things at once, everything off | AUTO mini/sim meaning (90 sentences, 400,000 word soups); BOARD |
| L2 | What needs a yes is asked back; silence and "no" do nothing | BOARD (a yes, a no, silence) |
| L3 | A door is never opened by voice; "if" and "in ten minutes" stay undone | AUTO meaning, talks a5; BOARD |
| L4 | The home goes on while the computer works | AUTO talks e1; BOARD |

## V9-V12: the computer

| ID | Case (the dashboard's scenario, where there is one) | Status |
|---|---|---|
| C1 | A request, its steps, the answer; light and dashboard say so | AUTO talks a1 |
| C2 | Not allowed yet: said at once, and works after the switch | AUTO talks a2, window.feature |
| C3 | No AI on the computer: said | AUTO talks a4 (it said "busy") |
| C4 | The AI asks: one word, a sentence, "the second one", at either Mini | AUTO talks b1, b2, b3; BOARD (it was turned away as "busy") |
| C5 | Answered on the dashboard instead: the Mini goes on, a late answer does nothing | AUTO talks b4 |
| C6 | Answered at the Mini: the question goes away on open dashboards | AUTO talks b1 |
| C7 | A change waits for a tap; no voice can give the yes | AUTO talks c1; BOARD |
| C8 | "No" may be said by anybody | AUTO talks c2; BOARD |
| C9 | A yes given before covers nothing that is said next | AUTO talks c3 |
| C10 | Stop: what runs, a question, nothing going on, from the other Mini | AUTO talks d1, d2; BOARD |
| C11 | A second request while one runs: turned away, the first goes on | AUTO talks e1; BOARD |
| C12 | A forgotten question gives way after 30 s | AUTO task.rs a_voice_in_the_room |
| C13 | "And open it": the same conversation, up to 90 s | AUTO talks e2; BOARD |
| C14 | A conversation begun on a phone is not for everybody in the room | AUTO talks e3 |
| C15 | Not signed in, dies, a command that fails; the next request works | AUTO talks f1, f2; BOARD |
| C16 | A remembered task by its name, without AI | AUTO talks a6 |
| C17 | A task that needs keys pressed, and no dashboard is open | AUTO task.rs with_no_dashboard: nothing is pressed, also not later, and the AI says that a dashboard has to be open |
| C18 | The computer sleeps: it is woken, then does it | GAP at a Mini (the dashboard: talk.feature) |
| C19 | The answer is heard: a Mini has no loudspeaker | GAP by design; the light and the dashboard |
| C20 | "Open Chrome" with the real AI | AIR 3.9 s from the last word |
| C22 | A whole conversation with the real AI: a request, "and how much memory does it have?", its question, "the first one", "no" | AIR each step, 2 to 9 s after the last word |
| C23 | A one-word answer is quick, and only while something is asked | AUTO minis tests a_one_word_answer |
| C24 | macOS asks for a permission on the screen (the Documents folder): the command waits, and the light, the Mini's card, the menu bar and the dashboard say where the question is | AUTO talks g1; the real window: question.rs a_real_question (by hand); BOARD |
| C21 | No word of it in a file or a log | BOARD |

## Next

C18: a computer that sleeps has no line to its HID-Fi; the HID-Fi would have to wake it over USB, but not at every word of a television. H3, H7
and H8 need another wake word model or real people.

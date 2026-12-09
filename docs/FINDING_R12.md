# Finding R12 — hardware typing that knows where its keys landed

*2026-12-07 · HID-Fi board 09F7C8 on the owner's MacBook (macOS 15) · `tools/ai_research/hid_typing_exp.py`
· no AI model in the loop, so the numbers are about the keyboard, not about any model.*

## The claim

An AI that types through a **real keyboard** (HID-Fi, HIDAgent, a KVM) loses keys in some fields at full
speed - every Open and Save dialog on a Mac among them - and nobody had measured how often or fixed it. Pacing every key, the usual remedy, makes it 5–8×
slower everywhere. HID-Fi can do better than both, because it holds the keyboard **and** the operating
system's own account of the focused field on the same machine: type at full speed, read the field back,
and learn which fields act on text as it arrives — those, and only those, are typed slowly.

## What was already known (searched 2026-12-07)

- Hardware HID agents exist: **HIDAgent** (Bigham, UIST 2026, arXiv 2602.00492) — screen pixels in over
  HDMI, keyboard and mouse out over USB; validated through five use cases; it sleeps a fixed 100–200 ms
  between commands. Also *usehid*, *agentkvm*.
- Keys lost to focus races are known UI flakiness (Selenium documents it; Claude in Chrome has been seen
  dropping leading characters).
- None reports how often hardware-typed text arrives wrong, or a way to correct it. A pixel-only HID agent
  cannot read the field; a software agent sets the field's value and never types at all.

## The numbers

**Where the keys land** — exact text in the field, 15 trials each:

| field | blind fast | blind paced (150 ms/key) | watch the focus | **fast + read back + repair** |
|---|---|---|---|---|
| TextEdit Save panel, `~/hidfi-r12.txt` | **0/15** · 0.34 s | 15/15 · 2.75 s | 4/15 · 0.40 s | **15/15 · 1.54 s** |
| a TextEdit document | 15/15 · 0.91 s | 15/15 · 7.59 s | 15/15 · 0.91 s | 15/15 · 1.27 s |
| Spotlight | 15/15 · 0.34 s | 15/15 · 1.65 s | 15/15 · 0.34 s | 15/15 · 0.70 s |
| Finder, Go to Folder | 15/15 · 0.58 s | 15/15 · 4.81 s | 15/15 · 0.59 s | 15/15 · 0.94 s |
| a terminal line (62 chars, not run) | 15/15 · 1.38 s | 15/15 · 11.54 s | 15/15 · 1.38 s | 15/15 · 1.38 s |
| Script Editor Save panel (another app, same system panel) | **6/15** · 0.37 s | 15/15 · 2.94 s | – | **15/15 · 1.60 s** |
| the Open dialog (GUI+O), a typed path | **2/15** · 0.32 s | 15/15 · 2.58 s | – | **15/15 · 1.51 s** |

**What actually happened** — the file saved through the panel, checked on disk, 10 trials each:

| route | saved, exact |
|---|---|
| path typed slowly from the first key | 10/10 |
| path typed fast, field repaired (right text showing) | **2/10** — wrong folder |
| path typed fast, field repaired slowly | 5/10 |
| home-folder key (⇧⌘H), then the name | 10/10 in 1.87 s |
| HID-Fi's `type`, learning only from a failure | 9/10 — the miss is the first encounter, and the AI is told |
| **HID-Fi's `type`, probing the first key** | **10/10** — and 10/10 in the document, Finder, terminal and Spotlight |

**An AI doing a real task** — Sonnet saving a note through the Save panel's typed path, the new typing against
the commit before it, 20 alternating pairs (one run excluded: the board's broker stopped mid-run):

| 39 runs | finished | median turns | median cost | median input tokens |
|---|---|---|---|---|
| new typing | 18 of 19 | **22.5** | **$0.088** | **198K** |
| old typing | 20 of 20 | 46 | $0.196 | 470K |

Opening a file by its typed path (the Open dialog, 12 pairs): median 10 vs 11 turns, not significant - most runs
took the calm Go-to-folder route - but no new run took over 12 turns, while five old runs took 17-21. On a longer task - three documents, three Save dialogs, 12 pairs - it holds: median 49 vs 77 turns (p = 0.007),
$0.20 vs $0.35 (p = 0.017), fewer turns in 11 of 12 pairs.

Turns p = 0.0005, cost p = 0.002, tokens p = 0.001 (Mann-Whitney, two-sided); in the second round's 10 pairs the
new typing used fewer turns in 8 (Wilcoxon p = 0.02). **Half the turns, less than half the cost.** Old typing
always got there in the end, more slowly; the new arm's one failure came before any typing.

## Why, in one trace

The Save panel keeps the focus in its name field until 0.39 s — after the last key was sent — then opens
its path field holding `~di-r12.txt`. It took every key and lost some while replacing one field with
another, inside the app, after delivery. So no watch on the focus can stop it, and even a field repaired to
the right text can leave the panel pointing at the wrong folder: it acts on each key as it arrives. The
only fixes are to type such a field slowly from the first key, or not to type into it at all.

## The kill test

If pacing every key were as fast, or full speed as correct, this would add nothing. Pacing is 1.8× (Save
panel) to 8× (terminal) slower than reading back; full speed is 0/15 in the one field that reacts. One field
in five reacted — rare enough that pacing everything is a waste, common enough that ignoring it fails.

## In the product

Both agent servers (Python and the Rust Companion server):

- every typed field is read back from the OS; a single-line field that merely lost keys is retyped; a
  document is checked and reported, never select-all retyped;
- a field not met before is probed: one key, read back; if it reacted, the rest goes one key at a time
  (an inline completion with its suggestion selected counts as calm); the verdict is kept per field
  (`calm_fields.json`, `reactive_fields.json`), so the probe costs about 0.4 s once per field;
- a field that moves our text into another one mid-typing is remembered
  (`~/.hidfi-agent/reactive_fields.json`, shared by both servers) and typed one key at a time from then on;
  the first time, the AI is told the app may have acted on part of it and the result must be checked;
- typing stops if another app takes the front.

## Limits

Model-dependent: with Haiku (8 pairs) there was no AI-level effect (70.5 vs 59 median turns, p = 0.87) - a smaller
model loses its turns wandering the interface, not to lost keys. One Mac, one board, macOS 15; seven fields (the Save panel in two apps, the Open panel); 10–15 trials a cell. Windows (UIA gives the same field values)
and browsers are not measured yet. A field that reacts only to some later character (not the first) is
caught by the read-back and learned, but not before that first time. The checking costs 0.5–1.2 s per
typing call over blind speed.

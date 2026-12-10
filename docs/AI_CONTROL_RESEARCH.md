# Driving a computer for almost no tokens: research

Status: **research, v2** (2026-12-05). v1 (2026-12-04) put together known techniques
without checking what is new or measuring anything. This version does three things v1
did not:

1. **Prior art, checked** (section 1): what already exists, with its numbers, so we
   know where the open ground is.
2. **Measurements on a real computer** (section 2): eight pilot experiments on the
   owner's Mac. Scripts are in `tools/ai_research/`, and they print metrics only.
3. **New ideas, each against its nearest prior work** (sections 3-4), each with a
   test that could prove it wrong.

The hands design from v1 (both pointers always present, so no reboot; the Companion
reaches the board over their shared USB cable) is unchanged and is kept in section 5.

## Results at a glance (2026-12-06)

Measured on the owner's Mac with board 09F7C8; details and caveats in the sections cited.

| Finding | Number | Where |
|---|---|---|
| A real AI (Sonnet) drives the Mac through the board's keyboard and mouse | all benchmark runs succeeded on simple tasks | R8 |
| Same hands, HID-Fi eyes vs screenshot eyes, lean host, 4 tasks x 3 | **-43% input tokens, -76% cost**, 30 vs 43 turns | R8 |
| Harder tasks (a file job, a count) | **10.7x fewer tokens**; 4/4 vs 3/4 success | R8 |
| Every action says what it changed (`+ panel "Fonts"`) | turned a 10-57-turn spiral into 5-6 turns | R8, idea 1 |
| Causal labelling of OS notifications by input time + live learning | **100% precision and recall** at <= 50 ms, no baseline | R2, idea 1 |
| Learning from surprises, no retraining | a task went **9 -> 4 turns** after one session | R10, idea 10 |
| Commands typed by the board, output read back exactly | 0.3-0.6 s to send, exact output 0-40 ms after; zsh, bash, sh, PowerShell 5.1, cmd | idea 11, R9 |
| **R12: hardware-typed text checked against the OS** - Save panel `~/path`, 15 trials | blind fast **0/15**; blind paced (HIDAgent-style) 15/15 in 2.75 s; **verify+repair 15/15 in 1.54 s** | R12 |
| R12g: an AI (Sonnet) on a task through the reactive field, 20 pairs | median **22.5 vs 46 turns (p = 0.0005), $0.088 vs $0.196 (p = 0.002)** | R12f, R12g |
| R12l: the Open dialog in a task, 12 pairs | median 10 vs 11 (n.s.); **no run over 12 turns vs five at 17-21** - the agent often takes a calm route | R12l |
| R12k: three saves per task, 12 pairs | **49 vs 77 turns (p = 0.007), $0.20 vs $0.35 (p = 0.017)**, 11 of 12 pairs | R12k |
| R12j: the same A/B with Haiku, 8 pairs | **no effect** (70.5 vs 59 turns, p = 0.87) - its GUI wandering dominates | R12j |
| R12i: the Open dialog (GUI+O) | blind fast **2/15**, verify+repair 15/15 in 1.51 s | R12i |
| R12h: the same Save panel in another app (Script Editor) | blind fast **6/15**, verify+repair 15/15 - every app's Save dialog | R12h |
| R12d: probe one key, remember per field | **product `type` 10/10 everywhere, first encounter included** | R12d |
| R12b: the same, scored on the saved file | fast + repaired value **2/10** (right text, wrong folder); **learned slow typing 9/9 after the first**; home key + name 10/10 in 1.87 s | R12b |
| One verified lesson on a GUI task (3 A/B pairs) | **-57% cost, -43% turns**, spread 18-21 turns | R8 |
| Both pointers in one device, no reboot (D-19) | absolute exact to the screen corners; no button left down | section 5 |
| Closed-loop pointing | **max error 0.03 pt** over 25 targets; click #id in 287 ms | section 5 |
| Keyboard path from the menu catalogue | **20/20** at 264 ms (Help search: 2/9) | R4, idea 4 |
| On-screen text (Apple Vision) instead of a picture | **11.6x fewer tokens** for a whole window | rung 3 |
| What the board sees of a reboot | firmware, then the OS ~8 s later; "boot protocol = BIOS" refuted on the VM's UEFI | R5, idea 5 |

What is genuinely new (no prior work found doing it): attributing OS changes to the agent's own
input by time, with live learning; the change report as the default observation; the
end-marker shell over a hardware keyboard; a key-path planner over menu catalogues; reading the
host's lifecycle from the USB side for an agent. What is not new and is used as such: accessibility
trees, replay, code-as-action, OCR, hardware KVM control.

---

## 1. What already exists (checked 2026-12-05)

| Area | Best known work | What it showed | What it leaves open |
|---|---|---|---|
| Hardware hands and eyes for agents | HIDAgent (CMU, UIST '26: RP2040 + HDMI capture, <$30), KaiVM (Pi 4 + HDMI, digitizer descriptor), NanoKVM-Go (MCP), mcp-kvm (PiKVM/BliKVM), AgentHands | out-of-band control of any computer, BIOS to desktop | **pixel-only**: no meaning, no events, a screenshot every step |
| Accessibility-tree agents | Windows-MCP, Vercel agent-desktop (31K vs 198K tokens on 52 steps), A11yPilot (-89%) | 78-96% fewer tokens than screenshots | coverage: **only 33% of macOS apps have full accessibility support** (Screen2AX); web content and Electron need help (our E7) |
| Observation pruning | AgentOccam, D2Snap (DOM downsampling: 67% vs 65% success at ~1e3 tokens), FocusAgent (>50% AX reduction) | pruning keeps success at a fraction of the size | each snapshot is still sent whole, every step |
| Looking less often | Agent-Computer Observation Interface (+17-48 points over screenshot baselines), "Don't Sleep, Keep Watch", WaitLens | continuous perception, narrated into text; adaptive waiting | pixel-gated; **no attribution of a change to the agent's own action** (the survey below lists none either) |
| Replay and caching | AgentRR (2-3x faster), PreAct (8.5-13x faster on repeats), GPA (10x vs Gemini CUA, 100% in a pilot), EchoPath | compiled routines replay with checks, falling back to the model | per-user; repositories are mentioned but not built with privacy |
| UI maps | AutoDroid (UI transition graph), UI-KOBE, ActionEngine (state-machine memory + programs), GUI-explorer | a map of an app's screens cuts planning | built by **crawling** an app offline (risky on a real machine), single device, mostly mobile |
| Code as action | Anthropic "code execution with MCP" (150K → 2K tokens, -98.7%), CodeAct | loops and data stay out of the context | not yet applied to screen control |
| App APIs | UFO² (Microsoft): hybrid GUI + API, Excel export 5 steps → 1, up to 50% fewer steps | climbing to the app's own verbs | Windows/Office-centred |
| Speed | Speculative Actions (ICLR '26: predict the next action with a small model, up to 55% right) | speculation cuts latency | speculates on **actions**, not on what the screen will show |
| Efficiency itself | OSWorld-Human (MLSys '26): best agents take 1.4-2.7x more steps than needed; model calls dominate latency; later steps take 3x longer | steps and calls are the cost | - |
| Survey | "Efficient GUI Agents: a systems survey" (arXiv 2609.02309) | five patterns: selective reading, global-to-local vision, recoverable memory, verification, hybrid runtimes | open: honest cost accounting, co-design across layers; **nothing on input-output causality, hardware, or OS events** |
| Keyboard use | A11y-CUA (agents under keyboard-only conditions) | agents are mouse-first; blind users are keyboard-first and fast | no agent that **plans** keyboard paths |

**Where the open ground is.** Hardware projects have hands and pixels but no meaning.
Software agents have meaning but die at a reboot, are refused at a UAC prompt, and
read only what accessibility exposes. Nobody has **both a hardware input device and
an in-OS sensor sharing one clock**. HID-Fi has, which is why several of the ideas
below are possible only here.

## 2. Measurements on a real computer (pilot, 2026-12-05)

On the owner's MacBook (macOS 15.6, 1512×982 points at 2x), with whatever apps were
open. Small sample, one machine: it shows direction, not general truth. Text sizes
are in characters; tokens are estimated at 3.5 characters each (Claude's tokenizer is
not public; to be confirmed with `count_tokens`).

### E1 · Accessibility trees of the front windows (`axsurvey.swift`)

| App | Nodes | Clickable | Labelled | Full dump | Compact list | Walk |
|---|---|---|---|---|---|---|
| Google Chrome | 80 | 52 | 96% | 4,950 ch | 1,805 ch (~520 tok) | 17 ms |
| Brave | 63 | 24 | 91% | 2,667 | 725 | 20 ms |
| TextEdit | 49 | 22 | 72% | 2,178 | 577 | 60 ms |
| Preview | 185 | 60 | **15%** | 7,698 | 888 | 65 ms |
| Terminal | 16 | 8 | **25%** | 863 | 167 | 138 ms |
| VS Code | 12 | 3 | 33% | 327 | 85 | 10 ms |
| Finder | 11 | 0 | - | 523 | 0 | 9 ms |

- **Cheap when it works.** A compact list is 50-520 tokens, against 1,944 for the
  screen. Walks take 9-138 ms, and finding one element by name takes 0-20 ms (E5).
- **Labels are often missing.** Preview has 60 clickable things and only 15% have a
  name. A tree alone cannot click "the rotate button" there.

### E7 · Web pages and Electron apps are invisible (`chromium.swift`)

Chrome's window shows 80 nodes: the browser's own toolbar, **nothing of the page**.
VS Code shows 12. Setting `AXManualAccessibility` (accepted by VS Code, refused by
Chrome with -25205) and waiting 5 s changed nothing. Both flags were cleared
afterwards. **For browsers and Electron apps, the accessibility tree is not an
answer**, and those are where people spend most of their day. A browser extension
(DOM + ARIA snapshot, pruned the AgentOccam/D2Snap way) is needed. Relaunching apps
with debug flags is not acceptable.

### E6 · The menu bar is a complete command catalogue

| App | Menu items | With a shortcut | Size |
|---|---|---|---|
| Chrome | 487 | 73 | 15,817 ch |
| VS Code | 331 | 108 | 7,547 |
| Terminal | 250 | 102 | 5,833 |
| Preview | 247 | 94 | 5,345 |
| Finder | 240 | 110 | 5,057 |
| TextEdit | 238 | 69 | 4,908 |

Every Mac app lists **all its commands** as text, 238-487 of them, and 69-110 have a
keyboard shortcut. That is too large to send each turn (~1.4-4.5K tokens), but it can
be searched locally for nothing. It points to idea 4.

### E4 · Events when nobody acts (`axevents.swift`)

With the person idle 13 → 33 s, 20 s of listening to 8 apps got **143 events. 142
came from one Terminal window** (this session's own output), mostly `AXValueChanged`.
Forwarding changes naively would bury the AI in changes nobody caused. Raw OS events
need a filter, and that filter is idea 1.

### E2 · What pictures cost on this screen (`image_tokens.py`)

| Capture | Tokens |
|---|---|
| Whole screen, native Retina (3024×1964) | 4,760 |
| Whole screen, logical points (1512×982) | **1,944** (2.4x less) |
| A maximised window, logical | 1,674-1,728 |
| TextEdit's window, logical | 357 |

- **Logical capture is the big picture saving** on a Retina screen.
- **Cropping to the window barely helps on a laptop**, because windows are near full
  screen. It helps on large monitors. (A negative result, kept.)

### E8 · A terminal's text reads back whole, in milliseconds (`termread.swift`)

| Terminal window | Buffer | Read in |
|---|---|---|
| 1 | 5,626,147 characters, 57,006 lines | 98 ms |
| 2 | 391,879 characters | 7.6 ms |
| 3 | 35,080 characters | 1.4 ms |

`AXNumberOfCharacters` matches the text exactly, so the output of one command is
"the characters after position N". That is what makes idea 11 cheap.

### R1 · The same survey on Windows 11 (VM, UI Automation, 2026-12-06; `uia_survey.ps1`)

| App | Nodes | Interactive | Labelled | Compact list | Walk |
|---|---|---|---|---|---|
| Notepad | 37 | 16 | **100%** | 287 ch (~80 tok) | 95 ms |
| File Explorer | 33 | 17 | **100%** | 509 ch | 204 ms |
| Calculator | 46 | 33 | **100%** | 561 ch | 98 ms |

Windows' own apps label every control (macOS: Preview 15%, Terminal 25%), so the element list carries
more of the load there and the text rung less. Three inbox apps on an ARM VM: a first look, not a
census; third-party Windows apps (Electron, games) remain to be measured.

The Companion's own Windows eyes (`hidfi-eyes::win`, UI Automation via the `windows` crate,
cross-built on the Mac, run in the VM's desktop session): Notepad 20 controls, all labelled, 100 ms;
a console window 8 controls and its **whole text through UIA's text pattern - 2,132 characters in
5 ms** - so `sh` on Windows has its read-back (the PowerShell and cmd markers are proven, R9).

### Not measured yet (each needs the owner's OK)

- Dirty-rectangle sizes per action. Screen capture from a script may show macOS 15's
  monthly "bypass the window picker" dialog.
- The same survey on Windows (the VM) and Linux.
- Every number on the board itself.

## 3. Eleven new ideas

Each idea lists the nearest prior work, what is new, and what would kill it.

### Idea 1 · Causal perception: the computer tells the AI what *it* changed

HID-Fi puts every keystroke and click onto the USB bus itself, so it knows the
**exact moment** each input entered the computer. The Companion sees every OS event
and every changed screen region, timestamped. Put the two clocks together and every
change gets a cause:

| Cause | Example | What the AI hears |
|---|---|---|
| the AI's own input | the dialog its click opened | the effect, in full |
| the person's input | they typed in another window | "the person is using X" (and the AI pauses) |
| nothing (live content) | a terminal scrolling, a clock, a video | nothing; learned as "live" from quiet-time baselines like E4 |
| nothing, but significant | a notification, an error dialog, a finished download | one line |

It also gives **exact "done"**: an action is finished when the changes it caused have
stopped. No fixed sleeps, no premature screenshots. And every observed cause → effect
pair is a free edge of the app's map (idea 7).

- **Nearest prior work:** AOI and "Don't Sleep, Keep Watch" (pixel streams, no
  attribution); WaitLens (a vision model judging when to stop waiting).
- **New:** attribution through an input-side hardware clock, which only a device that
  injects the input can have.
- **Killed if:** OS event and damage timestamps jitter so much against the board's
  timestamps that attribution is wrong more than 5% of the time at a 50 ms window.

**R2 measured 2026-12-05 (docs/NIGHT_LOG.md, night 1):** 80 inputs, 2,546 notifications (6% caused); time + live baseline gave 100% precision and recall up to a 50 ms window; first effect 24 ms p50 / 30 ms p99. Not exclusive to hardware (a software agent also knows when it sent input), but measured here first.

### Idea 2 · Prediction-error observations: send predictions, receive surprises

Models predict app behaviour well ("Ctrl+S on an untitled file opens Save As"). So
every action carries its predicted effect. The Companion compares that with the
caused effects from idea 1 and returns **only the difference**:

```
act: key cmd+s  =>  dialog "Save As"
result: ok                                  (prediction held: 1 token)
result: ✗ got dialog "Replace existing file?" [#31 Replace] [#32 Cancel]
```

Observation cost becomes proportional to **surprise**, which is the information-theory
floor: a right prediction carries no new information, so it should cost nothing.

- **Nearest prior work:** Speculative Actions (predicts the agent's next *action*);
  PreAct and GPA (check the screen against a stored program).
- **New:** speculation on the *environment* side, live, for any action; the
  observation shrinks to the prediction error.
- **Killed if:** predictions are right less than ~60% of the time on the benchmark,
  so mismatches cost more than they save.

### Idea 3 · The context mirror: never show the model anything twice

The model's context works like a video decoder's frame buffer: anything already sent
can be referred to. The Companion keeps a **mirror of what this conversation has
already been shown**, and encodes each new observation against it, like a P-frame
against an earlier frame:

- **Stable identity.** A button keeps its id for the whole session (a hash of role,
  label, ancestor path and window), so `#e41` always means the same "Export…".
- **Back-references, not repeats.** "The Save As dialog again, filename field now
  empty" instead of listing it again.
- **Epochs.** A host that compacts or summarises history breaks the mirror. The
  bridge notices (the model asks about an id it should know) and re-sends a keyframe.

- **Nearest prior work:** pruning and downsampling (AgentOccam, D2Snap), which make
  each snapshot smaller but still send it whole.
- **New:** an observation codec with **decoder-state tracking**, where the decoder is
  the LLM's context.
- **Killed if:** models resolve back-references worse than repeated content, measured
  as a success drop of more than 2 points.

### Idea 4 · Keyboard-native control: never point if you can type

HID-Fi is a keyboard first. E6 shows every Mac app publishes its whole command set,
and a third of it has shortcuts. So the Companion plans the cheapest **key path** to
any target, and pointing becomes the fallback:

1. **A shortcut**, from the menu catalogue (E6), Windows accelerators, or Office
   KeyTips (Alt sequences).
2. **The app's command search.** On macOS, Help ▸ Search (Shift+Cmd+/) finds *any*
   menu item of *any* app by name: type it, press Enter. Windows Office has Alt+Q;
   VS Code, Chrome and many others have command palettes.
3. **Focus traversal.** The accessibility tree knows the tab order: N × Tab, then
   Space, each focus change confirmed by idea 1.
4. **Pointing**, by element, then by text, then by vision.

Keyboard paths don't depend on resolution, scaling, monitors, themes or window
position, so they can't miss a target. They keep working where pixels are useless:
a remote desktop window, a VM, an unlabeled toolbar (Preview's 15%). Menu searches
are local, so they cost no tokens. And this is how blind keyboard users work, so
HID-Fi gets better for them too (ROADMAP's UX-for-everyone line).

- **Nearest prior work:** A11y-CUA (studies agents under keyboard-only conditions);
  UFO² (APIs, not keys).
- **New:** a key-path planner over the OS's own command catalogues, driven by a
  hardware keyboard.
- **Killed if:** key paths fail more often than element clicks on the benchmark, for
  example from focus being stolen.

**R4 measured 2026-12-06 (TextEdit, macOS 15.8.1):** pressing the shortcut the menu catalogue
lists (Show Fonts, ⌘T) through the board: **20/20, median 264 ms** including the check. Typing the
command's name into Help ▸ Search: **2/9, ~4.5 s**, and a failed attempt left the search field in a
state where the next query never arrived. So the key-path planner is: catalogue shortcut first;
Help search is not a reliable fallback (an accessibility press by the Companion is). Two guard
lessons on the way: the app's own popups (Help, an open menu) are not "another window" - raising
the document closes them; and menu titles in accessibility refresh only when a menu opens, so they
cannot verify a toggle - check the effect (a window, a value) instead.

### Idea 5 · An agent that outlives the computer's power cycle

In-OS agents die when the computer restarts. KVM agents survive, but are blind to
meaning. HID-Fi has both, plus a board that stays powered and **sees the USB host's
lifecycle**:

- **Boot-phase sensing from the HID side.** Re-enumeration means a restart.
  `SET_PROTOCOL(boot)` means firmware (BIOS/UEFI) or a pre-OS loader. The string
  descriptor read pattern means the OS is loaded (already the basis of passive OS
  detection, non-negotiable 10). USB suspend and resume mean sleep and wake.
- **The plan lives on the board.** A task like "enable virtualization in BIOS, boot,
  confirm it's on" runs blind keystrokes in the firmware phase. It resumes when the
  Companion's heartbeat returns, then **verifies with in-OS state** (a system query)
  instead of trusting the blind steps.
- **A one-bit return channel with no software.** The host writes the keyboard's lock
  LEDs (Caps, Num, Scroll), and the board already listens (`keyboardLedCb`). Watched
  passively, that tells the board the host is up and processing HID. An active check
  (toggle twice, restore) types something, so non-negotiable 10 keeps it out of OS
  detection. It is allowed only inside an AI session the person started.

- **Nearest prior work:** KVM agents (KaiVM, HIDAgent), which survive reboots with
  pixels only and no in-OS verification.
- **New:** cross-power-cycle continuity with semantic verification, and USB-lifecycle
  phase sensing used for agents.
- **Killed if:** the phase signatures (enumeration, `SET_PROTOCOL`, string reads) are
  not stable across the benchmark machines' firmwares.

**R5 measured 2026-12-06 (Win11 ARM VM, board passed through, QEMU without root):** after a
hard reset the board saw an enumeration 0.8 s in (the VM's UEFI) and a second one 7.4-8.2 s later
(Windows taking the controller), in both runs; shutdown and a hand-back to macOS read as the host
leaving and another arriving. **Refuted on this firmware:** the VM's UEFI selected *report*
protocol, like an OS, so boot-vs-report alone does not tell firmware from an OS here. The board now
reports `usb_protocol`, `usb_idle_rate` and `usb_proto_log` (passive) so a real PC's BIOS can settle
it. Limit: without root, Windows' own HID drivers do not start in the VM, so its requests are partial.

**R5 revisited with QEMU as root (real drivers in the guest, 2026-12-06):** the board's protocol log
read `921:r 111646:b 382945:r` - macOS (report), then **the VM's UEFI selected boot protocol** at
power-on, then macOS again (report) after the VM shut down. The earlier "UEFI chose report"
was an artefact of passthrough without root (the guest's drivers could not start). So boot protocol
is a usable "the host is in firmware" signal on this firmware; a real PC's BIOS is still to be seen.
Windows 11 listed both pointers as two working HID-compliant mice. Driving them was blocked by the
setup, not the board: no input report reached the guest - typed keys did not either - while the
guest's LED reports did reach the board (control transfers pass, the board's interrupt input does not,
in QEMU usb-host on macOS). The dual pointer on Windows still needs a real PC.

### Idea 6 · Control plane and data plane: the AI moves data it never reads

The model decides; the Companion carries. Values on screen (amounts, emails, names,
cell contents) reach the model as **typed handles** unless it asks for one:

```
see: table "Invoices" 30 rows: [date#1..30] [client#1..30] [total#1..30]
act: for each row: click field "Amount" · type total#i · ...
```

The data never enters the context, so it costs nothing and never leaves the machine.
The model reads a value only when a decision depends on it, and that read is logged.

- **Nearest prior work:** Anthropic's code-execution article (keeps intermediate
  data in the sandbox, tokenizes PII for MCP).
- **New:** applied to what is *on the screen*, with reveal-on-demand and an audit
  trail.
- **Killed if:** too many tasks need the values to decide, so most handles end up
  revealed anyway.

### Idea 7 · A shared UI atlas, learned from use, private by construction

Every HID-Fi learns its apps' maps passively: each state is a structural signature,
each action → caused effect (idea 1) is an edge. No crawling. These maps can be
**shared** without sharing anyone's content:

- Only **static labels** travel: strings seen identically by at least k independent
  installs ("Save", "Bluetooth", "Display"). Your file names and messages never reach
  k, so they never leave.
- Keyed by app and version. A changed layout shows up as a new version of the map,
  not a broken one.
- With the atlas, "open Bluetooth settings" is a **local shortest-path walk**: zero
  model tokens. The model plans at the level of goals.
- Network effect: **the more people use HID-Fi, the less every task costs.**

- **Nearest prior work:** AutoDroid, UI-KOBE, ActionEngine (single-device maps built
  by crawling); AgentRR's experience repository (proposed, not built privately).
- **New:** passive (causal traces, no crawling), crowd-shared, k-anonymous labels,
  version-aware, desktop.
- **Killed if:** static-label agreement across installs is too low (localisation,
  personalised toolbars) to cover the common paths.

### Idea 8 · Learn when to look

A small bandit per app and state picks the cheapest observation (nothing, a state
line, elements, text, a picture, a zoom) that has worked before. Reward = success −
λ·tokens. It starts from the atlas's priors and tunes itself per person.

- **Nearest prior work:** fixed observation pipelines everywhere; adaptive waiting
  only decides *when*, not *what*.
- **Killed if:** it never beats a fixed "elements first" rule by more than 10% tokens.

### Idea 9 · Pipelined execution: act while the model is still writing

In our own agent (not inside a host app like Claude Desktop, which delivers whole tool
calls), tool input streams. A batch's first step is final the moment its line ends,
because generation only appends. So the Companion **starts step 1 while the model is
still writing step 5**. A 300-token batch takes 3-6 s to generate; most of that time
becomes execution time.

- **Nearest prior work:** Speculative Actions; TomasuLLM (out-of-order agent
  execution).
- **New:** commit-on-line for GUI step batches; it needs no speculation, because the
  prefix can't change.
- **Killed if:** fine-grained tool streaming delivers lines in bursts too coarse to
  overlap.

### Idea 10 · Learn from every surprise (the owner's addition, 2026-12-05)

A surprise from idea 2 is the most valuable thing the system ever sees: the exact
place the model's picture of the computer was wrong. Throwing it away wastes it.

**We cannot retrain Claude.** Fine-tuning changes a model's own weights. For Claude it
exists only for the old Claude 3 Haiku on Amazon Bedrock, and never for a person using
their Claude plan. So the system **around** the model learns, the way ExpeL does (AAAI
'24: lessons in plain words, voted up and down, no retraining). It is also how this
assistant's own memory works across sessions.

| Step | What happens |
|---|---|
| 1. Catch | every surprise is logged: app and version, state signature, action, predicted, got |
| 2. Resolve | when the task later succeeds, the step that fixed it is attached |
| 3. Distil | at the end of the task, the model writes one line: "PowerShell 5.1: `ls -la` fails; use `Get-ChildItem -Force`" |
| 4. Recall | before acting in a matching context, the Companion adds the matching lessons (20-100 tokens) to the next result, and nothing else |
| 5. Prove | a lesson gains weight each time it prevents a surprise, loses weight when contradicted, and expires with the app version it was learned on |
| 6. Graduate | a lesson used often becomes part of a routine (zero tokens); one learned identically by k installs joins the shared atlas (idea 7) |

**The number that must fall:** surprises per 100 actions, per app, over weeks. The
number that must not fall at the same time: task success (a lesson that makes the
model timid lowers surprises *and* success). Both are on the dashboard.

Later, and in our hands: the logged experience (state, action, outcome) is exactly the
data to train a **small local model** for the zero-token tier (idea 3.7 of v1: local
grammar, then Laya). That *is* fine-tuning, but of a model we own, on the owner's
machines, opt-in.

- **Nearest prior work:** ExpeL, Reflexion, AgentRR's experiences.
- **New:** surprises measured exactly (idea 1's causal effects against idea 2's
  predictions) instead of judged by the model afterwards; lessons keyed by
  structural state and app version; promoted to routines and the shared atlas.
- **Killed if:** surprise rate does not fall over a month of the owner's own use, or
  success falls with it.

**R10 first live result 2026-12-06 (Sonnet via `claude -p`, only the hidfi-agent tools):** a
task that hits two missing commands on this Mac (`timeout`, `python`), three fresh sessions sharing
one lesson store. Run 1 (no lessons): 9 turns, 32.7 s, 1,708 output tokens; the server recorded both
missing commands itself and the model saved its own fix. Runs 2 and 3 (lessons in the session
instructions): 4 turns each, 13.4 s and 16.7 s, 394 and 790 output tokens. One task, one run per
condition: direction, not a benchmark. The first attempt without automatic facts learned nothing -
the model did not save a lesson when nudged only after a later success.

### Idea 11 · The terminal over a real keyboard (the owner's addition, 2026-12-05)

An AI is at its best in a terminal: it reads and writes text, knows bash, zsh,
PowerShell and cmd fluently, and does in one line what a person needs ten windows
for. Agents like this assistant usually work in a **sandbox** with a narrow allowance.
HID-Fi types into the real machine as its real user. To the OS, every keystroke is a
person at the keyboard: no API to allow, no automation permission, no sandbox. That
also works where nothing can be installed: an SSH session, a VM or remote-desktop
window, a recovery console, a router's serial console, a locked-down PC.

**Text is also the cheapest thing to read.** "How full is the disk?" is a 50-token
command output, not three screenshots of a settings window.

**How a command runs, exactly, every time:**

```
sh: Get-Process | Sort CPU -desc | Select -First 5
board types:  Get-Process | Sort CPU -desc | Select -First 5; echo "@@HF7f3a $?"
Companion:    reads only the characters after the command (AXNumberOfCharacters
              before, the range after), stops at @@HF7f3a, takes the exit status
result:       5 lines + "exit True", ~80 tokens
```

- **The sentinel** (a fresh random marker per command) tells exactly when the output
  has ended and whether the command succeeded. No waiting guesses, no screenshots.
  It is the decades-old `expect` technique, done with a hardware keyboard.
- **Only the new text comes back** (E8: Terminal's whole buffer, 5.6 M characters,
  reads in 98 ms; the new part costs nothing). Long output stays local behind a
  handle (idea 6), with head, tail and grep on request.
- **Long scripts** are pasted (the Companion sets the clipboard, the board presses
  paste, the old clipboard is put back) or typed at the board's pace (D-18).
- **A terminal of its own.** The Companion opens and keeps a dedicated window, so
  typing never lands in the person's work.

**Reading the output, by what is available:**

| Return path | Needs | Speed |
|---|---|---|
| The terminal's text through accessibility (Terminal, iTerm2, Windows Terminal/conhost via UIA, GNOME's VTE via AT-SPI) | the Companion | E8: ms |
| The typed command pipes its own output to the board: `… \| curl -s -X POST http://<board>/api/out` (curl ships with Windows 10+, macOS, Linux) | the board on the same network, a one-session token | network speed |
| OCR of the terminal (monospace text is OCR's easiest case) | any eyes, Companion or HDMI capture | ~100 ms |
| **The lock-key LEDs.** The typed command toggles Caps/Num/Scroll Lock; the host writes the LED state to every keyboard; the board reads the bits | nothing at all: no Companion, no network | slow (bits per second); for short answers like an exit code or a hash |

The last row is Hak5's "Keystroke Reflection", a penetration-testing exfiltration
trick. Here it would be a **consented** return path for a machine with nothing
installed and no network. Two cautions: security software may flag the pattern, and
non-negotiable 10 forbids typing probes for OS detection. So it runs only inside an AI
session the person started, and always restores the lock-key state.

**Because the OS cannot tell, the safety has to be ours:**

- Every command is classified before it is typed: read-only, changes files, deletes,
  installs, network, admin. Anything past read-only shows on the phone first, with
  what it will do.
- Admin (`sudo`, UAC, an elevated PowerShell) only after the person approves.
- A full transcript (commands and exit codes, outputs as hashes, the rule for board
  data) for every session.
- Where it exists, a preview first: `-WhatIf` in PowerShell, `--dry-run`, `ls` before
  `rm`.
- Interactive programs (vim, `top`, password prompts) are detected by no sentinel
  returning in time. The AI is told, and never types into a password prompt except
  through `secret fill`.

- **Nearest prior work:** KVM agents type commands too (mcp-kvm, KaiVM), reading the
  result from pixels; Claude Code-style agents run commands in a sandbox.
- **New:** sentinel-delimited, exit-coded command execution over a hardware keyboard,
  with the output read as text from the OS (or, with nothing installed, from the
  network, OCR or the lock-key LEDs), as the real user on the real machine.
- **Killed if:** the sentinel misfires (an echoed marker read as the end, a prompt
  theme rewriting output) more than once in 1,000 commands across the three OS and
  their default shells.

**Rung 3 built, 2026-12-06** (`tools/agent/ocr.py`, Apple Vision, front window only, no
picture to the model): the System Settings window read as 51 text lines in 484 ms, ~168 tokens as
text against 1,944 for its screenshot (11.6x less). `click text="..."` in a TextEdit document:
whole lines 3/3; single words inside a line (Vision's per-substring box) 5/6 - the miss most
likely the blinking insertion point read as a character beside the word.

## 4. Where each idea saves

In the cost model `input ≈ s·n + o·n(n+1)/2` (n turns, o observation per turn,
s fixed context per turn):

| Idea | Cuts | Mechanism |
|---|---|---|
| 1 Causal perception | `o` | only caused or significant changes |
| 2 Prediction error | `o` | only surprises; right predictions cost about 1 token |
| 3 Context mirror | `o` | never repeat what the context holds |
| 4 Keyboard-native | `n`, errors | no grounding retries, local menu search |
| 5 Outlives the power cycle | capability | tasks across restarts and firmware |
| 6 Data plane | `o` | values stay local |
| 7 UI atlas | `n` → 0 for known paths | local route finding |
| 8 Learn when to look | `o` | cheapest sufficient observation |
| 9 Pipelining | wall time | overlap generation and execution |
| 10 Learn from surprises | surprises fall, `o` and `n` with them | lessons recalled where they apply |
| 11 Terminal over a real keyboard | `o`, `n` | text in and out, exact completion, no sandbox |
| (known) programs, replay, app APIs | `n` | from code execution with MCP, PreAct, UFO² |

## 5. The hands (unchanged from v1)

- **Both pointers, always.** Our own HID device with two report IDs: relative first
  (for the person, games and BIOS), absolute second (for the AI). Chosen per message,
  so there are no reboots. The reboot today comes from the core's
  `USBHIDMouseBase`: a class-wide `static bool initialized`, and one report ID shared
  by both types. PiKVM ships the same dual mode.
  - To prove before shipping: Linux input-device split, Windows absolute monitor
    coverage, macOS, UEFI, iPadOS.
- **The closed loop.** Move, read back, correct, then press, as one board operation.
  The HID endpoint already polls at 1 ms (`bInterval = 1` in the core). On Windows,
  the absolute pointer is reported to map to the primary monitor only; relative steps
  corrected from the read-back cover the others.
- **The USB channel (F8).** The Companion talks to the board down the cable they
  share: about 1 ms, no WiFi. It is HMAC-signed, off until the person starts an AI
  session, and never active on a secure desktop without approval. WiFi stays as the
  fallback.
- **The human always wins.** The AI pauses the moment a person moves the mouse or
  types; a burst saves and restores the pointer and the front window.

**Measured 2026-12-06 (09F7C8, dual pointer, macOS 15.8.1, one display):** calibration by two
read-back points; 25 random targets across the screen landed with a **maximum error of 0.03
points** and no retries. `click #id` (accessibility box, clipped to what is visible) -> verified
move -> press: 287 ms, no button left down. A scroll view's content (iTerm's scrollback) reaches
8,000 points off screen: the first attempt was correctly refused, then fixed by clipping the box
to its window and the display.

## 6. The research programme

| Step | What | Answers | Needs |
|---|---|---|---|
| R1 | Repeat E1-E7 on Windows 11 (VM) and Linux; add dirty-rect sizes | do the pilot findings hold beyond one Mac? | owner OK for capture prompts; the VM |
| R2 | Clock-sync experiment: board timestamps vs OS event and damage timestamps over the USB channel | idea 1's kill test | a dev firmware with timestamps; board flash (ask first) |
| R3 | Prediction accuracy: on recorded tasks, how often is the model's predicted effect right? | idea 2's kill test | API budget (ask) |
| R4 | Key-path vs element-click success and turns on ~30 tasks | idea 4's kill test | benchmark harness |
| R5 | Boot-phase signatures on 3-5 machines' firmwares | idea 5's kill test | the board, real reboots (ask) |
| R6 | Back-references vs repeats: success and tokens | idea 3's kill test | API budget |
| R7 | Static-label agreement across languages and versions (simulated with several user profiles and locales) | idea 7's kill test | VMs |
| R9 | Sentinel reliability: 1,000 commands per OS and default shell; output read via accessibility, network pipe and OCR | idea 11's kill test | VMs, the board |
| R10 | A month of lessons on the owner's own use: surprises per 100 actions and success, weekly | idea 10's kill test | phase 2 built |
| R8 | The full benchmark: screenshot baseline vs each idea switched on, one at a time and together | the headline numbers | all of the above |

**R8, first slice - measured 2026-12-06** (`tools/ai_research/bench.py`; Sonnet via `claude -p`;
same board hands, same pointing; four tasks: macOS version, free disk, front app and window,
show the Fonts panel; success checked by the script).

| | HID-Fi agent | Screenshot agent (1,944-token picture per look) |
|---|---|---|
| Round 1, success | 4/4 | 4/4 |
| Rounds 2-3 (8 runs each), success | 8/8 | 8/8 |
| Turns | **29** | 40 |
| Wall time | **69 s** | 94 s |
| Input tokens (cache read + created) | **0.92 M** | 1.31 M |
| Cost the CLI reported | **$0.44** | $0.62 |

What round 1 taught: on "show the Fonts panel" the HID-Fi agent lost (10 turns; a re-run with the
transcript spiralled to 57 turns, 319 s). Its first Cmd+T *had* opened the panel, but `see windows`
read the window server's normal layer, which leaves floating panels out, so it never saw its own
success and toggled the panel shut and open; it also ran `osascript`, which raised a macOS
permission prompt (answered Don't Allow - the agent must never grant one). Fix: every input now
returns what it changed (`effects.py`: windows of the front app including panels and dialogs, front
app, title, focus, system dialogs), e.g. `ok GUI+T · + panel "Fonts"`. After it: 5-6 turns.

Honest reading: four simple tasks, two runs per cell after the fix. Most input tokens are the AI
host's own system prompt resent every turn (~31K in Claude Code), so savings show mainly as fewer
turns; per look the difference is far larger (a ~20-token change line vs a 1,944-token picture), and
a leaner host (our own agent, Phase 6) would keep most of it.

**Lean host** (`bench.py --lean`: the AI host's own system prompt replaced by one line, its
built-in tools dropped, so the agent's observations are what is measured - as in our own loop):
four tasks x three rounds, iTerm cleared before each task (an earlier run's answer left on screen
had let the screenshot agent read it; that contaminated run is discarded).

| | HID-Fi agent | Screenshot agent |
|---|---|---|
| Success | 12/12 | 12/12 |
| Turns | **30** | 43 |
| Input tokens | **177K** (-43%) | 312K |
| Output tokens | **1,838** (-43%) | 3,208 |
| Cost the CLI reported | **$0.063** (-76%) | $0.260 |

Per task: version 2 vs 4 turns; front app 2 vs 2; Fonts panel 3-4 vs 5-9 turns (17.7-24.4K vs
36.6-84.7K tokens); free disk 2-3 vs 2 turns - the screenshot agent read it off the System
Settings "About" window that was open, which is fair.

**Harder tasks, lean host, two rounds:** a file job (create a folder, five files, rename all to
.md; checked on disk, then removed) and a count (.swift files in a folder).

| Task | HID-Fi agent | Screenshot agent |
|---|---|---|
| files | 2/2 ok; 2 turns, ~12K tokens, ~6 s each | 1/2 ok; 5 turns / 37.5K, then **failed after 21 turns, 399K tokens, 188 s** |
| count | 2/2 ok; 2 turns, 11.7K | 2/2 ok; 5 turns, ~36.9K |
| **Both** | **4/4, 8 turns, 47.6K tokens** | 3/4, 36 turns, 511K tokens (**10.7x more**) |

The more a task is real work rather than a glance, the wider the gap: exact command output against
reading a picture of a terminal, and one turn per job against one turn per look.

**A GUI-heavy task, lean host** (`note`: make a TextEdit document with one line, save it as plain
text in the home folder; checked on disk). This is the screenshot agent's home ground.

| Run | HID-Fi agent | Screenshot agent |
|---|---|---|
| before the fixes | failed, 127 turns | ok, 17 turns, 81K |
| after type/menu tools, never-paste, settle (2026-12-06) | failed, 18 turns, 127K (lost its turns hunting its file with `find ~`, which raised privacy prompts) | not run (a prompt held the focus) |
| after the home-walk refusal (1 round) | **ok, 21 turns, 160K, $0.096, 63 s** | ok, 17 turns, 207K, $0.143, 42 s |

| three more rounds | ok 3/3: 54 turns / 814K / 398 s, 25 / 211K / 92 s, 37 / 367K / 119 s | ok 3/3: 24 / 361K, 27 / 447K, 35 / 721K |
| **all four rounds** | **4/4, 137 turns, 1.55M tokens, $0.65** | **4/4, 103 turns, 1.74M tokens, $0.83** |

On a task made of clicks and menus the two are about level: HID-Fi 11% fewer input tokens and 23%
lower cost, but a third more turns, slower, and with a wide spread (one 54-turn run). GUI work is
where text eyes help least; the gap is widest on real work (above), 10.7x. The outlier is not
explained yet: bench.py keeps no transcript, so the next step is to save each run's tool calls.

**One verified lesson, measured (2026-12-07, after the traces and fixes below).** The traces showed the
Save dialog as the cost, and why: the board's keys outran the dialog's focus change. Fixed in the tool
(`type` stops when the focused field changes and says what went where) and taught as one lesson, verified
end to end at the agent's speed through its own tools: *Save dialog: GUI+SHIFT+H (home folder), GUI+A, the
name, ENTER*. A/B, alternating, three pairs, lesson file reset each run, environment checked after every
run:

| | turns | input tokens | cost | time |
|---|---|---|---|---|
| with the lesson | 18 / 19 / 21 = 58 | 445K | $0.19 | 211 s |
| without | 52 / 26 / 24 = 102 | 1.07M | $0.45 | 609 s |

-43% turns, -58% tokens, -57% cost, -65% time, and the spread collapses (18-21 turns). An earlier lesson
for the same dialog, checked once by hand, did not help - it was wrong at the agent's speed. Per run that
is about $0.063 against about $0.21 for the screenshot agent on the same task earlier the same night
(those runs had stray TextEdit copies around, so the comparison is indicative, not clean). This is the
"learning from surprises" loop working once, end to end: a trace shows where the turns go, the cause is
found, the fix goes in the tool, and what the tool cannot fix becomes a verified lesson.

**R12 - where does hardware-typed text land? Measured 2026-12-07** (`tools/ai_research/hid_typing_exp.py`;
no model; the board's own keys; each trial reset through accessibility, never the board).

*Prior art (searched 2026-12-07).* Hardware HID agents exist: HIDAgent (Bigham, UIST 2026,
arXiv 2602.00492) - RP2040 + HDMI capture, pixels in, HID out - validated through five use cases, with a
fixed 100-200 ms sleep between commands; also usehid, agentkvm. Keys lost to focus races are known UI
flakiness (Selenium's docs; Claude in Chrome dropping leading characters). What none reports is a measure
of how often HID-typed text arrives wrong, nor a way to correct it: a pixel-only HID agent cannot read the
field, and a software agent sets the value and never meets the race. HID-Fi has the keys and the OS's
account of the focused field on the same machine.

*Result (15 trials a cell):*

| scenario | A blind fast | B blind paced, 150 ms/key | C watch the focus, stop on change | **D verify + repair** |
|---|---|---|---|---|
| TextEdit Save panel, `~/hidfi-r12.txt` | **0/15**, 0.34 s | 15/15, 2.75 s | 4/15, 0.40 s | **15/15, 1.54 s** |
| a document (control) | 15/15, 0.91 s | 15/15, 7.59 s | 15/15, 0.91 s | **15/15, 1.27 s** |
| Spotlight, typed at once after GUI+SPACE | 15/15, 0.34 s | 15/15, 1.65 s | 15/15, 0.34 s | **15/15, 0.70 s** |

*Why C fails.* Traced: the panel keeps the focus in its name field until 0.39 s - after the last key was
sent - then opens its path field holding `~di-r12.txt`: it took every key, and lost `/hi` and an `f` while
replacing one field with another. The damage happens inside the app after delivery, so no watch on the
focus can stop it; only reading the outcome can. (A smoke trial of A passed once: it is a race, nearly
always lost.)

*Kill test.* If blind pacing were as fast, or blind speed as correct, D would add nothing. It is 1.8x
(Save panel) to 6x (document) faster than pacing, and 15/15 where blind speed is 0/15.

*In the product.* `type` (Python server) now reads the focused field and its selection first, works out
what the field should hold, types at full speed, reads it back after the app has reacted, and retypes a
single-line field (select all, the expected text) up to twice; a document is checked and reported, never
select-all retyped; a field the app moved the text into is repaired there. Live, through the agent's own
tools: "typed 20 characters · repaired: the app lost characters; retyped 1x, the field now holds it (the
app moved it to another field)", then Enter, Enter - the file saved in the home folder, exact.

**R12b - the outcome, not the field (2026-12-07, 10 trials each).** Same Save panel, but scored on the
file: a new document saved through the panel, checked on disk in the home folder.

| route | file saved, exact | median |
|---|---|---|
| B path typed one key per 150 ms | 10/10 | 4.57 s |
| D path fast, read back, select-all retyped | **2/10** | 4.27 s |
| F path fast, read back, retyped one key at a time | 5/10 | 6.81 s |
| E GUI+SHIFT+H (home folder), then the name - the lesson | **10/10** | **1.87 s** |
| P the product's `type`, learning as it goes | **9/10** (the 1 = the first encounter, reported) | 5.09 s |

*What it means.* D's field showed the right text every time (R12: 15/15) yet the file went to the wrong
place 8 times in 10: the panel acts on each key as it arrives, so a field repaired after fast keys can
show the right text while the app's state is wrong. Value-level checking is not enough for such fields;
the outcome has to be checked, and the field typed slowly from the first key. So the product now:
checks every typed field (R12); repairs fast only a field that kept the focus and merely lost keys; when
the app moves the text into another field mid-typing, remembers that field as one that acts on text as it
arrives (`~/.hidfi-agent/reactive_fields.json`), tells the AI the app may have acted on part of it and
the result must be checked, and types that field one key at a time from then on - 9/9 after the first.
Ordinary fields keep full speed (document and Spotlight: fast was already 15/15).

**R12c - how common are such fields? (2026-12-07, 15 trials each).**

| field | A blind fast | B blind paced | D verify |
|---|---|---|---|
| Finder, Go to Folder (`~/HID-Fi/tools/ai_research`) | 15/15, 0.58 s | 15/15, 4.81 s | 15/15, 0.94 s |
| the agent's terminal, a 62-character line (not run) | 15/15, 1.38 s | 15/15, 11.54 s | 15/15, 1.38 s |

Over the five fields measured (document, Spotlight, Finder's Go to Folder, a terminal line, the Save
panel), blind speed lost keys in one - the Save panel's path - and lost them every time there. Pacing every
key, as a pixel-only HID agent must, costs 5-8x on all five to protect against that one. Typing fast,
reading the field back from the OS, and learning which fields act on text as it arrives gets the speed
everywhere and the correctness on the one that needs it (R12b: 9/9 after the first encounter). This
needs the keyboard and the OS's account of the field on the same machine - HID-Fi's combination; HIDAgent
(pixels only) cannot read the field, a software agent never types.

**R12d - probe the first key, remember the verdict (2026-12-07, 10 trials each).** Learning only from a
failure misses the first encounter (R12b: 9/10). Probing instead: type one key, read the field back; a
field that reacted (the focus moved, or it holds something other than that key - an inline completion with
its suggestion selected counts as calm) gets the rest one key at a time; the verdict is kept per field
(`reactive_fields.json`, `calm_fields.json`), so the probe is paid once per field.

| | probe alone (Q) | **the product's `type`, fresh stores (P)** | blind fast (A) |
|---|---|---|---|
| saved file through the Save panel | 10/10, 5.09 s | **10/10, 5.10 s** | - |
| Save panel field | 10/10, 3.28 s | - | 1/10, 0.34 s |
| document | 10/10, 1.61 s | 10/10, 2.05 s | 10/10, 0.91 s |
| Finder, Go to Folder | 10/10, 1.26 s | 10/10, 1.74 s | 10/10, 0.58 s |
| terminal line | 10/10, 2.05 s | 10/10, 2.56 s | 10/10, 1.39 s |
| Spotlight | 10/10, 2.16 s (completion read as a reaction) | 10/10, 1.33 s | 10/10, 0.35 s |

The product's `type` is exact everywhere including the first encounter; it costs 0.5-1.2 s over blind speed
per call (the read-back and the change report), and stays 2-8x faster than pacing every key. Stores after
the run: reactive = the Save panel's name field; calm = Finder's path, the document, the terminal.

**R12e - does it show at the AI-task level? Not yet (2026-12-07).** Sonnet saving a note into a named
folder (`bench.py --only=dest`), the new typing against the commit before R12 (`--agent-dir`, a git
worktree), 3 alternating pairs, fresh field stores each run: new 19 / 65 / 78 turns (2.38M tokens, $0.86),
old 88 / 20 / 63 (2.60M, $0.96), all 6 ok. No difference that the spread (19-88 turns) does not swamp.
The traces say why: the agents reached the folder through Go to Folder (`~/hidfi-bench-dest`, Enter) - a
calm field - and none typed a path into the panel's reactive name field; no reactive field was learned in
any run. So R12's gain is real at the typing layer (R12-R12d) but this task did not exercise it; showing
it at the task level needs a task whose natural route goes through a reactive field, or many more runs.

**R12f - the AI-level test, done properly (2026-12-07, 10 alternating pairs).** Task `pathsave`: make the
note and, in the Save dialog, type the full path `~/hidfi-bench-dest/hidfi-bench-dest.txt` - so every run goes
through the panel's reactive field. New typing (R12d, fresh field stores each run) against the commit before
R12 (`--agent-dir`, a git worktree). One new-arm run is excluded: the board broker reached its 12-hour limit
mid-run (its last six tool calls failed with BrokenPipe).

| | finished | turns (successful runs) | median turns | median cost |
|---|---|---|---|---|
| new typing | 8 of 9 | 28, 67, 38, 23, 21, 41, 19, 18 | **25.5** | **$0.10** |
| old typing | 10 of 10 | 45, 47, 49, 38, 50, 36, 42, 73, 32, 28 | 43.5 | $0.18 |

Fewer turns with the new typing: Mann-Whitney two-sided p = 0.045 (successful runs). Cost: lower but not
significant (p = 0.12). The new arm's one failure was its first run, lost launching TextEdit before any typing.
Every new run learned the panel's name field as reactive. Old typing always recovered - more slowly - so the
gain shows as turns, not as success. A modest, borderline-significant AI-level effect, consistent with the
typing-level results (R12-R12d); more pairs would firm it up.

**R12g - 20 pairs: the AI-level effect is significant (2026-12-09).** R12f repeated (10 more alternating pairs,
same task, same arms, fresh field stores each run), pooled with R12f (one run excluded there: the broker died).

| 39 runs | new typing | old typing | p (Mann-Whitney, two-sided) |
|---|---|---|---|
| finished | 18 of 19 | 20 of 20 | - |
| median turns | **22.5** | 46 | **0.0005** |
| median cost | **$0.088** | $0.196 | **0.002** |
| median input tokens | **198K** | 470K | **0.001** |
| total cost (successful runs) | $2.37 | $4.26 | |

Round 2 alone, paired: new used fewer turns in 8 of 10 pairs (Wilcoxon p = 0.02). An AI (Sonnet) driving a Mac
through HID-Fi finishes a task that goes through a reactive field in **half the turns at less than half the
cost** when its keyboard checks where its keys landed. The one failure in the new arm came before any typing.

**R12h - every app's Save dialog, not one app (2026-12-09, 15 trials each).** TextEdit's Save panel is macOS's
own NSSavePanel; the same test in another Apple app's Save panel (Script Editor, launched by the script, quit
after):

| Script Editor Save panel, `~/hidfi-r12x.txt` | correct | median |
|---|---|---|
| A blind fast | **6/15** | 0.37 s |
| B blind paced | 15/15 | 2.94 s |
| D verify + repair | **15/15** | **1.60 s** |
| Q probe first key | 15/15 | 3.48 s |

Blind speed fails here too, less often than in TextEdit (0/15) - the race is the same panel's, its odds depend on
the app's timing. So the reactive field is the system Save panel's, met in every Mac app that saves a file, and
the read-back fixes it there as well.

**R12i - Open dialogs too (2026-12-09, 15 trials each).** GUI+O in TextEdit (NSOpenPanel), the path
`~/HID-Fi/tools` typed into its path field: A blind fast **2/15** (0.32 s), B blind paced 15/15 (2.58 s),
D verify + repair **15/15 (1.51 s)**, Q probe first 15/15 (3.12 s). Every file dialog - Open and Save, in every
Mac app - is a field that loses keys typed at speed.

**R12j - not with a smaller model (2026-12-09, Haiku, 8 pairs).** The same pathsave A/B driven by Haiku: all 16
ok; new typing median 70.5 turns, old 59 (Mann-Whitney p = 0.87; paired Wilcoxon p = 1.0); cost $1.07 vs $1.22.
No effect. The traces say why: Haiku typed the path and then wandered - unrelated shortcuts (Cmd+Shift+J,
Cmd+Option+L), runs of Tab, clicks - so where its keys landed was not what held it back. The R12 gain shows when
the AI is able enough that typing reliability is the bottleneck (Sonnet, R12g), not below that.

**R15 - how good are the commands "Ask in your own words" gets? (2026-12-10; partly measured.)**
`tools/ai_research/ask_quality.py` asks 12 everyday requests per OS with the dashboard's own prompt (read from
`web_ui.h`: `ASK_BASE` + `ASK_RULES`), model Claude Haiku 4.5 (the Fast default); `ask_quality_run.py` runs
each command on its OS and judges it (works / env / silent / broken).

- **macOS, measured: 11/12 work** (df, top, find+du in ~/Documents, uptime, login items, photo count, sw_vers,
  zip - parsed only, sysctl, scutil). The 12th, `lsof -i :8080`, was right but silent (nothing listening: exit 1,
  no output) - the person would read "failed, printed nothing". Every OS's rules now say: when nothing is found,
  say so in plain words.
- **Windows and Linux: not measurable through `claude -p`.** Even with its own system prompt replaced, no tools
  and its per-session sections excluded, Claude Code still tells the model the machine is macOS: for "Windows" it
  answered `df -h`, or asked "the system shows macOS (darwin) - which do you mean?"; for "Linux" it used
  `sw_vers` and `~/Library`. The dashboard's real call carries no such hint. A clean measurement needs a raw API
  key. What could be read: whenever it did not stop over the conflict, its Windows answers were proper
  PowerShell (`Get-Process | Sort-Object WorkingSet`, `Get-NetTCPConnection -LocalPort 8080`, `Compress-Archive`).
- **Changes from it:** per-OS rules in the prompt (Windows: PowerShell cmdlets only, never df/grep/head -
  Select-Object -First N; Mac: mdfind, never walk the whole home folder; Linux: ss/ip); "nothing found" said in
  words. The first attempt was also invalid - `claude -p` with tools ran the commands on this Mac and answered
  from its own findings - and is not counted.

**R14 - a census of reactive fields: does the one-key probe predict corruption? Yes, 56/56 (2026-12-10).**
`tools/ai_research/field_census.py` (no model; board 4C39EC on v4.6 over its COM port; owner idle >= 120 s).
For each field, two independent measurements per trial, each on the field freshly opened and cleared: the
probe (one key typed, read back from the OS: calm or reactive, `typing_check.probe_verdict`) and blind typing
(`~/Desktop/census note 42` at full speed, read back: intact - a selected inline suggestion after it counts -,
carried whole into another field, or wrong). 8 trials per field:

| field | probe reactive | blind typing |
|---|---|---|
| Script Editor document (calm control) | 0/8 | intact 8/8 |
| Save panel name field, given a path (R12's positive control) | 8/8 | wrong 4/8, carried whole into the Go-to sheet 4/8 |
| Save panel Go-to field | 0/8 | intact 8/8 |
| System Settings search | 0/8 | intact 8/8 |
| Finder search | 0/8 | intact 8/8 |
| Spotlight | 0/8 | intact 8/8 |
| Finder's Go to Folder (added the same day) | 0/8 | intact 8/8 |

The probe flags the one field that corrupts fast text every time and raises no false alarm on the six calm
ones (48/48; 56/56 trials in all), so the product slows down only where it must. Reactive here means the first key ("~") moves the
keys to another field; half the time the fast keys raced that hand-over and arrived wrong. Limits: six fields,
one Mac (macOS 15), one text. Measurement lessons from the pilot, fixed before the run: Spotlight is its own
process (read the system-wide focus, not the front app's); the probe's own key can change the field (a fresh
open for the blind half); clean up through each app's own buttons, never keystrokes into whatever is in front.

**R13 - do hardware keys reach where software keys cannot? Not here (2026-12-09, a null result).** A pilot
suggested synthetic key events (what software agents post, CGEventPost) did not reach a terminal with Secure
Keyboard Entry on while HID-Fi's did. The rigorous run (`tools/ai_research/secure_input_exp.py`: macOS secure
input proven on or off for every trial by `kCGSSessionSecureInputPID`, 5 trials a cell) overturned it: normal
5/5 synthetic, 5/5 HID; secure input on 5/5 synthetic, 4/5 HID. Secure Keyboard Entry does not stop posted
events; the pilot's miss was an artifact (likely the focus after the menu toggle). The one HID miss happened with
the owner active (idle 54 s - the run should have waited for 120 s; my slip). Where hardware keys may still be the
only way in - the login window, a locked screen, BIOS/UEFI, a remote session that ignores injected events - is not
tested here (it would need the owner's password or another machine).

**R12k - a longer task: three saves (2026-12-09/10, 12 pairs).** Task `multisave`: three documents, each saved
by typing its full path into the Save dialog; new typing against the commit before R12, alternating, all 24 ok.

| 24 runs | new typing | old typing | p (Mann-Whitney / paired Wilcoxon) |
|---|---|---|---|
| median turns | **49** | 77 | **0.007 / 0.007** (fewer in 11 of 12 pairs) |
| median cost | **$0.20** | $0.35 | **0.017 / 0.043** |
| median input tokens | **545K** | 1.03M | **0.010 / 0.016** |

The gain holds on a longer, multi-dialog task: about 28 turns saved per run against about 23 on one save (R12g).
It grows with the work, though each further dialog adds less than the first.

**R12l - the Open dialog in a task (2026-12-10, 12 pairs).** Task `opentask`: open a file in TextEdit by typing
its full path into the Open dialog, then report its text. All 24 ok. Pooled: new typing median 10 turns, old 11
(Mann-Whitney p = 0.16; paired Wilcoxon p = 0.05); cost no different. But the tails differ: new typing never took
more than 12 turns (8-12), old took 17-21 in five runs. The traces say why: most runs pressed GUI+SHIFT+G first,
which opens the Go-to-folder field - a calm field - and typed the path there; only runs that typed straight into the
dialog met the reactive field, and those are old typing's long runs. So R12 removes the long tail; it adds nothing
when the AI happens to take the calm route. (The first 6 pairs alone gave p = 0.046; pooled it is not significant -
recorded as the pooled result.)

**R11 - a small LOCAL model through HID-Fi, measured 2026-12-06** (`tools/agent/local_agent.py`,
`tools/ai_research/bench_local.py`; Ollama on the owner's 18 GB MacBook, offline, zero cloud tokens;
same six tasks and checks; memory guard: load only with >= 5 GB free, unload after).

| Model (size) | Tasks done | Time per task | Notes |
|---|---|---|---|
| ministral-3:3b (3 GB) | 3/6 (deterministic, 2 rounds) | **0.8-7 s** | version, front app, file job; fails disk (answers % used), Fonts (believes TextEdit has none), count (lists 4 files, says 3) |
| qwen3:4b (2.5 GB) | 3-4/6 | 12-108 s | thinks aloud even with /no_think; once never acted on the file job |
| Claude Sonnet (cloud, R8) | 6/6 | 4-10 s | |

What it taught about the tools, fixed for every model: the board's key allowlist silently ignores
names it does not know and still answers ok, so `⌘+⇧+F` pressed nothing for four turns - `key` now
turns symbols and words into board names; `see menu` without words now lists the menus and asks for
words; small models need the explicit `app: | window: | focus:` labels. Reading: text observations
make a free, private, offline first tier real for simple lookups and file jobs; anything needing
app knowledge or arithmetic still wants a larger model - a router (local first, escalate on a failed
check) is the design, not either alone.

**Local first, cloud on missing evidence (R11 follow-up, 2026-12-06)** (`tools/agent/router.py`):
the small model's answer is kept only when the computer's own evidence backs it - every number in
it appears in a tool output, a "done" follows a step that worked (exit 0, a shown change), and it
does not give up - otherwise the task goes to the cloud model. Evaluated offline on 18 local runs
(ministral-3:3b, 3 rounds x 6 tasks), escalations counted at the cloud agent's measured cost and
success (R8 lean, 12/12):

| | Success | Cloud tokens |
|---|---|---|
| Local alone | 9/18 | 0 |
| **Routed** | **15/18** | **131K (-47%)** |
| All cloud | 18/18 | 249K |

The three misses are one systematic case: "62%" for free disk - a number the tools did show, for a
different question (left as is: a rule for it would fit the benchmark, not the world). The router is
also cautious once: it escalated a correct file job whose final names no tool had printed. Prior art:
cost cascades between models (FrugalGPT); new here is deciding from the computer's own evidence (exact
command output and change reports) rather than a learned confidence score. End to end (after fixing a harness hang - `capture_output` waited
on pipes an MCP server left behind kept open): 12 real routed runs in 1 min 45 s, **10/12 correct**,
6 escalations all successful, 99.7K cloud tokens against ~166K for all-cloud (about -40%); the two
misses are the same "62%" disk answer.

**Honest accounting** (the survey's main open problem): every result reports success,
input and output tokens, turns, wall time, mechanical latency, wrong clicks, the
Companion's CPU and memory, and the cost of any local model. A saving that moves cost
elsewhere is not a saving.

## Sources (accessed 2026-12-05)

- HIDAgent: https://arxiv.org/abs/2602.00492 · KaiVM: https://github.com/hardrave/KaiVM · mcp-kvm: https://github.com/ki-sum/mcp-kvm · NanoKVM-Go: https://www.producthunt.com/products/nanokvm-go · AgentHands: https://github.com/GoxyRep/AgentHands
- Screen2AX (33% of macOS apps fully accessible): https://arxiv.org/abs/2507.16704
- Vercel agent-desktop: https://www.marktechpost.com/2026/10/31/vercel-labs-agent-desktop-computer-use/ · A11yPilot: https://github.com/AryaMehr-Nam/A11yPilot
- AgentOccam: https://arxiv.org/abs/2410.13825 · D2Snap: https://arxiv.org/abs/2508.04412
- Agent-Computer Observation Interfaces: https://arxiv.org/abs/2606.29472 · Don't Sleep, Keep Watch: https://arxiv.org/abs/2611.28947 · WaitLens: https://arxiv.org/abs/2610.32482
- AgentRR: https://arxiv.org/abs/2505.17716 · PreAct: https://arxiv.org/abs/2606.17929 · EchoPath: https://arxiv.org/abs/2609.16635 · GPA: https://www.salesforce.com/blog/gpa-gui-process-automation/
- AutoDroid: https://arxiv.org/abs/2308.15272 · GUI-explorer: https://arxiv.org/abs/2505.16827
- Code execution with MCP: https://www.anthropic.com/engineering/code-execution-with-mcp
- UFO²: https://arxiv.org/abs/2504.14603
- Speculative Actions: https://arxiv.org/abs/2510.04371 · TomasuLLM: https://arxiv.org/abs/2609.38201
- OSWorld-Human: https://arxiv.org/abs/2506.16042
- Efficient GUI Agents survey: https://arxiv.org/abs/2609.02309
- A11y-CUA: https://arxiv.org/abs/2602.09310
- ExpeL: https://arxiv.org/abs/2308.10144 · Claude fine-tuning (Claude 3 Haiku, Bedrock only): https://www.anthropic.com/news/fine-tune-claude-3-haiku-ga
- Hak5 Keystroke Reflection: https://shop.hak5.org/blogs/usb-rubber-ducky/keystroke-reflection
- Claude vision (token formula): https://platform.claude.com/docs/en/build-with-claude/vision
- DXGI dirty rects: https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_2/nf-dxgi1_2-idxgioutputduplication-getframedirtyrects · ScreenCaptureKit frame info: https://developer.apple.com/documentation/screencapturekit/scstreamframeinfo
- Absolute HID mouse on Windows monitors: https://community.osr.com/t/absolute-mouse-data-on-multi-monitors/21698 · PiKVM dual mouse: https://docs.pikvm.org/mouse/
- Arduino-ESP32 core 3.3.12 `libraries/USB/src/USBHIDMouse.cpp`, `USBHID.cpp` (read locally)

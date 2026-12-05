# AI control: eyes, hands, and a small bill

Status: **plan** (2026-12-04). Nothing here is built yet. The research behind it, and
two changes to it (both pointers always present, no reboot; the Companion reaches the
board over their shared USB cable), are in [AI_CONTROL_RESEARCH.md](AI_CONTROL_RESEARCH.md). It extends ROADMAP item 3,
Phase 2, and replaces the "it cannot see the screen" limit in
[AGENT_CONTROL.md](AGENT_CONTROL.md).

The goal: a person says what they want, in their own words, to the AI they already
use, and it gets done on the computer HID-Fi is plugged into - accurately, and for a
fraction of the tokens a screenshot-driven agent spends.

---

## 0. What it is for: superpowers, not a chatbot

The owner's brief (2026-12-05): a person opens the dashboard, has the Companion on the
computer and any AI connected, and asks. The computer does it. Not AGI, and never
called that. It is the Flipper Zero idea applied to a computer: one small device,
many superpowers, each one simple to use.

| Superpower | What the person says | Built from |
|---|---|---|
| **Do** | "Rename these photos by date", "install VLC", "turn on dark mode" | the terminal (RESEARCH idea 11), the app's own verbs, the UI as the fallback |
| **Find** | "where's the invoice from Kumar?", "which app is eating my battery?" | file and process layers, the terminal |
| **Watch** | "tell me on my phone when the render finishes / the download fails" | OS events at zero tokens (idea 1) |
| **Remember** (second brain, opt-in) | "what was I working on Tuesday?", "the article about solder paste I read last week" | a local, encrypted log of *what* happened (apps, titles, files, commands), never screenshots; private windows and password fields excluded; never leaves the computer unasked |
| **Repeat** | "do my Monday report", once shown or once done | routines, replayed at zero tokens (idea 10 graduates lessons into them) |
| **Rescue** | "boot into BIOS and turn on virtualization", "fix my mum's laptop" | the board survives restarts (idea 5); the phone is the screen |
| **Hands-free** | for someone who cannot use a mouse or keyboard | all of it, voice later (ROADMAP 4) |
| **Many machines** | "update all three PCs" | one dashboard, several boards |

**"Any AI", honestly.** Two doors, both first-class:

1. **The dashboard's Ask box** (standalone): the Companion runs the agent and talks to
   the AI the person chooses: an API key (Claude, OpenAI, Gemini) or a local model
   (Ollama, LM Studio); the zero-token tiers need no AI at all.
2. **The person's own AI app** (Claude Desktop, Claude Code, Cursor, ...) over MCP,
   which is the only way to use a Claude *plan* rather than an API key; Anthropic does
   not allow a third-party app (our dashboard) to run on a plan.

## Night shifts: how the work gets done

The owner hands over at night ("I'm going to sleep"). Each night is one **baby step**
that ends tested, committed locally, and written up for the morning:

- **Built in order of what everything else stands on**: eyes that read (no input),
  then hands (input), then the loop, then the superpowers.
- **Done means tested**: unit tests, the existing suite (`python tests/run.py`) green,
  and the step proven on the real machine where it can be safely.
- **A morning note** (`docs/NIGHT_LOG.md`): what was built, what was proven and how,
  what failed, what is next, and what needs the owner's hands or decision.
- **Never at night without prior permission**: pushing, flashing the board, typing on
  the owner's Mac outside a test page, spending money, touching routers or the
  network. The permissions given are recorded at the top of the night log.

Suggested first nights, each standalone and testable:

| Night | Baby step | Proven by |
|---|---|---|
| 1 | Companion `eyes` crate (macOS): window map, front app's elements (compact form), menu-catalogue search, terminal buffer read; no input | unit tests on recorded trees; a live read-only run on the Mac (metrics only) |
| 2 | Sentinel shell protocol (idea 11) as a library: framing, exit codes, timeouts, interactive-program detection | tests against a fake terminal and the real Terminal buffer |
| 3 | MCP bridge with `see` only, wired to `eyes`; Claude Code on the Mac can ask what is on screen | a scripted MCP session; token sizes recorded |
| 4 | Dual pointer firmware (both pointers, no reboot), simulator and static tests | `tests/run.py`; on the board only with permission |
| 5 | `act` over the existing WiFi path, then the closed loop | the e2e test page, with permission |

## 1. How computer-use agents work today, and where the cost goes

Every computer-use agent is the same loop: **screenshot → model picks one action →
a harness performs it → screenshot again**. The model never touches the computer; it
answers "click at x, y". Anthropic's reference harness fakes the input with `xdotool`
inside a VM. HID-Fi replaces that fake with a real USB keyboard and mouse.

The bill is the pictures. Claude reads an image in 28×28 pixel patches:
`tokens = ⌈width/28⌉ × ⌈height/28⌉` (Claude 4.7 and later read up to 2576 px,
capped at 4,784 tokens; source: Claude vision docs).

| What the model looks at | Tokens |
|---|---|
| 1920×1080 screenshot | 2,691 |
| 1440×900 (a MacBook's screen) | 1,716 |
| 1280×720 screenshot | 1,196 |
| 1024×576 screenshot | 777 |
| 400×300 zoomed crop | 165 |
| A list of the window's 60 clickable elements, as text | ~300-600 |
| One line: "Notepad - Untitled, focus: text area, dialog: none" | ~20 |

And it compounds. A conversation sends its history again on every turn, so the 20th
screenshot is paid for alongside the 19 before it. A 20-step task that takes one
1080p screenshot per step carries about **565,000 image tokens** through its turns
(2,691 × (1 + 2 + … + 20)). On a Claude plan that is not a bill but the usage limit:
the same window holds a handful of tasks instead of dozens.

What the field has measured: agents that read the OS **accessibility tree** instead of
pixels report 78-96% fewer tokens (Vercel Labs agent-desktop: 31K vs 198K on a 52-step
task; A11yPilot: -89%). Microsoft's UFO² uses the tree plus vision. These figures are
self-reported; Phase 0 below measures ours.

## 2. The idea: look as little as possible, and as cheaply as possible

The Companion already runs on the computer, already captures its screen, and can read
what the OS knows about every window and button. So the AI gets a **ladder of looks**,
cheapest first, and only climbs when the rung below cannot answer.

| Rung | What the AI gets | Tokens | Comes from |
|---|---|---|---|
| 0. Don't look | the action is known: `do copy`, `open Calculator`, `type …` | 0 | the board's OS-aware actions (exist today) |
| 1. State line | after every action: front app and window, focused element, dialogs that appeared, what changed | ~20-60 | Companion, every OS |
| 2. Elements | the front window's visible, clickable things, numbered: `#7 button "Save"` | ~5-10 each | accessibility: UIA (Windows), AX (macOS), AT-SPI (Linux) |
| 3. Text | words on screen with boxes, numbered, for apps the tree cannot see (games, canvas, remote desktops, some Java apps) | ~3-6 per word | OS OCR: Apple Vision, Windows.Media.Ocr; `ocrs` (pure Rust) on Linux |
| 4. Small picture | ~1024 px wide JPEG, with the numbers of rungs 2-3 drawn on it ("Set-of-Mark") so the answer is "click #12", not pixel guessing | ~780 | screen capture (exists) |
| 5. Zoom | a crop at full resolution, for small text or icons | ~150-800 | screen capture |

Rough effect on the 20-step task: batched into ~8 turns, mostly rungs 1-2, two small
pictures - about **20,000 perception tokens instead of 565,000**, an order of
magnitude or more. A target, not a measurement, until Phase 0.

### The other savers

| Saver | How | Why it matters |
|---|---|---|
| Waiting costs nothing | `wait "Saved" 10s`, `wait window "Print"`, `wait still`: the Companion watches and answers once | the model never polls with screenshots |
| Many actions, one turn | `act` takes up to 32 steps and stops at the first that fails, saying where | fewer turns = less history re-sent |
| Answers carry the change | every result ends with the state line and what appeared or vanished | the next look is often unnecessary |
| Routines | a task that worked is saved by element names, not pixels, and replays later for 0 model tokens ("do my timesheet") | repeated jobs cost nothing |
| A small tool list | ~5 tools, under 3.5 KB (the rule `tests/unit/test_hidfi_tool.py` already enforces) | tool definitions are paid every turn |
| Pictures stay small | JPEG, ~1024 px, never sent unasked | |
| In our own agent (Phase 6) | keep only the newest picture in history, prompt caching, a smaller model for routine steps | the MCP host owns history; our own loop can prune it |

## 3. Accurate hands: the closed loop

Clicking the right pixel is where screenshot agents fail (Retina scaling, several
monitors, mouse acceleration). HID-Fi can do better than any software agent because it
has both halves:

1. **The board moves the pointer absolutely** (`mouse_abs`, 0-32767): one coordinate,
   one place, no acceleration. Relative and absolute pointers will both be present at
   all times, chosen per message, so nothing reboots (RESEARCH section 6).
2. **The Companion reads where the pointer actually is** (GetCursorPos / CGEvent / X11).
3. So every click is **move → read back → correct → press**. A calibration on pairing
   (four corners and the centre of each monitor) fits the map; each click re-checks it.
   Wrong monitor, scaling change, a resolution switch: caught before the press, not
   after.
4. The AI rarely gives coordinates at all: it says `click #7`, the Companion knows #7's
   box from the accessibility tree, the board clicks its centre.

## 4. Connecting to Claude without an API key

**Yes, and within Anthropic's rules:** HID-Fi becomes a tool that the person's *own*
Claude app calls. They use their own plan; HID-Fi never signs into their account.

| Route | For | Notes |
|---|---|---|
| **Claude Desktop extension** (`.mcpb`, double-click to install) | most people, macOS and Windows | a one-file bundle of our MCP bridge; images in tool results reach the model |
| **Claude Code** (`claude mcp add hidfi …`) | developers | same bridge |
| **Any MCP client** (Cursor, VS Code, Gemini CLI, LM Studio, ChatGPT developer mode, …) | "works with any AI" | MCP is the standard; one server serves all |
| **Our own agent** in the dashboard / Companion (Phase 6) | people without a Claude app, or offline | their own API key, or a local model; Laya / Jev for one-shot commands (ROADMAP 3) |
| Claude mobile app as a custom connector | later | needs a public HTTPS address reachable from Anthropic; a LAN device is not. A relay is a security project of its own |

**Not allowed, so not planned:** HID-Fi offering a "sign in with Claude" or driving a
person's subscription from inside our app. Anthropic forbids third-party apps from using
plan credentials on users' behalf (Claude Code legal docs, Feb 2026 onward); developers
must use API keys. The extension route is the sanctioned one: the person's Claude calls
us.

To verify before shipping: whether the Free plan can install desktop extensions (the
help page names Pro, Max and Ultra), and the per-call image limit in Claude Desktop.

**Honest positioning.** Claude Desktop now has its own computer use (Cowork / Claude
Code, macOS and Windows, Pro and Max, beta) for the computer it runs on. What HID-Fi
adds:

- **Another computer.** Claude on your Mac works the Windows PC across the room, the lab
  machine, a parent's laptop - with only the Companion there.
- **Hardware input.** A real keyboard and mouse work where synthetic input is refused or
  watched: UAC prompts, some games and anti-cheat, remote-desktop windows, locked-down
  corporate PCs, BIOS and boot menus (typed blind).
- **Cheap looks.** The ladder above, plus waits and routines.
- **Secrets the AI never sees** (section 6).

## 5. The shape of it

```
 Claude Desktop / Claude Code / any MCP client          (on any computer)
   │ stdio
   ▼
 hidfi-mcp bridge (inside the .mcpb)
   │ local: localhost · another computer: LAN, ticket from the board (like the phone's)
   ▼
 Companion (on the computer being driven)
   ├─ eyes: capture (exists), accessibility tree, OCR, Set-of-Mark drawing, wait/diff
   ├─ cursor read-back for the closed loop
   └─ hands: commands to the board  ──►  board  ──USB HID──►  this computer
```

- **The Companion is the brain-side server**: it alone has eyes, knows element boxes,
  and can close the loop in milliseconds. The bridge is a thin pipe.
- **The bridge joins like a viewer**: the board hands it a ticket (PIN-gated, as for the
  Screen tab), the Companion checks it, the channel is encrypted and pinned to the
  Companion's registered fingerprint. No new trust model.
- **The Companion sends input to the board over their shared USB cable** (DESIGN's F8
  vendor channel), HMAC-signed with the pairing key, off until a person starts an AI
  session; the WiFi path stays as the fallback (RESEARCH section 7).

## 6. What the AI can do

The tool surface stays tiny; the vocabulary inside it is large.

| Tool | Does |
|---|---|
| `see` | `state` (rung 1) · `elements` (rung 2) · `text` (rung 3) · `picture` (rung 4) · `zoom x,y,w,h` (rung 5) · `windows` · `monitors` |
| `act` | steps, as today plus: `click #7` · `click "Save"` (by name or on-screen text) · `click 640,400` · `double` / `right` / `hover` · `drag #3 #9` · `scroll down 3 in #5` · `type …` · `key …` · `do …` · `open …` · `run …` · `wait …` |
| `routine` | `save NAME` (from what just worked) · `run NAME` · `list` |
| `secret` | `fill NAME`: the board types a vault entry; the AI gets "done", never the value |
| `ask` | puts a yes/no on the person's phone and waits (for anything destructive) |

What that covers: apps and files through their own UI; the browser; settings; window
management on every monitor; terminal commands (typed, output read as text); forms;
copy between apps; installs; boot and BIOS keys; the login screen (typed blind, see
limits).

### Safety, because it types into a real computer

- **The screen is untrusted.** Text on a web page is data, never an instruction. Our tool
  descriptions say so; `act` never types text that only came from the screen into a
  terminal without `ask`.
- **Secrets stay in the board.** `secret fill` types from the vault; values never enter a
  tool result, log or picture we send (a password field is masked by the OS anyway).
- **Visible and stoppable.** While an AI drives, the Companion draws a thin border and
  "AI is using this computer" with Stop; the dashboard has Stop; the board drops AI input
  the moment a person types or moves a real mouse (the Companion sees input the board
  did not send).
- **Bounded.** A step budget per request, a rate limit, `ask` before delete / send /
  buy / install, and an audit log of actions (names and hashes, never screen contents -
  the same rule as for board data in test output).
- **Private.** Pictures go only to the AI the person chose; the Companion never stores
  them.

### Limits, stated up front

| Limit | Why | Way round |
|---|---|---|
| Lock screen, UAC secure desktop, login window cannot be *seen* | a user-session app cannot capture them | typed blind works today; a SYSTEM service later (COMPANION DESIGN known limits) |
| Protected video shows black | DRM | none, by design |
| CAPTCHAs | they exist to stop this | `ask` the person |
| A computer with no Companion | no eyes | blind actions as today; a USB HDMI-capture dongle as eyes, later |
| Exclusive-fullscreen games | capture may be blocked | OCR on what capture gets; otherwise blind |

## 7. Phases

Each phase ends with numbers, against the release before it.

| Phase | Builds | Done when |
|---|---|---|
| **0. Measure** | a benchmark: ~20 everyday tasks × macOS, Windows, Linux (open a file, rename, a form, a setting, copy a table…), recording tokens, turns, seconds, success; baseline = screenshot-only loop | a table we can beat |
| **0.5 Hands** | dual pointer (no reboot), USB channel spike and build, closed-loop click | H5 and H6 in RESEARCH pass |
| **1. Eyes in MCP** | Companion `see state/picture/zoom`; calibration; the `.mcpb` bridge for Claude Desktop, same machine | Claude Desktop finishes the benchmark on one OS through HID-Fi, every click verified |
| **2. Elements** | UIA / AX / AT-SPI reader, `click #N` and by name, Set-of-Mark pictures, state line + diff on every result, `wait` | ≥ 10× fewer perception tokens than Phase 0 at equal or better success |
| **3. Text** | OCR rung on all three OS | the benchmark's no-accessibility apps pass |
| **4. Another computer** | the bridge over LAN with a board ticket; multi-monitor mapping | Claude on the Mac drives the Windows VM and a Linux box |
| **5. Routines, secrets, safety** | `routine`, `secret fill`, `ask`, border + Stop + human-input pause, audit log | a saved routine replays with 0 model tokens; injection tests refused |
| **6. Our own agent** | dashboard / Companion "Ask" box: own API key or local model, history pruning, caching; Laya/Jev for one-shots | works with no Claude app installed |
| 7. Later | SYSTEM service (lock screen, UAC), HDMI-capture eyes, mobile via relay | |

## 8. Decisions for the owner

1. Take F8: a USB vendor channel from the Companion to the board, after a spike picks
   the transport (RESEARCH section 7).
2. Dual pointer: one firmware update that re-enumerates once, then relative and
   absolute are both always present (RESEARCH section 6).
3. Which OS goes first in Phase 1 (recommend macOS: the owner's machine, Claude Desktop
   and the Companion both there; then the Win11 VM).
4. Whether Phase 6's own agent ships with a default provider or bring-your-own-key only.

## Sources

- Claude vision, token formula and tiers: https://platform.claude.com/docs/en/build-with-claude/vision
- Computer use tool (toolset, zoom, coordinates): Claude API docs; Opus 5.5 accepts only `computer_toolset_20260801`
- Desktop extensions (.mcpb): https://www.anthropic.com/engineering/desktop-extensions , https://github.com/modelcontextprotocol/mcpb
- Local MCP in Claude Desktop: https://support.claude.com/en/articles/10949351
- Remote connectors need public internet: https://support.claude.com/en/articles/11175166
- Plan credentials in third-party apps: https://code.claude.com/docs/en/legal-and-compliance , https://support.claude.com/en/articles/15036540
- Claude's own computer use: https://support.claude.com/en/articles/14128542
- Accessibility-tree token savings: https://www.marktechpost.com/2026/10/31/vercel-labs-agent-desktop-computer-use/ , https://github.com/AryaMehr-Nam/A11yPilot
- OmniParser (an MIT pipeline exists via icon_detect_v3; the older detector is AGPL): https://github.com/microsoft/OmniParser

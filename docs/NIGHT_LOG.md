# Night log

One entry per night shift (docs/AI_CONTROL_PLAN.md, "Night shifts"). Newest first.
Each says what was built, what was proven and how, what failed, what is next, and
what needs the owner.

## Standing permissions (owner, 2026-12-05)

- **Plan usage (owner, 2026-12-07 16:10):** up to **95% of the week** until 2026-12-08 (then back to 80%).
  Benchmarks run with `HIDFI_USAGE_STOP=0.95` until then.

Granted for night shifts, without asking: **flash the board**, **type on the Mac in
tests** (a test page or a terminal window the shift opens itself; the owner's own
windows are left alone), **use the Windows VM** (needs the SSD), **install dev tools**
(crates, Python packages, Homebrew formulas), and "take full ownership" of the work.

Still off: **pushing** to any remote, spending money, touching routers or the Mac's
network. Commits are local only.

## Day 2 · 2026-12-06 (owner around in the morning; input tests only while idle)

- **Resume fixed:** a recurring hourly resume job now restarts the queue after a usage-limit
  stop (night 1 stopped at the limit and the laptop idled all night).
- **Causal labelling online** (`causal.attribute_online`): no baseline needed; on night 1's
  recorded run, 100% precision and recall at <= 50 ms, also in the first 10% of the run.
- **Windows markers proven** in the Win11 VM over SSH: 11/11 on real PowerShell 5.1 and cmd.exe
  after two fixes found there (try/catch for terminating errors; deferred `%errorlevel%`).
- **R5 boot phases** (VM, board's native USB passed through): a reset reads as two enumerations
  ~8 s apart (UEFI, then Windows). The VM's UEFI chose *report* protocol, refuting
  "boot protocol = firmware" on that firmware. **Flashed 09F7C8** with three passive status fields
  (`usb_protocol`, `usb_idle_rate`, `usb_proto_log`); static + unit tiers green (664 + 181).
  QEMU crashed when the board restarted under passthrough; the VM came back clean.
- **R4 keyboard path:** catalogue shortcut via the board 20/20 at 264 ms; Help-search by name
  2/9 at ~4.5 s. `see menu` now gives each command's board combo; new `key` tool.
- **A real AI used it:** `claude -p --model sonnet` with `tools/agent/mcp.example.json`, only the
  hidfi-agent tools allowed: 4 questions about the Mac answered correctly in 5 turns, 13.8 s,
  804 output tokens; `sh` typed by the board, read back exactly.
- **Learned:** the board's own typing resets macOS's HID idle time, so "owner idle" must subtract
  the agent's own input. NSWorkspace front app is stale off the main run loop (fixed night 1).

- **Owner presence** that ignores the board's own input (broker `owner_idle`); input tools wait
  while a person used the keyboard or mouse in the last 2 s.
- **Lessons from surprises (idea 10) work live:** run 1 9 turns / 32.7 s, then 4 turns / 13.4 s
  with the lessons (details in the research doc, R10). `sh` past its timeout now stops the
  command with Ctrl+C and says so; missing commands are recorded without asking the model.

- **Dual pointer, no reboot (D-19), flashed and proven on 09F7C8:** `hid_fi/pointer.h/.cpp`
  carries a relative mouse and an absolute pointer in one device. Absolute 16384 -> the exact
  screen centre, 0/32767 -> corners; relative before and after; `pointer_mode` instant (uptime
  kept counting); press + pointer switch, press + mode switch, double click: button up after
  each. A build trap found on the way: slicing source by a function name hit its forward
  declaration first, and an empty slice inserted code at line 1, which broke the Arduino
  prototype generator with misleading errors. Still to prove: Linux, Windows monitors, UEFI.

- **Closed-loop click** (`tools/agent/aim.py`, MCP `click`): 25 random targets, max error
  0.03 pt; `click #1` 287 ms. Dashboard: the pointer switch asks nothing and restarts nothing
  (BDD scenario revised with D-19).

- **Benchmark vs a screenshot agent** (R8 first slice, research doc): after the fix below, 29 vs 40
  turns, 69 vs 94 s, $0.44 vs $0.62 over 8 runs each, all successful. Round 1 found a perception
  gap - floating panels were invisible to `see windows` - which sent one run into a 57-turn
  spiral; every input now reports what it changed (`effects.py`). That run's `osascript` raised
  "iTerm wants to control System Events": answered **Don't Allow** (never grant on the owner's behalf).

- **Lean-host benchmark** (the host's 31K system prompt replaced by one line): 12/12 each;
  HID-Fi 30 turns, 177K input, $0.063 vs screenshot 43 turns, 312K, $0.260 (-43% tokens,
  -76% cost). A contaminated round (old answers left on screen) was found and discarded.

- **Harder tasks** (file job, count): HID-Fi 4/4, 47.6K tokens; screenshot agent 3/4, 511K tokens
  (10.7x), one failure after 21 turns / 188 s.

- **Rung 3, on-screen text** (`ocr.py`, Apple Vision): a System Settings window as 51 lines,
  ~168 tokens (11.6x less than its screenshot); `click text=` whole lines 3/3, words 5/6.
- **`wait`**: window / gone / text / file conditions checked on the computer, the model told once.
- Two dialogs met on the way, both from my own setup or the agent's actions, both answered safely:
  a TextEdit "changed by another application" sheet on my scratch file (Revert; setup now uses a
  fresh file each run) and the System Events permission prompt (Don't Allow).

- **Companion port started** (`companion/crates/hidfi-eyes`): the shell markers and online causal
  labelling (pure, same tests), and macOS eyes in Rust through raw accessibility FFI (no new
  crates): live front app, windows, controls, terminal text. Workspace builds; clippy clean.
- Full no-board suite green after everything (static, unit 679, ui 985, build).
- A results-at-a-glance table now opens `docs/AI_CONTROL_RESEARCH.md`.

**Needs the owner:** the root password for real USB drivers in the Windows VM (dual pointer on
Windows); a real PC's BIOS for the boot-protocol question; whether to install a browser extension
for web pages (it changes the owner's browser); pushing the `ai-control` branch.

- **Native agent server** `hidfi-agent-mcp` (Rust, in hidfi-eyes): see / sh / key, the same
  guard and markers; a real AI (Sonnet) used it: 2 turns, 3,041 input tokens, 7.8 s, correct
  (11 cores, Apple M3 Pro - checked against sysctl).

- **Resume run (10:00):** presence false alarm investigated - the thread was alive (a simulated
  person dropped owner_idle 36.4 s -> 1.0 s); the rule is now a tested pure function and
  `tools/agent/presence_check.py` proves the number can fall. Rust server gained click, wait,
  lessons, the change report on key, the Ctrl+C time limit. A real-AI run before the Ctrl+C fix
  took 31 turns / 475 s (it had to improvise its own timeout) - the fix is proven by direct test
  (stopped after 3 s, exit 130, terminal free); the AI rerun waits for the plan's session limit
  (reset 12:20).

- **Shift closed 17:50:** both boards and the SSD unplugged, the Mac used minutes before - the owner
  is back. Hourly resume job and caffeinate stopped (they would only wake with no hardware).
  Branch ai-control, nothing pushed; working tree clean.

## Shift 3 · 2026-12-06 evening (owner back from travel, "full on")

- **R11: a local model drives the Mac through HID-Fi** (offline, zero cloud tokens): ministral-3:3b
  3/6 at 0.8-7 s a task, qwen3:4b 3-4/6 (slow, thinks aloud), vs Sonnet 6/6. Found and fixed for all
  models: key symbols (⌘⇧) silently pressed nothing (the board ignores unknown names and says ok);
  `see menu` with no words; explicit labels in `see front`. Memory guard held (loads only with
  >= 5 GB free; the resident model counts once).

- **`press` names unknown keys** (`unknown: [...]`, still ok), flashed and live-checked on 09F7C8; the
  agent's `key` refuses on them. Rust agent: no socket clone (static rule), rustfmt.
- **Local-first router:** 15/18 routed vs 9/18 local alone, with 47% fewer cloud tokens than all-cloud
  (offline evaluation; details R11 follow-up). An end-to-end routed run hung the CLI after finishing
  its work - open.
- The project's Stop hook ran the ui tier while the Mac was loaded: 5 gesture/timing failures, all
  6 cases pass alone (load flakes, not regressions). Memory guard refused a model load at 4.3 GB free
  while that ran - as designed.

- **Rust agent rerun** (Sonnet, the missing-`timeout`/`python` task): 3 turns, 12-15 s, correct sum,
  in all 3 runs - against 31 turns / 475 s before the Ctrl+C time limit. No lesson was saved: the
  model was never surprised, so this measured the fix, not learning. The reported exit code (124)
  was not checked against a transcript.

- **Routed runs end to end:** the 10-minute hang was the benchmark harness (`capture_output` waited
  on pipes a left-behind MCP server held open); fixed with an output file and a process group.
  12 routed runs: 10/12 correct, 6 escalations all successful, ~40% fewer cloud tokens.

- **On-screen text in Rust** (`hidfi-eyes::ocr`, Apple Vision through objc2 messaging, no new crate):
  `see text`, `click text=`, `wait text:` in the native server; live in a TextEdit document. The
  Rust server now has every tool the Python prototype was measured with.

- **Claude Desktop extension:** `companion/package/mcpb/build.sh` -> `companion/target/hidfi-agent.mcpb`
  (332 KB; the official `mcpb validate` passes; the bundled binary answers from inside the bundle).
  To try it: start the broker (`python3 tools/agent/broker.py /dev/cu.usbmodem5AF61071891 &`),
  open iTerm2 with one window, double-click the .mcpb. macOS will ask for Accessibility and Screen
  Recording for Claude Desktop (its child process reads the screen). Not installed by me: it changes
  the owner's Claude Desktop.

- **R1 on Windows** (VM, UI Automation in the desktop session): Notepad, File Explorer, Calculator -
  33-46 nodes, **100% labelled**, 95-204 ms, ~80-160 tokens as a compact list (macOS Preview 15%).

- **Windows VM with real drivers** (QEMU as root, the owner's password used only inside the command,
  never stored; the temporary wrapper deleted): Windows 11 lists the dual pointer as **two working
  HID-compliant mice**; the board saw the VM's UEFI select **boot protocol** (R5 revisited - the earlier
  refutation was a no-root artefact). No input report reached the guest (keys neither), while its LED
  reports reached the board: a QEMU-on-macOS passthrough limit; the dual pointer on Windows needs a real PC.
- **Slip, owned:** after a board restart (COM open) it re-attached to the Mac, and moves and one click
  meant for the VM went to the Mac (the click landed in this session's Terminal text area: harmless).
  Rule now: broker first, then boot the VM with the board attached; prove the host before any input.

- **D-20 / F8, the agent link, built and proven** on 09F7C8 (off by default; switched on here for the
  test): signed commands from this Mac's Companion pairing over the keyboard's own USB; opening it
  never restarts the board; forged proof, replay, vault and PIN commands all refused; real typing
  with events over it. The broker now runs on it (`--link DCB4D909F7C8`) - no COM cable needed.
  Static 190 + unit 694 green.

- **The native server drives the board straight down the agent link** (`HIDFI_LINK=MAC`): Rust signer
  cross-checked against the board's proof and the prototype's; presence computed in-process; live
  with no broker and no COM cable. The Claude Desktop extension (v0.2.0, validated) now asks for the
  board's MAC and uses the link - to try: switch the link on (`{"cmd":"agent_link","on":true}` over
  USB or the dashboard with the PIN), build with `companion/package/mcpb/build.sh`, double-click.

- **Windows eyes in Rust** (`hidfi-eyes::win`): front window, cursor, controls, terminal text through
  UIA; cross-built (aarch64) and run in the VM: Notepad 20/20 labelled in 100 ms, a console's text
  (2,132 chars) in 5 ms.

- **Keystrokes leaked into the owner's Chrome** (note-task rerun): a pasted command was delivered by
  one keystroke to whatever was in front a moment after the focus check, and became a Google search
  (the zsh hooks text: harmless, the tab was left for the owner). Fixed: commands are always typed,
  never pasted (typing is watched every 15 ms and stopped on any change); the terminal must stay in
  front for 300 ms before typing starts; the hooks are proved with `echo hfready` or the session falls
  back to wrapped mode; the front app is named from the live window list; the broker opens a new link
  session on `no_session`. Guard: `test_commands_are_typed_never_pasted`.

- **The Mac panicked at 21:11** (watchdog timeout; "compressor 100% of segments limit (BAD), 16
  swapfiles, LOW swap space"). Memory and swap were full, and swap could not grow: the data volume is
  95% full (24 GB free). The log for those minutes was lost, so the exact process is unknown; my runs
  (each benchmark run starts `claude -p`, an MCP server and apps) were the active load, so I count it as
  mine. Guard: `tools/agent/headroom.py` refuses heavy work with < 3 GB memory available, > 4 GB swap
  in use, < 20 GB disk free, or leftover agent servers from earlier runs; `bench.py` asks before every
  run, `local_agent.py` before every task (`tests/unit/test_agent_headroom.py`). The external SSD
  (ExFAT, no journal) could not be verified: NeatDownloadManager holds it open - for the owner.

- **Note task re-run** (lean, one round, after the fixes): HID-Fi failed again but in 18 turns and 127K
  input tokens (was 127 turns); no keystroke reached another app (front-app monitor: iTerm, TextEdit,
  iTerm). It lost its turns hunting for its own saved file with `find ~ -maxdepth 4`, which raised macOS
  privacy prompts one after another (Apple Music, Photos, Documents) - each takes the focus, so the focus
  guard refused to type and the screen-agent run was stopped by the new dialog check before it started.
  I answered Don't Allow to the first two and stopped the search; the Documents one was closed by someone
  else, answer unknown. My own `find ~` (disk hunt) had raised one an hour earlier too.
  Fixed: `sh` refuses commands that walk the whole home folder (or ~/Library) before typing anything and
  points to `mdfind -name` (Spotlight, no prompts); after every command it reports any system dialog
  and tells the AI to stop and tell the user; bench.py stops when a dialog holds the focus.
  Guards: `test_a_walk_through_the_home_folder_is_refused_before_typing`,
  `test_a_system_dialog_after_a_command_tells_the_ai_to_stop`, the home-walk tables. The note task
  is re-run again when the owner is away (owner_idle >= 120 s).

- **Rust server**: the same `home_walk` refusal (shell.rs, same table as the Python tests) and the
  system-dialog report after every `sh` (from `mac::snapshot().dialogs`).

- **Note task, after the home-walk refusal** (one round, lean): both pass. HID-Fi 21 turns, 160K input
  tokens, $0.096, 63 s; screenshot 17 turns, 207K, $0.143, 42 s. No dialog, no key outside the agents'
  own windows, nothing left behind. Research doc R8 has the table.

- **Three more note rounds**: both 3/3 again. Over four rounds HID-Fi 137 turns, 1.55M tokens, $0.65;
  screenshot 103 turns, 1.74M, $0.83 - about level on GUI work, with one 54-turn HID-Fi outlier that
  cannot be explained without the run's tool calls. No dialog; the screenshot agent opened a Finder
  window on its own (in task).

- **bench.py keeps each run's tool calls** (name + shortened arguments, never results) in the scratch
  folder, `trace_<task>_<agent>_<n>.jsonl` (`tests/unit/test_bench_trace.py`).

- **Traced note rounds** (2): round 1 both ok (HID-Fi 23 turns / 199K / $0.080; screenshot 27 / 431K /
  $0.206). The trace shows where HID-Fi's turns go: making the document took 8 calls, **the Save
  dialog 13** (typing the name, then clicking through elements to reach the home folder). Round 2: the
  HID-Fi agent started a second TextEdit (`open -a TextEdit -n`), its `sh` calls then stopped
  working (cause unknown - the trace had no results), and it wandered to Spotlight, which opened
  System Settings > Displays. I stopped that run at once (no setting was changed that I can see; the
  Displays window is left open as found). Screenshot round 2 ok (29 / 537K / $0.243).
  Fixed: the trace now keeps each result's first line when it is a status the tool writes itself
  (`exit 0`, `refused`, `FocusLost: ...`), never output; bench.py quits copies of TextEdit that a
  run started and left without a window (two were found; quit, nothing open in them).

- **Why `sh` stalled: a hole in the focus guard.** Reproduced: the board typed, macOS counted the keys
  (key-idle went from 19.8 s to 0.3 s), but nothing reached the terminal. The active app was a TextEdit
  with **no window**; the guard asked "who owns the top window?" (the window server), which was still
  the terminal, so it let the board type - every key went to the windowless TextEdit and was lost.
  Here the keys were harmless; in principle the same hole sends them to an app nobody can see.
  Fixed in both servers: the front app is the app the keys go to, from LaunchServices'
  GetFrontProcess (live from any thread, 2 us; lsappinfo takes 2.9 ms), the window list only as a
  fallback; the Rust guard's window number is now the active app's own top window, None when it has
  none. Guards: `test_front_app_is_the_app_the_keys_go_to_not_the_top_window`,
  `test_front_pid_matches_what_launchservices_says_is_active` (Python), and
  `the_active_app_matches_launchservices` (Rust), each checked against `lsappinfo front`.

  **Proved live**: a TextEdit copy with its windows closed made the active app; the guard said "not in
  front", brought the terminal forward, and the typed command ran (it wrote its file) - the same
  command was lost before the fix.

- **Save-dialog lesson, verified before teaching**: on this Mac, typing `~/name` into a Save dialog's
  name field opens a go-to-folder sheet; Enter accepts the folder, a second Enter saves (probed with a
  TextEdit copy of my own; file checked on disk, then removed). Lesson A/B (`bench.py --agents=hidfi
  --lessons=FILE`, a separate store, never the person's): run 1 used the lesson exactly (Save in 5
  calls, was 13) but then spent 25 more calls re-checking a save that had worked: 42 turns, 457K - worse
  overall, n=1. Stopped when the owner came back. The trace showed a false refusal: `find ~ -maxdepth 1`
  lists the top level like `ls ~`; -maxdepth 0/1 is now allowed (both servers, tests both ways).

- **Lesson A/B, 3 pairs** (alternating, the lesson file reset each run, each started only with the owner
  idle >= 120 s): with the lesson 24 / 53 / 14 turns (1.05M input tokens, $0.40); without 31 / 28 / 56
  (1.27M, $0.52). All 6 ok. The lesson helps a little (median 24 vs 31 turns) but the 50+-turn runs, in
  both arms, decide the total - those are the lever, not one more lesson.
- **What the long runs did - and the gate that came of it.** Trace 6: `osascript ... TextEdit to
  close every document`, `... to quit`, a System Events script, `kill` of two pids. Trace 9: its save
  went to iCloud Drive, then `rm` and `mv` in the owner's `Library/Mobile Documents/...`. Each reached
  only the agent's own things (its own TextEdit copies, its own note) - by luck; the owner's TextEdit
  (745) is untouched. New rule in both servers (`shell.undo_guard`, `shell::undo_guard`): **the agent
  removes, moves or stops only what appeared after its session began** - rm/mv by each file's birth
  time (a folder only when everything in it is new; patterns and variables refused, mv onto an older
  file refused), kill by the process's start time; `killall`/`pkill`, `osascript` that quits, closes,
  deletes or drives System Events, and `sudo` are refused outright, each with the safe way to do it.
  Checked before anything is typed. Guards: `tests/unit/test_agent_undo_guard.py` (incl. real birth
  times), `test_a_destructive_command_on_the_persons_things_is_refused_before_typing`, Rust
  `the_agent_undoes_only_what_it_made`, `real_files_by_their_birth_time`.

- **Where the calls go** (nine traced HID-Fi note runs, 287 calls): getting a blank document 107
  (37%), the Save dialog 104 (36%), re-checking a save that had worked 54 (19%), writing the line 22.
  The first is TextEdit's iCloud **Open panel** at launch: Escape there (13 times) leaves no window.
  Now `see front` / `see windows` name it - found by the window's identifier `open-panel`, any
  language - with the way out: `(an Open panel: the "New Document" button or GUI+N makes a blank
  document; Escape or Cancel leaves the app with no window)`. Both servers, same words
  (`tests/unit/test_agent_open_panel.py`); live check on a real panel.
- **Restored documents**: killed TextEdit copies leave unsaved documents that TextEdit restores at the
  next launch (one held the bench line; discarded with Delete, re-checked until a launch restored
  nothing). The bench only quits copies with no window, so it cannot cause this; my own kills did.

- **A whole-disk search reached the external SSD**: during the hint runs the agent typed
  `find / -maxdepth 4 -name "hidfi-bench-note*"`, which raised "iTerm would like to access files on a
  removable volume"; I stopped the search and answered Don't Allow. The walk guard now covers `/`,
  `/Users`, `/Volumes` and `/System/Volumes/Data` as well as the home folder (top-level listings still
  allowed), both servers, tests both ways.

- **Hint runs: not a result.** Three runs with the Open-panel hint took 85 / 55 / 83 turns, but three
  stray TextEdit copies were still running, two holding bench documents: the bench cleanup asked
  NSWorkspace's app list for "TextEdit", which is cached in a process with no run loop and sees one
  copy, so `open -n` copies with windows piled up through the night and each run started on a messier
  Mac. Cleaned (documents discarded, copies quit, `mdfind` finds no bench file). The bench now finds
  every copy with `pgrep`, closes bench documents with Don't Save, then quits the copies the run started
  (`test_bench_cleanup_sees_every_textedit_copy`). The earlier A/B runs were exposed to the same drift,
  so their spread is partly the environment's.

- **The same cache in the agent itself.** `mac_ax.app_named` (the terminal, the system-dialog check)
  and the name lookups in `effects`/`eyes` asked NSWorkspace's runningApplications, which never shows an
  app started after the process - proved: a TextEdit started 3 s later was missing. A long-running
  agent server could therefore miss a permission dialog that appears later. Now: the live process
  list, then the (live) lookup by pid. Guard: `test_no_tool_asks_the_cached_app_list`. The Rust server
  reads names from the live window list and never had this.

- **Clean hint A/B (3 pairs, environment checked after every run - only the owner's TextEdit left):**
  hint 50 / 15 / 62 turns (1.40M tokens, $0.51), no hint 37 / 43 / 51 (1.34M, $0.51). **No measurable
  effect** - and in a clean Mac the launch is no longer the cost (about 4 calls a run; the 37% earlier
  was the piled-up copies). Kept: it is true and costs nothing, but it is not a win.
- **Why the saves failed: the keys outran the dialog.** Replayed the agent's exact calls through its own
  tools and it failed the same way. A Save panel opens its path field the moment it sees `~`; the board
  types faster than the panel moves the focus, so `/` vanished, `h` went to the name field and the rest
  to the path field; with the path right (typed in pieces) the panel needed a varying number of Enters,
  and once resolved `~/` to the read-only system volume. So my "verified" lesson was wrong: I had tried it
  once, at a person's speed. **Fixes:** (1) `type` now watches the focused element and stops the board the
  moment it changes, then says exactly what was typed and what was not ("stopped: the focus moved to
  textfield "PathTextField" after 4 of 22 characters (typed: '~/hi'; not typed: 'dfi-bench-note.txt')") -
  proved live; a stopped typing sends no type_done, so the wait is now in 0.2 s slices (it hung 60 s).
  (2) The agent's own process can never become the front app (activation policy Prohibited): a test
  script's Python took the front mid-type and swallowed 18 characters. (3) The reliable way, proved
  end to end: GUI+S, **GUI+SHIFT+H** (home folder), GUI+A, the name, ENTER - saved, content exact. The
  benchmark lesson is now that.
  Lesson for me: a lesson is checked several times, at the agent's speed, through the agent's tools.

- **The corrected lesson, A/B (3 pairs, clean every run):** with 18 / 19 / 21 turns (445K tokens, $0.19,
  211 s); without 52 / 26 / 24 (1.07M, $0.45, 609 s): -43% turns, -58% tokens, -57% cost, -65% time, and
  the spread collapses. All ok. Research doc R8 has the table.
- **Rust server gains `type`** (it had none): stops the board when the focused element or the front app
  changes, same report words as the Python server (`a_moved_focus_is_reported_with_what_went_where`).

  Live: through the built binary on a TextEdit copy, the Save panel stopped it after `~/h` with the
  same report; cleaned up.

- **Rust server gains `see menu` (search, q = words) and `menu` (by path)**: the item's key combo through
  the board when it has one, else pressed through accessibility. Live on a TextEdit copy: search found
  "Format > Make Plain Text [key SHIFT+GUI+T]", ran it by its combo; "Check Spelling While Typing" (no
  combo) pressed through accessibility and back. Both servers now list the app's own menus from the
  menu bar (the Apple menu's items came first before). Tests: `menu_shortcuts_become_board_combos_and_
  search_finds_commands`, `test_the_menu_list_is_the_menu_bar_not_the_apple_menu`.

- **The Windows VM asks for room**: with 6.1 GB free, the VM's default 6 GB would have recreated the
  panic. `vm.sh` now starts QEMU only when free memory holds the VM's RAM plus 3 GB (checked: refuses
  6144 MB with 6222 MB free, allows 1024 MB). So the Windows native server waits for a night with more
  free memory (or the owner's word to close apps).

- **The agent quit the owner's TextEdit - with GUI+Q, after the shell gate refused osascript "quit".**
  (Multi-app task, run 1.) The owner's TextEdit (pid 745, running since login) had no window and no
  document open, so nothing was lost; it is not relaunched - that is the owner's call. The rule now
  covers keys and menus too, in both servers (`shell.quit_guard`, `shell::quit_guard`): GUI+Q, Force
  Quit (ALT+GUI+ESC) and any "Quit ..." / "Force Quit" menu item only for an app whose process started
  after the agent's session began; locking, logging out, restarting and shutting down (keys or menu) are
  never the agent's. Checked before anything is pressed. Tests: `test_quitting_an_app_that_was_already_
  running_is_refused`, `test_gui_q_on_an_app_from_before_the_session_is_refused_before_pressing`, Rust
  `quitting_only_what_this_session_started`.

- **Multi-app task** (count .swift files in the shell, save the number from TextEdit as plain text in the
  home folder; checked on disk), round 1: HID-Fi without lessons ok, 43 turns, 478K tokens, $0.22;
  HID-Fi with the Save lesson did the whole task in 16 calls, then the host CLI sat with no further model
  turn until the 10-minute limit (ok, no token figures); screenshot agent ok, 38 turns, 1.01M tokens,
  $0.44. One round: HID-Fi at half the screenshot agent's tokens and cost on a two-app task.
- **Stopped for the owner's plan.** A probe showed the plan at 86% of its five-hour window and 77% of the
  week - the benchmarks spend the owner's own plan. I stopped the loop after the screenshot run. Guard:
  each run's own `rate_limit_event` is read (5-hour and 7-day utilization, kept in the result) and the
  benchmark stops by itself at 80% (`test_the_benchmark_stops_before_the_persons_plan_runs_out`).
- My own 00:44 test launched TextEdit's binary directly from Python; macOS killed it (Launch Constraint
  Violation) and Problem Reporter showed two crash reports later. Apps are launched with `open`, only.

- **Night paused at 01:45** to protect the owner's plan: the week is at 77% (resets Tue 08 Dec 23:30), and
  every hourly resume and agent run spends it. The hourly resume job is removed; nothing runs until the
  owner says. Board broker and caffeinate are still up; all work is committed locally (none pushed).

## Day 3 · 2026-12-07 (owner: "proceed... are we seeing progress?")

- **Housekeeping the owner asked for:** NeatDownloadManager removed (app, login item, preferences and 19
  support folders + its database, to the Trash; no browser helper files on disk); the external SSD then
  verified OK; 5 GB of caches deleted (Adobe media cache and old Acrobat update downloads, VS Code update
  staging, Homebrew/pip/CocoaPods/SwiftPM/node-gyp/TypeScript/Electron) - disk 26 -> 31 GB free. Kept:
  Playwright, Arduino, open apps' caches, Creative Cloud Libraries, Motion Graphics Templates.
- **R12, a result only HID-Fi can produce** (research doc R12; no model, no plan usage): typing through a
  real keyboard into TextEdit's Save panel, blind fast arrived exact 0/15; blind pacing (HIDAgent-style)
  15/15 but slow; watching the focus 4/15; **reading the field back from the OS and retyping 15/15, 1.8-6x
  faster than pacing.** Prior art checked: HIDAgent and others do HID agents from pixels, none measures or
  corrects where keys land. Now in the product `type` (Python): checked and repaired, proved live end to
  end. Tests: `test_a_field_that_lost_characters_is_retyped_until_it_holds_the_text`,
  `test_a_document_is_never_select_all_retyped`, `test_what_a_field_should_hold_after_typing`.

- **R12b: scored on the saved file, the fast repair is not enough.** The repaired field showed the right
  text but the panel saved to the wrong folder 8/10 (slow repair 5/10): it acts on each key as it arrives.
  Typed slowly from the first key 10/10; the home-key route 10/10 in 1.87 s. Product: a field that moves
  our text mid-typing is remembered and typed one key at a time from then on; the first time, the AI is told
  to check the result. Measured through the product's own `type`: 9/10, the miss being the first encounter
  (reported). Rust server: verify+repair is in (`what_a_field_should_hold_after_typing`), live repaired
  the value; the reactive-field memory is not yet.

- **Rust server: reactive-field memory**, the same store and keys as the Python server (a field learned by
  either is typed slowly by both). Live through the binary: attempt 1 caught and remembered, attempt 2
  typed slowly and the file saved exact (`reactive_fields_are_remembered_in_the_shared_store`).

- **R12c, how common:** Finder's Go to Folder and a terminal line were exact at full speed 15/15; pacing
  cost 4.8 s and 11.5 s against 0.6 s and 1.4 s. One field in five (the Save panel's path) loses keys at
  speed - which is why "fast, read back, learn the reactive fields" beats both blind speed and blind
  pacing. Research doc R12c.

- **docs/FINDING_R12.md**: R12 written up as a finding - claim, prior art, numbers, trace, kill test, limits.

- **Paused at 16:05** (2026-12-07): the owner's plan is at 83% of the week (resets Tue 08 Dec 23:30), past
  the 80% line; the hourly resume job is cancelled. Everything committed locally, none pushed.

- **R12d: probe one key, remember per field.** No first-encounter miss: the product's `type` with fresh
  stores was 10/10 on the saved file and 10/10 in the document, Finder, terminal and Spotlight; the probe
  costs about 0.4 s once per field. (A 0/10 in the document was my experiment's fault - a sheet left by the
  Save trials took the keys; reset fixed, re-run 10/10.) Python server; tests: `test_an_unknown_field_is_
  probed_with_one_key_first`, `test_a_calm_field_is_probed_once_then_typed_fast`, `test_an_inline_
  completion_is_calm_not_a_reaction`.

- **Rust server: probe-first**, same stores and verdict rule. Live through the binary with fresh stores: three
  Save-panel saves, 3/3 exact, the first included (`a_probe_tells_a_reacting_field_from_a_calm_one`).

- **AI runs with the new typing (note task, no lesson, fresh field stores): 21 / 19 / 45 turns, $0.37 - but
  not a measure of R12.** None of the three typed a `~` path (no reactive field was learned); they typed
  only the name, and the Save panel now remembers the home folder from my experiments, so the task was
  easier than in the earlier no-lesson runs (52 / 26 / 24). Confounded; recorded as such. A fair AI-level
  test needs the panel's remembered folder reset to its default before each run.

- **Side effect for the owner:** my R12 trials saved through TextEdit's panel into the home folder, so
  TextEdit's Save dialog now opens there instead of iCloud's TextEdit folder (one save into iCloud by the
  owner sets it back). The remembered folder lives in TextEdit's sandboxed preferences; reading them from
  Terminal is what raises the "data from other apps" prompt, so it is not reset from here.

- **Paused at 20:10 (2026-12-07), queue blocked or deferred:** the router in the Rust server needs the
  local-model loop with it, and a local model is the load that panicked this 18 GB Mac (6 GB free now) -
  deferred until the owner frees memory or says so; R12 on Windows and the native Windows server need a
  working Windows PC; more AI-level runs are noise unless a task's natural route goes through a reactive
  field. The hourly job is cancelled so it does not spend the plan on filler (87% of the week).
- **R12e, AI-level A/B (save into a named folder, new typing vs the commit before R12, 3 pairs):** new
  19 / 65 / 78 turns, old 88 / 20 / 63 - no difference beyond the spread; all ok. The agents used Go to
  Folder (a calm field) and never typed into the reactive name field, so R12 was not exercised. Null
  result, recorded (research doc R12e). Plan usage after: 87% of the week.

- **Ollama's models moved to the SSD** (owner's word): 5.3 GB copied and verified (21 files; the 3
  metadata files are named by another hash and identical to the originals), `~/.ollama/models` is now a link
  to `/Volumes/Extreme SSD/ollama-models`, the internal copy kept as `models.internal-backup` until Ollama is
  proved. Ollama then asked "would like to access files on a removable volume"; the owner allowed it. Proved:
  all three models listed from the SSD, gemma3:270m loaded in 0.8 s and answered; the internal copy deleted -
  the Mac's disk 31 -> 37 GB free.
- **Windows assistant, first slice** (docs/WINDOWS_ASSISTANT.md): `hidfi-assistant.exe` (Rust, cross-built
  x64, 500 KB, no runtime DLL) runs a self-test - board on USB, paired, agent link, screen as text, keys land
  and read back - shows each step in plain words and posts it to the Mac; `tools/agent/windows_setup.py`
  serves the download with this Mac's address and a one-time token appended, and prints the reports. Proved
  on the Mac: the page, the download carries the setup, a report with the token is kept, one without is
  refused (`tests/unit/test_windows_setup.py`, the assistant's own tests; Windows clippy clean). Not yet run on
  Windows: the VM needs more free memory, and its keys step needs the real PC.
- **Two guard bugs found by the big experiment's first run:** `kill -9 <pids> 2>&1` was refused because the
  redirection was read as a target; CMD+ALT+ESCAPE (normalised GUI+ALT+ESC) slipped past a list written
  ALT+GUI+ESC and opened Force Quit, which I closed with its own close button. Fixed in both servers:
  redirections are skipped, combos compare as sets (`test_redirections_are_not_targets`,
  `test_a_combo_is_refused_in_any_modifier_order`, Rust tests extended). The experiment's new arm picks the
  fixes up from run 2 (they touch no typing).
- **Big R12 experiment done (R12f):** pathsave, 10 alternating pairs, new typing vs the commit before R12.
  New 8/9 (one excluded: the broker's 12-hour limit hit mid-run), median 25.5 turns, $0.10; old 10/10, median
  43.5 turns, $0.18. Turns: p = 0.045 (Mann-Whitney); cost: p = 0.12, not significant. Every new run learned the
  panel's name field as reactive. Modest, borderline-significant AI-level effect. Plan usage after: 92%.
  Lesson: the broker now starts with 24 hours; a long run must not outlast its broker.

- **Windows PC set up (2026-12-08, about 5 minutes of the owner's time, nothing pasted or described).**
  v1 self-test: 4/5 - the keys check read Windows Terminal through UI Automation and saw nothing. v2 reads what
  arrived on its own input instead (exactly what the keys produced), tells "nothing / letters right, symbols
  wrong / exact", reports which computer the board thinks it is on, and stays open taking a short list of safe
  commands from the Mac (status, keys, set_os). Second run: **5/5 - board on USB, paired (09F7C8), agent link,
  screen as text, keys land and read back exactly; board thinks this is windows (auto).** The line back proved:
  the Mac asked for status, the PC answered in about 2 s. Tests: `what_arrived_is_told_in_words`,
  `test_commands_are_handed_out_once_and_only_the_safe_three`. To add before the remote keys check is used: type
  only while the assistant's own window is in front.

- **D-21: the agent link switched on from the dashboard** (owner: "do the proper fix"). Settings > "AI agent
  link": explains itself, sends `agent_link`, PIN-gated over WiFi like sharing the home internet (USB
  unchanged). Firmware, dashboard, the simulated board, COMMANDS.md, DECISIONS.md D-21, three scenarios.
- **The Mac's board (B81F3FDA1A2C) ran firmware from before D-20** - no agent link at all, which is why its
  serial port never appeared. Flashed over COM (four partitions, each hash verified; settings untouched), agent
  link switched on over USB, survives the restart. Through the hub and on the Mac's own ports only one of the
  board's two USB sides enumerated at a time - **whichever is plugged in first** (the owner's observation,
  consistent across four re-plugs; the board itself reported `usb_mounted: false` while COM was up). With the
  USB side first: the agent link's port appeared and the signed session works (usb_mounted, host mac). Why only
  one side enumerates is open - possibly power or the board's own two-port handling; worth a look alongside the
  one-port custom PCB.
- **Lesson for me:** I told the owner twice the COM cable "was not plugged in"; it was. Say what the Mac sees,
  never what the person did; ask the board itself (its status) before guessing about cables.

## Day 4 · 2026-12-09 (plan reset)

- **New board flashed (owner's request):** ESP32-S3 (QFN56) rev 0.2, 16 MB flash, 8 MB embedded PSRAM, MAC
  68:EE:8F:4C:39:EC = HID-Fi 4C39EC. Four partitions written, each hash verified; agent link switched on over USB.
  Its WiFi password was shown to the owner once and the flash log holding it deleted. Pairing (dashboard > Screen
  > Pair > the Companion's code) is the owner's step.
- **D-22, the Companion's false "Recovery mode":** with the agent link on, both boards showed "Recovery mode ...
  This board is not in recovery mode" in Companion v4.5.1 - it takes any board's own USB serial for the recovery
  link, and since D-20 that serial is also the agent link. Fixed on this branch: a link that answers "not in
  recovery" gets no recovery panel (test revised with D-22). The owner's installed v4.5.1 keeps showing it until
  a Companion build from this branch is installed; harmless meanwhile (nothing is done to such a board). The factory-reset
  path was checked: it takes "erase down the recovery link" only when the board has answered the recovery
  handshake (`info`), so the agent link cannot send it that way - nothing to change.

- **R12g: the AI-level effect is significant.** 10 more pathsave pairs (all 20 ok), pooled with R12f: new
  typing median 22.5 turns vs 46 (p = 0.0005), $0.088 vs $0.196 (p = 0.002), 198K vs 470K tokens (p = 0.001);
  round 2 paired: 8 of 10 pairs fewer turns (Wilcoxon p = 0.02). Plan usage after: week 6%, 5-hour 52%.

- **R12h: every app's Save dialog.** The same test in Script Editor's Save panel (the system NSSavePanel): blind
  fast 6/15, paced 15/15 in 2.94 s, verify+repair 15/15 in 1.60 s. The reactive field is the system panel's, so
  the finding covers every Mac app that saves a file.

- **R12i: Open dialogs too.** GUI+O, a typed path: blind fast 2/15, paced 15/15 (2.58 s), verify+repair 15/15
  (1.51 s). Every file dialog on the Mac, Open and Save, in every app.

- **R12j: not with Haiku.** 8 pairs, all ok: new 70.5 vs old 59 median turns (p = 0.87). Haiku wanders the GUI
  (unrelated shortcuts, Tab runs), so typing reliability is not its bottleneck. The gain is Sonnet-level (R12g).
  Recorded as a limit in FINDING_R12. Plan after: 5-hour 87%, week 9%.

- **Wrapped up at 19:07 (2026-12-09)** with the 5-hour window near its end: all committed, backed up to
  `~/HIDFi-backups/` (the SSD was not connected - copy that folder to the SSD when it is; Ollama's models live on
  the SSD, so local models need it plugged in), Mac put to sleep (owner's standing instruction).

- **Companion from this branch installed (owner's word), 2026-12-09 22:15.** Built with `package/macos.sh`, the
  installed v4.5.1 backed up to the SSD first (`HIDFi-backups/companion-v4.5.1-installed-*`). The false "Recovery
  mode" is gone (D-22 proved on the real app: both boards' cards say what they are). But macOS dropped the app's
  **Local Network** and **Screen Recording** permissions: both builds are signed without a team, so each build is
  a new app to macOS (the boards answer from Terminal at .115/.116; the Companion showed them "Not on this
  network"). The owner re-allowed both (2026-12-10); proved after: DA1A2C "Online", 4C39EC "Tap Pair", 09F7C8 "Not
  plugged in" (on the Windows PC), no recovery label, no Screen Recording warning. Rollback: one `ditto` from the SSD. Lesson: a local
  Companion build costs the owner two permission toggles - install one only when there is a reason (the macos.sh
  note "keeps Screen Recording across rebuilds" did not hold here).

- **R13, a null result:** "hardware keys reach a Secure-Keyboard-Entry terminal, software keys do not" looked true
  in a pilot and was false under a proper test (secure input proven per trial): software 5/5, HID 4/5 with it on.
  Retracted before claiming. My slip: the run did not wait for the owner to be idle (54 s, rule is 120 s); the
  script now belongs in tools/ai_research and must be run behind the idle wait. Secure Keyboard Entry proven off
  again afterwards (ioreg shows no secure input with iTerm in front; preference 0).

- **R12k: three saves per task (6 pairs):** new 51 vs old 82.5 median turns (p = 0.078), $0.19 vs $0.35 (n.s.),
  12/12 ok. Same direction, about 31 turns saved per run (23 on one save); not significant at 6 pairs. Plan after:
  5-hour 41%, week 15%.

- **R12k firmed up (12 pairs):** three saves per task - new 49 vs old 77 median turns (p = 0.007), $0.20 vs $0.35
  (p = 0.017), 545K vs 1.03M tokens (p = 0.010); fewer turns in 11 of 12 pairs; 24/24 ok. Plan after: 5-hour 71%,
  week 17%.

- **R12l: the Open dialog in a task (12 pairs):** pooled median 10 vs 11 (n.s.; first 6 pairs alone p = 0.046);
  new never over 12 turns, old 17-21 in five runs; most runs used GUI+SHIFT+G (a calm field). R12 cuts the long
  tail here, not the median. Plan after: 5-hour 93%, week 19%.

**Release v4.6.0 (owner chose "Full v4.6.0", 2026-12-10) - first in the queue:** firmware D-19 (pointer switch
without restart), D-20 agent link, D-21 its dashboard switch, `press` reports unknown keys; Companion D-22. Steps:
memory hidfi-signed-release + docs/OTA.md step 9 + RELEASING.md - bump FW_VERSION and the Companion version,
CHANGELOG, release_history, support_date; no-board suite, both board tiers (boards DA1A2C + 4C39EC on this Mac,
09F7C8 on the Windows PC), dep_watch, Windows + Linux checks (the SSD is connected for the VMs and backups).
**The owner (2026-12-10 00:35): "Once I wake up morning I should be seeing the latest HID-Fi released" - end-to-end
responsibility, publish by morning; no step may depend on the owner (the e2e tier is unattended already - memory
hidfi-unattended-e2e).** Before releasing: an automated test that would have caught the Companion's false "Recovery
mode" (a board with the agent link on must not be shown as recovery mode - in the Companion window tests, not only
the unit test); every test stable (a flake is fixed or A/B'd against v4.5.1, never ignored); industry-standard
gates as in RELEASING.md and the signed-release memory. If a gate refuses, do not force it: fix, retest, or stop and
report in the morning.

**v4.6 release progress (2026-12-10 night):**
- Companion window test for the agent link, made by running the real recovery worker (proved: with the D-22 fix
  undone it fails with the owner's screenshot text).
- Version 4.6 (firmware `hid_fi_v4.6`, Companion 4.6.0), CHANGELOG, release_history, support date.
- Security: dep_watch found 4 open advisories - serde_json updated to 1.0.157 (RUSTSEC-2026-0649/0650/0659);
  RUSTSEC-2026-0620 (curve25519-dalek AVX-512 backend) reviewed: compiled only with a nightly compiler, HID-Fi
  builds with stable Rust - acknowledged with evidence. dep_watch: nothing open.
- No-board suite: static 195, unit 790, ui 990 (coverage contracts OK), build 4 - PASSED (2023 s).
- Linux tier (hostsim, Ubuntu 24.04 VM on the SSD): 312/312 passed, twice - on the old image and on a freshly
  built one.
- Windows: the x64 build cross-compiled (every .exe a valid PE, no C runtime DLLs); VM checks e2e_view,
  multi_view, overload - see below.
- Defects the release run found in the test tooling, each fixed with a test that fails on the old code:
  - `tests/docker/run.sh` stopped on an unset `HIDFI_OFFLINE_IMAGE` (set -u) before any test ran.
  - `run.sh` hid the image build's output: a full VM disk (21 GB of old build cache) showed as "exit code 1".
    Now the end of the log is printed and a full disk names `docker builder prune -af`. Cache pruned.
  - `companion/tests/windows/vm.sh up` swallowed its own memory refusal into qemu.log and exited silently.
- Windows multi_view A/B (VM at 4 GB - only 7.2 GB free, the gate refuses 6 GB): v4.5.1 failed "four screens"
  and "poor link" in both runs (fps 21/14/24/23 and 22/12/12/22; poor link 2.8, 0.9 fps), v4.6 failed once and
  passed once (26/25/26/24, poor link 8.6 fps). The same checks fail for both versions and move between runs:
  the GPU-less VM, not v4.6. e2e_view passed on Windows.
- Board tiers on 4C39EC (v4.6, agent link on), first run: board 149 passed/1 failed/13 errors, e2e 76/4 failed.
  - 13 recovery errors: the tests predated D-20 (a normal boot with the link on has its serial port). Fixed: the
    file switches the link off and back; new test_agent_link_hw.py (6/7 pass, signed path proven on hardware).
  - The 7th found macOS "Allow accessory to connect?" holding the board after the link was switched off (each
    USB layout is a new accessory; v4.5.1 is held the same). Waiting for the owner's Allow (never clicked for
    them); harness and dashboard now name it.
  - e2e: mouse buttons after relative moves did not reach the page (moves did) - suspect D-19 (two pointer
    collections in one interface on macOS); to A/B against v4.5.1 once the board is allowed.
  - test_ota_rollback: ota_result "none" after a rollback - to rerun alone.
- **2026-12-10 morning (owner at office, "take ownership", Allow clicked by me on their go):**
  - D-23 (real v4.6 bug, fixed): relative clicks were lost on macOS with D-19's two pointer collections both
    declaring buttons. Measured with macOS's own button state; v4.5.1 fine. Absolute pointer is now X/Y only;
    buttons/wheel on the relative mouse. Board test + e2e 74/74.
  - OTA reporting (from v4.5.1, fixed): a failed self-test read "no news" when the failed version equals the
    running one; new "rolling_back" step. test_ota_rollback 5/5.
  - Board tests wait out the Companion's one look at a new port. Recovery + agent link 20/20.
  - Second full hardware run (before the OTA fix): board 170/2, e2e 133/0 (Unicode included), perf 7/1.
  - wifi_ping_p95: v4.6 41/42/22 ms, v4.5.1 28/31/25 ms against a 13.6 ms baseline - interleaved A/B running.
  - wifi_ping_p95 A/B, 12 interleaved runs each: v4.5.1 median 31.3 ms, v4.6 28.2 ms, Mann-Whitney p=0.58;
    both miss the 13.6 ms baseline today (home WiFi). Not a v4.6 regression; the baseline was not edited.
  - **Final firmware, final run:** board 160 + test_ota_download rerun 13/13 (the 13 failures were a WiFi
    outage: "No route to host" at 13:01, addresses unchanged) = 173 passed; e2e 133/0 (Unicode included);
    perf 8/0. No-board suite: static 202, unit 792, ui 991, build 4. Linux hostsim 312/312.
  - Windows overload A/B in the 4 GB GPU-less VM: v4.5.1 failed 5 checks (A2 16 fps, 6.3 s frozen), v4.6 failed
    4 with better numbers (A2 21 fps, 1.6 s frozen) - the VM, not v4.6. Its "keyframes in -28757 s" was Windows
    moving its clock back ~8 h mid-test: overload.py and multi_view.py now time with time.monotonic(), guarded by
    tests/static/test_companion_timing_clock.py.
- (Earlier note, now resolved: "Not done: the board tiers.")
- **v4.6 PUBLISHED 2026-12-10 ~15:50** (tag v4.6 at b98d4e7, https://github.com/san-gitlogin/HID-Fi/releases/tag/v4.6):
  CI companion run 48518855920 green on macOS/Windows/Linux x86-64+ARM64 (the first run failed two POSIX-only
  hidfi-eyes tests on Windows - now cfg(unix)); Mac dmg signed with HID-Fi's certificate; every shipped binary
  carries both real release keys and no test key; 12 assets, one SHA256SUMS, all verified after download;
  manifest signature valid (primary key); releases/latest = 4.6. Boards: DA1A2C (older firmware) is offered 4.6,
  installable, security; 4C39EC on 4.6 is up to date. They talk to a board only through its COM chip (CH343). Tonight the Mac's USB
  list shows the two boards' native USB sides and the SSD, and no COM chip. So the board tiers, the e2e tier and
  flashing the release build cannot run until a board's COM side is on the Mac too. Nothing is pushed, tagged or
  published: a release without its board tiers is not industry standard, and the gate is not forced.

**Queue (2026-12-10, for the resume job):**
1. (done) R12l more pairs.
2. DONE 2026-12-10 (R14 in docs/AI_CONTROL_RESEARCH.md): probe flags only the Save panel name field (8/8),
   which alone corrupts fast text (wrong 4/8); five calm fields 40/40 intact. Was: Reactive-field census (no model): probe-first detector (`hid_typing_exp.py` type_probe_first / typing_check.
   probe_verdict) over text fields in apps the script launches itself and quits (System Settings search, Finder
   search, Script Editor, Preview, Notes only if empty of the owner's notes - else skip; never the owner's browser):
   which fields react to typed text? Owner idle >= 120 s; headroom; plan stop.
3. At 95% of the week: commit, back up to the SSD (bundle + memory + scratchpad), stop the broker, sleep the Mac.

**Next (no owner needed, no plan usage):**
R12 on Windows is blocked by hardware: QEMU passthrough delivers no board input to the guest (found
2026-12-06) and the owner's Windows PC disk is corrupted - it needs a working Windows machine; R12 on more
apps (a browser
address bar, a terminal, Finder's Go to Folder) and at other paces; the native server
on Windows (see/sh with the Windows eyes and PowerShell markers); a harder multi-app benchmark; the
router in the Rust server.

**2026-12-10 afternoon:** R14 extended - Finder's Go to Folder calm (56/56 in all). The "router in the Rust
server" needs a local-model agent loop in Rust first (the router judges a local model's answer; the Rust
server only serves tools) and loads a local model on the 18 GB Mac - a scope and memory call for the owner,
not started unattended. Nothing else on the no-owner list is runnable here (Windows items need a Windows
machine; a harder benchmark spends plan usage - ask first).

**2026-12-10/11 - the owner's new direction ("daily use from the phone, not automation; no local AI; the
dashboard shows AI use; negative cases; a GOD at Terminal/PowerShell"), built and proven:**
- D-24 Computer tasks: the board types a command into a terminal and the output comes back down its own USB
  (the agent link's serial, found by its serial number) - nothing installed. Proven: macOS hardware e2e (output,
  exit code 7, busy refused); Windows PowerShell 5.1 in the VM 12/12; Linux 10/10. Bugs found and fixed: macOS
  zsh rewrote history on the subshell's exit; empty results now say so; Linux pkill and 15-character names.
- D-25 "An AI on <computer> is using the board" on every phone, with Pause (instant, keys released). Hardware 8/8.
- D-27 Ask in your own words with the owner's Claude subscription (D-26's API key revised away): the board types
  `claude -p --model sonnet --tools=` (proven on this Mac: Claude's command back in 24 s), or a paired Companion
  runs it itself (option B, no terminal window; its gate admits only a board plugged into its own computer).
  Every failure explained (not installed, not signed in, plan limit, nothing back).
- R15: Ask's command quality - macOS 11/12; Windows/Linux not measurable via claude -p (it says "macOS").
- Builds moved to the SSD (tools/ssd_builds.sh) after the internal disk filled; UI tier 1032/1032, contract OK.
- Option C documented (docs/AGENT_CONTROL.md: four ways from the phone).

**2026-12-11 (owner away at office, "take ownership of everything ... release 4.7 once you have complete
confidence"):**
- Owner's corrections, all built: windows cleaned up after every task (and after Stop); tasks hidden or
  self-closing; Claude takes action (D-28) through the Companion (hidden) or typed; a full 36-task library for
  three OSes + board keys; fast typing (2 ms/key) that can never run a changed command (base64 + byte count,
  slow retry).
- Exploration: 12,000 random dashboard actions (40 seeds) clean; hostile floods at the real board x6 with
  real tasks mixed in - no restart. Found and fixed: lost output under volume, long lines, swallowed lines,
  windows left open (x2), the board frozen while typing, accents typed wrong, PowerShell `exit` losing the
  result, .NET serial port ASCII, silent tasks on Linux/Windows, macOS quit of an unknown app.
- All OS checks green: macOS 30/30 runnable, Windows 38/38, Linux 35/35, wrapper unit 14/14, contract 3/3,
  macOS hardware e2e 4/4. v4.7 versioned (3cba7fe); release test runs under way.
- Release testing found, and fixed: a Stop landing just before a command starts let it run afterwards (the
  trap swallowed Ctrl+C; unit test fails on the old wrapper); the Stop tests raced under a busy suite (bash
  cannot trap a signal it started with ignored); terminal tasks left Terminal in front and 8 typing/perf
  tests after them lost their page; dashboard coverage floor (zoom reset, board keys, Claude's bad keys).
- Release testing found a WiFi driver panic in Espressif's closed code under repeated dropped connections:
  1 in 5 runs on v4.7, 1 in 8 on the released v4.6 (A/B from a v4.6 worktree on the SSD) - not new, listed
  as known issue wifi_tx_panic, the test excuses only that exact panic. And once the driver wedged without a
  panic: "online" 20 minutes, no packet in or out. Fixed with D-29: the board pings its router once a minute
  and rejoins after three misses; if that does not help, it restarts (never with a phone connected). Real
  board: rejoin in ~11 s, restart when the rejoin fails, back online. Opening the COM bridge resets the board
  even with DTR/RTS low (my probe did it once - the harness opens it once per session).
- **v4.7 PUBLISHED 2026-12-11 ~21:45** (tag v4.7 at c39c277, https://github.com/san-gitlogin/HID-Fi/releases/tag/v4.7).
  Gates: static 233, unit 827, ui 1055 (contract OK), build 4, hostsim 312 (Linux VM), board 181 + e2e 137 + perf 8
  (no failures, no panics), Linux tasks 35/35, Windows wrapper unchanged since its 38/38, Companion ask/run with real
  Claude, dep_watch clean, CI four platforms (macOS re-run once: GitHub had no macOS runner). Keys: every binary
  trusts primary+backup, never TEST; dmg signed. Post-publish: releases/latest serves v4.7, SHA256SUMS 11/11,
  signature valid, image hash = manifest; 4C39EC ota_check "up to date 4.7" (GitHub's latest redirect lagged
  ~2 min: the first check still said 4.6). Companion v4.7 installed on the Mac (4.6 test build backed up to the SSD).
  Also fixed on the way: the perf gate's p95-vs-baseline (A/B: radio noise, v4.6 the same) and 0-byte heap
  baseline (slack 256 B; 12 min soak 0 B lost); the D-29 ping session is now kept, not created every minute.
- After the release (queue empty; the rest needs a Windows machine, a scope call or plan usage): D-29's "never
  restart under a connected phone" proven on hardware - sockets open: "a restart waits"; gone: restarts at the
  next check. The test's phones must reconnect only after the board is back (macOS host_down_time) and live
  under the ~8 s an unsigned socket gets. The broker for DA1A2C cannot start: this Mac sees that board on WiFi
  and COM but not its native USB port (the agent link) - a cable for the owner to check.
- 2026-12-11/12 night, owner: "the UI of the computer tasks ... HORRIBLE ... typing is slow". D-31 built: card
  1,680 -> ~1,040 px (search that also asks Claude, wrapped tabs, rows that say what each task does), a sheet per
  task with Run (dangerous ones arm, then run; no confirm()), the live panel in the sheet (steps, typing progress,
  elapsed, large short answers, Copy / Run again / Stop), the Companion runs tasks hidden first, wrapper written
  short (Mac 601->474, Linux 441->338, Windows 1165->1011) and Mac keys at 1 ms. Proven: 39 task scenarios, coverage
  contract OK, responsive 543/543, legacy 73/73 (found and fixed: tabs that scrolled off screen, a fold the old-iPad
  layer missed), layout speed A/B vs v4.7 the same; wrapper bash+zsh 17/17, Linux VM 35/35, Windows VM 38/38.
  D-30 (Companion "Recovery mode" label) also committed.
- 2026-12-12 04:36-05:22 (owner napping, cap 07:00, then packing for the hometown): D-31 on the real board (4C39EC,
  COM + native). "My IP address" measured at 7.1 s; the keys went out at 6.6 ms each though 1 ms was asked for (each
  gap waited for a loop() pass). Fixed in typerTick (fast jobs hold their 1-2 ms gaps, at most 12 ms a pass);
  "typed" now means the last key is out. Now 5.24/5.39/5.25 s, right address every time; the rest is macOS opening
  Terminal, kept for safety. Real board: task e2e 4/4, contract 73/73, then the whole e2e 137 + perf 8 green.
  Lesson: the Mac's idle clock counts the board's own typing - a test that checks "owner idle" between its own runs
  must wait the 2 minutes again, never assume. DA1A2C and 09F7C8 stay on the released v4.7; 4C39EC has this build.
  Not pushed: D-30 + D-31 are on ai-control for the owner to review (then a v4.7.1 or v4.8).
- **v4.7.1 PUBLISHED 2026-12-12 ~18:20** (owner: "continue with testing and releasing", "take ownership"; tag v4.7.1
  at ec49361, https://github.com/san-gitlogin/HID-Fi/releases/tag/v4.7.1): D-30 + D-31. Boards joined to the
  owner's extender over USB (its name is `ARVISANTU_EXT` with an underscore - read from the Mac's saved networks, the
  Mac's network untouched; the password was never written anywhere). Board+e2e+perf on 4C39EC: 179/137/7 passed,
  5 failed - 3 OTA tests in a real WiFi outage at 15:47 (the board could not associate; D-29 healed, restarted, back
  at 15:48:46), the key latency p95 once (3/3 after), and power_health. All 5 passed alone. power_health was a test
  flaw: its send() took any line with "status" as the answer - fixed to wait for its own reply, with a unit test that
  plants a stray reply (the old match fails it). Six other serial scripts share the old send() - open item.
  Software tiers 2156 passed, 0 failed. dep_watch clean. CI macOS job failed once in window_life at step 4 (AppHidden,
  the app exited without a report); passed on re-run and 5/5 on this Mac - window code unchanged since v4.7 - open.
  Signed dmg, key scan (primary+backup in every binary, the test key in none), make_release, 12 assets, latest =
  4.7.1, signature valid. DA1A2C took 4.7.1 over the air from GitHub (self-test passed, kept, online); 4C39EC on
  4.7.1, its ota_check sees nothing newer. Companion 4.7.1 installed on the Mac (4.7.0 backed up to the SSD
  HIDFi-Backups), online with 4C39EC. 09F7C8 (not plugged in) is still on v4.7 - it can update itself from the
  dashboard.

**Needs the owner** (added to the list above): the USB channel from the Companion to the board
(F8) adds a USB interface - it changes how the board looks to every computer and opens a path
any local program could use to type through real hardware (HMAC + session gate designed in the
research doc section 7), so it is the owner's product and security call, not an unattended change.

## Night 1 · 2026-12-05 (cut short by the usage limit)

**Built** (branch `ai-control`, local only):
- `tools/agent/broker.py`: holds board 09F7C8's COM port open (every open restarts the
  board on macOS); private Unix socket (0600); monotonic timestamps on replies and events.
- `tools/agent/shell.py` + `term.py`: commands typed by the board's real keyboard into the
  AI's own terminal (iTerm2, installed for this, so typing can never land in the Terminal
  window that runs the session), output read back through accessibility. End markers
  (wrapped, or zsh hooks so only the command is typed); paste for long commands.
  **Measured live:** about 0.3-0.6 s to send a command, exact output and exit code back
  0-40 ms after it finishes; a 99-character command pasted in 0.33 s.
- `tools/agent/causal.py` + `tools/ai_research/causal_exp.py`: experiment R2.

**R2 result (idea 1, causal perception):** 80 board inputs into a TextEdit document, with an
iTerm2 loop and this session's own output as noise: 2,546 OS notifications, only 160 (6%)
caused. Timing alone: 49-63% precision. Timing + a 20 s quiet baseline (3 live elements):
**100% precision and recall** at windows up to 50 ms (97.6% at 400 ms). First effect
24 ms after the command (p50), 30 ms p99: 6 ms jitter. Kill test passed on this machine.

**Found and fixed:** `NSWorkspace.frontmostApplication` is cached per run loop, so the
focus guard could read a stale front app. It now asks the window server every time
(`mac_ax.front_pid`), guarded by `tests/unit/test_agent_guard.py`. 32 unit tests pass.

**Next:** noise that starts after the baseline (online live-learning), keyboard-native
menu search (idea 4), the MCP server (`see`, `sh`), PowerShell/cmd markers in the VM,
then the dual pointer firmware. Not done tonight: no flashing, no VM.

**Left running:** nothing. Broker and caffeinate stopped, the noise loop stopped, the test
document closed. iTerm2 stays installed with one window open.

## Queue

1. Eyes (Companion, macOS, no input) - chosen for night 1
2. Sentinel shell protocol
3. MCP bridge with `see`
4. Dual pointer firmware
5. `act` and the closed loop

## Night · 2026-12-13 -> 14 (owner asleep: "take ownership and don't miss any")

All commits local, nothing pushed. In order:

- **Serial scripts (afb1135):** all 8 serial scripts share `tests/serial_answer.py` (only their own
  command's answer; an error must name their command). Found on 4C39EC: a command sent 0.4 s after
  opening COM lost a byte ("status" -> "stats", Unknown command) - memory_soak and power_health now
  wait for the boot event. Board: host_os 22/22, secrets 15/15, v34 24/24, power_health 34/34,
  memory_soak no leak; vault and wifi_join refused by design (PIN set; saved network).
- **window_life (12b7961):** a run that dies without a report prints its exit code/signal and the macOS
  crash report. CI died right after "setup 4" (hide_application), no panic: likely a signal. 20/20 on this Mac.
- **Layout flake (dcaffb1):** "sheet macro" timeout now says socket up + replies owed.
- **Rev E picture (d51046e):** the crooked LxusBrain mark was only in the guide's picture; every Rev E
  plate (and the Downloads copy) slices clean. New picture from the real plate. Not pushed; the
  claude.ai artifact still has the old picture (republishing reads the 130 KB page - owner's call).
- **D-32 AI tab (6088b57):** tasks + Ask Claude + Terminal on one tab; terminal = commands, output,
  exit, mode (hidden via Companion / typed), history, Stop, copy, full screen. Looked at on 320-1440 px;
  six layout bugs found and fixed there. 6 new scenarios; layout matrix learns sideways rows.
- **D-33 network naming (4e0b6dd, 0affe22) - the owner's report:** at the hometown the Companion said
  "This computer is on ACT102704289533" (Bangalore, 192.168.0.x too) and "Moving the board to ACT".
  Cause: the board named the computer's network by subnet alone. Now subnet AND router (the Companion
  sends its gateway's id, as the board's D-16 router id); anything else is "a network the board does
  not know". Proven on 4C39EC (flashed over its own COM): computer '' and that sentence, no ACT, no move.
- **DA1A2C "Not plugged in":** it was online at 192.168.1.101 with only its COM cable in the Mac. The
  Companion now checks the MAC of whatever answers at a remembered address, sweeps the board's saved
  subnets when nothing does, and shows "A board is plugged in by its COM port only" (golden state).
- **Test plan:** docs/TEST_PLAN_PRESENCE.md - 31 situations, expected result, level, guard; gaps marked.

Full no-board suite (before the last fixes): unit 848/0, ui 1083/1, static 256/5 - the 6 were the
controls golden (only the view name changed) and fmt/guard lines; static rerun 263/0.

**Boards now:** 4C39EC on a D-33 dev build (says 4.7.1), on ARVISANTU_EXT, online, HID ready. DA1A2C
untouched (v4.7.1, COM only in the Mac). 09F7C8 not seen (probably unpowered).

**Open (next):**
1. 3.7 - a new Companion cannot find a board on its USB that is on another subnet (Mac on the main
   router, board on the extender's): "Not on this computer's WiFi" though the Mac reaches it. Ideas:
   the board's address in a USB string descriptor (firmware answers string reads itself), or the agent
   link; or ask for the address. Needs a design decision.
2. ~~4.3 - the opener offered the `.local` name across subnets~~ done (0f00688).
3. The owner's Chrome check: open http://192.168.1.104 in Chrome (is it the Local Network switch?).
4. The remembered-board subnet sweep (D-33) is unit-tested only for the MAC check - prove on DA1A2C.
5. A release (v4.7.2?) is the owner's call: D-32 + D-33 need the board tier + e2e first.

**Needs the owner:** push/release; the artifact republish; whether to remove the unproven
"ARVISANTU EXT" saved on 4C39EC; Chrome step above.

## Evening · 2026-12-15 (owner back in Bangalore: "continue until 11:15 PM or the week's limit")

Local commits only. Both boards on ACT102704289533 (DA1A2C .0.113 COM-only, 4C39EC .0.114 on the D-33 build).

- **D-33 proven in Bangalore (b631d33):** presence_real.py on 4C39EC - here, computer ACT, the ordinary card
  (the router rule does not get in the way of the normal case). New remembered_real.py: the real service with
  DA1A2C remembered at its stale hometown address found it at .0.113 by its MAC, read usb false, saved the new
  address (status reads only; a random stand-in key - the owner's key never copied). Test plan 1.15, 3.3 proven.
- **D-34 (a647af6):** a new Companion that finds its USB board nowhere else sweeps the private /24s next door
  (the hometown's main router 192.168.0.x vs the extender's 192.168.1.x); the MAC decides. Unit-proven; the
  real proof needs the hometown. The USB-descriptor / vendor-HID alternative is left as the owner's call (F8).
- **Review fixes:** COM-only banner counts the board's CH343 only, never a CH340 (93beba7); a silent paired
  board's subnets are swept at most every 5 minutes, not every 30 s (ee1b20d).
- **Full no-board suite:** static 263/0, unit 848/0, ui 1084/0 - the coverage contract failed: four terminal
  controls untouched (text size, Jump to latest, Stop) and the script coverage under its floor (untaken
  branches in the new code). Six new terminal scenarios cover them; one found a real bug: while a command ran,
  Enter at the prompt did nothing (a disabled submit swallows it) - Run now stays enabled and says why it waits.

**Open:** D-34 real proof at the hometown; the owner's Chrome step at the hometown; release decision (board +
e2e tiers first); artifact republish; the unproven "ARVISANTU EXT" on 4C39EC.

## Night · 2026-12-16 - v4.8 release (owner: "continue to release ... take ownership ... don't wait for inputs")

**Before the release, what users would hit:**
- Companion sweeps ask 32 addresses at a time (1259949): a busy network (printers, cameras) asked one by one,
  up to 7 s each, stalled discovery for minutes - simulated 600 slow devices: 60 s -> 2.1 s.
- D-33 simulated at scale (20,000 random homes through the firmware's own logic; planting the old rule fails it).
- The release gate now runs the Companion's Rust tests (they ran only in manual CI) - 376 tests.
- Terminal edge cases (a890623): a refused command says why in the terminal; a command whose end was missed while
  the phone's connection dropped no longer blocks every later command ("already running" until a reload).
- COM-only banner on a Mac also points at "Allow accessory to connect?" (both cables in, macOS holding the port).
- Board tier: D-33 on the real firmware (router named / none / wrong; bring refuses) - passed on 4C39EC.

**v4.8 release run (4C39EC flashed with v4.8, HIDFI_SERIAL_LOG kept):** static 276, unit 848, ui 1092 + contract
OK, board 182, e2e 84, perf 7 - 5 failures, each explained: a guard counting rehearsals (made a rule); trackpad tap
under load (5/5 alone; press+release sent - load); heap soak 336 B (0 B twice alone; it ran through WiFi rejoins);
two OTA download tests - twice in full runs, never alone (the module alone 13/13): the serial log shows the board
online while connects to the test's release server on this Mac time out after the blip test - harness/Mac side, the
OTA code is unchanged in v4.8. OPEN: find what earlier module leaves that server unreachable. Second board run with
--board-url: 181 passed; two setup errors were the board's rate limit after the D-33 test - FakeApp now waits it out
(f898ec5), module 4/4. Skipped by design: PIN-gated tests (no PIN tonight - never stored), real router/moves.
Linux hostsim 312/0. dep_watch OK (every advisory acknowledged with its precondition).

**Paused 2026-12-16 ~09:20 (owner: interview) - v4.8 NOT tagged, NOT published.** main pushed at df523d3.
Linux UI (8 GB VM) all pass incl. 5K-8K; Windows x64+arm64 built, VM e2e_view 7/7. CI on 10743c5: installers
OK; tests failed on two test bugs (fixed in df523d3: vm.sh test macOS-only, Rust floor 350) + the known hostsim
Kannada/Bengali flake. CI reruns started on df523d3: companion 49711439239, tests 49711443420.
**Resume:** check both runs (hostsim IBus flake: rerun failed, A/B if it repeats) -> download installers
(gh run download 49711439239) -> tag -a v4.8 on df523d3 LOCALLY -> tools/sign_mac_release.sh the dmg -> scan every
binary (dmg app too, not via its /Applications symlink) for primary+backup keys and no test key -> HIDFI_RELEASE_KEY
+ HIDFI_MIN_FROM=4.0.4 + HIDFI_COMPANION_DIR tools/make_release.sh v4.8 -> push tag -> gh release (12 assets, one
SHA256SUMS) -> verify (download, shasum -c, latest manifest sig) -> 4C39EC/DA1A2C ota from GitHub.

- **v4.8 PUBLISHED 2026-12-16 ~18:50** (tag v4.8 at df523d3, https://github.com/san-gitlogin/HID-Fi/releases/tag/v4.8).
  CI on df523d3 all green (companion 4/4 platforms; tests: pinned, latest-dependencies, windows-flasher). Installers
  checked against each job's own sums; dmg signed with HID-Fi's certificate (70242aa2...); key scan: primary+backup in
  the firmware, the .exe, both Linux builds and the app inside the dmg, the test key in none. make_release: manifest
  4.8 signed fa48e032c618628f, min_from 4.0.4, support until 2027-12-16, not security. 12 assets, one SHA256SUMS.
  Verified after publishing: downloaded back 11/11 OK; latest = 4.8, signature valid. **DA1A2C took 4.8 over the air
  from GitHub** (check 4.8 -> 1,998,720 bytes -> apply -> self-test: valid, updated, back on WiFi); 4C39EC on 4.8,
  its check sees nothing newer. The owner's Companion 4.7.1 backed up to the SSD (HIDFi-backups/companion-v4.7.1-
  installed-...); it offers 4.8 itself ("Check for updates").
  Open after v4.8: the OTA test server unreachable deep in a full board run (harness); D-34 real proof at the
  hometown; the Chrome check there; the artifact republish; core 3.3.13 / IDF 5.5.6 as its own upgrade.

## 2026-12-16 evening -> 17 night - R&D with the owner: Wake-on-LAN, voice built in, any AI (local, NOT pushed)

**v4.8.1 held, not released** (owner: "don't release just for a ** fix"). On top of it:
- **Companion fixes:** update notes as plain text (no `**`, no D-numbers, a whole sentence); the select box says what it
  is for; a card's data-bulk collided with the selection bar's handler (caught); the window tests now fail on any page
  error. Dashboard: release notes as a list, escaped first.
- **D-35 Wake-on-LAN (eff491b):** the board learns a paired computer's MAC from its ARP table when its Companion beats on
  its home network; `wol` sends the magic packet; Session tab "Wake <computer> over WiFi", honest that it wakes sleep,
  not shut down (research: USB and WoWLAN wake sleep; most laptops cannot be powered on from off). Unit + 2 scenarios;
  compiles. **NOT on a real board yet: 4C39EC's COM cable is unplugged** (DA1A2C, personal, not used for tests).
- **D-36 voice (f00218b, 1a6815c):** the owner: no AI for transcription - built in, Rust, fast. hidfi-stt = whisper.cpp
  (MIT) via whisper-rs, Metal; measured on the M3 Pro: tiny.en ~80 ms, base.en ~130 ms, small.en ~330 ms per command, 14/14
  right, silence -> nothing (Antigravity: 15 s). The phone records on an HTTPS page the Companion serves on its screen
  port (TLS sniffed; own certificate kept - accepted once per phone; board-signed ticket -> 15-minute session); text
  returns to the dashboard search by postMessage, accepted only from that Companion. Search understands sentences. End
  to end on this Mac (real TLS, page, Chromium fake mic, model): "Show me my IP address" 0.67 s after letting go.
- **D-37 any AI (69ae676):** Gemini CLI is retired for personal accounts (2026-06-18) -> Antigravity CLI `agy`,
  installed, owner signed in. Ask uses Claude Code, else Antigravity (plan mode + sandbox: its shell was denied, nothing
  written). The dashboard names the AI.
- **Windows:** whisper.cpp + aws-lc are C/C++: build.sh now uses cargo-xwin + LLVM clang-cl (Homebrew llvm 23, cmake);
  vendor/whisper-rs-sys fixes its build script (target not host; /MT with +crt-static). x64 + arm64: PE ok, no C runtime.

**Needs the owner (R&D, together):** plug 4C39EC's COM back (Wake-on-LAN real test + capture); install the dev Companion
on the Mac (permissions re-allowed once) and try voice on the phone - accept the certificate once, hold to talk; say
whether base.en is accurate enough for his voice (small.en is the option). **Not proven yet:** Linux build of the voice
engine (CI does it on push); voice on a real phone; Wake-on-LAN waking a real sleeping laptop.

## 2026-12-17 night - the voice page made part of HID-Fi; automation for it (local, NOT pushed)

The owner asked before sleeping: the secure page must look like HID-Fi, have every way to navigate, say what is
happening, make going back to the dashboard easy; the Companion updated too; a thorough suite; COM reachable?
- **COM: yes** - 4C39EC's COM (5CE6044811) is back. **Wake-on-LAN proven on it** (22284a8, tests/board/test_wol_hw.py:
  the board learns the Mac's MAC, the magic packet is captured on the Mac - 2 passed).
- **Voice page redesigned (e763309, 7e4236e):** the dashboard's own tokens, brand mark, 44 px controls; a Dashboard
  button (and Escape) back; steps Ready / Listening / Understanding / Sent with a level meter and timer; hold to talk OR
  tap to start / tap to stop (30 s cap); "You said" with Use it / Say again; Recent (last five); "Go back to the dashboard
  by itself" on by default - the dashboard closes the tab it opened (Safari will not let a tab close itself); errors say
  what to do; names the computer ("on SANTHOSH's MacBook Pro"). A phone on its side keeps the button and the status line
  above the fold. When the browser blocks the tab, the dashboard offers one tap ("Open voice") and still holds the tab.
- **Companion window (aec0e86):** the computer's card says "Voice is ready" / "getting ready: downloading the speech
  model once (148 MB)" / "not available: why"; two new golden window states.
- **New automation:** voice page e2e (real TLS + model + Chromium fake mic): round trip to the dashboard and the tab
  closing, tap mode, Recent, Dashboard button without an opener, silence, bad ticket; six screen sizes (no sideways
  scroll, talk/status/back on the first screen); `--perf` recognition guard (measured median 120 ms, worst 151 ms);
  dashboard scenarios for going back and for the blocked tab; window scenario for the three voice states; the blocked
  sheet in the layout matrix. D-36 lists every one.
- **Full no-board suite (1 h):** 2042 passed, 4 failed - all answered in 5b8a890 (sheet not in the matrix; two intended
  goldens; layout perf was machine load - A/B with the released v4.8 on the same machine: 132.2 vs 131.9 ms).
- **4C39EC flashed with tonight's firmware** (hid_fi_v4.8.1 dev, via its COM). **Board tier (3 h 10):** 2443 passed, 29
  failed - all answered in 87b8d6b: 24 were the voice e2e starting a second Playwright in a process that had one (fixed:
  the tier's shared one); 3 were **the owner's own Chrome dashboard tabs on 4C39EC** (lsof: Chrome -> 192.168.0.114:81),
  which rightly hold a D-29 restart and slow the thermal watcher - the tests now detect an open dashboard and say so; 2
  were layout perf under machine load. Also: the certificate hint now uses Safari's words on an iPhone.

**For the morning:** close the dashboard tabs on 4C39EC in Chrome, then `pytest -m board --board --port
/dev/cu.usbmodem5CE60448111 tests/board/test_link_check_hw.py` proves the two restart tests (skipped tonight because of
them). Try voice from the phone (accept the certificate once). v4.8.1 still held - nothing pushed.

- **Morning, tabs closed:** tests/board/test_link_check_hw.py on 4C39EC - **6 passed** (5 min 41 s), the two restart
  tests and the phone test with its 300 s window included.

## 2026-12-17 day - the owner at the office; walkthrough at the iPhone SE size, voice made safe and tested as a system
- Test map docs/TEST_PLAN_VOICE.md (hop by hop, AUTO/BUILT/GAP/MANUAL, an honest open list).
- Security: voice tickets can never open the screen; speech-engine flood limits (one at a time, 10/min, half
  the cores). Robustness: recording kept through WiFi drops / expired sessions; Cancel; 60 s; mic let go.
- Found and fixed: PIN prompt stuck after closing (whole dashboard); Grab/drag left the LEFT BUTTON DOWN when
  the phone locked or switched apps (monkey test); two presses = two recordings; finger lifted during the iOS
  permission prompt recorded to the limit; the top mic cut 8/9 titles at 360-390 px; two unstyled inputs
  that zoom iOS; Settings mid-word wraps and stretched badges; 'hidden' not hiding; 'disk' heard as 'dick'
  (vocabulary hint: 72/80 -> 77/80 in four accents, no harm on unseen commands).
- Voice from any tab (top bar mic), back to where you were, 'You said' card, never over an open card.
- UI tier: 925 passed, coverage contract 271/271 controls OK. Board 4C39EC flashed, Companion 4.8.1 installed.
- Not proven: real iPhone (permission prompt, certificate, mic indicator); two computers both with voice;
  headset unplugged mid-recording; screen frame rate during recognition; one WebKit screenshot-script stall
  not explained (the page itself behaved in every trace).

## 2026-12-17/18 - v4.8.1 released (the owner remote; "take ownership, test with my phone, release if satisfied")
- **Phone (iPhone SE, iOS 18.7, via iPhone Mirroring):** Safari asks for the mic on every new page while Website
  Settings -> Microphone = Ask; with Allow, new pages did not ask (proven twice) - set to Allow for 192.168.0.100 on the
  owner's phone. Safari does not switch tabs by name: "keep the voice page open" reverted; the dashboard closes the
  voice tab (proven: Dashboard button and a sent command both came back to the Screen tab with "You said"). Mirroring
  mutes the iPhone mic, so real speech was not tested on the phone (it is end to end on the Mac).
- **Found before release:** a latched Alt left held on the computer when the page is left (monkey seed 4, fixed);
  the rollback test's data check needed to ignore the live voice flag; **the firmware did not build on Linux CI**
  ('uint16_t const*' mangled by Arduino's preprocessing - written 'const uint16_t*', proven on 4C39EC: Mac detection,
  14/14 commands); the compile test now shows errors first. A mistake of mine: an install step removed the owner's
  Companion before checking the new one (restored in minutes; tools/install_companion_mac.sh now does it safely).
- **Gates:** no-board suite 2087 pass (5 failures answered); board tier 2567 pass (1 answered, rollback 5/5); Windows
  cross-build; Linux VM 129/129 for the CI layout failures (load flakes, gone on the rerun); CI tests + installers
  green on 62ea609; every binary has the primary+backup keys and no test key; manifest signed fa48e032c618628f.
- **Published:** github.com/san-gitlogin/HID-Fi/releases/tag/v4.8.1 - 12 assets, 11/11 checksums, releases/latest
  serves it, signature valid; 4C39EC ota_check: idle, no error, up to date. Known: "Open Photos app" matched "Apps that
  start with the computer" (search quality); support_until 2027-12-18 in the manifest vs 2027-12-17 in the README.

## 2026-12-18 day - board names, the Companion's WiFi view finished, HID-Fi Pocket for iPhone (local, NOT pushed)

The owner at the office, phone handed over. Commits on main: 59fbed4, ae2650f, 45a103c, ce69bc7, 365abe9.

- **Board names (D-39).** A name on the board (`board_name`, status `name`), shown by the dashboard (Settings "This
  board", sidebar, browser tab), the Companion's cards and tray. A paired computer names it through its own signed
  channel; "Use this computer's name" in one tap. Old firmware answers "Unknown op" - measured live on both test
  boards (v4.8.1) and modelled; the Companion says "update it first". **Not yet on a real board:** both test
  boards' COM cables are out and a dev build cannot go over native USB. `tests/board/test_board_name_hw.py`
  has the serial round trip ready.
- **HID-Fi Pocket for iPhone (D-40).** "Add to your phone" shows a code; the phone gets a signed Shortcut (Open,
  How is it?, Ask Claude) and Home Screen icons. Proven on the owner's iPhone SE: the Companion-built Shortcut
  imported, read Desk's live status, and "Ask Claude through Desk" put "What is my ip address" in the AI tab
  with the matching task. Two phone-only bugs found and fixed there (an unwired URL Encode; text fields need a
  text token). Facts that shaped it are in D-40 (a board that does not answer stops a Shortcut after 40-75 s).
- **Voice:** an unknown microphone error no longer says "not allowed". The flaky WebKit voice test was the test's
  fake microphone not being the one in use (WebKit popup quirk) - fixed and guarded; 12/12.
- **tests/run.py** keeps every failing run's reports (`tests/.reports/failed_runs`): four night failures lost their
  messages and do not reproduce alone or under load.

**For the owner:** on the iPhone, Shortcuts now holds test items from today - "HID-Fi test signed", "HID-Fi 4C39EC",
"HID-Fi probe" and "HID-Fi" (the first build). Delete those four; keep "HID-Fi 2" (the finished one, works without
the Companion running) or rename it "HID-Fi". Safari's Downloads list has the same files (Clear).
**Next:** Android (emulators on the SSD, the app with widgets), then the release with board names on a flashed board.

**Later 2026-12-18:** Android matrix complete - 64 passed on Android 8, 10, 13, 16 (each at 720x1280 and 1080x2400 for
the fit checks). Android 13's emulator reports "booted" before its network is up: the fixture now waits until the
emulator reaches this Mac and fails saying so otherwise (a harness fault never reported as the app's). New automated
chain test: the Companion's real setup page in Chrome -> "Add to the HID-Fi app" -> the boards in the app - passes on
10, 13, 16 (the Android 8 image has no Chrome: skipped, said why). Still open: board names on a flashed board (no COM
cable plugged in), a real Android phone, the release.

**Later 2026-12-18 - design pass** (owner: "visually appealing ... doesn't look like AI slop. Check all our screens
and tabs ... add values"). docs/DESIGN_REVIEW.md has the rules and 21 findings, all fixed: every dashboard tab
scrolled with a week of use, 20 popups, the Companion window, the phone setup page, Pocket for Android. New:
the design tour (tests/ui/bdd/features/design_tour.feature, screenshots in tests/.reports/tour/), the design-rule
guard (tests/ui/test_design_rules.py), Android approved looks + contrast + icons-from-the-sprite, setup-page
contrast in both modes. Full UI tier: 1264 passed; the one coverage gap it found (the Companion's name Save) has
its scenario; Companion window 316 passed. Android 79 passed, 1 skipped (no Chrome in the Android 8 image).

## 2026-12-19 night - v4.9 release run (owner asleep: "take ownership ... release")

- **Firmware 4.9 flashed** to 4C39EC over its COM cable (/dev/cu.usbmodem5CE60448111 is 4C39EC's, read by MAC).
  Board names proven on it: serial round trip and the Companion's own signed rename with this Mac's pairing.
- **iPhone (owner's SE, iOS 18.7), end to end**: setup page from the Companion code -> Download -> Downloads ->
  Add Shortcut -> keyboard icon -> Shortcuts **widget** on the Home Screen (last page) -> menu Open Desk / How is
  Desk? / Ask Claude -> How is Desk? read v4.9, WiFi, address from the real board -> Open -> PIN -> Settings
  shows "Desk". Old test shortcuts deleted. Fixes found on the phone: icon glyph, short Ask label, the Downloads
  step, rename-from-the-list advice, a widget bound to a deleted Shortcut spins (documented in POCKET.md).
  Mistake owned: a mirroring drag put the Home Screen in edit mode and moved a Settings alias to a new page -
  put back exactly (Edit Pages), and the rule is in memory.
- **Android** (emulators 8/10/13/16, 79 passed): widget redesigned (rows, coloured dots, mark, refresh icon, real
  preview), adaptive icon; release APK signed with a new HID-Fi key (~/.hidfi-release/hidfi-android.*,
  certificate in tools/release_keys.json) - **owner: back up hidfi-android.keystore + .pw with the other keys**.
- **Companion 4.9.0 installed on this Mac** (CI build, HID-Fi-signed): Add to your phone -> code -> decoded ->
  page + signed Shortcut served. CI found a Mac without iCloud cannot sign: now said plainly.
- **Suites**: no-board 2459 passed (one format fix); board tier PASSED (4251 s); e2e 84 passed; Linux hostsim 312
  passed; perf 11 + typing perf passed; Android 79 passed; dep_watch nothing open. One soak run showed 380 B heap
  loss once (baseline 0, slack 256); 3 other runs 0 - a 10-minute soak decides (below).
  Three further runs of the usual 271 s soak passed (their exact byte values were not recorded), so the loss did not
  repeat. The planned 10-minute soak did not run at that length; a longer soak is still to be done.

## 2026-12-23 night - v4.9 finished (the run of the 19th had stopped at the Windows VM, before the release)

- **The SSD's build images would not mount** ("no mountable file systems", "container superblock is invalid"): not
  damage. They were still attached from before the SSD had disconnected, so macOS read through a dead handle; the
  band files held a valid container. Fix: `hdiutil detach` the dead ones, attach read-only and verify, then attach.
  Never repair or erase on that message before comparing the device with the band files.
- **The built firmware was older than the source** (00:37 on the 19th, before the D-pad fix): rebuilt for the release.
- **make_release.sh now refuses a build older than its source** (`tests/static/test_release_build_is_fresh.py`).
- **Windows 11 VM** (3.5 GB, the 4.9.0 x64 build): system, window_real, e2e_view passed; window_life failed "to the
  front" six times. The released v4.8.1 failed the same way: a Windows Update pop-up held the foreground. With it
  closed, all pass; `vm.sh desktop` now closes pop-ups first.
- **Android widget and long-press shortcuts have automated tests** on Android 8, 10, 13 and 16: added from the
  launcher's own list, states, a row's tap, Refresh, no boards left - and so has the Quick Settings tile.
- **4C39EC runs the final v4.9 image** (with the D-pad fix), flashed and read back.
- **The soak's "lost" heap is settled: no leak.** The 10-minute soak read 372 B lost and failed. 740 samples over
  9 minutes of the same traffic: free heap flips between two levels ~370 B apart, and every quarter's median after
  warm-up is 162,680 B. v4.8 showed it too (336 B, 2026-12-16). The test compared one reading at each end; it now
  takes the highest of 20 at each end. Limits unchanged.
- **Open: CI's macOS runner lost the app in window_life at step 4 (AppHidden) again** - SIGTRAP this time, no crash
  report; the Companion's Rust code is the same as in the green run of the 19th. 25/25 on this Mac with the 4.9.0
  build (20/20 last time). Cause not known. The test now also saves the system's log of the app when it dies so.
- **CI's Linux suite stopped the first v4.9 tag (084c494, never pushed): 20 failures** that every fast machine had
  passed. Found: (1) long help text was shortened 60 ms after a tab opened - a jump under the finger, and fast tests
  measured before it; now it happens in the frame that draws the text. (2) With Reduce Motion the floating screen's
  scroll room went to the wrong end of the page (offsetTop reads the old place during a 0.01 ms transition), older
  than v4.9; "More" was the first control under it. (3) The rotation check read a task after the frame; it now reads
  at the paint, and a 30 ms late keyboard still fails it (39 of 58). `tests/ui/test_settled_page.py` holds 1 and 2;
  the layout matrix now measures the settled page on every machine.
- **Second CI round (6efe70a): 2 failures of 2,176**, every Companion build green. (1) The old-browser comparison counted
  the lines of the activity log, where a reply a moment later is a line more: the log's box is compared, not its
  lines. (2) Tab switch 73 ms against 60 on GitHub's runner. Part real: v4.9 opened Settings 27 % slower than v4.8.1
  (33 ms against 26 on this Mac, 4x throttled), because shortening 15 help texts laid the page out twice; the plainly
  long ones are now shortened before the first layout (30 ms). Part the machine: the page shipped as v4.8.1 also
  read 66 ms there on 2026-12-17 and passed on another runner that day. **The test changed, limits did not:** results
  are divided by how much slower the machine lays out a fixed reference page than this Mac (never below 1). It
  also never saw JavaScript time (run through the debugger, which Chromium does not count) - it does now; 45 ms
  planted in a tab switch fails it.
- **CI's Mac made 19 frames where a stream test wanted more than 20**: judged against the frames made, like its
  neighbour; a keyframe on every frame still fails it.
- **Third round (58341a4): GitHub had no Mac, twice.** The owner: use the Mac we have. v4.9's Mac app is built on it with
  CI's compiler (1.100.1) and CI's steps: 415 Rust tests, seven app tests, rate checks. whisper.cpp would have been
  compiled for this M3 and could stop an M1: built with GGML_NATIVE=OFF and checked by its instructions.
  `tools/build_mac_release.sh` does all of it.
- **Its Linux suite: 2,718 passed, 1 failed** - the Screen tab's double tap, whose two taps the slow runner sent more
  than 320 ms apart (400 ms on purpose fails it here too; zoom code unchanged since v4.8.1). The step now makes a pair
  that came too slowly again. v4.9 released from 58341a4.

## 2026-12-23 day - interrupted updates, and the next stage of the AI tab (docs/AI_NEXT.md) - NOT released

- **The owner pulled every cable while DA1A2C downloaded v4.9.** It started v4.8.1 again in 13 s, healthy. Wrong around it:
  the Companion said "Update rolled back ... did not start properly" with nothing to press; the board said nothing;
  "Check for updates" ended in silence. docs/OTA.md claimed a power-cut test that did not exist. All fixed; 4C39EC is
  cut off at 5, 50 and 95 %, powered down and restarted under the real Companion.
- **Found by those tests:** an update begun just after plugging in was never seen to end (its uptime soon passed the one at
  the start); a kept connection closing under the second file failed the whole check - also the cause of the
  "release server stops accepting" failures open since v4.8.
- **Live session, real Claude:** first answer 4.6 s, a follow-up 1.7 s, a delete stopped to ask. Not on the dashboard yet.
- **WiFi gone for 30 s in the middle of an update** (4C39EC): the app says so, the board goes on by itself - and began from
  byte 0 every time, because "not reached" was read as "this server cannot resume". It resumes now, proven on the board.
- **The AI tab is a conversation, and tasks are remembered** (docs/AI_NEXT.md): on 4C39EC and this Mac as a trial build, the
  released Companion kept on the SSD (HIDFi-backups/companion-v4.9.0-released). Real Claude: a task written down, kept, and
  run on another file in 0.1 s with no AI. The YouTube task has not been run from the dashboard yet.
- **One style rule cost every tab switch 6 ms** (`.talklog>*+*`); the speed test caught it. Guarded in the static tier.
- Full runs: dashboard 1,291 passed, Rust 448 passed. Trial builds on the board and the Mac are from b73ee43, before the
  style fix.
- **"Play NBX" runs the remembered task** (D-41): sure words need no AI (0.1 s in the end-to-end test); other words, real
  Claude used it in one call (2.8 s). Real playback of the YouTube task is still for the owner to see. Not on the board or
  the Mac's app yet: their trial builds are from b73ee43.
- **Windows no longer asks about every command** (D-42): PowerShell rules, written against 250 listed commands and compared
  with Windows' own parser in the VM. The comparison found real holes first (`& 'rm'-x`, `.Delete{ }`); of the last
  eight rounds, about 13,000 texts each, one found one more, closed, and one was stopped by Windows Defender. 60 commands Claude wrote for everyday requests: 49 judged
  as it grouped them, none of the rest dangerous and let through. Remembered tasks run on real Windows, no AI.
- **On Windows a step that failed counted as done** (PowerShell goes on after an error): a remembered step now stops.
- Slow in the VM: 2.5-6 s per step (every PowerShell start, under emulation, 3 GB of memory). Not measured on a real PC.
- **"Turn on my PC and play..."** (D-43): a sleeping computer is woken over the cable and the network, then asked; Stop, a
  refusal and a computer that stays silent are each said plainly. Modelled in the tests only: no real computer was put to
  sleep for it (this session runs on the only one).
- **Trial builds renewed** (4C39EC and this Mac, from 8288644): "play NBX", waking first, PowerShell rules. Full dashboard
  run on that commit: 1,306 passed, 2 skipped.
- **The AI can press real keys and look at the screen** (D-44), each behind a yes. Real Claude pressed F through a stand-in
  phone and described the test picture. Not tried on a real board and app yet; not in the trial builds.
- **Trial builds renewed** (4C39EC and this Mac, from 1c2c586): keys and looking included. Full dashboard run on that
  commit: 1,312 passed, 2 skipped. A real pressing needs the board's PIN, which this session does not have: for the owner.
- **Keys are for one app, checked at the last moment; remembered tasks can press them** (D-45). Repeating the real-Claude
  test found three faults a single run had hidden: a task's own name filled its blank with "file", a remembered step hung
  for two minutes (probably a dialog waiting for a click - its text was not kept), and "Done." hid the result. Fixed.
  Last six rounds: five all right; in one Claude made no blank, and the instruction now says when to.
- **First run of the AI tab on a real board** (tests/board/test_ai_tab_hw.py). Works: 0.7 s from a tap to the answer, real
  keys, real typing after a yes. Found: a page error after closing a conversation; a remembered stream task that opened
  an old video (D-47); needless questions (`yt-dlp --version`, zsh patterns).
- **Two holes in the zsh/bash rules** found by planted bugs and by shfmt's parser, both closed (D-47).
- docs/AI_BRIEF_CHECK.md: the owner's request point by point. Open: computer use not measured against, the new hands
  not offered to other MCP clients, no prior-art search, no real sleeping computer.
- Full run without a board on 896b12f's code (rules of 1874797 for the dashboard part): 2,583 passed, 54 skipped (52 need
  PowerShell, 2 are speed tests); Rust 513 passed; speed 4 passed.
- Planted bugs run again with a 10 s limit (/Volumes/HIDFi-Build/mut/core4, then stream4): some of them loop for ever.
- The owner said yes (2026-12-23) to the computer-use half of tools/ai_research/versus.py (pointer, whole-screen
  pictures to Claude). It waits for a free Mac with no private app open and refuses otherwise.
- Planted bugs in the permission rules: 1,184, 88 % noticed (899 by a test, 129 by never ending), 135 not. Since then both
  readers are locked by verified comparisons (tests/vectors/shell_reader.json, ps_reader.json); not planted again yet.
- The door for other AI apps: engine and tests; no switch, so nothing can reach it.
- Two mistakes of mine, both guards now: the Windows VM was started although the memory check had said no; a test sent
  `rm -rf ~` to the engine, trusting it to refuse (it never ran: the tool permission check stopped it).
- **Other AI apps get the same hands** (D-48): a switch in the Companion, `--mcp`, tested with the real programs and with
  Claude Code as an outside client. It first told its user "you declined" when nobody had been asked: corrected.

## Night of 2026-12-23

- **HID-Fi against computer use**: docs/AI_NEXT.md. On the way: a wrong answer of HID-Fi's, and the same mistake in the ready-made
  task "What uses the most memory" (in v4.9).
- **The app crashed at every quit once voice was loaded** (in v4.9; 6 of 6 reproduced, 0 of 9 after the fix) - D-49.
- **`env env env ...` crashed the app, `find . -exec find ...` hung it** (not released) - D-49.
- **On the owner's iPhone** (iPhone Mirroring, Desk 4C39EC, real Claude): asked, allowed, played, remembered, kept, and "play nbx" + Enter
  opened the right video in 2.2 s without AI. Found and fixed: ticks stood twisted, an outdated button, remembered tasks missing after a
  reload, Enter did not run a task that the words can only mean.
- **Windows** (VM): the conversation 40 of 40, remembered tasks 9 of 9, the door 12 of 12, the rules 61 of 61. Three tests had been wrong, not
  the app: text without quotes is two arguments to PowerShell's echo; two steps may come in one message.
- **The rules against other parsers**: two million shell texts, about 700,000 PowerShell texts. Closed: a line break inside `case` hid
  an `rm`; `r[m]` and `r!(x)` as a program's name; `1.5.Delete()`, `.1name`, `-32b`, `& .5`, a program right after a block. Left, harmless:
  `coproc x=1`.
- **Full run** on a42fc8a: 1,888 passed, 73 failed, 20 errors. 91 of the 93 were the Android emulator going offline under the load of the rest: run
  alone from now on. One was mine (a late check that asked a board without a PIN for what it never gives; removed), one the
  firmware's size (2.08 MB, 32 % of a slot; meant).
- **Android alone**: 103 passed, 1 skipped (no Chrome in the Android 26 image). It carries the marker `alone` now, so `tests/run.py` never runs
  it beside the dashboard again.
- **More from the iPhone** (deleting asked and refused, a question answered by a tap, Stop: the command was gone within 1.5 s): after two
  hours asleep the page said the computer was "no longer reachable" - it was; the conversation now comes back by itself, or is called
  closed when it is. Stop stays in reach in a long conversation; the page follows somebody who is at its end, and nobody else.
- **The final version on the real board** (616b013): 8 of 8, then 7 of 7 twice (typing had skipped itself after its own round; it waits now, and
  passed three more times). On the iPhone: the page follows, Stop stays on top, Stop during a question.
- **A gap in the rules that the parsers could not show** (D-50): the words were read right, but what a program does with them was not
  asked. Closed for every program; 531 Rust tests, 150,000 fresh shell texts, none missed. The Windows half needs the VM once more.
- **A phone was locked out for ten minutes after the app was replaced** (round 1 of three on bc31989: eight tests, none got through; in v4.9 too).
  Found, reproduced in a test, fixed (D-51).
- **Claude asked to see the screen to check its own work** (round 2): it is told now that checking goes by command.
- The Windows half of D-50, on Windows: rules 62 of 62, conversation 40 of 40, remembered tasks 9 of 9, the door 12 of 12, 250,000 texts against
  its own parser with none missed.
- **Needless questions for the owner's own request**, one cause after the other, each found by asking the real Claude again and again: `pgrep`
  unknown, `case ... *)` misread, `index($0,"|")` in awk taken for a pipe. All fixed, and what cannot be read, or would be asked about at every run,
  goes back to the AI first (D-52). Looking for the same mistake the other way round closed real holes: `case a in(a) rm x`, `print | cmd`,
  GNU's `sed '1e rm x'`, deletes of any program by their word.
- awk and sed programs that the rules call harmless are run for real in a test: 16,700 of them, none did more.
- **The tests had left 5 GB in the owner's temporary folder** (343,485 folders, all of them ours, looked at before removing). Every Rust test now has a
  folder of its own that is removed however it ends (companion/tests/tidy.sh), the Python ones too (tidy.py); the app clears the folders of
  conversations it never saw the end of. Adding the runner first overwrote `.cargo/config.toml` with its Windows setting; put back before any
  build or commit, and guarded by a static test.
- **Bugs planted in the permission rules, on purpose** (1,577, one at a time). The first count (1,363 noticed, 54 not) was wrong: the test
  copies used the live `tests` folder, and once new examples were in it that the older code failed, every later bug counted as noticed. Seen
  when a second run found 23 unnoticed ones in a function where the first had none. A run gets a frozen copy of the tests now
  (companion/tests/plant.sh); the parts that were counted wrongly are being run again.
- **What the honest count found**: 114 unnoticed in the Windows half and 23 in the shell half (about ten of those change nothing). About 100
  examples more, five branches gone that could not matter, and real holes closed that nobody had looked for: `net accounts /minpwlen:0` (the rules
  for everybody's passwords) and `Get-WmiObject ... -cr x` (somebody else's sign-in) had passed as harmless, `systeminfo /s pc` too.
- **The file with the door's token was there a moment before its content**: an AI app starting just then was told HID-Fi is not reachable. Found by a test
  that failed once on unchanged code. It appears whole now, tested with a reader beside 400 writes.
- **Windows again, with the new rules**: rules 63 of 63, conversation 43 of 43, remembered tasks 9 of 9, the door 12 of 12. The examples written for the
  planted bugs led the comparison with Windows' own parser to three more holes, now closed: a carriage return alone starts a new line (`ls`, CR,
  `rm x` was read as one `ls`), `catch` after an `if` inside a `try` is a program's name, `ls ]-e=${x}` holds a block. After that about 325,000 fresh
  texts: nothing missed that would run unasked; six odd ones, written by nobody, were read incompletely but are asked about anyway.
- **Round 3 on the real board asked needlessly** for `while IFS=$'\t' read -r ...`, the usual way to read lines. Allowed. Trying its neighbours showed the
  biggest gap of the night: `x=-delete; find . $x` and `for PATH in ...` passed as harmless. Variables are followed now (D-53). 2,103 combinations
  run in the real zsh and bash: 2,002 runs started something, none of them unasked; 360,000 texts against shfmt, none missed.
- Round 2 was cut off by a time limit of mine and left a tab and the volume at 6; both put back at once.
- **The final rules on the real board** (5bbdb91, real Claude): four rounds, 32 of 32. Rust 539 of 539, static 418 of 418.
- **Full run on f07db8c**, nothing beside it, 2 h 43 min: 2,738 passed, 3 failed, 381 skipped. None of the three was the product: two voice tests got
  the error of an earlier test's page that had just closed (the simulated board ends such an answer quietly now, every other error still fails), one
  layout time was slow once (37.8 ms against 17.4) and in none of three runs after it. A slow one is measured twice now; the limits are the same.
  The files concerned were run again and pass; the whole suite was not repeated for changes to the test tools.
  Not covered by this run: 312 Linux keyboard replays (Linux only, in CI), the PowerShell 7 scripts (Windows CI), 16 speed tests on a board.
- **Bugs planted in the conversation code** (738, two hours): 110 unnoticed, about 25 of them without any effect. Looking at each hole's neighbours found
  three mistakes in the app (5ef7807): a request was measured in bytes, so a Hindi or Kannada one was over after a third; a guest that had left could keep
  its place; keys no dashboard had fetched were reported as pressed. Planted again: 12 of 379 unnoticed, six of them worth a test (590e292), and then only
  three, which differ at one exact instant or byte.
- **The real board found what no simulator had** (round 3 of 4 on 590e292): "how many cores?" showed "it is there", the answer to the request before.
  The AI tab looks for the earlier conversation when it opens; asked something before that came back, the page showed the old one, and the simulated
  computer always answered at once. It can be slow now. That showed two more: the look was made twice at opening and could show a conversation two or
  three times, and after the app was started again a new request was written under the old answer. Fixed (abd3672), five scenarios, all failing before.
- **"Remember this task" stood still** (round 2 of 4 on abd3672): while writing it down the AI tried a step, and HID-Fi asked the person for a harmless command.
  Six timed runs with the real Claude showed the question in one. Nobody is asked there any more, and nothing but looking runs. Going after the
  rule behind it found about 20 programs that took an option from a filled-in value unasked, options that run or write on programs counted as
  harmless (`rg --pre`, `uniq a b`, `git stash`), and a command hidden in arithmetic (bash). Closed (D-54); none of it was ever released. After it: ten of
  ten real runs without a question, 2,103 texts in the real shells with none unasked, 65,900 texts against shfmt with none missed.
- **Bugs planted in the new rules** (389): 22 unnoticed, about half without effect; examples added, then 1 of 112 in the functions with gaps (no effect).
- **On the real board** (0c4fcd3, real Claude, the owner's own request among them): six rounds, 48 of 48; tabs and volume as before.
- **On Windows** (0c4fcd3): rules 66 of 66, inside the app 79 of 79, conversation 48 of 48, the door 12 of 12, remembered tasks 9 of 9. 100,000 fresh texts
  against Windows' own parser: what it saw and the rules did not was a lone `%` that does nothing; dangerous commands in the same place are all asked about.

### 2026-12-24, evening: the full run on the final code

- **Full suite** (all tiers without a board, one process, 2 h 46 min): 2,750 passed, 3 failed, 381 skipped - and the dashboard
  coverage contract failed too, which the table does not count. None was a fault of the product:
  - *Two voice tests:* 41 scenarios left a page open (a dashboard that was replaced, a second phone's). While 69 s of
    speech recognition ran, nobody answered those pages and Playwright threw their questions away. Now every page a
    scenario opens is closed, looked at for JavaScript errors and counted; `no_page_left_open` fails the test that forgets
    one. The guard's first version skipped every scenario (it went by fixture names): a guard must be shown a planted fault.
  - *Tab switch 37.7 ms against 17.4:* taken for a busy Mac before - wrong. The reference was from October, for a page half
    the size. Measured side by side: v4.9 47 ms, now 46. New reference recorded.
  - *Coverage 94.7 %:* the AI tab had code no scenario ran. About 30 new ones (out of reach, two sleeping computers, no name,
    refusals): 801 scenarios, every control touched, 95.5 %.
- **After that:** static 422 and ui 1,384 passed, 0 failed.
- **On the owner's iPhone again** (Desk 4C39EC, real Claude): asked as the AI tab opened, remembered, run without AI, extended twice,
  stopped (the shell command on the Mac ended). Four flaws no test had seen, all fixed with a test that failed first:
  - a changed or tapped remembered task answered above the visible part of the page, as if nothing had happened;
  - after a reload a kept task was offered again, as a new one: the conversation now records `kept` (task.rs), so a reload and
    a second phone know; an addition that waits for a yes still says "Update";
  - "Remember this task" under its own "Updated" line after a reload; a field and its button without a gap.
- **After that:** Rust 569 passed; layout, rotation and old browsers 212 passed; real board with real Claude 24 of 24.
- **Crash reports of a test program** (03:29-05:06): an endless recursion planted by the mutation run. Real commands nested up
  to 3,000 deep are judged without a crash; that is a test now (`hidfi-core/tests/deep.rs`).
- **On Windows, final code** (VM): inside the app 79 passed (1 ignored), conversation 48 of 48, the door and remembered tasks ok.
- **Every tier without a board, final code** (a74c4de): 2,791 passed, 0 failed, 55 skipped (52 need PowerShell 7, 2 speed tests on
  request, 1 no Chrome in the Android 26 image); layout 594 of 594 viewports. The coverage contract failed: no scenario changed the
  usual value of a blank before a task is kept. Two scenarios added (764918f), each shown a planted fault; the first draft of one
  borrowed a step that does nothing and passed with the fault in place. No product code changed.
- **After that:** static 422 and ui 1,391 passed; 808 scenarios, 299 of 299 controls, 95.5 %: OK. Nothing pushed; the owner decides.

## 2026-12-25 night - v5.0 release run (owner asleep: "take ownership ... stable release, no neglected scenarios")

- **GitHub's Rust is newer than this Mac's** (1.101 against 1.99): the first push failed on four machines, over three style lines in code only one
  system compiles, then over 48 tests that no longer found their helper (cargo moved the test programs). `tools/lint_all_systems.sh` runs that
  lint for macOS, Linux and Windows and the tests with the newest cargo, here, in two minutes. Shown the original faults: found all three.
- **Hardware, Desk 4C39EC** (firmware bf2a2ee1): board 204, e2e 84, then 127 with Unicode input, perf and soak 14, 0 failed.
  `test_ownership_hw` had skipped "the WiFi password never goes over WiFi" whenever it ran first: it now waits for the board's WiFi. Passed.
- **Three flaws found by using it, all fixed before the release:**
  - The AI asked Chrome by AppleScript what was open; macOS held that for two minutes with a question at the computer (D-55). After the fix: six
    rounds with the real Claude, 48 of 48, the video on in 15 to 36 s, no question raised by macOS.
  - Claude's process (250 MB) stayed after the last conversation of the day until somebody asked again. Now ended by the clock; seen on the real app, 16 min.
  - `self_update_mac.py` had not run since v4.1 and offered "4.99.0" as newer than 5.0. Repaired: the Mac app updated itself in 9 s.
- **iPhone, real Claude**: asked, kept, reloaded (not offered again), run, extended, updated, reloaded, forgotten: 0 tasks left.
- **Windows 11 VM, the very .exe GitHub built**: system 9, window 14, window life 10, view 7, boards 19; rules 67, in the app 79, conversation 48, door 12,
  remembered 9: all ok.
- **Timing tests that a slow runner failed** (three): judged by the best of several. Then every Rust test three times here with three times more work than
  cores: 0 failed.
- **Not run, on purpose:** the tests that need a board without a PIN (that code has not changed since v4.9), the router's own, two homes with a hotspot, evdev.
- **Windows again with the final .exe** (sha 1f389b1c): 9, 14, 10, 7 and 19, all ok. `boards.py` first stood still for 12 minutes: the VM's clock had been set back
  eight hours in the middle and the test waited by it; it now uses a clock that cannot jump. The app went on streaming.
- **v5.0 published 05:28** (tag on 0c2d31d; GitHub's Linux, Linux ARM, Windows, flasher and the 70-minute Linux suite green on it; its Mac job had no machine,
  the same steps ran here). 13 files, sums and signature checked from the public download.
- **Desk, put back to v4.9, updated itself from the published release**: found, downloaded in 34 s, restarted, tested itself, kept: 122 s, its name still there.
- **Open:** the released 4.9.0 Mac app was not taken to 5.0.0 by its own button (the rehearsal was 5.0.0 to a higher number); the firmware holds three paths of the
  build computer (as v4.9 did); a real sleeping computer; the real Claude on Windows; a conversation's answer is gone 15 minutes after the last look.

## 2026-12-26 night - keyboards for every language (owner asleep: "take ownership and go ahead ... making sure HIDFI is a global product")

- **Stage 1**: every key the board presses, from its own code, recorded as v5.0 pressed it (`tests/support/keys.py`, golden `keys_v5`). One gap closed: a
  raw byte as a key name could press Enter or the Windows key.
- **Stage 2, D-56**: the board types by the computer's layout. The Companion reads it (`hidfi-keys`) and sends it signed; or it is picked in Settings
  (105 tables for 41 layouts). Held against real systems: **244 of 244 Mac layouts** (a test now) and **218 of 218 on Windows 11**, character for character.
  US: not one byte differs from v5.0.
- **Stage 3, D-57**: what no key makes goes through the Companion. Real windows: Mac 81 of 81 in Chromium, 81 of 81 in WebKit, Terminal 20 of 20; Windows Chrome
  81 of 81, console 20 of 20, Notepad 20 of 20, and 20 of 20 each with the Chinese, Japanese and Korean helper on - each put back as it was.
- **Found on the way:** Caps Lock shifts the digits on a German PC (each key carries that now); the Chinese helper came back in English mode (fixed); the
  dashboard said "Locked" whatever the board answered (fixed); two labels on one key (German 7 and /) swallowed the second (fixed).
- **A mistake of mine:** one test run typed test letters at the window in front instead of its own. That window was HID-Fi Companion's, which has no text box:
  nothing happened. The test program now refuses any window that is not its own.
- **An administrator's window on Windows** (which drops such letters without a word): recognised, nothing sent, and the phone is told. The 38 Windows terminal
  tasks again after the wrapper lost its backticks (Italian keyboards have none): all right.
- **Tests on the final code:** static, build, unit 962, dashboard 1429 (43,956 screens; every control and dialog), Companion 592 with mac, Linux and Windows lint: 0 failed.
- **Real board, the next morning** (Desk, both cables in): the layout tests 4 of 4 (the restart test called a helper that did not exist: it now uses the COM
  cable's reset line), board against simulator 77 of 77, real typing under seven Mac keyboards 21 of 21, ordinary typing and mouse 84 of 84, emoji and
  accents 127 of 127, speed 12 of 12 (typing 45.3 characters a second, v5.0 the day before 45.3).
- **Every language there is** (`tests/vectors/languages.json`: 893 entries, 572 languages, from Unicode CLDR and the Human Rights Declaration):
  - the whole way, real board, installed app, real window: by an AI app 893 of 893 (0.14 s in the middle), from the phone's page 893 of 893 (0.22 s);
  - Mac: Chromium and WebKit, five ways each, and all 150,433 characters Unicode 15 has: right, about 1,200 a second;
  - Linux (X11), new today: 589 of 589 layouts read and typed back; 891 of 893 languages in Chromium and Firefox. The two are Maldivian: GTK loses
    U+07AE from a real Maldivian keyboard too. Chromium there takes no letter beyond U+FFFF.
- **The AI types any language** (D-58). Commands it runs knew no letter but English ones on a Mac and wrote "??" on Windows: fixed (v5.0 has it).
- **Found by running all of it:** a restarted board was not told of a US keyboard; a busy Mac was three layouts behind (now only the newest goes, at
  once: 0.1 s in the middle); Khmer in Chromium's password box; the letter apostrophe of Yapese and Q'eqchi' made plain; the key bench's workers shared a file.
- **Open:** the Mac's start-up screen; Linux on Wayland; a typing helper on a Mac; Word, Firefox; Tamil Anjal on Windows;
  stage 4 (languages on our own on-screen keyboard).

## 2026-12-26/27 night - v5.1 (owner asleep: "take ownership ... release a stable one", with the keyboard languages in it)

- **`wifi_tx_panic` was ours** (TESTING.md): the update check destroyed its connection before the HTTPClient that still stops it. 19 of 212 rounds of
  dropped connections stuck or crashed the board, v5.0 10 of 63, now 0 of 180. We had called it Espressif's since v4.7. An early idea, asking the
  router at once after a failure, was dropped: what looked like a 15 s recovery was the board crashing and starting again.
- **D-59**: the router check works from the moment of the join.
- **Found by the release's own runs, all in v5.0 too:** a PowerShell block glued to an option was not looked into (now asked about; 125,000 scrambled texts
  against Windows' own parser: one misread left, see Open); asked to move, the board could be pulled back by a computer still on the old network (half a second).
- **Tests that said yes without looking**, now loud: any crash of the board fails the test it happens in; a board run starts with this checkout's firmware;
  the typing-helper test failed to say it had tested no helper; a release is refused without the evidence (RELEASING.md, The lock).
- **Languages with the final app:** 893 of 893 by a person and 893 of 893 by an AI on the Mac, 893 of 893 in Chrome (five ways) and in Notepad on
  Windows, 20 of 20 each with the Chinese, Japanese and Korean helpers on, 312 of 312 on Linux. Typing 45.3 characters a second, as v5.0.
- **Three tests were wrong, not the product:** the cut at 95 % of a download came too late; a title was measured while the buttons still shrank; one unit test
  held the old wording of a line.
- **The case files (Rev F) are not in this release**: they wait for the owner's last look and a first print (branch `cases-rev-f`).
- **Open:** the PowerShell reader takes `1e+3.Delete()`, a method called on a number written with an exponent, for a program of that name. A number has no
  method that changes anything, and every way on from there (`.GetType().Assembly...`, a command in its brackets) is seen and asked about each time.

# Night log

One entry per night shift (docs/AI_CONTROL_PLAN.md, "Night shifts"). Newest first.
Each says what was built, what was proven and how, what failed, what is next, and
what needs the owner.

## Standing permissions (owner, 2026-12-05)

Granted for night shifts, without asking: **flash the board**, **type on the Mac in
tests** (a test page or a terminal window the shift opens itself; the owner's own
windows are left alone), **use the Windows VM** (needs the SSD), **install dev tools**
(crates, Python packages, Homebrew formulas), and "take full ownership" of the work.

Still off: **pushing** to any remote, spending money, touching routers or the Mac's
network. Commits are local only.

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

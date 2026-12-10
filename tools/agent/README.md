# HID-Fi agent (macOS prototype)

An AI drives the computer HID-Fi is plugged into: eyes from the OS (accessibility, the
window server), hands from the board (a real USB keyboard and mouse). Research and numbers:
`docs/AI_CONTROL_RESEARCH.md`; what each night built: `docs/NIGHT_LOG.md`. The product
version belongs in the Companion (Rust); this is where the ideas are proven first.

## Run it

```bash
python3 tools/agent/broker.py /dev/cu.usbmodemXXXX &      # holds the board's COM port (one open = one restart)
open -a iTerm                                             # the agent's own terminal: one window
claude mcp add hidfi-agent -- python3 "$PWD/tools/agent/mcp_server.py"
```

Or headless, from the HID-Fi folder: `claude -p "..." --mcp-config tools/agent/mcp.example.json` (the server path in it is relative to that folder).

Needs: macOS with the Accessibility permission for the terminal that runs it; pyobjc,
pyserial; iTerm2 for `sh` (a separate app from the Terminal that may run the AI, so the
focus guard can prove where keys go).

## Tools the AI sees (about 3 KB)

| Tool | Does |
|---|---|
| `see` | `front`, `windows`, `elements` (numbered controls), `menu` (the front app's commands, with the board combo for each), `text` (words in the front window, Apple Vision) |
| `sh` | a command typed by the board into the agent's terminal; exact output and exit code back (end markers); stopped with Ctrl+C past its timeout |
| `out` | head / tail / grep of a long `sh` output, never resent whole |
| `key` | a key combo (`see menu` gives them: pressing beats clicking) |
| `click` | element `#id`, visible text, or a point: absolute move, read back, correct, press; says what changed |
| `wait` | until a window appears or closes, text shows, or a file exists - checked here, told once |
| `learn` | save a one-line lesson after a surprise; lessons return in later sessions |
| `do` | one of the board's OS-aware actions |

## Safety, built in

- The board types only while the target window is in front (window server + accessibility,
  read live every time); a watcher stops typing the moment anything else comes forward.
- Nothing is typed or clicked while a person is using the computer (the board's own input
  is not counted as a person).
- The broker's socket is private to this user (a socket others could reach would let them
  type through real hardware).
- Lessons and outputs stay on this computer; scripts print metrics, never screen text.

## Files

| File | |
|---|---|
| `broker.py` | the board's serial port, shared; owner presence |
| `shell.py` | end markers (posix, zsh hooks, PowerShell, cmd) - pure |
| `term.py` | the guarded terminal |
| `hands.py` | guarded keys for any window |
| `aim.py` | closed-loop pointing |
| `mac_ax.py`, `eyes.py` | accessibility and window-server reads |
| `causal.py` | which OS notifications the agent's input caused - pure |
| `effects.py` | what an action changed (windows, panels, dialogs, focus) |
| `ocr.py` | rung 3: text in the front window |
| `baseline_server.py` | the screenshot agent the benchmark compares against |
| `lessons.py` | the lesson store |
| `mcp_server.py` | the tools above, over MCP |

Tests: `tests/unit/test_agent_*.py`, `tests/unit/test_dual_pointer.py`.

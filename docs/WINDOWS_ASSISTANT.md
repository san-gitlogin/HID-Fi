# HID-Fi Assistant for Windows — the owner does two things, then nothing

*Design, 2026-12-07. Owner's brief: "perfect the assistant which can help out instead of asking me to paste
in outputs, or say what I see — take ownership there."*

## What the owner does (once)

1. **Plug the HID-Fi board into the Windows PC** (the one that stays there; the Mac keeps the other).
2. **Open one link on the PC and run what it downloads** — `http://<the Mac's LAN address>:8765/` in any
   browser, served by the Mac only while the setup runs. Windows SmartScreen may ask "Run anyway": that is the
   only click.

Nothing to read back, nothing to paste, nothing to describe. If the PC must stay unlocked for testing, the
assistant says so on its own screen; it never asks a question that needs typing.

## What the assistant does by itself

`hidfi-assistant.exe` (Rust, cross-built on the Mac for x86_64 and aarch64 Windows, signed with the release key
like the Companion) runs a self-test, shows each step on its own window in plain words, and **sends every result
to the Mac** at the address it was downloaded from (baked into the download, with a one-time token):

| step | how it checks | if it fails, it says on screen |
|---|---|---|
| the board is on this PC's USB | the board's serial port by VID/PID and its MAC | "Plug the HID-Fi board into this PC" |
| this PC is paired with the board | `%APPDATA%\HID-Fi Companion\pairing-<MAC>.key` (the Companion's) | "Install HID-Fi Companion and open its Screen tab once" |
| the agent link answers | signed hello (D-20) over the board's own USB serial | "Switch the agent link on in the dashboard" |
| this PC's screen can be read as text | UI Automation: the front window and its controls | (always works on Windows 10/11) |
| keys from the board reach this PC, and land | the board types a check word into the assistant's own window; read back through UI Automation (R12's read-back) | "Unlock the PC" / "Something took the focus" |

The Mac shows the report in its own terminal; the owner sees a green "ready" on the PC.

## After the self-test

The assistant stays running as the **Windows agent server**: the same tools as on the Mac (`see`, `sh` in its
own PowerShell window, `type` with R12's read-back and reactive-field memory, `key`, `menu` via UI Automation,
`click`, `wait`), reachable from the Mac over the home network. Every request is signed (HMAC with a key made
during setup, replay-proof sequence numbers, as D-20), the port listens only on the LAN interface, and the PC's
owner can stop it from its window or the tray at any time.

## What it never does

- never asks the owner to type, paste or describe anything;
- never answers a Windows prompt (UAC, SmartScreen) for the owner — it says what it is waiting for;
- never types outside its own windows during tests; the same safety rules as on the Mac (undo only what it
  made, no quitting the owner's apps, no whole-disk walks).

## Build plan

1. `hidfi-assistant` binary in `companion/crates/hidfi-eyes` (Windows): self-test steps, report sender, own window.
2. The Mac side: `tools/agent/windows_setup.py` — serves the download (with address + token), prints the report.
3. The LAN server: the Backend trait over a signed TCP channel; the Mac's MCP server gets a `windows` target.
4. Proof: the VM runs the self-test up to the keys step (QEMU delivers no board input); the real PC proves the rest.

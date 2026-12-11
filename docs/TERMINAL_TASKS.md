# Terminal tasks: the computer's terminal, from the phone (D-24)

The person picks a task on the dashboard - "Disk space", "Find a file", "Quit an app" - or types a command. The
board opens a terminal on the computer, types the command, and the output and exit code come back to the phone.
Nothing is installed on the computer and no AI is needed: the everyday tasks are a library of exact commands,
one per operating system, in the dashboard.

## How the output comes back

The board is a USB keyboard; it cannot see the screen. But with the agent link on (D-20) its own USB cable also
carries a serial port, and the board knows that port's name from its own USB serial number. So it types the
command inside a wrapper that sends what the command prints to that port:

```sh
# macOS (Terminal) and Linux (bash or zsh) - shown with line breaks; typed as one line
trap : INT; c=$(printf %s '<command in base64>' | base64 -d 2>/dev/null)
{ printf 'HIDFI-OUT <tok>\n'
  if [ "$(printf %s "$c" | wc -c | tr -d ' ')" = <its byte count> ]; then ( zshexit_functions=(); eval "$c" ) 2>&1
  else echo HIDFI-GARBLED; false; fi
  printf 'HIDFI-END <tok> %d\n' $?; } | tee <port>
# then: macOS closes exactly its own Terminal window (by tty) a second after the shell exits; elsewhere: exit
```

```powershell
# Windows: try { find this board's COM port by its serial number; open it (UTF-8); HIDFI-OUT <tok>
#   decode the base64; if its length is right, run it in a child PowerShell (-EncodedCommand) - its exit code
#   is the task's, and its own `exit` cannot end this session - else HIDFI-GARBLED; HIDFI-END <tok> <code>
# } finally { close the port }; exit
```

**Why base64.** The board types fast (2 ms a key). If a computer misses a key, the base64 decodes to something
of the wrong length and nothing runs - a missed key can never turn `rm -rf ~/Downloads/old` into
`rm -rf ~/Downloads`. The board then types it again once at the safe pace (10 ms a key), and keeps that pace
for the session. Only ASCII is typed, so any text works (`echo café`).

`zshexit_functions=()` stops macOS Terminal's zsh from saving the session - and rewriting the person's history
files - when the task's subshell exits (it also printed "Saving session..." into the output). `tee` keeps every
line on the screen too: the person sees exactly what ran and what it said, in the terminal
and on the phone.

## Security

- **Nothing that comes back is executed.** Lines on the link are shown to phones, never parsed as commands.
- **Only the running task's lines count.** `<tok>` is 16 random hex digits made for one task; lines count only
  between that task's `HIDFI-OUT <tok>` and `HIDFI-END <tok> <code>`. A program on the computer cannot put text
  on the phone outside a task the phone asked for. Output is capped (400 lines, 16 kB).
- **Starting a task is a command like any other:** over WiFi it needs the access PIN; the dashboard shows the
  exact command and asks before sending it, and asks again for a task marked dangerous (emptying the trash).
- **What the person types into a task** (a file name, an app name) is checked against a strict pattern (letters,
  numbers, spaces, dots, dashes, underscores) before it goes into the command, so it can never become a
  second command.
- **One task at a time;** Stop types Ctrl+C into the terminal and releases every key.
- An AI on the computer driving the board through the agent link (D-20) cannot start terminal tasks - it has
  its own terminal; `term_run` is not on the link's list.

## What the person sees when it does not work

| Situation | The board says | The dashboard says |
|---|---|---|
| Agent link off | `no_link` | Results come back over the board's USB link - switch on Settings > AI agent link |
| Computer's OS unknown | `os_unknown` | Choose it in Settings > Computer |
| A task already running | `busy` | Another task is still running - wait, or Stop |
| Nothing came back | `no_result` | Is it locked or asleep? Did the terminal open in front? |
| Started, never ended | `timeout` | It may be waiting for a password or a question in the terminal |
| The command failed | `done`, code != 0 | Failed (code N) - and the last line the computer printed |
| Stopped | `stopped` | Ctrl+C was typed into the terminal |

## Measured

- macOS 15.8.1, board 4C39EC, 2026-12-10: `echo ...; sw_vers -productVersion; ls /nonexistent` - three lines and
  exit code 1 back on the board in 9.3 s, Terminal opened by Spotlight and a new window.

## Ask in your own words (D-27)

Claude on the person's own computer, with their own subscription. The board types, as a task above:

```sh
printf '%s' '<instruction + request>' | claude -p --model sonnet --tools=          # macOS / Linux
'<instruction + request>' | claude -p --model sonnet --tools=                     # Windows PowerShell
```

Claude Code (signed in with the person's Claude plan) answers with one command as JSON - `--tools=` gives it no
tools, so it only answers. The answer comes back down the USB cable; the phone shows the command and its reason
and runs it only when the person says so (destructive ones ask twice: Claude's own flag, and HID-Fi's pattern
for rm -r/-f, mkfs, dd, diskpart, format, shutdown, sudo, Remove-Item -Recurse, Format-Volume, kill -9 and the
like). Continue sends Claude what the command printed, so it can take the next step or say it is finished. No
API key, no AI on the board, no internet on the phone. Not installed, not signed in, or the plan's limit: the
phone says which, and the everyday tasks work without any AI.

**Through the HID-Fi Companion (no terminal window).** When a paired Companion is online, the phone asks it
instead: it gets a screen ticket from the board (so an access PIN is needed, as for screen sharing), opens the
Companion's socket and sends `{"t":"ask","prompt":...}`. The Companion runs the same `claude -p --model sonnet
--tools=` itself (it finds Claude Code on PATH or in its installers' places) and answers `{"t":"asked","text",
"code"}` or `{"t":"asked","error":"no_claude"|"busy"|"too_long"|"timeout"}`. Its ticket gate admits only a board
plugged into its own computer, so the answer is about the computer the board types into; a Companion elsewhere,
an older one, or no Companion at all: the request is typed as above.


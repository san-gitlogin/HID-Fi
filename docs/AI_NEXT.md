# The AI tab, next stage: one conversation, HID-Fi's own hands, tasks it remembers

Status: **being built** (2026-12-23): order-of-work item 1 done for macOS and Linux (`hidfi-core/src/policy.rs`), item 2 built
and tested but not yet reachable from the dashboard (`hidfi-stream/src/task.rs`), item 6 done. Prototype: `tools/ai_research/ask_session/`.
The owner's brief: fewer "Allow" taps without less safety; the result on the computer, not as text; tasks done by habit
in one call, changeable and remembered (AUPT); interruptible; the AI asks in a proper place; fewer tokens.

## What was wrong with Ask (D-27, D-28)

- Every step started a new `claude -p` and sent the whole story again; it saw the last 240 characters of each result.
- Whether a command was dangerous was the AI's own word plus a list of bad words, and every step could need a tap.
- Nothing told it that "I want to watch it" ends with the video on the screen.

## The three parts

**1. One live session, HID-Fi's hands only.** One Claude process per task, with a system prompt of about 1 KB and no
tool but HID-Fi's (`run`, `ask`; next: `press`, `see`) over MCP. It keeps its memory of the task. It has no shell of its
own: "elevated permissions" for Claude are not needed and not given.

**2. HID-Fi decides what needs the person, from the command itself** (`policy.py`, 91 cases, from real commands):

| Kind | Examples | What happens |
|---|---|---|
| look | list, read, measure | runs at once |
| show | open a page or an app, volume, media | runs at once |
| change | write, install, settings | one yes for the task |
| danger | delete, end a program, admin rights, send data out | asked every time, the exact command shown |
| never | erase a disk, read saved passwords, switch protection off | refused |

An unknown program is never "only looks". Parts inside `$( )`, backticks, `xargs`, `find -exec`, `sh -c` are judged too.
After a task reads the web, its "change" is asked again: a yes given before does not cover what a page may have talked
the AI into.

**3. Remembered tasks (AUPT).** When a task worked, Claude is called once more to write a recipe: blanks with their
default, steps, and a check after each. HID-Fi runs it alone from then on. Commands look things up again each time, so
"the latest stream" is today's. Values travel as environment variables, never as command text. Every step goes through
the policy at every run. A failed check stops the recipe, and only then is Claude called, with what failed.

## Measured (this Mac, claude-sonnet-5-6, 2026-12-23)

Four requests, twice each, the same policy on both sides; "today" is the current loop re-created in Python.

| | Today | One session |
|---|---|---|
| Tokens sent, 8 runs | 184,320 | 62,406 (-66 %) |
| Cost at API prices | $0.385 | $0.128 (-67 %) |
| Commands put to the person | 32 (2 with "run read-only steps" on) | 0 |
| THE NBX's latest stream, average | 40 s | 16 s |

The speed gain is not universal: on "my wifi feels slow" both took about two minutes (they ran a speed test).

| The stream task, remembered | |
|---|---|
| Learning it, once | $0.026 |
| Each run | 1.1-1.3 s, no AI, no tokens |
| Another channel as the blank (NASA) | its newest stream, 1.2 s |
| A channel that does not exist | stops at the first check, opens nothing |
| A value made to break out of its quotes | does not run |

Limits: one task learned so far, macOS only, small numbers, and opening on the screen was held back in the test.

## What others do (code read 2026-12-23)

- **NVIDIA NOCA** (Apache-2.0): up to 20 actions per call, tied to the screen state they were planned on; tools marked
  read-only in code; a task is "done" only with evidence for each requirement; asking the person is a typed result. It
  works on a separate machine, so it has no answer for a person's own files. Worth taking: evidence before "done".
- **AutoCua** (MIT): drives the person's own computer; notes per app; 40-50 KB of instructions for the Mac agent.
  No recipe replay seen in the files read. Worth taking: notes per app, loaded only when that app is in front.
- Replaying recorded agent runs is an existing research idea (see AI_CONTROL_RESEARCH.md, idea 10). Not claimed as new
  here: what may be is a recipe that re-checks itself and passes a permission policy on every run. A prior-art search
  comes before any such claim.

## Order of work

1. (macOS, Linux done) The policy in Rust, shared by the Companion and the MCP server, with PowerShell and Linux rules of their own.
2. (built; next: the socket to the dashboard) The live session in the Companion; steps, questions and answers streamed to the dashboard; Stop at any moment.
3. The dashboard: a conversation - what it is doing, one "Allow for this task", a question card to type or speak into.
4. Remembered tasks: save, name, run, change, from the dashboard, the phone's Shortcut and voice.
5. The same on Windows, measured in the VM.
6. (done) Toasts redesigned (no coloured edge).

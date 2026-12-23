# The AI stage against what was asked for

The owner's message of 2026-12-23, point by point: what exists, how it was checked, what is still missing. "Real" means
the board 4C39EC, the installed Companion on the owner's Mac and the real Claude.

| Asked for | State | Checked by |
|---|---|---|
| Not "allow, allow, allow"; no loss of security; no more tokens | Done. Reading and opening run at once, ordinary changes need one yes per task, dangerous things ask each time | 398 zsh/bash and 384 PowerShell commands; each reader compared with another parser (shfmt; Windows' own); -66 % tokens in the prototype, eight runs |
| The result on the computer, not as text | Done. "find THE NBX... I want to watch it": 12-37 s, 3-4 commands, usually no tap; the video played | Real: `test_ai_tab_hw.py`, macOS itself says that a video plays |
| AUPT: in one call, remembered, repeated | Done. Once learned it runs with no AI, 1.7-12 s for the stream | Real, and it has to open the same video as the first run |
| Changeable | Done: its values, its name | Scenarios, `tests/talk.rs`, real |
| "Add something more" | Done 2026-12-23: in words, from its page or after a run; update it or keep both | Scenarios, `tests/talk.rs`, real |
| "Turn on my PC, open..., watch" | Built. Not tried on a computer that really sleeps | Scenarios with a modelled computer |
| Interrupted by voice or any click | Done: Stop on every tab, "stop" by voice | Scenarios; the button real, the voice only modelled |
| It asks the person in a proper UI, typed or spoken | Done | Scenarios, `tests/talk.rs` |
| Never "complete" when it is not | Better, not proven for every case. A task is rehearsed twice before it is offered, and has to find what Claude found | `tests/talk.rs`; real, found by comparing the videos |
| A beast in the command line, PowerShell too | macOS done. Windows: rules and remembered tasks proven in the VM, no conversation with the real Claude there | `policy_parser.py`, `recipe_check.py` |
| Notices without the coloured edge | Done | Design rule in the tests |
| Fewer calls and tokens than computer use | Measured on six requests a command can do: 1.1 calls against 5.9, 5,018 tokens against 27,612, 3.7 s against 9.9 s, both always right. Against our own screenshot agent, not another product | `tools/ai_research/versus.py`; docs/AI_NEXT.md |
| An MCP that is universal and lacks nothing | Built 2026-12-23 (D-48): any MCP client gets the judged commands, remembered tasks, keys and the screen, off until switched on. Tried with one real AI app (Claude Code); Cursor and Claude Desktop not tried | `tests/talk.rs`, `companion/tests/door.py` |
| Study NOCA and AutoCua in their code | Done, docs/AI_NEXT.md | |
| Something nobody has | **No claim.** The search for prior art is still to be done | |

## Not covered by any automatic test

- A conversation by voice on a real phone; a real sleeping computer; the real screen picture sent to Claude (only a test
  picture was); Linux with a real board; an app that comes to the front while a long text is typed.
- `tests/board/test_ai_tab_hw.py` needs a board, so it runs by hand before a release, not in CI.

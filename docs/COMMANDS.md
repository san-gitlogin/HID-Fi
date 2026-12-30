# Command reference

Every interface speaks the same JSON. One command in, exactly one JSON object out.

| Transport | How |
|---|---|
| **Serial** | 115200 baud on the **COM** port, one JSON object per line |
| **HTTP** | `POST http://192.168.4.1/api/command` with a JSON body |
| **WebSocket** | port `81`, JSON text frames, plus binary frames for hot paths |

If an access PIN is set, HTTP and WebSocket requests must authenticate.
**Serial never requires a PIN and is never locked out** — that is the deliberate
way back in.

```bash
# serial
echo {"cmd":"status"} > COM13

# http
curl -X POST http://192.168.4.1/api/command \
     -H "Content-Type: application/json" \
     -d '{"cmd":"status"}'
```

---

## Authentication

| Command | Parameters | Notes |
|---|---|---|
| `auth` | `token` | Authenticates this WebSocket client |
| `set_auth` | `token`, `old`, `ap_password` | Sets the PIN; empty string disables it. Over WiFi, the **first** PIN also needs `ap_password`, the board's own WiFi password |
| `ap_password` | — | **USB only.** The board's WiFi name and password: `{"ssid", "password", "open", "generated"}`. Over WiFi it answers `{"status":"error","reply":"usb_only"}` |
| `recovery_exit` | — | Closes recovery mode: `{"status":"ok","reply":"recovery_exit","restart":true}`, then the board restarts into a normal boot. Not in recovery mode: `{"status":"error","reply":"not_in_recovery","message":"Recovery mode is not open"}`. Over WiFi it is gated like any command (access PIN, home-network lock) |
| `factory_reset` | `confirm`, or `proof`; `request` | Erases everything a person set up - the access PIN and every setting, home networks, a custom board WiFi name or password, the vault, macros, saved PCs, paired computers, the auto-update choices - and keeps the board's own name and the WiFi password it made for itself, and the update journal ([FACTORY_RESET.md](FACTORY_RESET.md)). `{"status":"ok","reply":"factory_reset","restart":true}`, then the board restarts as new. `"confirm": true` is required over USB (COM, or recovery mode opened with the pinhole) and over WiFi, where it sits behind the PIN gate like any command; on a link a paired computer opened (`"recovery_kind":"reset"`) it takes `"proof"` instead - HMAC-SHA256 with that computer's pairing key over `factory_reset|<id>|<token>`, one try. `"request"` approves a waiting request from a computer that is not paired. Errors: `confirm_needed`, `bad_proof`, `verifying` / `busy` (an update needs the board), `not_allowed` |
| `factory_reset_decline` | `request` | Declines a waiting factory-reset request: `{"status":"ok","reply":"factory_reset_decline"}`, or `{"status":"error","reply":"no_request"}` |

HTTP requests may instead carry `token` inline in the body of any command.

### Recovery mode: the serial link on the native USB

A board with no COM port (the HID-Fi Dongle) gets the serial link that recovery
needs from **recovery mode** ([RECOVERY_MODE.md](RECOVERY_MODE.md)): hold BOOT for
8 seconds, then let go. At 8 s the board broadcasts
`{"event":"recovery","state":"ready"}` (the light blinks amber three times), or
`{"event":"recovery","state":"refused","why":"verifying"|"busy"}` while an update is
proving itself or installing (red, twice; letting go then does nothing). On release
it restarts once, and its native USB carries a CDC serial link beside HID: same
VID:PID (`303a:1001`), its MAC as the serial number. Lines on that link are
answered exactly as on the COM port (no PIN, USB-only commands allowed) - and
**only** answered: nothing is printed there unasked. The host must raise DTR to get
replies (the board's USB serial only writes to a host that has). The link closes 5
minutes after its last command, on `recovery_exit`, on any reset, or when the board
loses power. Meanwhile `status` says `"recovery": true` and `"recovery_left_s"`
(seconds until it closes); otherwise `"recovery": false`.

A **paired-reset link** is the same link opened without the pinhole, for one job: a
paired computer's signed `POST /api/companion {op:"reset"}` restarts the board with it
for 60 s (`"recovery_kind":"reset"`), and the erase must come down it with `proof`
(see `factory_reset`). That link answers only `status`, `ping`, `factory_reset` and
`recovery_exit`; anything else is `{"status":"error","reply":"not_allowed"}`.
`status` always carries `"fresh"` (no PIN, no home network, no paired computer,
nothing in the vault) and, while a computer that is not paired waits for approval,
`"reset_request": {"name": ..., "left_s": ...}`; the dashboard is also sent
`{"event":"factory_reset_request","name":...,"request":...}`.

**The first PIN over WiFi** (no PIN set yet, `token` not empty) is refused with
`{"status":"error","reply":"ap_password_required","message":...}` unless
`ap_password` matches the board's WiFi password. If the board's WiFi is open, the
first PIN can only be set by a client on that WiFi. Over serial nothing is needed.
Changing an existing PIN works as before, from a signed-in connection.

Wrong PINs are throttled **per device** (by IP address): one free retry, then 5s,
15s, 60s, then 5 minutes per attempt. A locked-out reply carries `retry_in` in
seconds. 20 wrong PINs from the home network within 10 minutes lock the home
network out for 10 minutes; clients of the board's own access point and the USB
cable are never part of that. A WebSocket that has not authenticated within 20
seconds of connecting (while a PIN is set) is closed. See
[SECURITY.md](../SECURITY.md).

---

## Keyboard

| Command | Parameters | Notes |
|---|---|---|
| `type` | `text`, `enter`, `whole` | Types a string; `enter` presses Return afterwards. `whole: true`: all of it or nothing - when a character is on no key, nothing is typed and `error: "not_whole"` says how many (`skipped`); the dashboard then hands the text to the Companion (D-57). Answers at once and types from the board's loop at the typing pace (`type_settings`), so the board answers everything else meanwhile; more text while typing goes after it. The reply's `skipped` counts characters that could not be typed (see below), `queued` the characters still to type (this text included), `cps` the pace. When everything is typed the board sends the event `{"event":"type_done","typed":N,"skipped":N}`. Refused with `error: "too_much"` (and `left`) when it does not fit behind the text still typing, `error: "too_long"` above 4096 bytes. A `press` while text is typing goes after it, in order - never between its letters |
| `type_settings` | `cps`, `rhythm` (both optional) | The typing pace, saved: `cps` 0 (the board's own pace, about 50 a second - the default) or 1 to 60 characters a second; `rhythm` varies each gap by up to 30%, as a person types (only with a pace). A character never takes less than its own keys take (a Unicode entry is longer). Applies to text still typing. Error: `cps is 0 (the board's own pace) or 1 to 60`. Status carries `type_cps`, `type_rhythm`, `typing` (text still typing), `type_left` (characters) and `type_paused` |
| `type_pause` | `on` | Pauses (`true`, the default) or resumes typing - between characters, never with a key down. Reply: `paused`, `left` |
| `type_stop` | - | Stops typing: what is left is not typed, and exactly the keys the typing had down are lifted (a key held by hand stays held). Reply: `dropped` |
| `press` | `keys` | A combo such as `CTRL+SHIFT+ESC`. Names the board does not know are not pressed and come back in `unknown` (the reply is still `ok`) |
| `key_down` | `key` | Holds a key down |
| `key_up` | `key` | Releases it |
| `key_release_all` | — | Releases everything |
| `test_hid` | — | Types `HID_OK` to prove the USB side is alive |
| `kb_layout` | `use`, `places`, `right` (all optional) | Which keyboard layout the computer has, see below. Alone: says it. `use`: `auto` (what the paired Companion reads), `us` (type as on a US keyboard, as before v5.1) or an `id` from `known`. `places: true`: the on-screen keyboard presses places, not letters (games). `right`: the `hash` of a `kb_test` a person saw come out right |
| `kb_test` | — | Types every character of a US keyboard into the window in front, for a person to look at. Reply: `line` (what should be there), `missing` (on no key of that layout), `hash` |
| `set_unicode` | `os` (`mac`/`linux`), `on` | Says that computer is set up for Unicode entry, so emoji and accents are typed for real. Off by default; saved on the board |
| `unicode_test` | `os` (`mac`/`linux`) | Types `é😀` through that OS's Unicode entry whatever the setting, so a person can see whether it works. Refused (`status: error`) for any other OS, and on a computer the board has detected as a different one |

### The computer's keyboard layout (D-56)

A USB keyboard sends key positions; the computer's own layout makes the letters. On a computer that is not set to US the
board presses the position that means the letter **there**: for text, shortcuts, macros, terminal tasks and the on-screen
keyboard. On a US computer, or when nothing is known, not one report differs from v5.0.

```json
{"cmd":"kb_layout"}
{"status":"ok","reply":"kb_layout","layout":"French","layout_from":"auto","layout_ok":false,
 "layout_places":false,"use":"auto","read":"French","known":[{"id":"gb","name":"British"}, ...]}
```

- `layout_from`: `auto` (read by the Companion on this USB cable), `hand` (picked), `hand_other` (picked for another kind
  of computer, so not used), `us` (picked: as before), `none` (nothing known: US). Also in `status` and in the event
  `{"event":"kb_layout",...}`, sent when it changes.
- `layout_ok`: a person saw the test line come out right with exactly this table. Only then passwords (`unlock` with
  `password`, `vault_type`) use it; before, they go out as in v5.0. A saved PC has its own: `pc_save` with `keys`.
- What a layout has no key for is not pressed and said: `reply: "no_key"` for a shortcut or `lock` (never `locked` then),
  `reply: "cannot_type"` for `open`, `term_run` and passwords; `type` counts it in `skipped`, `macro_run` in `incomplete`.
- A text still typing when the layout changes stops between two characters: `type_done` with `stopped: "layout"`, `left`.
- `press` takes `POS_Z` and `POS_SLASH`: the two places the Mac's keyboard assistant asks for, whatever is printed there.

### Text that is not plain English

A USB keyboard sends key positions, never characters, so `type` decodes the
text as UTF-8 and does one of three things with each character:

| Character | What is typed |
|---|---|
| ASCII | The key, exactly as before |
| Phone punctuation - curly quotes, dashes, `…`, non-breaking spaces | The plain ASCII it stands for (`’` → `'`, `—` → `-`, `…` → `...`) |
| Anything else (emoji, accents, other scripts) | Through the host's Unicode entry when `set_unicode` is on for that OS: Option + hex on macOS with *Unicode Hex Input* selected, Ctrl+Shift+U + hex + Space on Linux (IBus/GTK). Otherwise it is skipped, and counted in `skipped` |

Bytes that are not well-formed UTF-8 are skipped and counted - never typed as
keys. The board never uses the macOS sequence on a computer it detected as a
PC (Option is Alt there), nor the Linux one on a detected Mac, even if the OS
is pinned by hand.

```json
{"cmd":"type","text":"what’s 😀"}
{"status":"ok","reply":"typed","length":12,"skipped":1,"enter":false}
```

### Key names

`press` splits on `+`, upper-cases each token, and looks it up. A single character
that is not a known name is pressed literally, so `CTRL+,` and `GUI+.` work. A
literal `+` cannot appear as a token — that is why `PLUS` exists as a name.

**Anything not in this list silently does nothing**, because `press` does not
report unknown keys. `key_down` does validate and will return an error.

| Group | Names |
|---|---|
| Modifiers | `CTRL` `ALT` `SHIFT` `GUI` (`WIN` `CMD` `COMMAND` `SUPER` `META` `OPTION`) |
| Right-hand | `RCTRL` `RSHIFT` `RALT` (`ALTGR`) `RGUI` |
| Editing | `ENTER` `ESC` `TAB` `SPACE` `BACKSPACE` `DELETE` `INSERT` `HOME` `END` `PAGEUP` `PAGEDOWN` `CAPSLOCK` |
| Arrows | `UP` `DOWN` `LEFT` `RIGHT` |
| Function | `F1`–`F12` |
| System | `PRINTSCREEN` (`PRTSC`) `MENU` (`APPS`) `PAUSE` `SCROLLLOCK` `NUMLOCK` |
| Symbols | `PLUS` `MINUS` `EQUALS` |
| Keypad | `KP0`–`KP9` `KPDOT` `KPPLUS` `KPMINUS` `KPSTAR` `KPSLASH` `KPENTER` |

> The keypad names send the **keypad** HID usages, which are different keys from
> the number row. Applications that tell them apart — spreadsheets, CAD, games
> bound to keypad keys — see the difference. A single character like `"5"` always
> means the top-row digit.

> The board types **US-layout ASCII**. On other keyboard layouts symbols and
> passwords will come out wrong. This is the most valuable open problem in the
> project.

---

## Actions - for agents and scripts

Say what to do; the board presses the keys for the computer it is plugged into.
One call, one word, the same on macOS, Windows and Linux (GNOME).

| Command | Parameters | Reply |
|---|---|---|
| `actions` | `os` *(optional)*, `keys: true` *(optional)* | `a`: the action names that work on this computer, space separated (about 730 characters). With `keys`, an object name → combo. `also`: the step verbs. |
| `do` | `a` - an action name; `os` *(optional, to override detection)* | `done` with the `keys` it pressed and the `os`; or `unknown_action`, or `no_equivalent` when that OS has none |
| `open` | `app` - the name as you would type it in the OS's search | `opened`, `via`: `start` (Windows), `spotlight` (macOS) or `overview` (GNOME) |
| `open` | `run` - an exact command or URL | `opened`, `via: run` - Win+R on Windows, Alt+F2 on GNOME (a URL goes through `xdg-open`). `no_equivalent` on macOS, which has no run box |
| `steps` | `s` - an array of 1 to 32 steps | `steps_done` with `done`; or `steps_stopped` with `at` (the step it could not do) and `message` |

Steps, one per array item (an array, so text may contain any character):

| Step | Does |
|---|---|
| `do NAME` | an action, as `do` |
| `open APP` | as `open` with `app` |
| `run LINE` | as `open` with `run` |
| `type TEXT` | types the rest of the line |
| `key COMBO` | presses a combo, as `press` |
| `wait MS` | waits, up to 5000 per step and 10 s per call |
| `click left` / `right` / `middle` | clicks |

```json
{"cmd":"do","a":"screenshot_area"}
{"cmd":"open","app":"Calculator"}
{"cmd":"steps","s":["open Notepad","wait 1500","type Hello from HID-Fi","do save"]}
```

Every action is also a row of the dashboard's shortcut table, with the same keys
(`tests/static` checks it), and is taken from the vendor's own shortcut page.
Opening an app types into a launcher, so it depends on the launcher finding the
name: use the name the OS shows. The whole request must fit in about 900 bytes.
These commands need the access PIN like any other over WiFi.
See [AGENT_CONTROL.md](AGENT_CONTROL.md) for driving the board from an AI agent.

### Terminal tasks (D-24)

The board opens a terminal on the computer, types one command and brings its output and exit code back down
its own USB cable - nothing installed on the computer. Needs the agent link on (Settings > AI agent link): the
output comes back over that USB serial port. Design and security: [TERMINAL_TASKS.md](TERMINAL_TASKS.md).

| Command | Parameters | Reply |
|---|---|---|
| `term_run` | `line` (one line, up to 1500 characters); `title` (shown on phones; default: the start of `line`); `os` (`mac`/`windows`/`linux`; default: the detected computer); `timeout_s` (5-600, default 120); `here` (true: type into the terminal already in front instead of opening one) | `term_run` with `os`, `title`; then events |
| `term_stop` | - | `term_stop` with `stopped` (false when nothing ran); types Ctrl+C into the terminal |

Errors (`reply: term_run`, `status: error`, with `error` and `message`): `bad_line` (empty, too long or more
than one line), `busy` (a task runs - with its `title`), `no_link` (the agent link is off), `os_unknown` (the
board does not know the computer's OS and none was given).

Events, to every connected page (`{"event":"term","phase":...,"title":...}`):

| phase | means | extra |
|---|---|---|
| `typing` | opening the terminal and typing | |
| `typed` | the last key (Enter) has gone out - not when the command was queued (D-31); waiting for the computer. Always before `running` | |
| `running` | the computer started it (its start line arrived) | |
| `out` | output lines, sent together (up to 20, or every 100 ms) | `lines` (an array) |
| `done` | it ended | `code` (its exit code), `lines`, `truncated`, `ms` |
| `retrying` | the fast typing did not arrive whole (the computer said so, or nothing came back): nothing ran; the board types it again once, at the safe pace, in a new window - and slowly for the rest of the session | |
| `garbled` | it arrived changed again: not run | `lines`, `truncated`, `ms` |
| `no_result` | nothing came back in time - no terminal, a locked screen, keys elsewhere | `lines`, `truncated`, `ms` |
| `timeout` | it started but did not end in time (waiting for input?) | as above |
| `stopped` | `term_stop` | as above |

`status` carries `term` (`title`, `phase`, `s`) while one runs. The command is typed fast (1 ms a key on a Mac, 2 ms elsewhere - D-31) in base64
with its byte count; the computer runs it only if it decoded exactly that long, so a missed key can never become
another command - and any text (`echo café`) works, since only ASCII is typed. `char_ms` (1-10) sets the key
timing for one task. Output is capped at 400 lines / 16 kB per task
(more is counted: `truncated`); a line longer than 4096 characters arrives cut, ending "...(line cut)".

```json
{"cmd":"term_run","line":"df -h /","title":"Disk space"}
{"status":"ok","reply":"term_run","os":"mac","title":"Disk space"}
{"event":"term","phase":"out","title":"Disk space","lines":["Filesystem  Size ...","/dev/disk3s1s1  460Gi  ..."]}
{"event":"term","phase":"done","title":"Disk space","code":0,"lines":2,"truncated":false,"ms":8120}
```

---

## Mouse

| Command | Parameters |
|---|---|
| `mouse_move` | `dx`, `dy`, `wheel`, `pan` |
| `mouse_click` | `button` (`left`/`right`/`middle`), `count` |
| `mouse_press` | `button` |
| `mouse_release` | `button` |
| `mouse_scroll` | `amount` |
| `mouse_abs` | `x`, `y` (0-32767 across the screen) — in either pointer mode |
| `agent_link` | `on` | The agent link (D-20): a paired Companion drives the board over the native USB with signed commands. Off by default; changing it restarts the board (it adds a USB serial interface). Switching it **on** over WiFi needs an access PIN set (D-21): otherwise `error`, `reply: "pin_required"`; off is always allowed. Protocol: [AI_CONTROL_RESEARCH.md](AI_CONTROL_RESEARCH.md) section 7, `hid_fi/agent_link.h` |
| `agent_hold` | `on` | Pause (`true`) or resume the AI on the paired computer (D-25), from any phone, with no restart. Pausing releases every key and button at once; while paused the link answers every command but `status` with `error`, `reply: "paused_by_person"`. Not saved (a restart resumes). Event to every page: `{"event":"agent_hold","on":...,"who":...}`. While an AI uses the board, pages get `{"event":"agent_use","who":"<paired computer>","cmd":"<command>"}` at most every 3 s, and `status` carries `agent_active` (the computer's name, for 8 s after its last command), `agent_held`, and while paused `agent_who` |
| `pointer_mode` | `mode` (`relative`/`absolute`); `reboot` is accepted and ignored |

The board has **both pointers at once** (relative first, for BIOS and games; absolute
second), so switching is instant and `mouse_abs` works in either mode (D-19). The mode
only says how the trackpad's relative moves are sent: as relative reports, or as the
board's own absolute cursor. A button held while the next report comes from the other
pointer, or while the mode changes, is released first - never left down. See
[ARCHITECTURE.md](ARCHITECTURE.md).

---

## Media, system and gestures

| Command | Parameters |
|---|---|
| `media` | `key` or `usage` — `volume_up`, `mute`, `play_pause`, `next`, `brightness_up`, … |
| `system` | `action` — `sleep`, `wake`, `power_off` |
| `gesture` | `name` — `switch_app`, `task_view`, `desktop_left`, `back`, `zoom_in`, … or `keys` |
| `presenter` | `action` — `next`, `prev`, `start`, `end`, `black`, `white` |

### Waking a sleeping host

A sleeping PC **suspends the USB bus and reads nothing** — no keystroke, click or
System Wake usage reaches it. The firmware calls TinyUSB's `tud_remote_wakeup()`
before input whenever it sees the bus suspended.

That only works if the host armed the device as a wake source, so
`{"cmd":"system","action":"wake"}` reports both:

```json
{ "reply": "system_sent", "action": "wake",
  "was_suspended": true, "remote_wakeup": false }
```

`remote_wakeup: false` while `was_suspended: true` means the host refused. Enable
*Allow this device to wake the computer* on the HID keyboard in Device Manager,
and USB wake in the BIOS.

Note also that if the host cuts VBUS while asleep, the board loses power entirely.
Power the COM port separately if you need the dashboard to stay up.

---

## Session

| Command | Parameters | Notes |
|---|---|---|
| `unlock` | `password` **or** `profile`, `ctrl_alt_del`, `force` | Types the password and presses Enter |
| `lock` | `force` | `Win+L` on a PC, `Ctrl+Cmd+Q` on a Mac (see `set_host_os`) |
| `set_lock_state` | `state` | Tells the board what it should believe |
| `wiggle` | `mode`, `amplitude`, `interval_ms` | Net-zero cursor jiggle |
| `wiggle_stop` | — | |

`unlock` with `ctrl_alt_del: false` works on macOS — Ctrl+Alt+Del is Windows only.

### Saved PC passwords

| Command | Parameters | Notes |
|---|---|---|
| `pc_save` | `name`, `password`, `slot`, `os`, `keys` | **Refused unless an access PIN is set**. `keys`: the layout its sign-in screen has - `here` keeps the one in use now (refused with `layout_not_tested` until `kb_layout` says `layout_ok`), `us` is as before; left out keeps what was saved. `pc_list` says it as `keys` |
| `pc_list` | — | Returns **names and OS only**, never passwords |
| `pc_delete` | `slot` | |

There is deliberately **no command that reads a password back**. `unlock` takes a
slot number and the board does the lookup itself.

> A **macro is not a secret store.** `macro_get` returns every step verbatim so
> the dashboard can edit them, and it is ungated over serial — a `type` step
> holding your password is readable by anyone with the cable. Use a PC slot or
> the password vault instead. See [SECURITY.md](../SECURITY.md).

Each slot carries the OS of **that** computer, which is not necessarily the one
attached now — a Mac login window is woken with a jiggle and a Shift, a PC with
Esc, and Esc on a Mac collapses the password field. `unlock` uses the slot's OS
when one is stored and falls back to detection when it is not.

- `os` is `mac` \| `windows` \| `linux` \| `auto`. Omit it on a new slot and the
  board stores whatever it is currently plugged into; omit it when editing and
  the stored value is kept. `auto` means "follow the attached computer".
- Passing an occupied `slot` **edits** it. `password` may then be omitted, which
  keeps the stored one — that is what lets the dashboard rename a PC or change
  its OS without being able to show the password back.

### Password vault

Secrets the board types for you. Twelve slots, each holding a purpose, a kind
(`password` or `pin`) and the secret itself — any length up to 128 characters, so
a PIN is not assumed to be four digits or even digits.

| Command | Parameters | Notes |
|---|---|---|
| `vault_list` | — | Purpose and kind only. Never the secret, and not its length |
| `vault_save` | `label`, `type`, `secret`, `slot` | Creates or edits. Refused unless an access PIN is set |
| `vault_get` | `slot`, **`pin`** | The one command that returns a secret |
| `vault_type` | `slot`, **`pin`**, `enter` | Types it on the host |
| `vault_delete` | `slot` | |
| `vault_pin` | `pin` **or** `access`, `new_pin` | Sets, changes or resets the vault's own PIN |
| `vault_wipe` | — | Destroys everything. **Not** gated |

**The two commands in bold need the PIN in that request, on every transport
including USB serial.** They are the only ways a secret leaves the board, and
they are the single exception to serial being ungated: serial is open so the
board can be recovered, not so it can be read. There is no session — typing a
stored secret asks again every time, because the keystrokes *are* the secret and
the board cannot see which window they land in.

Saving, renaming and deleting are **not** gated by the vault PIN. None of them
discloses anything, and asking for a PIN to store a password nobody can read
back buys nothing. Tampering is the accepted price; disclosure is not.

- The gate is the **vault PIN** when one is set, and the **access PIN**
  otherwise. Wrong guesses share the same escalating lockout as the access PIN,
  on their own counter, and it applies on serial too.
- `vault_save` on an occupied slot edits it; omit `secret` to keep the stored
  one. The dashboard is never given a secret to put back in the field. A
  `type:"pin"` entry is refused if the secret is not all digits.
- `vault_pin` takes **either** `pin` (the current vault PIN — changes it and
  keeps the entries) **or** `access` (the access PIN — a *reset*, which **erases
  the vault**). Without that second rule the access PIN would silently be a way
  to read everything and the separate PIN would be decorative. `new_pin` is four
  digits, or empty to go back to using the access PIN.
- `vault_wipe` is deliberately ungated. Destroying a secret reveals nothing, and
  it is the way back from a forgotten vault PIN.
- **`set_auth` erases the vault** unless you prove you knew the old PIN by
  passing `old`, or a separate vault PIN is in force. That is what stops ungated
  serial `set_auth` from being a way in. The dashboard passes `old` for you, so
  an ordinary PIN change keeps everything.

```json
{"cmd":"vault_get","slot":0,"pin":"1234"}
{"status":"ok","reply":"vault_secret","slot":0,"label":"Netflix","type":"pin","secret":"…"}
```

Denials come back as `vault_denied` (wrong or missing PIN), `vault_locked` (no
access PIN set, or too many wrong guesses — with `retry_in`).

### Screen sharing (companion app)

The companion app on a computer streams that computer's screen straight to the
dashboard. The board never carries the video. It pairs the computer, remembers
where its app is listening, and hands a signed-in dashboard a short-lived ticket.
Protocol and reasons: [companion/DESIGN.md](../companion/DESIGN.md).

**Nothing here works without an access PIN.** No PIN, no pairing, no tickets.

| Command | Parameters | Notes |
|---|---|---|
| `companion_list` | — | `paired`: `id`, `name`, `online`, and `ip`, `port`, `seen_s` once it has checked in. `pending`: `id`, `name`, `state`, `ip`. Never a key |
| `companion_pair` | `id`, `code` | Without `code`: approve a request (`state: "confirm"`). With `code`: the six digits the computer shows (`state: "paired"`). Three wrong codes end the attempt |
| `companion_unpair` | `id` | Also drops a pending request. `removed` says whether there was anything |
| `wol` | `id` (optional; every computer the board knows when left out) | D-35: sends a Wake-on-LAN magic packet (UDP broadcast on the board's home network, ports 9 and 7, three times) to a paired computer whose MAC the board learned when its Companion ran right on that network (`companion_list` says `wake`). Wakes a computer that is asleep and allows it - WiFi needs Wake on WLAN; most laptops cannot be switched on from shut down. Errors: not on a home network; no computer learned yet. Reply: `sent`, `names` |
| `screen_ticket` | `id` | `ip`, `port`, `fp`, `tn`, `vn`, `ticket`: where to connect and the proof to show. **Refused over serial** (`wifi_only`) |

`id` is 32 lowercase hex digits. Refusals carry `reply`: `bad_request`,
`pin_required`, `not_found`, `not_ready`, `wrong_code` (with `tries_left`),
`aborted`, `full` (four computers already), `pc_offline`, `wifi_only`, `failed`.

`set_auth` replies `pairings_wiped`. A PIN set without proving the old one
removes every paired computer, the same rule as the vault.

`status` carries counts only: `comp_paired`, `comp_online`, `comp_pending`. The
board pushes `{"event":"companion_pending","name":...}` when a computer asks to
pair, and `{"event":"companion_online","name":...}` when a paired one comes back.

#### `POST /api/companion`: the app's endpoint

The app never uses `/api/command` or the WebSocket. Three board features count
WebSocket clients, and a resident app would break them: releasing held keys on
the last disconnect, radio sleep, and AP auto-off. The app sends one JSON object
per request, `op` plus fields, at most 768 bytes, and 25 requests per 5 s per
address. It is authenticated by the pairing key, so the PIN and LAN gates are
not involved; with no access PIN set, every op answers `403 pin_required`.

| `op` | Fields | Reply |
|---|---|---|
| `hello` | `v` (1), `id`, `name` (≤ 32 bytes), `a_pub`, `commit` | `state`, plus `b_pub`, `n_b` in `confirm` |
| `state` | `id` | `state`: `none`, `pending`, `confirm`, `code_shown`, `paired`, `aborted` |
| `reveal` | `id`, `n_a` | `state: "code_shown"`, or `bad_mac` if it breaks the commitment |
| `chal` | `id` | `chal`: single use, 30 s |
| `beat` | `id`, `port`, `fp`, `tn`, `chal`, `mac`, optional `via` (this computer's own address toward the board; when it differs from the request's source the computer is behind another router and does not anchor the board's network - DECISIONS.md D-10) | `{"status":"ok"}`. The board records the request's source address, never a claimed one |

HTTP status and `reply` on refusal: `400 bad_request`, `400 unsupported`,
`403 pin_required`, `404 unknown_pc`, `409 not_ready`, `401 stale_chal`,
`401 bad_mac`, `413 bad_request`, `429 rate_limited` (with `retry_ms`), `503 full`.

### Host OS

The board works out whether it is plugged into a Mac or a PC by **watching how the
host enumerates it**, without typing anything.

> **Known limitation:** the current signal does not separate macOS from Windows,
> so a Mac reports as `windows` and must be pinned with `set_host_os`. The
> `usb_*` counters below are the raw evidence, reported so the discriminator can
> be chosen from measurements.

Detection re-runs every time the USB bus drops and comes back, so moving the
board from a Mac to a PC is picked up without a reboot.

| Command | Parameters | Notes |
|---|---|---|
| `set_host_os` | `os` — `mac` \| `windows` \| `linux` \| `auto` | Pins the OS (persisted) or, with `auto`, clears the override and re-arms detection |

`status` reports the current answer:

```json
{ "host_os": "mac", "host_os_source": "auto", "host_os_detected": "mac",
  "detect_phase": "settled", "usb_str_reqs": 9, "usb_str_rereads": 4,
  "usb_str_paired": 3, "usb_str_seen": 4,
  "usb_str_seq": "0,0,1,1,2,2,3,3,4,0,0,0,0,0,0,0",
  "usb_set_idle": 1, "usb_ctrl_reqs": 1, "usb_led_reports": 0 }
```

Three more fields say **what kind of host** is talking, not which OS (passive, like the rest;
docs/AI_CONTROL_RESEARCH.md idea 5):

| Field | Meaning |
|---|---|
| `usb_protocol` | The HID protocol the host last selected: `boot` (what BIOS/UEFI keyboard drivers ask for), `report` (what operating systems ask for), or `none` (no SET_PROTOCOL since power-on) |
| `usb_idle_rate` | The last SET_IDLE rate in 4 ms units (`0`: report only on change), `-1` if none |
| `usb_proto_log` | The last eight SET_PROTOCOL requests, oldest first, as `millis:b` or `millis:r` - a restart reads as boot, then report a few seconds later: firmware, then the OS |

`host_os_source` is one of:

| Value | Meaning |
|---|---|
| `auto` | Decided from how the host enumerated the board |
| `manual` | Pinned with `set_host_os` |
| `pending` | A host is connected but the decision window has not closed yet |
| `undetermined` | The host enumerated but sent nothing recognisable — pick an OS by hand |

`host_os_detected` is what detection concluded **regardless of any manual pin**,
so the dashboard can warn you that a pin left over from another computer no
longer matches the one attached. The `usb_*` counters are the raw evidence behind
the verdict, which is what makes a detection argument settleable instead of
guesswork. `usb_str_rereads` is the discriminator: macOS reads each descriptor
string twice, two bytes then the whole thing, so the same index arrives back to
back, and at least half of its requests are repeats. Windows does it
occasionally — measured on Windows 11, 11 requests of which 2 were repeats — so
the verdict is the *ratio*, not the count. A host also reads as a Mac when at
least three different strings came in back-to-back pairs and pairs make up three
quarters of the strings it read (`usb_str_paired` of `usb_str_seen`; the
language table, index 0, is not a string): macOS 15.6 reads `2,2,1,1,3,3,4,4,0`,
which is every string in pairs but 4 repeats of 9, just under half. The rule
and its tests: `hid_fi/host_detect.h`, `tests/unit/test_host_detect.py`. Unfilled
slots in `usb_str_seq` read as 0. `usb_str_seq` is the raw sequence of
indices the host asked for, oldest first, so a wrong verdict can be diagnosed
from the phone.

Detection **cannot tell Linux from Windows** — they enumerate identically — so a
Linux host reads as `windows` until you pin it. A `host_os` event is also pushed
to WebSocket clients the moment it settles, so the dashboard reskins without
waiting for its next poll.

---

## Configuration

| Command | Parameters | Notes |
|---|---|---|
| `ap_configure` | `ssid`, `password`, `open` | Restarts the access point 300 ms after replying |
| `wifi_configure` | `ssid`, `password`, `ip`, `gateway`, `subnet`, `dns` | Returns immediately, joins in the background |
| `wifi_status` / `wifi_disconnect` | — | |
| `power_mode` | `mode`, `ap_auto_off` | `performance` \| `balanced` \| `saver` |
| `gamepad_enable` | `on`, `reboot` | Adds or removes the controller device |
| `gamepad` | `lx`, `ly`, `rx`, `ry`, `hat`, `buttons` | |
| `ui_save` / `ui_get` | `data` | Dashboard layout, stored on the board |
| `macro_save` / `macro_get` / `macro_list` / `macro_run` / `macro_delete` | `slot`, `name`, `steps` | 32 slots (0-31); a macro up to 1000 characters and its name up to 40, 4000 in all. Steps are `key`, `text`, `delay`, `click` in any case; a line with no verb is typed as it is. Refused, with a message, when the board's storage would drop below its reserve |
| `set_verbose` | `on` | Echo every source to serial |
| `storage_info` | — | What is kept in the board's permanent memory |
| `clients` | — | Everything currently joined to the access point |
| `led_set` / `led_blink` / `led_status` | `color` | **Does nothing unless the board's RGB pads are bridged** |

`ap_configure` treats the password three ways, and the difference matters:

| You send | What happens |
|---|---|
| `"password":"something"` | That becomes the new password (8+ characters) |
| `"open":true` | The password is **removed** and the network becomes open |
| neither | The current password is **kept** |

An omitted password used to silently open the network. It no longer does — taking
security off is now something you have to ask for explicitly.

The restart is deferred slightly so the reply reaches the client before the
network it arrived on disappears.

### SSID rules

An SSID is arbitrary bytes on the wire, so **emoji and accented characters work**.
The limit that matters is **32 bytes, not 32 characters** — one emoji uses four of
them, so `HomeWiFi` (8 bytes) and four emoji (16 bytes) are very different
lengths from the radio's point of view. The dashboard shows a live byte count.

Rejected with a clear message:

| Condition | Why |
|---|---|
| over 32 bytes | 802.11 caps the field |
| invalid UTF-8 | would render as garbage on every device that sees it, and would corrupt this board's JSON |
| control characters | no device can display or retype them |
| password 1–7 characters | WPA2 minimum is 8 |
| password over 63 bytes | WPA2 maximum |

### Joining a network

`wifi_configure` does **not** wait for the join. It saves the credentials, starts
the attempt and replies at once:

```json
{"status":"ok","reply":"wifi_connecting","phase":"connecting",
 "ip_mode":"static","timeout_ms":15000,"ap_still_active":true}
```

Poll `wifi_status` to follow it. `sta_phase` moves through `connecting` to either
`online` or `failed`, and `sta_error` carries a plain-language reason. The access
point stays up throughout, so a failed join can never lock you out.

Static addressing is optional. `ip` and `gateway` are both required if either is
given; `subnet` defaults to `255.255.255.0` and `dns` to the gateway.

Nothing on the ESP32 can detect that a static address is already taken — a static
client never asks anyone's permission, so there is no server to refuse it. Two
things are checked instead:

- after association, the address actually held is compared with the one asked for,
  which catches a router that overrides it
- on timeout the board retries once on DHCP, which catches a duplicate or
  out-of-subnet address

`sta_ip_mode` reports which happened: `static`, `dhcp` or `dhcp_fallback`.

### Saved networks

The board remembers up to five networks, most recently used first. It joins the
one an owner device uses it over - a dashboard signed in over the home network, or
the paired Companion, which ranks first - while that one is workable (-85 dBm or
better). Otherwise, and on a board nobody has used over a network yet, it joins the
strongest in range. Saved networks on one subnet (a router and its extender) count
as one network, so the strongest of those wins. The rules and why:
[DECISIONS.md](DECISIONS.md) D-02.

| Command | Parameters | Reply |
|---|---|---|
| `wifi_configure` | `ssid`, `password`, optional fixed IP | adds the network (or updates it) at the front and joins it. With five saved, the oldest is forgotten |
| `wifi_networks` | - | `networks`: `ssid`, `proven` (has worked), `static`, `current` (connected now), `refused` (wrong password - enter it again), `password_changed` (it has worked, but its router refuses the saved password now - enter the new one; the board never moves to it meanwhile, DECISIONS.md D-08), `used` (an owner device reached the board over it), `computer` (the paired computer did), `preferred` (the one the board joins first), `router_known` (which router it is behind is learned - two networks on one subnet are told apart by it, DECISIONS.md D-16; the address itself is never given). Never a password. `max`: 5 |
| `wifi_forget` | `ssid` | `wifi_forgotten` with `left`. Forgetting the connected one leaves it, and the board looks for another |
| `net_here` | - | A page opened by address that can reach the board's `.local` name too: it is right on the board's network and counts as using it (DECISIONS.md D-10). `auth` also takes `host`, the page's own address bar - the board's `.local` name counts at once |
| `wifi_prefer` | `ssid`, optional `now`, `force` | `wifi_prefer` with `on_it`. With `now` while someone else is using the board right on its network: `busy: true` and `using`, nothing changed - `force: true` moves anyway. Makes it the preferred network, ranked as the paired computer's would be. The board moves there when nobody is using it on the network it is on, or with `now: true` 3 s after it answers (the answer first: a reply after the move never arrived - D-14) |
| `wifi_disconnect` | - | forgets every saved network |

`status` adds `sta_known` (how many are saved), `sta_away` (none of them in
range) and `sta_scans`.

| Situation | What the board does |
|---|---|
| Not on a network | scans (about 2 s), then joins the strongest saved network it can see |
| None of them in range | scans every 30 s for ten minutes, then every two minutes, so its own WiFi stays smooth; every fourth round tries the most recent proven network unseen, for hidden networks |
| A new network's password is refused | not tried again until it is re-entered; the others still are |
| A new network fails for another reason | rests for five minutes; a network that has worked is preferred meanwhile |
| Upgrading from v3.10 | its one saved network becomes the first entry, still proven. The v3.10 settings keep mirroring the first entry, so a downgrade still finds it |

### Staying on the network

Once a network has worked (the board remembers that), the board never gives up
on it. Whenever it is saved and the board is not on it, the board rejoins: one
second after a drop, then backing off to every 30 seconds, for as long as it
takes. The core library's own auto-reconnect is switched off so only one thing
drives the radio.

| What happens | What the board does |
|---|---|
| the router drops the board | rejoins within seconds; `sta_drops` counts it |
| the router is off for a while | keeps its own WiFi up, `sta_phase` is `reconnecting`, rejoins within 30 s of the router coming back |
| the board starts before the router | keeps trying from boot - it no longer gives up after the first attempt |
| the router gives it a new address | `sta_prev_ip` and `sta_ip_changes` say so, an `sta_online` event announces it, mDNS moves to the new address |
| the access point was switched off to save power | it comes back 20 s after the home network goes, so the board is always reachable |
| the saved password stops working | after three refusals it asks every 5 minutes instead, and says so in `sta_error` |
| a new network's password is wrong | stops and says so: nothing to keep trying |

`status` carries the record:

| Field | Meaning |
|---|---|
| `sta_last_ip` | the last address held, kept while offline and across restarts |
| `sta_prev_ip` | the address before that, once it changed |
| `sta_ip_changes` / `sta_drops` | since the board started |
| `radio_joins` / `radio_drops` | real joins and disconnects since the board started: a rehearsal (`net_sim`, `net_fault`) moves the board in its logic only while the radio stays on the real network (DECISIONS.md D-17), so it adds none - the tests check that |
| `link_armed` | D-29: the router has answered a ping since the board joined, or is known to answer from an earlier join (D-59) - only then can the check below rejoin |
| `link_heals` | rejoins since the board started because the network stopped carrying packets: three pings to the router in a row went unanswered (about 15 s) while the WiFi said it was up |
| `sta_down_s` | seconds without the home network, while it is away |
| `sta_retry_in_s` | seconds to the next attempt |
| `sta_reason` | why the router let the board go, e.g. `BEACON_TIMEOUT` (router gone) or `AUTH_FAIL` |
| `wifi_preferred` | the saved network the board joins first, `""` while nobody has used it over one |
| `wifi_choice` | why it is on this network: `preferred`, `strongest`, `coming_home`, `looking` or `roaming` (a stronger access point of the same network); `""` while offline |
| `comp_routed` | the paired computer reaches the board through another router (its `via` address is not the one the request came from), so it does not anchor the board's network |

Pushed to every open dashboard: `{"event":"sta_online","ip":...,"changed":true,"prev_ip":...,"mdns":...}`
when the board is back (or at a new address), and `{"event":"ap_restored","why":"home network lost"}`.

While online, the board checks every 2 minutes whether to move, and only when
there is something to decide:
- **Coming home:** it is off the preferred network, and that network is workable.
- **Looking:** it is on a network nobody has used, nobody came within 5 minutes,
  and another saved network it has not tried since starting is in range.

It never moves while an owner device is using it. Before leaving it pushes
`{"event":"wifi_moving","from":...,"to":...,"why":"coming_home"|"looking"}`.

**Finding the board after its address changed.** It always answers at
`http://esp-hid-XXXXXX.local/` (shown in Settings - bookmark that), it advertises
`_hidfi._tcp` so `python3 tools/hidfi.py find` lists it, its own WiFi is at
`http://192.168.4.1/`, and over USB `status` has `wifi_ip`. To keep the same
address, reserve it on your router for the MAC in Settings (`mac`). The board
cannot ask for its old address back after a restart: that option is compiled out
of the ESP32 core it is built on.

**Internet on the board's own WiFi.** A phone on the board's WiFi has no internet.
`{"cmd":"internet_share","on":true}` shares the home connection with it (NAPT),
and hands out the home network's DNS server so names resolve. It is off by default
and stored. Turning it on over WiFi needs an access PIN (`pin_required`
otherwise), because anything on the board's WiFi can then reach your home
network. It is active only while the board is on its home network
(`ap_share_active` in `status`; `waiting_for` in the reply says what it waits
for), stops during an outage, and resumes by itself. Phones already on the
board's WiFi must rejoin to receive the DNS server. The better habit is usually
to stay on the home WiFi and open the board by its address.

**Rehearsing it.** `net_fault` (USB only - refused over WiFi with `usb_only`)
makes the board behave as if the router misbehaved, without touching the router.
`tests/board/test_home_network.py` uses it.

| `kind` | Staged |
|---|---|
| `drop` | the router lets the board go |
| `vanish` with `s` (5-600) | the network is gone for `s` seconds; with `ssid`, only that saved network (another one can stay in range); with `at_boot: true` the board restarts as if the router were off when it started |
| `ap_off` | the access point switched off, as auto-off does |
| `ip_was` with `ip` | the board believes it last held `ip`, so the next join is a change |
| `clear` | ends a staged fault now |

**Is the network carrying packets (D-29).** Once a minute, while joined, the board
pings its router (on its own task, never the input path). After the router has
answered once, three misses in a row make it leave the network and join it again,
printing `[NET] The network stopped answering ...` and sending
`{"event":"wifi_rejoin","why":"no_answer"}`. If that rejoin does not help - three
more pings unanswered, or the board not back on the network a minute later - it
restarts (`[NET] Still ... - restarting the board`), never while a phone is
connected. A router that never answers ping never causes either. `{"cmd":"link_check"}` returns `armed`, `misses`, `heals`, `fast`,
`deaf`. Tests only, USB only (`usb_only` over WiFi), forgotten at a restart:
`"fast":true` asks every 3 s (retries 1 s, back within 20 s), `"deaf_s":30` counts every answer as lost
for 30 s.

**HID-Fi Mini (from v6.0).** A board can be the Core of a home of small battery boards (Minis) that speak to it
over ESP-NOW. The home's key and its book come over the USB cable, as `HFM ...` lines, never over WiFi. A board without a home
starts nothing of it.

`{"cmd":"mini_status"}` returns `possible` (the flash has room for it), `running`, `home`, `core`, `radio`, `channel`, `nodes` (Minis
in the book), `there` (heard lately), `entries`, `unsaved` (the book is not in flash yet: it waits until nobody types), `saves`, `acts`,
`refused`, `keys` / `keys_late` / `keys_unknown` (shortcuts a Mini's button pressed, dropped after 3 s because a text was typing, refused
because no such key exists) and some measurements. Counts only: never a key or a name. `lines` / `ears` are the computers on the WiFi line and those
that take sound, `sound` / `sound_lost` / `nobody` pieces handed on, dropped, and calls nobody was there to hear. `sent_lost`: packets to Minis that nobody confirmed; `pieces` / `pieces_lost`: those of a new version (D-72).
The Core of a home (only that) listens on TCP 8786 for a computer of the same home: the home's book and the Minis' voices, every
message sealed with the home's key. Nobody can be paired over it; who proves nothing is sent away after 5 s. `{"cmd":"mini_leave"}` (USB only) makes the board belong to no
home; a factory reset does the same. Shortcuts also know `F13` to `F24` now: no ordinary keyboard has them, so they are free.

For the dashboard (the Minis icon in the top bar; behind the PIN like everything else): `{"cmd":"mini_list","from":1}` returns `home` and, on the
Core of a home, `core`, `total`, `unsaved`, `blind` (all went silent at once: this board's own radio), `next` when there are more than six,
and `nodes`: `node`, `name`, `room`, `is` (`there`, `silent` after 35 s, `away` after 65 s, `unknown`), `ago` in seconds, `things` (`no`,
`kind`, `name`, `value`, `from`, `to`, `step`, `scale`, `unit` 1 percent 2 degrees C, `set` when it can be worked, `danger` 2 or 3; a button: `keys`
and the `core` that presses them), `hears` while somebody speaks to it, `works` while that is worked on, `v` its program's version,
`back` when it tried a new program three times and went back. The first page also has `program` while a computer has brought one (`is` 1 coming,
2 here and nobody needs it, 3 going out; `v` its version), `computers`
(how many listen now), `phrases` (sentences this board understands alone) and `did`, what became of the last orders: `id`, `node`, `thing`,
`ok`, `why` (0 done, 1 no such thing, 2 not allowed, 3 wants a yes, 4 only by hand, 103 not known, 104 not sent).
`{"cmd":"mini_set","node":1,"thing":1,"value":100}` works a lamp or a switch by hand (`"yes":true` after asking, for `danger` 2 and 3) and
returns the order's `id`: done is only what the thing itself has said, in `did`. `{"cmd":"mini_name","node":1,"name":"...","room":"..."}`,
`{"cmd":"mini_key","node":1,"button":2,"keys":"CTRL+M"}` (empty: nothing any more; always this board's computer) and
`{"cmd":"mini_remove","node":1}` change the home's book. Any of them may answer `busy` for a few milliseconds: ask again. `status` has
`minis` (how many) and `minis_there` only on the Core of a home.

**Rehearsing other networks.** `net_sim` (USB only, `usb_only` over WiFi) puts
made-up networks into the board's scans, so the choices of DECISIONS.md D-02
and D-10 run on the real board with no second router and nobody walking about.
`tests/board/test_networks_rehearsed.py` and `test_reach_by_name_live.py` use
it. A made-up network is joined over the real network the board was on when
the rehearsal began (the `carrier`), and counts as a network of its own (its own
subnet) unless `same_net` says it is the same network, like an extender.
`net_fault` `drop` is rehearsed the same way; with `"radio": true` it is a real disconnect
(counted in `radio_drops`) - only for `tests/board/test_real_router.py`, opt-in and spaced.
`other_router` puts it on the carrier's subnet behind another router - two homes on
one default subnet, which are two networks (DECISIONS.md D-16). Memory
only: a restart ends it, except the one it asks for itself.

```json
{"cmd":"net_sim","nets":[{"ssid":"HIDFI-SIM-B","rssi":-45,"same_net":false}],"owners":"HIDFI-SIM-B","speed":15}
{"cmd":"net_sim"}
{"cmd":"net_sim","off":true}
```

| Field | Staged |
|---|---|
| `nets` | up to 4 made-up networks with their strength; one with the carrier's own name is another access point of it. A made-up network left out is gone: on it, the board drops off |
| `owners` | the network the owner's devices are on; elsewhere they do not count, as if behind another router. `""` where they really are, `"-"` nowhere |
| `hide` | a real network the scans no longer see |
| `shut` | one that is seen and lets nobody in, as an extender that hangs |
| `link_rssi` | the strength the board reads for its own link (0: the real one) |
| `speed` | 1-60: the 5-minute and 2-minute timers run that much faster |
| `restart` | `true` restarts the board and keeps the rehearsal |

With no field it only answers how things stand: `on`, `carrier`, `network` (the
saved network the board thinks it is on), and the fields above.

### Board name

```json
{"cmd":"board_name","name":"Studio"}
{"cmd":"board_name","name":""}
{"cmd":"board_name"}
```

A name people recognise, shown by the dashboard (sidebar and browser tab), HID-Fi Companion and phones.
Up to 32 bytes of UTF-8 (fewer letters with emoji or accents), one line, no control characters; leading and
trailing spaces are dropped; `""` clears it. Saved in `hid_cfg` (`bname`); a factory reset clears it. The WiFi and
`.local` names do not change. Over WiFi it needs the PIN like every setting. Without `name` it only reports it.
Reply: `{"status":"ok","reply":"board_name","name":"Studio"}`; a name it cannot take:
`{"status":"error","reply":"bad_name","message":"..."}`. `status` carries it as `"name"` (`""` until named).

A paired computer names it without the PIN through its own channel (`op":"name"`, `name_hex` = the name's UTF-8 as
hex, proved with `name|<id>|<name_hex>|<chal>` under the pairing key) - the same trust as moving the board to the
computer's network.

### Power

```json
{"cmd":"power_mode","mode":"balanced"}
{"cmd":"power_mode","ap_auto_off":true}
```

| Mode | Radio | Effect |
|---|---|---|
| `performance` | always awake | Lowest latency, ~100-120 mA |
| `balanced` *(default)* | awake while a client is connected | No felt difference, sleeps when idle |
| `saver` | always asleep | ~30-40 mA, visible pointer stutter |

`ap_auto_off` stops the access point once the board is on a home network and
nobody has used the AP for ten minutes. This is where the real saving is, because
an access point beacons whether or not anyone is listening — and it removes a way
in. **Holding BOOT for two seconds always brings it back.**

CPU frequency scaling is deliberately not offered. It saves far less than the
radio does and it changes the clock the UART is derived from, which would put the
serial link at risk for a few milliamps.

---

## Scanning

`GET /api/scan` starts an asynchronous scan and returns straight away:

```json
{"status":"ok","reply":"scan","scanning":true}
```

Keep asking until `scanning` is `false`, then read `networks`. Calling it again
after results are returned starts a fresh scan. If a join is in flight the reply
carries `"busy":true` rather than disturbing the association.

---

## Status

`{"cmd":"echo","data":"..."}` answers `{"reply":"echo","data":"...","length":N}` with
the same text back - a round-trip check for a transport.

`{"cmd":"status"}` returns everything:

```json
{
  "firmware": "hid_fi_v3.6",
  "recovery": false,
  "uptime_sec": 412,
  "reset_reason": "power_on",
  "free_heap": 200932,
  "heap_floor": 188104,
  "heap_low": false,
  "temp_c": 47.5,
  "temp_peak_c": 49.2,
  "temp_us_max": 41,
  "temp_off": "",
  "hid_ready": true,
  "usb_mounted": true,
  "usb_suspended": false,
  "power_mode": "balanced",
  "radio_awake": true,
  "ap_auto_off": false,
  "ap_running": true,
  "lan_exposed": false,
  "sta_phase": "online",
  "sta_ip_mode": "static",
  "sta_error": "",
  "wifi_quality": "good",
  "ap_ssid": "ESP32-HID-XXXXXX",
  "ap_ip": "192.168.4.1",
  "ap_clients": 1,
  "channel": 6,
  "mac": "DC:B4:D9:09:F7:C8",
  "ap_mac": "DC:B4:D9:09:F7:C9",
  "ws_clients": 1,
  "ws_devices": 1,
  "ws_onlink": 1,
  "ws_max": 8,
  "pointer_mode": "relative",
  "gamepad": false,
  "auth_set": true,
  "ap_open": false,
  "ap_pass_generated": true,
  "ap_pass_default": false,
  "pc_state": "unknown",
  "host_os": "mac",
  "host_os_source": "auto",
  "unicode_mac": false,
  "unicode_linux": false
}
```

`usb_suspended: true` means the host is asleep and reading nothing.

`ws_clients` counts open dashboard pages; `ws_devices` counts the devices they
are on (distinct addresses). A phone with the dashboard and its watch-only
window open is 2 pages, 1 device; the header shows devices. `ws_max` is how
many pages the board serves at once (8); one more cannot connect, and its
dashboard says the board is full rather than "offline".

`ap_pass_generated` is true while the access point still uses the password the
board made for itself (v3.10); `ap_pass_default` is true if it is the old shared
`hid12345`. Neither ever carries the password - only `ap_password` over USB does.

`channel` is the radio channel. There is only one radio, so the access point and
the home network are always on the same one — joining a router drags the access
point onto that router's channel, which is why a phone connected to the AP can
briefly drop during a join.

`reset_reason` is why the chip last restarted: `power_on`, `external`, `software`
(a restart it chose, such as after an update), `usb`, `panic`, `interrupt_watchdog`,
`task_watchdog`, `watchdog`, `brownout`, `power_glitch`, `cpu_lockup`, `deep_sleep`,
`sdio`, `jtag`, `efuse` or `unknown`. The boot event carries it too. `brownout`
means the supply dipped, usually while the radio transmitted. Look for a weak USB
port, a long or thin cable, or a battery running down.

`ws_onlink` counts the signed-in dashboard pages right on the board's network
(opened by its name, or able to reach it - DECISIONS.md D-10); a page routed in
from another network is not one of them. The paired computer is reported apart
(`comp_online`, `comp_routed`).

`temp_c` is the chip's own temperature in °C, from the ESP32-S3's die sensor, read
every 2 s; `temp_peak_c` is the hottest reading since the board started. Either is
`null` when the sensor gives nothing (three failed reads in a row clear `temp_c`).
It is the die, not the air: a chip at work runs warmer than the air round it, so
use it to compare (in a shell or out, idle or busy) and to watch a trend. The
module's own limit is 65 °C of surrounding air (docs/HARDWARE.md, "Heat").

Reading it must never cost the input path anything: the sensor is read by its own
low-priority task on the other core, never by the loop that carries input. Each read
is timed: `temp_us_max` is the slowest since start, in microseconds (a few hundred at
most, most of it the task waiting for WiFi). A read slower than 1.5 ms is a strike, a
faster one clears them, and three in a row switch the sensor off until the next
start, `temp_c` becomes `null` and `temp_off` says `"slow"` (`"no_sensor"` if it never
started; `""` while it works). `tests/board/test_thermal_hw.py` holds a real board to
this, and measures the dashboard's ping with and without a watcher polling.

`{"cmd":"temp_log"}` returns the last four hours, one point a minute (the mean of
that minute's readings), oldest first:

```json
{"status": "ok", "reply": "temp_log", "period_s": 60, "uptime_sec": 14460,
 "last_s": 14460, "errors": 0, "sensor": true, "tenths": [462, 468, null, 475]}
```

`tenths` are tenths of a degree (`475` is 47.5 °C); `null` is a minute with no
reading. The newest point is the minute that ended at `last_s` (seconds since the
board started), the one before it a minute earlier, and so on - so a tool that was
not watching can still see what happened, as long as the board was not restarted.
`errors` counts failed reads since start and `sensor` says whether the sensor
started at all. Read-only, behind the PIN like every command except the few in
"The exposure gate"; `tools/thermal_watch.py` reads it.

`heap_floor` is the lowest free heap since boot. Current free heap recovers, so it
hides a leak that already happened; the floor does not.

`lan_exposed: true` means the board is on a home network with no PIN set — see
the exposure gate below.

The two MACs are different hardware addresses on the same radio. `mac` is the
station side — the one your router's DHCP table and any MAC filter will show.
`ap_mac` is the access point side, the one a phone sees when it joins the board.

### Updates

`status` carries where the board stands on updates (docs/OTA.md):

| Field | Values |
|---|---|
| `ota_layout` | `two_slot` (can update over the air), `single` (a release before the switch - needs one cable flash) |
| `ota_slot` | `app0` or `app1`: which slot is running |
| `ota_state` | `valid`; `pending_verify` (a new firmware proving itself - a restart now would roll it back); `single_slot` |
| `ota_result` | `none`, `verifying`, `updated`, `rolled_back` - the last update, kept until the next one |
| `ota_interrupted` | empty, or the version whose download ended because the board lost power or restarted; kept until the next install starts (from v5.0) |
| `comp_api` | the Companion protocol this firmware speaks; boards that report none speak 1 |

`{"cmd":"ota_status"}` adds the details: `firmware`, `to` and `from` (the versions
of the last update, empty when none is recorded), `why` (for `rolled_back`:
`did_not_start` - a reset before the self-test ended -, `network`, `usb_hid` or
`test_build`), `fresh` (true only in the session the update ended - the restart that
kept or rolled it back, or the self-test passing now: the dashboard announces the outcome
only then, so a phone opening it days later is not told an old update as news; a
`rolled_back` record whose version runs again is reported as `none`), `restart_deferred`
(a restart is waiting for the self-test),
`stack_free` (the update task's least free stack so far, in bytes: TLS, the HTTP
client and the failure note all run on it), and
while `pending_verify` a `selftest` object: `waiting_for` (`running`, `network`,
`usb_hid`), `remaining_s`, `needs_network`. Read-only, every transport.

Checking and installing (docs/OTA.md). All go through the PIN and home-network
gates like every other command; none is LAN-safe.

| Command | Fields | What it does |
|---|---|---|
| `ota_check` | - | Looks for a release now (the board also looks by itself half a minute after coming online and then daily, unless `auto` is off). The manifest's signature is checked before anything in it is believed. Refused: `single_slot`, `verifying`, `busy` |
| `ota_install` | - | Installs what the last check found - this command is the consent. Downloads into the slot that is not running, checks the SHA-256 while it streams, after `esp_ota_end()` and by reading the slot back, then switches the boot choice. Refused: `nothing_to_install`, `busy`, `verifying` |
| `ota_cancel` | - | `done`: `stopping` (checking/downloading/verifying - nothing changed), `switched_back` (ready - the boot choice is put back), `nothing`. Refused with `switching` only during the 0.1 s otadata write |
| `ota_apply` | - | Restarts into a ready update as soon as the keyboard and mouse have been idle 5 s (`waiting_for_idle`), releasing everything held first. Refused: `not_ready` |
| `ota_settings` | `auto`, `auto_security` (both optional booleans) | `auto`: look for updates by itself (default on). `auto_security`: install releases marked security by itself (default off - every other install needs `ota_install`). Replies with both |
| `ota_source` | `url`? | **USB only.** Where to look for releases, for tests; empty restores GitHub, no `url` only reads it. A Companion relay (`/api/companion` op `ota`, act `from`) is never shown here: it lives in RAM for one check. The signature rules do not change |

`status` adds `ota_step` (`idle`, `checking`, `downloading`, `verifying`,
`switching`, `ready`), `ota_bytes`/`ota_total`, `ota_available` (the version a
check found installable, else empty), `ota_error` (why the last check or install
stopped: `no_connection`, `bad_signature`, `bad_manifest`, `hash`, `image`,
`flash_verify`, `cancelled`, `not_newer`, `too_old`, `too_big`, `wrong_chip` ...),
`ota_auto`, `ota_auto_security`, `ota_paused` (the download is waiting because
someone used the keyboard or pointer in the last 3 s: it neither reads the network
nor erases flash then - an erase stalls both cores up to ~50 ms - and goes on when
they stop). `ota_status` adds `release`: `version`, `size`,
`security`, `risk`, `installable` and `changelog` - only the sections newer than
what runs. Events: `{"event":"ota_progress","step","bytes","total"[,"error"]}` at
most twice a second, `{"event":"ota","result":"updated"|"rolling_back"}`.

The board does not check certificate dates (mbedTLS is built without
`MBEDTLS_HAVE_TIME_DATE`); the signature on the manifest is what makes a release
trusted, and TLS only keeps it private.

The self-test keeps a new firmware when it has run a minute without a reset,
its USB HID started, and - if the board was on its home network when the update
began - that network is back (within three minutes). Whether a computer has the
board mounted is deliberately not asked: a sleeping computer must not cost an
update. Any reset before the verdict, and any failed check, puts the previous
version back.

---

## Storage

`{"cmd":"storage_info"}` reports what survives a power cycle:

```json
{
  "status": "ok", "reply": "storage_info",
  "nvs": {"used_entries": 196, "free_entries": 434,
          "total_entries": 630, "percent_used": 31, "namespaces": 4},
  "hid_cfg":  {"pointer_mode": "relative", "gamepad": false, "pin_set": true,
               "power_mode": "balanced", "ap_auto_off": false, "ui_bytes": 412},
  "wifi_cfg": {"sta_ssid": "HomeWiFi", "sta_pass_set": false,
               "ap_ssid": "HID-fi", "ap_pass_set": true, "static_ip": ""}
}
```

**Passwords and PINs are reported as booleans only.** `pass_set: true` tells you a
secret exists; nothing on this board will hand you the secret itself. Storage is
NVS, in four namespaces: `hid_cfg`, `wifi_cfg`, `macros`, `pcprof`.

## Connected clients

`{"cmd":"clients"}` lists what is joined to the access point:

```json
{
  "status": "ok", "reply": "clients", "count": 1, "attached": 1,
  "clients": [{"mac": "AA:BB:CC:DD:EE:FF", "ip": "192.168.4.2",
               "rssi": -47, "quality": "excellent", "dashboard": true}],
  "note": "Device names are not shown..."
}
```

The MAC and signal come from the WiFi driver. The IP is looked up in the ARP
table, so it stays empty for a station that has associated but not yet spoken IP.
`dashboard: true` means that address currently holds a WebSocket to the dashboard.

`dashboards` lists every open dashboard socket, from either network - the number
the dashboard's header shows counts these:

| Field | Meaning |
|---|---|
| `ip` | the browser's address |
| `network` | `board` (its own WiFi) or `home` (the home network) |
| `signed_in` | signed in with the access PIN; always `false` while no PIN is set |
| `you` | this is the socket that asked |

A tab left open anywhere counts, and reconnects by itself within seconds of the
board restarting - so restarting the board does not clear the count; closing the
tab does. A socket whose device vanished is dropped by the heartbeat within about
40 seconds.

**Device names are not available, and that is not a bug we can fix.** A WiFi client
is never obliged to tell an access point its name, and modern phones deliberately
present a randomised MAC as well — so the address you see may not match the one
printed on the device.

---

## The exposure gate

On the board's own access point, an attacker has to be within radio range. On a
home network, every device on that network can reach the board, including anything
already compromised and anything a guest brought in.

So when the board is joined to a network and **no PIN is set**, commands arriving
from outside the AP subnet are refused:

```json
{"status":"error","reply":"lan_locked",
 "message":"Set an access PIN before using this board over your home network..."}
```

`status`, `ping`, `wifi_status`, `ui_get`, `auth` and `set_auth` stay available, so
the PIN can actually be set from where the user is standing. Access-point clients
are unaffected, and USB serial is never gated.

The binary frames below (keys, pointer, buttons, media, gamepad) from such a client
are dropped silently - they have no reply to carry an error. Before v3.9 they were
not, so the gate could be walked around by anything that spoke the binary
protocol. Only `0x04` ping is still answered.

---

## WebSocket binary opcodes

Little-endian, client to board. These carry the pointer, joystick, knob and
keyboard streams with no JSON parsing and no reply.

| Op | Payload | Meaning |
|---|---|---|
| `0x01` | `i16 dx, i16 dy, i8 wheel, i8 pan` | Relative move and scroll |
| `0x02` | `u8 mask, u8 action, u8 count` | Buttons — action 0 release, 1 press, 2 click |
| `0x03` | `u16 x, u16 y` | Absolute move (either mode) |
| `0x04` | `u32 id` | Ping, answered with `0x81` and the same id |
| `0x05` | `i8 lx, i8 ly, i8 rx, i8 ry, u8 hat, u32 buttons` | Gamepad state |
| `0x06` | `u16 usage` | Consumer control, e.g. volume |
| `0x07` | `u8 down, key name bytes` | Key down (1) or up (0) |
| `0x81` | `u32 id` | Pong, board to client |

`0x07` carries the **key name**, not a resolved HID code — `"a"`, `"ENTER"`,
`"CTRL"`. That keeps `mapKeyName()` as the single authority and means the
dashboard never has to hold its own copy of the keymap, which would drift. Names
are capped at 22 bytes; anything longer falls back to the JSON `key_down` /
`key_up` commands, as does any client whose socket is down or unauthenticated.

# Research: turning a computer on, voice from the dashboard, any AI (2026-12-16)

The owner asked: can HID-Fi turn a laptop on; can the dashboard's microphone drive the AI tasks by voice; and can
the AI be whatever the person already pays for (Gemini, ChatGPT/Codex...), not only Claude. What was measured, what
was read at the source, and what is proposed. Nothing here is built yet unless it says so.

## 1. Turning a computer on

**What HID-Fi does today** (hid_fi.ino `wake`, dashboard Power > Wake PC): a USB *remote wakeup*. It works when the
computer is **asleep (S3)** and has allowed the board to wake it; when not allowed, the dashboard says so ("Wake did
not work" sheet). Measured on the board: `[WAKE] suspended=1 remote_wakeup_allowed=...` per attempt.

**From shut down (S5) or hibernate (S4)** - what the makers say:
- A USB device wakes from S3; **most laptops cannot power on from S5 by USB at all**, and USB wake does not work on
  battery ([Dell](https://dell.com/support/kbdoc/en-us/000066378/no-wake-from-sleep-using-only-onboard-keyboard-and-touchpad-with-dell-eighth-generation-computers)).
- Some **desktop** boards can, with a BIOS switch ("Resume from S3/S4/S5 by USB device", often one specific port)
  ([MSI](https://us.msi.com/faq/7465), [MSI S5](https://www.msi.com/faq/faq-8596), [ASRock](https://asrock.com/support/faq.us.asp?id=444)).

So a keyboard - HID-Fi included - **cannot switch on a laptop that is off**, whatever the firmware does: the USB port
has no power or the chipset ignores it. Options, best first:

| Option | Turns on from | Works for | Effort | Notes |
|---|---|---|---|---|
| **A. Keep using sleep, not shut down** | sleep (S3) | every computer with USB wake on | none | Today's Wake PC. The dashboard could say "put it to sleep instead of shutting it down" where it offers Shut down. |
| **B. Wake-on-LAN sent by the board** | sleep; off on many **wired** desktops | Ethernet PCs with WoL in BIOS; Macs wake from sleep only ("Wake for network access") | small firmware + UI | The board is on the same network: it sends the magic packet (UDP broadcast, port 9). The computer's MAC comes from the paired Companion (it knows its own NIC) or from the board's ARP table while the computer is on. Laptops on WiFi rarely wake from off by WoL. |
| **C. BIOS "power on by USB"** | off | some desktops | none in HID-Fi | Documentation only: tell the person where the switch is; then Wake PC works from off. |
| **D. A hardware power-button contact** | off | desktops (front-panel header), anything with a reachable button | new hardware | An opto-isolated output on the custom PCB wired to the PC's power-switch pins (desktops), or a small actuator over a laptop's button. A product decision, not firmware. |

**Recommendation:** B (Wake-on-LAN from the board) as the next small feature, with A's wording, and C as help text. It
is honest: the dashboard says which computers it can turn on and how, and reports whether the computer came up (the
Companion or the board's USB sees it). D belongs to the custom PCB plan.

## 2. Voice from the dashboard

**Measured (2026-12-16, the real board's dashboard at http://192.168.0.114 in Chromium):** `isSecureContext: false`,
`navigator.mediaDevices.getUserMedia`: **not available**. Browsers give the microphone only to secure pages (HTTPS or
localhost); the board serves plain HTTP on the home network, so the page **cannot open the microphone itself**. The
Web Speech `SpeechRecognition` object exists, but in a headless browser it neither started nor refused (no speech
service there) - whether a real phone allows it on an http page is **not measured yet** (needs the owner's phone).

Options, best first:

| Option | Works on | Effort | Notes |
|---|---|---|---|
| **A. The phone keyboard's own dictation** | every phone, every page, no permission | tiny UI | iOS and Android keyboards have a microphone key that types what you say into any text field. A mic button next to "Find a task, or ask..." focuses the box and says "tap the microphone on your keyboard". Recognition happens on the phone, nothing new to trust. |
| **B. Web Speech on a secure page** | Chrome/Safari when the page is secure | medium | Needs HTTPS: a certificate a phone trusts for a local address is not available without a domain; a self-signed one shows a warning. Or the Companion serves the dashboard on `localhost` - secure, but only on the computer, not the phone. |
| **C. The computer listens** | the computer's microphone | medium | The Companion already shares the computer's microphone to the dashboard (the window's Microphone switch). The reverse - speech recognised on the computer - needs a speech engine there; the owner's rule is no local AI, so it would be the AI CLI's own voice input where one exists. |

**Voice in par with the AI buttons:** whatever turns speech into text, the text then goes through the **same path as
typing**: it is matched against the tasks first (the search already finds "my IP address", "disk space", "lock the
screen"...), shown as the task's sheet - so nothing runs without a tap, as today - and offered to the AI when nothing
matches. Voice never runs a command by itself; a dangerous task still asks twice.

**Recommendation:** A now (works everywhere, no new trust); measure B on the owner's phone; C only if A is not enough.

**Built instead (2026-12-17, D-36):** the owner chose recognition on the computer, home-grown, no AI: whisper.cpp
inside the Companion (~130 ms per command on the M3 Pro), the phone recording on the Companion's own HTTPS page (B's
secure context, with the computer's certificate accepted once per phone). Wake-on-LAN (section 1, B) was built too
(D-35). See docs/DECISIONS.md.

## 3. Any AI the person already has

**Today (D-26..D-28):** Ask uses Claude Code on the computer: the Companion runs `claude -p` hidden, or the board
types it into a terminal. Installed on this Mac: `claude`; `ollama` (unused - the owner's rule is no local AI);
**not installed: `gemini`, `codex`**.

**The CLIs all have a one-shot, non-interactive mode** - the same shape Ask already uses:

| AI | Command | Output | Login |
|---|---|---|---|
| Claude Code | `claude -p "<question>"` | text (or `--output-format json`) | the person's Claude account |
| Antigravity CLI (was Gemini CLI) | `agy -p "<question>" --output-format json` | text / JSON / stream-JSON | the person's Google account (`agy login`) or `GEMINI_API_KEY` |
| Codex CLI | `codex exec "<question>"`, read-only sandbox by default ([non-interactive](https://developers.openai.com/codex/noninteractive)) | text / JSON events | the person's ChatGPT account |

**Proposal:** one setting, "AI on this computer": *Claude / Gemini / Codex / none*, with the Companion detecting which
are installed (`command -v`) and signed in (a no-cost `--version`/status check, never a paid prompt). Ask builds the
same request for whichever is chosen; the answer is parsed the same way (the CLIs' JSON where available). What each
AI may do stays as today: it proposes commands, the person taps to run them; read-only steps can run without asking
only when the person switched that on. The dashboard says which AI answered ("Gemini on SANTHOSH's MacBook Pro").

**Update 2026-12-16 - Gemini CLI is retired for personal accounts.** Signing in said "This client is no longer
supported for Gemini Code Assist for individuals ... migrate to the Antigravity suite". Google stopped serving Gemini
CLI to individual / AI Pro / AI Ultra accounts on 2026-06-18; the replacement is the **Antigravity CLI, `agy`**
([reference](https://antigravity.google/docs/cli/reference/)). Installed here (1.5.32, the official script, checksum
verified), the owner signed in (`agy login`, Google AI Pro trial). **Measured:**
- `agy -p "Reply with exactly: pong" --output-format json` -> `{"status":"SUCCESS","response":"pong\n",...}`,
  3.5 s model time, 11 s from start to answer.
- Audio: a 16 kHz WAV made with `say` ("show me my IP address") in the working folder, asked "Transcribe the speech
  in the audio file voice_test.wav" -> `"show me my IP address"`, exact; 7.4 s model time, 15 s in all.
So Ask can use Antigravity the same way as Claude (`agy -p`, JSON answer), and it can turn a recording into text -
slowly (15 s); the computer's own recogniser is the fast path for voice.

## What is needed from the owner

1. Decide: Wake-on-LAN from the board (B) - yes/no.
2. On the phone: open the dashboard, tap into "Find a task, or ask" and use the keyboard's mic - does it type?
3. Install and sign in to Gemini CLI on this Mac (one time), if Gemini should be the first second AI.

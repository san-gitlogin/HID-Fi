<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/assets/banner-dark.svg">
    <source media="(prefers-color-scheme: light)" srcset="docs/assets/banner-light.svg">
    <img alt="HID-Fi" src="docs/assets/banner-light.svg" width="820">
  </picture>
</p>

# HID-Fi

**Turn a small dev board into a wireless trackpad, keyboard, media remote and
gamepad for any computer — with nothing installed on that computer.**

The board plugs into a PC over USB and presents itself as a keyboard and mouse. It
also runs its own WiFi access point serving a dashboard. Open that dashboard on
your phone and you are driving the PC.

Because it is a plain USB HID device, the host needs **no drivers, no agent and no
admin rights**. It works on the lock screen, in the BIOS, and on machines you have
no rights to install anything on.

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/assets/architecture-dark.png">
    <source media="(prefers-color-scheme: light)" srcset="docs/assets/architecture-light.png">
    <img src="docs/assets/architecture-light.png" width="820" alt="The real boards: two HID-Fi Minis, each an ESP32-C3 with a round microphone, send what they hear to HID-Fi by their own encrypted radio, without a WiFi password or a cloud. A phone opens the dashboard in its browser. HID-Fi is plugged into the computer by USB, which sees just a keyboard and a mouse. HID-Fi Companion on the computer understands what was said, and asks your AI if you allow it.">
  </picture>
</p>
<p align="center"><sub>Phone and HID-Fi are all you need. The Minis and HID-Fi Companion are extras.</sub></p>

> [!IMPORTANT]
> **This is an ESP32-S3 project, tested on one board: the YD-ESP32-S3 N16R8.**
> Being a keyboard and mouse needs the S3's native USB peripheral, which the
> original ESP32, the S2, C3, C6 and H2 either lack or expose differently.
> Everything here is built and tested on an **ESP32-S3 N16R8** (16 MB flash,
> 8 MB OPI PSRAM) and nothing else — no other chip has been tried for it, and no
> other board has been verified. (A [HID-Fi Mini](docs/MINI.md), the optional extra
> board with a microphone, is an ESP32-C3.)

---

## New in 7.0

- **It understands you much better.** Speech is understood by a new engine, [TinyASR](docs/SPEECH.md), on your own computer as before. With 600 requests of real people in many accents
  it gets 18 of 100 words wrong instead of 26, answers in a fraction of the time, and hardly ever loses a part of what you said.
- **Nothing to download before you can speak.** The speech model is part of the app, so voice works from the first minute, also without the internet.
- **A safety fix, please update.** When HID-Fi types a command into a terminal, your computer now runs it only if every letter arrived right. Until 6.0 it
  only checked the length.
- **The dashboard opens about three times as fast,** and at once on the second visit.
- **The Companion's window is new:** every HID-Fi and every Mini as it looks, with how it is at a glance. "Blink" shows which one it is, and Cancel is everywhere.
- **Minis hear better,** also when you speak loudly or close to them, and you can have a conversation: "Which folder?" "Hi ESP, Downloads".
- **When something does not work, it says why:** a request your settings do not allow, a question that macOS shows on the computer's screen, a HID-Fi that was reset.

### New in 6.0: HID-Fi Mini

<img src="docs/assets/screens/26-minis.png" width="230" align="right" alt="The Minis page on the dashboard: rooms, microphones, lamps">

**HID-Fi Mini: say it in any room, and your computer does it.** An inexpensive ESP32-C3 with a microphone, a button and a light.

- **"Hi ESP, turn on the kitchen light."** Understood on your own computer. When that is off, HID-Fi's own small ear still understands many of the simple sentences.
- **Ask your computer's AI from the sofa,** if you allow it. What changes something waits for your yes, and "stop" stops it.
- **One voice that two Minis hear is one request,** done by the nearer one. Two people at two Minis each get what they asked for, unless they begin in the very
  same moment: then one of them may have to say it again.
- **Private by design:** no sound leaves a Mini before its word, no recording is kept, and it needs no cloud and no account. Only what you ask your AI goes to that
  AI, as when you type it.
- **New versions over the air,** first to one Mini. A program that does not work throws itself out.

And for everybody, also without a Mini:

- **It stays on your network.** Many small packets over a bad connection could take the board away for up to 80 seconds; an extender that hangs could keep it
  from another saved network. Both are cured.
- **A security fix, please update:** with a PIN set, a device on the same network that had not signed in could read along what happens on the board.

What it cannot do yet: English only, one word to call it, and a loud television or a soft voice across the room is often too much for it.
**[Build your first Mini](docs/MINI.md)** &middot; **[Everything that is new](CHANGELOG.md)**

<br clear="right">

---

## See it in two minutes

[![Control your computer from your phone: HID-Fi in two minutes](docs/assets/ad-thumb.png)](https://www.youtube.com/watch?v=8RiCR_qBxCI)

The board in its printed case, the trackpad and keyboard on a phone, joining your
home Wi-Fi, screen sharing with the Companion app and updates over the air.
**[Watch on YouTube](https://www.youtube.com/watch?v=8RiCR_qBxCI)** (2:13)

---

## Watch the build

[![Control Any PC From Your Phone via Wi-Fi using an ESP32 S3 — a hands-on with HID-Fi](docs/assets/video-thumb.png)](https://www.youtube.com/watch?v=HUG3y0nIfkw)

From a blank ESP32-S3 board to driving a computer from your phone: the two USB-C
ports, installing the tools on Windows and macOS, flashing with one command, and a
tour of the dashboard.
**[Watch on YouTube](https://www.youtube.com/watch?v=HUG3y0nIfkw)** (9:39)

---

## Contents

- [New in 7.0](#new-in-70)
- [See it in two minutes](#see-it-in-two-minutes)
- [Watch the build](#watch-the-build)
- [What it does](#what-it-does)
- [The dashboard](#the-dashboard)
- [See the computer's screen](#see-the-computers-screen)
- [Your boards on your phone](#your-boards-on-your-phone)
- [HID-Fi Mini: one in every room](#hid-fi-mini-one-in-every-room)
- [What you need](#what-you-need) (and [a case you can print](#a-case-you-can-print-hid-fi-core))
- [The two USB ports are not interchangeable](#the-two-usb-ports-are-not-interchangeable)
- [Quick start](#quick-start)
- [Your board's password, PIN and recovery](#your-boards-password-pin-and-recovery)
- [Recommended setup](#recommended-setup)
- [Mac or PC, worked out for you](#mac-or-pc-worked-out-for-you)
- [How it works](#how-it-works)
- [Documentation](#documentation)
- [FAQ](#faq)
- [Contributing](#contributing)
- [License](#license)

---

## What it does

| | |
|---|---|
| **Trackpad** | One finger moves, tap clicks, two fingers scroll and pinch, three swipe desktops. Press and hold to grab a window. Speed, acceleration, momentum and scroll direction all adjustable. |
| **Keyboard on the pad** | The trackpad card flips to a keyboard and back from one button, so a click and the typing that follows it do not cost a trip across the app. |
| **Keyboard** | On-screen keys with real press and release, so you can hold Ctrl with one thumb and strike another key with the other. It scales with the screen: a phone gets letters and a symbol layer, a laptop gets a full ANSI board, and a wide screen gets the function row, the navigation cluster and the numpad — all 104 keys. Type a whole string, or fire a custom combo. |
| **Mouse** | Left, right and a scroll wheel you actually drag — each notch is a detent with a haptic tick, and a tap on it middle-clicks. |
| **Passwords** | A vault on the board for the passwords and PINs you keep typing. It types them for you, so they never touch a keyboard that could be watched or logged. Guarded by a PIN that is asked for **every** time — including to type one — and optionally by a PIN of its own, separate from the one that unlocks the dashboard. |
| **Shortcuts** | 190 shortcuts - about 140 each for macOS and Windows and 120 for Linux (GNOME) - every one from the vendor's own shortcut page, grouped, searchable, and filtered to the OS you pick. Tap one and it fires on the PC. |
| **Open an app** | Type a name, or tap one of the computer's usual apps, and the board opens it through the computer's own search - Start, Spotlight or GNOME's overview. |
| **Ask your computer** | In the AI tab, say or type what you want: "find the newest video of that channel, I want to watch it". Claude does it on the computer with short commands and the result appears there. Looking things up needs no tap, a change needs one yes per task, deleting asks every time, and Stop works from every tab. **Remember this task** and it runs next time by itself, without any AI. Needs HID-Fi Companion and Claude Code on the computer. |
| **For AI agents** | Say `do copy` or `open Calculator` and the board presses the right keys for the computer it is in. One word per action, a list of about 80 that costs an agent a few hundred tokens, several steps in one call, and an MCP server. See [docs/AGENT_CONTROL.md](docs/AGENT_CONTROL.md). |
| **App switcher** | Hold the tile and Alt stays down, so the host keeps its own switcher open. Slide to pick a window, let go to raise it. |
| **Media** | Volume knobs you turn with a finger, playback keys, brightness, and editable quick actions for mic-mute and call keys. |
| **Gamepad** | Optional second USB device: two sticks, D-pad, twelve buttons. |
| **Session** | Unlock a locked PC by typing its password, lock it again, sleep and wake, presenter controls, and a net-zero cursor jiggle to stay awake. Saved PCs remember whether they are a Mac or a PC, so each one is woken the way its own login screen expects. |
| **Knows the computer** | Detects whether it is plugged into a Mac or a PC from the way the host reads its USB descriptors — typing nothing to find out — and switches the lock shortcut, gestures, app switcher and keyboard to match. Or pin it by hand. See [docs/MACOS.md](docs/MACOS.md). |
| **Knows itself** | Both MAC addresses, what is in the board's permanent memory, and every client on its access point — without ever handing back a password or PIN. |

Flick sideways across empty space to move between tabs. It is deliberately fussy:
it will not fire on the trackpad, on a key, during a hold, or on anything slower
than a flick.

Everything you customise — knobs, quick actions, macros, saved PCs — is stored
**on the board**, so every phone that opens the dashboard sees the same setup.

---

## The dashboard

It runs in your phone's browser, served from the board itself — nothing to
install. It adapts to the computer it is plugged into and works out which on its
own: a Mac gets Mac keys, shortcuts and gestures, a PC gets Windows ones.

**Old devices work too.** An iPad or iPhone stuck on iOS 12, an older Android
tablet, a Raspberry Pi screen: the page fills in what an older browser lacks,
and a current browser skips that entirely. The trackpad and keys send the
moment a finger moves, on every device. The list of supported browsers, and how
it is tested, is in [docs/LEGACY_DEVICES.md](docs/LEGACY_DEVICES.md).

<table>
<tr>
<td align="center" width="25%"><img src="docs/assets/screens/01-trackpad.png" width="180" alt="Trackpad"><br><b>Trackpad</b><br><sub>Move, tap, two-finger scroll, pinch, three-finger gestures</sub></td>
<td align="center" width="25%"><img src="docs/assets/screens/02-keyboard.png" width="180" alt="Keyboard"><br><b>Keyboard</b><br><sub>Full keyboard, both Shifts, Mac or PC keys</sub></td>
<td align="center" width="25%"><img src="docs/assets/screens/03-shortcuts.png" width="180" alt="Passwords and shortcuts"><br><b>Keys</b><br><sub>Password vault, and hundreds of shortcuts</sub></td>
<td align="center" width="25%"><img src="docs/assets/screens/04-media.png" width="180" alt="Media"><br><b>Media</b><br><sub>Volume knobs, playback, quick actions</sub></td>
</tr>
<tr>
<td align="center" width="25%"><img src="docs/assets/screens/05-gamepad.png" width="180" alt="Gamepad"><br><b>Gamepad</b><br><sub>Two sticks, D-pad, twelve buttons</sub></td>
<td align="center" width="25%"><img src="docs/assets/screens/06-session.png" width="180" alt="Session"><br><b>Session</b><br><sub>Unlock, lock, sleep, wake, presenter</sub></td>
<td align="center" width="25%"><img src="docs/assets/screens/07-settings.png" width="180" alt="Settings"><br><b>Settings</b><br><sub>Auto-detects Mac/PC, network, access PIN</sub></td>
<td align="center" width="25%"><img src="docs/assets/screens/08-screen.png" width="180" alt="Screen"><br><b>Screen</b><br><sub>The computer's own screen, live (with the Companion app)</sub></td>
</tr>
</table>

### The keyboard grows with the screen

It is not one keyboard scaled up and down. The layout gains whole blocks as the
width allows, the way physical keyboards do &mdash; so a big screen gets *more
keys*, not the same few keys stretched across it.

| Width | Layout | Like a… |
|---|---|---|
| under 500px | Letters, a `123` symbol layer, function row, real inverted-T arrows | phone keyboard |
| 500px+ | Full **ANSI**: `` ` `` `-` `=` `[` `]` `\` `;` `'` `,` `.` `/`, both Shifts, function row, arrows, `Del`/`Home`/`End` and `Ins`/`PgUp`/`PgDn` | 65% keyboard |
| 1010px+ | …plus the full **navigation cluster** (`PrtSc`/`ScrLk`/`Pause`) | TKL |
| 1300px+ | …plus the **numpad** &mdash; 104 keys | full-size |

Rotating a phone to landscape, or opening the trackpad card's keyboard in
fullscreen, moves up the tiers too. **Going up a tier never takes a key away** —
every layout can reach everything the smaller one could, and a test sweeps 67
viewports to prove it.

---

## See the computer's screen

HID-Fi itself needs nothing on the computer. To also **see** what you are doing,
install the small, optional **HID-Fi Companion** app on that computer (macOS,
Windows, Linux). Its screen then shows live on the dashboard's **Screen** tab:

<table>
<tr>
<td align="center" width="25%"><img src="docs/assets/screens/09-screen-tablet.png" width="180" alt="The Screen tab on a tablet"><br><b>On a tablet</b><br><sub>The picture beside the trackpad; on a phone, above it</sub></td>
<td align="center" width="25%"><img src="docs/assets/screens/10-screen-float.png" width="180" alt="The floating window"><br><b>Floating</b><br><sub>Over any tab; drag it, resize it, minimise it</sub></td>
<td align="center" width="25%"><img src="docs/assets/screens/12-companion.png" width="180" alt="The HID-Fi Companion window"><br><b>The app</b><br><sub>Three steps, each saying what to do</sub></td>
<td align="center" width="25%"><img src="docs/assets/screens/13-companion-code.png" width="180" alt="Pairing code"><br><b>Pairing</b><br><sub>Once, with a six-digit code</sub></td>
</tr>
</table>

<p align="center"><img src="docs/assets/screens/11-screen-wall.png" width="720" alt="Every monitor of the computer at once"><br>
<sub><b>Every monitor at once.</b> One, two, three or four in a grid; full screen one or all; or each in its own window to drag anywhere.</sub></p>

- **Directly to you, encrypted.** The picture goes from the computer to your
  phone over your home WiFi (WebRTC). The board only introduces them and vouches
  for the computer, so its own WiFi keeps carrying just the mouse and keyboard.
- **Only the computer the board is plugged into,** paired once with a code - and
  it stops the moment the board is unplugged.
- **Several monitors:** choose one per viewer, see them all at once, pop each out.
- **Up to six screens at once:** your phone, a tablet, a TV's browser, a second
  monitor (`/#watch` opens a picture with nothing else on it).
- **Light:** nothing is captured while nobody watches; a phone on a weak link
  gets a smaller picture instead of slowing everyone down.

**Install, pair, and what each OS will ask: [docs/COMPANION.md](docs/COMPANION.md).**
The dashboard's Screen tab walks you through it too, with the install line for
the computer's OS.

## Your boards on your phone

In HID-Fi Companion, tap **Add to your phone** and point the phone's camera at the code. Nothing to type, no
account, and nothing secret goes to the phone - each dashboard still asks for its PIN.

<table>
<tr>
<td align="center" width="25%"><img src="docs/assets/screens/19-companion-add-to-phone.png" width="180" alt="The code in HID-Fi Companion"><br><b>Scan</b><br><sub>A code in the Companion, good for 10 minutes</sub></td>
<td align="center" width="25%"><img src="docs/assets/screens/21-iphone-setup-page.png" width="180" alt="The setup page on an iPhone"><br><b>Set up</b><br><sub>A page made for the phone it opens on, step by step</sub></td>
<td align="center" width="25%"><img src="docs/assets/screens/23-iphone-widget.png" width="180" alt="The HID-Fi widget on an iPhone"><br><b>iPhone widget</b><br><sub>The HID-Fi Shortcut on the Home Screen</sub></td>
<td align="center" width="25%"><img src="docs/assets/screens/22-iphone-shortcut-menu.png" width="180" alt="The HID-Fi Shortcut's menu"><br><b>One tap</b><br><sub>Open a board, see how it is, ask your AI</sub></td>
</tr>
<tr>
<td align="center" width="25%"><img src="docs/assets/screens/24-android-app.png" width="180" alt="HID-Fi for Android"><br><b>Android app</b><br><sub>Your boards and how each is, live</sub></td>
<td align="center" width="25%"><img src="docs/assets/screens/25-android-widget.png" width="180" alt="The HID-Fi widget on Android"><br><b>Android widget</b><br><sub>Online or not at a glance; tap to open</sub></td>
<td align="center" width="25%"><img src="docs/assets/screens/18-companion-board-names.png" width="180" alt="Naming a board in HID-Fi Companion"><br><b>Board names</b><br><sub>"Desk", not "HID-Fi 4C39EC" - everywhere</sub></td>
<td align="center" width="25%"><img src="docs/assets/screens/07-settings.png" width="180" alt="Settings with the board's name"><br><b>Named on the board</b><br><sub>Every phone and computer shows it</sub></td>
</tr>
</table>

- **iPhone (iOS 15 and later):** the **HID-Fi Shortcut** - open a board, see how it is (firmware, WiFi, address),
  and **ask your computer's AI** (Claude or Antigravity) by typing or speaking; your words open in the dashboard's
  AI tab and nothing runs until you tap Run. Put it on the Home Screen with Apple's Shortcuts widget, or say
  "Hey Siri, HID-Fi". A **Home Screen icon** per board opens its dashboard full screen (iOS 12 and later). The
  Shortcut is signed by HID-Fi Companion on a Mac; from Windows and Linux the phone gets the icons.
- **Android (8 and later):** the **HID-Fi app** - each board and its state, Open, Ask, a **Home screen widget**,
  long-press shortcuts and a Quick Settings tile. Get `HID-Fi-Pocket-<version>.apk` from the
  [latest release](https://github.com/san-gitlogin/HID-Fi/releases/latest); the setup page links it.
- **How it works and how it is tested:** [docs/POCKET.md](docs/POCKET.md).
- **Board names:** name a board in the dashboard (Settings, This board) or in the Companion ("Use this computer's
  name" in one tap). Its WiFi name does not change.

---

## HID-Fi Mini: one in every room

<img src="docs/assets/screens/26-minis.png" width="240" align="right" alt="The Minis page: rooms, microphones, lamps">

A Mini is a small, inexpensive ESP32-C3 board with a microphone, a button and a light. It belongs to your HID-Fi and speaks only with it: no WiFi
password, no cloud, no account.

- **Say "Hi ESP, turn on the kitchen light."** Your own computer understands it. When it is off, HID-Fi's own small ear still understands many of the simple sentences.
- **"Hi ESP, how much space is left on this computer?"** goes to the AI on your computer, if you allow it. What changes something waits for your yes, and
  "stop" stops it. The Mini's light says how it stands.
- **One button**, any shortcut on your computer, in about ten milliseconds.
- **Set up with a cable, once:** HID-Fi Companion puts the program on it and asks for a name and a room. New versions come over the air.
- **Muted is muted**, also after a power cut. No sound leaves a Mini before its word, and nothing you say is kept.

Up to 47 of them in one home, on one HID-Fi or several, with one computer or two. What to buy, the six wires, the first start and what it
**cannot** do: **[docs/MINI.md](docs/MINI.md)**.

<br clear="right">

---

## What you need

- **An ESP32-S3 N16R8 board with two USB-C ports.** Built and tested on the
  YD-ESP32-S3 N16R8 (16 MB flash, 8 MB OPI PSRAM). The board used by the author:
  [amzn.in/d/0b1t9Zab](https://amzn.in/d/0b1t9Zab) *(Amazon India)*.
- **Two USB-C data cables.** Both must carry data. A charge-only cable is the
  single most common reason nothing works.
- **A computer to flash from**, with [arduino-cli](https://arduino.github.io/arduino-cli/).

**Only the ESP32-S3 N16R8 has been tested.** The firmware is compiled for it,
uses the S3's native USB peripheral to be a HID device, and has run on nothing
else. Other ESP32 variants are not a matter of a different board setting — the
original ESP32 and the C3, C6 and H2 have no USB device peripheral capable of
this at all.

Other ESP32-S3 boards with a native USB port should work, and a different flash
or PSRAM size only needs a different `PartitionScheme` and `PSRAM` flag at build
time — but none has been tried. [docs/HARDWARE.md](docs/HARDWARE.md) explains
what actually matters and what to check before buying something else — and if you
do test one, please say so, it is the most useful report you can send.

### A case you can print: HID-Fi Core

A 9 mm shell for the YD-ESP32-S3 board: two printed parts, no screws, no glue,
about 10.4 g of PETG. **[`kit-all.stl`](hardware/hid-fi-core/print/kit-all.stl)**
puts every part on one bed, so a print shop needs only one file.

**[Open the HID-Fi Core build guide](https://san-gitlogin.github.io/HID-Fi/hardware/hid-fi-core/)**:
an interactive 3D model, print settings, fit check, assembly and every download.
The page and the files live in [hardware/hid-fi-core](hardware/hid-fi-core).

*Rev C: the first print fitted the board perfectly but its base did not close, so
the base now clicks shut like a remote's battery cover, with room for a coarse
print. Rev C is not printed yet: print `kit-test.stl` first.* **Personal, noncommercial use only:** selling
printed units, kits or the files needs a commercial licence from the author.

---

## The two USB ports are not interchangeable

This is the thing that trips up almost everyone. The board has two USB-C sockets
and they do completely different jobs:

| Port | Marked | What it is | Use it for |
|---|---|---|---|
| One side | **COM** | CH343 USB-to-serial bridge | **Flashing**, and serial control |
| Other side | **USB** | The ESP32-S3's own USB peripheral | **Being the keyboard and mouse** |

- Flash over **COM**.
- Once flashed, plug **USB** into the machine you want to control.
- To flash *and* control the same machine, plug both in.

If you flash successfully but the PC never sees a keyboard, you are almost
certainly still on the COM port. Full detail in
[docs/HARDWARE.md](docs/HARDWARE.md).

---

## Quick start

> **Never flashed an ESP board before?** [docs/FLASHING.md](docs/FLASHING.md#install-the-tools-first-time-only)
> walks you through installing the tools from zero — `arduino-cli`, the ESP32
> support, the USB driver — all step by step.

**1. Flash it**, with the board on its **COM** port. Copy the whole block.

<details open>
<summary><b>Windows</b> (PowerShell)</summary>

```powershell
# One time only: tools, ESP32 support and the two libraries (~1 GB, a few minutes)
winget install ArduinoSA.CLI
arduino-cli core update-index
arduino-cli core install esp32:esp32
arduino-cli lib install ArduinoJson
arduino-cli lib install WebSockets

# Every time: get the code and flash
git clone https://github.com/san-gitlogin/HID-Fi
cd HID-Fi
Set-ExecutionPolicy -Scope Process -ExecutionPolicy Bypass -Force
.\flash_esp.ps1 -Compile
```

Windows also needs the **CH343 driver** once, from
[wch-ic.com](https://www.wch-ic.com/downloads/CH343SER_EXE.html) — replug the
board after installing it. The `Set-ExecutionPolicy` line applies to that one
PowerShell window only; nothing is changed permanently.

</details>

<details open>
<summary><b>macOS</b> (Terminal)</summary>

```bash
# One time only: tools, ESP32 support and the two libraries (~1 GB, a few minutes)
brew install arduino-cli
arduino-cli core update-index
arduino-cli core install esp32:esp32
arduino-cli lib install ArduinoJson
arduino-cli lib install WebSockets

# Every time: get the code and flash
git clone https://github.com/san-gitlogin/HID-Fi
cd HID-Fi
chmod +x flash_esp.sh
./flash_esp.sh -c
```

macOS usually needs no driver. If no port shows up, install
[WCH's macOS driver](https://www.wch-ic.com/downloads/CH343SER_MAC_ZIP.html).

</details>

<details>
<summary><b>Linux</b></summary>

```bash
curl -fsSL https://raw.githubusercontent.com/arduino/arduino-cli/master/install.sh | sh
arduino-cli core update-index
arduino-cli core install esp32:esp32
arduino-cli lib install ArduinoJson
arduino-cli lib install WebSockets

git clone https://github.com/san-gitlogin/HID-Fi
cd HID-Fi
chmod +x flash_esp.sh
./flash_esp.sh -c
```

If you get a permission error on the serial port, run
`sudo usermod -aG dialout $USER`, then log out and back in.

</details>

Already set up? Flashing is just the last line: `.\flash_esp.ps1 -Compile` on
Windows, `./flash_esp.sh -c` elsewhere. The script finds the board, the toolchain
and esptool by itself. **On a Mac there are two one-time setup steps** — the
accessory prompt and the keyboard assistant — covered in
[docs/MACOS.md](docs/MACOS.md).

**2. Plug the USB port** into the computer you want to control.

**3. Connect your phone** to the WiFi network **`ESP32-HID-XXXXXX`** with the
password the flasher printed at the end, then open **<http://192.168.4.1/>**.

```
== Verifying COM13
   Running hid_fi_v4.0.4, USB HID ready
   Dashboard: join WiFi 'ESP32-HID-DA1A2C' with password  k7m2-x9qp-4tre
```

`XXXXXX` is the last three bytes of that board's MAC address, so several boards
never collide. The password is **unique to your board**: it makes its own the
first time it starts.

**4. Set an access PIN** in Settings. Read the next section - it takes a minute.

---

## Updates

The dashboard's **Settings → Updates** checks for new firmware, shows what changed
and how big it is, and installs it when you tap *Update now*. If the new version
does not start properly, the board goes back to the one it had by itself. The
Companion shows the same for every board plugged into your computer, and updates
by cable the boards that cannot update over WiFi (once, for boards from v4.0.4 and
earlier). Details: [SECURITY.md](SECURITY.md#updates).

Security fixes are released for the latest version. This is committed until at
least <!--support-until-->2028-01-01<!--/support-until-->; the date moves with
every release, and an end of support will be announced here first.

## Your board's password, PIN and recovery

| Thing | What it is for | Where you set it |
|---|---|---|
| **The board's WiFi password** | Joins a phone to the board's own network. Also your proof of ownership when the first PIN is set | Made by the board; change it in Settings → Access point |
| **Access PIN** | Four digits that let a phone use the board | Settings → Access PIN |
| **Vault PIN** (optional) | Guards stored passwords separately, so they survive a PIN reset | Keys → Passwords |

**Set the access PIN first thing.** Over your home network the first PIN asks for
the board's WiFi password - that is what stops a stranger on the same network from
claiming the board. Wrong PINs lock out only the phone that typed them.

**Recovery needs the board in hand.** Plug its **COM** port into any computer. A
board without one (the HID-Fi Dongle) opens **recovery mode** instead: leave it
plugged in, hold **BOOT** for 8 seconds (a pin in the pinhole), then let go - it
restarts with a serial link on its own USB for 5 minutes
([docs/RECOVERY_MODE.md](docs/RECOVERY_MODE.md)). Then use the HID-Fi Companion, or run:

```powershell
.\flash_esp.ps1 -Recover        # Windows
```

```bash
./flash_esp.sh --recover        # macOS / Linux
```

It shows the WiFi password, sets a new one, or resets the access PIN. Nothing can
be recovered over WiFi - not by a stranger, and not by you.

In the **HID-Fi Companion**, a board in recovery mode says so on its own card -
amber, **Recovery mode**, first in the list - with what you can do right there:

<table>
<tr>
<td align="center" width="50%"><img src="docs/assets/screens/14-companion-recovery.png" width="260" alt="Two boards in the Companion, one in recovery mode"><br><b>Which board, at a glance</b><br><sub>The board in recovery mode comes first, says so, and offers its actions; the other board stays as it was</sub></td>
<td align="center" width="50%"><img src="docs/assets/screens/17-factory-reset-dashboard.png" width="200" alt="Factory reset on the dashboard"><br><b>Factory reset on the dashboard</b><br><sub>Settings, Factory reset: what goes, a box to tick, then 10 seconds to cancel</sub></td>
</tr>
</table>

### Factory reset

Puts the board back as new: the access PIN and every setting, your home WiFi
networks, stored passwords, macros, saved PCs and paired computers are erased. It
keeps its own WiFi name, the WiFi password it came with, and its firmware. No pin in
a pinhole for this - whatever you have proves the board is yours
([docs/FACTORY_RESET.md](docs/FACTORY_RESET.md)):

| You have | What you do |
|---|---|
| Your own computer (paired with the board) with the board plugged in | Companion: the board's card, Details, **Factory reset...** The erase goes down that USB cable |
| Another computer, and you know the access PIN | Its Companion asks; your phone's dashboard shows the request - approve it. Or the dashboard's Settings, **Factory reset** |
| Neither - PIN forgotten, no paired computer | Recovery mode (the pinhole, 8 seconds), then **Factory reset** in its panel, or `--recover --factory-reset` |

Every way shows what will be erased and asks you to tick "I understand", then counts
down 10 seconds with one large **Cancel**. Each step shows as it happens, and the end
says what changed - or that nothing did.

<table>
<tr>
<td align="center" width="50%"><img src="docs/assets/screens/15-companion-factory-reset.png" width="260" alt="Factory reset in the Companion"><br><b>Asked first</b><br><sub>What goes, what stays, and which way it will go</sub></td>
<td align="center" width="50%"><img src="docs/assets/screens/16-companion-factory-waiting.png" width="260" alt="Factory reset waiting for approval"><br><b>Every step shown</b><br><sub>Here: waiting for you to approve on your phone</sub></td>
</tr>
</table>

### If you forget something

| Forgot | What to do | Stored passwords |
|---|---|---|
| The WiFi password | Sign in over your home network and change it in Settings, or `-Recover` and show it | Kept |
| The access PIN | `-Recover` → reset the access PIN | Kept if the vault has its own vault PIN, otherwise erased (you are told and asked to type ERASE first) |
| Everything - you want it as new | Factory reset (above) | Erased |
| Both | `-Recover`: show the WiFi password, then reset the PIN | As above |
| The vault PIN | Keys → Passwords → *Forgotten it?*, with the access PIN | Erased - that is what a vault PIN is for |
| Nothing - you moved the board, or updated its firmware | Nothing to do | Kept |

### If someone else tries

| Who | What they can do |
|---|---|
| Someone on your home network, before you set a PIN | Nothing: everything is refused, and setting a PIN needs the board's WiFi password |
| Someone on your home network, after | Nothing without the PIN. Their wrong guesses lock out their own device |
| A neighbour in WiFi range | Nothing: the password is unique to your board |
| Many devices guessing together | 20 wrong PINs from the home network lock it out for 10 minutes. The board's own WiFi and the cable keep working |
| Someone who connects and never signs in | Disconnected after 20 seconds, so they cannot hold every connection |
| A child pressing buttons on the board | Nothing: no button resets or erases anything. Holding BOOT for 8 seconds only opens recovery mode for 5 minutes, which changes nothing by itself, and an open dashboard says so |
| A paired computer elsewhere on your network | Cannot factory reset the board: the erase must come down the USB cable of the computer it is plugged into |
| Someone who takes the board | Can recover it, like anyone holding a house key. Keep it where you would keep one |

Full detail, including what this does not protect against: [SECURITY.md](SECURITY.md).

### Joining your home network is not the same as using the access point

The board can run its own access point and be joined to your home network at the
same time, and both routes work at once. But they are not equally safe.

On the access point, an attacker has to be within WiFi range of you. On your home
network, **every device on that network can reach the board** — the smart TV, a
guest's laptop, anything already compromised. Nothing about the dashboard looks
different, so the firmware enforces the difference instead of just warning:

> Once the board is on a home network, wireless control from outside its own
> access point is **refused until a PIN is set**. Reading status and setting the
> PIN stay available, so you can fix it from where you are standing.

More detail, including what this project does *not* protect against, in
[SECURITY.md](SECURITY.md).

---

## Recommended setup

Five minutes, in this order. Everything here is in the **Settings** tab unless
it says otherwise.

| # | Do this | Why it matters |
|---|---|---|
| 1 | **Set a four digit access PIN** | It gates every wireless request, with a lockout per device behind it. Nothing else on this list works without it — saving a PC password or a vault entry is refused until a PIN exists. Over your home network the first PIN asks for the board's WiFi password. |
| 2 | **Choose your own access point name and password** *(optional)* | The board made a password unique to it, so keeping it is safe. One you choose is easier to remember, and a distinctive name stops you joining someone else's board by mistake. Boards that still use the old shared `hid12345` are told to change it. |
| 3 | **Decide how you will reach it** | The board's **own access point** is the safer default: an attacker has to be in radio range. Joining your home network is more convenient and strictly more exposed — see below. |
| 4 | **Give the vault its own PIN** *(Keys → Passwords)* | Then unlocking the dashboard stops being the same thing as unlocking your stored passwords, the way a browser asks again before showing one. |
| 5 | **Turn the access point off when you are on a network** *(Power)* | An access point beacons whether anyone is listening or not. Holding **BOOT** for two seconds always brings it back. |
| 6 | **Unplug it when you are not using it** | It is a keyboard that someone in range might be able to type on. |

**If you do join a home network:**

- Set the PIN **first**, from the access point, before joining. The firmware will
  refuse wireless control from the wider network until you have, but doing it in
  the right order saves you a puzzle.
- Prefer a **guest or IoT network** that cannot reach your main machines.
- Give it a **static address** so you can find it in the router's client list and
  firewall it if you want to.
- Remember there is **no TLS**. Anyone already on that network can read the
  traffic, including a password as you type it into the unlock field. Treat the
  network itself as the security boundary.
- **Bookmark its name, not its number:** `http://esp-hid-XXXXXX.local/` (Settings
  shows yours). A router restart can give the board a new address; the name
  follows it. Or reserve the address on your router for the board's MAC.

**When the home network has a bad night**, the board looks after itself:

| What happens | What the board does | How you find it |
|---|---|---|
| Router restarts or drops it | Rejoins by itself - within seconds, or within 30 s of the router coming back | Same address, nothing to do |
| Router hands it a new address | Rejoins, notices, and tells any open dashboard | Its `.local` name, or `python3 tools/hidfi.py find` |
| Router is off when the board starts | Keeps trying until the router is up | As above |
| Home network gone for a while | Its own WiFi stays up - and comes back on its own if you had switched it off | Join `ESP32-HID-...`, open `http://192.168.4.1/` |
| You take it to another home | It remembers up to five networks, like a phone - no setup when you come back | Settings lists the saved networks |
| Your phone is on another network | A board is on one network at a time, and its `.local` name only works on that one. A phone that reaches it by address from another network sees a small banner: **Bring the board here** (pick your WiFi) or **Use the board's own WiFi**, where the same `.local` address works too. No IP addresses to remember. [Why](docs/DECISIONS.md#d-10--2026-11-07--reach-the-board-by-name-count-only-devices-right-on-its-network) | The banner says it |
| Several networks at home | It joins **the one your devices use it over** (the paired computer's first), not just the strongest, so it stays where you can reach it. A router and its extender count as one network: the strongest of those wins. A board nobody has used yet starts on the strongest; if nobody reaches it there within 5 minutes, it tries your other saved networks once. It never moves while you are using it. [Why](docs/DECISIONS.md#d-02--2026-11-06--the-network-your-devices-use-wins-not-the-strongest) | Settings shows which one is **preferred**; tap **Prefer** to change it |
| You take it somewhere new | It keeps its own WiFi up and keeps looking. Add the new WiFi once - see **A new place** below | The Companion on that computer shows these steps too |
| Somewhere none of them reach | Its own WiFi stays smooth: it looks for a saved network every 30 s, then every 2 min | Join its own WiFi as usual |
| You forgot the address | - | Settings on the board's own WiFi, `hidfi.py find`, or `./flash_esp.sh --recover` over USB |
| A phone on the board's own WiFi has no internet | That is normal: the board is not a router | Better: stay on home WiFi and use the board's name. Or switch on **Share the home internet** (Settings, off by default) |

**A new place** (a network the board has never seen):

1. On your phone, join the board's own WiFi, `ESP32-HID-XXXXXX` (the last six
   characters of its MAC; the Companion shows the exact name), with the board's WiFi
   password. Forgot it? Recovery mode shows it.
2. Open `http://192.168.4.1`, then **Settings, Home network**, and choose the new WiFi.
3. That is all: the board joins it and remembers it, and the Companion on a computer
   on that WiFi finds the board by itself. With several saved networks in range it
   joins the one you use it over (see **Several networks at home** above).

A dashboard opened at an address that stopped answering says all of this itself.
Every row is rehearsed on a real board by `tests/board/test_home_network.py`.

**What the board will never do**, whichever route you use: hand a saved PC
password back, or hand a vault secret back without the PIN for that specific
request — on WiFi or over the USB cable. Full reasoning in
[SECURITY.md](SECURITY.md).

---

## Mac or PC, worked out for you

Plug the board into a computer and it watches how that computer reads the USB
descriptors it is being offered — it never types anything to find out — then
switches the lock shortcut, the gestures, the app switcher and the key caps to
match. A Mac gets `⌘ ⌥ ⌃`, a PC gets Ctrl/Alt/⊞.

<table>
<tr>
<td width="50%" align="center"><img src="docs/assets/screens/hero-keyboard.png" width="300" alt="On-screen keyboard with both Shift keys and Mac modifier glyphs, detected automatically"></td>
<td width="50%" align="center"><img src="docs/assets/screens/hero-settings.png" width="300" alt="Automatic Mac or PC detection, and one-tap macOS keyboard setup"></td>
</tr>
<tr>
<td align="center"><sub>Mac modifier glyphs, picked automatically</sub></td>
<td align="center"><sub>Settings &rarr; Computer, and the one-tap macOS keyboard setup</sub></td>
</tr>
</table>

Detection re-runs whenever the board is moved to another computer, and **you can
always pin the OS by hand** in Settings → Computer if it gets it wrong. Two
honest limits: Linux enumerates exactly as Windows does, so it reads as Windows
until you pin it, and a computer that has already cached this board's
descriptors may not say enough to be recognised — in which case the dashboard
says so and asks you to pick, rather than guessing.

**macOS also has two one-time setup steps** the first time you plug in: allowing
the accessory, and the Keyboard Setup Assistant. The dashboard drives both, and
[docs/MACOS.md](docs/MACOS.md) covers them.

---

## Power

Almost all of this board's draw is the radio, not the processor: roughly
100–120 mA with WiFi awake against 30–40 mA with modem sleep on.

That is an awkward tradeoff, because keeping the radio awake is exactly what makes
the pointer feel instant. Modem sleep parks the radio between router beacons and
you can see the stutter. So rather than making you choose once and live with it,
the default decides per moment.

| Mode | What it does |
|---|---|
| Performance | Radio always awake. Lowest latency, highest draw. |
| **Balanced** *(default)* | Awake while a dashboard is connected, asleep once none is. Costs nothing you can feel. |
| Saver | Radio always asleep. Lowest draw, and the pointer stutters. |

The bigger saving is **turning the access point off when it is unused**. An access
point beacons whether or not anyone is listening, so once the board is reachable
over your home network the AP is pure cost — and pure attack surface. Turn it on
in Settings → Power. **Holding BOOT for two seconds always brings it back**, which
is the guaranteed way in if anything goes wrong.

CPU frequency scaling is deliberately not offered. It saves far less than the
radio does, and it changes the clock the serial port derives from — not worth
risking the cable that is your recovery path for a few milliamps.

---

## How it works

Three ways in, one way out. All three speak the same JSON commands:

```
serial (CH343, 115200)   ─┐
HTTP   :80 /api/command   ─┼─▶  command dispatch  ─▶  USB HID  ─▶  the PC
WebSocket :81             ─┘
```

- **WebSocket** carries pointer, joystick and knob traffic as **binary frames**.
  This matters more than it sounds: the ESP32 core's `WebServer` has no HTTP
  keep-alive, so one POST per pointer event costs a full TCP handshake. That was
  the difference between a laggy cursor and a smooth one.
- **HTTP** serves the dashboard and stays as a fallback for commands.
- **Serial** is never gated by the PIN, so a cable is always a way back in.

**Nothing in the main loop is allowed to block.** That loop services the socket,
the web server and the pointer stream, so anything that waits freezes the
dashboard — and a long enough freeze drops the connection. Joining a network and
scanning for networks both used to block for seconds; both are now state machines
that report progress the dashboard polls and narrates live.

Settings live in NVS and survive a reboot *and* a firmware upgrade —
`flash_esp.ps1` deliberately writes only the four firmware partitions and leaves
NVS alone.

More in [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

---

## Documentation

| Document | What is in it |
|---|---|
| [docs/HARDWARE.md](docs/HARDWARE.md) | The board, the two ports, cables, the RGB LED, power |
| [HID-Fi Core build guide](https://san-gitlogin.github.io/HID-Fi/hardware/hid-fi-core/) | The printed case: 3D model, print guide and STL files ([source](hardware/hid-fi-core), personal use only) |
| [docs/FLASHING.md](docs/FLASHING.md) | Flashing from nothing, rebuilding, troubleshooting |
| [docs/MACOS.md](docs/MACOS.md) | Mac setup — the accessory prompt, the keyboard assistant, and what auto-switches |
| [docs/COMMANDS.md](docs/COMMANDS.md) | Every JSON command and WebSocket opcode |
| [docs/LEGACY_DEVICES.md](docs/LEGACY_DEVICES.md) | Which phones, tablets and browsers work, the old-browser layer, input latency, testing a real device |
| [docs/COMPANION.md](docs/COMPANION.md) | HID-Fi Companion: install it on macOS, Windows or Linux, pair, watch, fix problems |
| [docs/MINI.md](docs/MINI.md) | HID-Fi Mini, a small board in each room that hears you and presses for you: parts, wires, first start |
| [mini/README.md](mini/README.md) | The Mini's code: where what is, how a rule is changed, building and testing |
| [docs/AGENT_CONTROL.md](docs/AGENT_CONTROL.md) | Driving a computer from an AI agent: actions, steps, MCP |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | How the firmware and dashboard fit together |
| [SECURITY.md](SECURITY.md) | Threat model, and what is deliberately not protected |
| [docs/TESTING.md](docs/TESTING.md) | The one test command, every tier, testing on macOS, Windows and Linux, upgrading dependencies |
| [CONTRIBUTING.md](CONTRIBUTING.md) | Building, testing, and the constraints that will bite you |

---

## FAQ

**Does the computer need any software, drivers or admin rights?**
No. The board is a standard USB HID keyboard and mouse, so the host uses the
drivers it already has. That is why it works on the lock screen, in the BIOS, and
on machines you cannot install anything on.

**Does it work with a Mac?**
Yes. It detects a Mac automatically — passively, from how macOS sets up the
keyboard, without pressing anything — and switches the lock shortcut, gestures,
app switcher and keyboard to match. There are two one-time Mac setup steps the
first time you plug in — see [docs/MACOS.md](docs/MACOS.md).

**Windows too?**
Yes, and it is plug-and-play there. Everything that changes for a Mac stays as
Windows expects when it detects a PC. You can also pin the OS by hand in
**Settings → Computer**.

**It flashed fine, but the computer never sees a keyboard.**
You are almost certainly still on the **COM** port. Flash over COM, then plug the
**USB** port into the computer you want to control. A charge-only cable does the
same thing — use a data cable. See [the two USB ports](#the-two-usb-ports-are-not-interchangeable).

**The cursor has gone laggy. What do I do?**
Close the dashboard tab and open it again. That clears it. Lag that creeps in
after a tab has been sitting open for hours is a browser-side problem, not the
board — check the **ms** pill in the top bar, and if it still reads normal while
the cursor feels slow, the round trip is fine and the tab is the thing to
replace. The pill beside it tells you how many dashboards are connected; more
than one phone driving the board at once will also cost you smoothness, and it
turns amber to say so.

**Can the board read my screen, or tell if the PC is locked?**
No. HID is one-way: the board only sends input, it can never read the host back.
Anything the dashboard shows about the computer — volume, mute, lock state — is
what it *believes* it set, not what it observed.

**Is it secure?**
Since v3.10, each board makes its own WiFi password, so a neighbour cannot join it.
Set a 4-digit access PIN in Settings before using it for anything that matters.
Forgotten passwords and PINs are recovered over the USB cable only. See
[Your board's password, PIN and recovery](#your-boards-password-pin-and-recovery)
and [SECURITY.md](SECURITY.md).

**Can I type in my language, and emoji, from my phone?**
Yes. Write on your phone's own keyboard and send it: with HID-Fi Companion on the
computer (Mac or Windows), Tamil, Arabic, Chinese, emoji and everything else goes into
the window in front, whatever keyboard the computer is set to. A Mac asks you to allow
it once. Without the Companion, a Mac and Linux can still do it: a USB keyboard sends keys,
not characters, so the board types each one through the computer's own Unicode entry -
and that has to be switched on once: *Unicode Hex Input* on a Mac, IBus on Linux (GNOME has it).
Then turn it on in **Settings → Emoji and symbols**; the **Test** button there
checks it for you. Windows has no such way, so a PC without the Companion skips
emoji - and curly quotes and dashes from a phone keyboard
always arrive as plain `'` `"` `-`, never as garbage.

**My keyboard isn't a US layout — will passwords type correctly?**
Yes, after one check. HID-Fi Companion reads the computer's layout and the board types by
it; without the Companion, pick the layout in **Settings → Keyboard layout** (about 40 are
built in). Shortcuts and text use it at once. Passwords start using it after you tap
**Test** and see one line come out right, because a wrong password locks accounts.

**Will it work on an ESP32 board I already have?**
Only the ESP32-S3 N16R8 has been tested. Being a keyboard needs the S3's native
USB peripheral, which the original ESP32 and the C3/C6/H2 do not have. See
[docs/HARDWARE.md](docs/HARDWARE.md).

**Where are my settings kept, and do they survive a firmware upgrade?**
On the board, in NVS. A normal flash writes only the firmware and leaves them
alone; only a full erase clears them.

---

## Contributing

Issues and pull requests are welcome, and so is simply telling me it broke on your
board.

**Testing your change locally** needs no board and costs nothing:
`python tests/run.py` runs every test your machine can. The Linux-only ones run
on Linux (`tests/setup_linux.sh`), on Windows inside WSL, and on macOS in Docker
(`tests/docker/run.sh`) or a small self-contained VM (`tests/docker/vm.sh`).
Step by step: [docs/TESTING.md](docs/TESTING.md#testing-locally-from-nothing).
Using an AI agent? [AGENTS.md](AGENTS.md) is its brief, whichever tool it is.

**If this is useful to you, please star the repo.** It is the main signal that
tells me whether to keep working on it.

Fork it, build something, send it back if others would want it. One command
tells you whether you broke anything - `python tests/run.py` needs no board, and
`python tests/run.py --all` adds the hardware; see [docs/TESTING.md](docs/TESTING.md).
[CONTRIBUTING.md](CONTRIBUTING.md) covers the build, the test suites, and the two
hardware constraints that are not obvious from the code.

Good places to start:

- **Keyboard layouts other than US.** The board types US-layout ASCII today, so
  passwords and symbols come out wrong on other layouts. This is the most
  valuable open problem.
- **More shortcuts**, especially Linux desktops beyond GNOME.
- **Testing on other ESP32-S3 boards** and reporting what needed to change.

---

## License

**[PolyForm Noncommercial 1.0.0](LICENSE.md)** — free for personal projects, hobby
use, study, research, charities, schools and government bodies. Keep the copyright
notice and you are fine.

**Commercial use needs a separate license.** If you want to sell boards with this
on them, ship it inside a product, or use it as part of paid work, get in touch
and we will agree terms — usually a flat fee or a revenue share depending on what
you are building.

The same licence covers the HID-Fi Core case in
[hardware/hid-fi-core](hardware/hid-fi-core): print it for yourself, but selling
printed units, kits or the files is not licensed.

This is **source-available, not OSI open source**. That is deliberate: the work
took real effort, and I would rather share it openly with one condition attached
than not share it at all.

---

## Credits

Built by **Santhosh**.

Speech is understood with [TinyASR](https://github.com/dkaraush/tinyasr) (Apache 2.0) and
[Silero VAD](https://github.com/snakers4/silero-vad) (MIT), on your own computer ([docs/SPEECH.md](docs/SPEECH.md)).

If you build on this, credit is required by the license and appreciated well
beyond it. A link back to this repo is enough.

# HID-Fi Companion: see the computer's screen on your phone

HID-Fi types and moves the mouse on a computer; it cannot see that computer's
screen, because USB keyboards and mice only send. **HID-Fi Companion** is a small
app for the computer the board is plugged into. It shows that screen live on the
dashboard's **Screen** tab.

- The picture goes from the computer to your phone directly, encrypted. The
  board only introduces them, so its WiFi keeps carrying just the mouse and keyboard.
- It costs nothing while nobody watches: no capture, no encoding.
- It shows only the computer the board is plugged into, and stops the moment the
  board is unplugged.

---

## Before you start

1. **The board joins your home WiFi** (dashboard, Settings, Home network).
2. **The board has an access PIN** (Settings, Access PIN). Screens are never
   shared without one.
3. **Your phone is on the same WiFi as the computer.** On the board's own WiFi
   instead? Turn on Settings, Internet sharing, or join the home WiFi.

## Install

### macOS (12.3 or later)

1. Download `HID-Fi-Companion-…-macos.dmg` from the
   [latest release](https://github.com/san-gitlogin/HID-Fi/releases/latest).
2. Open it and drag **HID-Fi Companion** to **Applications**. Open it from there.
3. Its window opens and walks you through three steps. While the window is open
   the app has a Dock icon (and a place in Cmd-Tab); close the window and it lives
   in the menu bar only. It starts at login.

**The window** shows this computer (its sound switches, *Check for updates*) and
a card for each board: *Online*, *Live* (someone is watching through it), *Needs
you*, *Connecting* or *Offline*, and how quickly it answers in milliseconds -
green under 50, amber under 150, red above (a board in its power-saving WiFi mode
answers in about 100). **Details** on a card shows its MAC, address, round trip
and more, each copyable. Click a card to select it, Cmd/Ctrl-click or Shift-click
to select several, and the bar at the bottom opens, updates, pairs or forgets
them together. Boards paired with this computer but plugged in elsewhere show as
*Not plugged in*. On Linux the same window opens in your browser from the tray's
**Open window**.

**What macOS will ask, and what to choose.** These come from macOS, not from
HID-Fi; each is asked once unless noted.

| When | macOS says | Choose |
|---|---|---|
| First start | "…would like to find and connect to devices on your local network" | **Allow**. It is how the app reaches the board and your phone. |
| First start | "Background Items Added" (a notification) | Nothing. It is the start-at-login entry; the menu bar icon can turn it off. |
| You click *Allow Screen Recording* | "…would like to record this computer's screen" | **Open System Settings**, then switch on **HID-Fi Companion** under Screen & System Audio Recording. |
| Right after switching it on | "…may not be able to record the contents of your screen until it is quit" | **Quit & Reopen**. The app comes back by itself, still paired. |
| The first time a screen is shown (macOS 15 and later) | "…is requesting to bypass the system private window picker and directly access your screen and audio" | **Allow**. macOS asks this again about once a month. The app never records audio; the wording is macOS's. |
| Opening a download that Apple has not notarized | "Apple could not verify…" | System Settings, Privacy & Security, **Open Anyway**. Release builds are notarized; this is for builds of your own. |

An app you build yourself is signed only for your Mac, so macOS forgets the
Screen Recording switch whenever you rebuild it: switch it on again.

### Windows 10 and 11 (64-bit)

In **PowerShell** (Start, type *PowerShell*):

```powershell
irm https://raw.githubusercontent.com/san-gitlogin/HID-Fi/main/companion/package/install-windows.ps1 | iex
```

Before it changes anything the installer shows who publishes the app (HID-Fi),
where the download comes from (the latest release, checksum checked), what it will
do and the licence, and asks **Install HID-Fi Companion? [Y/n]** - Enter or *y*
installs, *n* changes nothing. (Scripts pass `-Yes`.) The app then has HID-Fi's
icon in the Start menu, its window's title bar and the taskbar, and is listed in
**Settings, Apps, Installed apps** with its publisher and version.

Windows asks for administrator approval **once**, to let viewers on your home
network connect (a firewall rule for Private networks only). The icon appears by
the clock; Windows may hide it under the **^** arrow - drag it out to keep it visible.
If you skip the approval - or Windows calls your WiFi a **Public** network, which
it does for a network you have just joined - Windows Firewall asks when the app
starts: choose **Allow**. Better: set your home WiFi to Private (Settings,
Network & internet, WiFi, your network, **Private network**).

Your WiFi must be set to **Private**: Settings, Network & internet, your WiFi,
Network profile type, Private.

### Linux (x86-64 and ARM64)

In a terminal:

```bash
curl -fsSL https://raw.githubusercontent.com/san-gitlogin/HID-Fi/main/companion/package/install-linux.sh | sh
```

No `sudo`. It installs for your user, downloads the H.264 encoder from Cisco
(OpenH264, checked against its known checksum), and starts the app.

- **X11 (Xorg) sessions** work today. On a **Wayland** session, choose an
  "on Xorg" session at the login screen for now.
- **GNOME** shows tray icons only with the *AppIndicator and KStatusNotifierItem
  Support* extension (Ubuntu and Fedora include it). KDE, XFCE, Cinnamon and LXQt
  show them as they are. The pairing code also arrives as a notification.

## Pair (once)

1. On the dashboard, open **Screen**. The computer appears: *"… wants to share its screen"*.
2. Tap **Pair**. The computer shows a **six-digit code** (in a window on macOS and
   Windows, as a notification and in the tray menu on Linux).
3. Type the code on the phone and tap **Pair**.

The code proves the phone and the computer are talking to each other and not to
someone in between. Three wrong codes end the attempt; start again from the app.

**Moving a board, or using two.** Each board pairs with each computer once. A
board moved to another computer asks that computer to pair (its dashboard keeps
the old one listed, as not reachable, until you remove it), and comes back to
the first one already paired. Two boards plugged into one computer are both
served: each pairs on its own, the app's menu names them by the end of their
MAC (*HID-Fi 09F7C8*), and either dashboard can watch. A board pulled out stops
its viewers at once; the other carries on.

## Watch

- **Screen tab**: the picture above the trackpad (phone upright) or beside it
  (wider screens), in a frame like a window's: the computer's name, monitor and
  frame rate in a slim bar above it, the buttons in a slim bar below (on a phone
  on its side, both share one row) - nothing sits over the picture. The frame
  takes the shape of the computer's screen, so a portrait monitor gets a tall
  picture. Pinch, double tap or the buttons to zoom.
- **Float** (window icon): keep the picture on top while you use other tabs. Drag
  it by its title, resize it from the corner, minimise or close it.
- **On its own** (arrow-out icon): a separate screen that only watches - a
  tablet, a TV's browser, a second monitor - while your phone controls. Or open
  `http://<board address>/#watch`. On a desktop: **F** full screen, **+** / **-**
  zoom, **0** fit.
- **Several monitors:** the display button on the picture (two screens icon,
  shown when the computer has more than one) picks which monitor to show; on a
  watch screen keys **1**-**4** do the same, main display first. Each phone or
  screen picks its own, so two can watch two monitors at once, and the choice is
  remembered per computer. A monitor that is unplugged while shown hands over
  to the main display, and the dashboard says which one left. Very large
  monitors are sent at up to 1920 pixels wide.
- Up to **six screens** can watch one computer at once (a wall of four monitors
  and a phone or two). A seventh waits and joins
  by itself when one closes.

## Your Minis

HID-Fi Minis are small boards that listen and press for you, one in each room. The window sets them up, names them, mutes them, looks for
one among many, brings them a new program, and says which are out of reach. The whole way, from the wires to the first sentence, is in
[MINI.md](MINI.md). Without a Mini, nothing of it is in the window.

What a Mini hears is written down on this computer and forgotten at once. Nothing of it is in the log.

## Forgot the WiFi password or the access PIN

A board without a COM port (the HID-Fi Dongle) is recovered here. Leave it plugged
into this computer, hold its **BOOT** button for 8 seconds (a pin in the pinhole)
and let go: it restarts in **recovery mode** ([RECOVERY_MODE.md](RECOVERY_MODE.md))
and its card says *Recovery mode is open*, with the time left. From there:

- **Show WiFi password** - shown in the card until you hide it (or a minute passes);
  never saved by the Companion or written to its log.
- **New WiFi password** - typed twice, 8 to 63 characters, read back from the board.
- **Reset access PIN** - four digits, or empty to turn it off. Stored passwords are
  kept if the vault has its own vault PIN; otherwise the card says how many will be
  erased and asks you to type ERASE first.
- **Close recovery mode** - the board restarts normally. It also closes by itself 5
  minutes after the last action, and when it is unplugged.

The same steps work from a terminal: `./flash_esp.sh --recover` (macOS, Linux) or
`.\flash_esp.ps1 -Recover` (Windows). Linux: if the card says the serial port
cannot be opened, add yourself to the `dialout` group (`sudo usermod -aG dialout
$USER`), log out and in.

## Factory reset

Details, **Factory reset...** on a board's card (or **Factory reset** in recovery
mode's panel) puts the board back as new ([FACTORY_RESET.md](FACTORY_RESET.md)). The
dialog lists what is erased and what stays, says which way it will go, and starts only
after you tick *I understand* and a 10-second countdown runs out - **Cancel**, Escape or
closing the dialog stops it. Then every step shows as it happens:

- **This computer is paired and the board is plugged in here:** the board restarts with
  its USB link and the erase goes down this cable. About 10 seconds; nothing else to do.
- **This computer is not paired:** the board's dashboard asks you to approve, with the
  access PIN. The dialog counts down the two minutes the request stays open.
- **Recovery mode is open:** the erase goes down its link.
- **The board is not reachable from here:** the dialog says where to go instead (its
  dashboard's Settings, on its own WiFi, or recovery mode).

The end says what happened: *Erased* and the WiFi to join, or *Nothing was changed* and
why. A board being reset says so on its card, so you can close the dialog and watch it
there.

## When something is not right

| What you see | What to do |
|---|---|
| *This computer is on X, the board is on Y: two networks* (a home whose extender runs a subnet of its own: the computer and the board each pick one) | Press **Bring the board to this computer's network**: the board moves to this computer's network (it asks first if someone is using it on its own). Or join this computer to Y. If it says the board has never joined this computer's network, add it once: dashboard, Settings, Home network |
| *Not reachable from this computer. The board was last on Y* | This computer is probably on your home's other network: join it to Y, or add this computer's WiFi to the board as below |
| *Not on this computer's WiFi* (a new place, or a WiFi the board has never joined) | The card shows the steps with the board's own WiFi name: on your phone join `ESP32-HID-XXXXXX`, open `http://192.168.4.1`, Settings, Home network, choose this computer's WiFi. The board remembers it; this computer finds it by itself |
| "Set an access PIN to share screens" | Dashboard, Settings, Access PIN |
| "… is not reachable" | Start HID-Fi Companion on that computer: macOS from Applications (it lives in the menu bar), Windows from the Start menu (its icon sits by the clock), Linux from the applications menu |
| The app says "HID-Fi is plugged in, but this computer cannot reach it" | Is the board on the same WiFi as the computer? Dashboard, Settings, Home network. On macOS, if you chose Don't Allow when it asked to find devices on your network: System Settings, Privacy & Security, Local Network, switch on HID-Fi Companion (the app's "Open network settings…" button opens Privacy & Security; choose Local Network there - macOS has no direct link to it). On Windows, set the WiFi to Private |
| Linux: no icon and no notifications at all | The desktop has no tray and no notification service (GNOME without the AppIndicator extension, some minimal desktops). The app still runs and still shows up on the dashboard's Screen tab - pair from there |
| The app's **Open the dashboard** says "This browser cannot reach the board" | The app reaches the board, your browser is kept off the local network. macOS: System Settings, Privacy & Security, Local Network: switch on your browser (the page's button opens Privacy & Security; choose Local Network there) - if it is listed several times or already on, switch each off and on again (macOS adds an entry per browser update and can keep an old one's setting) - then quit the browser completely (Cmd+Q) and reopen it: the switch applies only to a browser started after it. Elsewhere: a VPN, a proxy or a sandboxed browser. Or use another browser at the addresses the page lists |
| "This phone cannot reach …" (phone on the board's WiFi) | Join the computer's WiFi, or turn on Settings, Internet sharing |
| "Cannot reach … A firewall may be blocking" | Windows: run the installer again and approve the prompt; set the WiFi to Private. Linux: allow TCP 47800-47819 and UDP 47820-47859 (e.g. `sudo ufw allow 47800:47819/tcp` and `sudo ufw allow 47820:47859/udp`) |
| "HID-Fi is not plugged into …" | The board's **USB** port (not COM) goes into that computer |
| "Stopped for your safety" | The computer answered with a certificate the board did not vouch for. Remove it on the Screen tab and pair again |
| "Update the board's firmware to use screen sharing" (in the app) | Flash the latest firmware ([FLASHING.md](FLASHING.md)) |
| Text in another language does not arrive (macOS) | System Settings, Privacy & Security, Accessibility: switch HID-Fi Companion on, then send it again. macOS asks the first time. It only puts letters into the window in front, and only when a signed-in phone sends them |
| Text in another language does not arrive (Windows) | A program run as administrator takes no letters from others: the phone says so. Run HID-Fi Companion as administrator too, or type there with keys |
| macOS: black picture, or "… is not allowed to record its screen yet" | System Settings, Privacy & Security, Screen & System Audio Recording: switch HID-Fi Companion on. If it already looks on, switch it off and on again (macOS keeps the switch of an earlier version), then Quit & Reopen. From 4.2.2 the app does this itself: when its signature has changed (an update to a new certificate, a development build replaced by a release) and Screen Recording does not work, it clears its own old entries once at start, and macOS asks once for the new signature (`permissions.rs`). A phone watching never raises the dialog: the window comes forward with Allow Screen Recording instead |
| Linux: "this is a Wayland desktop" | Log in with an Xorg session |
| Linux: no tray icon on GNOME | Install the AppIndicator extension; the code still comes as a notification |

The lock screen, the login window and the BIOS are not shown yet: the app runs
inside your user session. For those, an HDMI capture device is the route today.

## Update

**From v4.2 the app updates itself.** When a new version is out, its window
says so: **Download**, then **Install and restart** - it checks the download
against HID-Fi's signed release, puts it where the app is, and starts it; your
pairings and settings stay. If it cannot (a folder it may not write to), it opens
the installer instead and says why. On a Mac, the update from 4.1 asks for Screen
Recording (and System Audio Recording) once more; from 4.2 on, never again.

**Which version you have:** the app's menu (tray or menu bar) shows *Version
4.2.0* above Quit, and its window shows it next to the name. From a terminal:
`hidfi-companion --version` (on Windows its output must be redirected, since
it has no console).

You never need to quit the app first:

- **macOS:** drag the new version over the old one in Applications; the running
  app notices and restarts itself into it.
- **Windows and Linux:** run the install line again. It closes the running app,
  waits until the old program file is free, puts the new one in place, starts
  it, and says which version it installed.
- **Any OS, a downloaded copy:** starting a newer HID-Fi Companion (or the
  same version from another folder) while one runs asks the running one to
  quit, and the new one takes its place. Starting the same app again changes
  nothing.

Updates from v4.0.4 on hand over like this; a v4.0.3 or older app is closed by
the installer instead.

## Remove

- macOS: Quit from the menu bar, delete the app from Applications.
- Windows: **Settings, Apps, Installed apps**, *HID-Fi Companion*, **...**, **Uninstall**
  (needs no download), or `.\install-windows.ps1 -Uninstall`.
- Linux: `sh install-linux.sh --uninstall`.

Then remove the computer on the dashboard's Screen tab.

## Build it yourself

Rust 1.89 or newer: `python3 tools/speech.py fetch` once, for the speech model, then
`cd companion && cargo build --release`. Details, tests and
the design: [companion/README.md](../companion/README.md),
[companion/DESIGN.md](../companion/DESIGN.md).

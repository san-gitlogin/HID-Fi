# Changelog

All notable changes to this project.

The version string reported by `{"cmd":"status"}` is `firmware`, e.g.
`hid_fi_v3.8`.

---

## v7.0 - 2027-01-02

- **HID-Fi understands you much better, and everything it needs is in the app** (D-90). Speech is turned into text by TinyASR now, on your own computer, as before without any cloud. 600 requests of
  real people, in many accents: 18 of 100 words wrong instead of 26. A part of what you said was sometimes lost without a word ("How much space is left on my disk?" became "left on my desk."); that
  is rare now. An answer takes 25 thousandths of a second instead of 130.
- **No download any more before you can speak.** The speech model (148 MB) was fetched at the first start; now it is part of the app and works at once, also without the internet.
  The old one is deleted from your computer, and the app needs a fifth of the memory for speech (57 MB instead of 278), and none when nobody has spoken for ten minutes.
- **"Hi ESP" is noticed more often, and talk that only sounds like it less often.** A request is no longer thrown away because the call itself was written down in another way.
- **The dashboard opens quickly, also on a busy WiFi** (D-74). It goes out compressed, 192 KB instead of 628 KB, and a browser that has it only asks whether it is
  still the same. Before, every visit fetched all of it: up to 29 seconds on a full network, or not at all. HID-Fi's program is 14 % smaller with it, and updates shorter.
- **"Blink": which one is this?** A button on every HID-Fi and every Mini in the Companion lets its light blink. A Mini in reach is told over the air, any other ESP32-C3 on
  a cable through its chip's own loader, whatever program it has; nothing on it is changed.
- **The Companion's window, clearer** (D-75): HID-Fis (wide, the logo and two USB-C ports) and Minis (small, one port) are drawn as they look, a badge says how each one is by its shape as well as its colour, and Details have the
  MAC address, the program's version, when it was last heard and what is on it.
- **A Mini that was heard and did nothing says why.** "Open Chrome" at a Mini did nothing while "Control this computer by voice" was off, and nobody said so. Now the menu bar, the
  menu and the window do, with a button to allow it. Each Mini shows the HID-Fi it is connected to and what became of its last request (never what was said), and setting one up
  says which HID-Fi it will work with.
- **A Mini whose microphone's L/R wire goes to pin 10 hears properly** (D-79, the Mini's program 1.0.2). Pin 10 was left open, the microphone changed sides all the time, and 72 % of
  the sound was missing: it rarely woke, and hardly ever understood. A loose L/R wire is noticed now.
- **A command that HID-Fi types and that arrives with a wrong letter never runs** (D-84). The computer only checked how long it was, so some changed commands were run.
  Now a checksum decides, and the command is typed again. Every version from v4.7 to v6.0 had this: please update.
- **A HID-Fi that was reset finds its way back into your home** (D-83): the Companion says that it has forgotten the home and connects it again with one click. Before, it was still
  counted as connected, the Minis did nothing, and nothing said why. Names, rooms and shortcuts stay.
- **"Control this computer by voice"** has a place of its own above the Minis; before, it was a small switch with a name that said little.
- **"Hi ESP" said quickly is recognised by the computer too**: it is written "IESP" or "ISP" then, and was thrown away. Of 25 voices through the air 24 are accepted instead of 22.
- **A conversation at a Mini** (D-81): when the AI asks "Which folder?", say "Hi ESP, Downloads". "Hi ESP, no" stops a change, a yes stays a tap. "Hi ESP, and open it" goes on
  with what was just done. Requests with a time in them ("the weather tomorrow", "a timer for ten minutes") reach the computer; they were lost. The Mini's card says how it ended.
- **When macOS asks something on the computer's screen, you hear of it** (D-82): "open my documents" stood still for two minutes when macOS wanted a permission. Now the Mini's light, its
  card, the menu bar and the dashboard say that a question is on the computer's screen, and the next request is not blocked by it.
- **Two Minis that hear the same voice do it once** (D-80): the other one falls silent, and helps only when the first could not. "Turn everything off" works. A question of the AI that
  nobody answers no longer blocks the next request, and a lamp you do not have is not passed on to the AI. The names of your programs are known when you ask for one.
- **Speak loudly, or close to a Mini, and it still understands** (D-78, the Mini's program 1.0.1): what was too loud was cut off and became another word. It turns the sound down by itself.
- **Cancel, everywhere**: setting up a Mini or a HID-Fi can be left before and while it runs; a board hidden by mistake can be shown again.
- **The Companion starts in under 0.1 s** instead of 0.8 s, asks ten boards on a hub as quickly as one, and draws a list of thousands as quickly as one of fifty.
- **A HID-Fi that lies in a drawer no longer costs the home network a search every five minutes for ever**: the searches get rarer, up to one an hour.
- **HID-Fi's logo in the menu bar and the taskbar** can be seen on any background, and a light at its corner says how things are, with a colour and a shape for each state. The menu begins with a summary: each HID-Fi, and the
  Minis together, with a picture and how they are.
- **"Cancel" right after "Install" always stops the update** (D-85). In the first moment it could be answered "Cancelled" and be forgotten: the update went on and was
  installed at the next restart. An automatic security update is no longer downloaded twice.
- **A brand-new ESP32-C3 is always offered as a new Mini on a Mac** (D-86). Often it was not shown at all, and the Companion could not be closed until the chip was unplugged.
- **More than three times the memory left on a HID-Fi with Minis** (D-88). While it started, and during every look for updates, 22 KB of its fast memory were left, in v6.0 too: little for WiFi.
  Now about 70 KB are left, and 58 KB when everything happens at once.
- **A command that hides another one in a table is always asked about, on Windows** (D-89). `ls (1)@{a=rm x}` runs `rm`, and HID-Fi's check read `a=rm`: an AI that somebody had tricked could have used it
  to delete without the question. Five forms of it, in v5.0, v5.1 and v6.0: please update.
- **On Linux**, a message from another program could stop the Companion's tray (zbus and zvariant, three security notices): updated.

## v6.0 - 2026-12-31

- **HID-Fi Mini: one in every room.** A small ESP32-C3 board with a microphone, a button and a light that belongs to your HID-Fi. Say "Hi ESP, turn
  on the kitchen light"; your own computer understands it, and when it is off, HID-Fi's own small ear still understands many of the simple sentences. No WiFi password, no cloud. What to
  buy, the wires, the first start and what it cannot do: [docs/MINI.md](docs/MINI.md).
- **The AI on your computer, asked from any room** (off until you allow it): what changes something waits for your yes on the dashboard, which shows the question
  wherever it is open; "stop" stops it, and the Mini's light says how it stands.
- **HID-Fi Companion sets Minis up**: a new board becomes a Mini with a click, gets a name and a room, a mute, and new versions over the air.
  One Mini tries a new version first; one that does not work is thrown out by itself.
- **The Minis on the dashboard**: an icon with how many are in reach opens their page: rooms, microphones, lamps, what the button presses.
- **Two Minis in earshot, one answer:** the nearer one does it, and two people at two Minis both get what they asked for. A Mini that is carried to another
  room changes to the HID-Fi that it reaches there.
- **HID-Fi's own ear comes by itself:** the Companion brings the speech model (2.8 MB) over WiFi to a HID-Fi in your Minis' home that has none, only while nobody uses it.
- **A home on two computers, a backup, and new keys** when a HID-Fi was lost or stolen; names, rooms and shortcuts stay.
- **The board no longer drops off the network when many small packets arrive over a bad connection** (D-65): joined, a strong signal, and no answer for
  up to 80 seconds. In every version before; also without a Mini.
- **A network that is in the air and lets nobody in no longer keeps the board from another saved one** (D-66), for example an extender that hangs. After three
  joins in vain the other one gets its turn, and later the board comes back.
- **Busy WiFi no longer restarts HID-Fi** (D-67, D-73). An update check beside a download, or a lot of traffic sent to the board, could restart it, and with it
  the keyboard and the mouse, which were fine; and a network too full to answer was taken for a dead one. In every version before.
- **The keyboard and the mouse no longer wait for a phone that has gone** (D-69). When one left the WiFi while the page was loading, they stood still for ten seconds, and
  for a second at every load. In every version before.
- **HID-Fi Companion's window no longer jumps in front of what you are doing** (D-70), for example a game in full screen, whenever a HID-Fi restarted or was out of reach for
  a moment. By itself it comes only when you have to do something, such as typing a pairing code, and once.
- **A Mini is understood in busy WiFi and behind an extender** (D-68): its sound travels at little more than a third of the size, and a gap of three seconds costs no word.
- **Security: what happens on the board is told only to pages that have signed in** (D-64). With an access PIN set, a device on the same network that did
  not know it could read along, also what terminal tasks print. It could not do anything. In v5.1 and before: please update.
- **AI commands:** three odd ways of writing hid a command from the check: on Windows a block behind a bracket and an option, and a command glued to the end of a `do` loop; in
  bash a `case` behind a redirection. Now HID-Fi asks about them every time. In v5.1 too.
- **The Companion's own speech model prints nothing**, and other ESP32 boards on the computer are no longer shown as HID-Fi.

## v5.1 - 2026-12-27

- **The board no longer gets stuck or restarts after a dropped connection**: when a server cut the connection during an update check
  or download, HID-Fi released the same memory twice. WiFi could stop working, or the board restarted. In every version up to v5.0.
- **A WiFi that dies right after joining is noticed too** (D-59): the board joins again by itself instead of staying "online" with
  nothing getting through.
- **Asked to move to another network, the board goes there**: once in a while a computer on the old one pulled it straight back.
- **Any keyboard layout** (D-56): HID-Fi types by the computer's own layout - French, German, Turkish and every other. HID-Fi
  Companion finds it by itself; without it, pick it in Settings, Keyboard layout. Shortcuts now mean the letter: on a French
  Mac "Select all" was "Quit" and "Lock" did not lock. On a US keyboard nothing changes.
- **Passwords on other layouts**: tap Test, compare one line, and passwords use the layout too. A saved computer keeps the
  layout of its sign-in screen. A password with a letter the keyboard does not have is never half typed.
- **Type in any language** (D-57): Tamil, Arabic, Chinese, emoji - write on the phone's own keyboard and send. HID-Fi Companion
  puts it into the window in front, whatever the computer is set to (Windows, macOS, Linux with X11). A Mac asks for permission once.
- **The AI types any language too** (D-58): in one go, in its place between the keys, after your yes as always. Before, it left
  out every letter the keyboard does not have.
- **It says when nothing happened**: Lock never says "Locked" when no key was pressed, nor Unlock "Unlock sent".
- **On-screen keys by place, for games**, on computers that are not set to US.
- **AI commands on Windows**: a block of commands written in an odd way right behind an option was not looked into; now it is
  asked about every time.

## v5.0 - 2026-12-25

- **Ask in the AI tab and it is a conversation** (D-41 to D-47): each step in plain words with its time, the answer on
  the phone, and "Ask for more" to go on. Stop ends it at any moment; when the AI needs to know something it asks with
  buttons to tap. Needs HID-Fi Companion and Claude Code on the computer.
- **Fewer questions, same care**: looking something up runs at once. Changing something needs one yes for the task.
  Deleting is asked every time, and some things are never done. What HID-Fi cannot read for certain, it asks about.
  Mac, Linux and Windows PowerShell each have their own rules.
- **Remembered tasks**: tap "Remember this task" and it runs next time by itself, without any AI - typed ("play nbx" and
  Enter), spoken or tapped. It is tried out before it is offered to you, looks things up fresh each time, and stops when a
  step does not come out right. Change its values, extend it, or forget it whenever you like.
- **A sleeping computer is woken first** when you ask it something and it allows that.
- **The AI can press keys and look at the screen** through the board - each only after your yes, and keys only for the
  app they were meant for.
- **Other AI apps can use the same hands** (D-48): switch on "Let other AI apps use HID-Fi" in HID-Fi Companion and
  copy the setup text into an app that speaks MCP. Off unless you switch it on; the same questions are asked.
- **Interrupted updates**: a board whose update was cut off by power, a restart or the WiFi says so and offers it again.
  "Check for updates" always answers.
- **Notices** are a soft capsule without a coloured edge.
- **Fixes**: after HID-Fi Companion restarted or updated, a phone could be refused for ten minutes; now it is back within
  seconds. HID-Fi Companion on a Mac no longer crashes when it quits after voice was used. "What uses the memory" on a
  Mac counts as Activity Monitor does.

## v4.9 - 2026-12-23

- **HID-Fi Pocket - your boards on your phone** (D-40): in HID-Fi Companion tap **Add to your phone** and point the
  phone's camera at the code. **iPhone**: the HID-Fi Shortcut - open a board, see how it is, and ask your
  computer's AI (Claude or Antigravity) by typing or speaking - from Shortcuts, Siri, the Home Screen or the
  Shortcuts widget; plus a Home Screen icon per board that opens its dashboard full screen. **Android**: the new
  HID-Fi app (`HID-Fi-Pocket-4.9.0.apk` below) - your boards with their state, a Home screen widget, long-press
  shortcuts and a Quick Settings tile. Nothing secret goes to the phone: the dashboard still asks for the PIN, and
  the code works for 10 minutes.
- **Board names** (D-39): give a board a name you will recognise - in Settings, "This board", or from HID-Fi
  Companion ("Use this computer's name" in one tap). The dashboard, its browser tab, the Companion and phones all
  show it. The board's WiFi name does not change.
- **The board's WiFi in HID-Fi Companion**: which network each board is on and how strong its signal is.
- **A calmer dashboard** (docs/DESIGN_REVIEW.md): one main action per card; red only for what cannot be undone;
  long help shows two lines and "More"; names wrap instead of losing their ends; the phone keyboard's function keys
  as an even block; Mac shortcuts as the symbols macOS uses (⌘ ⌥ ⇧); notices above the tab bar, never over the
  header or a popup; each macro marked with its initials; icon pickers in words.
- **Fixes**: an unknown microphone error no longer says the microphone "was not allowed". With Reduce Motion switched
  on, the floating screen no longer covers the last button of a page.

## v4.8.1 - 2026-12-17

- **Voice** (D-36): tap the mic in the top bar - on any tab - and say what you want done. Your speech is turned into
  text **on your own computer** by HID-Fi Companion (no AI, no internet, nothing sent anywhere else; about a tenth of
  a second per command). The words come back to the tab you were on, with the tasks that match; nothing runs until
  you tap it, and a task that deletes or shuts down still asks twice. Hold to talk, or tap to start and tap to stop;
  up to a minute; Cancel; a recording is kept if the WiFi drops (Send again). The first time on a phone, the
  browser asks about your computer's certificate (it is your own) and for the microphone. **On an iPhone**, to stop
  Safari asking every time: tap the page icon left of the address, then ..., and under Website Settings set
  Microphone to Allow - the voice page shows you where.
- **Wake your computer over WiFi** (D-35): Session tab, "Wake <computer> over WiFi" - for a computer that is asleep
  and allows it (most laptops cannot be switched on this way once shut down).
- **Ask uses the AI you already have** (D-37): Claude Code, or Google's Antigravity. When the AI asks you something
  back, answer right there - the conversation goes on with everything so far.
- **The dashboard on a phone**: tab titles never cut; Gamepad (beta) moves to Settings until you switch the
  controller on, so the tab bar has room; text boxes no longer make an iPhone zoom; long sentences show in full.
- **Fixes**: Grab / drag no longer leaves the mouse button held on the computer when the phone locks or you switch
  apps; closing the PIN prompt no longer stops it from coming back; Settings values wrap at words; HID-Fi Companion
  on the computer itself starts the screen's sound muted (it would echo) - one tap plays it.
- **Update notes read properly** in HID-Fi Companion and the dashboard; a board plugged in by its COM cable only is
  explained on its card.
- **Security**: a voice link can never be used to watch the screen; the computer's speech engine cannot be flooded.

## v4.8 - 2026-12-16

- **An AI tab** (D-32): everything AI in one place - the computer tasks, Ask Claude, and a new **Terminal**. The
  terminal keeps every command run on the computer (a task, Claude's step, or one you type at its prompt): the
  command, what it printed - in colour - and how it ended, with the time. It says before anything runs whether the
  command runs hidden through HID-Fi Companion (at once) or is typed by the board. Command history with the arrow
  keys, Stop (or Ctrl+C), Copy, Clear, text size, line wrap, full screen, and "Jump to latest" when you scroll back.
  A command that can delete or shut down runs on the second press. On phones the task tabs are one row that scrolls
  sideways, so tasks show without scrolling; the bottom bar keeps every label with nine tabs.
- **HID-Fi Companion names your computer's network correctly** (D-33). At a second home with the same kind of
  address (192.168.0.x is common), it said the computer was on the other home's network and offered to move the
  board there. The board now names a network only when both the address range and the router match; otherwise it
  says "a network the board does not know" - never a guess, never a move to somewhere else.
- **A board that moved to another of its networks is found again**, and only by its own MAC; the Companion no longer
  shows it "Not plugged in" at an old address. **A board plugged in by its COM cable only** is said so, with what
  to plug in instead. **A new Companion finds its board on an extender's own subnet** next door (D-34).
- **Busy networks no longer slow the Companion down**: when it looks for a board it asks many addresses at once.
- **"Open dashboard"** no longer suggests the board's `.local` name when the board is on another network (that name
  cannot reach it there).
- Tests: the Companion's own tests now run in every release check; a simulation of 20,000 homes with colliding
  networks; the new behaviour proven on real boards (docs/TEST_PLAN_PRESENCE.md).

## v4.7.1 - 2026-12-12

- **Computer tasks, redesigned** (D-31): one short card instead of a wall of buttons - a search box that finds a
  task or asks Claude, a tab for each kind of task (all visible at once), and rows that say what each task does.
  Tapping a task opens a sheet that shows what will happen, how it runs and how long it takes; Run is there, and a
  task that deletes, restarts or shuts down asks twice on the button itself. The result appears right there: the
  steps (typing, running, result) with a progress bar and elapsed time, the output - a short answer such as an
  address shown large - and Copy, Run again and Stop. Closed while it runs, the result keeps arriving in the card.
  Built for everyone: 44 px targets, screen-reader labels and live status, arrow keys between the tabs, a clear
  focus ring, and readable contrast.
- **Tasks run hidden through the HID-Fi Companion when it is running** on that computer - no window, no typing,
  usually under a second. Without it the board types, as before.
- **Typed tasks are faster**: about 22% less is typed for the same safety check, and on a Mac the keys now really
  go out at 1 ms - they had been going out at 6.6 ms. "My IP address": 7.1 s -> 5.3 s on a Mac; most of what is left
  is macOS opening Terminal.
- **HID-Fi Companion no longer shows a board as "Recovery mode" by mistake** (D-30): a board plugged in moments
  before was asked once, did not answer yet, and stayed labelled so. Only a board that confirms it is in recovery
  mode is shown that way, and a board that did not answer is asked again.

## v4.7 - 2026-12-11

HID-Fi becomes a helper you run from your phone: everyday jobs on your computer in one tap, or in your own words
with Claude - and the AI you use is always visible and can be paused.

- **Computer tasks from the phone** (Keys tab; D-24): 36 everyday jobs on macOS, Windows and Linux - network,
  Wi-Fi, system, memory, processes, services, storage, screen, sound, power, updates, clipboard - plus your own
  command, and 7 board keys (volume, mute, media, brightness). The board opens a terminal, types the command,
  and the output and exit code come back to your phone down its own USB cable - nothing installed on the
  computer. You see each command first; anything that deletes, restarts or shuts down asks twice. Every
  failure says what to do (the computer locked or asleep, nothing back, a command that failed and why).
- **Fast, and a mistyped command never runs** (D-28): tasks type about 2.5 times faster. The command travels
  encoded with its length, so if a computer misses a key nothing runs and the board types it again slowly.
  Any text works, accents and emoji included. The task's terminal window closes by itself, also after Stop.
- **Ask in your own words, with your own Claude subscription** (D-27, D-28): no API key. Claude Code on your
  computer turns the request into steps - commands, or the board's keys - and sees each result before the next,
  until the job is done. With the HID-Fi Companion the steps run hidden, with no window at all; without it the
  board types them. Read-only steps can run without asking; changes always ask.
- **An AI using the board is never hidden** (D-25): every phone shows "An AI on <computer> is using the board",
  with Pause - keys released at once, its commands refused until you let it continue.
- **HID-Fi Companion: asks Claude and runs steps hidden** for the phone, only for a board plugged into its own
  computer, and only with a ticket from that board (an access PIN is needed, as for screen sharing).
- **A board that stops hearing your network fixes itself** (D-29): once a minute the board pings your router.
  If the router stops answering while the WiFi still says "connected", the board joins the network again; if
  that does not help within a minute, it restarts (about 3 s) - never while a phone is connected to it. Found
  by the release's own tests: Espressif's WiFi driver can wedge after a run of dropped connections and leave a
  board "online" but unreachable until it was unplugged (v4.6 too). A router that ignores ping never triggers
  any of this.
- **Fixes:** a Stop that landed just before a task's command started could let it run anyway - now it never
  starts; the agent link no longer loses output from fast commands; tasks never freeze the board while typing;
  Linux "Quit an app" works for long app names; macOS Terminal's session saving no longer rewrites your shell
  history when a task ends.
- **Known issue (not new):** under a burst of dropped connections the WiFi driver can very occasionally crash
  the board, which restarts by itself in about 3 s (1 run in 8 of a stress test, on v4.6 as well). Tracked in
  docs/TESTING.md (wifi_tx_panic).

## v4.6 - 2026-12-10

- **Switch the pointer between relative and absolute instantly, with no board restart** (D-19). Both
  pointers are now always present; switching never reboots the board, and a held button is released when the
  mode switches so nothing stays pressed. Clicks, the wheel and pan always go out on the relative mouse (D-23):
  with buttons in both pointers a Mac lost every click after a relative move - found by the release's own
  hardware tests before it shipped.
- **AI agent link** (D-20): a computer paired through the HID-Fi Companion can drive the board over its own
  USB cable for an AI assistant on that computer - typing, keys, the pointer and status only, every command
  signed with the pairing so no other program can use it, and never the PIN, the vault, WiFi or settings.
  Off until switched on.
- **Switch the AI agent link on from the dashboard** (D-21): Settings > "AI agent link", explained before it
  is used. Switching it on over WiFi needs an access PIN, like sharing the home internet; no COM cable needed.
- **Unknown key names are reported**: `press` now answers which names the board did not recognise instead of
  pressing nothing silently.
- **A failed update is always reported**: an update whose self-test fails says "rolled back" on the next start,
  even when the version that failed is the one already running (a deliberate reinstall). Since v4.5.1 that case
  said nothing.
- **Security (Companion): serde_json 1.0.157** - fixes RUSTSEC-2026-0649, -0650 (a deep untrusted JSON
  value could overflow the stack) and -0659. The Companion parses replies from boards on the home network.
- **HID-Fi Companion no longer shows a board with the AI agent link as "Recovery mode"** (D-22). A board's own
  USB serial is now also the agent link; the Companion only shows recovery mode when the board confirms it.
  A new Companion window test, made from the app's real recovery worker, guards it.

## v4.5.1 - 2026-11-26

A fix release: please take it.


- **Screen tab: "Tap for sound" no longer covers the toolbar, and tapping it never
  freezes the picture** (owner, board 09F7C8, 2026-11-26). The button is a pill over the
  picture, centred above the toolbar (below it on a phone on its side; below a wall
  tile's bar), clear of every control at every size. On iPhone and iPad the sound now
  plays through an `<audio>` of its own and the picture's `<video>` stays muted and is
  never played again, so tapping for sound cannot touch the picture; and a live
  picture that a browser pauses (a refused sound, a call) is played on, muted if it must
  be. Five new scenarios, in Chromium and with an iPhone's behaviour simulated.
  `HIDFI_UI_BROWSER=webkit` runs the ui tier's browser fixture in WebKit.
- **No more confusing update notices** (owner, 2026-11-26). A board running 4.5 could
  say "the update to 4.5 was not kept - went back to 4.5" (an old rollback record, with
  4.5 installed again later by cable or another update): such a record is now no news.
  And a phone opening the dashboard days after an update was told "Updated to 4.5" as if
  it had just happened: the board now marks an outcome `fresh` only in the session the
  update ended, and the dashboard announces only that. Rule tests (two new cases and a
  planted bug), a scenario, and the test helpers now remember every notice the page
  showed, so "shown once" and "never shown" can no longer pass because a notice faded.
- **Companion:** `tests/latency_view.py` measures the Screen tab's capture-to-present
  latency in real Chrome (from Wi-Live); 1080p p50 26 ms, p99 43 ms. Wi-Live's playout
  delay 0/0 was tried and measured worse here (p50 38 ms), so it is not taken.

## v4.5 - 2026-11-25

### Firmware and dashboard

- **Typing speed.** Keyboard tab, "Typing speed" (closed until you open it): Fastest (the
  board's own pace, as before), Quick, Natural, Slow, or any pace from 1 to 60 characters a
  second, and an optional natural rhythm. While a paced text types, Pause and Stop appear
  under the text box. The text now types from the board's loop, so the trackpad and the
  dashboard stay responsive through a long text, and a shortcut sent meanwhile goes after
  the text, never inside it. Shortcuts, macros and saved passwords keep full speed.
  Commands `type_settings`, `type_pause`, `type_stop`; event `type_done`. DECISIONS.md D-18.
- **Two homes on one subnet are two networks.** The board tells saved networks apart by
  subnet and router (it learns each router after joining), so the owner's hometown
  extender and his Bangalore router - both 192.168.0.x - are no longer taken for one.
  Nothing is asked of anyone. DECISIONS.md D-16.
- **Tests never drop off the home router.** Rehearsed network moves happen in the board's
  logic while the radio stays connected; status counts real joins (`radio_joins`,
  `radio_drops`) and the test run fails a rehearsal that causes any. DECISIONS.md D-17.

## v4.4 - 2026-11-25

### Firmware

- **The board says how hot it runs.** `status` carries `temp_c` and `temp_peak_c`
  from the ESP32-S3's own die sensor, read every 2 s; the new `temp_log` returns
  the last four hours, one point a minute, gaps kept as gaps. Settings > Device
  shows it. It is the die, not the air, for comparing and for trends
  (docs/HARDWARE.md, "Heat"). DECISIONS.md D-13.
- **A shortcut no longer freezes the trackpad.** `press` (shortcut buttons, quick
  actions, knobs, Enter in the text tab) held the board for 150 ms per shortcut;
  with one five times a second the dashboard's ping went from 8 ms to a 96 ms
  median. It is queued now and the loop advances it: the host sees the same keys at
  the same moments, and the ping stays at 8 ms. Anything that types first finishes a
  queued shortcut, so keys never arrive out of order - and so does a key, a click or
  a scroll from the dashboard's keyboard or trackpad, which would otherwise get the
  shortcut's held Ctrl (Ctrl+V for a "v", a Ctrl-click).
- **Watching costs no latency.** The sensor has its own low-priority task on the
  other core, never the input loop; every read is timed and three slow reads in a
  row switch it off for good (`temp_us_max`, `temp_off`). Measured against v4.3.1
  on the same board: serial, dashboard ping and ping under a pointer stream all
  unchanged.

### Dashboard

- **The power card no longer says "Radio sleeping" while the access point is on.**
  Espressif's modem sleep works only when the board is a station alone, so the
  access point keeps the radio awake whatever the power mode asks; the card now
  says so.

### Companion and firmware: two networks in one home

- **"This computer is on X, the board is on Y: two networks"** instead of "not on this
  computer's WiFi - set it up", with **Bring the board to this computer's network**
  (signed with the pairing; it asks first if someone is using the board on its own
  network). A board the Companion cannot reach at all is "last on Y". DECISIONS.md D-14.
- **The Companion finds the board without mDNS** - which does not cross from one
  subnet to another's: the board's last four addresses, the ARP table for
  its MAC, and the subnets of its saved networks, rate-limited.
- **Fixed: a computer on the extender's own subnet counted as right on the board's
  network** (its traffic arrived with its own address); it anchored the network and
  made a move ask about "someone using it". Now it must also be inside the board's
  subnet; after a move nobody counts until their next heartbeat.
- **Fixed: "prefer this network now" lost its own answer,** because the board left
  before the reply did. It answers first and moves 3 s later; a newer choice in
  those 3 s replaces the waiting move.
- **Fixed: with its preferred network away, the board stayed on the louder one.**
  Brought to a hotspot that was then switched off, the board fell back to the louder
  network of the home - an extender with its own subnet, which the owner's computer
  on the main router cannot reach - and stayed there for good (since v4.3). It now
  goes to the network used most recently that is in range, never away from someone
  using it, and the preferred one wins again when it is back. DECISIONS.md D-15.
- **A cable update survives a lost reply.** Over the board's own USB port, about one
  update in five stopped with "no answer from the chip" on the owner's hub, and left
  the board waiting in update mode until it was unplugged. A lost reply or a port that
  drops now makes the Companion find the same board again by its MAC and go on where
  it stopped (the journal; the running firmware is untouched until the switch), up to
  three tries; if it still fails, the board is sent back to its firmware, never left
  in update mode.
- **A board that left this computer's network is said to have left it.** Online and
  then gone where this computer cannot reach (the extender's own subnet, seen from the
  main router), the card said "Connecting to <its old address>..." for ever. After 20 s
  it now says "Not reachable from this computer. The board was on X with this
  computer, and has left it", and how to bring it back from a phone; it never tells
  the person to join the network this computer is already on.
- The Companion never stalls finding a board: the ARP nudge and the subnet sweep run
  on a thread of its own, and every address the ARP table lists for the board is
  tried (an old lease's entry lingers beside the new one). A "Bring" outcome stays
  on the card for 2 minutes at most, or until the board's network changes, so a
  move that did not happen gives the button back. On Windows, reading the ARP table
  no longer flashes a console window.

### Tools

- **`tools/thermal_watch.py`** logs a board's temperature for hours with no one at
  the keyboard, reads the board's own log for the time it was not watching, and
  reports by itself when the board was put in its case or taken out, never blaming
  the case for the board's own load (a restart, the radio waking, a dashboard left
  open). No network names or anything personal in its logs. HTTP only, never a
  WebSocket, every 10 s at the fastest, slower while the board is in use or
  answering slowly (a slowed pace is not mistaken for a gap that reads the log).

### Dependencies

- Companion: `url` 2.5.9 (RUSTSEC-2026-0592), `cookie` 0.18.3 (RUSTSEC-2026-0594),
  `rustix` 1.1.6 (RUSTSEC-2026-0486). None is reached as far as we can find - `url`
  and `cookie` come only through the window toolkit (tao, wry), the Companion never
  calls `Url::origin()` or uses private cookies, and never touches extended
  attributes - updated anyway, so nobody has to take that on trust.

### Tests

- **End-to-end runs with nobody at the Mac.** The run opens the test page in a
  plain Chromium window, and the board itself clicks it once macOS shows that window
  in front under the cursor. Every command checks the page's focus and macOS's
  frontmost app; a canary typed first must arrive exactly, or the run fails - it
  never passes on a page that received nothing. A browser under Playwright control
  was tried first and rejected: it emulates focus, and the canary showed keystrokes
  going elsewhere (docs/TESTING.md).
- **The memory soak measures after warm-up.** Measured from the boot it called the
  board's settling a leak, on the released v4.3.1 as on this firmware; over 8000
  commands the heap came back. It still fails a planted 16-byte-per-command leak.

### HID-Fi Core case (rev C)

- **The base clicks shut like a remote's battery cover.** The first print fitted
  the board perfectly but its base did not close: the tongue had 0.1 mm of room in
  its slot, less than a print's layer line, and a press-fit peg snapped when the
  base came off. Now two 1 mm tabs hook in at the front and two flat spring beams
  click their catches into a window in the back wall; a fingernail through the
  window opens it. 0.3 mm round every fit, so a coarse print still closes.
  DECISIONS.md D-12.
- **Bigger side vents.** The closed case ran the chip at 57 °C under full load
  (six screens, trackpad, keyboard); the side gills are 1 mm taller and the base
  blades a little wider, about 21 to 34 mm² and 87 to 95 mm² of open area. Every
  fit, overhang and wall check still passes.
- `kit-test.stl` is both coupons and a plate; `latch-coupon.stl` is new; the peg
  gauge and the light pipe are gone (the light shines through a cross cut in the
  lid).
- `tests/static/test_shell_print.py` measures every gap on the published meshes and
  checks each print file is a closed, licensed solid.

---

## v4.3.1 - 2026-11-11

### Firmware

- **Reach the board by name, wherever your devices are.** A board is on one
  network at a time, and its `.local` name only works on that one.
  - **Only devices directly on the board's network count as using it:** a page
    opened by the name, one that can reach the name (`net_here`), or a Companion
    whose own address matches. Devices routed in from another network (a router
    behind a router) no longer pin the board to the wrong network.
  - **A phone on the other network is told what to do:** a banner offers **Bring
    the board here** (pick your WiFi; it asks first if someone else is using the
    board) or **Use the board's own WiFi**, where the same address works.
  - **Joins the strongest access point of a network.** The ESP32 core took the
    first one found.
  - **Roams within one network** when the current access point turns weak
    (below −70 dBm, another at least 10 dB stronger, nobody using it), and never
    between networks on strength. DECISIONS.md D-10.
- The Companion reports which address it used to reach the board (`via`).
- **A board taken down to an older version and back keeps its network.** v4.2.2
  saves the network list without v4.3's "used" marks, and v4.3 seeded the
  network the board was last on only once (a flag). A board flashed down and back
  up therefore had no preferred network and could join a stronger router nobody
  uses. Now it seeds whenever no network is marked used (DECISIONS.md D-09,
  revised). Proven on 09F7C8: down to v4.2.2 and back, it kept a preferred
  network.
- **"Move it now" counts everyone using the board, whoever asks.** Asked over USB
  or HTTP, the board still skipped the last browser that had sent it a command,
  so it reported one user fewer than there really were. Found on 09F7C8 (the
  Companion alone counted 1, the Companion plus a signed-in page also counted 1);
  now 1 and 2.

- **An update check gets past a dead server address.** GitHub's download host
  has four addresses. From the owner's home network one of them did not answer,
  and the board kept trying the same one, so every check failed. The Mac beside it
  worked because it moves on to the next address. Now a failed connection makes
  the board ask for the address again, and the next try reaches a working one.
  Proven on 09F7C8: 4 of 4 tries failed before; the second try passes now.
- **A failed update connection says where it stopped** in the board's log: the
  name, the connection, the TLS handshake (with mbedTLS's reason) or the answer,
  and which address it tried. Before, it said only `no connection (-1)`.
  DECISIONS.md D-11.

- **The board says why it last restarted:** `reset_reason` in status and in the
  boot event (`power_on`, `software`, `panic`, `task_watchdog`, `brownout` ...), and
  `Last restart:` on the serial banner. A brownout (the supply dipping while the
  radio transmits, from a weak USB port, a thin cable or a running-down battery)
  used to look like a random restart.
- **New static guards for ESP32-S3 hardware rules:** every pin the firmware
  touches is a named define, never a strapping, flash, octal-PSRAM, USB or UART0
  pin (GPIO0 stays the BOOT button by design), and any analog input is on ADC1,
  which keeps working while WiFi is on. `tests/static/test_hardware_rules.py`.

- **"Bring the board here" right after adding a network goes where asked.** A join
  still on its way finished even after "move now", and the board sat on the network
  it had been joining - thinking it was the asked-for one - until its next look two
  minutes later. The asked-for network is now joined at once, replacing the one on
  its way. Found by the new rehearsal tests on 09F7C8.

### Tests

- **Where the board goes is rehearsed on the real board, with nobody walking about.**
  `net_sim` (USB only) puts made-up networks into the board's scans, says where
  the owner's devices are and runs the timers faster; the shipped firmware then
  decides on the real radio. `tests/board/test_networks_rehearsed.py` covers
  coming home, never hopping on strength, a restart, following the owner to a
  hotspot and back when it goes, Bring-here out of range, roaming only when nobody
  uses it, an extender, and move-during-a-join. The phone hotspot carried about by
  a person (`test_two_homes.py`) is no longer needed for any of it.
- **A phone on another network, through the real dashboard:**
  `tests/board/test_reach_by_name_live.py` opens the board in Chromium by name, by
  address, and by address with the name made unresolvable (as behind another
  router), and checks the banner, both of its buttons, "asks first when someone is
  using it", and what the board counts.

### Dashboard

- **The Trackpad tab no longer scrolls itself on open.** The trackpad's element
  had the id `pad`, the same as the tab's address (`#pad`), so the browser
  scrolled to it as the page settled: 14 px of the page went missing on every
  load, and with the network banner showing, the whole banner. Found on 09F7C8.

## v4.3 - 2026-11-07

Recovery and factory reset without a COM cable; old phones and tablets; input with no frame waits; the network your devices use.

### Firmware: the network your devices use, not the strongest

- At home with two routers, one board joined the stronger one (ARVISANTU C6, its
  own subnet) while the Mac and the iPad were on ARVISANTU EXT, so nobody could
  reach it. The board now learns where it is used and prefers that network:
  - It learns from a dashboard signed in over the home network, and from the
    paired Companion, which ranks first.
  - Strength still decides between a router and its extender (same subnet), and on
    a board nobody has used yet.
  - A board nobody uses on one network tries the others once, after 5 minutes.
  - A board off its preferred network comes back to it.
  - It never moves while you are using it.
- Settings marks the **preferred** network and offers **Prefer** (new
  `wifi_prefer`). Status adds `wifi_preferred` and `wifi_choice`, and moving
  pushes `wifi_moving`.
- New: [docs/DECISIONS.md](docs/DECISIONS.md), which records why each behaviour
  is the way it is, with the tests that hold it. A static test fails if a named
  test disappears.
- Tested on the host against an independent version of the rules, on 4,000
  random homes, and the board model against the firmware's code on 1,500 more.
  Planted bugs in each rule are all caught.

### Dashboard: old phones and tablets, and input latency

- **Works on iOS 12.** An iPad Air, iPad mini 2 or 3, iPhone 5s or iPhone 6 (all
  stopped at iOS 12.5.7) showed a broken page: the trackpad had no height,
  buttons ran together, and no touch did anything (iOS 12 has no pointer
  events). A layer built into the page now fills in what an older browser lacks:
  - the stylesheet is rewritten into equivalents it can read;
  - flex gap and aspect-ratio are emulated from the browser's own layout;
  - touches become pointer events.

  Layout matches the modern page to the pixel on every tab. Tested on a real
  iPad Air (iOS 12.5.7). Safari 12+, Chrome 79+ and Firefox 75+ are covered;
  current browsers never run the layer. See docs/LEGACY_DEVICES.md.
- **The trackpad sends the moment a finger moves,** not on the next frame. With
  a slow redraw (20 ms per frame), movement went from 20.8 ms to 0.1 ms. Nothing
  runs while the trackpad is idle; before, a loop ran every frame for as long as
  the page was open.
- **Key presses allocate no memory** (each key's messages are built once), so a
  key never waits on garbage collection.
- **The gamepad sends from the touch too.** It used to send once a frame, for as
  long as the page was open; a button tapped within one frame then reached the
  computer as a release only. The stick and knobs no longer re-measure
  themselves on every move.
- **Every combination of missing features tested:** 63 real mixes of the five
  checks plus flex gap, each laid out to the pixel, with touch-only input.
- New: `tests/ui/legacy/` (layout to the pixel with iOS 12's gaps, touch-only
  input, no busy loops, a latency budget), `tests/perf/latency.py` and
  `tests/support/live_board.py` for testing a real device.

Recovery of a forgotten WiFi password or access PIN no longer needs the COM
cable, so a board with one USB port - the HID-Fi Dongle - can be recovered.
Recovery is still USB only, and holding the board is still the proof.

### Firmware

- **Recovery mode.** Hold BOOT for 8 seconds and let go: the board restarts once
  with a serial link on its own USB beside the keyboard and mouse, for 5 minutes
  after its last command (`recovery_exit`, a reset or unplugging close it sooner).
  The press changes nothing by itself. The link answers commands only - never the
  log, which carries the WiFi password at boot - and opens with DTR raised. At 8 s
  the board says `{"event":"recovery","state":"ready"}` (amber, three blinks) or
  refuses while a restart would cost an update (red, twice). `status` reports
  `recovery` and `recovery_left_s`. A normal boot is unchanged: its USB descriptors
  are byte-identical. docs/RECOVERY_MODE.md.
- **A serial reply is never lost to a log line.** A reply and its line end were two
  writes, and the update check logs from the other core: when the two met, the log
  landed inside the reply and the computer could read neither (3 of 1230 replies
  across six update checks). Each line is now one write - the same bytes. Found by
  the heap-under-load test; it predates recovery mode.

- **Factory reset** (docs/FACTORY_RESET.md): erases everything a person set up and
  keeps the board's own name, generated WiFi password and update journal. By whoever
  can prove the board is theirs, and nobody else: `confirm` over USB (COM or recovery
  mode), the access PIN on the dashboard, a paired computer whose erase must come down
  its own USB cable (its signed request only opens the board's USB link for 60 s with
  a one-use token), or a computer that is not paired asking and the owner approving
  with the PIN. `status` gains `fresh`, `recovery_kind` and `reset_request`.

### Tools

- `--recover --factory-reset [--yes]` / `-FactoryReset [-Yes]`, and a menu choice.
- `./flash_esp.sh --recover` and `.\flash_esp.ps1 -Recover` find a board in recovery
  mode by asking it, use it before any COM port (opening a COM port resets the
  board), close recovery when done (`--keep-open` / `-KeepOpen`), and say exactly
  what to press when no board is found.

### Companion

- A board in recovery mode gets a recovery panel in its card: show the WiFi
  password, set a new one, reset the access PIN (ERASE typed only when stored
  passwords would go), close. The password is never in the app's model, log or
  store. macOS, Windows and Linux.
- **HID-Fi's icon wherever the app shows.** macOS: a Dock icon (and Cmd-Tab) while
  the window is open, the menu bar only once it closes. Windows: the .exe carries
  HID-Fi's icon and its publisher, product and version, so Explorer, the Start
  menu, the title bar, the taskbar and Task Manager show the mark instead of a
  blank, generic icon.
- **The Windows installer asks first.** It shows the publisher, where the app comes
  from (checksum checked), what it will do and the licence, then asks
  `Install HID-Fi Companion? [Y/n]` (`-Yes` for scripts). The app is listed in
  Settings, Apps with its icon, publisher and version, and Uninstall there works
  offline.

- **Factory reset from the app**, with no pin in a pinhole: Details, Factory reset...
  - warning, checkbox, a 10 s countdown with one large Cancel, then every step live and
  a result that says what changed. A board in recovery mode or being reset says so on
  its card (amber, first, counted in the header).

### Dashboard

- Settings ends with **Factory reset**, and a request from a computer that is not
  paired opens for approval (after the PIN prompt, never over it).
- The *Forgot the PIN* and *PIN, passwords and recovery* sheets explain recovery
  without a COM port, and a board entering recovery mode says so once.

---

## v4.2.2 - 2026-10-31

A fix release for the Companion on macOS. The firmware is unchanged apart from
its number; updating the board is optional.

### Companion (macOS)

- **Screen Recording is asked for once, and it sticks.** macOS keeps a
  permission with the app's signature. After an update that changed it (4.1 to
  4.2, or a self-built copy replaced by a release), System Settings showed HID-Fi
  Companion switched on while macOS refused it and kept asking - allowing again
  changed nothing. The app now clears its own old entries once when that happens,
  and macOS asks once for the version you run. A permission that works, or a
  "Don't Allow" you gave, is never touched.
- **Watching never raises a system dialog.** A phone or browser connecting to the
  Screen tab asked macOS for Screen Recording each time it tried. Now only your
  click on Allow Screen Recording does; when someone tries to watch, the
  Companion's window comes forward once with that button.

---

## v4.2.1 - 2026-10-30

A fix release for the Companion. The firmware is unchanged apart from its
number; updating the board is optional.

### Companion

- **The window always comes back.** After the window was minimized (or hidden,
  or the app hidden with Cmd-H), "Open HID-Fi Companion..." did nothing until
  the app was quit and started again. It now brings the window to the front
  from any state, on macOS and Windows.
- **Opening the app again shows it.** Starting HID-Fi Companion while it already
  runs - from Applications, Spotlight, Launchpad, the Start menu or a
  double-click - now shows its window instead of doing nothing. On Linux it
  opens the window in the browser.
- **A new release is found even if the computer slept.** The daily look for a
  release counted only time awake, so a laptop that sleeps at night could hear
  of a release days late. It now counts time of day, and a board running a
  newer firmware than any release the app knows of makes it look at once.

---

## v4.2 - 2026-10-29

The firmware is unchanged apart from its number: this release is the
Companion's. Updating the board is optional - and the first update from a
signed release that a board can take over the air.

### Companion: a card per board

- **The Companion's window shows each board as a card**, in a grid that fits
  any window: whether it is online, live (someone watching through it), needs
  you, or offline; how quickly it answers, in ms, coloured good, fair or poor;
  its address, version, viewers; the pairing code in its own card; its update
  in one panel with its size and what is new. **Details** opens more in place
  (MAC, address, round trip, last answer, pairing), each value copyable.
- **Select one board or several** (click, Cmd/Ctrl, Shift, the box, or the
  keyboard) and open, update, pair again or forget them together - only what
  every selected board can do. From four boards, a filter.
- **Paired boards that are not plugged in** show as offline, and can be
  forgotten from here.
- **The Companion installs its own update and restarts**, in its own place,
  keeping pairings and settings; if it cannot, it opens the installer and says
  why.
- **On Linux the same window opens in the browser** from the tray ("Open
  window").
- A click in the window can no longer land on another button when a board
  appears at that moment: buttons are found by what they do, not where they are.
- **macOS keeps the Companion's permissions across updates** from this version:
  the app is signed with HID-Fi's own certificate. Updating from 4.1 asks for
  Screen Recording (and System Audio Recording) once more, then never again.
- Windows: a program the Companion starts (the browser, the new version) no
  longer holds the app's network connections open.

## v4.1 - 2026-10-29

Security: the board's web server could be crashed by anyone on its WiFi or on
the home network it joined. **Reflash every board** once this is released.

### Security

- **A single request crashed the board** (GHSA-8cmm-3887-r32j, critical, in the
  ESP32 core's `WebServer`). Every release up to v4.0.4 was built on core
  3.3.1, whose multipart parser copied a boundary of any length onto the stack
  before HID-Fi's PIN or home-network gate saw the request. Proven on a board:
  one POST, a panic one second later, a restart. Built on core **3.3.12** now,
  which refuses boundaries over 70 characters; the same requests leave the
  board running. `tests/board/test_web_hardening.py` sends them on every board
  run.
- **The access point's DHCP server** read past its buffer on a crafted request
  (GHSA-g764-gwc3-75m5, ESP-IDF 5.5.1). Core 3.3.12 brings ESP-IDF 5.5.5.
- Also from the new core: TLS client fixes the coming update check needs, and
  settings storage that survives a power cut during its own clean-up.
- `tools/dep_watch.py` now lists every published advisory against what HID-Fi
  is built from; each one that does not reach HID-Fi is recorded with the
  reason in `tools/dep_watch_ack.json`.

### Added: updates

- **Updates over the air.** The board checks for releases (on by default, never
  installs by itself), shows what changed since the version it runs and how big
  it is, and installs on *Update now* in Settings → Updates. The release is
  signed; the board checks the signature, then the firmware's SHA-256 while
  downloading, after writing and by reading it back. Typing and the pointer stay
  as quick as ever during a download: it pauses while you use the board.
- **It goes back by itself.** A new version starts on probation and must bring
  up USB and the network within a few minutes, or the board restarts into the
  version it had. Settings, PINs, the vault and macros are never part of an
  update. Cancel works at every step, including after the download.
- **Two firmware slots.** The flash is laid out for updates now. Your settings
  stay exactly where they were; the flashers and the Companion switch an older
  board once, by cable, keeping everything (proven on two boards, compared by
  hash).
- **The Companion handles updates** for every board on its computer: the version
  each runs, whether board and Companion still match, what is new - and it
  updates over WiFi, serves the release to a board that has no internet, or
  updates by cable when WiFi cannot (always for a board on v4.0.4 or earlier).
  Cable updates are recorded step by step: a cancel puts everything back, an
  interrupted one resumes. It downloads its own new version, checked against the
  signed release, and opens it when you ask.
- **A busy WiFi does not fail a check.** A connection that drops or stalls is
  tried again (four tries, 1-4 s apart) before the board says there is no
  connection; an answer from the server is never retried.
- **A published support period**: security fixes for the latest version until at
  least a date one year after each release (README, SECURITY.md).
- Releases carry SBOMs (CycloneDX 1.7) for the firmware and the Companion.

### Added: sound

- **The computer's sound comes with its screen** - in the Screen tab, the
  floating window, watch-only full screen and the wall - with a mute button and a
  volume slider in every mode (iPhone and iPad: mute only, the phone's buttons set
  the volume). Opus at 48 kHz stereo, sent ahead of the picture and kept in step
  with it. Measured: about 50 ms from the Companion to the page; on macOS 14.2+
  the sound is about 25 ms old when the Companion gets it.
- **The microphone can come too**, mixed in like a call app - off until you
  switch it on in the Companion. *Share this computer's sound* and *Share the
  microphone* are in the Companion's tray and window; the viewer says when either
  is off or unavailable, and why.
- One window per computer plays the sound: opening a second one moves it there,
  never doubles it. Nothing is captured while nobody listens. Changing the
  output device (headphones, Bluetooth) does not stop the sound; on macOS the
  sound is taken before the Mac's own volume and mute.
- macOS asks for *System Audio Recording* (and *Microphone*, when that is
  shared); Windows and Linux need nothing new.

### Fixed

- **A double tap on the trackpad under a shared screen zoomed the page.** On
  the Screen tab the trackpad sits below the picture, so the page has scrolled to
  reach it - and iOS Safari can then forget that the pad handles its own touches.
  The pad now cancels the browser's own handling of every touch on it, and the
  picture does the same for a double tap (which zooms the picture, as before,
  never the page). Tested on the Screen tab and the Trackpad tab: the browser is
  told to leave every touch alone, the page and the picture stay unzoomed, and the
  computer still receives both clicks.

### Changed

- The firmware uses about 16 KB more RAM (USB host buffers the new core links
  in; HID-Fi does not use them). Free memory after a minute online is about
  195 KB, measured on two boards.

### Fixed (tests)

- Two board tests decided too early after the port reset the board: the
  router-off-at-boot test read the network state at 8.0 s while the board
  changes it at 8.4 s (measured, same on both cores), and the home-network
  tests skipped when they ran first. Both now wait, and still fail on what
  would really be wrong.

## v4.0.4 - 2026-10-27

HID-Fi Companion: see which version you have, and update without quitting it
first. The board's firmware is unchanged except for its version number (no
need to reflash for this).

### Added

- **The version, where people look:** the app's menu shows *Version 4.0.4*
  above Quit, its window shows it beside the name, and
  `hidfi-companion --version` prints it. The Windows and Linux installers say
  which version they installed.

### Fixed

- **Windows: updating meant quitting the app from the tray first.** The
  installer stopped the app but copied at once, while Windows still held the
  old program file ("in use"); and starting a newer .exe by hand did nothing,
  since only one copy may run. The installer now waits for the file and
  retries; a newer copy asks the running one to quit and takes its place (the
  same app started again still leaves it be). Proven on Windows: install over a
  running app, start the same app again, start a copy from another folder.

---

## v4.0.3 - 2026-10-24

Text shortcuts, macros that work as people write them, and editing anyone can
find. Found on the morning of a time-critical booking. Flash the board.

### Added

- **Text shortcuts** on the Keys tab: a tile per piece of text. Click a field
  on the computer, tap the tile, and the board types it - for forms that refuse
  paste and Tab. Kept on the board with the dashboard layout.
- **Up to 32 macros** (was 8), up to 1000 characters each and 4000 in all.

### Fixed

- **Macros typed nothing** when written on a phone: it capitalises each line
  ("Text ...") and the board only knew lowercase verbs, skipping every other
  line without a word. Verbs work in any case, and a line with no verb is typed.
- **Nobody could edit or delete a macro or a tile**: the only way in was a
  long press that nothing mentioned - and whose lift closed the editor again,
  and for a macro also ran it. Long presses are gone (they also got in the way
  of scrolling); an **Edit** button on Text shortcuts, Macros and Quick actions
  opens a tile instead.
- **A delete from the phone came back**: with a large layout the board refused
  the save (anything over 2 KB over WiFi), the page had already removed the
  tile, and it returned on the next load. The board takes a whole layout now,
  and a refused save says why and shows what the board really has.
- **After signing in, the dashboard showed the default tiles**, not the
  board's - and an edit then saved the defaults over the board's layout.
- **A refused macro said "Macro saved"**: the editor now shows the board's
  reason and stays open.
- **Storage guard**: macros and the layout can no longer fill the storage the
  WiFi settings, the PIN and the vault need; such a save is refused with a
  message, and every write is checked.

### Tests

- Scenarios for each of the above, including the live case (24 shortcuts,
  delete from the phone), 32 macros, macros full, storage nearly full, a phone
  written macro, and that a held finger opens nothing. A unit test keeps the
  board model's limits equal to the firmware's.
- **A board test deleted a person's macro.** Right after the serial port
  opened, the free-slot helper read a boot line as the macro list, saw no
  macros, overwrote slot 0 and deleted it. The helpers now wait for the real
  reply and refuse to guess; free slots are taken from the top; the snapshot
  keeps every macro's content and puts back anything removed or changed; the
  contract test's 'refused' and 'read-only' macro commands use slot 32, which
  can never hold a macro.

---

## v4.0.2 - 2026-10-23

Two boards, boards that move between computers, and a Screen tab where nothing
covers the picture. Flash the board (the dashboard changed) and update HID-Fi
Companion.

### Fixed

- **A board moved to another computer was never offered there.** Seen live: a
  board paired with a Windows laptop, plugged into a Mac that already had a
  board, showed only the old laptop ("not reachable") on its dashboard. HID-Fi
  Companion served one board per computer and kept one pairing key, which it
  moved between boards - so re-pairing one board also lost the other's
  pairing. Now every HID-Fi on the computer's USB is served, each with its own
  pairing (`pairing-<MAC>.key`); the tray names them when there are two. An
  existing pairing carries over: nobody pairs again after updating.
- **A computer asking to pair vanished after two minutes.** Seen live: the
  request expired 2 minutes after the first ask, although the app kept
  asking, and the dashboard opened later never showed the computer. A waiting
  request now stays as long as its computer keeps asking; it goes 2 minutes
  after the app stops, or on Not now.
- **A board with only its COM cable in a computer never said why no computer
  showed up.** The Screen tab now says the board's USB port is in no computer,
  and which port to plug in.
- **A sideways swipe changed tab while you were using something.** Seen
  live: zoomed into the computer's screen, a sideways pan switched to the next
  tab and took the picture away. A flick still changes tab on empty space, but
  never when it starts on anything that handles its own touches - the picture
  and its frame, the trackpad and the keyboard beside it, the keyboard, knobs,
  sticks, the D-pad - and never anywhere on the Screen tab while a screen is
  shown there. That covers new surfaces too: whatever claims its own touches
  (CSS `touch-action`) keeps them.
- **PIN digits could land in the wrong boxes, and the focus flicker between
  two boxes for good.** A digit typed the instant a PIN box took focus (a fast
  thumb, a paste, a password manager) left a late select() that pulled the
  focus back, and two boxes then handed it to and fro every few milliseconds.
  Found by a test that failed once in a full run; a box now selects itself only
  while it still has the focus.
- **The app's Open the dashboard showed "This site can't be reached"** when
  macOS keeps the browser off the local network (its Local Network switch is
  per app: the app had it, Chrome did not). It now opens a page from the app
  itself, which goes to the board by its own name (it follows the board to a
  new address) or its address, and otherwise says which switch to turn on,
  with a button that opens the setting.
- **A board that restarted stayed "Reconnecting" in the app for good**, so
  its dashboard showed the computer as not running. The app found it again
  but never resumed; it does now, with the same pairing.
- **A board pulled out stops its viewers at once**, and only its own: with two
  boards, the other board's viewers carry on.
- **The Screen tab hid parts of the picture**: the computer's name and frame
  rate sat over its top left, the buttons over its bottom right. The picture
  is now in a frame like a window's - a slim title bar above, a slim toolbar
  below, both sharing one row on a phone on its side - and takes the shape of
  the computer's screen (a portrait monitor gets a tall picture). On a small
  phone on its side the picture no longer runs under the tab bar.

### Tests

- `companion/tests/boards.py` (in CI): two board models, the real service and
  Chrome - a board paired with another computer offered here, both pair and
  watch, unplug one, plug it back, one removes this computer.
- Screen scenarios: nothing covers the picture at nine screen sizes, both ways
  up, checked by hit-testing; a portrait monitor.
- Tab swipes: every gesture (flick, two- and three-finger, pinch, double tap,
  hold and drag, slow drag), both ways, on the picture in every way of watching
  (docked, zoomed, floating, alone, the wall), the trackpad and keyboard, and
  every surface the page itself reports on each tab, at phone, tablet and
  sideways sizes - and the controls that a flick on empty space still works.
  Proven to fail on the old code.
- PIN rows typed at speed: each digit in its own box, and the focus still
  afterwards (fails on the old code). The reply-queue check types like a
  person and waits for conditions, not fixed sleeps.
- Test boards use made-up MAC addresses only: a model board had a real
  board's, and the app under test found the real board on the home network.
- 52 board-model tests (pairing protocol, Mac/PC detection) had no tier and
  never ran under `tests/run.py`; they do now, and a test without a tier stops
  the run.
- The layout matrix waits up to 15 s for a dialog that opens on the board's
  reply (it once took more than 6 s under the full parallel run).

---

## v4.0.1 - 2026-10-22

HID-Fi Companion's screen sharing, above all on Windows: found by an overload
test and a Windows 11 test VM. The board's firmware is unchanged except for its
version number (no need to reflash for this).

### Fixed

- **Screen sharing stuttering at 3-4 fps on Windows**, worst with two monitors
  and several viewers, from a field log. Reproduced on a Mac by
  `companion/tests/overload.py` (six viewers, two monitors, swinging and
  dropping links, a stalling device, rejoins, jittery WiFi) and fixed:
  - *Keyframe storm:* a viewer that joined or changed size while busy made
    every frame a keyframe for everyone on its stream (125 of 125).
  - *Quality flapping:* a noisy WiFi estimate switched size every few seconds,
    each switch a keyframe. A size change now needs the link to stay changed
    (1 s down, 3 s up); real packet loss steps down at once.
  - *The estimate sinking to a tenth of the link:* after a still screen the
    WebRTC library cut its estimate to 85% of what an idle screen had sent; its
    pacer also held bursts at 1.1x the estimate. A patched copy of the library
    (`companion/vendor/str0m`, see `PATCH.md`) does what libwebrtc does.
  - *Probes that could not run:* the picture filled the whole estimate, so the
    library never probed its way back after a drop. It now gets 60%.
  - *A rule meant for a still screen* sent a keyframe after 2 s without a frame
    - on a thin link, 5 of every 6 frames.
  - *The Windows encoder* ran up to 2.5x over its bitrate: now a hard ceiling.
- **Light content was held to 15 fps and half size on thin links** by fixed
  thresholds. A viewer now gets the largest size whose cost for what is on
  screen fits its link; frame rate is lowered only when the encoder really drops
  frames.

- **Windows: the app did not start on a clean PC** ("VCRUNTIME140_1.dll was not
  found") - it needed Microsoft's Visual C++ runtime, which GitHub's build
  machines have and a fresh Windows does not. The C runtime is now inside the
  `.exe`; CI checks it stays that way.
- **Windows: full size ignored its bitrate** - 27-37 Mbit/s for busy content
  whatever the link (the encoder's rate control was set too late). Every
  full-size viewer on Windows flooded the WiFi, and the PC's own uplink with it
  (the dashboard's mouse waited behind the video). Now it follows its target;
  CI checks it (`rate_check --check`).
- **Windows: asking for a keyframe broke rate control for good** (and viewers
  ask whenever they join or lose packets): a keyframe now comes from a fresh
  encoder. **...and frequent rate changes broke it too** (its buffer was smaller
  than one 1080p frame). CI checks both.
- **Keyframes are paced by their cost:** at most half a stream's rate (one a
  second on a good link, up to 5 s apart on a thin one) - one a second at 1
  Mbit/s overran Windows' encoder 10x and starved macOS's.
- **Two monitors no longer share one encoding thread:** each watched monitor is
  captured and encoded on its own, so a computer encoding in software
  (Windows) uses more than one core.
- **A forced keyframe every 20 s instead of every 4 s:** a 1080p keyframe arrives
  as a short freeze; keyframes now come when a viewer needs one.

### Added

- **A Windows 11 test VM and Windows builds on the Mac**
  (`companion/tests/windows`): how the bugs above were found.
- **A third size, quarter, for very thin links:** such a viewer gets its own
  small stream instead of setting the pace for everyone at half size.
- The app's log says how long the slowest encoding turn took, and (at debug
  level) when each encoder was made.

## v4.0 - 2026-10-22

The computer's own screen on the dashboard, with the new HID-Fi Companion app
(macOS, Windows, Linux): every monitor, six viewers, the wall. Plus the fixes
found by testing it live.

### Added

- **See the computer's screen: the Screen tab and HID-Fi Companion.** A small
  app for the computer the board is plugged into (macOS, Windows, Linux) shows
  its screen live on the dashboard - above the trackpad on a phone, beside it on
  a tablet, floating over any tab, or alone on another screen (`#watch`). Video
  goes from the computer to the viewer directly and encrypted (WebRTC); the
  board pairs them with a six-digit code and vouches for the computer. Hardware
  H.264 on macOS and Windows, Cisco's OpenH264 on Linux; nothing is captured
  while nobody watches; a viewer on a weak link gets a smaller picture instead
  of slowing the others. Install: `docs/COMPANION.md`, or the steps on the
  Screen tab itself.
- **Every monitor at once (Screen tab, `#wall`).** One, two, three or four of the
  computer's monitors in a grid, each live; full screen one or all; or each in its
  own window (`?d=<monitor>#watch`) to drag to any screen. Each viewer also picks
  its own monitor, and one unplugged mid-view hands over to the main display.
- **Six viewers per computer** (was four): a wall of four and a phone or two.

### Fixed

- **The dashboard by its .local name stalled on Macs and iPhones** - 5 s for
  every lookup (they ask for an IPv6 address and the board never answered), so
  a refresh or a reconnect looked dead. The board now has an IPv6 link-local
  address, so the name answers at once (measured 5.0 s -> 0.003 s; page by name
  in 0.7 s). Only the link-local address: no address from the router (which
  could expose the dashboard to the internet where a router lets IPv6 in), and
  every request or socket from a non-local IPv6 address is refused.

- **The board served only 5 dashboard pages, and the 6th said "offline".** The
  WebSockets library has its own limit (5) and never saw the firmware's 8; three
  phones with a watch window each reached it. `hid_fi/build_opt.h` now gives
  every compiled file, libraries included, the same 8 (a compile-time check
  fails the build if they ever differ, and the flash scripts rebuild from clean
  when that file changes). One page more than the board can serve now says
  "This board is full" and connects by itself when one closes. Measured on a
  board: 8 pages at once, 9-13 ms answers, the 9th told and then let in.

- **A paired computer never showed again after the phone slept.** A reply lost
  with the board connection, or held back by the PIN prompt, was never
  answered, so the Screen tab waited for its ticket forever. Every request now
  gets an answer (nothing, if nothing came), and the Screen tab asks again as
  soon as the link is back.

- **"5 connected" with 3 phones.** The header counted pages; it counts devices
  now (`ws_devices` in status), and the list says "2 pages open".

- **Settings: Connected clients and Storage no longer sit on "Asking the
  board..." / "Reading...".** Both were read once, over HTTP, as the page
  loaded - before the access PIN was entered - so a fresh tab got "PIN
  required" and the lists never filled in until their refresh buttons were
  tapped. When they did load, they described the moment before the page's own
  socket existed, so a dashboard could read "No dashboards are open". They now
  load over the socket when it opens, after every sign-in, and each time
  Settings is opened. Reproduced and verified against a v3.11 board; two
  regression scenarios in `settings.feature`.

- **A Mac on macOS 15.6 was detected as Windows, on every boot.** It reads each
  string in pairs (`2,2,1,1,3,3,4,4,0`) but reads the language table once, which
  left 4 repeats of 9 - one short of the "half" rule - so Mac shortcuts and
  gestures were Windows ones. A host now also reads as a Mac when three or more
  strings came in back-to-back pairs and pairs are three quarters of the strings
  read. The measured Windows 11 pattern (2 repeats) stays Windows. Measured on the
  owner's Mac (5 of 5 boots wrong before); the rule lives in `hid_fi/host_detect.h`
  with 11 real and pinned sequences and 5 planted bugs in
  `tests/unit/test_host_detect.py`. `status` adds `usb_str_paired`, `usb_str_seen`.

### Added (not yet released or flashed)

- **Screen tab: see the computer's own screen.** With HID-Fi Companion running
  on the computer, its screen appears live in a new Screen tab, above the
  trackpad on a phone held upright and beside it on anything wider. Pinch,
  double tap, Ctrl+wheel or the buttons to zoom; the float button keeps the
  picture on top, draggable and resizable, while you use the other tabs. Pairing
  happens in the same tab: tap Pair, type the six digits the computer shows.
  The picture goes from the computer to the phone directly (WebRTC, encrypted)
  and stops whenever nobody can see it.
- **Watch only** (`#watch`, or "Open on its own" on the Screen tab): the picture
  alone for a TV, tablet or second monitor while another device controls; a
  bar that fades, full screen, keys F, +, -, 0. Up to four screens watch one
  computer; a fifth waits and joins by itself.
- **Install guide** linked from the Screen tab: [docs/COMPANION.md](docs/COMPANION.md).
- **Board side** (`hid_fi/companion.h`): pairing with a committed six-digit
  code, heartbeats and one-use viewer tickets (`POST /api/companion`,
  `companion_list`, `companion_pair`, `companion_unpair`, `screen_ticket`).
  No access PIN, no screen sharing; a PIN set without the old one removes every
  paired computer. See `companion/DESIGN.md` and SECURITY.md.

---

## v3.11 - 2026-10-20

Remembers your networks, like a phone - take it from one home to another.

### Home network

- **Up to five saved networks.** Adding a network no longer replaces the last
  one: the board keeps them, most recently used first, and joins **whichever is
  in range**, strongest signal first - at home, at your other home, wherever it
  is. Settings lists them, with which one is connected and which have worked;
  each can be forgotten on its own (`wifi_networks`, `wifi_forget`). Reset WiFi
  still forgets them all.
- **Looks before it joins.** When it is not on a network it scans first (about
  two seconds) and only joins a saved network it can see - instead of blindly
  trying the last one for 15 seconds at a time.
- **Away from all of them, it stays out of the way.** With no saved network in
  range it scans every 30 seconds for ten minutes, then every two minutes, so
  the board's own WiFi stays smooth for the phone using it. Settings says "none
  of your saved networks in range". A hidden network (which never shows in a
  scan) is still tried now and then.
- **A new network that does not work never strands the board.** A wrong
  password is not retried until it is entered again, and a new network that
  fails rests for five minutes - meanwhile the board goes back to one that has
  worked.
- Upgrading keeps your network: v3.10's single saved network becomes the first
  entry, still marked as having worked. The v3.10 settings keep mirroring the
  first entry, so going back to v3.10 still finds it.

### Tools and tests

- The GitHub test workflow runs only when started by hand (no mails on push);
  the local run is the gate (RELEASING.md).
- `tests/setup_linux.sh` installs Chromium's libraries as the user (it failed
  under sudo on a normal user - which is what WSL users are).
- Timing-sensitive tests - layout speed, and the Linux typing replay - run
  alone after the parallel phase.
- RELEASING.md and `tools/make_release.sh`: every release is a version, a tag,
  a changelog entry and a GitHub Release with the firmware zip; published tags
  never move.

---

## v3.10 - 2026-10-19

Owning the board: a password unique to each board, a first PIN only its owner
can set, and recovery that needs the board in hand.

> **Upgrading from a board on the old shared password (`hid12345`)?** The first
> time v3.10 starts it makes a password of its own, so phones have to rejoin with
> it. The flasher prints it at the end of the flash. A password you chose is kept.

### Security

- **Each board makes its own WiFi password.** Every board used to ship with
  `hid12345`, written in the README, so anyone in radio range who had seen the
  project could join. A board without a password of its own now makes one from
  the chip's hardware random number generator - twelve easy-to-type characters,
  about 59 bits - as the UK PSTI Act and ETSI EN 303 645 require. It is never
  derived from the MAC, which the board broadcasts. Both flashers print it after
  flashing. Settings recommends choosing your own, and warns while a board still
  uses `hid12345`.
- **Only the owner can set the first PIN.** With no PIN, anyone on the home
  network could set one and take the board over. Over WiFi the first PIN now needs
  the board's WiFi password (`set_auth` with `ap_password`); an open access point's
  first PIN can only be set from that access point. Over USB nothing is needed.
- **Recovery is over the USB COM cable only:** `.\flash_esp.ps1 -Recover`,
  `./flash_esp.sh --recover`. Show the WiFi password, set a new one, or reset the
  access PIN - keeping the vault when it has its own vault PIN, and otherwise
  erasing it only after a typed ERASE. Nothing can be recovered over WiFi, by a
  stranger or by the owner. New serial-only command `ap_password`.
- **Wrong PINs lock out the device that typed them**, not the whole board, so a
  stranger guessing PINs can no longer lock the owner out. 20 wrong PINs from the
  home network within 10 minutes lock the home network out for 10 minutes; the
  board's own WiFi and the USB cable are never locked out.
- **Connections that never sign in are closed after 20 seconds**, so silent
  connections cannot hold every slot and keep the owner out.

### Home network - built to stay up

- **It never gives up on a network that has worked.** A board that started before
  the router (a power cut brings both back at once) used to try once and stop for
  good; the core library treated our timed-out join as "stay off". One supervisor
  now owns reconnecting: 1 s after a drop, backing off to every 30 s, forever.
- **A new address is noticed and told.** The board records the previous address,
  moves its `.local` name to the new one, and tells every open dashboard, which
  says "address changed". Settings shows the address before, the drops since
  start, why the router let go, and which address to bookmark.
- **It is never unreachable.** With the home network gone for 20 s the board's
  own WiFi comes back even if auto-off had switched it off.
- **A dashboard that lost the board says how to find it**: its `.local` name, its
  own WiFi, or the USB cable - instead of spinning forever.
- **Optional: share the home internet** with phones on the board's own WiFi
  (Settings → Access point). Off by default, warns first, needs an access PIN to
  switch on over WiFi, and runs only while the board is on its home network.
- `python3 tools/hidfi.py find` lists the boards on your network and their
  addresses (mDNS, `_hidfi._tcp`).
- A password the router refuses three times on a known network slows retries to
  every 5 minutes and says so; a new network with a wrong password stops at once.
- Rehearsed on a real board without touching the router (`net_fault`, USB only):
  dropped, router off for 40 s, router off at boot, new address, AP auto-off -
  `tests/board/test_home_network.py`. During those runs the real router really did
  move the board from .107 to .100; network tests now ask the board where it is.

### Actions - for agents and scripts

- **Say what to do, not which keys.** `{"cmd":"do","a":"copy"}` presses Cmd+C on a
  Mac and Ctrl+C on Windows and Linux - the board knows which computer it is in.
  82 actions, each taken from the OS vendor's own shortcut page and identical to
  the dashboard's tile for it (a static test holds the two together).
- `{"cmd":"actions"}` lists the ones that work on this computer in about 730
  characters - a choice list for a typed-decision model, or a few hundred tokens
  for an LLM.
- `{"cmd":"open","app":"Calculator"}` opens an app through the computer's own
  search (Start, Spotlight, GNOME's overview); `"run"` runs a command or URL
  through Win+R or Alt+F2.
- `{"cmd":"steps","s":[...]}` runs up to 32 steps in one call and says where it
  stopped if one cannot be done.
- `tools/hidfi.py`: a command line and an MCP server, so an agent gets five small
  tools. See docs/AGENT_CONTROL.md.

### Shortcuts

- Corrected against the vendors' pages: Windows 11's Print Screen now selects an
  area, so *Whole screen* is Win+PrtScn; GNOME's Print opens the screenshot tool
  and Shift+Print takes the whole screen (they were the wrong way round); GNOME
  switches windows of one app with Super+\` and workspaces with Super+PgUp/PgDn;
  macOS *Paste and Match Style* is Option+Shift+Cmd+V; Ctrl+Alt+Del on GNOME is
  the power-off dialog, not a security screen.
- About 70 more, every one from the vendor's own page: Finder's folders and views,
  hiding and minimising apps, Dock and menu-bar focus, Windows' notification,
  widgets, snap layouts, cast and Game Bar, moving windows between screens and
  workspaces, GNOME's app grid and notification list, and Mac text editing keys.
- **Open an app** on the Keys tab: type a name or tap one of the computer's usual
  apps, and the board opens it.

### Dashboard

- Settings → Access PIN asks for the board's WiFi password for the first PIN, and
  says why in one line. **ⓘ** opens *PIN, passwords and recovery*: the three
  secrets and their jobs, what is needed where, what to do when you forget each
  one, and what someone else can and cannot do.
- **Forgot the PIN?** - on the Settings card and on the PIN prompt - gives the
  exact recovery command for Windows and for macOS/Linux, and what happens to
  stored passwords.
- The access point card advises on the password it has: recommends choosing your
  own while it is the board's generated one, warns while it is `hid12345`.
- The space between a shortcut group's heading and its tiles.
- A PIN refused because this device was locked out is no longer kept. It was
  re-sent on every reconnect, so a wrong one silently spent another attempt the
  moment the lock ran out, and the next lock was longer. Found by the live test
  below on a real board.
- **Turn off** and **Forgot the PIN?** are hidden while there is no access PIN to
  turn off or forget.
- **Who is connected.** Tap the dashboard count in the header to see every open
  dashboard: its address, whether it came over the board's WiFi or the home
  network, whether it is signed in, and which one is this device. Settings lists
  them too - before, it only listed devices on the board's own WiFi, so a tab left
  open on a laptop over the home network counted but appeared nowhere. The
  `clients` reply gains `dashboards`.
- "This board made this password" is now a fact about the password in use, not a
  flag cleared by any change: change it and put it back, and the board says so
  again. Boards from earlier v3.10 builds keep what they had.

### Tests

- Every row of the ownership tables (SECURITY.md) is a dashboard scenario
  (`tests/ui/bdd/features/ownership.feature`), run against a board model that
  implements the new rules exactly.
- The recovery tool and `flash_esp.ps1 -Recover` run end to end against a
  simulated board on a real serial device: every recovery case, the typed ERASE,
  several boards, a non-HID-Fi device, older firmware (`tests/unit/test_recover.py`).
- On hardware (`tests/board/test_ownership_hw.py`): the password over USB and never
  over WiFi, the first PIN needing it over the home network, the per-device
  lockout, and unsigned connections being closed - each using only a temporary
  PIN that is removed again.
- The whole ownership story on a real board, in Chromium, through the dashboard
  the board serves (`tests/board/test_ownership_live.py`): the first PIN with no,
  a wrong and the right WiFi password; a reload and sign-in; a vault PIN and a
  stored secret; a PIN change keeping it; this device locked out while the USB
  cable is not; recovery over USB with and without a vault PIN; the WiFi password
  changed over USB and from the page, each becoming the new proof. It runs only on
  a board with no PIN and an empty vault, and puts everything back.
- `tests/test_vault.py` stored a PIN-kind entry with letters in it, which the
  board has refused since v3.8. The suite refuses to run on a board with a PIN, so
  it had not run since; the live story above left a PIN-free board and it failed
  at once. Its marker is now digits.
- `test_sim_contract.py` models a board that is on a home network: `wifi_status`
  then carries the link details (`sta_rssi`, `sta_gateway` ...).

---

## v3.9 - 2026-10-17

Emoji and accents reach the computer, and phone text stops arriving garbled.

**New: emoji, accents and real curly quotes**, on a Mac and on Linux. A USB
keyboard sends key positions, never characters, so the board types each one
through the host's own Unicode entry: on macOS, Option plus the UTF-16 hex
with *Unicode Hex Input* selected (emoji go in as a surrogate pair under one
Option hold); on Linux, Ctrl+Shift+U, the hex, then Space. Both type junk on a
host that is not set up, so each is off until you turn it on in
Settings → Emoji and symbols (`set_unicode`), and it follows the detected OS.
Not sure whether a computer is set up? **Test** types `é😀` through that OS's
entry (`unicode_test`) without changing anything, and asks what you saw — the
board cannot read the screen, so only your yes turns it on.
A manual OS pin is saved on the board and travels with it, so detection
overrides it here: the macOS sequence (Option is Alt on a PC, where Alt+F opens
menus) is never sent to a computer enumeration identified as Windows, and the
Linux one never to a detected Mac. The Test button refuses in the same cases.
Windows has no built-in equivalent — its Alt+numpad hex is capped at 16 bits
and needs a registry change — so a PC keeps the fallback below.

**Fixed: text typed from a phone came out garbled.** Phone keyboards swap in
curly quotes and dashes on their own, and `typeString()` handed each UTF-8 byte
straight to `Keyboard.press()` — which reads any byte at or above `0x88` as a
raw HID keycode. So `’` (`E2 80 99`) typed Keypad-2, tapped Ctrl, then typed
`n`: *what’s* arrived as *what2ns*. Worse, `°` (`C2 B0`) pressed F1 and then
**Enter**.

Text is now decoded as UTF-8 before anything is pressed. Smart quotes, dashes,
the ellipsis and non-breaking spaces fold back to the ASCII the user meant;
anything a US layout cannot produce is skipped, never typed as a stray keycode.
This is also the fallback whenever Unicode entry is off.
The `type` reply carries `skipped`, and the dashboard says when it is non-zero.
This covers every path that types text — the text box, macros, PC unlock and
the vault — because they all go through `typeString()`.

**New: one command for every test.** `python tests/run.py` runs every tier the
machine can - static, unit, ui, build, hostsim with no board; `--board`, `--e2e`,
`--perf` for the hardware - and prints a pass/fail/skip table with the reason for
every skip. The firmware's typing code is now compiled and checked on the host
against the installed ESP32 core, plain typing and every dashboard control are
pinned against golden references verified identical to v3.8, Linux gets an
evdev suite that grabs the board's devices (every key, media, sleep/power,
pointer to the pixel) and a CI replay through Xvfb + IBus + GTK, and CI runs the
no-board tiers on every push plus a weekly build against the latest core and
libraries. Dependencies are pinned in `tests/deps.json`. See docs/TESTING.md.

**New: the dashboard, scenario by scenario, and on every screen.** About 280 BDD
scenarios drive every tab in Chromium with real touch input against a model of
the board that is itself checked against the firmware. A coverage contract fails
the run if any control goes untouched or any dashboard code goes unrun (151/151
controls, 95.6% of the script today). A responsive matrix read from the CSS draws
every state on 500+ screens - folded phones to 8K, upright and turned, browser
toolbars showing and hidden, notches included - and measures layout speed on a
slowed phone, a tablet, 1080p and 4K. Every firmware command must be documented,
modelled and tested, every sheet and overlay measured, and a Claude Code hook and
optional git hooks run the checks before work is handed back.

**Flashing with several boards plugged in.** Both flashers now recognise a HID-Fi
board by its USB identity (the CH343 on its COM connector) instead of by port
name: an Arduino or another ESP32 kit on the same machine is listed and left
alone, two or more HID-Fi boards are never guessed between (it asks, or stops
with exit 10), a board can be picked by its USB serial number (`-Serial` / `-s`,
stable across sockets and hubs) or all flashed with `-All` / `-a` (now on macOS
and Linux too, with a per-board summary), `-Which` / `-w` shows the decision
without opening a port, and a named port that is not a HID-Fi board is refused
unless forced. On macOS one board seen under two names is counted once - before,
that alone could stop the script with "several serial ports found".

**Fixed, found by those tests.** Each is now a scenario that keeps it fixed.

- **Security: the home-network lock now covers keys and the pointer.** With no
  access PIN and the board on a home network, the lock refused JSON commands
  but not the binary frames that carry keys, pointer, buttons and media - so any
  device on that network could still type on the PC. The board now notes, once
  per connection, whether a socket came over the home network, and drops its
  binary frames under the same rule. No cost on the hot path: one stored flag.
- **After a reconnect with a PIN set, the vault, saved PCs and macros came up
  empty** until Refresh. The board's connect greeting took a reply slot and every
  later reply went to the wrong callback. Fixed in the dashboard, so boards
  already flashed with v3.8 benefit too.
- An iPhone driving a Windows PC showed Mac shortcuts (Copy sent Cmd+C).
- The + for saved PCs opened "Edit saved PC" instead of a new one.
- Scanning over the home network without a PIN said "No networks found"; it
  now says a PIN is needed.
- Tapping a latched modifier released it but kept it lit.
- The sideways swipe between tabs never completed (the browser cancelled it).
- The knob editor's step label did not follow its slider.
- The serial banner said v3.8.
- **Layout: 736 of 737 problems the 500-screen matrix found.** The app switcher's
  buttons fell off short landscape screens; controls sat under the iPhone notch;
  Home and End hid under the deck's corner buttons; the help sheet ran off the top
  of 4K and ultrawide screens; Esc, F10-F12, Home and PgUp were cut to "F..." on
  foldables; Ctrl, Tab and ?123 lost a pixel or two on phones; "Performance" and
  "Windows" were cut on the smallest screens. Visible on purpose: a keyboard
  500-620px wide now uses the compact layout instead of a cramped ANSI one.
  Measured cost of every fix together: about 3% more work at page load on a
  slowed phone (~0.4 ms on the device); everything else unchanged.

Fixed in the old suites: `test_mouse_led.py --skip-clicks` still pressed and
released the left button (a click) and left the pointer ~870 px from where it
started; `test_v34_features.py` expected `v3.8` by name; `test_inventory.py` only
ran on `COM13`.

> Verified on hardware against macOS (this board, Unicode Hex Input) and
> Windows 10 or 11 (Chrome reported NT 10.0): plain typing, shortcuts, held keys, macros and 50+
> scripts and emoji sets, including the pinned-to-macOS-on-a-PC case, which sends
> no Alt. Linux was verified in a Debian 12 VM: the firmware's exact HID reports,
> translated with the kernel's own `hid_keyboard[]` table, through Xorg, IBus
> 1.5.27 and GTK, and through GTK without IBus - exact in every script, with
> Caps Lock on and off. Not tested: Qt/KDE apps and terminals without IBus, where
> Ctrl+Shift+U is not an input method and the hex would be typed as text.
> Off-board, every Unicode scalar value round-trips through a model of each host,
> plain ASCII is byte-identical to v3.8 including timing, and 16 planted bugs
> are all caught.

---

## v3.8 - 2026-09-21

A password vault, a keyboard that grows with the screen, and Mac-or-PC
switching that is finally right.

> v3.7 was never released — its work is folded in here, so this is everything
> since v3.6.

> Verified on an ESP32-S3 N16R8 against Windows 11: detection settles to
> `windows` within the 3 s window, nothing is typed into the host, and Num Lock
> is never touched. The macOS half of the discriminator — that macOS re-reads a
> string descriptor index back to back and Windows does not — is taken from
> keyboardio's FingerprintUSBHost and QMK's `os_detection`, and has **not** been
> measured on a Mac by this project. Settings → Computer prints the raw counts,
> so one look on a Mac confirms or refutes it.
>
> The vault's gate is covered by `tests/test_vault.py` (37 checks on a clean
> board) and a live probe on a board holding real entries. **`vault_type`
> putting real keystrokes on the wire has not been machine-tested** — it would
> have typed a secret into whatever window had focus — so that one path is
> verified by inspection and by hand.

### Changed

- **The keyboard is tiered, not stretched.** It gains whole blocks as width
  allows, the way physical keyboards do: **compact** (12 columns, `123` symbol
  layer, under 500px) → **ANSI** with the function row, arrows and the
  `Del`/`Home`/`End` column (500px) → **+ the full navigation cluster** (TKL,
  1010px) → **+numpad**, a full 104 keys (1300px). A wide screen now gets more
  keys instead of the same few keys stretched across it, and rotating a phone to
  landscape or opening the trackpad deck in fullscreen moves up the tiers.
  - **Going up a tier never takes a key away.** An earlier `fn` tier put the
    function row at 790px, so `Esc` was on a phone, gone between 500px and 790px,
    and back on a laptop. The function row is now part of every tier above
    compact, and the 65% side column carries the keys the compact nav row
    reaches. A row is only hidden if its keys are reachable another way — the
    digits row used to go on short screens, which took the numbers away outright
    on layouts that have no `123` layer.
  - Every block carries the **same number of rows**, so the nav cluster and the
    numpad line up with the main block instead of dividing the same height into
    six rows against five.
  - The nav cluster's legends **size from its own width** with a container query.
    A fixed font fitted a laptop and cut `Home`, `PgUp` and `PgDn` in half on a
    25px column.
  - The ANSI block is a **60 column grid**, because ANSI is exactly 15u wide and
    that makes 1u four columns — so 1.25u, 1.5u, 1.75u, 2u, 2.25u, 2.75u and
    6.25u are all whole numbers and every row sums to exactly 60.
  - The three blocks are flexed **15 : 3 : 4**, their real proportions, so one
    key is the same width in all three.
- **A real inverted-T arrow cluster.** Up sits directly above Down with Left and
  Right either side. The arrows used to sit in a flat `← ↑ ↓ →` line.
- **The key beside the right Shift is the slash, not M.** Anyone reaching for `/`
  by position — which is how the row is read on any keyboard — used to hit M.
- **The Windows modifier cap is the `⊞` glyph** rather than the word "Win", which
  no longer fits. The Mac and Linux caps were already single glyphs, so all three
  are now consistent. The Menu key is an icon for the same reason.
- **Host OS detection is now passive.** The board no longer taps Num Lock and
  times the host's LED reply. Nothing is typed into the host, so there is nothing
  to undo.
- **A Mac is no longer reported as Windows.** The first pass at passive detection
  assumed macOS does not send the HID `SET_IDLE` request; measured on a real Mac,
  it does, so the signal separated nothing and every Mac read as a PC. The
  discriminator is now the shape of the host's **string-descriptor reads**: macOS
  asks for each string twice — two bytes to learn its length, then the whole
  thing — so the same index arrives back to back, string after string. Windows
  does it for the odd string too (measured on Windows 11 against this board: 11
  requests, 2 repeats), so the verdict is the *proportion* of repeats rather than
  a count. Seeing any of this means the firmware owns
  `tud_descriptor_string_cb()`, which the ESP32 core declares weak; it rebuilds
  the descriptor from the `USB` object's own manufacturer, product and serial
  strings, so the board still enumerates as exactly the same device.
- **A host that says nothing is reported as `undetermined` rather than guessed
  at.** Windows caches a device's descriptor strings, so a PC that already knows
  this board can be nearly silent on a replug. The dashboard asks you to pick.
- **A settled verdict is no longer revised by later traffic.** Only a new
  enumeration replaces it — a Caps Lock LED report or a Device Manager refresh is
  not the host changing its mind.
- **Detection re-arms whenever the USB bus drops**, so carrying the board from a
  Mac to a PC is picked up a few seconds after it enumerates, without a reboot.
  The previous answer stays on screen until a new one is reached, so a momentary
  glitch does not blank the UI.

### Fixed

- **The dashboard showed an empty Keys tab while the board held the entries.**
  Replies come back over the socket in the order the commands were sent, and the
  page matched them to callbacks by position — but a command sent without a
  callback pushed no slot while still being answered, and `auth_required`
  returned without consuming one. On every connect the page asks for the config,
  macros, PCs and vault *before* the PIN has been accepted, so four refusals
  arrived and stranded four callbacks. From then on every reply was delivered to
  the previous command's handler for the life of the socket: the vault's answer
  landed in another card's callback, the list rendered empty, saving appeared to
  do nothing, and a vault PIN that had been set still offered to add one. A hard
  refresh never helped because the sequence is identical on every load.
  Now every command takes exactly one slot and every reply consumes exactly one,
  refusals included; pushed events consume none, and the queue is cleared when
  the socket closes. `tests/test_dashboard_live.py` drives the real dashboard
  against a fake board that speaks WebSocket and demands a PIN — the transport
  an HTTP-only stub could never exercise, which is how this got through.
- **A reconnect could leave a second socket running.** `connect()` assigned the
  new socket to the shared `ws` immediately and its handlers read that variable
  rather than their own socket, so a reconnect that overlapped a socket still
  closing left the older one's callbacks writing over the newer one's state, and
  nothing stopped a second `connect()` starting while one was already opening.
  Each socket's handlers are now bound to the socket that owns them and ignore
  everything once they are no longer the live one, and `connect()` returns early
  if a socket is already connecting or open. This was found while chasing a
  cursor that got laggy in a tab left open for hours; **it is not proven to be
  that cause** — five simulated reboots never reproduced the accumulation — but
  the binding was wrong regardless.
- **The dashboard went stale between tabs.** Setting the access PIN in Settings
  left the Keys tab still saying "set an access PIN first" until the page was
  reloaded. Every write to the board now refreshes what depends on it, and the
  status poll notices a PIN set from another phone and rebuilds the affected
  cards. Nothing in the dashboard should need the Refresh button; that is now
  the rule rather than the exception.
- **A long entry name crushed the buttons next to it.** A saved email address in
  the password list pushed Type, Show and Edit into each other on a 375px phone.
  The label truncates now, the controls never shrink, and the row tightens on
  narrow screens — checked from 320px up.
- **The compact keyboard's shortcut keys stayed Windows combos on a Mac.** The
  nav row's `Ctrl+C`, `Ctrl+V`, `Ctrl+Z` and `Alt+Tab` were baked into the layout
  table while every other key around them followed the detected OS, so on a Mac
  four keys did nothing useful. They are now `⌘C`, `⌘V`, `⌘Z` and `⌘Tab` there.
- **A whole row of letters vanished in landscape.** The rule that drops the
  digits row on short screens selected `:nth-child(2)`, which followed the row
  *order* rather than the row — so once the layout gained a block structure it
  deleted `Tab Q W E R T Y U I O P [ ] \` instead. It hit every phone in
  landscape. The rule now targets the row by class, and the responsive suite
  fails if a visible keyboard is missing any letter.
- **The trackpad deck was capped at ANSI even in fullscreen**, where it has the
  whole screen. Fullscreen now reaches the full-size layout.
- **Opening the deck painted one frame at the previous tier**, because
  `ResizeObserver` reports a frame late. At a narrow width that meant ANSI keys
  squeezed to 15px. The deck toggle and fullscreen now rebuild synchronously.
- **Detection could stall forever.** It waited on `tud_mounted()` and an 800 ms
  echo window with no retry and no re-arm. Measured on one Windows laptop: the
  same board resolved in 5 s on one boot and was still `unknown`/`pending` 9 s
  into the next. A host that says nothing recognisable is now reported as
  `undetermined` and the dashboard asks you to pick.
- **A misdetected Windows host was left with Num Lock flipped.** The Windows
  branch undid its own toggle; the macOS branch did not.
- **`usbWakeHost()` slept 120 ms on the pointer hot path** whenever a host had
  suspended the bus — the one thing `loop()` is never allowed to do.
- **A pinned OS silently outlived the computer it was set on.** `status` now
  carries `host_os_detected` beside `host_os`, and Settings → Computer says so.
- **`flash_esp.ps1` died mid-flash after a successful build.** It sets
  `$ErrorActionPreference = 'Stop'`, and esptool 5.3.1 writes progress to stderr,
  which PowerShell turned into a terminating `NativeCommandError`. Every native
  tool call now runs through one helper that judges the tool by its exit code.
- `tests/test_inventory.py` opened the serial port with the bare
  `serial.Serial(port)` constructor, which asserts DTR and RTS and so reset the
  board on every run.

### Added

- **The topbar says how many dashboards are connected**, next to the latency
  pill. Because the board is an open access point within radio range, "am I the
  only one driving this?" was a question the dashboard could answer and did not.
  One connection is stated plainly; more than one turns the pill amber and the
  tooltip breaks it down into sockets and WiFi clients. It is the same pill as
  the latency readout — same radius, same surface, same tabular figures — and on
  a 320px screen it hides itself unless there is more than one, where the page
  title needs the room more than a count of one does.
- **A password vault.** Twelve slots holding a purpose, a kind (PIN or password)
  and a secret of any length, which the board types for you — so a password is
  never typed on a keyboard that could be watched or logged, and a PIN is not
  assumed to be four digits. Keys → Passwords, above the shortcuts.
  - **Reading one back or typing one asks for the PIN, every single time**, with
    the same four-box prompt the board itself uses. There is no session that
    keeps the vault open, because keystrokes *are* the secret and the board
    cannot see which window they land in.
  - **Storing, renaming and deleting do not ask.** None of them discloses
    anything, and a PIN prompt in front of an act that cannot leak is a toll
    rather than a control.
  - **The gate holds on USB serial too**, which is the one exception to serial
    being ungated, and wrong guesses are rate limited there as well.
  - **The vault can have its own PIN**, separate from the one that unlocks the
    dashboard — the way a browser asks for your account password before showing
    a saved one. Forgotten it? It can be reset with the access PIN, and that
    erases the vault; otherwise the access PIN would quietly be a way to read
    everything and the second PIN would be decorative.
  - **Resetting the access PIN erases the vault** unless the old one is given.
    The dashboard passes it for you, so an ordinary PIN change keeps everything.
  - Listing gives purposes and kinds only — never a secret, not even its length.
    Editing never reveals: leave the field empty and the stored secret is kept.
    An entry saved as a PIN is refused unless it is all digits, and the field
    shows a number pad and strips anything else as you type.
- **A saved PC remembers which OS it is.** Unlocking a Mac and unlocking a PC
  are not the same keystrokes, and the board may be plugged into a different
  computer by the time a saved password is used — Esc into a Mac login window
  collapses the password field. `pc_save` now takes `os`, defaulting to whatever
  the board is plugged into when you save, `pc_list` reports it, and `unlock`
  uses the slot's OS rather than the attached one. Saved PCs can also be
  **edited** from the dashboard: passing an occupied slot updates the name and
  OS, and the password may be left empty to keep the stored one, since the page
  has no way to show it back. Forgetting one now names the PC in the
  confirmation and says the password will be deleted.
- **A numpad that sends real keypad usages.** `KP0`–`KP9`, `KPDOT`, `KPPLUS`,
  `KPMINUS`, `KPSTAR`, `KPSLASH` and `KPENTER` are distinct HID keys from the
  number row, and applications that tell them apart see the difference.
- **`status` reports the evidence**, not just the verdict: `host_os_detected`,
  `detect_phase`, `usb_str_reqs`, `usb_str_rereads`, `usb_str_seq`,
  `usb_set_idle`, `usb_ctrl_reqs` and `usb_led_reports`. Settings → Computer
  shows the same counts and the raw sequence of string indices the host asked
  for, so a detection argument can be settled by reading numbers on the phone.
- **Keyboard geometry is a regression test.** `tests/test_dashboard_static.py`
  evaluates every layout table in node and fails if an ANSI row stops summing to
  60, if Up stops sitting above Down, if the slash leaves the right Shift, if the
  numpad cells overlap, or if any key name is missing from `mapKeyName()`.
- **`tests/test_host_os.py`** — detection settles, reports its evidence, survives
  a pin/auto round trip, and the host's Num Lock is read before and after to
  prove nothing was typed.

---

## v3.6 - 2026-09-19

Making the board painless on a Mac, and honest about which computer it is on.

> Verified on an ESP32-S3 N16R8 against a Mac: Num Lock detection resolves to
> `mac` about 2.3 s after boot, the manual override persists across a reboot and
> `auto` re-probes, the gesture/app-switcher/keyboard mappings switch correctly
> both ways, `lock` fires `Ctrl+Cmd+Q`, and unlock types the password at the
> macOS login window. Still needs a confirming run against a physical Windows PC.
> Detection is a brief transient: a lock issued in the first few seconds after
> connecting, before the probe settles, falls back to the PC shortcut — see
> [docs/MACOS.md](docs/MACOS.md).

### Added

- **Automatic Mac-vs-PC detection.** The board toggles Num Lock once and watches
  for the host's LED reply — Windows and Linux echo it, macOS has none and stays
  silent — and switches its behaviour to match. The probe is a non-blocking state
  machine, runs once after the host settles, never while the host is asleep, and
  taps Num Lock straight back so it leaves no toggle behind. Reported as `host_os`
  / `host_os_source` in `status`, and pushed as a `host_os` event the moment it
  settles.
- **`set_host_os`** (`mac` | `windows` | `linux` | `auto`) pins the OS on the
  board or re-arms the probe, with a **Computer** selector in Settings. A manual
  choice always wins — needed because the probe cannot tell Linux from Windows.
- **Mac-aware shortcuts.** Lock sends `Ctrl+Cmd+Q` instead of `Win+L`; the app
  switcher holds **Command** instead of Alt; and the gestures (Mission Control,
  Spaces, copy/paste/undo, tabs, back/forward, zoom) send their macOS combos. All
  driven by the detected or pinned OS, on both the firmware and dashboard sides,
  so the two never disagree.
- **A Mac setup panel** in Settings, and [docs/MACOS.md](docs/MACOS.md). The
  Keyboard Setup Assistant asks you to identify the *board's* keyboard, not your
  laptop's; two buttons send exactly the keys it asks for (always Z and /, since
  the board is US ANSI), so nobody has to hunt for key positions. The panel also
  explains the "Allow accessory" prompt and that a first-ever plug-in must be
  approved while the Mac is unlocked.
- **`flash_esp.sh`** — the macOS/Linux twin of `flash_esp.ps1`. Same four-partition
  write that leaves NVS alone, same flags and exit codes, auto-detects the bundled
  esptool and boot_app0, and reads the board back to verify. It finds the CH343
  port under every name macOS gives it — `cu.wchusbserial*` with WCH's driver and
  `cu.usbmodem*` with the built-in one — so it works with no driver installed.

- **OS-aware defaults across the dashboard.** The quick-action seeds, their
  preset palette, and the trackpad gesture-tile labels all follow the detected
  computer: a Mac gets Cmd-based mute, a `Cmd+Shift+4` screenshot and a Mission
  Control tile where Windows has the projector menu, Task View and Desktop tiles.
  A saved or edited set is never overwritten.

### Changed

- **A proper two-Shift keyboard.** Both Shifts now flank the letters — left
  before Z, right after M — on both the Type tab and the trackpad deck, on both
  layers. Caps moves to the navigation row and the arrows become one inline
  cluster. Modifier caps use the platform glyphs on a Mac (⌘ ⌥ ⌃), which also
  stops "Cmd" clipping to "C…" at phone width. The 10-column grid, two-finger
  chording and every responsive breakpoint are unchanged.
- The Shortcuts filter and the app-switcher modifier now follow the detected
  computer OS by default instead of guessing from the phone's browser; tapping a
  shortcut OS tab still pins your own choice.

### Fixed

- **Unlock did nothing on a Mac.** The wake step pressed Esc, which collapses the
  macOS login field, so the password typed into nothing. On a Mac it now wakes
  with a mouse jiggle plus a Shift tap and waits longer for the login window; the
  Unlock button also offers a forced retry instead of dead-ending on a stale
  "already unlocked". Ctrl+Alt+Del, which is Windows-only, is hidden on a Mac.
- **Docs pointed at a folder that does not exist.** Every reference to
  `usb_hid_unlock/` is now `hid_fi/`, the actual sketch folder, and the flashing
  guide's test command points at `tests/` rather than the old path.

---

## v3.5

The release that made the trackpad behave like a trackpad. Every entry under
Fixed came from using the board rather than from reading the code, and each one
is covered by a test that fails without the fix.

### Added

- **A real scroll wheel in the mouse view.** The middle button was a button you
  tapped. It is now a ridged wheel you drag: 16 px of travel is one detent, each
  detent sends one scroll notch with a haptic tick, and it follows the Natural /
  Classic setting. A tap that never moved still middle clicks, so nothing was
  taken away.
- **A keyboard on the trackpad card.** The corner toggle flips the same card
  between the pad and a compact keyboard with its own type-and-send field, so a
  click and the typing that follows it no longer cost a trip across the app. Both
  faces are locked to one height, so flipping never moves the page under your
  thumb. The dedicated Type tab is unchanged and still carries the full keyboard.
  The two keyboards share one host state: a modifier latched on either lights up
  on both, and a key held on one can be struck from the other.
- **Swipe sideways to change tabs.** Deliberately hard to trigger: it is refused
  on the trackpad, on any key or control, on a second finger, after a pause that
  looks like a hold, on anything slower or shorter than a flick, on a diagonal, on
  a mouse, in fullscreen, and while a button or key is being held. The listeners
  are passive, so the gesture can never swallow a scroll.
- Flipping the card releases whatever the other face was holding - a grabbed
  mouse button on the way in, a held key on the way out - so neither half can
  strand something down on the PC.
- **A live three-finger app switch.** Sliding three fingers sideways now opens the
  switcher while your fingers are still down and steps window by window as you
  move, committing when you lift - the way a Windows touchpad does it. It used to
  decide only once you let go, which meant choosing blind. Turn off *Three finger
  app switch* in Feel and the old virtual-desktop swipe comes back, which is what
  macOS does.
- **Scroll inertia.** A flicked two-finger scroll coasts and slows, on the scroll
  axis only.
- **Both MAC addresses** on the network panel. `mac` is the station side, the one
  your router's DHCP table and MAC filters see; `ap_mac` is what a phone sees when
  it joins the board. They are different addresses on the same radio.
- **`{"cmd":"storage_info"}` and a Settings panel showing it** — how much of the
  board's permanent memory is in use, and what is actually kept there. Passwords
  and PINs are reported as `..._set: true/false`; the values themselves never
  leave the board.
- **`{"cmd":"clients"}` and a Device panel listing them** — every station on the
  access point, with MAC, IP, signal quality, and whether it currently has the
  dashboard open. Device names are deliberately absent: a WiFi client is never
  obliged to give one, and phones randomise their MAC as well. The panel says so
  rather than leaving it a mystery.
- **A "Scan again" button** on the network list, with a count. A scan is a
  snapshot, and the network you are waiting for may not have been up yet.
- **Scaling for very large displays.** The root scales in steps from 2560px
  upward, reaching 3.5x at 8K.
- **A colophon** in Settings, and `-Force` on the flasher for scripted erases.

### Fixed

- **A two-finger scroll could throw the cursor across the screen.** Two fingers
  never leave the glass at the same instant, and the moment one lifted the other
  was handed the pointer - so the tail of every scroll became a fast pointer move,
  which on a desktop can land on a window control. Pointing is now gated on the
  contact count the way a real trackpad does it: once two fingers have been down
  the gesture owns that contact until every finger lifts, and you touch again to
  point. A regression test drives the exact motion and measures 0px of cursor
  travel; with the fix removed the same test measures 257px.
- **Lifting two fingers flung the pointer.** Scroll had no velocity of its own and
  borrowed the pointer's, which is only ever written by one-finger moves, so a
  scroll ended by replaying whatever the last drag had left behind. Scroll now
  carries its own velocity and can no longer move the cursor at all.
- **A three-finger swipe straight up could be read as a sideways one.** The
  direction was measured from the last finger to lift back to the *first*
  finger's starting point - two different contacts, sitting about 80px apart - so
  the gap between your fingers counted as travel. Each finger is now measured
  against where it personally started.
- **A three-finger contact could turn into a scroll** as the fingers came off one
  at a time, for the same reason a two-finger one could turn into a pointer move.
  Both are gated on the peak contact count now.
- **The mode label kept saying "grab" after grab was switched off**, until you
  happened to touch the pad. It was only refreshed from pointer events, so the
  button changed the state without changing the label.
- **The dashboard could be pinch-zoomed and was hard to get back from.** Double
  tap no longer zooms, pinch is refused as it happens rather than only at the
  start, and if the page ends up zoomed regardless a bar offers to reset it.
- **The board ignored everything for 15 seconds after every power on, if a saved
  network no longer answered.** Boot started the access point and both servers,
  then sat in a busy-wait until the home-network join resolved. A join that fails
  takes the full timeout, and for all of it the dashboard would not load and the
  serial console would not answer either — exactly when someone had just plugged
  the board in and was trying to use it. The join now runs through the same state
  machine as every other join, and `loop()` is never held up.
- **The network scan was the one endpoint with no access control.** `/api/scan` is
  a plain GET and never passed through the gate that protects every command, so
  any device on your home network could list the networks around you without a
  PIN. It now answers to the same rules, with the PIN sent in a header rather than
  a query string so it stays out of history and logs.
- **iOS rewrote the access point name and password by itself.** A text field
  followed by a password field reads to Safari as a login form, so tapping
  AutoFill while joining a network silently refilled the access point's own
  credentials — and `autocomplete="off"` does not stop it. Those two fields now
  start read-only and release on first touch, which password managers skip.
- The join password field has a **Show** toggle, so a wrong autofilled password
  is visible before you send it rather than after it fails.
- **`ap_configure` silently removed the access point password when none was
  given.** The dashboard field said "leave blank to keep the current password"
  while the hint above it said blank meant open — and blank really did drop
  security. Removing the password is now an explicit `"open":true`, backed by its
  own checkbox; an omitted password keeps the existing one.
- **Access point changes never survived a reboot.** Boot read `ap_ssid` and
  `ap_pass` back out of NVS, but nothing ever wrote them, so a rename lasted only
  until the next power cycle. `ap_configure` now saves both.
- **An open access point came back locked.** An empty stored password cannot be
  told apart from "never configured", so a deliberately open network reverted to
  the built-in default on boot and phones could no longer join it. The choice is
  now recorded as its own `ap_open` flag.
- **Haptics silently did nothing on iPhone.** iOS Safari has never implemented the
  web vibration API. The Feel panel now says so rather than showing a switch that
  cannot work, and uses the one haptic iOS does give a web page.
- **The app was unreadable on a 4K display at 100% scaling.** A 3840 pixel wide
  screen reports 3840 CSS pixels, so every size in the sheet was drawn at its
  literal value and the interface read like a stamp.
- **The fullscreen pad overhung a scaled display.** It was sized with `100vw` and
  `100vh`, and viewport units do not follow root zoom. `inset:0` does.
- **The logo appeared twice once the window was wide enough for the sidebar.** The
  top bar carries a mark for the phone layout, where no sidebar exists to carry
  one, but it was never switched off when the sidebar came back.
- **Long key labels were clipped on phones.** "Caps" and "?123" needed one pixel
  more than their column allowed at 430px and under, so both rendered as "C...".
  Caps is now the standard glyph, matching the arrow already used for Shift.
- **Cards were wider than the screen below about 310px.** A grid item will not go
  under its own content width, and one stubborn slider row set the width for every
  card in the row.
- **A full erase now asks first.** Nothing it removes can be backed up, because
  the board never returns a password or a PIN to any command, so `-Erase` makes
  you type ERASE before it runs. `-Force` skips the question for scripts.
- **The flasher stopped claiming the default access point password** after one had
  been set. It says so only while the network still carries its factory name.

### Verified

- Flashing onto a chip erased of all 16 MB: the board boot-loops on
  `invalid header: 0xffffffff`, and a plain `.\flash_esp.ps1` brings it back.
- 67 viewports from 280x653 to 8192x4320, every aspect ratio from 0.15 to 6.67.
- 26 gesture cases, 24 feature checks, 34 power and health checks, 23 inventory
  checks, all on hardware.

---

## v3.4

The release that made the cursor usable and turned the dashboard into a product.

### Performance

- **Pointer traffic moved to binary WebSocket frames.** The ESP32 core's
  `WebServer` has no HTTP keep-alive, so the previous POST-per-event cost a full
  TCP handshake every time. Serial round trip went from 22.4 ms to ~15 ms and the
  cursor stopped falling behind the finger.
- Removed `delay(10)` from `loop()`.
- Dropped serial echo from the input hot path — ~110 bytes at 115200 baud is about
  10 ms of blocking per event.
- Large pointer deltas are split across multiple HID reports instead of being
  clipped at ±127.
- Horizontal pan wired up; the fourth argument to `move()` had been there all
  along and was never passed.

### Added

- **Shortcuts browser** — hundreds of macOS, Windows and Linux shortcuts, grouped,
  collapsible and searchable, filtered to the OS you pick. Every entry resolves to
  a key the firmware can actually send.
- **App switcher** — holds Alt down so the host keeps its own switcher open. Slide
  in two axes to move along a row or between rows, release to raise the window.
- **Saved PC passwords** — stored on the board, never readable back, and refused
  unless an access PIN is set.
- **4-digit access PIN** with escalating lockout: one free retry, then 5s, 15s,
  60s, then 5 minutes per attempt.
- **Access point name and password** changeable from the dashboard, with a
  reconnect panel that carries the new credentials.
- **Keys moved onto the binary WebSocket channel.** Typing used to cost a 1 KB
  JSON parse, a long `strcmp` dispatch walk and a reply frame nobody reads, per
  keystroke. It is now a three byte frame with no reply. The key *name* is sent
  rather than a resolved HID code, so `mapKeyName()` stays the single source of
  truth and the dashboard never needs its own copy of the keymap.
- **AP SSIDs accept emoji and accents.** Validated as UTF-8 with a 32 **byte**
  limit, since one emoji uses four. The dashboard shows a live byte count.
- Enter with an empty type box now sends a bare Return instead of refusing, and
  the phone's own Go key submits.

### Fixed

- **The fullscreen trackpad could not be exited.** The only way out sat at the
  bottom of the screen, underneath Safari's own toolbar, which
  `env(safe-area-inset-bottom)` does not report. There is now a labelled exit at
  the top of the pad, the bottom bar is lifted clear by a floor value, Escape
  works, and the app's tab bar is hidden while fullscreen.
- **The keyboard was clipped on 320px screens.** `minmax(300px,1fr)` refuses to
  go below 300px, so the card ended up wider than the viewport and was cut off by
  `body{overflow:hidden}` with no way to scroll to it. Now `minmax(min(300px,100%),1fr)`.
- **The up and down arrows were misaligned.** Flexbox key widths depend on how
  many gaps a row has, so rows with different key counts never lined up. Every
  row is now the same ten column grid; measured offset is 0px at every width.
- Function keys shrank to 22px on a phone. That row now wraps and never goes
  below 40px, and the navigation row wraps rather than truncating `Ctrl+C` to `Ct..`.
- Key labels could be selected by fast repeated taps, popping the copy bar over
  the keyboard.
- The gamepad prompt's icon, text and button were not on a shared centre line.
- **Static IP addressing** for the home network, with live feedback as the join
  runs. Nothing on the ESP32 can detect that a requested address is already taken
  — a static client never asks permission — so the board checks the address it
  actually ended up with, and retries once on DHCP if the attempt times out. It
  reports which of the three happened rather than guessing.
- **Power modes** — `performance`, `balanced` (default) and `saver`. Balanced
  holds the radio awake while a dashboard is connected and lets it sleep when none
  is, so the saving costs nothing anyone can feel.
- **`ap_auto_off`** — stops the access point once the board is reachable over the
  home network and nobody has used the AP for ten minutes. Holding BOOT for two
  seconds always restores it.
- **Exposure gate** — with the board on a home network and no PIN set, wireless
  control from outside the access point subnet is refused. Read-only commands and
  `set_auth` stay open so the PIN can be set from where the user is standing.
- `heap_floor` and `heap_low` in status, read from the allocator's own low-water
  mark.
- Gamepad, media knobs, macros, quick actions, presenter controls, fullscreen
  trackpad, per-view help, and a mouse-shaped button layout.

### Fixed

- **`connectWifi()` blocked `loop()` for up to 15 seconds.** That loop services
  the web server, the socket heartbeat and the pointer stream, so joining a
  network froze the dashboard at the exact moment the user was watching it for
  feedback, and could drop the socket outright. It is now a state machine ticked
  from `loop()`.
- **`WiFi.scanNetworks()` blocked for 2–4 seconds** for the same reason. The scan
  is now started asynchronously and polled.
- `ap_configure` restarted the access point before its own reply could reach the
  phone that asked for it. The restart is deferred by 300 ms.
- WebSocket text frames were copied twice per command (`malloc` + `String`) and
  were unbounded, so a large frame could exhaust the heap. Frames are now capped
  and copied once. Serial lines are capped too.
- The heap watermark was sampled at 1 Hz, which missed exactly the transient dips
  it existed to catch. It now reads `ESP.getMinFreeHeap()`, which the allocator
  maintains exactly.
- In balanced power mode the radio only woke on the first pointer packet, so the
  first movement after a client connected could feel slow. Connecting is now
  enough to wake it.
- Double click worked only via the explicit button; tap-and-a-half grabbed
  immediately so the OS never saw a second click.
- Fullscreen trackpad vanished — `contain: layout` makes an element a containing
  block for `position: fixed` descendants, so the pad anchored to the card and
  collapsed to zero height.
- The HTTP API accepted a PIN inline without counting the attempt, which let the
  lockout be bypassed entirely. Both paths now share one check.
- Held keys and mouse buttons are released when the last WebSocket client
  disconnects, so a dropped phone cannot leave Alt stuck down.

### Changed

- Test scripts moved to `tests/`.
- LED controls removed from the dashboard — the WS2812 is not wired to GPIO48
  without bridging the board's solder pads, so the buttons could never work. The
  commands remain on the serial and HTTP interfaces.
- Licensed under PolyForm Noncommercial 1.0.0.

### Known limitations

- The board types **US-layout ASCII**. Symbols and passwords come out wrong on
  other keyboard layouts.
- The board cannot read the host back, so mute and volume are shown as intent.
- Traffic is plain HTTP and unencrypted WebSocket. The network is the security
  boundary, which is why joining a shared network demands a PIN.
- Radio sleep and pointer smoothness are genuinely opposed. `balanced` avoids the
  conflict by timing rather than resolving it; `saver` really does stutter.
- CPU frequency scaling is not offered. It would change the clock the UART derives
  from, and the UART is the recovery path.

# HID-Fi Mini

A small board for each room that belongs to your HID-Fi. Say "Hi ESP" and what you want, press its button, or let it switch a light.
It needs no app, no WiFi password and no internet: it speaks only with your HID-Fi, over the air and encrypted.

## What you need

| | |
|---|---|
| ESP32-C3 Super Mini | the Mini itself. **C3**, not S3 or C6 |
| INMP441 microphone board | only if it is to hear you. Without it, button and light work |
| six short wires, a soldering iron | |
| a USB-C cable **that carries data** | many charging cables do not: the Companion then does not see the board at all |
| a USB charger | the Mini has to stay powered. HID-Fi too: if HID-Fi hangs on a computer that you switch off, give it its own charger |
| HID-Fi (ESP32-S3) and HID-Fi Companion | the Companion on Mac, Windows or Linux understands what you say |

## The wires

![Six wires: VDD to 3.3, GND and L/R to G, SCK to 5, WS to 6, SD to 7](assets/mini-wiring.svg)

| Microphone | Mini | |
|---|---|---|
| VDD | 3.3 | never to 5V: that breaks the microphone |
| GND | G | |
| L/R | G | the same G as GND. Pin 10 is as good: the Mini holds it at ground. Never leave it open |
| SCK | 5 | |
| WS | 6 | |
| SD | 7 | |

Go by the names printed on the boards: the picture shows what belongs together, not where the pins lie. Nothing plugged in while you solder. If the Mini later says it has no microphone, a wire is loose; SD is the most frequent one.

## The first start

1. Pair HID-Fi Companion with your HID-Fi, if it is not yet.
2. Plug the Mini into the computer that runs the Companion, and open its window.
3. **"A board without a Mini's program"**: click **Make it a Mini**. Everything on that board is erased; it takes about half a minute.
4. **"Choose a HID-Fi for your Minis"**: only the first time. That one listens to your Minis, so it has to stay powered.
5. Give the Mini a name and the room it will be in, and click **Add to my home**.
6. Unplug it, and plug it into a charger in its room. After a few seconds the window says **In reach**.

## Talking to it

Say **"Hi ESP"**, then what you want, in one go or after a pause: *"Hi ESP, turn on the kitchen light."*
**"Hi" wakes it more often than "hey"**, and a normal voice is enough: of 25 test voices, "Hi ESP" woke it 22 times and "hey ESP" 20 times; from far away or spoken softly 19 and 13.

| The blue light | |
|---|---|
| on, with a short wink every second | it is listening; sound leaves the Mini **only now** |
| bright with two short dark blinks | it wants a **yes** first (a pump, for example). Anything but a clear yes is a no |
| slowly on and off | your computer works on it |
| two short flashes, again and again | the task needs an answer: look at the dashboard on your phone |
| one long one | done |
| three slow blinks | not possible, or nobody can understand speech right now |

- **Mute:** in the Companion's window, on the dashboard, or hold the button for two seconds. It stays muted without power. A voice or a
  program can mute it, but only a hand lets it listen again.
- **Two Minis in earshot:** the nearer one does it, the light of the other goes out. Two people at two Minis both get what they asked for.
- **Stop:** "Hi ESP, stop" ends a task on your computer.
- **Tasks for your computer** ("open the calculator") are off until you switch on **Control this computer by voice**. Anyone near a Mini can
  speak to it. What changes something always waits for your yes on the dashboard.

## The button

One press does what you choose on the dashboard (Minis, the pencil): a shortcut on the computer your HID-Fi is plugged into.

## A second computer, and a new one

Your home lives on the computer where you set it up, and on your HID-Fi. For another computer, or as a backup:

1. In the window: **Use your home on another computer**. A file goes to your Downloads folder, and a code is shown **once**.
2. Write the code down, away from the file. The two together are the key to all your Minis; the file alone opens nothing.
3. On the other computer, pair the Companion with your HID-Fi. The window says that this HID-Fi has Minis: choose the file and type the code.

Both computers then work with the same home at the same time, and a name changed on one is changed on the other. A request for the
computer goes to one where **Control this computer by voice** is on and whose USB the HID-Fi is plugged into. Keep a backup: without the
file, the code and the first computer, every Mini has to be set up again by cable.

## A HID-Fi was lost or stolen

It holds the keys of your home. In the window: **A HID-Fi was lost or stolen**, then **New keys**. From then on the lost one knows nothing
of your home any more. Choose your HID-Fi again, and plug each Mini into this computer once: its name is there already, one click.
Names, rooms and shortcuts stay. Until it was plugged in, a Mini does nothing for the new home. Another computer opens your home again
with a new file and code; old files hold the old keys, so delete them.

## A new version

When HID-Fi Companion brings a newer program, its window says **"3 Minis have an older program"**. Click **Update them**: it goes over the
air, about a minute for the first one, no cable. One Mini tries it first and the others follow; you can go on talking to them. A program
that does not work is thrown out by the Mini itself, and it goes on with the old one. The computer has to stay on until the first
part ("Bringing it to your HID-Fi") is over.

## What it cannot do

- **It is no alarm system.** Never rely on it for smoke, gas, water, health, or a door lock. Radio fails, power fails, and nobody tells you in time.
- **It opens no door by voice**, and nothing that heats or runs on mains power: a television can speak too.
- **English only** for now, and one word to call it: "Hi ESP".
- **Noise and distance:** near it in a quiet room it works well. A loud game or television, or a soft voice across the room, often does not.
- **It does not know who is speaking.**
- **Two people who begin to speak in the very same moment,** at two Minis of one HID-Fi, may be taken for one; then one of them has to say it again.
- **Without a computer** only HID-Fi's own ear is left (its speech model comes from the Companion once, in the first minutes after your HID-Fi has joined): whole sentences made of your names and rooms, and it misses more of them (15 of 25 understood with five computer voices).
  If you add something ("... if it rains"), it mostly does nothing, but now and then it does the short sentence it knows. Only harmless things.
- **It cannot answer aloud** yet.
- It needs power all the time; there is no battery version.

## When something does not work

| | |
|---|---|
| The Companion does not show the board | another cable: most often it only charges. Then another USB port |
| "The board does not answer" | hold **BOOT** on the board while you plug it in, then try again |
| "Another program is using this Mini's cable" | close the Arduino IDE or another serial monitor, plug the Mini in again |
| "It works with another home now" | it was set up before, perhaps by you on another computer. **Move to my home** takes it over |
| Out of reach | does it have power? Is the HID-Fi on? Try it one room closer |
| It never wakes up | is it muted? Does the window say "Microphone on"? If there is no microphone in the list, check the wires |

## What is private

Nothing is recorded or kept. Before "Hi ESP" no sound leaves the Mini. Afterwards it goes, encrypted, to your HID-Fi and to your own
computer, which writes it down with a speech model of its own and forgets it. Nothing of it goes to the internet, except a task you give
the AI on your computer: that one is told your sentence, as when you type it.

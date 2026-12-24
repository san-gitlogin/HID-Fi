# TODO: HID-Fi for people with a disability

**Status: a direction from the owner (2026-12-24), ideas not yet researched. Starts after the AI release is stable.**

> The owner: HID-Fi can help disabled people even more than others. It must be so easy for them that it is easier still for
> everyone else, and they would love to have one.

**Criticality: HIGH.** For someone who cannot use a keyboard or a mouse, HID-Fi may be the only way into the computer. If it
fails, they cannot simply reach for the keyboard. Reliability and a way back come before any new feature.

## How to work on it

- Ask people first. Nothing here is proven until people who live with it have used it, without help from us, for some weeks.
- One design for everyone, with options; not a separate "disabled mode".
- Never require a hold, a double tap, a drag, two fingers, a quick reaction or a replug. There is always a plain tap.
- Never only colour, only sound or only movement. Always a second way to know.
- Every action can be undone or stopped, and Stop is always easy to reach.

## Ideas to research, by what is hard for the person

| What is hard | Ideas |
|---|---|
| Using hands, little strength, tremor | control by voice alone, start to end; big keys; ignore double hits; a pause before a key counts; one tap for a remembered task |
| Using one switch, or the head or eyes | HID-Fi steps through the choices, one press picks; works with the phone's own switch and eye control |
| Seeing | everything named for VoiceOver and TalkBack; AI answers read aloud; high contrast; big text without breaking the layout |
| Hearing | everything said is also shown; vibration |
| Speaking | big phrases to tap; voice models that cope with unclear speech |
| Remembering, reading, focusing | few choices at once; plain words; the same place every time; remembered tasks with a picture |
| Tiring quickly | fewer steps per job: count the taps, and bring the number down |

## First steps

1. Go through the whole dashboard with VoiceOver and TalkBack only, with one finger only, and at the largest text size. Write
   down every place where it stops.
2. Count taps and time for ten daily jobs (unlock, open an app, write a message, join a call ...). These are the numbers to
   improve.
3. Look at what exists (the systems' own Voice Control, Switch Control, eye control, other devices) and what people miss.
4. Find three to five people who would try it and tell us the truth.
5. Turn each finding into an automatic test, so that it never comes back.

Related: [KEYBOARD_LANGUAGES.md](KEYBOARD_LANGUAGES.md) - being able to use your own language is part of this.

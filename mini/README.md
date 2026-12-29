# HID-Fi Mini: the code

A Mini is an ESP32-C3 with a microphone, a button and a light that belongs to a home of HID-Fis. What a person needs to know is in
[docs/MINI.md](../docs/MINI.md); this is for whoever changes it.

## Where what is

| | |
|---|---|
| [`hid_fi/src/mini/`](../hid_fi/src/mini) | **The rules**, plain C++ without a board, a clock or a radio in them. The only place: the Mini, HID-Fi (`hid_fi/mini.h`) and the Companion (`companion/crates/hidfi-mini`) are compiled from these files |
| `mini/firmware/` | The Mini's program: microphone, wake word, button, light, flash. `bench.h` is only in the test build |
| `mini/sim/` | Simulated homes for the rules, and a planted fault for every one of them |
| `mini/mini.py` | Fetch the wake-word engine, build, flash, pack for the Companion |

| The rules, by file | |
|---|---|
| `seal` `wire` `link` | One message on the air: encrypted, signed, counted once, answered; the way past a dead HID-Fi |
| `pair` `tunnel` | How a key gets to a Mini (cable) or a HID-Fi (paired connection) |
| `things` `sign` `many` `roll` | What a Mini can do, what its light says, orders to many, who is there |
| `book` `peers` `house` | The home: names, rooms, keys. How HID-Fis and computers keep the same one, also after a loss |
| `stock` | The speech model on its way into the HID-Fi's flash |
| `wander` | A Mini that is carried to another room: when it changes to the HID-Fi there |
| `sound` `nearby` `ladder` `meaning` `phrases` | A voice from the Mini, which of two that heard it goes on, who understands it, and what a sentence does |
| `update` `courier` `maker` | A new program over the air: signed, one Mini first, back by itself |

## Changing a rule

1. Say it in the comment at the top of the file, with a number of its own.
2. Plant the fault: `HM_FAULT == <number>` does the wrong thing.
3. Let the simulation find it, and add the number in `mini/sim/simulate.py`.
4. `python3 mini/sim/simulate.py <part>`: the whole one finds nothing, the fault is caught.

A fault nobody finds means that the simulation has a hole. Never remove the fault instead.

What travels on the air or lies in a flash is never changed in place: Minis and HID-Fis are updated one after the other, so the old and the new
have to understand each other.

## Building

```sh
python3 mini/mini.py build                     # needs arduino-cli with the pinned ESP32 core (tests/deps.json)
python3 mini/mini.py flash /dev/cu.usbmodemXXXX  # one ESP32-C3; everything on it is replaced
```

The first build fetches Espressif's WakeNet at a fixed version. It may be used on Espressif's chips free of charge, and is not part of this repository.

## Tests

`python3 tests/run.py` covers all of it that needs no board: the rules (`tests/unit/test_mini_sim.py`), the program and its packing
(`tests/compile/test_mini_build.py`), keys and guards (`tests/static/test_mini_rules.py`), the Companion's side, its window and the dashboard's page.
[docs/TESTING.md](../docs/TESTING.md#hid-fi-mini) has the list, and what is measured on real boards before a release.

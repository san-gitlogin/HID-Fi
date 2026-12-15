# Test plan: where the boards and the computer are

What the Companion window and the dashboard say about a board - plugged in or not, which network, how to
reach it - is the first thing a person sees. Every claim must be what a machine measured, never a guess
(D-33). This plan lists the situations people live in, the edge cases, and how each one is held.

Started 2026-12-13 after the owner, at the hometown, was told "This computer is on ACT102704289533" (the
Bangalore router) and DA1A2C was shown "Not plugged in" with a stale address while its COM cable was in.

Levels: **U** unit (logic compiled from the firmware, or Rust), **S** simulation (board model
`tests/support/board_sim.py` + `companion_sim.py`, Companion `window_states` golden), **B** real board on the
bench, **H** real home network (owner's networks; never a router changed by a test - see tests_never_touch_routers).

## 1. Which network the computer is on (heartbeat `net.computer`, "bring")

| # | Situation | Expected | Level | Held by |
|---|---|---|---|---|
| 1.1 | Computer and board on one network | `here`, no "two networks" card | U S | test_where_the_computer_is: here |
| 1.2 | Router and its extender, one subnet, one router | one network, no hop | U | test_net_logic: extender_share_the_router |
| 1.3 | Extender with its own subnet and router (ARVISANTU C6) | named "ARVISANTU C6", bring moves there | U S | test_where_the_computer_is |
| 1.4 | **Two homes, same subnet (hometown ARVISANTU vs ACT, both 192.168.0.x)** | named by router: the home's network, never the other home | U S | test_net_logic + test_where_the_computer_is: never_named_after_the_other_homes_network |
| 1.5 | Computer behind a router the board never saw (friend's house, office) | "a network the board does not know", bring refused `unknown_network`, nothing moves | U S | same |
| 1.6 | Older Companion (no `rt`) | unknown unless right on the board's network | U S | same |
| 1.7 | Saved network whose router is not learned yet (saved before v4.5, or never joined since) | unknown for the computer (no guess) | U | test_a_computer_right_on_the_boards_network_is_on_it |
| 1.8 | Computer on Ethernet, board on WiFi, same router | same router id: named, `here` if same subnet | U | router.rs tests (gateway formats) |
| 1.9 | Computer's gateway not in the ARP table yet | `rt` 0 = unknown, never a wrong id | U | router.rs unknown_is_zero |
| 1.10 | macOS hides the WiFi name (SSID redacted) | nothing depends on the computer's WiFi name | U | router.rs (uses the gateway MAC only) |
| 1.11 | VPN on the computer (default route via a tunnel) | gateway has no MAC: `rt` 0, unknown | U | router.rs unknown_is_zero (no ARP entry) |
| 1.12 | Bring to the network the board is already on | `here`, no move | S | test_where_the_computer_is |
| 1.13 | Bring while someone uses the board right on its network | asks first (`busy`), force moves | S | test_where_the_computer_is |
| 1.14 | Forged or replayed bring | refused, nothing moves | S | test_where_the_computer_is |
| 1.15 | Real: Mac at the hometown, board on ARVISANTU_EXT; and in Bangalore, both on ACT | hometown: "does not know", never ACT; Bangalore: here, ACT | B H | companion/tests/presence_real.py - PROVEN 2026-12-14 (hometown) and 2026-12-15 (Bangalore) on 4C39EC |

## 2. Is the board plugged into this computer

| # | Situation | Expected | Level | Held by |
|---|---|---|---|---|
| 2.1 | Native USB port in this computer | card online, "This computer" | S | window_states golden |
| 2.2 | **Only the COM cable in this computer** | banner "plugged in by its COM port only", how to fix | S | golden com-port-only |
| 2.3 | Both ports of two boards, plus one board COM-only | one COM-only banner (counted, not guessed which) | S | golden (count) |
| 2.4 | Native cable with no data lines (charge-only) | the board says `usb_mounted:false`: "no data on that cable" card | S | golden remembered-no-usb-data |
| 2.5 | Board in another computer | "on another computer" from its own `usb_mounted` | S | golden remembered-on-another-computer |
| 2.6 | Board unplugged entirely | "Not plugged in", last address said as last seen | S | golden not-plugged |
| 2.7 | macOS holding a new USB layout ("Allow accessory") | not registered: ask the person, never click | B | macos-allow-accessory memory, boards.py |
| 2.8 | Board behind two hubs | found (nusb lists all) | B | boards.py |
| 2.9 | Recovery mode link | recovery card, not "not plugged" | S B | recovery tests |

## 3. Finding a paired board that moved

| # | Situation | Expected | Level | Held by |
|---|---|---|---|---|
| 3.1 | Same address | answers, MAC matches | U | usb_of_tests |
| 3.2 | **Old address now another board or device** | its answer never counts for this board | U | usb_of_tests |
| 3.3 | **Moved to another saved subnet (DA1A2C .0.102 -> .1.101)** | swept in its saved subnets, new address remembered, card updated | U B | on USB: locate.rs a_board_that_moved...; not on USB: usb_of_tests (MAC) + companion/tests/remembered_real.py - PROVEN 2026-12-15 on DA1A2C (.0.102 stale -> found at .0.113 by MAC, usb false, remembered) |
| 3.4 | Moved to a network never saved | not found: says so, never a stale address as current | S | golden not-plugged |
| 3.5 | DHCP gave the board a new address on the same subnet | ARP nudge finds it | U | neighbours.rs tests |
| 3.7 | **A new Companion, the board on USB but on another subnet (Mac on the main router, board on the extender's)** | found anyway: D-34 sweeps the /24s next door, the MAC decides | U (B at the hometown) | locate.rs a_new_companion_finds_a_board_on_the_subnet_next_door; neighbours.rs the_subnets_next_to_this_computers_own - real proof needs the hometown (in Bangalore both are on ACT) |
| 3.6 | Sweep cost | /22 at most, 300 ms connects, once per 30 s per board | U | neighbours MAX_HOSTS |

## 4. Opening the dashboard from the Companion

| # | Situation | Expected | Level | Held by |
|---|---|---|---|---|
| 4.1 | Browser reaches the board | opens it, name first | S | open_dashboard.py |
| 4.2 | Browser kept off the local network (macOS switch) | names the browser, opens the settings | S | open_dashboard.py |
| 4.3 | **Board on another subnet: `.local` cannot resolve** | only the address is tried and offered | U | act.rs::the_local_name_is_offered_only_when_it_can_resolve |
| 4.4 | Real: Chrome at the hometown, board at 192.168.1.104 | opens, or names the real block | B H | owner's one-step check pending |

## How to run

- U: `python tests/run.py` (unit tier), `cd companion && cargo test --workspace`
- S: `python tests/run.py --tier ui`; `cargo run -p hidfi-companion --example window_states` must equal
  `tests/golden/companion_window_states.tsv`
- B/H: after the owner's OK to flash and install; board tier `python tests/run.py --board`, `companion/tests/two_networks.py`

Every new report from a person becomes a row here and a test at the level it was seen, before the fix.

# Decisions

Why HID-Fi behaves the way it does, so nobody has to remember. Each entry says
what was decided, the reason (often the owner's own words), and the tests that
hold it in place.

Before changing a behaviour, read its entry. If the change goes against it, don't
quietly break the test: add a new entry that **revises** the old one, says what
changed and why, and point both at the tests. `tests/static/test_decisions.py`
fails if an entry names a test that no longer exists.

Guard formats:
- `path::test_function` for Python and Rust tests;
- `path: Scenario title` for BDD scenarios.

---

## D-01 · 2026-11-05 · Which saved network the board joins: the strongest

**Revised by D-02.** Still the rule on a board that nobody has used over a
network yet, and between the access points of one network.

The board joins the strongest saved network in range. A network seen on several
access points counts its strongest. A tie goes to the one saved most recently.
Names must match exactly. Once connected, the board stays put until the network
drops, like a phone.

**Why:** the owner's hometown has several networks (ARVISANTU C6, ARVISANTU EXT,
ARVISANTU). "I think it automatically chooses between which one has high signal.
Just confirm me and make sure we have automated tests... with some dummy network
with dummy strength."

**Guarded by:**
- `tests/unit/test_net_logic.py::test_three_networks_in_one_home`
- `tests/unit/test_net_logic.py::test_a_network_on_two_access_points_counts_its_strongest`
- `tests/unit/test_net_logic.py::test_a_refused_or_resting_network_is_skipped_even_when_strongest`
- `tests/unit/test_net_logic.py::test_names_match_exactly`

## D-02 · 2026-11-06 · The network your devices use wins, not the strongest

**Revises D-01.**

At home, one board joined ARVISANTU C6 (stronger where it sat) while the Mac and
the iPad were on ARVISANTU EXT, a different router and subnet. Nobody could reach
it. "This is something that would seriously piss off users... user have to
constantly switch between networks in order to just be able to connect to the
board." Strength only matters between the access points of one network; a board
nobody can reach is useless however strong its signal.

Rules (`hid_fi/net_logic.h`):

1. **The board learns where it is used.** An owner device reaching it over a
   saved network marks that network as used:
   - a signed-in dashboard over the home network;
   - the paired Companion.

   No prompts.
2. **The paired computer anchors it.** Screen sharing only works on the same
   network, and a phone can always use the board's own WiFi. So the network the
   paired computer last reached it on ranks first. Without one, the network
   used most recently ranks first.
3. **That network wins while it is workable** (−85 dBm or better), even against
   a stronger network nobody uses. *Revised 2026-11-07:* the first cut-off was
   −75 dBm. On the real board, the owner's extender measured −80 dBm and worked
   normally, but counted as too weak, so the board fell back to the stronger
   router nobody could reach. The cut-off is now where a link actually stops
   being usable, not where it is merely weaker. Weaker than that, or gone, the board falls
   back to D-01 and stays reachable.
4. **One network, several access points.** When the board joins a network it
   records its subnet. Saved networks on the same subnet (a router and its
   extender) count as one network: using one counts for all, and the strongest
   of them wins (roaming).
5. **Finding its people.** On a network nobody has used, if no owner device has
   reached the board within 5 minutes and another saved network is in range that
   it has not tried since starting, it moves there to look. It tries each one at
   most once per start, then settles on D-01.
6. **Coming home.** On a network that isn't the preferred one, the board checks
   every 2 minutes. When the preferred one is workable and no owner device is
   connected right now, it moves back. It scans only when there is something to
   decide, so a board that has tried every network and settled stops scanning.
7. **No flip-flopping.** It never moves away from a network an owner device is
   using, and never on one visit from another network: it chooses only at the
   moments above.
8. **The owner can choose.** The Settings list of saved networks shows which one
   is preferred, and one tap makes another preferred (`wifi_prefer`).

**Guarded by:**
- `tests/unit/test_net_logic.py::test_the_network_you_use_wins_over_a_stronger_one`
- `tests/unit/test_net_logic.py::test_a_preferred_network_too_weak_falls_back_to_the_strongest`
- `tests/unit/test_net_logic.py::test_one_network_on_two_names_roams_to_the_strongest`
- `tests/unit/test_net_logic.py::test_the_paired_computer_anchors_over_a_phone`
- `tests/unit/test_net_logic.py::test_the_most_recently_used_wins_without_a_computer`
- `tests/unit/test_net_logic.py::test_a_board_nobody_uses_looks_for_its_people`
- `tests/unit/test_net_logic.py::test_it_comes_home_but_never_away_from_someone_using_it`
- `tests/unit/test_net_logic.py::test_random_homes_against_the_written_rules`
- `tests/unit/test_net_logic.py::test_it_scans_only_when_there_is_something_to_decide`
- `tests/unit/test_net_logic.py::test_the_board_model_chooses_as_the_firmware_does`
- `tests/ui/bdd/features/home_network.feature: Signing in over the home network marks it as where the board is used`
- `tests/ui/bdd/features/home_network.feature: The network you use is marked, and another can be preferred`
- `tests/ui/bdd/features/home_network.feature: The paired computer's network says so`

## D-03 · 2026-11-05 · Recovery is over USB, and the one button changes nothing by itself

Recovery of a forgotten PIN or WiFi password happens only over USB, because
holding the board is what proves you own it. The one button use is recovery
mode: hold BOOT for 8 seconds to open a USB session. The button alone changes
nothing.

**Why:** a board with one USB port (the HID-Fi Dongle) has no COM cable. And no
physical rituals: "How in the world would a disabled man replug 3 times within 10
seconds... Leave it to only pinhole hold."

**Guarded by:**
- `tests/unit/test_recover.py::test_recovery_mode_shows_the_wifi_password_without_a_com_cable`
- `tests/unit/test_recover.py::test_recovery_mode_is_closed_when_the_tool_is_done`
- `tests/ui/bdd/features/ownership.feature: Someone on the home network cannot claim the board`

## D-04 · 2026-11-05 · Factory reset: four proofs, never fewer, and no pin in a pinhole

A factory reset needs one of four proofs:
- `confirm` over USB;
- the access PIN;
- a paired computer erasing down its own USB cable;
- the owner approving a request on the dashboard.

The interface warns what goes and what stays, counts down, and can be cancelled.

**Why:** "must be something that doesn't involve physical interaction... doable
via HID-Fi companion only. Faster, reliable, better and cheaper... friendly UI...
warnings that factory reset will delete all memory." It must also work from a
different computer, and for people who can't handle the board.

**Guarded by:**
- `tests/ui/bdd/features/factory_reset.feature: The warning says what goes and what stays, and nothing starts until I tick the box`
- `tests/ui/bdd/features/factory_reset.feature: A computer that is not paired asks, and the owner approves`
- `tests/ui/bdd/features/factory_reset.feature: The owner declines, and nothing is erased`
- `tests/unit/test_recover.py::test_factory_reset_unattended_without_yes_changes_nothing`

## D-05 · 2026-11-05 · A new place: clear guidance, no prompt on the dashboard

When the board is somewhere new, the Companion and the docs say what to do. The
dashboard does not prompt.

**Why:** "A is just enough. B - just the first time... intrusive."

**Guarded by:**
- `companion/crates/hidfi-companion/src/menu.rs::no_pin_and_off_network_are_named`

## D-06 · 2026-11-06 · Old phones and tablets: one page, a layer only where it is needed

One dashboard for every device. An older browser gets a layer that fills in what
it lacks; a current one checks five features and skips it. The layout must match
the modern page to the pixel. Floor: Safari 12, Chrome 79, Firefox 75.

**Why:** "The idea of HID-Fi is mainly to support older devices... connect to it
from any device that has touchscreen and you can start using it... very very
careful that it should not affect any regression, and mainly not degrade
performance." Every mix of missing features is tested: "5 power 5 combination
that you have to test out thoroughly."

**Guarded by:**
- `tests/ui/legacy/test_combinations.py::test_every_combination`
- `tests/ui/legacy/test_legacy.py::test_a_current_browser_never_runs_the_layer`
- `tests/ui/legacy/test_legacy.py::test_touches_alone_drive_the_pad_keys_and_buttons`
- `tests/ui/legacy/test_legacy.py::test_the_layer_settles_on_an_idle_page`

## D-07 · 2026-11-06 · Input leaves on the input path: no frame waits, no idle loops

Pointer, key and gamepad messages are sent from the touch's own event, at most
every 8 ms (the USB polling interval). Nothing runs while nobody is touching. A
key press allocates no memory.

**Why:** "Keyboard feels laggy, the pointer feels laggy... we have ultrafast
responsiveness and very less latency in the dashboard with even mid range
devices." Measured with a slow redraw: pointer movement went from 20.8 ms to
0.1 ms.

**Guarded by:**
- `tests/ui/legacy/test_latency_budget.py::test_touch_to_message_within_budget_on_a_slow_cpu`
- `tests/ui/legacy/test_input_path.py::test_nothing_runs_while_nobody_touches`
- `tests/ui/legacy/test_input_path.py::test_a_gamepad_tap_faster_than_a_frame_reaches_the_computer`

## D-08 · 2026-11-06 · A saved network whose password changed: never a reason to move

**Refines D-02.**

A network that has worked but whose router now refuses the saved password (it was
probably changed at the router):

- **Kept, not forgotten.** Routers sometimes misreport. After 3 refusals it rests
  for 5 minutes while the other saved networks are tried, and the board's own
  WiFi stays up throughout.
- **Never a reason to move.** The board doesn't leave a working network to "come
  home" to it, and doesn't scan for it. If it is the preferred network but a
  router and its extender share it, the member that still takes the password is
  home.
- **Off a network, it comes after the others,** even when it is the strongest.
  It is still tried when nothing else is in range, in case the router misreported
  or the password was changed back.
- **Settings says so on its row:** "the router no longer takes the saved password -
  changed? Scan, pick it, enter the new one". Entering it, or a join that works,
  clears it.

**Why:** "have we handled password change scenario. Where known networks got
their password changed". We hadn't, and D-02 had made it worse. A preferred
network with a changed password pulled the board off a working network every 5
minutes, for about a minute each time, until someone re-entered the password.

**Guarded by:**
- `tests/unit/test_net_logic.py::test_a_changed_password_never_pulls_it_off_a_working_network`
- `tests/unit/test_net_logic.py::test_random_homes_against_the_written_rules`
- `tests/ui/bdd/features/home_network.feature: A saved network whose password changed says so, and the board stays where it works`
- `tests/ui/bdd/features/settings.feature: Entering the new password of a network whose password changed clears it`

## D-09 · 2026-11-07 · An updated board stays on the network it was on

**Refines D-02.**

On the first start after an update from a version before D-02, no saved network
has been marked as used yet. The network the board was last on (the older
firmware always kept it first in the list) becomes the one it is used over. It
happens whenever no network is marked used, which also covers a board taken down
to an older version (which saves the list without the marks) and back up.
Seeding creates the history, so it can't repeat on its own. *Revised
2026-11-07:* v4.3 kept a "seeded once" flag. 09F7C8, flashed down to v4.2.2 and
back to v4.3, then had no history and no seed, and joined C6.

**Why:** v4.3 reaches most boards over the air. Without this, in a home with
several routers, the restart after the update joined the strongest router. If
nobody used that one, the board was out of reach until it went looking 5
minutes later. DA1A2C, the owner's own board, did exactly that when updated on
2026-11-07: it joined ARVISANTU C6, away from the Mac.

**Guarded by:**
- `tests/unit/test_net_logic.py::test_an_updated_board_stays_on_the_network_it_was_on`

## D-10 · 2026-11-07 · Reach the board by name: count only devices right on its network

*Revised by D-14 (2026-11-23):* "right on its network" also needs the computer's address
inside the board's own subnet - traffic from the extender's subnet arrived with the
Mac's own address and made a Mac there look right on the board's network.

**Refines D-02.**

A board can be on one home network at a time, and its `.local` name only works on
that network and on the board's own WiFi. People use the name and don't remember
IP addresses. The board therefore aims to be on the network the owner's devices
are **directly** on, and tells a device on the wrong side what to do.

- **Only devices directly on the board's network count as using it.** They count
  towards choosing its network, and towards "someone is using it now", which
  blocks any move:
  - a page opened by the board's `.local` name (the name never crosses a router);
  - a page opened by address that then reaches the name (`net_here`);
  - a paired Companion whose own address (`via`) is the one the request came from.

  A device routed in from another network (one router behind another) can still
  open the board by IP. It never counts and never pins the board.
- **A device on the wrong side is told what to do, without addresses.** A page
  opened by IP that can't reach the name shows a small, dismissible banner.
  - **Bring the board here:** you pick which WiFi this device is on, and the board
    moves there. If someone else is directly using the board, it asks first.
  - **Use the board's own WiFi:** the same `.local` address works there.

  This is not the "new place" prompt D-05 rejected. It shows only when this
  device demonstrably can't reach the board by name.
- **Signal strength decides only within one network.**
  - When joining, the board takes the strongest access point of the chosen name
    (all channels scanned, sorted by signal); the core's default was the first
    one found.
  - While connected, it roams to an access point of the same network (same name
    or same subnet) when the current one is weaker than −70 dBm and another is at
    least 10 dB stronger, never while an owner device is using it.
  - It never hops between networks on strength.

**Why:** in the owner's hometown, C6 sits behind ARVISANTU. The owner's Mac and
phones moved to C6, while the board had learned ARVISANTU from overnight tests,
including visits routed through C6's router, which counted as "used here". The
phones could not open `esp-hid-09f7c8.local`, and the dashboard was slow over two
hops. "As an end user, user would not be willing to visit webpages via IP and
that's why we had the .local URL... What if multiple devices try to connect to
the board from different network but within range."

**Guarded by:**
- `tests/unit/test_net_logic.py::test_it_roams_within_one_network_and_never_between_networks`
- `tests/unit/test_net_logic.py::test_random_homes_roam_by_the_written_rule`
- `tests/ui/bdd/features/home_network.feature: Opened by address from another network, the page says so and the visit does not count`
- `tests/ui/bdd/features/home_network.feature: Opened by address right on the board's network, the page checks the name and counts`
- `tests/ui/bdd/features/home_network.feature: Bring the board to this device's WiFi - pick it, and the board moves`
- `tests/ui/bdd/features/home_network.feature: Someone using the board on its network is asked about before it moves`
- `tests/ui/bdd/features/home_network.feature: The board's own WiFi is offered, with the same address`
- `tests/ui/bdd/features/home_network.feature: A paired computer behind another router does not anchor the board`
- `tests/board/test_networks_rehearsed.py::test_joined_where_nobody_is_it_comes_home`
- `tests/board/test_networks_rehearsed.py::test_a_stronger_network_nearby_never_pulls_it_away`
- `tests/board/test_networks_rehearsed.py::test_restarted_it_goes_straight_to_the_preferred_network`
- `tests/board/test_networks_rehearsed.py::test_the_owner_moves_and_their_hotspot_goes_it_finds_them_again`
- `tests/board/test_networks_rehearsed.py::test_brought_to_a_network_out_of_range_it_comes_back`
- `tests/board/test_networks_rehearsed.py::test_a_weak_access_point_roams_only_when_nobody_uses_it`
- `tests/board/test_networks_rehearsed.py::test_an_extender_with_another_name_is_the_same_network`
- `tests/board/test_networks_rehearsed.py::test_asked_to_move_during_a_join_it_goes_where_asked`
- `tests/board/test_reach_by_name_live.py::test_from_another_network_the_banner_shows_and_the_visit_does_not_count`
- `tests/board/test_reach_by_name_live.py::test_bring_the_board_here_asks_first_when_someone_is_using_it`

*2026-11-11:* proven on the real board without a second router or a person moving
about (`net_sim`, owner: "I want all the tests to be automated including the one you
complain of having a real device hotspot and asking me to perform actions or move
around"). The rehearsal found that "Bring the board here" during a join still on
its way was overridden by that join; the asked-for network is now joined at once.

## D-11 · 2026-11-11 · A failed update connection says where it stopped, and asks the name again

When the board cannot reach the update server, its log names the stage and the
address: `name` (the host would not resolve), `connect` (the address would not
open), `tls_timeout` (it opened, then the handshake stalled), `tls` (mbedTLS's own
error), or `no_answer` (connected, the answer never came). Example:
`[OTA] no connection (-1 after 10494 ms, attempt 1: connect
release-assets.githubusercontent.com:443 185.199.109.133)`. The host is the last
redirect's. A URL's `user:password@` never reaches the log.

When the address itself is in doubt (`connect`, `tls_timeout`), the board forgets
the name before the next try. That try asks the router again and usually gets
another of the host's addresses.

**Why:** the board's check failed from the owner's hometown network for days,
and the log said only `no connection (-1)`. On 2026-11-11 at Bangalore it failed
again. One of GitHub's four download addresses (185.199.109.133) did not answer
from the home network, while the other three connected in 10 ms. The router hands
the four out in turn, and the board kept the first one it got until it expired,
so every try went to the dead one. The Mac beside it worked because it moves on
to the next address after 7.5 s. Proven on 09F7C8: before, 4 of 4 tries failed;
after, the second try reached another address and the check passed. The owner:
"Please look at the OTA. It's very important and necessary. I don't want any
regression issues."

**Guarded by:**
- `tests/unit/test_ota_logic.py::test_a_failed_connection_says_where_it_stopped`
- `tests/unit/test_ota_logic.py::test_the_host_a_failure_names`
- `tests/unit/test_ota_logic.py::test_every_planted_bug_is_caught`


## D-12 · 2026-11-22 · The Core's base clicks shut like a remote's battery cover, sized for a coarse print

The HID-Fi Core's base hooks in at the front with two 1 mm tabs and clicks shut at
the back: two flat spring beams in the plate carry square catches into a window in
the back wall. A fingernail through the window opens it. Every mating gap is 0.3 mm,
the build fails unless a plate grown by a coarse print's error (0.24 mm sideways,
0.28 mm up and down) still meets nothing, and nothing that flexes may stand up off
the bed (it would bend across its layers). Strain stays inside PETG's repeat-use
limit (2.5%); closing takes 3-20 N, opening 10 N at most.

**Why:** the first print fitted the board perfectly, but its 0.8 mm front tongue never
went into a slot with 0.10-0.15 mm round it, and a press-fit peg snapped when the
base was pulled off. The owner: "3D printing has the swirls around each and
everything, and when we plan a design like something to be inserted, it simply
doesn't work. You know how battery compartment works in TV remotes. No screws
involved but there will be something that can snap better. That shall not be slim or
easy to break, but carefully engineered."

The parametric source stays outside this repository (it checks itself, with a
planted fault for every check); these tests measure what is published here.

**Guarded by:**
- `tests/static/test_shell_print.py::test_the_front_tabs_have_a_coarse_prints_room_all_round`
- `tests/static/test_shell_print.py::test_the_catches_click_into_the_window_with_room_to_spare`
- `tests/static/test_shell_print.py::test_the_plate_clears_the_peg_posts_above_it`
- `tests/static/test_shell_print.py::test_the_plate_itself_has_no_pegs_or_press_fits`
- `tests/static/test_shell_print.py::test_the_latch_bends_inside_petgs_repeat_use_strain`
- `tests/static/test_shell_print.py::test_the_published_design_passed_every_build_check`

## D-13 · 2026-11-22 · The board says how hot it runs, and the power card says what really keeps the radio on

The firmware reads the ESP32-S3's die sensor every 2 s. `status` carries `temp_c`
and `temp_peak_c`; `temp_log` returns the last four hours a minute at a time, with
gaps left as gaps, so a tool that was not watching can still see what happened. The
dashboard's device card shows it. `tools/thermal_watch.py` logs it for hours and
finds by itself when the board was put in its shell or taken out (a steady-
temperature shift nothing the board reports explains), and never blames the shell
for the board's own load.

The power card no longer says "Radio sleeping" while the access point is on: Espressif
documents that modem sleep "works in station-only mode" (ESP-IDF stable, ESP32-S3,
"Wi-Fi Power-saving Mode", read 2026-11-22), so the access point keeps the radio
awake whatever the power mode asks.

**Why:** the first printed Core was hot to the touch after 4-5 hours plugged in and
doing nothing, and nothing on the board could say how hot. The owner: "How would you
read temperatures?" and "which you shall not assume that the board is under shell
always, as a human I would remove it or put it back".

*Revised 2026-11-22, the same day:* **watching must never cost latency.** The owner:
"The watcher at any cost should not degrade the performance of the board and the
latency... I hope we have automated risk management too." So:

1. The sensor is read by its own task on core 0 at the lowest working priority, never
   by `loop()` (core 1, the input path); `loop()` and the handlers copy its results
   under a spinlock held for the copy alone.
2. Every read is timed. Three reads in a row over 1.5 ms switch the sensor off until
   the next start (`temp_off: "slow"`); a read paused now and then by WiFi does not.
   `temp_us_max` reports the slowest.
3. `tools/thermal_watch.py` reads `/api/status` over HTTP only, never a WebSocket,
   never faster than every 10 s, a minute or more while a dashboard is open or an
   update runs, and doubles its interval (to 5 min) while the board answers slowly.
4. On 09F7C8, A/B against v4.3.1 (no sensor code) on the same board, twice each: the
   serial round trip 18.0 ms median both; the dashboard's ping 7.8-8.8 ms against
   8.5-9.0 ms; under a 60 Hz pointer stream 10.6-11.6 ms against 10.1-10.6 ms. With a
   watcher polling five times harder than the tool may: median 7.73 against 8.18 quiet.

What the numbers mean for the shell (vents in the base, the access point's default)
waits for the measurements in docs/ROADMAP.md; this entry only makes them possible.

**Guarded by:**
- `tests/unit/test_thermal.py::test_every_planted_bug_is_caught`
- `tests/unit/test_thermal.py::test_a_minute_the_sensor_failed_is_a_gap_not_the_last_value`
- `tests/unit/test_thermal.py::test_the_firmware_feeds_the_sensor_into_this_header`
- `tests/unit/test_thermal_watch.py::test_putting_it_in_a_shell_is_found_without_anyone_saying_so`
- `tests/unit/test_thermal_watch.py::test_the_radio_waking_is_not_blamed_on_the_shell`
- `tests/unit/test_thermal.py::test_three_slow_reads_in_a_row_switch_the_sensor_off_for_good`
- `tests/unit/test_thermal.py::test_a_read_paused_now_and_then_is_not_a_fault`
- `tests/unit/test_thermal_watch.py::test_the_watcher_backs_off_whenever_the_board_has_better_things_to_do`
- `tests/unit/test_thermal_watch.py::test_the_watcher_never_opens_a_websocket_or_sends_input`
- `tests/board/test_thermal_hw.py::test_a_watcher_does_not_slow_the_dashboard`
- `tests/board/test_thermal_hw.py::test_the_sensors_reads_stay_inside_the_guards_budget`
- `tests/ui/bdd/features/settings.feature: The device card says how hot the chip runs, and its peak since start`
- `tests/ui/bdd/features/settings.feature: The radio only really sleeps with the access point off, and the card says which`

## D-14 · 2026-11-23 · Two subnets in one home: named, found, and the board brought over

**Revises D-10's "right on the board's network" and adds to D-02.**

The owner's home: "ARVISANTU" is the main router (192.168.1.x); "ARVISANTU C6" and
"ARVISANTU EXT" are extenders, and C6 runs a subnet of its own (192.168.0.x) behind the
main router. The Mac moves between ARVISANTU and C6 by itself (the macOS log shows
it hop four times in two minutes) and so does the board. The Companion then said
"not on this computer's WiFi - set it up from the board's own WiFi" while both were
on saved networks of the same home. The owner: "I have seen this problem many times,
where though I am in same network I was seeing in companion that the board is not the
same network as MAC. Please handle these" and "STRICTLY NO ASSUMPTIONS".

It was measured, not guessed: the board's mDNS answered a unicast query; mDNS just
does not cross from one router's network to the other, and the Mac had moved.

1. **The board names both networks.** It records each saved network's mask when it
   joins (raw, as the router gave it; never guessed - 192.168.1.11 is not on
   192.168.0.0 just because a /23 would say so). Each Companion heartbeat's answer says
   which network the board is on, which saved network holds the computer's own address
   ("" when none), whether they are the same, and each saved network's subnet.
2. **The Companion says so,** in place of "not on this computer's WiFi": "This computer
   is on ARVISANTU C6, the board is on ARVISANTU: two networks", with **Bring the board
   to this computer's network** - a request signed with the pairing like an update
   (`op: "bring"`), done by the dashboard's own rule: it asks first when someone is
   using the board right on its network, and refuses (`unknown_network`) when the
   computer's network is not one the board has saved. A board it cannot reach at all
   is "last on <network>", not set up from scratch - after the same 20 s whether it was
   never found or was online and then lost (that one said "Connecting to <its old
   address>" for ever, 2026-11-23). When it was last on this computer's own network,
   the card says the board left it and how to bring it back, never "join this
   computer to" the network it is already on: from the main router this computer
   cannot reach the extender's own subnet (the other way it can).
3. **The Companion finds the board without mDNS:** every address it had (the newest
   four), the OS's ARP table for its MAC after one datagram to each address of this
   computer's subnets (real netmasks, at most a /22), and the subnets of the board's
   saved networks swept for port 80 - at most every 2 minutes, and only for a board on
   this computer's USB that nothing else found. The MAC the address reports decides,
   as for every candidate.
4. **Right on the board's network** (D-10) now also needs the computer's address inside
   the board's own subnet (or its access point): traffic between the main router's
   subnet and the extender's arrived with the Mac's own address (no address
   translation on that path), so "said == came from" held for a Mac on the other
   subnet (found on 09F7C8). After the board joins a network nobody counts as
   right on it until their next heartbeat, and a heartbeat in the moment before an
   asked-for move cannot anchor the network being left.
5. **A move answers first.** `wifi_prefer now` and `bring` reply, then move 3 s later:
   a reply sent after the move never arrived, and 300 ms and 1.5 s still lost it 1 run
   in 3 just after a join (one TCP retransmission is ~1 s). A Companion that gets no
   answer says "moving" and finds the board where it went.

Proven on 09F7C8 with the real Companion service (companion/tests/two_networks.py):
moved to the other router, found again by itself in 23 s, both networks named, brought
back with one click. The board test ran 6 of 6 with every answer received.

**Guarded by:**
- `tests/unit/test_net_logic.py::test_a_mask_is_never_guessed`
- `tests/unit/test_net_logic.py::test_an_address_is_on_the_saved_network_whose_subnet_holds_it`
- `tests/unit/test_where_the_computer_is.py::test_the_heartbeat_names_both_networks_when_they_differ`
- `tests/unit/test_where_the_computer_is.py::test_a_routed_computer_carrying_its_own_address_is_not_right_on_the_network`
- `tests/unit/test_where_the_computer_is.py::test_after_a_move_nobody_counts_as_right_on_the_new_network_until_they_say_so`
- `tests/unit/test_where_the_computer_is.py::test_bring_asks_first_when_someone_is_using_the_board_on_its_network`
- `tests/unit/test_where_the_computer_is.py::test_bring_to_a_network_the_board_does_not_know_moves_nothing`
- `tests/unit/test_where_the_computer_is.py::test_a_forged_or_replayed_bring_moves_nothing`
- `tests/unit/test_where_the_computer_is.py::test_the_firmware_records_each_networks_mask_and_answers_bring_signed`
- `tests/board/test_where_the_computer_is_hw.py::test_on_two_networks_the_board_is_named_and_brought_back`
- `companion/crates/hidfi-companion/src/menu.rs::two_networks_are_named_with_a_way_to_bring_the_board_here`
- `companion/crates/hidfi-companion/src/menu.rs::a_board_last_seen_on_another_home_network_is_not_set_up_from_scratch`
- `companion/crates/hidfi-agent/src/locate.rs::a_board_that_moved_to_another_of_its_networks_is_found_in_its_subnets`
- `companion/crates/hidfi-agent/src/locate.rs::a_board_mdns_cannot_reach_is_found_through_the_arp_table`
- `tests/ui/companion/features/window.feature: On the home's other network, the board is brought to this computer's network`

## D-15 · 2026-11-23 · With the preferred network away, the one used last is home (revises D-02)

**Seen:** the owner brought the board to a hotspot (it became the computer's network),
switched the hotspot off and was home on ARVISANTU. The board fell back to the louder
saved network, ARVISANTU C6 (an extender with its own subnet, 2 dB to 19 dB louder
where the board sits), and stayed: D-02 counted any network an owner ever used as home,
so it never looked again - and the owner's computer on ARVISANTU cannot reach C6. The
rehearsal of exactly that story passed only when ARVISANTU happened to be louder (it
failed 2 full runs in 3); staged with the neighbour louder it failed every time, on
v4.3.1 as on v4.4 before this.

**Decision:** when the preferred network (the paired computer's, else the one used
most recently) is not in range or too weak, home until it is back is the network
used most recently that is in range and workable. The board moves there - at once,
as for coming home - only from a network used less recently, never between two
names of one network, and never away from an owner device using the board right
there (D-10). The preferred network back in range wins over it. It scans for that
network while one used more recently than the one it is on could be in range - also
when the preferred network is resting after failed joins, which had stopped every
scan, so nothing was ever decided (the first try of this fix, on 09F7C8). On the
most recently used network already, nothing more is scanned than before.

**Also:** the rehearsal now plays the owner's computer itself (a Companion paired over
USB, beating from this computer) and first puts the board on a network this computer
is on. It relied on the owner's real Companion without checking it was there.

**Guarded by:**
- `tests/unit/test_net_logic.py::test_with_the_preferred_network_away_the_one_used_last_is_home`
  (with three planted mutations of the new rule, each caught)
- `tests/unit/test_net_logic.py::test_random_homes_against_the_written_rules`
- `tests/unit/test_net_logic.py::test_every_planted_bug_is_caught`
- `tests/board/test_networks_rehearsed.py::test_the_hotspot_goes_and_a_stronger_neighbour_does_not_keep_it_from_the_owner`
- `tests/board/test_networks_rehearsed.py::test_the_owner_moves_and_their_hotspot_goes_it_finds_them_again`

## D-16 · 2026-11-25 · One network is one subnet behind one router (revises D-02)

**Seen:** the owner's hometown extender ARVISANTU C6 and his Bangalore router ACT are both
192.168.0.x. D-02 counted "same subnet" as one network (a router and its extender), so the
board treated two homes 350 km apart as one: asked for C6 in Bangalore it answered "on it".

**Decision:** two saved networks are one network when they share a subnet **and** a router.
After each join the board learns its router - an id of the gateway's MAC, read from its own
ARP table under the network stack's lock (one ARP request if missing), saved with the network
(`rt`), never shown (status `router_known` only says it is learned). A router not learned
yet - networks saved before this, until their next join - splits nothing: D-02 as before. A
router and its extender share the router and stay one network. Nothing is asked of anyone.

**Guarded by:**
- `tests/unit/test_net_logic.py::test_two_homes_on_one_default_subnet_are_two_networks`
- `tests/unit/test_net_logic.py::test_random_homes_against_the_written_rules`
- `tests/unit/test_net_logic.py::test_every_planted_bug_is_caught`
- `tests/board/test_networks_rehearsed.py::test_two_homes_on_one_subnet_are_two_networks`

## D-17 · 2026-11-25 · Tests never drop off or rejoin the owner's router

**Seen:** during the network rehearsal module the owner's router lost its internet and had to
be restarted by hand. Every rehearsed move had really disconnected from and rejoined it - a
made-up network "rode" the real one by a real join - dozens of associations and address
requests in minutes. The cause was not proven; the risk is not acceptable: the owner may be
away (Remote Control) and the session itself runs over that router.

**Decision:** in a rehearsal (`net_sim`, `net_fault`) with the radio associated, leaving a
network and joining the real one or a made-up one riding it happen in the board's logic only:
the link reads down, the supervisor scans, chooses and "joins" exactly as for real, and the
join completes after a moment - or times out if staged as not there. The radio stays
associated. Real joins remain where a test is about a real network; status counts them
(`radio_joins`, `radio_drops`). The test harness fails a rehearsal test that causes any, and
rations all others to 10 real joins in any 10 minutes, pausing instead of pressing on.

**Guarded by:**
- `tests/conftest.py::_the_router_is_spared` (every rehearsal test: zero real joins or drops)
- `tests/unit/test_e2e_unattended.py::test_rehearsals_touch_no_radio`

## D-18 · 2026-11-25 · Text types at a chosen pace, from the loop, in order

**Asked:** a viewer of the demo video: "the typing speed is much fast, can't we control
it somehow". The owner: under the keyboard, in an advanced section of its own (like the
trackpad's), out of the way of anyone who just types; modular; tested very carefully.

**Decision:** `type` answers at once and the text types from loop() through typer.h, one
character at a time: the very same keys and waits as before (the typing section records a
character's actions instead of sending them - its real-core golden recordings are
unchanged), plus the pace's gap. Pace 0 is the board's own (the default, exactly the old
timing); 1-60 characters a second otherwise, never faster than a character's own keys; an
optional rhythm varies each gap by up to 30%. Pause and stop act between characters only;
stop lifts exactly the keys typing had down. A `press` while text types joins the stream
after it - type, press, type keep their order now that nothing waits. A newline types as
the Enter button always did (100 ms after, held 50). Shortcuts, macros and the vault keep
full speed. Dashboard: keyboard view, "Typing speed", closed by default; Pause and Stop
appear only while a paced text types.

**Guarded by:**
- `tests/unit/test_typer.py::test_the_boards_own_pace_is_exactly_the_old_one`
- `tests/unit/test_typer.py::test_every_planted_bug_is_caught`
- `tests/unit/test_typing.py::test_bench_catches_planted_bugs`
- `tests/e2e/test_typing_pace.py::test_a_pace_of_ten_puts_characters_a_tenth_of_a_second_apart`
- `tests/e2e/test_typing_pace.py::test_a_shortcut_sent_while_typing_goes_after_the_text`
- `tests/e2e/test_typing_pace.py::test_stop_leaves_a_prefix_and_no_key_held`

## D-19 · 2026-12-06 · Both pointers always: switching never reboots

**Asked:** the owner, on AI control: "You shifting to absolute mode, coming back is a bad
user experience making the board reboot again and again, tossing its wifi connectivity as
well as the user's browser connectivity. Think of a better design."

**Decision:** one HID device (`hid_fi/pointer.h`) carries a relative mouse (first, report ID
2) and an absolute pointer (second, report ID 7). `mouse_abs` and the `0x03` frame work in
either mode; `pointer_mode` is a saved preference for how the trackpad's relative moves are
sent, applied at once (`rebooting: false`). Buttons are one state: before the other pointer
reports, or when the mode changes, a held button is released, so a switch ends a press and
never leaves one down. The gamepad switch still reboots (it adds a device).

**Measured** (09F7C8, macOS 15.8.1, 2026-12-06): absolute 16384/16384 -> exact centre,
0 and 32767 -> the corners; relative before and after; mode switches with uptime counting
on; press, pointer switch, mode switch, double click: left button up after each.

**Not yet proven:** Linux (two Mouse application collections in one interface may merge
into one input device), Windows absolute monitor coverage, UEFI. If one misbehaves, the
absolute pointer moves to its own HID interface, as PiKVM does.

**Guarded by:**
- `tests/unit/test_dual_pointer.py::test_the_firmware_carries_both_pointers_in_one_device`
- `tests/unit/test_dual_pointer.py::test_the_buttons_live_on_the_relative_mouse_only` (D-23 revised the hand-over)
- `tests/unit/test_dual_pointer.py::test_switching_the_pointer_mode_never_reboots`
- `tests/unit/test_dual_pointer.py::test_mouse_abs_works_in_relative_mode`
- `tests/ui/bdd/features/settings.feature: Switching the pointer mode is instant and never restarts the board`

## D-20 · 2026-12-06 · The agent link: a paired Companion over the keyboard's own USB, off by default

**Asked:** the owner wants an AI to drive the computer through HID-Fi on any board (the Dongle has
no COM port; over WiFi a PIN is needed), and took no position on the security trade-off ("not sure
what you mean"), leaving it to the safest design.

**Decision:** `agent_link {on}` (saved, off by default; it adds a USB serial interface, so the board
restarts) puts a serial link beside HID on the native port. Opening it never restarts the board.
A session starts with `{"op":"hello"}` (a fresh random nonce); every command carries a paired
Companion's id, a rising `seq` and `mac = HMAC-SHA256(pairing key, "agent|nonce|seq|cmd")`, so only
the paired Companion can drive it and nothing recorded can be replayed. Only input commands are
taken (typing, keys, pointer, status) - never the PIN, the vault, WiFi, recovery or settings. A
session ends after 10 minutes without a good command. On a recovery boot the recovery link takes
the place.

**Why off by default:** hardware keystrokes reach places software cannot (a UAC prompt, a login
window); a link any local program could open must be a choice, and signed.

**Guarded by:**
- `tests/unit/test_agent_link.py::test_only_input_commands_are_allowed`
- `tests/unit/test_agent_link.py::test_the_link_is_off_by_default_and_signed`
- `tests/unit/test_agent_link.py::test_the_host_signs_exactly_what_the_board_checks`

## D-21 · 2026-12-08 · The agent link can be switched on from the dashboard, with an access PIN set

**Asked:** the owner, after a board's COM cable could not be reached through a hub: "do the proper fix" - no
COM cable should be needed to switch the agent link on.

**Decision:** Settings has an "AI agent link" switch that sends `agent_link {on}`. Over WiFi, switching it
**on** needs an access PIN set (`pin_required` otherwise) - the same rule as sharing the home internet;
switching it off is always allowed. USB is unchanged. The dashboard says what it does before it is done (a
paired Companion types through the USB cable, every command signed; the board restarts).

**Why:** D-20 made the link a deliberate, signed choice; a PIN-gated dashboard switch keeps it a choice of the
board's owner while freeing it from the COM cable, which the Dongle does not have at all.

**Guarded by:**
- `tests/ui/bdd/features/settings.feature: Switching the AI agent link on explains it first, and a no changes nothing`
- `tests/ui/bdd/features/settings.feature: The AI agent link switched on from the dashboard, and the board restarts to add it`
- `tests/ui/bdd/features/settings.feature: Without an access PIN, the AI agent link cannot be switched on over WiFi`

## D-22 · 2026-12-09 · A board's USB serial that is not in recovery mode gets no recovery panel

**Asked:** the owner, on the Companion showing two boards as "Recovery mode ... This board is not in recovery
mode": "Is this some bug that we didn't fix or is it expected?"

**Decision:** the Companion still asks every Espressif native serial whose serial number is a board's MAC
whether it is in recovery mode, but a link that answers "not in recovery" now gets no recovery panel - so the
board's card is not labelled "Recovery mode" and the header does not count it. Before D-20 a board's own USB
serial existed only in recovery mode, so such an answer meant "it just closed" and saying so was right; since
D-20 the same serial is the AI agent link.

**Revises:** the earlier behaviour (a link not in recovery showed "This board is not in recovery mode" on its
card), held by the test `a_link_that_is_not_in_recovery_says_so`, now `a_link_that_is_not_in_recovery_gets_no_recovery_panel`.

**Guarded by:**
- `companion/crates/hidfi-companion/src/recovery.rs::a_link_that_is_not_in_recovery_gets_no_recovery_panel`
- `tests/ui/companion/features/window.feature: A board with the AI agent link on is not shown as recovery mode`

## D-23 · 2026-12-10 · The buttons live on the relative mouse only; the absolute pointer is a position

**Asked:** the owner, for v4.6: "make sure that the product released is of industry standards" - and the v4.6
board run found that clicks after relative moves never reached a Mac.

**Decision:** the absolute pointer's collection carries X and Y only. Buttons, wheel and pan are the relative
mouse's, and every button change goes out there with no motion, whichever pointer moved last. With the five
buttons declared in both collections (D-19 used the stock absolute-mouse descriptor), macOS took the button
state from one collection alone: a press on the relative mouse never arrived while its moves did, and the
dashboard's trackpad clicks are relative. One button state in one place also removes D-19's hand-over (the old
pointer reporting "up" before the other reports): nothing can be held on a pointer nobody moves.

**Revises:** D-19's descriptor (TUD_HID_REPORT_DESC_ABSMOUSE with buttons) and its hand-over, held by
`test_a_held_button_is_released_before_the_other_pointer_reports`, now `test_the_buttons_live_on_the_relative_mouse_only`.

**Measured** (4C39EC, macOS 15, 2026-12-10): macOS's own left-button state while the board holds it - before:
relative press not seen, absolute seen; after: both seen and released, 3/3 each; absolute 16384/16384 still the
screen centre. v4.5.1 (core mice) passed the same e2e button tests, v4.6 before D-23 failed them.

**Guarded by:**
- `tests/unit/test_dual_pointer.py::test_the_buttons_live_on_the_relative_mouse_only`
- `tests/e2e/test_host_input.py::test_buttons` (a real Mac page)
- `tests/e2e/test_host_input.py::test_press_hold_release`
- `tests/board/test_pointer_buttons_hw.py::test_a_press_reaches_the_mac_from_either_pointer` (macOS's button state, both pointers)

## D-24 · 2026-12-10 · Terminal tasks from the phone: the board types a command and brings its output back

**Asked:** the owner: "I wanted the user to be able to perform tasks directly from mobile using HID-Fi
Dashboard ... not just positive cases ... what if user doesn't have any AI ... HID-Fi shouldn't be just an
automation solver ... I am more keen on how using terminal in MAC or powershell in windows any sort of
operations can be performed ... The key things are the commands!" - and "Go ahead!" to the design below.

**Decision:** `term_run` opens a terminal on the computer, types one command inside a wrapper, and the command's
output and exit code come back down the board's own USB cable - the agent link's serial port (D-20), found by
the board's USB serial number - with nothing installed on the computer. The dashboard's Computer tasks card
holds everyday tasks as one exact command per OS (no AI needed), shows each command before it runs, streams
the output, and says what to do in every failure (link off, OS unknown, busy, failed with code, nothing back,
never ended, stopped). A banner shows every phone that a task is running, with Stop. Security: only lines
between the running task's random-token start and end lines count; nothing that comes back is executed;
arguments are checked against a strict pattern; dangerous tasks ask twice; one task at a time; the agent link
cannot start tasks. Full design: docs/TERMINAL_TASKS.md.

**Measured** (4C39EC, macOS 15.8.1, 2026-12-10): three output lines and exit code 1 back on the board in 9.3 s.

**Guarded by:**
- `tests/ui/bdd/features/computer_tasks.feature: Disk space on a Mac: the command is shown first, the output and the result come back`
- `tests/ui/bdd/features/computer_tasks.feature: A name that could become a second command is refused on the phone`
- `tests/ui/bdd/features/computer_tasks.feature: Nothing comes back at all`
- `tests/ui/bdd/features/computer_tasks.feature: Every phone sees a task running, and any of them can stop it`

## D-25 · 2026-12-10 · An AI using the board is shown on every phone, and any phone can pause it

**Asked:** the owner: "I hope whichever AI uses, the HID-Fi dashboard lets the user know that AI is using."

**Decision:** every command the paired computer's AI gets through the agent link (D-20) - except status - tells
every connected page `agent_use` with that computer's name (at most every 3 s); `status` carries
`agent_active` for 8 s after its last command. The dashboard shows "An AI on <computer> is using the board
right now" with **Pause the AI**: `agent_hold` releases every key and button at once and the link then refuses
everything but status (`paused_by_person`) until a phone resumes it. Not saved: a restart resumes. Pausing
needs no PIN beyond the page's own sign-in - stopping input is always allowed, like releasing keys.

**Guarded by:**
- `tests/ui/bdd/features/ai_use.feature: An AI at work shows on the phone, by the computer's name`
- `tests/ui/bdd/features/ai_use.feature: Pausing the AI from the phone, and letting it continue`
- `tests/board/test_agent_link_hw.py::test_a_person_can_pause_the_ai_and_it_shows_who`

## D-26 · 2026-12-10 · Ask in your own words: the person's own AI, called from the phone, never local

**Asked:** the owner: "locally running AI not many can afford it ... at least I can't afford to lose my Mac due
to memory constraints" - and "be a GOD at" Terminal and PowerShell: "the key things are the commands, arguments,
getting the user's requirements right".

**Decision:** no model runs on the board or the computer. The dashboard calls the person's own AI (an Anthropic
key, Settings > AI for your requests; Fast = Claude Haiku 4.5, Thorough = Claude Sonnet 5) directly from the
phone; the key lives in that phone's storage and is never sent to the board. The AI answers with ONE command for
the detected OS and shell plus a plain reason (JSON); the dashboard shows both, and the command runs only as a
terminal task (D-24) after the person confirms. Continue sends the output back so the AI proposes the next step
or says it is finished. A command that deletes, kills, formats, shuts down or elevates asks twice - when the AI
says so, and when HID-Fi's own pattern finds it. Every failure says what to do: no key, no internet on the phone
(the board's own WiFi has none), a refused key, rate limits, an answer that is not a single command, a question
back. Everyday tasks (D-24) need no AI at all.

**Guarded by:**
- `tests/ui/bdd/features/ask_ai.feature: The request is quoted for zsh on a Mac`
- `tests/ui/bdd/features/ask_ai.feature: Claude reads each result and takes the next step by itself, until the job is done`
- `tests/ui/bdd/features/ask_ai.feature: A command that deletes asks twice even when Claude did not say so`

## D-27 · 2026-12-10 · Ask uses Claude on the person's own computer, with their own subscription

**Asked:** the owner, on D-26's API key: "no no. no key and stuff. I'm not rich. the point was to use claude
subscription."

**Decision:** the board types `claude -p --model sonnet --tools=` (Claude Code, signed in with the person's own
Claude plan) into a terminal task (D-24), with a short instruction and the request quoted for that shell (zsh,
bash, PowerShell); Claude answers with one command as JSON and the answer comes back down the USB cable. With
no tools Claude only answers - it runs nothing. The phone shows the command and reason; it runs only when the
person says so; Continue sends what it printed. No key anywhere, no AI on the board, and the phone needs no
internet (the computer does). When Claude Code is missing, not signed in, or at its plan's limit, the phone says
exactly that; the everyday tasks need no AI at all. When a paired HID-Fi Companion is online (an access PIN set), the phone asks it instead
(`{"t":"ask"}` on its ticket-gated socket): it runs the same `claude -p --model sonnet --tools=` itself - no
terminal window, nothing typed - and its ticket gate admits only a board plugged into its own computer, so the
answer is always about the computer the board types into; anything else falls back to typing. Still for later:
Claude's own app driving HID-Fi through the agent kit (Remote Control).

**Revises:** D-26 (an Anthropic API key on the phone); the key setting and model buttons are gone, and
`tests/ui/bdd/features/ask_ai.feature` was rewritten for this flow.

**Measured** (4C39EC, macOS 15.8.1, 2026-12-10): "what is using the most memory right now" - Terminal opened,
`claude -p` typed, Claude's command (`ps -arcx -o pid,rss,comm | head -n 15`) back on the board in 24 s.

**Guarded by:**
- `tests/ui/bdd/features/ask_ai.feature: A request becomes a command, shown first, and runs when asked`
- `tests/ui/bdd/features/ask_ai.feature: Claude Code is not installed on the computer`
- `tests/ui/bdd/features/ask_ai.feature: The request is quoted for PowerShell on Windows`
- `tests/ui/bdd/features/ask_ai.feature: A paired Companion asks Claude itself - nothing is typed`
- `tests/ui/bdd/features/ask_ai.feature: A Companion on another computer is passed over, and the request is typed instead`
- `companion/crates/hidfi-stream/src/ask.rs::claude_runs_with_no_tools_reads_the_prompt_and_its_answer_and_code_come_back`

## D-28 · 2026-12-11 · Claude takes action, terminals stay out of sight, and fast typing never runs a changed command

**Asked:** the owner: "for something that requires intelligence, I want Claude to take action ... via MCP or
companion or whatever"; "the terminals can they be run in the background ... I don't want users to see black
terminals popping up"; "you have to clean up the terminals after you use"; "I want the typing to be faster ...
but that doesn't mean you have to break things up by typing fast ... It needs to be universally compatible."

**Decision:**
- *Claude takes action.* Ask is a loop: Claude answers a command or a board key (volume, brightness, media, a
  shortcut); it runs; the result goes back to Claude until it says it is done (8 steps at most). Each command is
  confirmed unless the person allowed read-only steps; changes always ask, twice.
- *Out of sight.* With the Companion, steps run in a hidden shell (`{"t":"run"}`; Windows CREATE_NO_WINDOW).
  Typed, the task closes its own window when it ends - macOS by its tty (Terminal keeps exited shells), exit
  elsewhere - also after Stop (trap : INT / try-finally) and after Stop while still typing.
- *Fast and never changed.* Tasks type at 2 ms a key (1 ms was 25/25 exact on macOS; a task 17 s -> 7 s). The
  command travels in base64 with its byte count and runs only if it decoded exactly that long; otherwise
  HIDFI-GARBLED, nothing runs, and the board retypes once at the safe pace (and stays slow that session). Any
  text works, since only ASCII is typed. On Windows the command runs in a child PowerShell (-EncodedCommand) so
  its own `exit` cannot end the session, and its exit code is the task's; the port and console speak UTF-8.
- *A full library.* 36 terminal tasks per OS across network, system, storage, apps and services, screen, sound
  and power, updates and clipboard, plus 7 board keys; each verified on macOS, Windows (VM) and Linux.

**Found on the way (each with a test):** lost output under volume (an 8 KB queue now), long lines dropped,
marker-like lines swallowed, windows left open (twice), the board frozen while typing, `echo café` typed
as `echo caf`, `exit` in PowerShell losing the result, .NET's serial port turning accents into "?".

**Guarded by:**
- `tests/unit/test_term_wrapper.py::test_a_command_that_arrived_changed_never_runs`
- `tests/unit/test_term_wrapper.py::test_stop_ends_the_command_and_the_window_still_closes`
- `tests/e2e/test_term_task_e2e.py::test_stop_while_still_typing_never_runs_it_and_closes_the_window`
- `tests/ui/bdd/features/ask_ai.feature: Claude turns the volume up with the board's own keys`
- `tests/ui/bdd/features/ask_ai.feature: A step Claude proposes runs hidden through the Companion - nothing typed, no window`
- `tests/ui/bdd/features/computer_tasks.feature: Typing that arrived changed never runs - the board retypes it slowly`


## D-29 · 2026-12-11 · A network that stops carrying packets is joined again, and if that does not help the board restarts

**What happened.** In the v4.7 release run a board stayed "online" at -47 dBm for
20 minutes while not one packet went in or out: the Mac's ARP for it went
unanswered and every connection it opened timed out. Espressif's closed WiFi driver
had wedged after a run of dropped connections (the same path that sometimes panics,
TESTING.md `wifi_tx_panic`, which v4.6 shares). The driver never reported a
disconnect, so nothing rejoined; the phone could not reach the board until it was
unplugged.

**Decision.** The board checks for itself (`hid_fi/link_check.h`):
- once a minute, while joined, one ping to its router, sent and timed by `esp_ping`
  on its own task - nothing on the input path;
- the check arms only once the router has answered since the join, so a router that
  ignores ping can never cause anything;
- armed, three misses in a row (about 15 s) and the board leaves the network and
  joins it again (`[NET] The network stopped answering ...`, event `wifi_rejoin`);
- if that rejoin does not help - three pings after it unanswered, or the board not
  back on the network a minute later (the second release run: after the rejoin,
  "Could not associate" over and over) - the driver itself is stuck: the board
  restarts (keys and buttons released first), but never while a phone is connected -
  it asks again later.

Status carries `link_armed` and `link_heals`. `link_check` (USB only) has test knobs
that a restart forgets.

On the real radio a deaf link was rejoined within ~11 s and checked again, and a
rejoin that did not help restarted the board, which came back online. Not yet proven: that the
real driver wedge is cleared by the rejoin rather than the restart (it reproduced
once in a full run and not on demand). The "a phone is connected, wait" branch was proven
on hardware the same night: with dashboard sockets open the restart waited, and went
ahead at the next check once they left.

**Guarded by:**
- `tests/unit/test_link_check.py::test_scenario`
- `tests/unit/test_link_check.py::test_every_planted_bug_is_caught`
- `tests/board/test_link_check_hw.py::test_the_router_answers_and_it_never_rejoins`
- `tests/board/test_link_check_hw.py::test_a_network_that_stops_answering_is_joined_again`
- `tests/board/test_link_check_hw.py::test_a_rejoin_that_does_not_help_restarts_the_board`
- `tests/board/test_link_check_hw.py::test_a_rejoin_that_cannot_get_back_on_restarts_the_board`
- `tests/board/test_link_check_hw.py::test_a_phone_connected_holds_the_restart_until_it_leaves`

## D-30 · 2026-12-11 · A board is "Recovery mode" in the Companion only once it said so; a link that did not answer is asked again

**What happened.** The owner, after updating three boards to v4.7: "why are two boards showing recovery mode?"
None was: each answered `no_session` on its agent link, i.e. not in recovery. The Companion's recovery worker
asks each new USB link once what it is; a board plugged in moments before was still starting and did not
answer, and nothing ever asked again. D-22 already dropped a link that answers "not in recovery", but the
window labelled a card "Recovery mode" for any link the worker held, answered or not.

**Decision** (revises D-22's window rule):
- a card reads "Recovery mode" only when the board confirmed it (its summary arrived) - the recovery panel
  already required that;
- a link that did not answer, or could not be opened, is asked again 3 s apart, five times in all; it then
  shows as what it is - dropped if not in recovery, confirmed if it is.

**Guarded by:**
- `companion/crates/hidfi-companion/src/window/tests.rs::a_board_that_never_confirmed_recovery_mode_is_not_labelled_so`
- `companion/crates/hidfi-companion/src/recovery.rs::a_link_that_did_not_answer_at_first_is_asked_again_and_dropped_if_not_in_recovery`
- `companion/crates/hidfi-companion/src/recovery.rs::a_board_in_recovery_that_answers_late_is_confirmed`
- `companion/crates/hidfi-companion/src/window/tests.rs::the_golden_states_are_current` (state `recovery-asking` now reads Online)

## D-31 · 2026-12-12 · Computer tasks: a short card, a sheet that shows what happens and the result, the Companion first, and less to type

**What happened.** The owner, after v4.7: "I saw the UI of the computer tasks in the dashboard. HORRIBLE. No
responsive UI, no proper feedback. User has to scroll to know what is what ... the typing in the terminal is slow.
To know ip addr, a human would have done it faster." Measured: the card was 1,680 px tall on a phone (1,965 on a
small one) - 43 identical chips; a tapped task showed its result about 1,500 px further down, out of sight. To run
the 48-character "My IP address" command a Mac had 601 characters typed (2 ms a key, pressed and released) after
about 3 s of waiting for the terminal.

**Decision.**
- *The card* (945 px on a phone, about a screen): one search box that finds tasks across every group and offers
  "Ask Claude" (primary when nothing matches, secondary otherwise); a tab per kind of task, remembered; rows with
  an icon, the task's name and one line on what it does - text never cut; a dangerous task is marked "Asks twice"
  (word, colour and icon, never colour alone). Nothing runs from the card.
- *The sheet* replaces the browser's confirm(): what it does, how it will run (hidden through the Companion, or
  typed - with how long), the exact command folded away, and Run; a task that deletes, restarts or shuts down
  arms on the first tap ("Tap again to run it") and runs on the second. A name the task needs is asked in the
  sheet.
- *The live panel* moves into the sheet: steps (typing, running, result), a typing progress bar from the length to
  type, elapsed time, the output (a short answer shows large), the result in plain words, Stop, Copy, Run again.
  Closed mid-run, the panel goes back to the card and the result keeps arriving there; it can be cleared.
- *The Companion first*: with a paired HID-Fi Companion online for this board's computer (its ticket gate admits
  only that computer), the task runs there hidden - no window, no typing. A refusal (busy, an older app) or no
  Companion: the board types it.
- *Less to type, typed at the pace asked for*: the wrapper is written short (Mac 601 -> 474 characters, Linux 441 ->
  338, Windows 1165 -> 1011) with the same checks, and a Mac gets 1 ms keys; a unit test holds the budget. Measured on
  the real Mac, the keys still went out at 6.6 ms each - every gap waited for the next loop() pass - so a fast job
  now holds its 1-2 ms gaps in typerTick (at most 12 ms a pass, so phones and the pointer are still served), and
  "typed" is sent when the last key has gone out, not when the text was queued. "My IP address", typed: 7.1 s ->
  5.2-5.4 s (3 runs, the right address each time). The rest is macOS opening Terminal; those waits stay - keys sent
  before the new window exists would land in whatever app is in front.
- *Everyone*: rows and buttons 44 px and more, ARIA tabs with arrow keys, live status for screen readers, a visible
  focus ring, focus back on the row when a sheet closes, contrast 4.5:1 for small text, Escape closes, reduced
  motion respected.

**Guarded by:**
- `tests/ui/bdd/features/computer_tasks.feature: One kind of task at a time, chosen with tabs, and the choice is remembered`
- `tests/ui/bdd/features/computer_tasks.feature: Searching finds tasks in every group, and offers Claude as well`
- `tests/ui/bdd/features/computer_tasks.feature: Emptying the trash asks twice: the first Run only arms it`
- `tests/ui/bdd/features/computer_tasks.feature: With the Companion on the computer, a task runs hidden - nothing typed, the result comes back`
- `tests/ui/bdd/features/computer_tasks.feature: While it runs the sheet shows the steps; a short answer shows large; Copy and Run again`
- `tests/ui/bdd/features/computer_tasks.feature: Every task is a big target with a name a screen reader can say`
- `tests/unit/test_term_wrapper.py::test_the_typed_text_stays_short`

## D-32 · 2026-12-13 · An AI tab: the computer tasks, Ask Claude and a terminal in one place

**What happened.** The owner, after D-31: "as a user I'm not able to remember or keep track of where AI control
lives. It's buried somewhere" (it was a card at the bottom of Keys), and: "since you are closing the actual
terminal in the computer, I want a proper terminal UI in the dashboard that can display the output text the
dashboard receives ... industry standards with terminal view, similar to the screen sharing view". On a 320 px
phone the tasks card's seven tabs took four rows (about 290 px) and one task was on screen.

**Decision.**
- *A ninth tab, AI* (sparkle icon), after Keys: the Computer tasks card moves there from Keys unchanged, with Ask
  Claude in it, and a Terminal card under it. Keys keeps shortcuts, passwords and apps. On a phone the nine tabs
  keep their labels; the Gamepad's beta mark moves from the label onto the icon so no label is cut.
- *The terminal* keeps every command run on the computer - a task, Claude's step, or one typed at its prompt - as
  `$ command`, what it printed (colour codes drawn in the theme's colours, other escape codes dropped), and how it
  ended (Done / Failed (code N) / No result, with the time). It says before anything runs how commands go: "Runs
  hidden through HID-Fi Companion - at once" or "Typed by the board - about 5 s each". Prompt with history
  (up/down, 50 kept), Enter runs at once; a command that can delete, restart or shut down runs on the second Run;
  Stop (and Ctrl+C on an empty prompt) while a typed command runs; follow with "Jump to latest"; copy all, clear,
  wrap, text size (wider screens), full screen with Escape. It is fed by what the board already sends (D-24: at
  most 400 lines / 16 KB a command) - no firmware change - and it is one command at a time, not a live shell:
  programs that wait for typing are said not to suit it. A live shell through the Companion is a separate decision.
- *Phones*: the task tabs are one row that scrolls sideways, with a fade at the edge; the chosen tab is kept in
  sight. Measured: the card is 151 px shorter at 320 px and two tasks show above the fold.
- *Typing speed* (owner: "make typing commands instant"): with the Companion it already is - nothing is typed. The
  board is a USB keyboard: about 1 ms a key at best, so the 474 typed characters are about 1 s; most of the 5 s is
  macOS opening Terminal, which stays (keys before the window exists land in another app). Reusing an open terminal
  is the next measured step, not part of this entry.

**Guarded by:**
- `tests/ui/bdd/features/terminal.feature: A command typed at the prompt runs at once; its output and how it ended show in the terminal`
- `tests/ui/bdd/features/terminal.feature: A command that fails shows its code, and the next one can run`
- `tests/ui/bdd/features/terminal.feature: A command that can delete or shut down runs only on the second Run`
- `tests/ui/bdd/features/terminal.feature: A task run from the tasks card is kept in the terminal too`
- `tests/ui/bdd/features/terminal.feature: Colours a program prints are drawn, never shown as escape codes`
- `tests/ui/bdd/features/terminal.feature: The terminal's own controls: wrapping, copy, clear, full screen and back`
- `tests/ui/bdd/features/terminal.feature: On a wide screen the terminal's text can be made bigger and smaller`
- `tests/ui/bdd/features/terminal.feature: Reading back while output arrives: it does not jump away, and Jump to latest comes back`
- `tests/ui/bdd/features/terminal.feature: Stop while a typed command runs asks the board to stop it`
- `tests/ui/bdd/features/terminal.feature: The prompt remembers commands: up and down bring them back`
- `tests/ui/bdd/features/terminal.feature: One command at a time: a second waits, and Ctrl+C on an empty prompt stops the first`
- `tests/ui/bdd/features/terminal.feature: Bold, bright and reset colours are drawn; a line-clearing code is dropped`
- `tests/ui/bdd/features/terminal.feature: A command the board cannot start says why in the terminal, not only in the card`
- `tests/ui/bdd/features/terminal.feature: While another phone runs a task, a command here is not started, and the terminal says why`
- `tests/ui/bdd/features/terminal.feature: The board finished while this page was away: the terminal says the result was lost, and the next command runs`
- `tests/ui/bdd/features/computer_tasks.feature: With the Companion on the computer, a task runs hidden - nothing typed, the result comes back`
- `tests/ui/responsive/test_layout_matrix.py::test_every_state_on_every_screen` (states "terminal output", "overlay terminal")

## D-33 · 2026-12-13 · A computer's network is named by its subnet and its router; a board is found where it went, and its COM port is said for what it is

**What happened.** The owner at the hometown, where only ARVISANTU and its extenders exist: the Companion said
"This computer is on ACT102704289533, the board is on ARVISANTU_EXT: two networks" and, asked to bring the
board, "Moving the board to ACT102704289533" - ACT is the Bangalore router. The same window showed DA1A2C
"Not plugged in · 192.168.0.102" while its COM cable was in the Mac and the board was online at 192.168.1.101
(it had moved to the extender's subnet). Owner: "these are what users see first ... take ownership".

Measured: the Mac 192.168.0.248, gateway 192.168.0.1; ACT is 192.168.0.x too. The board named the computer's
network as the saved one whose subnet holds the computer's address (D-14) - a subnet repeats from home to home.
macOS hides the WiFi name from apps (`SSID : <redacted>`), so the Companion cannot read it either. The board did
not move (51 min up, still on ARVISANTU_EXT). DA1A2C: this Mac's USB had its CH343 (COM) and not its native
port; the Companion looked for a paired board only at its last address, and trusted whatever answered there.

**Decision.**
- *Named by subnet and router.* The Companion sends its router with each heartbeat and "bring" (`rt`: FNV-1a of
  its default gateway's MAC - the board's own netGwId, D-16; the MAC never leaves the computer). The board names
  the computer's network, and moves there, only when a saved network has that subnet AND that router
  (net_logic.h netForComputer). A computer right on the board's network is on it. Anything else - no router sent
  (an older Companion), a router never learned, a router the board has never seen - is unknown: "this computer is
  on a network the board does not know", never a guessed name and never a place to move to.
- *Found where it went.* A paired board not on this USB is asked at its last address, and the answer counts only
  if the board there has its MAC; when nothing answers, its saved networks' subnets (from its heartbeats) are
  swept and the new address is remembered.
- *Its COM port said for what it is.* COM chips (CH343) on this USB beyond the boards whose own port is here: a
  banner "A board is plugged in by its COM port only - that port powers the board and updates it ... plug in the
  board's other USB-C port (marked USB)".
- A test plan for where boards and computers are, with every case automated: docs/TEST_PLAN_PRESENCE.md.

**Guarded by:**
- `tests/unit/test_net_logic.py::test_a_computer_at_home_is_never_named_after_the_other_homes_network`
- `tests/unit/test_net_logic.py::test_a_computer_right_on_the_boards_network_is_on_it`
- `tests/unit/test_net_logic.py::test_a_router_and_its_extender_share_the_router`
- `tests/unit/test_where_the_computer_is.py::test_at_home_the_computer_is_never_named_after_the_other_homes_network`
- `tests/unit/test_where_the_computer_is.py::test_the_firmware_records_each_networks_mask_and_answers_bring_signed` (no subnet-only lookup left)
- `companion/crates/hidfi-agent/src/router.rs::two_homes_on_one_subnet_have_two_ids`
- `companion/crates/hidfi-agent/src/router.rs::unknown_is_zero_never_a_guess`
- `companion/crates/hidfi-agent/src/router.rs::the_gateway_in_each_os_format`
- `companion/crates/hidfi-companion/src/service.rs::only_the_board_asked_about_answers_for_its_usb`
- `companion/crates/hidfi-companion/src/window/tests.rs::the_golden_states_are_current` (states com-port-only, two-networks-unknown)

## D-34 · 2026-12-15 · A new Companion looks for its USB board on the subnets next door

**What happened.** Proving D-33 at the hometown (2026-12-13), a Companion that had never seen the board said
"Not on this computer's WiFi" for a board on its own USB, while the Mac reached the board at once: the Mac on
the main router (192.168.0.x), the board on the extender's own subnet (192.168.1.x). mDNS and the ARP nudge
stop at a router, and a new Companion has no saved subnets until the first heartbeat - which needs the board
found first.

**Decision.** For a board on this computer's USB that no address, mDNS, ARP or saved subnet found, the
Companion also sweeps the private /24s next to each private /24 it is on (a.b.c-1, a.b.c+1; never a public or
wider network, never its own) - where a router's extender with a subnet of its own usually sits. Port 80 for
300 ms, at most once per 30 s, and every answer counts only if it is that board (its MAC). A place to look,
never a claim. Rejected for now: the board's address in a USB descriptor or a vendor HID report (changes how
the board looks to every computer - macOS asks "Allow accessory", and it is the owner's security call, F8);
asking the person to type an address (kept as a fallback idea if a network is further away than next door).

**Guarded by:**
- `companion/crates/hidfi-agent/src/neighbours.rs::the_subnets_next_to_this_computers_own`
- `companion/crates/hidfi-agent/src/locate.rs::a_new_companion_finds_a_board_on_the_subnet_next_door`
- `companion/crates/hidfi-agent/src/locate.rs::nothing_next_door_is_looked_in_when_the_board_answered`

## D-35 · 2026-12-16 · The board sends Wake-on-LAN to a paired computer it has seen on its network

**Asked:** the owner: can HID-Fi turn a laptop on? Researched (docs/RESEARCH_POWER_VOICE_ANY_AI.md): a USB keyboard
wakes a computer from sleep (Wake PC, today) but cannot switch on most laptops from shut down; Wake-on-LAN (and Wake
on WLAN for WiFi) wakes a sleeping computer whose network card allows it, cabled desktops often from off too. The
owner: "build it, but most of my machines are WiFi connected".

**Decision:** when a paired computer's Companion beats right on the board's home network (never its access point),
the board reads that computer's MAC from its own ARP table and keeps it (NVS key `w<slot>` in `compan`, written only
when it changes; older firmware ignores it). `wol` sends the standard 102-byte magic packet as a UDP broadcast on the
board's network, ports 9 and 7, three times. The Session tab offers "Wake <computer> over WiFi" for each computer the
board knows, and says plainly that it wakes a computer that is asleep - not one that is shut down. Nothing on the
Companion changes.

**Guarded by:**
- `tests/unit/test_net_logic.py::test_the_wake_on_lan_packet_is_the_standard_magic_packet`
- `tests/unit/test_where_the_computer_is.py::test_wake_on_lan_goes_to_a_computer_learned_right_on_the_network`
- `tests/ui/bdd/features/computer_tasks.feature: A paired computer the board has seen on its network can be woken over WiFi`
- `tests/ui/bdd/features/computer_tasks.feature: With no computer learned yet, the Power tab explains Wake over WiFi instead of offering it`

## D-36 · 2026-12-17 · Voice: the phone records on the Companion's secure page; the computer turns it into text

*The speech engine is another one since v7: D-90.*

**Asked:** the owner: "the dashboard to record voice and ... decode the wav to text", on the ESP32 only if it costs
no performance, else in the Companion; then "why use AI for voice transcription ... lightweight libraries ... build
ourselves in Rust and have the companion have that feature inbuilt ... fast". The certificate warning once per phone:
"acceptable".

**Measured:** the board's dashboard is plain HTTP - no `getUserMedia` (a browser lends the microphone only to secure
pages). On the ESP32, Espressif's MultiNet recognises at most 200 fixed commands and takes ~97% of internal RAM - it
would cost performance (and a new partition). On this M3 Pro, whisper.cpp (MIT, via whisper-rs, Metal): tiny.en
~80 ms, base.en ~130 ms, small.en ~330 ms per spoken command, all 14 test commands right, silence -> nothing;
Antigravity (an AI) 15 s.

**Decision:**
- *Recognition in the Companion*, crate `hidfi-stt`: whisper.cpp base.en (148 MB), fetched once into the app's folder
  and checked against its published SHA-256 before it is ever loaded; loaded on first use; Whisper's silence words
  dropped. Nothing leaves the computer.
- *The secure page on the screen port*: a connection that begins with a TLS handshake gets HTTPS (the computer's own
  certificate, made once and kept - accepted once per phone); everything else is the WebSocket as before. `GET /voice`
  (hold to talk, 16 kHz WAV), `POST /voice/session` (a board-signed screen ticket, checked by the same gate, buys a
  15-minute session), `POST /voice/stt` (2 MB cap) -> text. Private-network peers only, as the screen.
- *The dashboard*: a mic in "Find a task, or ask"; the window opens on the tap (a later popup is blocked) and is then
  pointed at the Companion with a ticket; the text comes back by postMessage, accepted only from that Companion's
  origin, and lands in the search - nothing runs by itself (a task still opens its sheet; a dangerous one asks twice).
- *Search understands sentences*: filler words left out; when no task has every word, the tasks with at least half.
- *The page is part of HID-Fi, and the dashboard stays home* (owner: "the secure page UI match with HID-Fi ... all
  possible buttons for navigation ... proper feedback ... easy ... to switch back and forth because the dashboard is
  what the user would be wishing to see, and just for voice commands they would not like to see just a microphone
  icon"): the dashboard's tokens and brand mark; a Dashboard button and Escape back (to the tab that opened it, else
  the dashboard's address, passed by the dashboard); steps Ready / Listening / Understanding / Sent, a level meter and
  a timer; hold to talk, or tap to start and tap to stop (30 s at most); "You said" with Use it / Say again; Recent
  (last five); "Go back to the dashboard by itself", on by default - the dashboard closes the tab it opened, because
  Safari will not let a tab close itself. Every failure says what to do. When the browser blocks the new tab, the
  dashboard offers one tap to open it. The Companion's window says whether voice is ready, getting ready (the model
  downloading once) or why not.

- *Safari's microphone prompt* (revised 2026-12-17, tested on the owner's iPhone 18.7 through iPhone Mirroring): Safari
  asks on every new voice page while the site's Website Settings say Microphone: Ask; set to Allow, a new page does
  not ask (measured). Keeping one voice page open did not work: iPhone Safari neither switches tabs by name nor lets
  a tab close itself (measured), so the dashboard closes the voice tab (when the words come back, or on the page's
  Dashboard button). The page shows the iOS 18 path to the setting (page icon, then ..., Website Settings for the
  computer's address, Microphone: Allow) while Safari would ask, never once it is allowed. Messages go only to the
  dashboard's own origin.
- *Only a Companion that has voice is offered it* (the owner's iPhone, 2026-12-17: the mic opened Safari's
  "can't establish a secure connection" - the Mac ran Companion 4.8.0, from before voice, which has no HTTPS). The
  heartbeat says `voice: true` when the voice page serves; the board keeps it in memory and `companion_list` reports
  it; a Companion that does not say so gets "update HID-Fi Companion on <computer>: Check for updates", never a page.

**Guarded by:**
- `companion/crates/hidfi-core/src/proto.rs::a_heartbeat_says_voice_only_when_the_voice_page_serves`
- `tests/ui/bdd/features/computer_tasks.feature: A Companion from before voice: the mic says to update it, and never opens a page that cannot connect`
- `tests/ui/companion/test_voice_page.py::test_opened_from_the_dashboard_the_words_go_back_and_the_voice_tab_closes`
- `tests/ui/companion/test_voice_cases.py::test_M6_iphone_is_told_where_safari_stops_asking_only_while_it_would_ask`
- `tests/ui/bdd/features/computer_tasks.feature: The voice page's Dashboard button: the dashboard closes the voice tab it opened`
- `tests/ui/companion/test_voice_page.py::test_tap_to_start_and_tap_to_stop_works_as_well_as_holding`
- `tests/ui/companion/test_voice_page.py::test_the_dashboard_button_goes_back_even_without_an_opener`
- `tests/ui/companion/test_voice_page.py::test_recognition_is_fast_enough_to_feel_instant` (--perf)
- `tests/ui/bdd/features/computer_tasks.feature: Back from voice by itself: the dashboard closes the voice tab and shows what was said`
- `tests/ui/companion/features/window.feature: The computer's card says whether voice is ready or why not`
- `companion/crates/hidfi-stream/src/voice.rs::audio_reaches_the_engine_only_with_a_session_bought_by_a_board_ticket`
- `companion/crates/hidfi-stream/src/voice.rs::a_request_is_read_strictly`
- `companion/crates/hidfi-companion/src/voice.rs::the_identity_is_made_once_and_kept`
- `companion/crates/hidfi-stt/src/lib.rs::it_answers_to_every_kind_of_sound_and_never_falls`
- `tests/ui/companion/test_voice_page.py::test_a_spoken_command_comes_back_as_its_words`
- `tests/ui/companion/test_voice_page.py::test_silence_comes_back_as_nothing`
- `tests/ui/companion/test_voice_page.py::test_a_bad_ticket_never_reaches_the_engine`
- `tests/ui/bdd/features/computer_tasks.feature: The mic opens the Companion's voice page with a board ticket, and what was said becomes the search`
- `tests/ui/bdd/features/computer_tasks.feature: Text from any other page is never taken for voice`
- `tests/ui/bdd/features/computer_tasks.feature: Search understands a whole sentence, as people say it`

## D-37 · 2026-12-17 · Ask uses the AI the person already has: Claude Code or Antigravity, answer-only

**Asked:** the owner: "not just using Claude, it can be any AI. I have Gemini in my account ... whatever AI subscription
the user has, they must be able to use that". Gemini CLI turned out retired for personal accounts (2026-06-18); its
successor is Google's Antigravity CLI, `agy` (docs/RESEARCH_POWER_VOICE_ANY_AI.md).

**Measured (2026-12-17):** `agy -p ... --output-format json` answers headless (3.5 s model time). Asked to create a file
with `--mode plan --sandbox`, its shell was **denied** (`denied_actions: Bash`) and nothing was written - it proposes,
never acts, as Claude does with `--tools=`.

**Decision:** the Companion looks for Claude Code first, then Antigravity, where their installers put them (or the one
the dashboard names); Claude runs with no tools, Antigravity in plan mode in its sandbox, never with
`--dangerously-skip-permissions`. The answer says which AI gave it, and the dashboard uses its name ("Antigravity did
not answer in time"). With neither installed, the dashboard says so and names both ("No AI on this computer yet...").
What an AI proposes still runs only on the person's tap, as D-26..D-28.

**Guarded by:**
- `companion/crates/hidfi-stream/src/ask.rs::every_ai_answers_only_and_never_acts`
- `companion/crates/hidfi-stream/src/ask.rs::antigravity_is_found_where_it_installs_and_runs_answer_only`
- `tests/ui/bdd/features/ask_ai.feature: Claude Code is not installed on the computer`

## D-38 · 2026-12-17 · A dashboard on the computer itself starts its sound muted - and can still unmute

**Asked:** the owner: "when the dashboard of the same mac is open and screen tab, any sound from mac repeats itself,
until I mute the screen view in the dashboard. Is that something expected?" - and on a first fix that sent no sound
there: "If needed user should be able to unmute and hear the sound. Don't just block the sound transmission entirely."

**Measured:** the Companion captures everything the computer plays; a browser on that same computer plays the shared
sound through its speakers, which is captured again - an echo with no end. Muting was the only way out.

**Decision:** the sound is always sent. The Companion tells a viewer whose connection comes from the address it
reached (or loopback) that it is on this computer (`"here": true` with the sound state). That dashboard starts the
sound muted and says why once ("Sound starts muted: this dashboard is on the computer itself, so its sound would
echo. Tap the speaker to hear it anyway."); the speaker's label and hover say it too. One tap on the speaker plays
it, and it stays on for that page. Not saved as the person's mute choice. A phone or another computer: as before.

**Guarded by:**
- `companion/crates/hidfi-stream/src/server.rs::a_dashboard_on_this_computer_is_told_so_and_still_gets_the_sound`
- `tests/ui/bdd/features/screen.feature: On the computer it shows, the sound starts muted to avoid an echo, and a tap still plays it`
- `tests/ui/bdd/features/screen.feature: From a phone, the sound plays as always`

## D-39 · 2026-12-18 · A board has a name people recognise, kept on the board

**Asked:** the owner: "people cant remember MAC much, so if its possible to edit the name ... so that they can know
by name of the PC its connected to or something like that, then it can be handy and more user friendly."

**Measured:** every place showed "HID-Fi 4C39EC" (the end of the MAC) - the dashboard, the Companion's cards and tray,
and (next) phones. A name kept only in one app would differ between them.

**Decision:** the name lives on the board (`hid_cfg` `bname`) and is in its status as `"name"` (`""` until named), so
every dashboard, computer and phone shows the same one. Up to 32 bytes of UTF-8, one line, trimmed; `""` clears it; a
factory reset clears it. The WiFi network name and the `.local` address do not change - a name is for people, the
address is for finding it. Set from the dashboard's Settings ("This board", PIN-gated like every setting) or from a
paired computer through its own signed channel (op `name`, proved over the name as hex so a `|` cannot change what is
signed) - the same trust as moving the board to the computer's network (D-14). The Companion offers "Use this
computer's name" in one tap. A name the board would refuse is caught before it is sent, and a board on firmware from
before names says to update it (it answers the op "Unknown op", measured on v4.8.1). Anywhere a name is not known yet,
"HID-Fi 4C39EC" as before. Markup in a name is shown as text.

**Guarded by:**
- `companion/crates/hidfi-agent/tests/model.rs::a_paired_computer_names_the_board_and_any_character_is_proved_exactly`
- `companion/crates/hidfi-agent/tests/model.rs::an_unpaired_computer_cannot_name_the_board`
- `companion/crates/hidfi-agent/tests/model.rs::a_board_on_firmware_from_before_names_says_to_update_it`
- `companion/crates/hidfi-core/src/pairing.rs::a_name_is_proved_as_hex_so_a_pipe_cannot_change_what_is_signed`
- `companion/crates/hidfi-companion/src/menu.rs::the_tray_calls_a_named_board_by_its_name`
- `tests/ui/companion/features/window.feature: Naming a board sends the name to the board, and a name it would refuse is caught first`
- `tests/ui/bdd/features/settings.feature: Naming the board shows the name in Settings, the sidebar and the browser tab, and it is kept`
- `tests/ui/bdd/features/settings.feature: A name with page markup is shown as text everywhere`
- `tests/board/test_board_name_hw.py::test_firmware_from_before_names_refuses_the_op_as_the_companion_expects` (passed on
  both test boards at v4.8.1, 2026-12-18)
- `tests/board/test_board_name_hw.py::test_a_name_set_over_usb_shows_in_status_is_cleaned_and_the_old_one_comes_back`
  (passed on 4C39EC flashed to v4.9 over its COM cable, 2026-12-19)
- `tests/board/test_board_name_hw.py::test_this_computers_companion_names_the_board_through_its_signed_channel`
  (the Companion's own code with this computer's real pairing - passed on 4C39EC, 2026-12-19)

## D-40 · 2026-12-18 · HID-Fi Pocket: a phone learns the boards from one code, and carries no secret

**Asked:** the owner: "an easy way to be able to open dashboard and remember the boards in my mobile ... companion to
display a QR ... shortcut should be created ... Its like companion but on a mobile!" and "Can we have AI controls too
if configured and available?"

**Measured (the owner's iPhone SE, iOS 18.7):** a Shortcut signed on the Mac imports over plain HTTP from the LAN
(Download, Downloads, Add Shortcut); `shortcuts://import-shortcut` with a LAN address fails. A board that does not
answer makes "Get contents of URL" wait 40-75 s and then stop the whole Shortcut. Inputs that are text fields take a
text token (wired straight in, URL Encode stayed empty). A second setup arrives as "HID-Fi 2".

**Decision:** "Add to your phone" in the Companion shows a code for 10 minutes: a random 128-bit address on this
computer, served on plain HTTP only while shown. The page fits the phone it opens on. iPhone: the HID-Fi Shortcut
(signed here; elsewhere than a Mac it says signing needs a Mac) - a menu built at setup, so no board is asked until
picked: Open, How is it? (that board's public status), and Ask <AI> when this computer has one, which only puts the
words in the dashboard's AI tab (D-36) - nothing runs until Run, after the PIN. A Home Screen icon per board (Web Clip
profile). Android and others: each board's dashboard to add to the Home screen; the Android app is next. Nothing
secret goes to the phone: no PIN, WiFi password or pairing key. The window draws the code from path data with DOM
calls - never parsed markup.

**Guarded by:**
- `companion/crates/hidfi-companion/src/pocket.rs::only_the_right_code_in_time_gets_anything`
- `companion/crates/hidfi-companion/src/pocket.rs::every_menu_item_has_its_case_and_every_wired_input_names_an_action_before_it`
- `companion/crates/hidfi-companion/src/pocket.rs::the_menu_offers_ai_only_when_this_computer_has_one`
- `companion/crates/hidfi-companion/src/pocket.rs::the_page_fits_the_phone_and_says_what_is_missing`
- `companion/crates/hidfi-companion/src/service.rs::the_phone_setup_is_prepared_served_and_says_why_when_it_cannot_be`
- `companion/crates/hidfi-companion/src/panel.rs::the_page_builds_text_never_markup_from_data`
- `tests/ui/companion/features/window.feature: A ready code shows the code, how long it works, and what the phone gets - and can be closed`
- `tests/ui/companion/features/window.feature: A code that ran out says so and makes a new one in one click`
- `tests/android/test_pocket_android.py::test_the_companions_link_adds_the_boards_after_saying_what_it_adds` (with the
  rest of that file: Android 8, 10, 13, 16 - refusals, reachability by name or address, fit, approved looks)
- `tests/android/test_pocket_android.py::test_from_the_companions_setup_page_in_chrome_to_the_boards_in_the_app`

**Revised 2026-12-19 (on the owner's iPhone and in emulators):** the Shortcut wears a keyboard icon (glyph 59446);
one board's menu says "Ask Claude"; a Mac not signed in to iCloud (Apple signs shared Shortcuts through it) says so
and the phone gets the icons; Android's widget shows each board as a row with a coloured dot, name and state, and the
app has an adaptive icon; the APK is signed with HID-Fi's own key (`tools/release_keys.json` "android_signing").

---

## D-41 · 2026-12-23 · A task the computer remembers runs without any AI - when the words can only mean it

**The owner:** habits "in one call", changeable, remembered; fewer Allow taps without less security; results on the
computer; no wrong assumptions.

**Decided:**
- The person keeps a task after seeing its name, its blanks and every command. From then on it runs without any AI. Its
  ordinary changes are covered by that yes; a dangerous step (deleting, sending...) is asked about at every run.
- Words start it only when every telling word is explained by the task's own words, or they fill its one blank in a way
  it was asked for before; and only one task fits. "Don't play NBX", "play NBX music": never. In any doubt the AI decides,
  with the list of remembered tasks and one tool (`recall`) that runs one.
- Said or typed on the dashboard, a sure match runs at once, names the task it took, and offers "Not that - ask Claude".
- Words that arrive in a link (`#voice=`: the voice page, the phone's Shortcut) are only laid out ready to run: any web
  page can hold a link.
- When the AI chose the task, one that changes things needs the task's yes first, with the values shown: a web page it
  read could have talked it into them.

**Guarded by:**
- `companion/crates/hidfi-stream/src/recipe.rs::a_request_that_can_only_mean_it_is_known_with_its_blank`
- `companion/crates/hidfi-stream/src/recipe.rs::anything_it_does_not_know_is_left_to_the_ai`
- `companion/crates/hidfi-stream/src/recipe.rs::two_that_could_be_meant_are_none`
- `companion/crates/hidfi-stream/src/task.rs::a_request_that_can_only_mean_a_remembered_task_needs_no_ai`
- `companion/crates/hidfi-stream/src/task.rs::the_ai_uses_a_remembered_task_in_one_call_but_not_to_change_things_unasked`
- `tests/ui/bdd/features/talk.feature: Words that come with a link are shown ready to run, never run by themselves`
- `tests/ui/bdd/features/talk.feature: A computer that does not say which task was meant loses no words`

---

## D-42 · 2026-12-23 · PowerShell has its own reader, and what it cannot read is asked about

**The owner:** equally strong in Windows PowerShell; fewer Allow taps without less security.

**Decided:**
- Windows commands are judged from their text like the others (look, show, change, danger, never). PowerShell needs more
  than a list of commands: `$f.Delete()` and `[IO.File]::Delete()` are no commands at all. Methods and .NET members are
  allowed by name; any other is asked about every time. An unknown command is a change.
- The reader knows a part of the language. Here-strings, splatting, member names made at run time, curly quotes, classes
  and the like are not read, so they are asked about.
- It is held against PowerShell's own parser: every command, call and file Windows sees in a text must have been seen.
- A program is only trusted by its name from Windows' own folders; the same now holds for zsh and bash.
- A remembered step ends at the first error on Windows. PowerShell alone goes on and reports success.

**Guarded by:**
- `companion/crates/hidfi-core/src/policy/powershell.rs::every_listed_command_is_judged_as_listed`
- `companion/crates/hidfi-core/src/policy/powershell.rs::hiding_a_dangerous_command_never_makes_it_harmless`
- `companion/crates/hidfi-core/src/policy/powershell.rs::no_text_makes_it_fail`

In the Windows VM, by hand: policy_parser.py and recipe_check.py in companion/tests/windows (README there).

---

## D-43 · 2026-12-23 · Asked something while the computer sleeps, the board wakes it first

**The owner:** "turn on my PC and play...": results on the computer, no false "complete".

**Decided:**
- The computer is asked first. Only when none answers and the board sees its USB suspended (or has no computer on its
  cable, but has learned one on the network) is one woken: over the cable, and with Wake-on-LAN (D-35) where learned.
  A computer that is awake without its app is not "woken".
- It is shown as a step with Stop. What was asked is sent only once the Companion answers, at most 90 s later; stopped
  or failed, it never runs. A failure says what the board saw and what the person can do.
- "Turn on my PC and ..." is split on the dashboard: the board does the first half, the computer gets the rest. Only
  when what follows is "and", "then", a comma or nothing: "turn on my PC's bluetooth" goes to the computer whole.
- Several computers that could be called over the network: the person picks.
- The board does not unlock the computer by itself: that stays the person's own tap, with the PIN.

**Guarded by:**
- `tests/ui/bdd/features/talk.feature: Asked while the computer sleeps - it is woken over the cable, and then does it`
- `tests/ui/bdd/features/talk.feature: Stopped while it wakes - what was asked never runs`
- `tests/ui/bdd/features/talk.feature: Awake, but its app is not running - nothing is woken`
- `tests/ui/bdd/features/talk.feature: Off the cable, a computer the board has learned is called over the network`
- `tests/unit/test_wake_words.py::test_only_a_request_to_turn_the_computer_on_is_split`

---

## D-44 · 2026-12-23 · The AI can have the board press keys and can see the screen, each behind the person's yes

**The owner:** results on the computer; fewer calls and tokens than computer use; no less security.

**Decided:**
- Commands stay the first choice. `press` and `see` are for what no command can do or tell.
- Keys go the way the person's own go: the Companion hands them to an open dashboard, which sends them to the board. The
  Companion gets no way of its own to the keyboard; the agent link (D-20) stays off. With no dashboard open nothing is
  pressed, and never later.
- One pressing goes to one dashboard, once. A phone that comes back and is told the whole conversation cannot press it
  again.
- What a key can set off decides: moving about, Esc and media keys at once; a letter, Space or a browser shortcut with the
  task's yes; typed text, Enter and every other combination each time, shown as they will be typed.
- Paused on the board (D-25), the AI presses nothing.
- `see` sends one small picture of the screen to the AI, after a yes for the task that says so. It is never saved to disk.
  After a look, changes are asked about again: a page on the screen may be meant to steer the AI.
- The AI is told that pressing proves nothing, and has to check.
- A task that needs keys or a look is not remembered yet.

**Guarded by:**
- `companion/crates/hidfi-core/src/policy/keys.rs::what_can_run_a_command_or_send_is_asked_every_time`
- `companion/crates/hidfi-core/src/policy/keys.rs::a_name_the_board_does_not_know_is_not_sent_at_all`
- `companion/crates/hidfi-stream/src/task.rs::a_pressing_goes_to_one_dashboard_once`
- `companion/crates/hidfi-stream/src/task.rs::with_no_dashboard_nothing_is_pressed_and_never_late`
- `companion/crates/hidfi-stream/src/task.rs::typing_is_shown_and_asked_every_time_and_a_no_presses_nothing`
- `companion/crates/hidfi-stream/src/task.rs::the_screen_is_seen_after_one_yes_and_changes_are_asked_again`
- `tests/ui/bdd/features/talk.feature: Keys pressed once stay pressed once when the phone comes back`
- `tests/ui/bdd/features/talk.feature: Paused on the board, the AI presses nothing`
- `tests/ui/bdd/features/talk.feature: The screen is only seen after a yes that says what goes where`

---

## D-45 · 2026-12-23 · Keys are for one app: checked when they are handed out; a remembered task can press them

**Why:** keys go to whatever is in front. A yes to typing into Spotify is no yes to typing into a Terminal that comes to
the front a second later.

**Decided:**
- The card names the app the keys go to. The computer checks it again at the moment a dashboard takes the keys: another app
  in front, and nothing is pressed. Sound and brightness keys mean the same everywhere and are not held to it.
- Where the system does not tell (Wayland), the card names no app and the person's yes stands alone; a remembered task does
  not press there at all.
- A remembered step can be keys for a named app. It waits up to 20 s for that app, needs no AI, and what was dangerous when
  asked stays asked every time, with the blank's value shown. A value is typed on one line: a line's end would be an Enter.
- A remembered task's answer is what its last step found out, not "Done.". Boxes that wait for a click are not used.
- Its own name always means the task as it was learned (this revises D-41: "count lines in a file" once filled the blank
  with "file").

**Not covered:** an app that comes to the front while a long text is being typed.

**Guarded by:**
- `companion/crates/hidfi-stream/src/task.rs::another_app_that_comes_to_the_front_after_the_yes_gets_no_key`
- `companion/crates/hidfi-stream/src/task.rs::the_wrong_app_in_front_is_told_to_the_ai_and_the_person_is_not_asked`
- `companion/crates/hidfi-stream/src/task.rs::a_remembered_task_waits_for_its_app_and_presses_with_no_ai`
- `companion/crates/hidfi-stream/src/task.rs::remembered_typing_is_asked_with_its_value_on_one_line`
- `companion/crates/hidfi-stream/src/task.rs::a_remembered_app_that_does_not_come_to_the_front_stops_it`
- `companion/crates/hidfi-stream/src/front.rs::an_app_is_known_by_its_name_and_not_by_a_piece_of_a_word`
- `companion/crates/hidfi-stream/src/recipe.rs::its_own_words_are_never_taken_for_a_value`
- `tests/ui/bdd/features/talk.feature: A remembered task shows the keys it presses, and in which app`

---

## D-46 · 2026-12-23 · A remembered task can grow, and its whole channel is tested without an AI

**The owner:** "say they wanna add something more that must also be possible"; "automation testing is the key".

**Decided:**
- A task is extended in words: from its page, or by asking for more right after a run. The AI is told its steps, does it
  once the new way, and the person then updates the same task or keeps both. Nothing changes without that tap.
- The channel between phone and computer is tested by `cargo test`, on macOS, Windows and Linux: the real server, the
  real `--hands` process, and a stand-in Claude (examples/fake_ai.rs) that uses them as Claude does.
- An MCP method the hands do not know is answered with the protocol's error.

**Guarded by:**
- `companion/crates/hidfi-stream/tests/talk.rs::a_remembered_task_is_extended_and_the_ai_knows_all_its_steps`
- `companion/crates/hidfi-stream/tests/talk.rs::a_task_is_remembered_kept_changed_run_meant_and_forgotten`
- `companion/crates/hidfi-stream/tests/talk.rs::keys_go_to_the_first_phone_that_takes_them_and_to_no_other`
- `companion/crates/hidfi-stream/tests/talk.rs::every_hand_is_offered_and_an_unknown_method_is_an_error_as_mcp_says`
- `tests/ui/bdd/features/talk.feature: Something is added to a remembered task from its page, and the same task is updated`
- `tests/ui/bdd/features/talk.feature: Added right after a run - and kept beside the old one`

---

## D-47 · 2026-12-23 · A task is rehearsed before it is offered, and the shell rules are held against another parser

**The owner:** "it shall never assume anything and say task is complete while what user expected would be different".

**What happened:** on the real board the owner's own request was remembered, and then opened a stream from September instead
of yesterday's. The test had passed: something played. Planting bugs in the rules, and comparing them with shfmt's parser,
found deletes that would have run after one yes (`function f { rm x; }; f`) or with none (`$(case a in a) rm x;; esac)`).

**Decided:**
- Before a task is offered for keeping, HID-Fi runs its steps that only look, as it will without the AI, and the AI has to
  confirm that they find the very same thing, or correct the task. What never comes out the same is not offered.
- A slip in what the AI wrote goes back to the AI, not to the person.
- What a remembered task opens is compared with what the first run opened (tests/board/test_ai_tab_hw.py).
- The zsh/bash reader is compared with shfmt's on every CI run, with other scrambled commands each time.
- An unknown program given the name of a dangerous one is asked about each time (`setsid rm x`).

**Guarded by:**
- `companion/crates/hidfi-stream/tests/talk.rs::a_task_is_rehearsed_without_the_ai_before_the_person_sees_it`
- `companion/crates/hidfi-stream/tests/talk.rs::a_rehearsal_that_finds_something_else_is_corrected_first`
- `companion/crates/hidfi-stream/tests/talk.rs::what_never_comes_out_the_same_is_not_offered`
- `companion/crates/hidfi-stream/tests/talk.rs::a_rehearsal_only_looks_and_says_when_a_check_fails`
- `companion/crates/hidfi-stream/tests/talk.rs::a_slip_in_what_the_ai_wrote_goes_back_to_the_ai_not_to_the_person`
- `companion/crates/hidfi-core/src/policy.rs::every_listed_command_is_judged_as_listed`
- `companion/crates/hidfi-core/src/policy.rs::hiding_a_dangerous_command_never_makes_it_harmless`
- `tests/board/test_ai_tab_hw.py::test_the_owners_own_request_plays_on_the_screen_then_again_with_no_ai`
- `tests/board/test_ai_tab_hw.py::test_real_keys_change_the_real_volume_once_with_two_phones_open`

---

## D-48 · 2026-12-23 · Other AI apps get the same hands, through a door the person opens

**The owner:** "Our MCP must be universally compatible and not lack anything."

**Decided:**
- `hidfi-companion --mcp` is an MCP server any AI app can start: `run`, `recall`, `press`, `see`, judged and asked about
  exactly as for HID-Fi's own Claude. `ask` is left out: an AI app has its own way of asking.
- It reaches the running app through a door that is shut until "Other AI apps" is switched on in the Companion. Open, it
  listens on this computer only, with a new token each time, in a file only this user can read.
- A dashboard that is being looked at is asked first; without one the AI app itself, if it can ask (MCP elicitation);
  with neither, nothing is changed. Nobody deciding is not told as the person's no.
- It is shown on the dashboard under its own name. It waits while the person has something of their own going. The
  person's Stop keeps it away for five minutes. When it goes, or the door is shut, its command ends.
- The window says what the switch means, and copies the setup for Cursor or Claude Desktop, and the command for Claude Code.

**Not kept out:** a program of this same user could read the token - it could also run commands by itself. It still gets
no key pressed and nothing changed without the person's yes.

**Guarded by:**
- `companion/crates/hidfi-stream/tests/talk.rs::another_ai_app_gets_nothing_until_the_door_is_open_and_nothing_after_it_is_shut`
- `companion/crates/hidfi-stream/tests/talk.rs::with_no_dashboard_the_person_is_asked_in_the_ai_app_itself`
- `companion/crates/hidfi-stream/tests/talk.rs::with_nobody_to_ask_it_may_still_look_but_change_nothing`
- `companion/crates/hidfi-stream/tests/talk.rs::the_persons_stop_ends_its_command_and_keeps_it_away`
- `companion/crates/hidfi-stream/tests/talk.rs::it_never_ends_what_the_person_is_doing`
- `companion/crates/hidfi-stream/tests/talk.rs::its_command_ends_when_it_goes_or_the_door_shuts`
- `companion/crates/hidfi-stream/tests/talk.rs::a_program_without_the_token_gets_nothing_and_the_file_is_for_this_user_only`
- `companion/crates/hidfi-companion/src/window/tests.rs::the_switch_for_other_ai_apps_says_what_it_means_and_how_to_connect_one`
- `tests/ui/companion/features/window.feature: Other AI apps are let in by a switch, and the texts to connect one are a click away`
- `tests/ui/bdd/features/talk.feature: Another AI app is shown by its own name, asked about like Claude, and its end is said`

---

## D-49 · 2026-12-23 · The app ends without a crash, and no command text can bring it down

**What happened:** macOS said "HID-Fi Companion quit unexpectedly" after an ordinary quit (v4.9, and before it since voice is
built in): the voice engine's own clean-up at exit aborts the program while a speech model is loaded, and it always is. And
a command like `env env env ...` or `find . -exec find . -exec ...` overflowed the stack of the app, or kept it busy for ever.

**Decided:**
- On macOS, once a model is loaded, the program ends itself at exit before that clean-up. The exit code is then 0.
- Both readers of the permission rules stop at a depth nobody writes, and ask.
- Memory on a Mac is asked as Activity Monitor counts it, in the ready-made task and for Claude.

**Guarded by:**
- `companion/crates/hidfi-stt/tests/quit.rs::ending_with_the_model_loaded_is_not_a_crash`
- `companion/crates/hidfi-core/src/policy.rs::a_thousand_of_anything_in_a_row_is_judged_and_never_a_crash`
- `tests/static/test_project_rules.py::test_memory_on_a_mac_is_asked_as_activity_monitor_counts_it`

## D-50 · 2026-12-24 · A program started by another program is judged as itself

"Deleting is always asked again" has to hold through whatever starts the delete. Of 60 programs that start others, nearly all hid
`sh -c 'rm x'` behind the one yes for the task, and `GIT_EXTERNAL_DIFF='rm x' git diff` needed no yes at all. Found while looking at a
needless question for `arch` on the owner's iPhone; never released.

- **A shell's command among a program's words** is judged as if it stood alone, whatever the program is.
- **Variables that name a program** (`PAGER`, `GIT_…`, `BASH_ENV`, `…_OPTIONS`) are asked about every time; `PAGER=cat` is not.
- **`open` is judged by what it opens**: a page or a document is shown; a script, an installer or a terminal with something to do
  is asked about every time; an app from outside /Applications, or something only known when it runs, needs the yes for the task.
- **A program in a line** (`python3 -c`, `perl -e`, `node -e`) that deletes, starts or sends something is asked about every time. This goes by
  words, so it can be fooled by somebody who tries; it is there for the ordinary case. A script file still needs the yes for the task only.
- **`git -c`** only with settings about how things look.
- **Whatever the program, a word like `delete`, `remove`, `rm`, `prune`** among its arguments is asked about every time.
- On the other side, `arch`, `machine`, `crontab -l`, `xcode-select -p` and a few more only look and are no longer asked about.

**Guarded by:**
- `companion/crates/hidfi-core/src/policy.rs::a_delete_handed_to_another_program_is_asked_about`
- `companion/crates/hidfi-core/src/policy.rs::every_listed_command_is_judged_as_listed`

(The listed commands stand in tests/vectors/ask_policy_sh.json and ask_policy_ps.json.)

## D-51 · 2026-12-24 · A phone is never locked out for the app's own restart

After an app was replaced, a phone that went on trying was refused for ten minutes, though everything ran. The board hands out tickets for the
app it last heard from; the new one took 30 s to announce itself; five such tickets counted as five guesses by a stranger.

- **A ticket really signed by a paired board but too old is refused and not counted.** The signature is checked before the age, so a forged
  ticket is a forged ticket at any age: five of those still shut the address out for ten minutes.
- **A restarted app goes straight to its boards**: when every board on this computer's USB answers at the address it had last time (its MAC
  decides), the network is not searched, and older addresses of a board that has answered are not waited for. Anything missing, and it is
  searched as before. Measured on the real board: a phone that kept asking was back 1.4 to 1.7 s after the app went, 33 s before.

**Guarded by:**
- `companion/crates/hidfi-stream/src/server.rs::old_tickets_of_the_own_board_never_lock_a_phone_out_and_forged_ones_do`
- `companion/crates/hidfi-agent/src/locate.rs::boards_that_answer_where_they_were_are_not_searched_for`

## D-52 · 2026-12-24 · What cannot be read goes back to the AI first

"Check this one first ... it can delete, end something" stood on the phone for a remembered task that only looked and opened a page: its
`case ... *)` had not been read. The person cannot judge what HID-Fi cannot read either.

- **A command that could not be read for certain** (`Verdict::unread`; not one something was found in) is sent back once with what to avoid,
  before the person sees anything. Nothing runs. The same text again, or a third one in the same request, and the person is asked as before.
- **A step that would be asked about at every run** goes back to the AI once before the task is offered, with the reason: read wrongly or
  not, it can be written another way if it only looks. A step that really deletes comes back the same and is kept; the task asks.
- **awk and sed programs are read**, not searched for signs: `index($0,"|")` was taken for a pipe, and `sed '1e rm x'` for a look.
- `case` patterns are read as patterns. `case a in(a) rm x;; esac` had hidden its command; closed.

**Guarded by:**
- `companion/crates/hidfi-stream/tests/talk.rs::what_cannot_be_read_goes_back_to_the_ai_first_and_then_to_the_person`
- `companion/crates/hidfi-stream/tests/talk.rs::a_task_with_a_step_that_cannot_be_read_is_written_plainer_before_it_is_kept`

## D-53 · 2026-12-24 · Variables are followed

`x=-delete; find . $x` and `for PATH in /tmp/x; do ls; done` ran without a question: the rules saw `$x` and did not ask what was in it.

- **What a text sets is filled in before it is judged** (hidfi-core/src/policy/vars.rs): `x=`, `x+=`, `for`, `export`, `${x:=…}`, also into the
  `$( )` in it. The command is judged as written and in every way it can come out; the most serious counts. So this can only make it stricter.
- **A name that steers other programs** (`PATH`, `LD_…`, `GIT_…`) is asked about however it is set: `read`, `printf -v`, `for`, `local`, ….
- **What is only known when it runs**, as an argument of its own to a program whose options do something (find, sed, git, sort, curl, yt-dlp),
  needs the task's yes: it may be an option. Inside a longer word, or from the environment (a remembered task's blanks), it does not.
- `IFS=, read …` is allowed: it says how one line is split, and is how lines are read everywhere. It had asked every time.

**Guarded by:**
- `companion/crates/hidfi-core/src/policy.rs::every_listed_command_is_judged_as_listed`
- `companion/crates/hidfi-core/src/policy.rs::hiding_a_dangerous_command_never_makes_it_harmless`

Before a release also companion/tests/vars_real.py: 2,100 combinations in the real zsh and bash.

## D-54 · 2026-12-24 · Options: what is filled in, and what nobody has looked at

"Remember this task" stood still on the real board: the AI tried its step out, HID-Fi asked the person, and the page only said that it was being
written down. The command was harmless (`yt-dlp "$U/streams"`); the rule behind it (D-53) is right, `$U` could be an option.

- **Such a command goes back to the AI once** with the way out: something fixed in front (`"https://…/$ID"`, `"./$F"`) or a `--`. The verdict
  itself is unchanged; its reason says so (`Verdict::open`). Insisted on, the person is asked, and reads why.
- **While a task is written down only looking runs, and nobody is asked**, whatever was allowed before: a mail would go out twice.
- **Every argument of every example was replaced by a value only known at run time.** 20 programs let it pass (`arp`, `date`, `export`, `read`,
  `tasklist`, `sort.exe`, a browser, …). Closed, and the search is a test now, for every example added from here on.
- **Every program on the harmless list was gone through for options that write or run something**: `rg --pre x`, `man -P x`,
  `sort --compress-program=x`, `uniq a b`, `xxd -r a b`, `curl --trace`, `git stash` had passed as a look (hidfi-core/src/policy/options.rs).
  Of curl, wget and yt-dlp only known options pass; an unknown one is asked about. A long option cut short counts as that option.
- **`x='a[$(rm y)]'; echo $((x))`** runs the rm in bash. A value with a command in its brackets is asked about every time.
- `$(jq -rn --arg q "$NAME" '$q|@uri')` in an address counts as `$NAME`: it is that, encoded. Exactly this form.

**Guarded by:**
- `companion/crates/hidfi-core/src/policy.rs::what_is_filled_in_is_never_taken_for_harmless`
- `companion/crates/hidfi-core/src/policy.rs::every_listed_command_is_judged_as_listed`
- `companion/crates/hidfi-stream/src/task.rs::while_it_is_written_down_only_looking_runs_and_nobody_is_asked`
- `companion/crates/hidfi-stream/tests/talk.rs::a_filled_in_value_that_may_be_an_option_is_written_unmistakably_before_anybody_is_asked`

## D-55 · 2026-12-25 · A command macOS would hold with a question goes back to the AI first

Release night, real board, real Claude: "I want to watch it" took 140 s, not 20 to 40. To see whether the video played, the AI asked Chrome by
AppleScript which page was open. The rules called that a look, rightly; macOS put "HID-Fi Companion wants to control Google Chrome" on the
computer, waited two minutes for nobody, and wrote down a no.

- **AppleScript that talks to another app** (`policy::controls_an_app`) goes back to the AI once, with commands that ask no app. Nothing runs.
- **Sent again as it is, it runs** under the same rules as before (pausing the music may have no other way), and the step on the phone says
  that the Mac may ask on its screen.
- The same for a step of a task that is being remembered: its rehearsal would stand still too.
- macOS only. The verdicts themselves are unchanged.

**Guarded by:**
- `companion/crates/hidfi-core/src/policy.rs::applescript_that_talks_to_another_app_is_known`
- `companion/crates/hidfi-stream/tests/talk.rs::a_script_that_talks_to_another_app_goes_back_first_and_the_phone_says_what_may_happen`
- `companion/crates/hidfi-stream/tests/talk.rs::a_remembered_step_that_talks_to_another_app_goes_back_once`

## D-56 · 2026-12-26 · The board types by the computer's own keyboard layout

Owner, 2026-12-26: "I want HID-Fi to be universal and support all languages ... making sure HIDFI is a global product. I hope you
understand the criticality." Measured before (`KEYBOARD_LANGUAGES_RESEARCH.md`): on a French Mac "Select all" quit the app and "Lock"
did not lock while the page said locked; on a French Windows a right password was refused at the sign-in screen.

- **Who says which layout:** a person's choice in Settings, else the paired Companion on this very USB cable, else US.
- **US stays US.** Without a layout, or with one that types like US, not one report and not one wait differs from v5.0.
- **A shortcut is a letter, not a place.** Exceptions: the Mac's keyboard assistant (`POS_Z`, `POS_SLASH`) and the on-screen keyboard
  when a person chose places, for games.
- **What has no key is not pressed, and said.** Never a neighbour, never the modifiers alone. "Locked" is only said when it was pressed.
- **Passwords last.** A layout types a password only after a person saw the test line come out right with exactly that table; a saved PC
  keeps its own table for the sign-in screen, and one saved before this types as it always did. A password with a character on no key
  is not typed at all.
- **The layout belongs to the computer.** Read by the Companion, it is forgotten when the cable leaves; the first 3 s after plugging in
  nobody is believed. Picked by hand, it counts only on that kind of computer.
- **Changed in the middle of a text:** it stops between two characters and says how far it got.
- **Built-in layouts** come from xkeyboard-config; single keys follow what a real Windows or macOS does. Whole layouts of Apple or
  Microsoft are never copied: they are read on the person's computer.
- **While a Chinese, Japanese or Korean typing helper is on**, shortcuts work and text by keys is refused: `hello` became Korean letters.
- Linux: read from the X server on an X11 desktop (all 589 layouts of Ubuntu 24.04 typed back right, `companion/tests/linux/languages.sh`).
  Wayland tells no program; there it is picked by hand.
- **Only the newest layout is sent, and at once.** A busy Mac worked the changes off one by one and the board typed by an older one
  (2026-12-26). "It is a US one" is told apart from "nobody told me", so a board that restarted is told again.

**Guarded by:**
- `tests/unit/test_keys.py::test_every_key_press_is_exactly_v5`
- `tests/unit/test_keymap.py::test_every_character_arrives_on_every_known_layout`
- `tests/unit/test_keymap.py::test_the_dangerous_ones_by_hand`
- `tests/unit/test_keymap.py::test_a_missing_key_presses_nothing_and_lock_is_not_claimed`
- `tests/unit/test_keymap.py::test_an_old_saved_pc_types_as_in_v5_whatever_the_layout`
- `tests/unit/test_keymap.py::test_a_password_uses_the_layout_only_after_a_person_saw_it_right`
- `tests/unit/test_keymap.py::test_a_password_that_cannot_be_typed_is_not_typed_at_all`
- `tests/unit/test_keymap.py::test_pulling_the_cable_forgets_the_computer`
- `tests/unit/test_keymap.py::test_text_stops_when_the_layout_changes_under_it`
- `tests/unit/test_companion.py::test_a_forged_or_replayed_layout_changes_nothing`
- `companion/crates/hidfi-keys/src/lib.rs::with_a_typing_helper_on_only_shortcuts_are_left`
- `companion/crates/hidfi-agent/tests/model.rs::a_board_from_before_layouts_is_never_sent_one`
- `companion/crates/hidfi-agent/tests/model.rs::the_board_learns_the_layout_and_learns_it_again_after_forgetting`
- `companion/crates/hidfi-companion/src/service.rs::only_the_newest_layout_is_sent_and_nothing_else_is_lost`
- `tests/e2e/test_every_layout_e2e.py::test_every_layout`
- `tests/e2e/test_every_layout_e2e.py::test_switching_quickly_ends_at_the_last_one`

## D-57 · 2026-12-26 · What no key makes, the Companion puts in - the whole text, one way

Owner, 2026-12-25: "Pick Tamil on the phone, type, and Tamil appears, whatever language the computer is set to." A USB keyboard cannot:
it sends places. The phone's own keyboard has every language already, so what was missing is the way in.

- **The board decides first.** `type` with `whole`: if one character is on no key, nothing is typed and the phone hands the whole text
  to the Companion on the computer. Never half by keys and half inserted: the two travel separately and could swap places.
- **Quotes a phone makes by itself** (’ “ „ – …) still go in plain when keys make the rest: a pasted command has to work. ʼ and ´ are
  letters (Yapese, Q'eqchi', Tzeltal) and go in as they are, when a Companion can.
- **Everything a key can type still goes by keys**, exactly as before. Without a Companion too: what can be typed is, the rest is counted.
- **Only into the window that was in front when it began.** When another comes forward it stops and says how far it got.
- **Measured, not assumed:** macOS gets whole words (letter by letter, Khmer came out in the wrong order), Windows one letter each 15 ms
  (faster lost letters in Notepad), and a Chinese, Japanese or Korean typing helper is closed meanwhile and put back in its own mode.
- **A program run as administrator** on Windows drops such letters without a word: it is recognised before and said.
- **Permission is asked when it is needed**, once, by macOS itself; the phone says where to switch it on, and keeps the text.
- Passwords stay with the board: nothing secret goes to the Companion by itself. Linux: X11 only
  (2026-12-26). No program may hand another finished text there, so keys nobody uses are lent to the letters and given back; on
  Wayland the board's own way (`set_unicode`) stays. Chromium on Linux takes no letter beyond U+FFFF (emoji) from any keyboard.
- **A piece never ends behind a stacked letter** if it can end elsewhere: Chromium's password box put the next one inside it (Khmer).

**Guarded by:**
- `tests/unit/test_keymap.py::test_whole_or_nothing`
- `tests/unit/test_keymap.py::test_an_apostrophe_that_is_a_letter_is_not_made_plain`
- `tests/e2e/test_any_language_e2e.py::test_by_a_person`
- `companion/crates/hidfi-stream/src/insert.rs::a_piece_is_short_and_never_cuts_a_letter`
- `companion/crates/hidfi-stream/src/insert.rs::words_stay_whole_when_they_fit`
- `companion/crates/hidfi-stream/src/insert.rs::no_piece_ends_behind_a_stacked_letter_if_it_can_end_elsewhere`
- `companion/crates/hidfi-stream/src/insert.rs::no_language_loses_or_splits_a_letter`
- `companion/crates/hidfi-stream/tests/talk.rs::any_language_goes_in_whole_and_in_order`
- `companion/crates/hidfi-stream/tests/talk.rs::another_window_in_front_gets_nothing_of_it`
- `companion/crates/hidfi-stream/tests/talk.rs::two_texts_never_mix`
- `tests/ui/bdd/features/any_language.feature: A text in another language goes in through the Companion`
- `tests/ui/bdd/features/any_language.feature: Without a Companion, what a key makes is typed and the rest is said`

---

## D-58 · 2026-12-26 · The AI types any language, in one call, and never half of a text

**The owner:** "make sure that AI can also utilize them at the easiest and fullest and fastest to be able to type in different languages".

**What was there:** the AI's `press` gave every text to the board. What no key makes was left out: "Hi 🙂" went in as "Hi " and was
then reported as failed; Tamil on an English keyboard not at all.

**Decided:**
- `{"text": ..}` takes any language as it is. The AI needs to know nothing of layouts; the tool says so.
- The board is asked first (`whole`), as for a person (D-57). What no key makes, HID-Fi Companion puts in, in its turn between the keys.
  The dashboard keeps the order, so Stop, a pause on the board and another window in front work as before.
- The dashboard only names which text (`press_insert`, once each); the words are the ones the person said yes to.
- An AI app with no dashboard open (Claude Code, Cursor) can type too, after its person's yes there. Other keys still need the board.
- A text may have 4,000 letters (1,000 before): a page a person can read before the yes, and in any script no more than goes in at once.
- Without the Companion (`tools/hidfi.py`): all of a text or nothing, and the answer says what types it.
- A command the AI runs knows every language's letters too. macOS tells an app from the Finder nothing of it (a Tamil word of 7
  letters counted as 21, `pbcopy` garbled it), and Windows PowerShell wrote question marks into files.

**Guarded by:**
- `companion/crates/hidfi-stream/tests/talk.rs::a_text_no_key_makes_is_put_in_by_the_computer_once_and_the_rest_stays_with_the_board`
- `companion/crates/hidfi-stream/tests/talk.rs::another_window_a_pause_and_a_stop_end_the_ais_text_where_it_is`
- `companion/crates/hidfi-stream/tests/talk.rs::with_no_dashboard_an_ai_app_types_any_language_after_its_persons_yes`
- `companion/crates/hidfi-stream/tests/talk.rs::what_macos_does_not_allow_is_said_with_where_to_switch_it_on`
- `companion/crates/hidfi-stream/tests/talk.rs::the_ai_types_every_language`
- `tests/e2e/test_any_language_e2e.py::test_by_an_ai`
- `tests/e2e/test_any_language_e2e.py::test_keys_and_words_mixed_come_in_order`
- `companion/crates/hidfi-stream/src/ask.rs::a_command_knows_the_letters_of_every_language`
- `companion/crates/hidfi-stream/src/ask.rs::a_text_in_any_language_survives_a_command`
- `tests/ui/bdd/features/talk.feature: The AI types a language no key makes - in its turn, between the keys`
- `tests/ui/bdd/features/talk.feature: What the computer could not type is the end of it - no Enter after half a text`
- `tests/ui/bdd/features/talk.feature: The AI and a Companion from before this - nothing is half typed`
- `tests/ui/bdd/features/talk.feature: Pausing the AI reaches a text that is going in`

## D-59 · 2026-12-26 · A router known to answer is checked from the moment of the join

**What happened:** D-29 armed only after the router had answered since the join. A board whose WiFi got stuck in the first ten seconds
never armed: four times in one evening it said "online" for over four minutes with no packet in or out, until it was restarted by hand.
(What stuck it was our own bug in the update check, TESTING.md `wifi_tx_panic`; the check has to work whatever the cause.)

**Decided:** the board remembers which router last answered a ping (the id of D-16, never the address) and arms at the join when it is
that one. Everything else of D-29 stays: three misses, a rejoin, three more misses, a restart that waits for a connected phone. A router
that never answered can still cause nothing. One that answered once and then stops for good costs three restarts, then it counts as
unknown until it answers again. The memory is written only when it changes.

**Also tried and dropped:** asking the router at once after a failed connection. It did not help measurably.

**Guarded by:**
- `tests/unit/test_link_check.py::test_scenario`
- `tests/unit/test_link_check.py::test_every_planted_bug_is_caught`
- `tests/board/test_link_check_hw.py::test_a_network_dead_from_the_join_is_noticed`

## D-60 · 2026-12-28 · A HID-Fi joins a home of Minis over WiFi, asked by a computer it is paired with

**What happened:** a board joined a home only over the COM cable, which most people never plug in.

**Decided:** `POST /api/companion {op:"home"}` carries the same talk as the cable, message by message. The key of the whole home goes
through it over plain HTTP, so every message is encrypted and signed for itself (`hid_fi/src/mini/tunnel.h`): the key comes from the
pairing, the direction, the board's one-use challenge and 16 random bytes of the computer. The last ones matter: without them, whoever
hands the computer one challenge twice could read both messages.

**What stays:** a board of another home is taken only with a person's yes. Leaving a home is still over the cable only. A board
without a PIN has no pairing and so no way in. A paired computer could already reset the board, so it gains no new power over it.

**Guarded by:**
- `companion/crates/hidfi-companion/src/minis/tests.rs::a_hidfi_begins_the_home_and_then_a_mini_can_join`
- `companion/crates/hidfi-companion/src/minis/tests.rs::the_homes_key_is_never_on_the_air`
- `companion/crates/hidfi-companion/src/minis/tests.rs::a_hidfi_of_another_home_needs_a_yes_and_one_of_ours_keeps_its_number`

## D-61 · 2026-12-28 · What a Mini hears may ask this computer only after a person said so

**What happened:** a Mini can hand its sentence to the same AI tasks a phone starts. But a phone's person has given the PIN, and everybody
in a room can speak to a Mini. A new task also ended the one going on.

**Decided:**
- A switch in the Companion's window, off at first. Without it a Mini works the home and nothing else.
- With it, the questions are the phone's, never fewer: what changes something waits for a yes on a dashboard.
- What is said at a Mini never ends a task that has not come to its answer. "Stop" does, from anybody: that is never the wrong thing.
- Only a sentence the home understands nothing of goes to the computer. A door that is not opened by voice does not become a task.
- The words are never logged.

**Guarded by:**
- `companion/crates/hidfi-companion/src/minis/tests.rs::tasks_for_the_computer_are_off_until_a_person_allows_them`
- `companion/crates/hidfi-companion/src/minis/tests.rs::what_is_the_homes_and_what_is_the_computers`
- `companion/crates/hidfi-stream/src/task.rs::a_voice_in_the_room_never_ends_what_a_person_has_going`
- `tests/ui/companion/features/window.feature: Whether this computer may be controlled by voice is a switch, and says what that means`

## D-62 · 2026-12-29 · The Minis get their new program over the air: signed, one first, and back by itself

**What happened:** a Mini hangs in a room on a charger. Nobody carries it to a computer for an update, and one that no longer starts
afterwards would be worse than none.

**Decided:**
- HID-Fi Companion carries the Mini's program with it and brings it to the HID-Fi; the HID-Fi keeps it in spare memory (PSRAM), never in its flash.
- What a Mini runs has to be signed with HID-Fi's release keys; the HID-Fi checks it, and every Mini checks it again.
- One Mini tries it first. It stays only when it has spoken with a HID-Fi; otherwise the Mini goes back to its old program by itself. After three
  tries it is given up, and nobody else tries it.
- Whoever speaks to a Mini goes first: no piece is sent meanwhile.
- A person starts it, in the Companion's window. Nothing updates by itself.
- The same program over the cable leaves the Mini in its home. Only "Make it a Mini" erases.

**Guarded by:**
- `companion/crates/hidfi-companion/src/minis/tests.rs::an_update_for_all_needs_a_signed_program_and_a_hidfi_in_reach`
- `companion/crates/hidfi-flash/src/mini.rs::an_update_leaves_its_home`
- `companion/crates/hidfi-flash/src/mini.rs::another_chip_or_another_board_is_not_touched_and_goes_on`
- `tests/ui/companion/features/window.feature: All Minis get the new program over the air, and the window says how far it is`

## D-63 · 2026-12-29 · A home of Minis: several computers, a backup, and new keys after a loss

**Asked:** the owner wants many Minis on many HID-Fis with any computer missing, and full ownership of what follows from it.

**Decision:** the home is carried to another computer as a file sealed with a code of 100 random bits, shown once; the file alone opens
nothing. Computers in one home are equal. A request for the computer is taken only where a person has allowed it and the HID-Fi is on that
computer's USB; any other computer passes it on. After a HID-Fi was lost, the home gets a new key and every Mini a new one, over its
cable, after a person's click; names, rooms and shortcuts stay. No key is ever changed over the air: whoever has the old keys could
listen to that.

**Why:** a HID-Fi holds the keys of the whole home, so taking only the lost one out of a list would not lock out whoever has it.

**Guarded by:**
- `tests/ui/companion/features/window.feature: A HID-Fi was stolen: new keys only after a yes, and what follows is said`
- `tests/ui/companion/features/window.feature: Another home here takes the place of this one only after a yes`

## D-64 · 2026-12-29 · Events go only to pages that have signed in

**Found:** a bench test that listened without the PIN was told every event of the board, on the released v5.1 too: also what terminal tasks
print.

**Decision:** every event goes through `wsTell()`, which knows only sockets that have signed in. Without a PIN every page counts as signed in,
as before.

**Guarded by:**
- `tests/static/test_events_only_when_signed_in.py::test_nothing_is_sent_to_every_open_socket`
- `tests/static/test_events_only_when_signed_in.py::test_an_event_goes_only_to_sockets_that_have_signed_in`

## D-65 · 2026-12-29 · The board has room for many small packets, and nobody sends it more of them than needed

**What happened:** a board with a home of Minis and the Companion lost its network about every ten minutes, for 5 to 80 seconds: joined, a strong
signal, the Minis' messages came in, and nothing else got through, until the link check (D-29) joined again.

**The cause, seen on the air** (a second ESP32 listened to the headers): the router sent, and the board's radio confirmed every packet, but its
program got none. Just before, about 100 small packets had come from the computer within a second. The Companion says every four seconds that it listens;
a time stamp that lay one millisecond ahead made it say so 64 times in a row, each in a packet of its own. The WiFi driver has 32 places for what comes
in, whatever the size. One packet lost on the way, and the network layer keeps all that came after it, in just those places: the missing one
finds none when it is sent again, and neither does anything else.

**On purpose**, with the same messages at the same pace: 64 packets of their own twice a second, gone for 73 of 120 s (v5.1: 37 of 60); all in one
piece, never. With room for 160: never, also with 55,500 in 90 s, and 79 KB of memory left at the worst moment.

**Decided:**
- The board sets the WiFi driver up with 160 places instead of 32, before Arduino does. It has to stand this from anybody: a finger on the trackpad
  over a bad connection sends many small packets too. Each place takes memory only while a packet waits in it.
- A time to compare with later is made by `stamp()` (`seal.h`), never `now | 1`.
- What the Companion has to say to a board at one moment goes out as one piece.

**Wrong at first:** sending without bundles (AMPDU) seemed to cure it, 30 minutes without a gap, and was this decision for an hour. It only made losses
rarer: in the next 30 minutes the board was gone twice, once for 82 s, and every page would have loaded a fifth slower. Also not it: the size of the home's
book, the update check, power saving, the Minis' own rate, too many connections.

**Guarded by:**
- `tests/unit/test_mini_sim.py::test_the_rules_hold_and_every_planted_fault_is_caught`
- `tests/static/test_mini_rules.py::test_no_time_is_put_one_ahead`
- `companion/crates/hidfi-companion/src/minis/tests.rs::a_line_over_tcp_carries_whole_messages_and_refuses_nonsense`
- `tests/static/test_mini_rules.py::test_the_wifi_driver_has_room_for_many_small_packets`
- `tests/board/test_many_small_packets_hw.py::test_many_small_packets_do_not_take_the_board_off_its_network`
- `tests/board/test_minis_with_companion.py::test_the_network_is_never_gone`

## D-66 · 2026-12-29 · A network that lets nobody in rests, whatever the reason

**Refines D-02 and the rule for a changed password.**

**What happened:** in a run of all board tests the board tried the preferred network, an extender, for almost three minutes without getting in ("unspecified",
4 joins and more). Then it worked again: ten restarts, ten times back in 12 s. Reading the code showed what would have happened with an extender that hangs
for good: only a refused *password* made a network rest, so the board would have tried that one for ever, with another saved network beside it.

**Decided:**
- After three joins in a row that came to nothing, whatever the reason, a network that has worked rests, and another saved one gets its turn.
- Only when another one is in range and strong enough. Otherwise it is tried again and again, as before.
- It rests for 5 minutes, then 10, 20, 40, and never longer than an hour; a join that works ends it. Otherwise the board would leave a network that works
  every five minutes for one that does not.

**Guarded by:**
- `tests/unit/test_net_logic.py::test_a_network_that_lets_nobody_in_rests_and_longer_each_time`
- `tests/unit/test_net_logic.py::test_another_network_counts_only_when_it_is_really_there`
- `tests/board/test_networks_rehearsed.py::test_the_preferred_network_lets_nobody_in_and_the_other_one_gets_its_turn`

## D-67 · 2026-12-29 · A busy core is no reason to restart the board

**What happened:** with 10 Mbit/s of other traffic on its way to the board, the update check after the start restarted it: the arithmetic of the TLS connection
and the WiFi driver share core 0, its idle task got no turn for 5 s, and the system's watchdog took the board down. With 14 Mbit/s the driver alone did it,
every 16 s for as long as it lasted. The same rule had already taken the board down when the speech library learned 42 sentences. In v5.1 and before too.
Meanwhile the main loop on core 1, with the keyboard and the mouse, answered within 60 ms.

**Decided:**
- The watchdog looks every 5 s as before and writes who was at work, but restarts only after a minute without a single pause, or five minutes when it is mostly the
  WiFi driver. A task that really hangs is still found.
- The update check runs at the idle task's own priority: they take turns.
- One place decides (`hid_fi/overload.*`); the exception for the speech library is gone.

**With it:** 70 s at 16 Mbit/s, nobody connected: 960 answers on the cable, the slowest after 0.07 s.

**Guarded by:**
- `tests/unit/test_overload.py::test_a_task_that_hangs_is_found_after_a_minute`
- `tests/unit/test_overload.py::test_a_flood_from_the_network_may_last_five_minutes`
- `tests/static/test_mini_rules.py::test_only_one_place_decides_when_a_busy_core_restarts_the_board`
- `tests/static/test_mini_rules.py::test_the_update_check_leaves_the_idle_task_its_turns`
- `tests/board/test_busy_air.py::test_a_flood_never_restarts_it_and_it_answers_at_once`

## D-68 · 2026-12-30 · Sound travels at little more than a third of its size, and a silent line is waited for

**What happened:** with the computer behind an extender, or beside other traffic, "stop" was heard 5 times in 8, and took up to 13 s. The words were right in a file
every time; the way was too narrow. The sound was 35 KB a second, and the board's TCP has at most 5.7 KB on its way: with answers after 150 ms that is all it can
carry, and each lost packet costs a second or more. After 1.5 s of silence the sentence went to the board's own ear, which does not know "stop".

**Decided:**
- 20 ms of sound are 244 bytes instead of 640 (`pack.h`, ADPCM with six bits a sample), from the Mini's memory to the computer. Every piece can be read alone.
- Not four bits: whisper on the computer did not mind (128 sentences at four loudnesses: 96 understood before, 95 packed), but the board's own small ear did: 14 and 15 of
  25, not 18 and 19. With six bits 18.
- The Mini keeps 4.8 s instead of 1.9 s, in the same memory, and waits 3.5 s for a HID-Fi that has answered in this call (2 s for one that has not).
- Where only the board's own ear is left, a computer that is silent gets 5 s instead of 1.5 s. Another computer still takes over after 1.5 s, and one whose line has
  ended is not waited for at all.

**Result:** 8 of 8 at the same traffic, 4.9 s each, as on a quiet network.

**Guarded by:**
- `tests/unit/test_mini_sim.py::test_the_rules_hold_and_every_planted_fault_is_caught` (parts pack, sound, ladder)
- `tests/board/test_busy_air.py::test_what_is_said_gets_through_busy_wifi`

## D-69 · 2026-12-30 · Nobody waits for a phone that has gone

**What happened:** the flood of D-67 showed the main loop, where the keyboard and the mouse live, waiting for more than 14 s. The reason needed no flood: a phone that
asked for the page and left the WiFi held it for 10 s (the network library waits ten times one second for a connection that takes nothing), half a request for 5 s,
three phones for 20 s. Every ordinary load of the page held it for 1.1 s. Anybody on the network could do it, without the PIN. In every version before.

**Decided** (`hid_fi/slow_client.*`):
- The page goes out a bite whenever the phone takes one, up to four phones at the same time; whoever takes nothing for 15 s is let go.
- A request is read when all of it has come. One that does not get there within 5 s is let go, and nobody waited.
- Before a message to a live line the board looks whether it takes anything. One that is stuck for 2.5 s is closed; the page opens it again by itself.
- Half a first line on the live port is waited for 2 s, inside the library.

**Result:** the slowest answer on the cable with one, or six, such phones is under 0.3 s; the page takes as long as before (1.1 s).

**Guarded by:**
- `tests/board/test_gone_phone.py::test_a_phone_that_is_gone_holds_nobody_up`
- `tests/board/test_gone_phone.py::test_the_page_arrives_whole_and_the_keyboard_goes_on_meanwhile`
- `tests/board/test_gone_phone.py::test_a_request_in_pieces_is_understood`
- `tests/static/test_slow_client.py::test_nothing_is_sent_to_a_page_without_a_look`

## D-70 · 2026-12-30 · The Companion's window comes by itself only for what a person must do now, once

**What happened:** the window kept coming in front of full-screen games, and of the page the typing tests type into. It came by itself for a board that is plugged in and
does not answer, which is so at every restart and every dropout; and with several boards the state of all of them together was "the thing to do", so any change of any
board brought it back, also right after it had been closed.

**Decided:**
- By itself it comes for: a pairing code to type, a board that waits for its first yes, a PIN that is needed, and somebody who wants to watch while macOS has not allowed it.
- Once for each of these, for each board, as long as the app runs, whether it was closed or not. Another code is another thing; so is a board that was online and asks again.
- A board that does not answer is shown in the menu bar only.
- As before it opens when a person asks: the first start, the menu, the app opened again.

**Guarded by:**
- `companion/crates/hidfi-companion/src/menu.rs::boards_that_come_and_go_never_bring_the_window_in_front`
- `companion/crates/hidfi-companion/src/menu.rs::the_window_comes_forward_once_per_thing_to_do_not_every_tick`
- `companion/crates/hidfi-companion/src/menu.rs::the_window_comes_forward_only_when_needed`

## D-71 · 2026-12-30 · A look at a chip on the cable restarts nothing, and a HID-Fi is never asked whether it is a Mini

**What happened:** with the new Companion running, 5 of 8 attempts to read the board over its COM cable failed ("invalid head of packet 0x45", the E of ESP-ROM). While a
board is being written its other USB port shows a bare chip; the Companion opened it to see whether it is a Mini, let go of DTR before RTS, and that is the chip's reset.
Every start of the app restarted every Mini on a cable the same way (8 of 8). Found before v6.0 was released; v5.1 does not look for Minis.

**Decided:**
- Opening a port lets go of RTS first, then DTR: 0 of 8 restarts.
- A HID-Fi that this computer is paired with, has in its home, or sees on the network is not asked, and not offered to become a Mini.

**Guarded by:**
- `companion/crates/hidfi-companion/src/minis/tests.rs::a_hidfi_that_is_being_written_is_never_asked_whether_it_is_a_mini`
- `tests/board/test_a_look_restarts_nothing.py::test_opening_a_minis_port_does_not_restart_it`

## D-72 · 2026-12-30 · A Mini that has gone costs HID-Fi's WiFi nothing

**What happened:** a Mini that goes in the middle of an update (it restarts, or its plug is pulled) confirms nothing, and the chip repeats each big piece dozens of times:
55 ms of the radio for each. Sent to nobody on purpose, one after the other for minutes, HID-Fi's own WiFi was gone for 2 to 30 s at a time, and it joined its network again. In a real
update with two Minis one that goes cost 7 such pieces, 0.4 s; what the other Mini asked for went to the one that had gone, too. Found before v6.0 was released.

**Decided:**
- Whoever does not confirm a piece gets nothing more until it asks again, and not before 0.2 s, twice as long each time, 6.4 s at most.
- What somebody else asks for goes to them, not to the one that has gone.
- A Mini tells its version right behind the state of its things: a HID-Fi that has just started knew for up to 15 s that it is there, and not which version it has.

**Not explained:** in two of the board runs of that day HID-Fi was without its network for one to two minutes and restarted itself (D-29), once also with nothing sent to any Mini.
The pieces above are too few to be the reason. Twelve updates measured afterwards: no packet lost. `mini_status` now counts what nobody took (`sent_lost`), to tell the next
time whether the Minis' packets are lost as well. It looks like the driver that gets stuck, which D-29 is
about ("Could not associate" over and over, and a restart that helps); what sets it off here is not known.

**Guarded by:**
- `tests/unit/test_mini_sim.py::test_the_rules_hold_and_every_planted_fault_is_caught` (part update, faults 310 and 311; part roll, fault 312)
- `tests/board/test_minis_updates_and_limits.py::test_a_mini_that_goes_in_the_middle_keeps_nobody_waiting`

## D-73 · 2026-12-30 · A full network is not a dead one

**What happened:** 16 Mbit/s sent to the board for 70 s, and it restarted itself: the check of D-29 got no answer from the router three times, joined the network again, got no
answer three more times, and took the driver for stuck. Nothing was stuck: 1400 packets a second came in. The keyboard and the mouse went with it. In v4.7 to v5.1 too; found
because one board run failed at a length that others had passed.

**Decided:** the board counts what the home network hands to it. No answer while 100 packets a second and more come in (some 1 Mbit/s) is no miss: neither a rejoin nor a restart
makes the air emptier. It asks again after 5 s. A driver that is stuck passes nothing on, so everything of D-29 and D-59 stays for it.

**With it:** three times 130 s at 16 Mbit/s: up to three pings in a row without an answer, no rejoin, no restart, the slowest answer on the cable after 0.03 s.

**Guarded by:**
- `tests/unit/test_link_check.py::test_scenario`
- `tests/unit/test_link_check.py::test_every_planted_bug_is_caught`
- `tests/board/test_busy_air.py::test_a_flood_never_restarts_it_and_it_answers_at_once`

## D-74 · 2026-12-31 · The dashboard is sent compressed, and once

**What happened:** the owner could not always reach the dashboard. Measured on their WiFi, which was slow for everybody at that hour (the router itself answered after 126 ms, 869 at
worst): the page, 628 KB as it is, took 2.7, 14.2 and 17.0 s, and 29 s at worst, and again on every visit, because nothing told the browser to keep it.

**Decided:**
- `tools/build_page.py` makes `hid_fi/web_page.h` from `web_ui.h`: 192 KB, gzip, which every browser since the nineties reads. It is in the repository, so that whoever builds with
  the Arduino IDE needs no Python; a test says when it is older than its source.
- It is sent with a mark (ETag) and `no-cache`: the browser keeps it, asks each time, and gets a 304 of a few bytes while it is the same. So a new firmware's page is there at once.
- The uncompressed page is no longer in the program: 3.06 MB become 2.62 MB, for every update over the air too. A client that cannot read gzip gets it all the same.

**Guarded by:**
- `tests/static/test_page_is_small.py::test_what_is_sent_is_the_page_as_it_is_edited`
- `tests/static/test_page_is_small.py::test_the_board_sends_that_one_and_says_so`

## D-75 · 2026-12-31 · Which one is this, how is it, and how do I get back

**What happened:** the owner, with the first Minis on the desk: which ESP is which cannot be seen, there is no address, "Add to my home" has no way back, and the app feels slower.

**Decided:**
- Every device has a shape (HID-Fi: a stick; Mini: a round microphone) and a badge whose shape alone says how it is. (The drawings: replaced by D-76.)
- "Blink" on each. In reach: over the air (`sign.h` ASKS). On a cable: the ESP32-C3's own loader switches GPIO8 (`mini.rs` `blink`), three register writes looked up in Espressif's
  header and fixed in `SafeWrite`; the board starts again afterwards. A HID-Fi: `blink` in `/api/companion`, sealed like a rename; the RGB light, and the TX light for boards
  whose RGB pad is not bridged.
- Whatever begins something has a Cancel, before and during it. A Mini that was half set up is not in the home, and says itself how far it had come.
- What costs time is never on the way to the first picture: the speech model is checked beside the start, cables are asked all at once, and the page draws 60 Minis and the next ones
  while one scrolls. The state is shared, not copied, and looked at only when something has changed, not for each movement of the mouse.
- A home still holds 47 Minis: that is a rule of the air (`link.h`), not of the Companion, which was measured with 5,000.

**Guarded by:**
- `companion/crates/hidfi-companion/src/minis/tests.rs::which_one_is_this`
- `companion/crates/hidfi-companion/src/minis/tests.rs::setting_up_can_be_cancelled_and_begun_again`
- `companion/crates/hidfi-companion/src/minis/tests.rs::ten_on_a_hub_are_asked_together`
- `companion/crates/hidfi-flash/src/mini.rs::a_light_blinks_and_nothing_is_written`

## D-76 · 2026-12-31 · The logo stays the logo, and a device looks like itself

**What happened:** D-75 had put a new drawing into the menu bar. The owner: the old one is HID-Fi's logo, and that is what they want to see. The HID-Fi's drawing had only a pointer
in it, not the logo, and a Mini was a microphone, though it may be any sensor or switch.

**Decided:**
- The app is always the logo, read from `docs/assets/logo.svg` and never drawn again. Its light sits at the lower right, in the gap behind the
  pointer, and covers nothing of it.
- A HID-Fi and a Mini are line drawings from the angle the owner sketched: the end with the USB-C ports faces the person undistorted, the body runs
  back to the left. The logo is on that front, beside the ports: on the top it would be bent out of shape. Three things tell the two apart: the size,
  two ports or one, and the mark. A Mini's mark is the logo's dial round a dot: the same family, no pointer, and nothing about what it senses or does.
- They have one colour, that of the text around them. A first draft had gradient tiles, cyan and violet; the owner: "clearly AI slop". Colour is kept for how
  a thing is (the light at its corner), so that it means something.
- In the menu the logo would be a smudge: there it is the body and its ports only.
- One colour and one shape for each state, the same in the window, the menu and the menu bar: online a green dot, a Mini in reach a blue dot in a ring,
  shown on a dashboard a violet play sign, on its way a yellow half, needs you an orange triangle, a problem a red "!", nothing known a grey ring.
- The menu begins with a summary in the words of the cards. One line for all Minis: a home may be large, a menu may not.

**Guarded by:**
- `tests/static/test_companion_icons.py::test_the_window_has_the_scripts_drawings`
- `tests/static/test_companion_icons.py::test_the_logo_is_the_brands_own`
- `tests/static/test_companion_icons.py::test_a_hidfi_and_a_mini_differ_by_more_than_colour`
- `tests/static/test_companion_icons.py::test_the_drawings_have_no_colours_of_their_own`
- `tests/static/test_companion_icons.py::test_every_state_has_a_colour_and_a_shape_of_its_own`
- `companion/crates/hidfi-companion/src/menu.rs::the_menu_begins_with_how_everything_is`

## D-77 · 2026-12-31 · A Mini belongs to the home, and the window says through which HID-Fi

**What happened:** the owner set a Mini up, said "open Chrome", and nothing happened: tasks for the computer are off until a person allows them (D-61), but only the Mini's light
said no. They also looked in vain for the HID-Fi that the Mini is connected to, and for a way to connect it to one.

**Decided:**
- A Mini is set up for the home, not for one HID-Fi: it connects by itself to the one that it hears best, and changes when it is carried away. The window says so where a Mini is
  set up, and shows the HID-Fi on each Mini.
- A request that only waits for a person's permission is shown at once: the light in the menu bar, a line in the menu, and a question in the window. "Not now" is an answer.
- What became of the last request is shown for each Mini, and when. What was said is neither shown nor kept.

**Guarded by:**
- `companion/crates/hidfi-companion/src/menu.rs::a_request_that_waits_for_a_yes_is_seen_at_once`

## D-78 · 2026-12-31 · A Mini turns down what is too loud

**What happened:** the owner shouted at a Mini again and again, and it woke rarely. The microphone's sound went on with one fixed loudness; from about a raised voice close by, its
tops were cut off. Measured on a real ESP32-C3 with 25 voices given over the cable, "Hi ESP" / "hey ESP" of 25: quiet 19 / 13, normal 22 / 20, loud 24 / 20, cut off 17 / 14, badly
cut off 14 / 9; that last sound turned down first: 23 / 21.

**Decided:**
- `level.h`: what fits goes on untouched, to the last bit. What does not is turned down at once, for that piece of 20 ms, and comes back over a few seconds.
- Quiet sound is not made louder: that was tried (rumble cut and louder, 2026-12-27) and helped nothing.
- The word stays "Hi ESP". The model knows "hey" less well, its threshold is at 0.42 and cannot go below 0.40: so the app says that "hi" works better.
- Not measured: the real microphone with a person who shouts.

**Guarded by:**
- `tests/unit/test_mini_sim.py::test_the_rules_hold_and_every_planted_fault_is_caught`

## D-79 · 2026-12-31 · The microphone's side is held, not hoped for

**What happened:** the owner called a Mini all morning and it rarely woke; what it did hear was not understood. Both of their boards have the microphone's L/R wire at pin 10, as in
the first bench programs, which held that pin low. The Mini's own program did not. Measured on such a board: 72 % of the samples were zero, speech 9 dB above the room instead of
17; with the pin low none were zero. The tests on real boards gave their sound over the cable, so none of them had ever used the microphone.

**Decided:**
- Pin 10 is held at ground. Where L/R goes to G, nothing is at pin 10 and nothing changes.
- A microphone of whose samples a tenth or more are exactly zero is not one that works: then the Mini says that it has none, and docs/MINI.md says to look at the wires.
- D-78 (too loud) stays right and was measured, but it was not the reason for what the owner met.
- Before a release with a new Mini program, a sentence is said through the air to a real Mini (`tests/support/say_to_mini.py`), not only over the cable.

**Guarded by:**
- `tests/static/test_mini_microphone.py::test_the_microphones_side_is_held_before_it_is_listened_to`
- `tests/static/test_mini_microphone.py::test_a_microphone_that_loses_sound_is_none`

## D-80 · 2026-12-31 · Two Minis in one room, and what people really say

**What happened:** with two Minis on one desk and real sound (330 requests by 26 computer voices, seven speeds, five loudnesses): one sentence was now and then done twice, once by the
AI because the second Mini had misheard it; one unanswered question of the AI turned 47 later requests away; "turn on the kitchen light" in a home without one went to the AI, which
opened Apple's Home; "turn everything off" was never understood.

**Decided:**
- Nearly all of it is settled by the HID-Fi while the person speaks (nearby.h: the nearer one goes on). What is left the computer settles when it has both sentences: heard within
  0.4 s (one voice: 46 to 197 ms) and alike in rhythm or in words, they are one request. The first that is understood does it; the other falls silent, and does it when the first one
  could not. A request for the computer waits up to 2.5 s for its twin. Two people at the same moment who say different things are both served.
- A task asked for aloud that has waited 30 s for a yes gives way to the next one asked for aloud. One that a person began on a dashboard never does (D-61).
- Lamps, fans and curtains that this home does not have are no work for the computer. "Turn everything off" is every lamp and switch that does no harm, never "on".
- The speech model is told the names of the programs on this computer: "open Chrome" was written "open front". The larger model (488 MB) got 82 instead of 76 of 200 noisy sentences
  right in twice the time: not taken.
- **Known limits, measured:** at a normal or slow pace 82 % woke it, at 260 words a minute 8 of 25, faster almost none: that is the wake word model. Two voices from one place less
  than a second apart are one blur. One of 33 sentences of plain talk switched a lamp.

**Guarded by:**
- `companion/crates/hidfi-companion/src/minis/tests.rs::one_voice_at_two_minis_is_one_request_and_two_voices_are_two`
- `companion/crates/hidfi-companion/src/minis/tests.rs::a_lamp_that_is_not_there_is_no_work_for_the_computer`
- `companion/crates/hidfi-stream/src/task.rs::a_voice_in_the_room_never_ends_what_a_person_has_going`
- `tests/unit/test_mini_sim.py::test_the_rules_hold_and_every_planted_fault_is_caught`

## D-81 · 2026-12-31 · A whole conversation at a Mini

**What happened:** the owner asked whether the complete way had been tested by voice, as the dashboard's was. It had not: the AI in the Mini's tests only noted that it was started.
Held against the dashboard's cases, a question of the AI could not be answered at a Mini (one word was "no request", a sentence was "busy"), nothing could be added to what was just
done, and every sentence with "tomorrow", "minutes" or "second" in it was taken for the home's and lost.

**Decided:**
- While a conversation that began at a Mini asks something, what is said at any Mini of the home is the answer: a choice by its words or its place, or the words as they are. One that
  a person began on a dashboard is not answered by whoever is in the room.
- "No" may be said by anybody. A yes to a change is a tap on a dashboard, as before (D-61), and a yes that was given covers nothing that is said afterwards.
- Up to 90 s after its answer the next sentence belongs to the conversation. After that, or when it is a remembered task, it is a new one.
- A time makes a sentence the home's only if the rest of it is.
- The Mini's card says how its request ended, also that no AI is installed; before, that was "busy".
- `docs/TEST_PLAN_MINI_VOICE.md` is the map of the whole way, with what is not handled.

**Guarded by:**
- `tests/static/test_mini_voice_map.py::test_every_conversation_test_is_on_the_map_and_the_other_way_round`
- `companion/crates/hidfi-companion/src/minis/talks.rs::b1_a_question_is_answered_with_one_word_at_the_mini`
- `companion/crates/hidfi-companion/src/minis/talks.rs::c1_a_change_waits_for_a_tap_and_no_voice_can_give_it`
- `companion/crates/hidfi-companion/src/minis/talks.rs::c3_a_yes_given_before_does_not_cover_what_is_said_next`
- `companion/crates/hidfi-companion/src/minis/talks.rs::e2_what_follows_belongs_to_the_conversation`
- `companion/crates/hidfi-companion/src/minis/talks.rs::a5_a_time_in_it_does_not_make_it_the_homes`

## D-82 · 2026-12-31 · A question on the computer's own screen is said where the person is

**What happened:** "open my documents", said at a Mini, stood still for two minutes. macOS had asked on the screen whether HID-Fi may read that folder, and held the command. The Mini's light said
"working", the dashboard too, the next requests were turned away as "busy", and nothing said where to look.

**Decided:**
- While a command runs, it is looked twice a second whether macOS shows a question of its own (question.rs: whose window it is, by where the program lies; never what is in it, and nothing is ever clicked).
- Then the Mini's light asks, its card and the menu bar say that the question is on this screen, and the dashboard says "A question is on the computer's screen".
- One that was open before the command counts only after 6 s: it may be about something else.
- The time it is open is not the command's: the 2 minutes stand still meanwhile, 10 minutes at most. No word at a Mini answers it. After 30 s the next spoken request may have its place.
- If the command fails after that, the AI is told why and that trying again does not help.
- macOS only: neither Windows nor Linux holds a command this way.

**Guarded by:**
- `companion/crates/hidfi-stream/src/task.rs::a_question_of_the_computer_itself_is_said_and_the_ai_hears_what_held_it`
- `companion/crates/hidfi-stream/src/task.rs::what_was_on_the_screen_before_is_not_about_this_command_at_first`
- `companion/crates/hidfi-companion/src/minis/talks.rs::g1_a_question_on_the_computers_own_screen_is_said_everywhere`
- `tests/ui/bdd/features/talk.feature: The computer itself asks something on its screen, and the phone says where to look`
- `tests/board/test_talk_at_a_mini_hw.py::test_a_question_of_macos_on_the_screen_is_said_at_the_mini`

## D-83 · 2026-12-31 · A HID-Fi that forgot the home is offered again, under its old number

**What happened:** after tests a HID-Fi belonged to no home any more, but the computer's book still counted it as one of the home. The window said "Connected through Desk" and that the changes would come "by
themselves". They never could, the Minis did nothing, and no button led back. A person gets there by resetting their HID-Fi.

**Decided:**
- A HID-Fi of the home that says of itself, for 30 s, that it has none is shown first of all: "Desk has forgotten your home", with "Connect again". The words about waiting changes are not shown then.
- It is never put back by itself: the home's key goes to a board only when a person says so.
- It gets the number it had. Its Minis know it by that number and their buttons' shortcuts are written under it; with a new one a Mini in another room would need the cable. No old radio message
  is worth anything there: a HID-Fi's session is a new random number at every start.

**Guarded by:**
- `companion/crates/hidfi-companion/src/minis/tests.rs::a_hidfi_that_forgot_the_home_is_offered_again_and_gets_its_old_number`
- `companion/crates/hidfi-companion/src/minis/tests.rs::a_hidfi_that_says_it_for_a_moment_only_is_not_offered`
- `tests/ui/companion/features/window.feature: A HID-Fi that was reset is offered first, by its own words, and the way back is one click`

## D-84 · 2026-12-31 · A typed command runs only if its checksum is right, not only its length (corrects D-24)

**What happened:** a test failed because of the name of its folder. The computer checked a typed command by its length alone (D-24). A wrong letter in the base64 keeps the length, and one too many does in every
third command: what came out was run by the shell. Of 175 commands with one wrong key, for a command of 15 characters, 155 were run. It was mostly rubbish ("command not found"), but nothing
made sure of that. In every version since v4.7.

**Decided:**
- The shell compares what `cksum` says (the POSIX checksum and the length; macOS, Linux and busybox have the same). Windows has nothing of the kind that works on every computer: a line of arithmetic there,
  modulo a prime, whose factor is larger than a byte, so that no single wrong key can cancel itself out.
- Everything else stays: HIDFI-GARBLED, nothing runs, typed once more slowly.
- It costs 7 typed characters on a Mac, 6 on Linux and 39 on Windows (D-31's budget).

**Guarded by:**
- `tests/unit/test_term_wrapper.py::test_no_single_wrong_key_gets_past_the_check`
- `tests/unit/test_term_wrapper.py::test_the_checksum_is_the_one_cksum_makes`
- `tests/board/test_sim_contract.py::test_a_terminal_task_is_typed_as_the_model_types_it`

## D-85 · 2027-01-01 · Only a new request forgets a cancel

**Found:** the board test "cancel right after install" failed once on 4C39EC: HID-Fi answered "stopping" and the update went on to "ready". The update task cleared the cancel mark itself, after it had taken
the request and written its note to flash. A cancel that came in those milliseconds was lost. In every version with updates over the air.

**Decided:**
- The mark is cleared where a check or an install is asked for, and nowhere else. A request that is cancelled before the task begins does not run.
- The step "switching" and a cancel are decided together under one lock: a cancel either stops the update or is told "switching".
- An install is asked for in one place, together with its step. The automatic security install did it without, and could be asked for, and downloaded, twice.

**Guarded by:**
- `tests/board/test_ota_download.py::test_a_cancel_is_never_forgotten_whenever_it_comes`
- `tests/static/test_ota_cancel.py::test_only_a_new_request_forgets_a_cancel`
- `tests/static/test_ota_cancel.py::test_a_request_is_asked_for_in_one_place`
- `tests/static/test_ota_cancel.py::test_switching_and_cancelling_exclude_each_other`

## D-86 · 2027-01-01 · An empty chip is listened to, and asked nothing

**Found:** the board test "a new chip becomes a Mini with one click" failed three times in a row. The Companion asks every chip on a cable who it is. An empty ESP32-C3 takes nothing of it, and macOS does not
close a cable while something is still on its way to the chip: `close` never came back. The chip stayed "being asked", which is not shown, and the app could not be ended. It depends on the moment, so the
test had passed the night before. On 4 of 4 freshly emptied chips the old app showed nothing, the new one showed all of them.

**Decided:**
- The Companion listens for 0.15 s first. An empty chip says "invalid header" hundreds of times a second: then it is offered as a new Mini, and nothing is sent to it.
- Closing a cable is waited for no longer than 0.5 s. A Mini whose program has crashed may take nothing either, and says nothing.
- No setting of the port helps: clearing the queue leaves what is already on its way, and the port was non-blocking all the time.

**Guarded by:**
- `companion/crates/hidfi-companion/src/minis/tests.rs::an_empty_chip_that_says_so_is_offered_and_never_written_to`
- `companion/crates/hidfi-flash/src/serial.rs::a_port_that_does_not_close_holds_nobody_up`
- `tests/board/test_minis_updates_and_limits.py::test_a_new_chip_becomes_a_mini_with_one_click`

## D-87 · 2027-01-01 · The window's page says when it is there, and then gets everything

**Found:** after installing the release candidate the window opened without its Minis, and never got them; opened again it had them. The Minis are sent only when something about them has changed (D-74: a
home may be large). What was sent before the page had begun came to nobody, and the next changes did not bring the Minis. Seen on the first start after an installation, when the computer was slow; not in
seven starts after that. "Has it changed?" also compared only an address, which can be given to the next list: then a change looks like none.

**Decided:**
- The page sends "ready" when it can draw. The app then forgets what it has sent and sends everything.
- What the page has been given is kept in one place (`window::Page`). It holds on to the Minis it compares with, so an address cannot be used twice.

**Guarded by:**
- `tests/ui/companion/test_page_begins.py::test_the_page_says_when_it_is_there`
- `companion/crates/hidfi-companion/src/window/tests.rs::a_page_that_says_it_has_just_begun_gets_everything_again`
- `companion/crates/hidfi-companion/src/window/tests.rs::every_change_of_the_minis_is_sent`

## D-88 · 2027-01-01 · The ear is loaded before WiFi, and a secure connection takes its memory outside

**Found:** the memory tests failed the first time they ran on a board with a home. One second after WiFi began, loading the speech library took 100 KB of the inner memory for a second and left 29 KB. Each
look for updates (TLS) left 22 KB. v6.0 measures the same. Nothing crashed, but WiFi takes its buffers from the same memory; whether this is a cause of D-29 is not known.

**Decided:**
- A board with a home loads the ear while it waits 2 s for its computer's USB, before WiFi begins. Without a home nothing is loaded.
- mbedTLS takes pieces of 1 KB and more from the PSRAM, small ones from the inner memory. If the PSRAM has none, from the inner memory as before.
- A HID-Fi that gets its first home while it runs still loads the ear beside WiFi, once: about 30 KB are left for that second. From the next start on not any more.
- Measured on 4C39EC with two Minis: lowest 22.5 KB before, 68 to 72 KB now. A look for updates takes 14.5 s as before (18 each; 2 first tries timed out in the first 6 with it, none in the next 12).

**Guarded by:**
- `tests/perf/test_perf.py::test_memory_with_a_home_and_a_look_for_updates`
- `tests/board/test_everything_at_once_hw.py::test_everything_at_once`
- `tests/e2e/test_typing_under_load_e2e.py::test_typing_is_exact_while_everything_else_goes_on`
- `tests/static/test_inner_memory.py::test_the_ear_is_loaded_before_wifi_begins`
- `tests/static/test_inner_memory.py::test_secure_connections_take_their_large_pieces_outside`

## D-89 · 2027-01-01 · What is glued to a bracket is not read, so it is asked about

**Found:** `policy_parser.py` with seed 606 against Windows' own parser: `iwr https:2>/e.com/if(1)@{a=rm x}`. Behind a bracket PowerShell begins a new word, here a table, and the value in it is a command.
Our reader took the `@` for a letter and the rest for a block, saw `a=rm`, and nobody was asked. A search among glued texts only (32,000 of them) found two more forms at once, behind a table and behind
`-a:`; seed 808 a fourth, `ls{1}-e=${x}`, and the next search a fifth, `ls $x.y-e=${x}`. In v5.0, v5.1 and v6.0 too. Nothing says that anybody used it.

**Decided:**
- A table or a list glued to a bracket, a quote, a variable or an option is not read: the person is asked.
- Wherever a bracket, a quote or a variable ends, an option can begin. With this as the rule, not form by form, 120,000 glued texts had none missed.
- The random texts of `policy_parser.py` contain these pieces now. One seed a release is too few: three, and a search of one kind when something is found.

**Guarded by:**
- `companion/crates/hidfi-core/src/policy/powershell.rs::a_table_glued_to_a_word_hides_no_command`
- `companion/crates/hidfi-core/src/policy/powershell.rs::a_block_behind_an_option_and_an_arrow_is_not_a_file`

## D-90 · 2027-01-02 · TinyASR is the speech engine, inside the app, and a newer one slides in

**Asked:** the owner, 2027-01-01: TinyASR instead of Whisper, completely, "and any future feature, update, bug fix or new model must easily slide in".

**Found:** a board run heard "How much space is left on my disk?" as "left on my desk." although every piece of sound had arrived. Whisper (base.en, in every version up to v6.0) drops parts of
what was said without a word: on 300 recordings of two requests with a pause between them it lost half of 6. Measured side by side (docs/SPEECH.md):
- 600 requests of real people (SLURP, many accents): 26.3 % of the words wrong with Whisper, 18.0 % with TinyASR (8.2 points fewer, 95 % sure: 6.4 to 10.2).
- "Hi ESP" and a request, six computer voices, slow to quick: 376 of 378 calls noticed (Whisper 369), 4.3 % of the words wrong (5.3 %).
- No call: 0 of 778 moments of real talk taken for one by either; of 540 that sound like it ("High S P", "A DSP chip") 65, Whisper 95.
- 25 ms for a request instead of 130, on the CPU alone. Loaded in 0.1 s.

**Decided:**
- TinyASR (Apache 2.0, Rust, no other crate) is the only speech engine. Whisper, its 13 MB of C++ and the build tools it needed are gone.
- Its model (38 MB) is part of the app. No download, no "getting ready", nothing that another company's server can break, and the app always runs with the model it was tested with.
  The 148 MB that older versions fetched are deleted at the first start.
- It is loaded when somebody speaks and let go after ten minutes of silence: 57 MB, then nothing. Whisper took 278 MB, and kept them.
- Of its English models the one its own list names is used (English, Russian, Ukrainian). Another one was better with computer voices and worse with real people: people decide.
- Names of things, rooms and programs are handed over as words to listen for, not as a sentence. Names that do not fit change nothing.
- At a Mini the request begins where the call ended in time, however the call was written down. Whisper's ways had to be worked around (it repeats its hint); all of that is gone.
- The source is an exact copy at one commit (`companion/vendor/tinyasr`), never edited by hand; `companion/speech.json` names it and its models, each with its SHA-256. The crate on crates.io is not
  used: it is older and GPL. Only `hidfi-stt` knows the engine. `tools/speech.py news`, `update` and `compare` bring a newer one, and the same recordings decide whether it is better.
- A fault in the engine ends one sentence, never the app. Models come only from the app, never from a file somebody could change (its issue 176).
- A HID-Fi's own ear on the chip (Espressif's MultiNet) stays: TinyASR needs more than 50 MB of memory, a HID-Fi has 8.

**Guarded by:**
- `tests/static/test_speech_engine.py::test_the_engine_is_the_copy_that_speech_json_names`
- `tests/static/test_speech_engine.py::test_only_one_crate_knows_the_engine`
- `tests/static/test_speech_engine.py::test_its_licence_lets_us_ship_it`
- `tests/static/test_speech_engine.py::test_nothing_of_the_old_engine_is_left`
- `tests/unit/test_hearing_counts.py::test_a_worse_engine_is_named_and_an_equal_one_is_not`
- `tests/ui/companion/test_voice_accuracy.py::test_requests_in_many_accents`
- `tests/ui/companion/test_voice_accuracy.py::test_nothing_is_lost_behind_a_pause`
- `tests/perf/test_mini_hears.py::test_requests_are_understood_by_many_voices`
- `tests/perf/test_mini_hears.py::test_talk_that_is_no_call_does_nothing`
- `companion/crates/hidfi-companion/src/voice.rs::the_engine_is_let_go_when_nobody_speaks`
- `companion/crates/hidfi-companion/src/voice.rs::the_old_model_goes_and_nothing_else_does`
- `companion/crates/hidfi-mini/src/judge/tests.rs::a_request_is_not_lost_when_the_call_is_written_otherwise`

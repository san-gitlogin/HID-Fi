"""Which saved network the board joins (hid_fi/net_logic.h), compiled on this computer
and run: the same header the firmware's staSuperviseScan() uses. When the board is not
on a network it joins the strongest saved one in range; once on one it stays there
until it drops (like a phone), so these are the choices it makes at each search. The
board model (tests/support/board_sim.py) must choose the same - checked below on
hundreds of random scenarios - because every dashboard test relies on it.
"""
import random
import subprocess

import pytest

from support import firmware, paths

pytestmark = pytest.mark.unit
HERE = paths.TESTS / "unit" / "firmware"
LOGIC = paths.TESTS.parent / "hid_fi" / "net_logic.h"


@pytest.fixture(scope="module")
def bench():
    try:
        return firmware.build_host("net_bench", HERE / "net_bench.cpp", extra_inputs=[LOGIC],
                                   flags=("-std=c++17", "-O2", f'-DNET_LOGIC="{LOGIC}"'))
    except RuntimeError as e:
        pytest.skip(str(e))


def spec(items):
    return ",".join(f"{n.encode().hex()}:{int(v)}" for n, v in items) or "-"


def pick(bench, saved, seen):
    """saved: [(name, usable)], most recent first; seen: [(name, rssi)] -> (index or None, rssi)."""
    line = f"pick {spec(saved)} {spec(seen)}"
    r = subprocess.run([str(bench)], input=line + "\n", capture_output=True, text=True, timeout=30)
    i, rssi = map(int, r.stdout.split())
    return (None, None) if i < 0 else (i, rssi)


# Three networks in one home, as the owner's hometown has (names alike, one a repeater).
HOME = [("ARVISANTU C6", True), ("ARVISANTU EXT", True), ("ARVISANTU", True)]


@pytest.mark.parametrize("seen, want", [
    ([("ARVISANTU C6", -61), ("ARVISANTU EXT", -44), ("ARVISANTU", -70)], "ARVISANTU EXT"),   # the strongest
    ([("ARVISANTU C6", -40), ("ARVISANTU EXT", -44), ("ARVISANTU", -70)], "ARVISANTU C6"),
    ([("ARVISANTU", -38), ("ARVISANTU EXT", -44)], "ARVISANTU"),                              # C6 out of range
    ([("ARVISANTU C6", -50), ("ARVISANTU EXT", -50)], "ARVISANTU C6"),                         # a tie: the more recent
    ([("Neighbour 5G", -20), ("ARVISANTU EXT", -80)], "ARVISANTU EXT"),                        # strong but not saved: ignored
    ([("Neighbour 5G", -20)], None),                                                           # none saved in range: away
    ([], None),
])
def test_three_networks_in_one_home(bench, seen, want):
    i, _ = pick(bench, HOME, seen)
    assert (HOME[i][0] if i is not None else None) == want


def test_a_network_on_two_access_points_counts_its_strongest(bench):
    seen = [("Mesh", -82), ("Other", -50), ("Mesh", -41)]
    assert pick(bench, [("Other", True), ("Mesh", True)], seen) == (1, -41)


def test_a_refused_or_resting_network_is_skipped_even_when_strongest(bench):
    saved = [("ARVISANTU C6", False), ("ARVISANTU EXT", True), ("ARVISANTU", True)]
    assert pick(bench, saved, [("ARVISANTU C6", -30), ("ARVISANTU EXT", -60), ("ARVISANTU", -75)]) == (1, -60)
    assert pick(bench, [("Only", False)], [("Only", -30)]) == (None, None)


def numbers(bench, line):
    return [int(x) for x in subprocess.run([str(bench)], input=line + "\n", capture_output=True, text=True, timeout=30).stdout.split()]


def test_a_network_that_lets_nobody_in_rests_and_longer_each_time(bench):
    """D-66: an extender that hangs is still in the air. Three joins in vain, whatever the reason, and another saved one gets its turn."""
    rest = lambda *a: numbers(bench, "rest %d %d %d" % a)[0] // 60000  # noqa: E731
    assert [rest(f, 0, True) for f in (1, 2, 3, 9)] == [0, 0, 5, 5]
    assert [rest(3, r, True) for r in range(7)] == [5, 10, 20, 40, 60, 60, 60]
    assert rest(3, 255, True) == 60
    assert [rest(f, 0, False) for f in (3, 200)] == [0, 0], "with nowhere else to go it is tried again and again"


def test_another_network_counts_only_when_it_is_really_there(bench):
    known = lambda *u: ",".join(f"{n.encode().hex()}:{x}:0:0:0:0" for n, x in zip(("EXT", "HOME"), u))  # noqa: E731
    near = lambda k, seen, cur: numbers(bench, f"near {k} {spec(seen)} {cur}")[0]  # noqa: E731
    assert near(known(1, 1), [("EXT", -45), ("HOME", -60)], 0) == 1
    assert near(known(1, 1), [("EXT", -45)], 0) == 0, "out of range"
    assert near(known(1, 1), [("EXT", -45), ("HOME", -90)], 0) == 0, "too weak to work with"
    assert near(known(1, 0), [("EXT", -45), ("HOME", -60)], 0) == 0, "that one rests itself"


def test_names_match_exactly(bench):
    """Not by prefix, not ignoring case: "ARVISANTU" is not "ARVISANTU EXT" or "arvisantu"."""
    assert pick(bench, [("ARVISANTU", True)], [("ARVISANTU EXT", -30), ("arvisantu", -30)]) == (None, None)
    assert pick(bench, [("ARVISANTU EXT", True)], [("ARVISANTU", -30)]) == (None, None)


def test_names_with_spaces_unicode_and_32_bytes(bench):
    names = ["Café Wi‑Fi", "x" * 32, "a b  c"]
    saved = [(n, True) for n in names]
    for k, n in enumerate(names):
        seen = [(m, -80) for m in names if m != n] + [(n, -30)]
        assert pick(bench, saved, seen) == (k, -30), n


def test_the_board_model_chooses_as_the_firmware_does(bench):
    """BoardSim.net_search() against the header, on random homes: the dashboard tests
    stand on the model, so a model that chose differently would hide a bug."""
    from support.board_sim import BoardSim
    rng = random.Random(4826)
    pool = ["ARVISANTU C6", "ARVISANTU EXT", "ARVISANTU", "Hometown", "Bangalore", "Cafe"]
    lines, cases = [], []
    for _ in range(500):
        names = rng.sample(pool, rng.randint(1, 5))
        refused = {n for n in names if rng.random() < 0.2}
        air = {n: rng.choice(range(-90, -30, 3)) for n in rng.sample(pool, rng.randint(0, len(pool)))}
        saved = [(n, n not in refused) for n in names]
        lines.append(f"pick {spec(saved)} {spec(list(air.items()))}")
        cases.append((names, refused, air))
    out = subprocess.run([str(bench)], input="\n".join(lines) + "\n", capture_output=True, text=True,
                         timeout=60).stdout.splitlines()
    for (names, refused, air), got in zip(cases, out):
        i = int(got.split()[0])
        s = BoardSim(pin="")
        s.nets = [{"ssid": n, "password": "p", "proven": True, "static": False, "refused": n in refused} for n in names]
        s.join_succeeds = set(names)
        s.air = dict(air)
        assert s.net_search() == (names[i] if i >= 0 else None), (names, refused, air)
    # D-02: what the board remembers too - the model must choose and move as the header does.
    lines, cases = [], []
    for _ in range(1500):
        known, seen = random_home(rng)
        air = {}
        for n, r in seen:
            air[n] = max(r, air.get(n, -1000))                 # the model holds one reading per name
        seen = list(air.items())
        cur = rng.randrange(len(known))
        here, owner = rng.choice([0, 299, 300, 900]), rng.random() < 0.2
        lines += [f"choose {kspec(known)} {spec(seen)}", f"move {kspec(known)} {spec(seen)} {cur} {here * 1000} {int(owner)}"]
        cases.append((known, air, cur, here, owner))
    got = ask(bench, lines)
    for n, (known, air, cur, here, owner) in enumerate(cases):
        s = BoardSim(pin="")
        s.nets = [{"ssid": k[0], "password": "p", "proven": True, "static": False, "refused": not k[1],
                   "subnet": k[2], "used": k[3], "computer": k[4], "tried": k[5], "pw_refused": k[6],
                   "gw": k[7] if len(k) > 7 else 0} for k in known]
        s.air = dict(air)
        c, m = got[2 * n], got[2 * n + 1]
        assert s.net_choose() == ((c[0], c[1]) if c[0] >= 0 else (None, "")), ("choose", known, air)
        s.sta.update(phase="online", ssid=known[cur][0])
        want = (known[m[0]][0], m[1].replace(" ", "_")) if m[0] >= 0 else (None, "")
        assert s.net_move(here, owner) == want, ("move", known, air, cur, here, owner)


# ---- D-02: the network your devices use (docs/DECISIONS.md) ---------------------------
# A saved network as the board remembers it: (name, usable, subnet, used, anchor, tried, refused).
# refused: it has worked, but its router refused the saved password since start (D-08).
# subnet 0: never joined. used: a counter, higher is more recent, 0 never.
WORKABLE, LOOK_MS = -85, 300000
WHY = {0: None, 1: "preferred", 2: "strongest", 3: "coming home", 4: "looking"}
EXT, C6, ARV = "ARVISANTU EXT", "ARVISANTU C6", "ARVISANTU"
LAN1, LAN0 = 0xC0A80100, 0xC0A80000         # 192.168.1.0 (EXT and ARVISANTU), 192.168.0.0 (C6)


def kspec(known):
    return ",".join(f"{x[0].encode().hex()}:{int(x[1])}:{x[2]}:{x[3]}:{int(x[4])}:{int(x[5])}:{int(x[6])}"
                    + (f":{x[7]}" if len(x) > 7 and x[7] else "") for x in known) or "-"


def ask(bench, lines):
    out = subprocess.run([str(bench)], input="\n".join(lines) + "\n", capture_output=True, text=True, timeout=60).stdout.split("\n")
    return [(int(l.split()[0]), WHY[int(l.split()[1])]) for l in out if l.strip()]


def choose(bench, known, seen):
    i, why = ask(bench, [f"choose {kspec(known)} {spec(seen)}"])[0]
    return (known[i][0] if i >= 0 else None), why


def move(bench, known, seen, cur, ms_here=0, owner_now=False):
    i, why = ask(bench, [f"move {kspec(known)} {spec(seen)} {cur} {ms_here} {int(owner_now)}"])[0]
    return (known[i][0] if i >= 0 else None), why


def net(name, usable=True, subnet=0, used=0, anchor=False, tried=False, refused=False, gw=0):
    return (name, usable, subnet, used, anchor, tried, refused) + ((gw,) if gw else ())


# The owner's home on 2026-11-06: C6 is another router (192.168.0.x); EXT and ARVISANTU
# are one network (192.168.1.x). The board sat where C6 was stronger.
AIR = [(C6, -48), (EXT, -62), (ARV, -70)]


def test_the_network_you_use_wins_over_a_stronger_one(bench):
    # Nobody has used it yet: D-01, the strongest - C6.
    fresh = [net(C6, subnet=LAN0), net(EXT, subnet=LAN1), net(ARV, subnet=LAN1)]
    assert choose(bench, fresh, AIR) == (C6, "strongest")
    # The Mac and the iPad reached it over EXT: from then on EXT, though C6 is stronger.
    used = [net(C6, subnet=LAN0), net(EXT, subnet=LAN1, used=3), net(ARV, subnet=LAN1)]
    assert choose(bench, used, AIR) == (EXT, "preferred")
    # Used over C6 instead: C6.
    assert choose(bench, [net(C6, subnet=LAN0, used=3), net(EXT, subnet=LAN1)], AIR) == (C6, "preferred")


@pytest.mark.parametrize("ext_rssi, want", [
    (-80, (EXT, "preferred")),             # the owner's extender at the board, 2026-11-07: works, so it wins
    (-85, (EXT, "preferred")),             # exactly workable: still preferred
    (-86, (C6, "strongest")),              # just below: the board stays reachable on the strongest
    (-90, (C6, "strongest")),
    (None, (C6, "strongest")),             # gone
])
def test_a_preferred_network_too_weak_falls_back_to_the_strongest(bench, ext_rssi, want):
    known = [net(C6, subnet=LAN0), net(EXT, subnet=LAN1, used=3)]
    seen = [(C6, -48)] + ([(EXT, ext_rssi)] if ext_rssi is not None else [])
    assert choose(bench, known, seen) == want


def test_one_network_on_two_names_roams_to_the_strongest(bench):
    # Used over EXT; ARVISANTU is the same network (same subnet) and stronger here: ARVISANTU.
    known = [net(C6, subnet=LAN0), net(EXT, subnet=LAN1, used=3), net(ARV, subnet=LAN1)]
    assert choose(bench, known, [(C6, -40), (EXT, -70), (ARV, -55)]) == (ARV, "preferred")
    # A name never joined has no subnet yet: it is only itself, not part of the used network.
    known = [net(C6, subnet=LAN0), net(EXT, subnet=LAN1, used=3), net(ARV)]
    assert choose(bench, known, [(C6, -40), (EXT, -70), (ARV, -55)]) == (EXT, "preferred")
    # The same network on two access points: its strongest counts (D-01 still holds).
    known = [net(C6, subnet=LAN0), net(EXT, subnet=LAN1, used=3)]
    assert choose(bench, known, [(EXT, -80), (C6, -40), (EXT, -60)]) == (EXT, "preferred")


def test_the_paired_computer_anchors_over_a_phone(bench):
    # The phone used it over C6 more recently, but the paired computer is on EXT:
    # screen sharing needs the computer's network, and a phone has the board's own WiFi.
    known = [net(C6, subnet=LAN0, used=9), net(EXT, subnet=LAN1, used=4, anchor=True)]
    assert choose(bench, known, AIR) == (EXT, "preferred")
    # The computer's network gone: the most recent use, C6.
    assert choose(bench, known, [(C6, -50)]) == (C6, "strongest")


def test_the_most_recently_used_wins_without_a_computer(bench):
    known = [net(C6, subnet=LAN0, used=9), net(EXT, subnet=LAN1, used=4)]
    assert choose(bench, known, AIR) == (C6, "preferred")
    known = [net(C6, subnet=LAN0, used=4), net(EXT, subnet=LAN1, used=9)]
    assert choose(bench, known, AIR) == (EXT, "preferred")
    # A refused or resting network never wins, preferred or not.
    known = [net(C6, subnet=LAN0), net(EXT, usable=False, subnet=LAN1, used=9)]
    assert choose(bench, known, AIR) == (C6, "strongest")


def test_a_board_nobody_uses_looks_for_its_people(bench):
    known = [net(C6, subnet=LAN0), net(EXT, subnet=LAN1), net(ARV, subnet=LAN1)]
    # On C6 (strongest) and nobody came: not before 5 minutes...
    assert move(bench, known, AIR, 0, LOOK_MS - 1) == (None, None)
    # ...then it looks on the strongest other network it has not tried.
    assert move(bench, known, AIR, 0, LOOK_MS) == (EXT, "looking")
    # Not on a network of the same subnet as the one it is on (ARVISANTU is EXT's).
    known = [net(C6, subnet=LAN0, tried=True), net(EXT, subnet=LAN1), net(ARV, subnet=LAN1)]
    assert move(bench, known, AIR, 1, LOOK_MS) == (None, None)
    # Every other tried already: it settles where it is.
    known = [net(C6, subnet=LAN0), net(EXT, subnet=LAN1, tried=True)]
    assert move(bench, known, AIR, 0, LOOK_MS * 10) == (None, None)
    # Someone used it here, or someone is here now: it stays.
    assert move(bench, [net(C6, subnet=LAN0, used=1), net(EXT, subnet=LAN1)], AIR, 0, LOOK_MS) == (None, None)
    assert move(bench, [net(C6, subnet=LAN0), net(EXT, subnet=LAN1)], AIR, 0, LOOK_MS, owner_now=True) == (None, None)
    # Off a network it tried in vain, choosing again leaves it out while another is in range.
    known = [net(C6, subnet=LAN0, tried=True), net(EXT, subnet=LAN1)]
    assert choose(bench, known, AIR) == (EXT, "strongest")
    assert choose(bench, known, [(C6, -40)]) == (C6, "strongest")      # all that is left: taken anyway


def test_it_comes_home_but_never_away_from_someone_using_it(bench):
    known = [net(C6, subnet=LAN0), net(EXT, subnet=LAN1, used=5)]
    # On C6 because EXT was down; EXT is back and workable: home.
    assert move(bench, known, AIR, 0) == (EXT, "coming home")
    # EXT back but too weak to hold: stays.
    assert move(bench, known, [(C6, -48), (EXT, -88)], 0) == (None, None)
    # The owner's home measured on 2026-11-07: C6 at -36, the extender at -80 - home.
    assert move(bench, known, [(C6, -36), (EXT, -80)], 0) == (EXT, "coming home")
    # Someone is using it on C6 right now: stays, whatever the preference.
    assert move(bench, known, AIR, 0, owner_now=True) == (None, None)
    # Already home (or on the same network under another name): stays.
    assert move(bench, known, AIR, 1) == (None, None)
    assert move(bench, known + [net(ARV, subnet=LAN1)], AIR, 2) == (None, None)


def test_a_changed_password_never_pulls_it_off_a_working_network(bench):
    # EXT is preferred, but its router stopped taking the saved password (changed?).
    known = [net(C6, subnet=LAN0), net(EXT, subnet=LAN1, used=5, refused=True)]
    # On C6 meanwhile: it never leaves a working network to try EXT again...
    assert move(bench, known, AIR, 0) == (None, None)
    assert ask(bench, [f"look {kspec(known)} 0 0"])[0][0] == 0       # ...nor scans for it
    # Off any network: the others first, even when the changed one is the strongest...
    assert choose(bench, known, AIR) == (C6, "strongest")
    assert choose(bench, known, [(EXT, -40), (C6, -66)]) == (C6, "strongest")
    # ...EXT only when nothing else is in range (the router may have misreported).
    assert choose(bench, known, [(EXT, -50)]) == (EXT, "strongest")
    # A router and its extender: the extender still taking the password is home.
    known = [net(C6, subnet=LAN0), net(EXT, subnet=LAN1, used=5, refused=True), net(ARV, subnet=LAN1)]
    assert move(bench, known, AIR, 0) == (ARV, "coming home")
    # The password entered again (or a join that works): home as before.
    known = [net(C6, subnet=LAN0), net(EXT, subnet=LAN1, used=5)]
    assert move(bench, known, AIR, 0) == (EXT, "coming home")


def test_an_updated_board_stays_on_the_network_it_was_on(bench):
    """D-09: from before D-02 no network is marked used; the one the board was last on
    (the old firmware kept it first) is seeded, so the restart after an update does
    not hop to a stronger router nobody uses."""
    def seed(known):
        return ask(bench, [f"seed {kspec(known)}"])[0][0]
    upgraded = [net(EXT, subnet=LAN1), net(C6, subnet=LAN0), net(ARV, subnet=LAN1)]
    assert seed(upgraded) == 0
    # ...and with that seed, the choice after the restart is EXT, not the stronger C6.
    seeded = [net(EXT, subnet=LAN1, used=1), net(C6, subnet=LAN0), net(ARV, subnet=LAN1)]
    assert choose(bench, seeded, [(C6, -36), (EXT, -70)]) == (EXT, "preferred")
    assert seed(seeded) == -1                                  # history already: nothing to seed
    assert seed([net(EXT, anchor=True), net(C6)]) == -1
    assert seed([net(EXT, usable=False), net(C6)]) == -1       # the first one refused: no guess
    assert seed([]) == -1


ROAM_BELOW, ROAM_GAIN = -70, 10


def oracle_roam(k, seen, cur, cur_rssi, owner):
    """D-10 in words: off a weak access point (< -70) to one of the same network (same
    name or subnet) at least 10 dB stronger, never while an owner device is on it."""
    if owner or cur_rssi >= ROAM_BELOW:
        return None
    c = [(strongest(k[i][0], seen), -i) for i in range(len(k))
         if k[i][1] and not k[i][6] and same(k, i, cur) and strongest(k[i][0], seen) is not None]
    if not c or max(c)[0] < cur_rssi + ROAM_GAIN:
        return None
    return -max(c)[1]


def roam(bench, known, seen, cur, cur_rssi, owner=False):
    i = ask(bench, [f"roam {kspec(known)} {spec(seen)} {cur} {cur_rssi} {int(owner)}"])[0][0]
    return known[i][0] if i >= 0 else None


def test_it_roams_within_one_network_and_never_between_networks(bench):
    """D-10: strength decides between access points of one network only."""
    home = [net(EXT, subnet=LAN1, used=3), net(ARV, subnet=LAN1), net(C6, subnet=LAN0)]
    # On ARVISANTU at -80 (the far router), the extender EXT at -45: same network - roam.
    assert roam(bench, home, [(ARV, -80), (EXT, -45), (C6, -30)], 1, -80) == EXT
    # C6 is far stronger but another network: never a reason to roam.
    assert roam(bench, home, [(ARV, -80), (C6, -30)], 1, -80) is None
    # One name on two access points (a mesh): the same name, much stronger elsewhere -
    # rejoin it (the join then takes the strongest access point).
    assert roam(bench, home, [(EXT, -82), (EXT, -50)], 0, -82) == EXT
    # Not weak enough to bother, or not a big enough gain: stays (no ping-pong).
    assert roam(bench, home, [(ARV, -68), (EXT, -40)], 1, -68) is None
    assert roam(bench, home, [(ARV, -75), (EXT, -66)], 1, -75) is None
    assert roam(bench, home, [(ARV, -75), (EXT, -65)], 1, -75) == EXT
    # Someone using it right on its network now: never.
    assert roam(bench, home, [(ARV, -80), (EXT, -45)], 1, -80, owner=True) is None
    # A member refusing its password is no place to roam to.
    home2 = [net(EXT, subnet=LAN1, refused=True), net(ARV, subnet=LAN1, used=3)]
    assert roam(bench, home2, [(ARV, -80), (EXT, -45)], 1, -80) is None
    # A weak access point is a reason to look (scan); a good one is not.
    assert ask(bench, [f"look {kspec(home)} 1 0 -80"])[0][0] == 1
    assert ask(bench, [f"look {kspec([net(EXT, subnet=LAN1, used=3)])} 0 0 -60"])[0][0] == 0


def test_random_homes_roam_by_the_written_rule(bench):
    rng = random.Random(1107)
    cases = []
    for _ in range(3000):
        known, seen = random_home(rng)
        cur = rng.randrange(len(known))
        cases.append((known, seen, cur, rng.choice(range(-92, -40, 2)), rng.random() < 0.2))
    got = ask(bench, [f"roam {kspec(k)} {spec(s_)} {c} {r} {int(o)}" for k, s_, c, r, o in cases])
    for (k, s_, c, r, o), g in zip(cases, got):
        assert (None if g[0] < 0 else g[0]) == oracle_roam(k, s_, c, r, o), (k, s_, c, r, o)


# The written rules (docs/DECISIONS.md D-02), implemented again here from the words,
# not from the header - the two must agree on any home.
def oracle_preferred(k):
    users = [i for i, x in enumerate(k) if x[3] or x[4]]
    if not users:
        return None
    return max(users, key=lambda i: (k[i][4], k[i][3], -i))


def same(k, a, b):
    """D-16: one subnet and one router (a router not learned yet does not split it)."""
    if a == b:
        return True
    if not k[a][2] or k[a][2] != k[b][2]:
        return False
    ga, gb = (k[a][7] if len(k[a]) > 7 else 0), (k[b][7] if len(k[b]) > 7 else 0)
    return not ga or not gb or ga == gb


def strongest(name, seen):
    r = [v for n, v in seen if n == name]
    return max(r) if r else None


def oracle_best_of(k, p, seen):
    c = [(strongest(k[i][0], seen), -i) for i in range(len(k))
         if k[i][1] and not k[i][6] and same(k, i, p) and strongest(k[i][0], seen) is not None]
    return (-max(c)[1], max(c)[0]) if c else (None, None)


def oracle_choose(k, seen):
    p = oracle_preferred(k)
    if p is not None:
        i, r = oracle_best_of(k, p, seen)
        if i is not None and r >= WORKABLE:
            return i, "preferred"
    for allow_tried in (False, True):
        c = [(strongest(k[i][0], seen), -i) for i in range(len(k))
             if k[i][1] and (allow_tried or (not k[i][5] and not k[i][6])) and strongest(k[i][0], seen) is not None]
        if c:
            return -max(c)[1], "strongest"
    return None, None


def oracle_move(k, seen, cur, ms, owner):
    if owner:
        return None, None
    p = oracle_preferred(k)
    if p is not None and not same(k, cur, p):
        i, r = oracle_best_of(k, p, seen)
        if i is not None and r >= WORKABLE:
            return i, "coming home"
    if p is not None:                                  # D-15: the preferred one away
        cur_last = max((x[3] for i, x in enumerate(k) if same(k, i, cur)), default=0)
        homes = [i for i, x in enumerate(k) if x[3] and x[3] > cur_last and not same(k, i, p) and not same(k, i, cur)]
        for h in sorted(homes, key=lambda i: -k[i][3]):
            i, r = oracle_best_of(k, h, seen)
            if i is not None and r >= WORKABLE:
                return i, "coming home"
    if any((x[3] or x[4]) and same(k, i, cur) for i, x in enumerate(k)) or ms < LOOK_MS:
        return None, None
    c = [(strongest(k[i][0], seen), -i) for i in range(len(k))
         if k[i][1] and not k[i][5] and not k[i][6] and not same(k, i, cur) and strongest(k[i][0], seen) is not None]
    return (-max(c)[1], "looking") if c else (None, None)


def oracle_look(k, cur, ms):
    p = oracle_preferred(k)
    if p is not None and not same(k, cur, p) and any(k[i][1] and not k[i][6] and same(k, i, p) for i in range(len(k))):
        return True
    if p is not None and not same(k, cur, p):          # D-15: a more recently used one may be near
        cur_last = max((x[3] for i, x in enumerate(k) if same(k, i, cur)), default=0)
        if any(x[1] and not x[6] and x[3] > cur_last and not same(k, i, p) and not same(k, i, cur) for i, x in enumerate(k)):
            return True
    if any((x[3] or x[4]) and same(k, i, cur) for i, x in enumerate(k)) or ms < LOOK_MS:
        return False
    return any(k[i][1] and not k[i][5] and not k[i][6] and not same(k, i, cur) for i in range(len(k)))


def test_it_scans_only_when_there_is_something_to_decide(bench):
    def look(known, cur, ms):
        return ask(bench, [f"look {kspec(known)} {cur} {ms}"])[0][0] == 1
    fresh = [net(C6, subnet=LAN0), net(EXT, subnet=LAN1)]
    assert not look(fresh, 0, LOOK_MS - 1)                      # nobody yet, but not 5 minutes
    assert look(fresh, 0, LOOK_MS)                              # 5 minutes, EXT not tried
    assert not look([net(C6, subnet=LAN0), net(EXT, subnet=LAN1, tried=True)], 0, LOOK_MS * 9)   # all tried: no more scans
    assert not look([net(C6, subnet=LAN0, used=2), net(EXT, subnet=LAN1)], 0, LOOK_MS * 9)       # home: no scans
    assert look([net(C6, subnet=LAN0), net(EXT, subnet=LAN1, used=2)], 0, 0)                     # away: watch for home
    rng = random.Random(611)
    cases = []
    for _ in range(3000):
        known, _ = random_home(rng)
        cases.append((known, rng.randrange(len(known)), rng.choice([0, LOOK_MS - 1, LOOK_MS, LOOK_MS * 4])))
    got = ask(bench, [f"look {kspec(k)} {c} {m}" for k, c, m in cases])
    for (k, c, m), g in zip(cases, got):
        assert (g[0] == 1) == oracle_look(k, c, m), (k, c, m)


def random_home(rng):
    pool = [C6, EXT, ARV, "Hometown", "Office", "Cafe", "Phone hotspot"]
    names = rng.sample(pool, rng.randint(1, 5))
    subnets = [0, LAN0, LAN1, 0x0A000000]
    known = []
    for n in names:
        known.append(net(n, rng.random() > 0.15, rng.choice(subnets), rng.choice([0, 0, 0, 1, 2, 3, 7]),
                         rng.random() < 0.15, rng.random() < 0.2, rng.random() < 0.15,
                         gw=rng.choice([0, 0, 11, 22])))          # D-16: router unknown, or one of two
    seen = []
    for n in rng.sample(pool, rng.randint(0, len(pool))):
        for _ in range(rng.choice([1, 1, 1, 2])):          # some on two access points
            seen.append((n, rng.choice(range(-92, -30, 2))))
    return known, seen


def test_random_homes_against_the_written_rules(bench):
    rng = random.Random(20261106)
    cases, lines = [], []
    for _ in range(4000):
        known, seen = random_home(rng)
        cur = rng.randrange(len(known))
        ms, owner = rng.choice([0, LOOK_MS - 1, LOOK_MS, LOOK_MS * 3]), rng.random() < 0.2
        cases.append((known, seen, cur, ms, owner))
        lines += [f"choose {kspec(known)} {spec(seen)}", f"move {kspec(known)} {spec(seen)} {cur} {ms} {int(owner)}"]
    got = ask(bench, lines)
    for n, (known, seen, cur, ms, owner) in enumerate(cases):
        c, m = got[2 * n], got[2 * n + 1]
        c = (None if c[0] < 0 else c[0], c[1])
        m = (None if m[0] < 0 else m[0], m[1])
        assert c == oracle_choose(known, seen), ("choose", known, seen)
        assert m == oracle_move(known, seen, cur, ms, owner), ("move", known, seen, cur, ms, owner)


MUTATIONS = [   # a planted bug each; the tests above must catch every one
    ("if (i >= 0 && r >= NET_WORKABLE) { if (why) *why = NET_PREFERRED; return i; }",
     "if (i >= 0) { if (why) *why = NET_PREFERRED; return i; }"),                 # preferred however weak
    ("(k[i].anchor && !k[p].anchor) ||", ""),
    ("if (!k[i].usable || k[i].refused || !netSameNet(k, i, cur)) continue;\n        int r = netStrongestSeen(k[i], seen, nSeen);\n        if (r > bestRssi) { best = i; bestRssi = r; }\n    }\n    return (best",
     "if (!k[i].usable || k[i].refused) continue;\n        int r = netStrongestSeen(k[i], seen, nSeen);\n        if (r > bestRssi) { best = i; bestRssi = r; }\n    }\n    return (best"),  # roams to another network
    ("return (best >= 0 && bestRssi >= curRssi + NET_ROAM_GAIN) ? best : -1;", "return (best >= 0 && bestRssi > curRssi) ? best : -1;"),   # ping-pong
    ("if (!k[i].usable || k[i].refused || !netSameNet(k, i, p)) continue;",
     "if (!k[i].usable || !netSameNet(k, i, p)) continue;"),                       # comes home to a changed password
    ("(pass == 1 || (!k[i].tried && !k[i].refused))", "(pass == 1 || !k[i].tried)"),   # a changed password first                                       # the computer does not anchor
    ("if (!k[a].net || k[a].net != k[b].net) return false;", "if (!k[a].net) return false;"),  # subnet ignored
    ("return !k[a].gw || !k[b].gw || k[a].gw == k[b].gw;", "return true;"),          # D-16: router ignored     # no roaming within a network
    ("if (cur < 0 || cur >= n || ownerHereNow) return -1;", "if (cur < 0 || cur >= n) return -1;"),   # moves away from a user
    ("if (curUsed || msHere < NET_LOOK_MS) return -1;", "if (curUsed) return -1;"),                 # looks at once
    ("if (k[i].usable && !k[i].tried && !k[i].refused && !netSameNet(k, i, cur)) return true;",
     "if (k[i].usable && !k[i].refused && !netSameNet(k, i, cur)) return true;"),  # scans forever once all tried
    ("if (!k[i].usable || k[i].tried || k[i].refused || netSameNet(k, i, cur)) continue;",
     "if (!k[i].usable || k[i].refused || netSameNet(k, i, cur)) continue;"),                       # looks in circles
    ("seen[k].rssi > bestRssi) {", "seen[k].rssi >= bestRssi) {"),                    # a tie goes to the older
    ("if (!saved[i].usable || !saved[i].ssid) continue;", "if (!saved[i].ssid) continue;"),   # refused not skipped
    ("seen[k].rssi > bestRssi) {", "(best < 0 || seen[k].rssi < bestRssi)) {"),       # the weakest wins
    ("if (!k[i].used || k[i].used <= curLast || netSameNet(k, i, p) || netSameNet(k, i, cur)) continue;",
     "if (!k[i].used || netSameNet(k, i, p) || netSameNet(k, i, cur)) continue;"),     # D-15: toward an older one too
    ("if (hAt >= 0) { if (why) *why = NET_COMING_HOME; return hAt; }", ""),           # D-15: the hotspot case stays put
    ("if (at >= 0 && r >= NET_WORKABLE) { h = i; hAt = at; }", "if (at >= 0) { h = i; hAt = at; }"),   # D-15: too weak counts
    ("if (k[i].usable && !k[i].refused && k[i].used > curLast && !netSameNet(k, i, p) && !netSameNet(k, i, cur)) return true;",
     ";"),                                                                             # D-15: never scans for it
]


@pytest.mark.parametrize("old, new", MUTATIONS)
def test_every_planted_bug_is_caught(bench, tmp_path, old, new):
    src = LOGIC.read_text(encoding="utf-8")
    assert src.count(old) == 1, old
    mutant = tmp_path / "net_logic.h"
    mutant.write_text(src.replace(old, new), encoding="utf-8")
    exe = firmware.build_host(f"net_bench_{abs(hash(new))}", HERE / "net_bench.cpp", extra_inputs=[mutant],
                              flags=("-std=c++17", "-O2", f'-DNET_LOGIC="{mutant}"'))
    caught = 0
    d02 = [(test_it_roams_within_one_network_and_never_between_networks, ()), (test_a_changed_password_never_pulls_it_off_a_working_network, ()), (test_it_scans_only_when_there_is_something_to_decide, ()), (test_the_network_you_use_wins_over_a_stronger_one, ()),
           (test_one_network_on_two_names_roams_to_the_strongest, ()), (test_the_paired_computer_anchors_over_a_phone, ()),
           (test_a_board_nobody_uses_looks_for_its_people, ()), (test_it_comes_home_but_never_away_from_someone_using_it, ()),
           (test_with_the_preferred_network_away_the_one_used_last_is_home, ()),
           (test_two_homes_on_one_default_subnet_are_two_networks, ())] + [
           (test_a_preferred_network_too_weak_falls_back_to_the_strongest, a) for a in [(-90, (C6, "strongest"))]]
    checks = d02 + [(test_three_networks_in_one_home, c) for c in [
        ([("ARVISANTU C6", -61), ("ARVISANTU EXT", -44), ("ARVISANTU", -70)], "ARVISANTU EXT"),
        ([("ARVISANTU C6", -50), ("ARVISANTU EXT", -50)], "ARVISANTU C6")]] + [
        (test_a_refused_or_resting_network_is_skipped_even_when_strongest, ()),
        (test_a_network_on_two_access_points_counts_its_strongest, ())]
    for f, args in checks:
        try:
            f(exe, *args)
        except AssertionError:
            caught += 1
    assert caught, f"the planted bug {new!r} went unnoticed"


# ---- D-14: which saved network an address is on ---------------------------------------------
SUB_C6, SUB_ARV, SUB_EXT = "192.168.0.0/255.255.255.0", "192.168.1.0/255.255.255.0", "192.168.0.0/255.255.255.0"


def net_for(bench, ip, current, nets):
    r = subprocess.run([str(bench)], input=f"netfor {ip} {current} {','.join(nets) or '-'}\n",
                       capture_output=True, text=True, timeout=30)
    return int(r.stdout.split()[0])


@pytest.mark.parametrize("ip, want", [
    ("192.168.0.248", 0),          # the Mac on ARVISANTU C6
    ("192.168.1.105", 1),          # the Mac on ARVISANTU, the router behind it
    ("192.168.2.7", -1),           # a network the board has never been on
    ("10.0.0.5", -1),
])
def test_an_address_is_on_the_saved_network_whose_subnet_holds_it(bench, ip, want):
    assert net_for(bench, ip, -1, [SUB_C6, SUB_ARV]) == want


def test_a_mask_is_never_guessed(bench):
    """192.168.1.11 is not on 192.168.0.0 just because a /23 would say so; and a network
    saved before masks were recorded (mask 0) matches nothing until joined again."""
    assert net_for(bench, "192.168.1.11", -1, ["192.168.0.0/255.255.255.0"]) == -1
    assert net_for(bench, "192.168.0.9", -1, ["192.168.0.0/0.0.0.0"]) == -1
    assert net_for(bench, "192.168.1.11", -1, ["192.168.0.0/255.255.254.0"]) == 0, "the router's own /23 does hold it"


def test_a_router_and_its_extender_on_one_subnet_prefer_the_current_one(bench):
    assert net_for(bench, "192.168.0.50", -1, [SUB_C6, SUB_EXT]) == 0
    assert net_for(bench, "192.168.0.50", 1, [SUB_C6, SUB_EXT]) == 1


def test_with_the_preferred_network_away_the_one_used_last_is_home(bench):
    """D-15. The owner brought the board to a hotspot (now the computer's network), then
    switched it off and went home to ARVISANTU; the board fell back to C6, the louder
    network of the home, which the owner's computer on ARVISANTU cannot reach (seen on
    09F7C8, 2026-11-23). ARVISANTU was used after C6: it is home until the hotspot is back."""
    HOT = "HIDFI-SIM-B"
    known = [net(HOT, subnet=0x0A000000, used=9, anchor=True), net(C6, subnet=LAN0, used=4), net(ARV, subnet=LAN1, used=7)]
    assert move(bench, known, AIR, 1, 0) == (ARV, "coming home"), "at once: nothing to wait for"
    # never away from someone using the board right there
    assert move(bench, known, AIR, 1, LOOK_MS, owner_now=True) == (None, None)
    # only toward a network used MORE recently than the one it is on
    known_c6_last = [net(HOT, subnet=0x0A000000, used=9, anchor=True), net(C6, subnet=LAN0, used=7), net(ARV, subnet=LAN1, used=4)]
    assert move(bench, known_c6_last, AIR, 1, LOOK_MS * 9) == (None, None)
    # the one used last must be in range and workable; otherwise the next most recent
    assert move(bench, known, [(C6, -48)], 1, LOOK_MS) == (None, None)
    assert move(bench, known, [(C6, -48), (ARV, -90)], 1, 0) == (None, None), "seen, but too weak to work"
    known3 = known + [net(EXT, subnet=0x0A010000, used=6)]
    assert move(bench, known3, [(C6, -48), (EXT, -60)], 1, 0) == (EXT, "coming home")
    # and it scans for it - also when the preferred one is resting after failed joins
    # (not usable: on the board that stopped every scan, so nothing was ever decided)
    resting = [net(HOT, usable=False, subnet=0x0A000000, used=9, anchor=True), net(C6, subnet=LAN0, used=4),
               net(ARV, subnet=LAN1, used=7)]
    assert ask(bench, [f"look {kspec(resting)} 1 0"])[0][0] == 1
    resting_c6_last = [net(HOT, usable=False, subnet=0x0A000000, used=9, anchor=True), net(C6, subnet=LAN0, used=7),
                       net(ARV, subnet=LAN1, used=4)]
    assert ask(bench, [f"look {kspec(resting_c6_last)} 1 0"])[0][0] == 0, "on the most recent one: nothing to decide"
    # the preferred network back in range wins over all of it
    assert move(bench, known, AIR + [(HOT, -50)], 1, 0) == (HOT, "coming home")
    # an extender of the network it is on is the same network: no hop between them
    same = [net(HOT, subnet=0x0A000000, used=9, anchor=True), net(ARV, subnet=LAN1, used=4), net(EXT, subnet=LAN1, used=7)]
    assert move(bench, same, AIR, 1, 0) == (None, None)


def test_two_homes_on_one_default_subnet_are_two_networks(bench):
    """D-16. The owner's hometown extender C6 and his Bangalore router ACT are both
    192.168.0.x (seen 2026-11-25): one subnet, two routers - two networks. A router and its
    extender share the router, so they stay one; a router not learned yet splits nothing."""
    ACT, R1, R2 = "ACT102704289533", 1111, 2222
    # In Bangalore, on ACT, asked for C6: C6 is not "the network it is already on"
    k = [net(ACT, subnet=LAN0, used=9, anchor=True, gw=R2), net(C6, subnet=LAN0, used=4, gw=R1)]
    assert not same(k, 0, 1)
    # the preferred ACT away and C6 in sight: it is a different network, so coming home to
    # the one used most recently (D-15) can go there - before D-16 it never could
    assert move(bench, k, [(C6, -50)], 1, 0) == (None, None), "C6 is where it is: nothing to do"
    assert move(bench, k, [(ACT, -60), (C6, -50)], 1, 0) == (ACT, "coming home"), \
        "on C6, the preferred ACT in sight: home is ACT - before D-16 it counted as already there"
    # a router and its extender: one router, one network - no hop between their names
    ext = [net(ARV, subnet=LAN1, used=9, anchor=True, gw=R1), net(EXT, subnet=LAN1, used=4, gw=R1)]
    assert move(bench, ext, AIR, 1, 0) == (None, None)
    # a network saved before D-16 (router not learned) keeps the old meaning
    old = [net(ACT, subnet=LAN0, used=9, anchor=True, gw=R2), net(C6, subnet=LAN0, used=4)]
    assert move(bench, old, [(ACT, -60), (C6, -50)], 1, 0) == (None, None)


def netcomp(bench, ip, current, nets, rt, on_link):
    spec = ",".join(f"{n}/{m}/{r}" for n, m, r in nets) or "-"
    r = subprocess.run([str(bench)], input=f"netcomp {ip} {current} {spec} {rt} {1 if on_link else 0}\n",
                       capture_output=True, text=True, timeout=30)
    return int(r.stdout.strip())


M24 = "255.255.255.0"
R_ACT, R_ARV = 2_000_000_011, 3_000_000_022


def test_a_computer_at_home_is_never_named_after_the_other_homes_network(bench):
    """D-33, seen 2026-12-13: at the hometown the Mac (192.168.0.248, router ARVISANTU) was called
    "on ACT102704289533" - ACT, in Bangalore, is 192.168.0.x too - and the board offered to move there."""
    saved = [("192.168.0.0", M24, R_ACT), ("192.168.1.0", M24, R_ARV), ("192.168.0.0", M24, R_ARV)]
    # board on ARVISANTU_EXT (1); the Mac sends its own router: the hometown's 192.168.0.x network
    assert netcomp(bench, "192.168.0.248", 1, saved, R_ARV, False) == 2
    # the same subnet, a router the board never saw (a new home): no name, nowhere to move
    assert netcomp(bench, "192.168.0.248", 1, saved, 4_444, False) == -1
    # an older Companion that sends no router: never a guess from the subnet
    assert netcomp(bench, "192.168.0.248", 1, saved, 0, False) == -1
    # in Bangalore, the Mac behind ACT's router: ACT
    assert netcomp(bench, "192.168.0.31", 2, saved, R_ACT, False) == 0


def test_a_computer_right_on_the_boards_network_is_on_it(bench):
    saved = [("192.168.0.0", M24, R_ACT), ("192.168.1.0", M24, 0)]
    assert netcomp(bench, "192.168.1.50", 1, saved, 0, True) == 1, "on-link needs no router"
    assert netcomp(bench, "192.168.1.50", 1, saved, R_ARV, False) == -1, "router not learned: not sure"


def test_a_router_and_its_extender_share_the_router(bench):
    # ARVISANTU and ARVISANTU_EXT on one subnet behind one router: the current one wins, then the first
    saved = [("192.168.1.0", M24, R_ARV), ("192.168.1.0", M24, R_ARV)]
    assert netcomp(bench, "192.168.1.9", 1, saved, R_ARV, False) == 1
    assert netcomp(bench, "192.168.1.9", -1, saved, R_ARV, False) == 0


def test_many_subnets_never_name_a_network_the_computer_is_not_behind(bench):
    """D-33, simulated at scale: 20,000 random homes - up to eight saved networks drawn from a few
    subnets (so they collide, as 192.168.0.x does from home to home), routers known, unknown or
    shared (a router and its extender), the computer anywhere, an older Companion with no router.
    The firmware's own netForComputer must keep the guarantees, whatever the mix:
      - a named network holds the computer's address AND has its router - or the computer is
        right on the board's network and it is the board's current one
      - no router sent and not on the board's network: unknown, never a guess
      - when exactly one saved network has the subnet and the router, that one is named"""
    import random
    rnd = random.Random(20261216)
    SUBNETS = [("192.168.0.0", "255.255.255.0"), ("192.168.1.0", "255.255.255.0"), ("10.0.0.0", "255.255.255.0"),
               ("172.16.0.0", "255.255.0.0"), ("192.168.0.0", "255.255.254.0")]
    ROUTERS = [0, 11, 22, 33, 44]
    ip_int = lambda s: int.from_bytes(bytes(map(int, s.split("."))), "big")
    cases, lines = [], []
    for _ in range(20000):
        nets = [(*rnd.choice(SUBNETS), rnd.choice(ROUTERS)) for _ in range(rnd.randint(0, 8))]
        base = rnd.choice(SUBNETS)[0].split(".")
        ip = ".".join(base[:3] + [str(rnd.randint(1, 254))]) if rnd.random() < 0.8 else f"192.168.{rnd.randint(0, 9)}.{rnd.randint(1, 254)}"
        rt, cur, on = rnd.choice(ROUTERS + [55]), rnd.randint(-1, len(nets) - 1), rnd.random() < 0.2
        cases.append((nets, ip, rt, cur, on))
        spec = ",".join(f"{n}/{m}/{r}" for n, m, r in nets) or "-"
        lines.append(f"netcomp {ip} {cur} {spec} {rt} {1 if on else 0}")
    r = subprocess.run([str(bench)], input="\n".join(lines) + "\n", capture_output=True, text=True, timeout=120)
    got = [int(x) for x in r.stdout.split()]
    assert len(got) == len(cases), (len(got), r.stderr[-300:])
    bad = []
    for (nets, ip, rt, cur, on), k in zip(cases, got):
        holds = lambda i: (ip_int(ip) & ip_int(nets[i][1])) == ip_int(nets[i][0])
        proven = [i for i in range(len(nets)) if holds(i) and rt and nets[i][2] == rt]
        if k >= 0 and not (on and k == cur) and k not in proven:
            bad.append(("named a network it is not behind", nets, ip, rt, cur, on, k))
        if not on and not rt and k != -1:
            bad.append(("guessed without a router", nets, ip, rt, cur, on, k))
        if not (on and 0 <= cur < len(nets)) and len(proven) == 1 and k != proven[0]:
            bad.append(("missed the one proven network", nets, ip, rt, cur, on, k))
    assert not bad, f"{len(bad)} of {len(cases)}: {bad[:3]}"


def test_the_wake_on_lan_packet_is_the_standard_magic_packet(bench):
    """D-35: six 0xFF bytes, then the MAC sixteen times - 102 bytes (AMD's Magic Packet format,
    what every network card that wakes on LAN or WLAN looks for)."""
    mac = "a4c3f0123456"
    r = subprocess.run([str(bench)], input=f"wol {mac}\n", capture_output=True, text=True, timeout=30)
    assert r.stdout.strip() == "ff" * 6 + mac * 16
    assert len(bytes.fromhex(r.stdout.strip())) == 102

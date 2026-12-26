"""Typing and shortcuts on a computer whose keyboard is not US (D-56), with the firmware's own code (support/keys.py).

The situations are those of docs/TEST_PLAN_KEYBOARD.md; support/layouts.py is the computer that reads the reports.
"""
import json
import random
import re

import pytest

from support import keys, layouts, paths
from support.board_sim import ACTIONS
from support.layouts import ALTGR, CAPS, CHARS, SHIFT, SPACE, US, US_USAGE, host, wire

pytestmark = pytest.mark.unit
BUILTIN = layouts.builtin()
FR, FR_MAC, DE = BUILTIN["fr", "windows"], BUILTIN["fr", "mac"], BUILTIN["de", "windows"]
ALL = "".join(CHARS)
# A Russian computer: Cyrillic on the letter keys, so no Latin letter can be typed; shortcuts sit where US has them.
RU = {c: k for c, k in US.items() if not c.isalpha() and c not in "`~[]{};:'\",.<>/?\\|@#$^&"}
RU_CUT = {c: (US_USAGE[c], 0) for c in US_USAGE if c.isalpha() or c.isdigit()}
RUSSIAN = wire(RU, RU_CUT)
MODS = {"CTRL": 0x01, "SHIFT": 0x02, "ALT": 0x04, "GUI": 0x08}


@pytest.fixture(scope="module")
def exe():
    return keys.build()


def one(exe, layout, cmd, os_="windows", **kw):
    return keys.run(exe, [{"_layout": layout, "_name": "Test", "_os": os_, **cmd, **kw}])[0]


# ---- the tables ---------------------------------------------------------------------------------------------
def test_the_known_layouts_are_whole_and_differ_from_us():
    assert len(BUILTIN) > 100
    for (id_, os_), t in BUILTIN.items():
        assert len(t) >= 92 and set("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") <= set(t), (id_, os_)
        assert len({(u, f & 3) for u, f in t.values()}) == len(t), f"{id_} {os_}: one key for two characters"


def test_what_everybody_knows_about_the_layouts():
    """Written down from general knowledge, not from the tables: a swapped column would show here."""
    def key(id_, c, os_="windows"):
        u, f = BUILTIN[id_, os_][c]
        return u, f & 7
    assert key("fr", "a") == (US_USAGE["q"], 0) and key("fr", "z") == (US_USAGE["w"], 0) and key("fr", "m") == (US_USAGE[";"], 0)
    assert key("fr", "1") == (US_USAGE["1"], SHIFT) and key("fr", "@") == (US_USAGE["0"], ALTGR)
    assert key("de", "z") == (US_USAGE["y"], 0) and key("de", "/") == (US_USAGE["7"], SHIFT) and key("de", "@") == (US_USAGE["q"], ALTGR)
    assert key("de", "@", "mac") == (US_USAGE["l"], ALTGR), "a German Mac has @ on L"
    assert key("es", "@") == (US_USAGE["2"], ALTGR) and key("gb", '"') == (US_USAGE["2"], SHIFT) and key("gb", "@") == (US_USAGE["'"], SHIFT)
    assert key("de", "^")[1] & SPACE and key("se", "~")[1] & SPACE, "accent keys wait for Space"
    assert BUILTIN["de", "windows"]["1"][1] & CAPS and not BUILTIN["de", "mac"]["1"][1] & CAPS, "Caps Lock shifts digits on a German PC"


# ---- T1-T3, T10: text ---------------------------------------------------------------------------------------
@pytest.mark.parametrize("caps", [False, True])
def test_every_character_arrives_on_every_known_layout(exe, caps):
    rows = [({"cmd": "kb_layout", "use": i, "_os": o}, {"cmd": "type", "text": "".join(t) + " end", "_os": o, "_keep": True, "_caps": caps}, t)
            for (i, o), t in BUILTIN.items()]
    out = keys.run(exe, [c for r in rows for c in r[:2]])
    for (pick, _, t), r in zip(rows, out[1::2]):
        text, cut = host(t, r["keys"], caps=caps)
        assert text == "".join(t) + " end" and not cut and not r["held"], (pick["use"], pick["_os"])
        assert r["reply"]["skipped"] == 0


def test_the_same_text_typed_directly_and_through_the_queue(exe):
    s = "Zażółć? No: ^~` \"quoted\" {a}@b.fr 100%"
    ascii_only = s.encode("ascii", "ignore").decode()
    queued = one(exe, wire(FR), {"cmd": "type", "text": ascii_only})
    direct = one(exe, wire(FR), {"cmd": "_line", "line": "text " + ascii_only})
    assert host(FR, queued["keys"])[0] == host(FR, direct["keys"])[0] == ascii_only


def test_an_accent_key_never_waits_into_the_next_word(exe):
    for s in ("^", "~a", "a`", "^^", "`e", "~ ~"):
        assert host(DE, one(exe, wire(DE), {"cmd": "type", "text": s})["keys"])[0] == s


def test_what_no_key_makes_is_counted_and_nothing_else_is_typed(exe):
    r = one(exe, RUSSIAN, {"cmd": "type", "text": "ab 12"})
    assert r["reply"]["skipped"] == 2 and host(RU, r["keys"])[0] == " 12"
    assert r["events"][-1]["skipped"] == 2


def test_whole_or_nothing(exe):
    """D-57: what no key makes goes to the Companion as one text; the board must not have typed half of it."""
    r = keys.run(exe, [{"cmd": "type", "text": "caf\u00e9 \u0ba4\u0bae\u0bbf\u0bb4\u0bcd", "whole": True, "enter": True}, {"cmd": "type", "text": "caf\u00e9"},
                       {"cmd": "type", "text": "plain \u2019", "whole": True}, {"cmd": "type", "text": "a", "whole": True, "_layout": RUSSIAN}])
    assert r[0]["reply"]["error"] == "not_whole" and r[0]["reply"]["skipped"] == 6 and r[0]["keys"] == "" and not r[0]["events"]
    assert host(US, r[1]["keys"])[0] == "caf", "without it, as always"
    assert host(US, r[2]["keys"])[0] == "plain '", "a phone's curly quote is still folded, not handed over"
    assert r[3]["reply"]["error"] == "not_whole" and r[3]["keys"] == ""


def test_an_apostrophe_that_is_a_letter_is_not_made_plain(exe):
    """U+02BC in Yapese and Q'eqchi', U+00B4 in Tzeltal (found with every language, 2026-12-26); without `whole` as in v5.0."""
    r = keys.run(exe, [{"cmd": "type", "text": "Q\u02bceqchi\u02bc", "whole": True}, {"cmd": "type", "text": "stz\u00b4i", "whole": True},
                       {"cmd": "type", "text": "Q\u02bceqchi\u02bc"}])
    assert [x["reply"].get("error") for x in r[:2]] == ["not_whole"] * 2 and r[0]["reply"]["skipped"] == 2 and not r[0]["keys"]
    assert host(US, r[2]["keys"])[0] == "Q'eqchi'"


def test_the_pace_never_cuts_a_character(exe):
    """T4: Shift, AltGr, the key and an accent's Space belong together, whatever the pace."""
    r = keys.run(exe, [{"cmd": "type_settings", "cps": 20, "rhythm": True}, {"cmd": "type", "text": "@^{", "_layout": wire(DE)},
                       {"cmd": "type_settings", "cps": 0, "rhythm": False}])[1]
    assert host(DE, r["keys"])[0] == "@^{"
    held = [t for t, m, k in layouts.reports(r["keys"]) if m or k]
    assert max(held) - min(held) > 80, "it did not wait at all"


# ---- S1-S8: shortcuts ---------------------------------------------------------------------------------------
def _expect(table, combo, cut=None):
    cut = cut or layouts.cuts(table)
    mods = sum(MODS[t] for t in combo.split("+") if t in MODS)
    last = [t for t in combo.split("+") if t not in MODS]
    c = {"MINUS": "-", "EQUALS": "="}.get(last[0], last[0].lower()) if last else ""
    return mods, c, cut.get(c)


@pytest.mark.parametrize("layout,os_", [("fr", "mac"), ("fr", "windows"), ("de", "mac"), ("de", "windows"), ("tr", "windows"),
                                        ("dvorak", "mac"), ("hu", "windows"), ("br", "linux")])
def test_every_action_presses_the_letter_not_the_place(exe, layout, os_):
    t, col = BUILTIN[layout, os_], {"mac": 1, "windows": 2, "linux": 3}[os_]
    todo = [(a, row[col]) for a, row in ACTIONS.items() if row[col]]
    out = keys.run(exe, [{"cmd": "do", "a": a, "_os": os_, "_layout": wire(t)} for a, _ in todo])
    seen = 0
    for (a, combo), r in zip(todo, out):
        mods, c, key = _expect(t, combo)
        if len(c) != 1 or not c.strip():
            continue
        if key is None:
            assert r["reply"]["reply"] == "no_key" and r["keys"] == "", (a, combo)
            continue
        seen += 1
        assert (mods | (0x02 if key[1] & SHIFT else 0), key[0]) in host(t, r["keys"])[1], (a, combo, r["keys"])
    assert seen > 30


def test_the_dangerous_ones_by_hand(exe):
    """The findings of 2026-12-25, as a person would check them on a French Mac and a German PC."""
    q, a, w, y, z = (US_USAGE[c] for c in "qawyz")
    assert host(FR_MAC, one(exe, wire(FR_MAC), {"cmd": "do", "a": "select_all"}, "mac")["keys"])[1] == [(0x08, q)], "Cmd+A, not Cmd+Q"
    assert host(FR_MAC, one(exe, wire(FR_MAC), {"cmd": "lock"}, "mac")["keys"])[1] == [(0x09, a)], "Ctrl+Cmd+Q locks"
    assert host(FR, one(exe, wire(FR), {"cmd": "do", "a": "undo"})["keys"])[1] == [(0x01, w)]
    assert host(DE, one(exe, wire(DE), {"cmd": "do", "a": "undo"})["keys"])[1] == [(0x01, y)]
    assert host(DE, one(exe, wire(DE), {"cmd": "do", "a": "redo"})["keys"])[1] == [(0x01, z)]


@pytest.mark.parametrize("how", ["press", "steps", "macro", "gesture"])
def test_every_way_to_a_shortcut_follows_the_letter(exe, how):
    cmd = {"press": {"cmd": "press", "keys": "CTRL+Z"}, "steps": {"cmd": "steps", "s": ["key CTRL+Z"]},
           "macro": {"cmd": "_line", "line": "key ctrl+z"}, "gesture": {"cmd": "gesture", "name": "undo"}}[how]
    assert host(DE, one(exe, wire(DE), cmd)["keys"])[1] == [(0x01, US_USAGE["y"])]


def test_a_shortcut_asked_for_while_text_types_keeps_its_place(exe):
    r = keys.run(exe, [{"cmd": "steps", "s": ["type za", "key CTRL+Z", "type y"], "_layout": wire(DE)}])[0]
    assert host(DE, r["keys"]) == ("zay", [(0x01, US_USAGE["y"])])


def test_russian_shortcuts_work_and_russian_text_is_refused(exe):
    assert host(RU, one(exe, RUSSIAN, {"cmd": "do", "a": "copy"})["keys"])[1] == [(0x01, US_USAGE["c"])]
    assert host(RU, one(exe, RUSSIAN, {"cmd": "lock"})["keys"])[1] == [(0x08, US_USAGE["l"])]
    for cmd in ({"cmd": "open", "app": "Notes"}, {"cmd": "open", "run": "cmd"}):
        r = one(exe, RUSSIAN, cmd)
        assert r["reply"]["reply"] == "cannot_type" and r["keys"] == "", "not even the launcher opened"
    r = one(exe, RUSSIAN, {"cmd": "steps", "s": ["key CTRL+C", "type hello", "key CTRL+V"]})
    assert r["reply"]["reply"] == "steps_stopped" and r["reply"]["at"] == 1
    assert host(RU, r["keys"])[1] == [(0x01, US_USAGE["c"])], "nothing after the step it could not do"


def test_a_missing_key_presses_nothing_and_lock_is_not_claimed(exe):
    """S5, S8, S4: some Sami layouts have no Q; Ctrl+Cmd alone, or 'locked' on an open computer, would be worse than nothing."""
    cut = {c: k for c, k in layouts.cuts(FR_MAC).items() if c not in "qQ"}
    r = one(exe, wire(FR_MAC, cut), {"cmd": "lock"}, "mac")
    assert r["keys"] == "" and r["reply"]["reply"] == "no_key" and r["reply"]["status"] == "error"
    again = keys.run(exe, [{"cmd": "lock", "_os": "mac", "_layout": wire(FR_MAC, cut)}, {"cmd": "lock", "_os": "mac", "_keep": True, "_layout": wire(FR_MAC)}])
    assert again[1]["reply"]["reply"] == "locked", "it must not say 'already locked' after a lock that did not happen"
    for cmd in ({"cmd": "do", "a": "quit"}, {"cmd": "press", "keys": "GUI+Q"}, {"cmd": "gesture", "name": "x", "keys": "GUI+Q"}):
        r = one(exe, wire(FR_MAC, cut), cmd, "mac")
        assert r["keys"] == "" and r["reply"]["reply"] == "no_key", cmd


def test_shift_and_digits(exe):
    """S3: Cmd+Shift+3 on a French Mac is the 3 key, although 3 itself needs Shift there; Ctrl+/ on German is Shift+7."""
    assert host(FR_MAC, one(exe, wire(FR_MAC), {"cmd": "do", "a": "screenshot"}, "mac")["keys"])[1] == [(0x0A, US_USAGE["3"])]
    r = one(exe, wire(DE), {"cmd": "press", "keys": "CTRL+/"})
    assert host(DE, r["keys"])[1] == [(0x03, US_USAGE["7"])] and not r["held"]


@pytest.mark.parametrize("k,u", [("POS_Z", "z"), ("POS_SLASH", "/")])
def test_the_macs_keyboard_assistant_gets_the_place(exe, k, u):
    """S6: "press the key next to Shift" is a place, on every layout."""
    for t in (FR_MAC, DE, US):
        assert layouts.reports(one(exe, wire(t), {"cmd": "press", "keys": k}, "mac")["keys"])[0][2] == [US_USAGE[u]]


# ---- P1-P6: passwords ---------------------------------------------------------------------------------------
PW = "Aa1!@#\"'\\/^~`{z"
SLOT = {"pcprof/n0": "Home", "pcprof/p0": PW, "pcprof/o0": "\x01"}


def _confirmed(layout, os_="windows"):
    """The person looks at the test line, says it is right."""
    return [{"cmd": "kb_test", "_layout": layout, "_name": "French", "_os": os_}]


def _confirm_then(exe, layout, *cmds, os_="windows"):
    first = keys.run(exe, _confirmed(layout, os_))[0]
    rows = _confirmed(layout, os_) + [{"cmd": "kb_layout", "right": first["reply"]["hash"], "_keep": True, "_os": os_}]
    out = keys.run(exe, rows + [{"_keep": True, "_os": os_, **c} for c in cmds])
    assert out[1]["reply"]["layout_ok"] is True, out[1]
    return out[2:]


def test_the_test_line_shows_every_character(exe):
    r = keys.run(exe, _confirmed(wire(FR)))[0]
    assert host(FR, r["keys"])[0] == r["reply"]["line"] and r["reply"]["missing"] == ""
    assert sorted(r["reply"]["line"].replace(" ", "")) == sorted(ALL)


def test_an_old_saved_pc_types_as_in_v5_whatever_the_layout(exe):
    old = json.loads((paths.GOLDEN / "keys_v5.json").read_text(encoding="utf-8"))["unlock saved mac windows"]
    nvs = {"pcprof/n0": "Home", "pcprof/p0": "Aa1!@#\"'\\/^~`{", "pcprof/o0": "\x02"}
    assert one(exe, wire(FR), {"cmd": "unlock", "profile": 0, "_nvs": nvs})["keys"] == old
    out = _confirm_then(exe, wire(FR), {"cmd": "unlock", "profile": 0, "force": True, "_nvs": nvs})
    assert out[0]["keys"] == old, "a confirmed layout does not change what was saved before it"


def test_a_password_uses_the_layout_only_after_a_person_saw_it_right(exe):
    before = one(exe, wire(FR), {"cmd": "unlock", "password": PW})
    assert host(US, before["keys"])[0] == PW + "\n", "not confirmed: as in v5.0"
    after = _confirm_then(exe, wire(FR), {"cmd": "unlock", "password": PW, "force": True},
                          {"cmd": "vault_type", "slot": 0, "_nvs": {"vault/l0": "x", "vault/s0": PW}})
    assert host(FR, after[0]["keys"])[0] == PW + "\n" and host(FR, after[1]["keys"])[0] == PW


def test_a_saved_pc_keeps_the_sign_in_layout(exe):
    """P6: after a restart nothing tells the board the layout; the saved table does it."""
    save = {"cmd": "pc_save", "name": "Work", "password": PW, "os": "windows", "keys": "here"}
    refused = one(exe, wire(FR), save)
    assert refused["reply"]["reply"] == "layout_not_tested"
    out = _confirm_then(exe, wire(FR), save, {"cmd": "pc_list"}, {"cmd": "unlock", "profile": 0, "force": True, "_unplug": True},
                        {"cmd": "pc_save", "slot": 0, "name": "Work 2"}, {"cmd": "unlock", "profile": 0, "force": True},
                        {"cmd": "pc_save", "slot": 0, "name": "Work 2", "keys": "us"}, {"cmd": "unlock", "profile": 0, "force": True},
                        {"cmd": "pc_delete", "slot": 0}, {"cmd": "pc_save", "name": "New", "password": PW}, {"cmd": "unlock", "profile": 0, "force": True})
    assert out[0]["reply"]["keys"] == "French" and out[1]["reply"]["profiles"][0]["keys"] == "French"
    assert host(FR, out[2]["keys"])[0] == PW + "\n", "the cable was out: the saved table still types it"
    assert host(FR, out[4]["keys"])[0] == PW + "\n", "a rename keeps it"
    assert host(US, out[6]["keys"])[0] == PW + "\n", "back to as before"
    assert host(US, out[9]["keys"])[0] == PW + "\n", "a new PC in that slot does not inherit it"


def test_a_layout_left_behind_by_going_back_to_v5_is_not_inherited(exe):
    """V1: v5.0 deletes a saved PC but does not know its layout; the next one in that slot must not get it."""
    r = one(exe, wire(FR), {"cmd": "pc_save", "name": "New", "password": PW, "_nvs": {"pcprof/y0": "French"}})
    assert r["reply"]["slot"] == 0 and r["reply"]["keys"] == "US"


def test_a_password_that_cannot_be_typed_is_not_typed_at_all(exe):
    """P2: a password missing a letter, then Enter, is a wrong password: a few of those lock the account."""
    it = BUILTIN["it", "windows"]
    assert "`" not in it
    out = _confirm_then(exe, wire(it), {"cmd": "unlock", "password": "a`b", "force": True},
                        {"cmd": "vault_type", "slot": 0, "enter": True, "_nvs": {"vault/l0": "x", "vault/s0": "a`b"}})
    for r in out:
        assert r["keys"] == "" and r["reply"]["reply"] == "cannot_type"
        assert "a`b" not in json.dumps(r["reply"]), "the answer never repeats the secret"


def test_confirming_counts_for_that_table_alone(exe):
    h = keys.run(exe, _confirmed(wire(FR)))[0]["reply"]["hash"]
    wrong = one(exe, wire(DE), {"cmd": "kb_layout", "right": h})
    assert wrong["reply"]["reply"] == "layout_changed"
    out = _confirm_then(exe, wire(FR), {"cmd": "unlock", "password": PW, "force": True, "_layout": wire(DE)})
    assert host(US, out[0]["keys"])[0] == PW + "\n", "the computer changed to German: not confirmed, so as before"


# ---- which layout, and when it changes ------------------------------------------------------------------------
def test_a_us_computer_is_left_alone(exe):
    """What the Companion reads on a US computer must not change one report."""
    old = json.loads((paths.GOLDEN / "keys_v5.json").read_text(encoding="utf-8"))
    for layout in ("", wire(US)):
        assert one(exe, layout, {"cmd": "do", "a": "undo"})["keys"] == old["do undo windows"]
        assert one(exe, layout, {"cmd": "kb_layout"})["reply"]["layout"] == "US"


def test_pulling_the_cable_forgets_the_computer(exe):
    r = keys.run(exe, [{"cmd": "kb_layout", "_layout": wire(FR), "_name": "French"}, {"cmd": "kb_layout", "_keep": True, "_unplug": True},
                       {"cmd": "do", "a": "undo", "_keep": True}])
    assert (r[0]["reply"]["layout"], r[0]["reply"]["layout_from"]) == ("French", "auto")
    assert (r[1]["reply"]["layout"], r[1]["reply"]["layout_from"]) == ("US", "none")
    assert host(US, r[2]["keys"])[1] == [(1, US_USAGE["z"])]


def test_the_persons_choice_wins_and_can_be_taken_back(exe):
    r = keys.run(exe, [{"cmd": "kb_layout", "use": "us", "_layout": wire(FR), "_name": "French"},
                       {"cmd": "do", "a": "undo", "_keep": True}, {"cmd": "kb_layout", "use": "de", "_keep": True},
                       {"cmd": "do", "a": "undo", "_keep": True}, {"cmd": "kb_layout", "use": "auto", "_keep": True},
                       {"cmd": "do", "a": "undo", "_keep": True}, {"cmd": "kb_layout", "use": "klingon", "_keep": True}])
    assert [host(US, r[i]["keys"])[1][0][1] for i in (1, 3, 5)] == [US_USAGE["z"], US_USAGE["y"], US_USAGE["w"]]
    assert r[6]["reply"]["reply"] == "unknown_layout"


def test_a_layout_picked_for_a_pc_is_not_used_on_a_mac(exe):
    r = keys.run(exe, [{"cmd": "kb_layout", "use": "nl"}, {"cmd": "kb_layout", "_keep": True, "_os": "mac", "_hostchange": True}])
    assert r[0]["reply"]["layout_from"] == "hand" and r[1]["reply"]["layout_from"] == "hand_other" and r[1]["reply"]["layout"] == "US"


def test_a_broken_table_is_refused_whole(exe):
    """A4: too short, not hex, a key that is Enter or a modifier, one key for two letters, two shortcuts on one key."""
    good = wire(FR)
    enter, mod = dict(FR), dict(FR)
    enter["a"], mod["a"] = (0x28, 0), (0xE3, 0)
    twice, twocuts = dict(FR), layouts.cuts(FR)
    twice["b"], twocuts["q"] = twice["a"], twocuts["w"]
    for bad in (good[:-1], good + "0", "zz0" + good[3:], good.upper().replace("0", "O"), wire(enter), wire(mod), wire(twice, layouts.cuts(FR)), wire(FR, twocuts),
                "0" * len(good), "1" * len(good)):
        assert keys.run(exe, [{"_layout": bad, "cmd": "kb_layout"}])[0] == {"refused": True}, bad[:40]


# ---- H1, H2: the on-screen keyboard -------------------------------------------------------------------------
def _screen(exe, layout, *frames, **kw):
    rows = [{"cmd": "_frame", "key": k, "down": d, "_keep": i > 0, **({"_layout": layout} if i == 0 else {}), **kw} for i, (k, d) in enumerate(frames)]
    out = keys.run(exe, rows)
    return " | ".join(filter(None, (r["keys"] for r in out))), out[-1]["held"]


def _tap(k):
    return [(k, True), (k, False)]


@pytest.mark.parametrize("id_", ["fr", "de", "es", "tr", "gb", "hu"])
def test_the_label_is_what_arrives(exe, id_):
    t = BUILTIN[id_, "windows"]
    shifted = dict(zip("".join(r[0] for r in layouts.US_ROWS), "".join(r[1] for r in layouts.US_ROWS)))
    frames = [f for c in US_USAGE for f in _tap(c)]
    trace, held = _screen(exe, wire(t), *frames)
    assert host(t, trace)[0] == "".join(US_USAGE) and not held
    trace, held = _screen(exe, wire(t), ("SHIFT", True), *frames, ("SHIFT", False))
    assert host(t, trace)[0] == "".join(shifted[c] for c in US_USAGE) and not held


def test_shift_let_go_while_the_key_is_down(exe):
    """Shift + 7 is "&": on German Shift+6. On French "&" needs no Shift, so Shift is lifted - and must not come back."""
    for order in ([("SHIFT", True), ("7", True), ("SHIFT", False), ("7", False)], [("SHIFT", True), ("7", True), ("7", False), ("SHIFT", False)]):
        for t in (FR, DE):
            trace, held = _screen(exe, wire(t), *order, *_tap("a"))
            assert host(t, trace)[0] == "&a" and not held, order


def test_rolling_over_two_keys(exe):
    trace, held = _screen(exe, wire(DE), ("[", True), ("]", True), ("[", False), ("]", False), *_tap("q"))
    assert host(DE, trace)[0] == "[]q" and not held, "both need AltGr: letting go of one must not take it from the other"
    second = BUILTIN["de", "windows"]["]"][0]
    assert all(m & 0x40 for _, m, k in layouts.reports(trace) if second in k), "a held ] repeats: it needs its AltGr all along"



def test_keys_that_need_different_modifiers_overlap(exe):
    """Fast typing: the next key goes down before the last is up, one with AltGr or Shift, one without."""
    rnd = random.Random(7)
    for t in (DE, FR, BUILTIN["hu", "windows"], BUILTIN["es", "mac"]):
        for _ in range(60):
            a, b, c = rnd.sample(sorted(US_USAGE), 3)
            shift = rnd.random() < .4
            fr = [(a, True), (b, True), (a, False), (c, True), (b, False), (c, False)]
            fr = ([("SHIFT", True)] + fr + [("SHIFT", False)]) if shift else fr
            up = dict(zip("".join(r[0] for r in layouts.US_ROWS), "".join(r[1] for r in layouts.US_ROWS)))
            want = "".join(up[x] if shift else x for x in (a, b, c))
            if any(t[x][1] & SPACE for x in want):
                continue
            trace, held = _screen(exe, wire(t), *fr)
            assert host(t, trace)[0] == want and not held, (a, b, c, shift, trace)


def test_screen_shortcuts_follow_the_letter(exe):
    trace, held = _screen(exe, wire(DE), ("CTRL", True), *_tap("z"), ("CTRL", False), *_tap("z"))
    assert host(DE, trace) == ("z", [(1, US_USAGE["y"])]) and not held


def test_a_held_key_is_lifted_when_the_layout_changes(exe):
    r = keys.run(exe, [{"cmd": "_frame", "key": "z", "down": True, "_layout": wire(DE)},
                       {"cmd": "kb_layout", "use": "us", "_keep": True}, {"cmd": "_frame", "key": "z", "down": False, "_keep": True}])
    assert r[0]["held"] and not r[1]["held"] and not r[2]["held"]
    r = keys.run(exe, [{"cmd": "_frame", "key": "z", "down": True, "_layout": wire(DE)}, {"cmd": "key_release_all", "_keep": True},
                       {"cmd": "_frame", "key": "z", "down": False, "_keep": True}, {"cmd": "_frame", "key": "a", "down": True, "_keep": True}])
    assert layouts.reports(r[3]["keys"]) == [(0, 0, [US_USAGE["a"]])], "nothing old comes back after release-all"


def test_places_for_games(exe):
    r = keys.run(exe, [{"cmd": "kb_layout", "places": True, "_layout": wire(FR)}, {"cmd": "_frame", "key": "w", "down": True, "_keep": True}])
    assert layouts.reports(r[1]["keys"])[-1][2] == [US_USAGE["w"]]


def test_text_stops_when_the_layout_changes_under_it(exe):
    """T6: typed 'where it stopped', never finished in the other layout."""
    r = keys.run(exe, [{"cmd": "type", "text": "abcdef", "_layout": wire(DE), "_nosettle": 45}, {"cmd": "kb_layout", "_keep": True, "_layout": wire(FR)}])
    ev = [e for e in r[1]["events"] if e["event"] == "type_done"]
    assert ev and ev[0]["stopped"] == "layout" and 0 < ev[0]["typed"] < 6 and ev[0]["typed"] + ev[0]["left"] == 6
    assert not r[1]["held"] and host(FR, r[1]["keys"])[0] == "", "nothing more comes out"


# ---- C4: emoji entry reads digits through the layout ----------------------------------------------------------
def test_emoji_entry_on_linux_reads_the_digits_right(exe):
    fr = BUILTIN["fr", "linux"]
    r = one(exe, wire(fr), {"cmd": "unicode_test", "os": "linux"}, "linux")
    text, cut = host(fr, r["keys"])
    assert cut == [(3, fr["u"][0])] * 2 and text == "00e9 1f600 "


def test_emoji_entry_on_a_mac_stays_on_us_places(exe):
    """'Unicode Hex Input' is itself a US layout: French digits there would be a wrong character."""
    a, b = (one(exe, x, {"cmd": "unicode_test", "os": "mac"}, "mac")["keys"] for x in (wire(FR_MAC), ""))
    assert a == b


# ---- X1: a person who does anything, in any order --------------------------------------------------------------
def test_random_use_leaves_nothing_down_and_types_only_what_was_asked(exe):
    rnd = random.Random(20261226)
    tables = {"fr": FR, "de": DE, "es": BUILTIN["es", "windows"], "": US}
    rows, asked = [], []
    for _ in range(1500):
        id_ = rnd.choice(list(tables))
        t = tables[id_]
        what = rnd.choice(["type", "do", "keys", "macro"])
        text = "".join(rnd.choice(ALL + "  ") for _ in range(rnd.randint(1, 12))).strip() or "x"
        first = {"_layout": wire(t) if id_ else "", "_keep": bool(rows), "_caps": rnd.random() < .2}
        if what == "type":
            rows.append({**first, "cmd": "type", "text": text})
        elif what == "macro":
            rows.append({**first, "cmd": "_line", "line": "text " + text})
        elif what == "do":
            rows.append({**first, "cmd": "do", "a": "undo"})
        else:
            rows.append({**first, "cmd": "_frame", "key": rnd.choice("abzy17"), "down": True})
            asked.append((None, None, None, None))
            rows.append({"cmd": "key_release_all", "_keep": True})
        asked.append((what, t, text, rows[-1].get("_caps")))
    for row, (what, t, text, caps), r in zip(rows, asked, keys.run(exe, rows)):
        if what in ("type", "macro") and not (t is US and caps):     # US with Caps Lock on: as in v5.0, not touched
            assert host(t, r["keys"], caps=caps)[0] == text, row
        if what == "do":
            assert host(t, r["keys"])[1] == [(1, t["z"][0])]
        if what:
            assert not r["held"], row


# ---- the guards must notice -----------------------------------------------------------------------------------
FAULTS = {
    "Shift lost": ("if (shift) kbPress(km::RAW | km::LSHIFT);", ""),
    "AltGr lost": ("if (altgr) kbPress(km::RAW | km::RALT);", ""),
    "the accent keeps waiting": ("if (k && (k->f & km::F_SPACE))", "if (false)"),
    "Caps Lock forgotten": ("!= ((k->f & km::F_CAPS) && (ledStateBits & 0x02))", "!= false"),
    "shortcuts by place": ("    const km::Key* m = km::cut(kmNow, k);\n    if (!m) return k;", "    const km::Key* m = nullptr;\n    if (!m) return k;"),
    "a missing key is pressed anyway": ("if (none) return true; }\n    return false;", "}\n    return false;"),
    "lock claimed": ("if (!pressKeyCombo(combo)) { kmNoKey(combo); return; }    // never", "pressKeyCombo(combo);    // never"),
    "a password by an unconfirmed layout": ("return kmNow && kmProvenMap(*kmNow) ? kmNow : nullptr;", "return kmNow;"),
    "half a password": ("    if (!km::can(how, password)) { kmCannotType(how, true); return; }\n", ""),
    "the cable forgets nothing": ('    kmAutoHave = false; kmAutoName = "";\n    kmChoose();', "    kmChoose();"),
    "Shift comes back": ("if (k >= 0x80 && k <= 0x87 && !isDown) km::screenModUp(kmScreen, 1 << (k - 0x80));", ""),
    "AltGr taken from the other key": ("if ((h.added & 0x40) && !(still & 0x40))", "if (h.added & 0x40)"),
    "text goes on in the other layout": ("        typerStop();\n        kbCharMs = CHAR_DELAY;\n        termTypedHook();", "        termTypedHook();"),
    "a broken table is taken": ("if (a.u && a.u == b.u && ((a.f ^ b.f) & (F_SHIFT | F_ALTGR)) == 0) return false;", ""),
    "a new PC inherits the layout": ('} else if (!strcmp(keys, "us") || !occupied) {', '} else if (!strcmp(keys, "us")) {'),
}


@pytest.mark.slow
@pytest.mark.parametrize("name", FAULTS)
def test_planted_faults_are_noticed(name, request):
    bad = keys.build([FAULTS[name]], tag="keymap_mutant")
    tests = [v for k, v in globals().items() if k.startswith("test_") and v.__code__.co_varnames[:v.__code__.co_argcount] == ("exe",)]
    assert len(tests) > 15
    for t in tests:
        try:
            t(bad)
        except AssertionError:
            return
    for id_ in ("fr", "de"):
        try:
            test_the_label_is_what_arrives(bad, id_)
            test_every_character_arrives_on_every_known_layout(bad, True)
        except AssertionError:
            return
    pytest.fail(f"nobody noticed: {name}")


# ---- the simulated board says what the real one says ------------------------------------------------------------
def test_the_simulated_board_answers_like_the_firmware(exe):
    from support.board_sim import BoardSim
    it, sami = BUILTIN["it", "windows"], wire(FR, {c: k for c, k in layouts.cuts(FR).items() if c not in "lL"})
    story = [
        ({}, {"cmd": "kb_layout"}), ({}, {"cmd": "kb_test"}), ({"_layout": wire(FR)}, {"cmd": "kb_layout"}), ({}, {"cmd": "kb_test"}),
        ({}, {"cmd": "kb_layout", "right": "00000000"}), ({}, {"cmd": "kb_layout", "use": "nope"}), ({}, {"cmd": "kb_layout", "use": "de"}),
        ({}, {"cmd": "kb_layout", "places": True}), ({}, {"cmd": "kb_layout", "use": "us"}), ({}, {"cmd": "kb_layout", "use": "auto", "places": False}),
        ({}, {"cmd": "pc_save", "name": "A", "password": "x", "keys": "here"}), ({}, {"cmd": "pc_save", "name": "A", "password": "x"}), ({}, {"cmd": "pc_list"}),
        ({"_layout": wire(it)}, {"cmd": "kb_layout"}), ({}, {"cmd": "unlock", "password": "`", "force": True}), ({}, {"cmd": "open", "app": "a`b"}),
        ({}, {"cmd": "steps", "s": ["key CTRL+C", "type `"]}), ({"_layout": sami}, {"cmd": "lock", "force": True}), ({}, {"cmd": "press", "keys": "GUI+L"}),
        ({}, {"cmd": "do", "a": "lock"}), ({}, {"cmd": "steps", "s": ["key GUI+L"]}), ({}, {"cmd": "steps", "s": ["do lock"]}),
        ({"_layout": wire(US)}, {"cmd": "kb_layout"}), ({"_layout": ""}, {"cmd": "kb_layout"}), ({"_unplug": True, "_layout": wire(DE)}, {"cmd": "kb_layout"}),
    ]
    real = keys.run(exe, [{**extra, **cmd, "_name": "Test", "_keep": i > 0} for i, (extra, cmd) in enumerate(story)])
    sim = BoardSim(host_os="windows", pin="1")
    for (extra, cmd), r in zip(story, real):
        if "_layout" in extra:
            assert sim.kb.from_companion(extra["_layout"], "Test")
        if extra.get("_unplug"):
            sim.kb.unplugged()
        got = sim.handle(cmd, "serial")[0]
        want = r["reply"]
        if cmd["cmd"] == "unlock":
            want = {k: want[k] for k in got}
        assert got == want, cmd


def test_the_simulated_board_refuses_the_same_tables():
    from support import kb_sim
    good = wire(FR)
    assert kb_sim.parse(good) and kb_sim.parse(RUSSIAN)
    for bad in (good[:-1], good.upper(), "0" * 564, "280" + good[3:], wire({**FR, "b": FR["a"]}, layouts.cuts(FR))):
        assert kb_sim.parse(bad) is None

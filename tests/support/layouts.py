"""A computer with a keyboard layout, for tests: reads the board's USB reports the way the computer would.

`builtin()` reads hid_fi/km_tables.h; `host(table)` turns reports back into what appears on the screen and which
shortcuts were pressed - independent of the firmware's own code (it sees usages and modifier bits only).
"""
import re

from support import paths

SHIFT, ALTGR, SPACE, CAPS = 1, 2, 4, 8
CHARS = [chr(c) for c in range(33, 127)]
OS_BIT = {"windows": 1, "mac": 2, "linux": 3}
US_ROWS = [("`1234567890-=", "~!@#$%^&*()_+"), ("qwertyuiop[]\\", "QWERTYUIOP{}|"), ("asdfghjkl;'", 'ASDFGHJKL:"'), ("zxcvbnm,./", "ZXCVBNM<>?")]
US_USAGE = dict(zip("`1234567890-=qwertyuiop[]\\asdfghjkl;'zxcvbnm,./",
                    [0x35, *range(0x1E, 0x28), 0x2D, 0x2E, 0x14, 0x1A, 8, 0x15, 0x17, 0x1C, 0x18, 0x0C, 0x12, 0x13, 0x2F, 0x30, 0x31,
                     4, 0x16, 7, 9, 0x0A, 0x0B, 0x0D, 0x0E, 0x0F, 0x33, 0x34, 0x1D, 0x1B, 6, 0x19, 5, 0x11, 0x10, 0x36, 0x37, 0x38]))
US = {}
for lo, up in US_ROWS:
    for a, b in zip(lo, up):
        US[a], US[b] = (US_USAGE[a], CAPS if a.isalpha() else 0), (US_USAGE[a], SHIFT | (CAPS if a.isalpha() else 0))


def builtin():
    """{(id, os): {char: (usage, flags)}}"""
    out = {}
    text = (paths.REPO / "hid_fi" / "km_tables.h").read_text(encoding="utf-8")
    for id_, _, os_, body in re.findall(r'^\{"([\w-]+)",("[^{]*"),(\d+),\{(.*)\}\},$', text, re.M):
        cells = re.findall(r"\{0x([0-9a-f]{2}),(\d+)\}", body)
        assert len(cells) == 94, id_
        t = {c: (int(u, 16), int(f)) for c, (u, f) in zip(CHARS, cells) if int(u, 16)}
        for o, bit in OS_BIT.items():
            if int(os_) & (1 << bit):
                out[id_, o] = t
    return out


def cuts(table):
    """The shortcut keys a Companion would send: letters and digits by their key, symbols as a person presses them."""
    out = {}
    for c, (u, f) in table.items():
        if f & (ALTGR | SPACE):
            continue
        out[c] = (table[c.lower()][0], 0) if c.isalpha() and c.lower() in table else (u, 0 if c.isdigit() else f & SHIFT)
    return out


def wire(table, cut=None):
    """As the Companion sends it: usage and flags of '!'..'~', then the shortcut keys."""
    cut = cuts(table) if cut is None else cut
    return "".join("%02x%x" % t.get(c, (0, 0)) for t in (table, cut) for c in CHARS)


def reports(trace):
    """The bench's trace -> [(ms, modifier bits, [usages])]"""
    out = []
    for part in filter(None, trace.split(" | ")):
        t, rest = part.split(" ", 1)
        m = re.fullmatch(r"([0-9a-f]{2}):((?: [0-9a-f]{2})*)", rest)
        if m:
            out.append((int(t), int(m.group(1), 16), [int(k, 16) for k in m.group(2).split()]))
    return out


def host(table, trace, caps=False, extra=None):
    """(text on the screen, [(modifiers, usage)] of shortcuts) for a computer with this layout."""
    keys = {}
    for c, (u, f) in {**table, **(extra or {})}.items():
        keys[u, f & 3] = (c, f)
    screen, shortcuts, before, pending = "", [], set(), None
    for _, mods, down in reports(trace):
        for u in down:
            if u in before:
                continue
            if mods & 0x9D:                                    # Ctrl, left Alt, Windows/Cmd
                shortcuts.append((mods, u))
                continue
            if u == 0x2C:
                screen += pending or " "
                pending = None
                continue
            if u == 0x29:                                      # Esc
                continue
            if u == 0x28:
                screen += "\n"
                continue
            if u == 0x2B:
                screen += "\t"
                continue
            assert u != 0x39, "Caps Lock pressed"
            sh, ag = bool(mods & 0x22), bool(mods & 0x40)
            flips = caps and any(uu == u and f & CAPS for (uu, _), (_, f) in keys.items())
            c, f = keys.get((u, (sh != flips) * SHIFT | ag * ALTGR), ("\N{REPLACEMENT CHARACTER}", 0))
            assert pending is None, f"a waiting accent before {c!r}"
            if f & SPACE:
                pending = c
            else:
                screen += c
        before = set(down)
    assert pending is None, "an accent is left waiting"
    return screen, shortcuts

"""The simulated board's keyboard layout (hid_fi/kb_layout.h, D-56). tests/unit/test_keymap.py holds it to the firmware."""
import re

from support import layouts, paths
from support.layouts import CHARS

OS_BIT = layouts.OS_BIT


def known(os_):
    """[(id, name)] in the board's order for one kind of computer."""
    text = (paths.REPO / "hid_fi" / "km_tables.h").read_text(encoding="utf-8")
    out = []
    for id_, name, bits in re.findall(r'^\{"([\w-]+)","([^{]*)",(\d+),\{', text, re.M):
        name = name.replace('\\xc3\\x89" "', "É")
        if os_ in OS_BIT and int(bits) & (1 << OS_BIT[os_]):
            out.append((id_, name))
    return out


def parse(hexed):
    """The Companion's table -> (text, cuts); None when the board would refuse it."""
    if len(hexed) != 564 or not re.fullmatch(r"[0-9a-f]+", hexed):
        return None
    cells = [(int(hexed[i:i + 2], 16), int(hexed[i + 2], 16)) for i in range(0, 564, 3)]
    ok = lambda u: 0x04 <= u <= 0x27 or 0x2D <= u <= 0x38 or u in (0x64, 0x87, 0x89)  # noqa: E731
    text, cuts = cells[:94], cells[94:]
    if any((not ok(u)) if u else f for u, f in cells) or any(f > 1 for _, f in cuts) or not any(u for u, _ in cells):
        return None
    places = [(u, f & 3) for u, f in text if u]
    letters = [u for c, (u, _) in zip(CHARS, cuts) if u and "a" <= c <= "z"]
    if len(set(places)) != len(places) or len(set(letters)) != len(letters):
        return None
    return tuple({c: k for c, k in zip(CHARS, part) if k[0]} for part in (text, cuts))


def fnv(text):
    h = 2166136261
    for c in CHARS:
        for b in text.get(c, (0, 0)):
            h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h or 1


TEST = "abcdefgh ijklmnop qrstuvwxyz ABCDEFGH IJKLMNOP QRSTUVWXYZ 01234 56789 !\"#$%&'( )*+,-./ :;<=>?@ [\\]^_` {|}~"      # KM_TEST


class Keyboard:
    """What the board knows about the computer's layout."""

    def __init__(self, os_of):
        self.os_of = os_of                       # the kind of computer now
        self.auto, self.read, self.hand, self.us, self.places, self.proven = None, "", "", False, False, set()

    def now(self):
        """(text, cuts) in use, or None: US."""
        if self.us:
            return None
        if self.hand:
            t = layouts.builtin().get((self.hand, self.os_of()))
            return (t, layouts.cuts(t)) if t else None
        return self.auto

    def name(self):
        n = self.now()
        return "US" if n is None else dict(known(self.os_of())).get(self.hand, self.read) if self.hand else self.read

    def source(self):
        return "us" if self.us else ("hand" if self.now() else "hand_other") if self.hand else "auto" if self.auto or self.read else "none"

    def hash(self):
        n = self.now()
        return "%08x" % (fnv(n[0]) if n else 0)

    def ok(self):
        return self.now() is None or self.hash() in self.proven

    def fields(self):
        return {"layout": self.name(), "layout_from": self.source(), "layout_ok": self.ok(), "layout_places": self.places}

    def from_companion(self, hexed, name):
        t = parse(hexed) if hexed else ({}, {})
        if t is None:
            return False
        us = not hexed or ({c: (u, f & 7) for c, (u, f) in t[0].items()} == {c: (u, f & 7) for c, (u, f) in layouts.US.items()}
                           and all(k[0] == layouts.US[c][0] for c, k in t[1].items()))
        self.auto, self.read = (None if us else t), name
        return True

    def auto_hash(self):
        return fnv(self.auto[0]) if self.auto else 1 if self.read else 0

    def unplugged(self):
        if self.auto or self.read:
            self.auto, self.read = None, ""

    def cannot(self, text, table=None):
        n = self.now() if table is None else table
        return n is not None and any(c in CHARS and c not in n[0] for c in text)

    def missing_key(self, combo):
        n = self.now()
        last = [{"MINUS": "-", "EQUAL": "=", "EQUALS": "="}.get(t, t) for t in combo.upper().split("+") if t]
        return n is not None and any(len(t) == 1 and t in CHARS and t.lower() not in n[1] for t in last)

    def secret(self):
        """The table a password may use: only one a person confirmed."""
        return self.now() if self.now() and self.ok() else None

    # ---- commands
    def cmd_layout(self, b):
        use = b.get("use") or ""
        if use:
            if use not in ("auto", "us") and use not in {i for i, _ in layouts.builtin()}:
                return {"status": "error", "reply": "unknown_layout", "message": "This board does not know that layout"}
            self.us, self.hand = use == "us", "" if use in ("auto", "us") else use
        if isinstance(b.get("places"), bool):
            self.places = b["places"]
        if isinstance(b.get("right"), str):
            if self.now() is None or b["right"] != self.hash():
                return {"status": "error", "reply": "layout_changed", "message": "The computer's keyboard changed meanwhile: test it again"}
            self.proven.add(b["right"])
        return {"reply": "kb_layout", "status": "ok", **self.fields(), "use": "us" if self.us else self.hand or "auto", "read": self.read,
                "known": [{"id": i, "name": n} for i, n in known(self.os_of())]}

    def cmd_test(self):
        n = self.now()
        line = "".join(c for c in TEST if c == " " or n is None or c in n[0])
        return {"status": "ok", "reply": "kb_test", "line": line, "missing": "".join(c for c in TEST if c not in line),
                "hash": self.hash(), **self.fields()}

    def no_key(self, what):
        return {"status": "error", "reply": "no_key", "keys": what, "layout": self.name(),
                "message": f"The computer's {self.name()} keyboard has no key for that, so nothing was pressed"}

    def cannot_type(self, secret, table):
        return {"status": "error", "reply": "cannot_type", "layout": self.name() if table is self.now() or not secret else "",
                "message": "A character of it is on no key of that computer's keyboard, so nothing was typed" if secret else
                "The computer's keyboard cannot type these letters now. Switch it to an English (Latin) one, or pick its layout in Settings"}

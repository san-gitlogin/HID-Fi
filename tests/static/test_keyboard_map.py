"""Everything that types is on the map (docs/TEST_PLAN_KEYBOARD.md).

A keyboard-language change that forgets one path sends a wrong password or closes a window, so the map is held against
the code: a new typing function, a new command that reaches one, or a new sender in the dashboard fails here until someone
has decided what kind of typing it is.
"""
import collections
import re

import pytest

from support import paths

pytestmark = pytest.mark.static
FW = paths.REPO / "hid_fi"
PLAN = paths.REPO / "docs" / "TEST_PLAN_KEYBOARD.md"

NAMES = r"typeString|pressKeyCombo|pressQueued|comboKeys|kbPress|typeAscii|typeHex|typeUnicode|openApp|runLine|typerAddCombo|pressModifiersOnly|screenKey|screenDown"
CALL = re.compile(rf"\b(?:{NAMES})\(|\bKeyboard\.(?:press|pressRaw|down|print|println|write)\(|\btyper::add\(")
HEAD = re.compile(r"^(?:[A-Za-z_][\w:<>]*[ \*&]+)+(\w+)\(")
# The dashboard's own senders. A changed number: add the new place to the map, then change it here.
SENDERS = {"press": 9, "type": 4, "open": 1, "unlock": 3, "lock": 2, "gesture": 5, "presenter": 1, "macro_run": 1,
           "vault_type": 1, "term_run": 2, "term_stop": 1, "unicode_test": 1, "test_hid": 1, "mouse_click": 1}


def _functions(text):
    """name -> its body, for functions that start in the first column (the firmware's style)."""
    out, name = collections.defaultdict(list), None
    for line in text.splitlines():
        code = line.split("//")[0]
        m = HEAD.match(code)
        if m and not code.rstrip().endswith(";"):
            name = m.group(1)
            code = code[m.end():]
        if name:
            out[name].append(code)
        if code.startswith("}") or (m and code.rstrip().endswith("}")):
            name = None                              # what follows (prototypes) belongs to nobody
    return {k: "\n".join(v) for k, v in out.items()}


def _firmware():
    files = [FW / "hid_fi.ino", *sorted(p for p in FW.glob("*.h") if p.name != "web_ui.h")]
    return "\n".join(p.read_text(encoding="utf-8") for p in files)


def _typing(text):
    return {n for n, body in _functions(text).items() if CALL.search(body)}


def _commands(text):
    pairs = re.findall(r'strcmp\(cmd, "(\w+)"\) == 0\)\s*\{?\s*(\w+)\(', text)
    bodies, reach = _functions(text), _typing(text) | {"handleKeyUp"}
    while True:                                      # a handler that types through another function counts too
        call = re.compile(r"\b(?:" + "|".join(sorted(reach)) + r")\(")
        more = {n for n, b in bodies.items() if n.startswith(("handle", "term")) and call.search(b)} - reach
        if not more:
            return {c for c, handler in pairs if handler in reach}
        reach |= more


def _senders(page):
    c = collections.Counter(re.findall(r"cmd:'(\w+)'", re.sub(r"^\s*//.*$", "", page, flags=re.M)))
    return {k: c[k] for k in SENDERS}


def _map():
    part = PLAN.read_text(encoding="utf-8").split("<!-- map:begin -->")[1].split("<!-- map:end -->")[0]
    table, commands = part.split("Commands:")
    rows = [[c.strip() for c in r.strip("|").split("|")] for r in table.strip().splitlines()[2:]]
    return {r[0].strip("`"): r[2] for r in rows}, set(re.findall(r"`(\w+)`", commands))


def test_every_function_that_types_is_on_the_map():
    known, code = set(_map()[0]), _typing(_firmware())
    assert not code - known, f"types, but is not in {PLAN.name}: {sorted(code - known)}"
    assert not known - code, f"in {PLAN.name}, but no longer types: {sorted(known - code)}"
    assert all(_map()[0].values()), "a row without a kind"


def test_every_command_that_types_is_on_the_map():
    code, known = _commands(_firmware()), _map()[1]
    assert code == known, f"missing on the map: {sorted(code - known)}; gone from the code: {sorted(known - code)}"


def test_every_dashboard_sender_is_counted():
    page = (FW / "web_ui.h").read_text(encoding="utf-8")
    assert _senders(page) == SENDERS, "a place that types was added or removed: update the map, then SENDERS"


def test_a_forgotten_path_is_noticed():
    """Planted: a function, a command and a dashboard button nobody put on the map."""
    fw = _firmware()
    planted = fw + '\nvoid handleShout(const JsonDocument& d) {\n    typeString("x");\n}\n' \
                   'void more() {\n    if (strcmp(cmd, "shout") == 0) { handleShout(d); }\n}\n'
    assert _typing(planted) - _typing(fw) == {"handleShout"}
    assert _commands(planted) - _commands(fw) == {"shout"}
    page = (FW / "web_ui.h").read_text(encoding="utf-8")
    assert _senders(page + "\nx.onclick=()=>send({cmd:'type',text:v});") != SENDERS

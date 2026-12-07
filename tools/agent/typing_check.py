"""Typing checked against the OS: what a field should hold after the board types, and whether to retype.

R12 (2026-12-07, tools/ai_research/hid_typing_exp.py, 15 trials a cell): typed at the board's own pace into
TextEdit's Save panel, "~/hidfi-r12.txt" arrived exactly 0 times in 15 - the panel takes every key, opens its
path field on "~", and loses a few in the hand-over, after the last key was sent, so no watch on the focus
can catch it. Typed one key at a time with 150 ms between (the blind pacing a pixel-only HID agent uses) it
arrived 15/15 but took 2.75 s; typed fast, read back from the OS and retyped when wrong, 15/15 in 1.54 s. In a
document the pacing costs 7.6 s against 1.3 s. Only an agent that has both the keyboard and the OS's account
of the field can close this loop.
"""

SINGLE_LINE = ("AXTextField", "AXSearchField", "AXComboBox")
REPAIRS = 2


def expected_after(before, text, selection=None):
    """The value a field should hold after `text` is typed into `before`, with `selection` = (start, length)
    selected (typing replaces it); None when the caret is unknown and the text is not simply appended."""
    if before is None:
        return None
    if selection is None:
        return before + text
    start, length = selection
    if start is None or start < 0 or start > len(before):
        return None
    return before[:start] + text + before[start + (length or 0):]


def verdict(same_field, after, expected, typed_text):
    """'ok', 'moved_ok' (the app carried the text into another field, which holds it), or 'wrong'."""
    if same_field:
        return "ok" if after == expected else "wrong"
    return "moved_ok" if after == typed_text else "wrong"


def may_repair(role, same_field):
    """Retype only where select-all cannot cost the person anything beyond this one line."""
    return role in SINGLE_LINE


# ---- fields that act on text as it arrives ----------------------------------------------------------
# R12b (outcome, 10 trials each): with the path typed fast and the field then repaired, the Save panel still
# saved to the wrong folder 8 times in 10 (a slow repair: 5 in 10) although the field showed the right
# text - the panel acts on each key as it arrives. Typed slowly from the first key: 10/10. Such a field is
# remembered the first time it moves our text elsewhere, and typed slowly from then on.

import json as _json
import os as _os

REACTIVE_PATH = _os.environ.get("HIDFI_REACTIVE", _os.path.expanduser("~/.hidfi-agent/reactive_fields.json"))
PACE_S = 0.15


def field_key(app, identifier, role, description=""):
    return f"{app}|{identifier or role}|{description or ''}"


def load_reactive(path=None):
    try:
        with open(path or REACTIVE_PATH, encoding="utf-8") as f:
            return set(_json.load(f))
    except (OSError, ValueError):
        return set()


def remember_reactive(key, path=None):
    path = path or REACTIVE_PATH
    known = load_reactive(path)
    if key in known:
        return
    known.add(key)
    _os.makedirs(_os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        _json.dump(sorted(known), f)

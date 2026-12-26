"""D-56, the whole way: a real board, a computer set to another keyboard, and what really appears on the page.

macOS: the test switches the input source and puts it back (--allow-input-source-switch). On a PC: set the computer's
keyboard first and name it, HIDFI_LAYOUT=de. The board's layout setting is put back."""
import os

import pytest

from support import layouts

pytestmark = pytest.mark.e2e
MAC = {"de": "German", "fr": "French", "es": "Spanish-ISO", "ch-de": "SwissGerman", "gb": "British", "tr": "Turkish-QWERTY-PC", "br": "Brazilian-ABNT2"}


@pytest.fixture(scope="module", params=list(MAC))
def computer(request, _board_holder, sink):
    board, id_ = _board_holder.get(), request.param
    if sink.host_os == "mac":
        if not request.config.getoption("--allow-input-source-switch"):
            pytest.skip("switches this Mac's keyboard for a moment - rerun with --allow-input-source-switch")
        from support.macos import input_source
        ctx = input_source("com.apple.keylayout." + MAC[id_])
    else:
        import contextlib
        if os.environ.get("HIDFI_LAYOUT") != id_:
            pytest.skip("set this computer to that keyboard and HIDFI_LAYOUT to its name")
        ctx = contextlib.nullcontext()
    board.wait_host()                       # just started, it does not know the kind of computer yet, and a picked layout does not count
    use = board.cmd({"cmd": "kb_layout"}, "kb_layout")["use"]
    try:                                    # put back whatever happens: left on French, every test after it typed "qbcde" (2026-12-26)
        with ctx:
            r = board.cmd({"cmd": "kb_layout", "use": id_}, "kb_layout")
            assert r["layout_from"] == "hand", r
            yield id_, layouts.builtin()[id_, sink.host_os]
    finally:
        board.cmd({"cmd": "kb_layout", "use": use}, "kb_layout")


def test_every_character_arrives(computer, sink, drive):
    _, table = computer
    text = "".join(c for c in layouts.CHARS if c in table)
    sink.set_mode("text")
    sink.clear()
    r = drive({"cmd": "type", "text": text}, "typed")
    got, _ = sink.settle()
    assert r["skipped"] == 0 and got == text


def test_the_test_line_is_what_the_dashboard_shows(computer, sink, drive):
    sink.set_mode("text")
    sink.clear()
    r = drive({"cmd": "kb_test"}, "kb_test")
    got, _ = sink.settle()
    assert got == r["line"]


def test_a_shortcut_is_the_letter(computer, sink, drive):
    """Ctrl+letter, harmless in the test page: the key that arrives must be that letter to the computer."""
    sink.set_mode("keys")
    wrong = []
    for c in "aqzwym":
        sink.clear()
        drive({"cmd": "press", "keys": f"CTRL+{c}"}, "pressed")
        _, ev = sink.settle()
        keys = [e.get("key", "").lower() for e in ev if e.get("k") == "keydown" and e.get("key") not in ("Control",)]
        if keys != [c]:
            wrong.append((c, keys))
    assert not wrong, wrong

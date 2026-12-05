"""tools/agent/shell.py - the markers that tell exactly when a typed command ended.

The real risk is a false end: the echo of the typed line, an old marker still on
screen, or output that happens to look like a marker. Each case is played here, and
the posix wrapping is run through real shells, not just compared as strings.
"""
import shutil
import subprocess
import sys

import pytest

from support import paths

pytestmark = pytest.mark.unit

sys.path.insert(0, str(paths.TESTS.parent / "tools" / "agent"))
import shell  # noqa: E402


def screen(echo, output):
    """What a terminal shows: the prompt with the typed line, then what the shell printed."""
    return f"user@mac ~ % {echo}\n{output}user@mac ~ % "


@pytest.mark.parametrize("flavour", shell.FLAVOURS)
def test_the_typed_line_never_contains_its_own_printed_markers(flavour):
    tok = shell.token()
    line = shell.wrap("ls", tok, flavour)
    assert f"@@HS{tok}" not in line and f"@@HF{tok}" not in line
    assert shell.parse(screen(line, ""), tok) == (False, "", None)   # the echo alone ends nothing


def test_output_and_exit_status_come_back_exactly():
    tok = "a1b2c3d4"
    shown = screen(shell.wrap("ls", tok), f"@@HS{tok}\nfoo\nbar baz\n@@HF{tok} 0\n")
    assert shell.parse(shown, tok) == (True, "foo\nbar baz", 0)


def test_a_failing_command_reports_its_status():
    tok = "deadbeef"
    assert shell.parse(f"@@HS{tok}\nnope\n@@HF{tok} 127\n", tok) == (True, "nope", 127)


def test_an_unfinished_command_shows_its_output_so_far():
    tok = "0f0f0f0f"
    assert shell.parse(f"@@HS{tok}\nworking...\n", tok) == (False, "working...\n", None)


def test_an_older_commands_marker_never_ends_a_new_command():
    old, new = "11111111", "22222222"
    shown = f"@@HS{old}\nx\n@@HF{old} 0\n" + screen(shell.wrap("sleep 9", new), f"@@HS{new}\n")
    assert shell.parse(shown, new)[0] is False


def test_output_that_mentions_a_marker_word_is_not_an_end():
    tok = "cafef00d"
    shown = f"@@HS{tok}\nthe marker looks like @@HF but not @@HF{tok}x\n@@HF{tok} 3\n"
    done, out, code = shell.parse(shown, tok)
    # "@@HFcafef00dx" is followed by x, not by " <status>", so only the real end counts
    assert done and code == 3 and out.startswith("the marker looks like")


def test_windows_line_endings():
    tok = "abcdef01"
    assert shell.parse(f"@@HS{tok}\r\nC:\\>dir\r\n@@HF{tok} 0\r\n", tok) == (True, "C:\\>dir", 0)


@pytest.mark.parametrize("sh", ["bash", "zsh", "sh"])
@pytest.mark.parametrize("command,out,code", [
    ("echo hello", "hello", 0),
    ("printf 'a\\nb\\n'", "a\nb", 0),
    ("false", "", 1),
    ("(exit 42)", "", 42),
    ("echo '%d %s'", "%d %s", 0),             # printf directives in the command stay the command's
])
def test_posix_wrapping_through_a_real_shell(sh, command, out, code):
    if not shutil.which(sh):
        pytest.skip(f"{sh} not installed")
    tok = shell.token()
    printed = subprocess.run([sh, "-c", shell.wrap(command, tok)], capture_output=True, text=True, timeout=10).stdout
    assert shell.parse(printed, tok) == (True, out, code)


def test_long_output_is_clipped_for_the_model_but_counted():
    text = "\n".join(f"line {i}" for i in range(1000))
    c = shell.clip(text, head=3, tail=2)
    assert c.split("\n") == ["line 0", "line 1", "line 2", "… 995 more lines …", "line 998", "line 999"]
    assert len(shell.clip("x" * 1000, width=10)) < 40


# ---- hooked sessions -------------------------------------------------------------------------

def test_a_hooked_command_is_found_by_its_counter():
    s = "f00d"
    text = (f"% ls\n@@HS{s}.1\na\n@@HF{s}.1 0\n% false\n@@HS{s}.2\n@@HF{s}.2 1\n% echo hi\n@@HS{s}.3\nhi\n")
    assert shell.parse_hooked(text, s, after_n=0) == (True, "a", 0, 1)
    assert shell.parse_hooked(text, s, after_n=1) == (True, "", 1, 2)
    assert shell.parse_hooked(text, s, after_n=2) == (False, "hi\n", None, 3)
    assert shell.parse_hooked(text, s, after_n=3) == (False, "", None, None)


def test_another_sessions_markers_are_ignored():
    text = "@@HSbeef.1\nnot ours\n@@HFbeef.1 0\n"
    assert shell.parse_hooked(text, "f00d") == (False, "", None, None)


def test_zsh_hooks_mark_every_command_in_a_real_zsh():
    if not shutil.which("zsh"):
        pytest.skip("zsh not installed")
    s = shell.token()
    # an interactive zsh reading commands from stdin runs preexec/precmd like a terminal does
    script = shell.hooks(s) + "\necho one\n(exit 3)\nprintf 'x\\ny\\n'\nexit\n"
    r = subprocess.run(["zsh", "-f", "-i"], input=script, capture_output=True, text=True, timeout=20)
    text = r.stdout + r.stderr
    assert shell.parse_hooked(text, s, 0)[:3] == (True, "one", 0)
    assert shell.parse_hooked(text, s, 1)[:3] == (True, "", 3)
    assert shell.parse_hooked(text, s, 2)[:3] == (True, "x\ny", 0)


def test_nul_padding_from_iterm_is_removed():
    assert shell.clean("Name:\x00\x00\tmacOS") == "Name:\tmacOS"

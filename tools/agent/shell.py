"""Run a command in a real terminal through a real keyboard, and know exactly when it ended.

The board types the command wrapped between two markers. Each marker is written so that
the *typed* text never contains the *printed* marker: the shell assembles the printed
marker when it runs (printf's %s, PowerShell's $(), cmd's ^ escape). So the echo of the
typed line can never be mistaken for output, and the output is exactly the text between
the printed start marker and the printed end marker, which also carries the exit status.

Pure functions: no terminal, no board. tools/agent/term.py does the typing and reading.
"""
import re
import secrets

FLAVOURS = ("posix", "powershell", "cmd")


def token():
    """A fresh marker per command: an old marker still on screen can never end a new command."""
    return secrets.token_hex(4)


def wrap(command, tok, flavour="posix"):
    """The one line the board types (Enter is pressed after it)."""
    if flavour == "posix":            # bash, zsh, sh, dash, fish 3+
        return f"printf '@@HS%s\\n' {tok}; {command}; printf '@@HF%s %d\\n' {tok} $?"
    if flavour == "powershell":       # Windows PowerShell 5.1 and pwsh 7
        # try/catch: a terminating error (throw, -ErrorAction Stop) would end the whole typed
        # line and the end marker would never print (seen in the Win11 VM, 2026-12-06).
        # LASTEXITCODE is reset first: it keeps the last native program's code forever.
        return (f"'@@HS'+'{tok}'; $global:LASTEXITCODE=0; $hfx=0; "
                f"try {{ {command}; if(-not $?){{$hfx=1}}; if($LASTEXITCODE){{$hfx=$LASTEXITCODE}} }} "
                f"catch {{ $_ | Out-String | Write-Output; $hfx=1 }}; '@@HF'+'{tok}'+' '+$hfx")
    if flavour == "cmd":              # cmd.exe: ^ is removed when echo runs, not when typed
        # %errorlevel% would expand when the line is read, before the command runs; "call"
        # parses it again afterwards, and the ^ keeps the first parse from touching it.
        return f"echo @@HS^{tok} & {command} & call echo @@HF^{tok} %^errorlevel%"
    raise ValueError(f"unknown shell flavour {flavour}")


_END = r"@@HF{tok} (-?\d+)"


def parse(text, tok):
    """Look for a finished command in the terminal text.

    Returns (done, output, exit_code). Until the end marker is printed: (False, partial, None).
    The output keeps the command's own line breaks; a trailing newline is dropped.
    """
    start = text.rfind(f"@@HS{tok}")
    if start < 0:
        return False, "", None
    body_from = text.find("\n", start)
    if body_from < 0:
        return False, "", None
    body_from += 1
    m = re.compile(_END.format(tok=re.escape(tok))).search(text, body_from)
    if not m:
        return False, text[body_from:], None
    out = text[body_from:m.start()]
    if out.endswith("\r\n"):
        out = out[:-2]
    elif out.endswith("\n"):
        out = out[:-1]
    return True, out, int(m.group(1))


# ---- hooked sessions: the shell prints the markers itself ------------------------------------
# Typed once when the agent's terminal opens; after that every command is typed as it is,
# with no wrapping at all (a third of the keystrokes for a short command). The markers carry
# a session id and a counter the shell keeps, so the agent finds "its" command as the first
# start marker printed after the moment it began typing.

def hooks(session, flavour="zsh"):
    if flavour == "zsh":
        return (f"HFS={session}; HFN=0; preexec(){{ HFN=$((HFN+1)); print -r -- \"@@HS$HFS.$HFN\"; }}; "
                f"precmd(){{ local s=$?; ((HFN)) && print -r -- \"@@HF$HFS.$HFN $s\"; }}")
    if flavour == "powershell":       # the prompt function runs after every command, preexec is not needed:
        # the start is the echo of the typed line, which the agent knows
        return (f"$global:HFN=0; function global:prompt {{ $ok=$?; $c=$LASTEXITCODE; $global:HFN++; "
                f"\"@@HF{session}.$global:HFN $(if($ok){{0}}elseif($c){{$c}}else{{1}})\"; 'PS> ' }}; Clear-Host")
    raise ValueError(flavour)


def parse_hooked(text, session, after_n=0):
    """(done, output, exit_code, n) for the first command numbered above `after_n`.

    Selected by the shell's own counter, not by a position in the text: a terminal can
    trim its scrollback, so positions move; the counter only grows.
    """
    for m in re.finditer(rf"@@HS{re.escape(session)}\.(\d+)\r?\n", text):
        n = int(m.group(1))
        if n <= after_n:
            continue
        e = re.compile(rf"@@HF{re.escape(session)}\.{n} (-?\d+)").search(text, m.end())
        if not e:
            return False, text[m.end():], None, n
        out = text[m.end():e.start()]
        out = out[:-2] if out.endswith("\r\n") else out[:-1] if out.endswith("\n") else out
        return True, out, int(e.group(1)), n
    return False, "", None, None


# A walk through the whole home folder reads every app's private folders (Library/Containers, Music,
# Photos...) and each one raises a macOS privacy prompt that only the owner may answer; a prompt takes the
# focus, so the agent cannot type until someone does (an agent's `find ~ -maxdepth 4` raised three in a row,
# 2026-12-06). mdfind asks the Spotlight index instead and raises none.
_HOME = r"""(?:~|\$HOME|\$\{HOME\}|/Users/[^/\s'"]+)/?(?:Library/?)?['"]?(?=\s|$|;|\||&|\))"""
_WALKERS = [rf"\bfind\s+(?:-[HLP]\s+)*['\"]?{_HOME}",
            rf"\b(?:du|ls\s+-\w*R\w*|tree|rg|ag)\b[^;|&]*?\s['\"]?{_HOME}",
            rf"\bgrep\s+-\w*[rR]\w*\b[^;|&]*?\s['\"]?{_HOME}"]


def home_walk(command):
    """True when the command would walk the whole home folder (or ~/Library). A find that stops at the
    top level (-maxdepth 0 or 1) lists the folder like `ls ~` and opens nothing inside it."""
    for part in re.split(r"[;|&()]", command):
        if any(re.search(w, part) for w in _WALKERS) and not re.search(r"\bfind\b.*\s-maxdepth\s+[01]\b", part):
            return True
    return False


def clean(text):
    """Terminal text as an accessibility API returns it, made plain: iTerm2 pads tab stops
    with NUL characters."""
    return text.replace("\x00", "")


def clip(output, head=40, tail=40, width=240):
    """What the AI is shown of a long output: the start and the end, the middle counted.
    The whole text stays with the caller (a handle), never in the model's context."""
    lines = output.split("\n")
    lines = [l if len(l) <= width else l[:width] + f" …(+{len(l) - width} chars)" for l in lines]
    if len(lines) <= head + tail:
        return "\n".join(lines)
    return "\n".join(lines[:head] + [f"… {len(lines) - head - tail} more lines …"] + lines[-tail:])

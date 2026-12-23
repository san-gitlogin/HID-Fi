"""The tabs of the person's own Chrome (macOS), for tests that open pages in it: what they opened, they close - by the tab's
id, never by its address, so a page the person had open stays."""
import subprocess

APP = 'tell application "Google Chrome"'


def _osa(*lines):
    return subprocess.run(["osascript", *[x for l in lines for x in ("-e", l)]], capture_output=True, text=True, timeout=60).stdout.strip()


def running():
    return subprocess.run(["pgrep", "-x", "Google Chrome"], capture_output=True).returncode == 0


def tabs():
    """{id: address}. Without a running Chrome: none - asking would start it."""
    if not running():
        return {}
    out = _osa('set o to ""', APP, "repeat with w in windows", "repeat with t in tabs of w",
               'set o to o & (id of t) & " " & (URL of t) & linefeed', "end repeat", "end repeat", "end tell", "return o")
    return dict(l.split(" ", 1) for l in out.splitlines() if " " in l)


def close(ids):
    for i in ids:
        if not str(i).isdigit():
            raise ValueError(f"not a tab: {i!r}")
        _osa(APP, "repeat with w in windows", f"close (tabs of w whose id is {i})", "end repeat", "end tell")

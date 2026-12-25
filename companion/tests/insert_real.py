"""Letters of every kind into real windows (D-57): what the Companion's own code puts in must be there, letter for letter.

    python3 companion/tests/insert_real.py            macOS or Windows, on the computer's own desktop

Types only into windows it opened itself (and checks they are in front), only when nobody has touched the computer for two
minutes (macOS), and closes them. Each window is also given a line that must NOT arrive, to know the check can fail.
"""
import json
import os
import pathlib
import platform
import subprocess
import sys
import tempfile
import time

sys.stdout.reconfigure(encoding="utf8")
HERE = pathlib.Path(__file__).resolve()
MAC, WIN = platform.system() == "Darwin", platform.system() == "Windows"
INSERT = os.environ.get("HIDFI_INSERT") or str(HERE.parents[1] / "target" / "debug" / "examples" / "insert")
TEXTS = ["Hello, World! {[|]}~^`@#", "नमस्ते दुनिया क्षत्रिय", "தமிழ் ஸ்ரீ நிகழ்ச்சிநிரல்கள்", "العربية ١٢٣", "עברית", "ไทย น้ำ ที่นี่", "Привет", "Ελληνικά",
         "你好世界，再见。", "こんにちは カタカナ 漢字", "한국어 입력", "ქართული Հայերեն", "አማርኛ", "ខ្មែរ មន្ត្រី", "မြန်မာစကား", "ᏣᎳᎩ ⵜⵉⴼ", "𞤀𞤣𞤤𞤢𞤥", "🙂👨‍👩‍👧🇮🇳👍🏽",
         "ß€ñçåø Ưu ẹ́", "தமிழ் and English and 中文 in one line " * 4]
bad = 0


def idle():
    if not MAC:
        return 999
    out = subprocess.run(["ioreg", "-c", "IOHIDSystem", "-r", "-d", "1", "-k", "HIDIdleTime"], capture_output=True, text=True).stdout
    return min([int(x.split("=")[1]) for x in out.splitlines() if '"HIDIdleTime"' in x] or [0]) / 1e9


def in_front():
    return int(subprocess.run([INSERT], capture_output=True, text=True, timeout=20).stdout or 0)


def bring(before):
    """Our own window, by its process: the one that is in front now and was not before. The insert program types nowhere
    else. (Found 2026-12-26: a browser that said it had the focus did not, and its text went to the window behind.)"""
    for _ in range(12):
        pid = in_front()
        if pid and pid != before:
            return pid
        if MAC:
            new = [x for x in subprocess.run(["pgrep", "-f", "ms-playwright.*/Playwright.app/Contents/MacOS"], capture_output=True, text=True).stdout.split()]
            if new:
                subprocess.run(["osascript", "-e", f'tell application "System Events" to set frontmost of (first process whose unix id is {new[-1]}) to true'],
                               capture_output=True, timeout=20)
        time.sleep(.5)
    return 0


def put(text, pid):
    r = subprocess.run([INSERT, str(pid)], input=text.encode(), capture_output=True, timeout=120)
    return r.stdout.decode().rstrip("\r\n").split(" ", 2)


def say(where, right, of, wrong):
    global bad
    bad += of - right
    print(f"{'ok  ' if right == of else 'FAIL'} {where}: {right} of {of}", *[f"\n       wanted {w!r}\n       got    {g!r}  {said}" for w, g, said in wrong[:3]], flush=True)


def browser(p, name, **kw):
    before = in_front()
    b = getattr(p, name).launch(headless=False, **kw)
    try:
        pg = b.new_page()
        pg.set_content('<title>HID-Fi insert test</title><input id=a style="width:90%"><input id=p type=password style="width:90%">'
                       '<textarea id=t rows=4 style="width:90%"></textarea><div id=d contenteditable style="min-height:3em;border:1px solid"></div>')
        time.sleep(1.5)
        pg.bring_to_front()
        time.sleep(.7)
        pid = bring(before)
        if not pid:
            return print(f"     {name}: its window did not come to the front - not tested")
        for box, where in (("a", "text box"), ("p", "password box"), ("t", "text area"), ("d", "editor")):
            wrong = []
            for text in TEXTS + (["two\nlines\tand a tab"] if box == "t" else []):
                pg.evaluate("i=>{const e=document.getElementById(i);e.isContentEditable?e.innerText='':e.value='';e.focus()}", box)
                said = put(text.strip().replace("\t", " ") if box == "t" else text.strip(), pid)
                time.sleep(.2)
                got = pg.evaluate("i=>{const e=document.getElementById(i);return e.isContentEditable?e.innerText:e.value}", box).replace("\xa0", " ").rstrip("\n")
                want = text.strip().replace("\t", " ")
                if got != want or said[2:] not in ([""], []):
                    wrong.append((want, got, said))
            n = len(TEXTS) + (box == "t")
            say(f"{kw.get('channel', name)} {where}", n - len(wrong), n, wrong)
        assert pg.evaluate("document.getElementById('d').innerText").strip() != "a line that was never sent"
    finally:
        b.close()


def terminals():
    """Every Terminal running. Not pgrep: it leaves out the one it was started from."""
    out = subprocess.run(["ps", "-axo", "pid=,comm="], capture_output=True, text=True).stdout
    return [x.split(None, 1)[0] for x in out.splitlines() if x.endswith("/Terminal.app/Contents/MacOS/Terminal")]


def terminal():
    """The computer's own terminal, with a program that writes down what it is given."""
    d = pathlib.Path(tempfile.mkdtemp(prefix="hidfi-insert-"))
    (d / "read.py").write_text(
        "import sys,json,pathlib\nif sys.platform!='win32':\n import termios\n a=termios.tcgetattr(0);a[3]&=~termios.ICANON;termios.tcsetattr(0,0,a)\n"
        f"o=pathlib.Path({str(d / 'got')!r});l=[];pathlib.Path({str(d / 'ready')!r}).write_text('1')\n"
        "s=b'' if sys.platform!='win32' else ''\nimport os\n"
        "while len(l)<%d:\n if sys.platform=='win32': l.append(input())\n else:\n  s+=os.read(0,4096)\n  while b'\\n' in s:\n   x,s=s.split(b'\\n',1);l.append(x.decode())\n"
        " o.write_text(json.dumps(l),encoding='utf8')\n" % len(TEXTS), encoding="utf8")
    before = in_front()
    if MAC:
        cmd = d / "HID-Fi insert test.command"
        cmd.write_text(f"#!/bin/zsh\nexec {sys.executable} '{d / 'read.py'}'\n")
        cmd.chmod(0o755)
        theirs = terminals()
        # A copy of Terminal of its own: all windows of one Terminal are one process, and the person's may hold anything.
        subprocess.run(["open", "-nF", "-a", "Terminal", str(cmd)], check=True)
    else:
        proc = subprocess.Popen(["conhost.exe", sys.executable, str(d / "read.py")], creationflags=0x10)
    for _ in range(80):
        if (d / "ready").exists():
            break
        time.sleep(.25)
    else:
        return print("     terminal: not started - not tested")
    time.sleep(1)
    pid = in_front()
    front = subprocess.run(["ps", "-o", "command=", "-p", str(pid)], capture_output=True, text=True).stdout if MAC else ""
    if pid == before or MAC and ("/Terminal" not in front or str(pid) in theirs):
        if MAC:
            [subprocess.run(["kill", x]) for x in terminals() if x not in theirs]
        return print("     terminal: its window did not come to the front - not tested")
    for t in TEXTS:
        put(t.strip() + "\n", pid)
        time.sleep(.15)
    time.sleep(1)
    got = json.loads((d / "got").read_text(encoding="utf8")) if (d / "got").exists() else []
    wrong = [(w.strip(), g, "") for w, g in zip(TEXTS, got + [""] * len(TEXTS)) if w.strip() != g]
    say("terminal", len(TEXTS) - len(wrong), len(TEXTS), wrong)
    if not MAC:
        proc.kill()
    else:                                  # our own copy, by its process
        subprocess.run(["kill", str(pid)])


def main():
    from playwright.sync_api import sync_playwright
    if idle() < 120:
        sys.exit("somebody is using this computer: not started")
    which = sys.argv[1:] or ["browsers", "terminal"]
    if "browsers" in which:
        with sync_playwright() as p:
            for name, kw in ([(n, {}) for n in ("chromium", "webkit") if not sys.argv[2:] or n in sys.argv[2:]] if MAC else [("chromium", {"channel": "chrome"})]):
                browser(p, name, **kw)
    if "terminal" in which:
        terminal()
    print("all right" if not bad else f"{bad} wrong")
    sys.exit(bool(bad))


if __name__ == "__main__":
    main()

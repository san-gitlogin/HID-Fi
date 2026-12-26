"""Windows, on its desktop: the Companion's insertion while a Chinese, Japanese or Korean typing helper is on (D-57), and into
Notepad. The helper must be back on afterwards. Before --every-language run windows/notepad_plain.ps1 once
(Notepad's autocorrect off). Needs those languages (Settings, or Add-WindowsCapability Language.Basic~~~ja-JP).
    HIDFI_INSERT=C:\\hidfi\\insert.exe python insert_ime.py"""
import ctypes as C
import os
import subprocess
import sys
import time
from ctypes import wintypes as W

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from insert_real import TEXTS, in_front, put, say  # noqa: E402
import insert_real  # noqa: E402

u, imm = C.WinDLL("user32"), C.WinDLL("imm32")
P = C.c_void_p
u.GetForegroundWindow.restype = u.LoadKeyboardLayoutW.restype = imm.ImmGetDefaultIMEWnd.restype = P
imm.ImmGetDefaultIMEWnd.argtypes = [P]
u.SendMessageW.argtypes, u.SendMessageW.restype = [P, W.UINT, C.c_size_t, C.c_ssize_t], C.c_ssize_t
u.PostMessageW.argtypes = [P, W.UINT, C.c_size_t, C.c_void_p]


def ime(what, value=0):
    return u.SendMessageW(imm.ImmGetDefaultIMEWnd(u.GetForegroundWindow()), 0x283, what, value)


def key(v):
    u.keybd_event(v, 0, 0, 0)
    u.keybd_event(v, 0, 2, 0)
    time.sleep(.05)


def native():
    return ime(5) != 0 and ime(1) & 1


def turn_on(name):
    for _ in range(4):
        if native():
            return True
        {"Chinese": lambda: key(0x10), "Japanese": lambda: (key(0xF3), key(0xF2)), "Korean": lambda: (ime(6, 1), ime(2, 1))}[name]()
        time.sleep(.6)
    return native()


def helpers():
    from playwright.sync_api import sync_playwright
    with sync_playwright() as p:
        before = in_front()
        b = p.chromium.launch(channel="chrome", headless=False)
        pg = b.new_page()
        pg.set_content('<input id=a style="width:90%">')
        time.sleep(1.5)
        pg.bring_to_front()
        time.sleep(1)
        pid = insert_real.bring(before)
        for name, kl in (("Chinese", "00000804"), ("Japanese", "00000411"), ("Korean", "00000412")):
            pg.evaluate("document.getElementById('a').value='';document.getElementById('a').focus()")
            u.PostMessageW(u.GetForegroundWindow(), 0x50, 0, u.LoadKeyboardLayoutW(kl, 0x81))
            time.sleep(1.5)
            if not turn_on(name):
                print(f"     {name}: its helper does not turn on - not tested (add the language: Set-WinUserLanguageList)")
                insert_real.bad += 1                                # not tested is not "all right" (2026-12-27)
                continue
            key(0x47)                           # g: the helper takes it - it is really on
            time.sleep(.3)
            if pg.evaluate("document.getElementById('a').value") == "g" and name != "Chinese":
                print(f"     {name}: the helper is not on - not tested")
                insert_real.bad += 1
                continue
            key(0x1B), key(0x1B)
            wrong = []
            for t in TEXTS:
                pg.evaluate("document.getElementById('a').value='';document.getElementById('a').focus()")
                said = put(t.strip(), pid)
                time.sleep(.2)
                got = pg.evaluate("document.getElementById('a').value")
                if got != t.strip():
                    wrong.append((t, got, said))
            say(f"{name} helper on", len(TEXTS) - len(wrong), len(TEXTS), wrong)
            say(f"{name} helper back on afterwards", int(bool(native())), 1, [] if native() else [("on", "off", "")])
        b.close()


def notepad(TEXTS=TEXTS):
    before = in_front()
    p = subprocess.Popen(["notepad.exe"])
    cb = C.WINFUNCTYPE(C.c_bool, P, P)
    edits = []

    def each(w, _):
        c = C.create_unicode_buffer(99)
        u.GetClassNameW(P(w), c, 99)
        if "Edit" in c.value and u.IsWindowVisible(P(w)):
            edits.append(w)
        return True
    pid = 0
    for _ in range(120):                       # its box comes long after its window on a slow computer (2026-12-26: 5 s and nothing)
        time.sleep(.5)
        pid, top = in_front(), u.GetForegroundWindow()
        edits.clear()
        u.EnumChildWindows(P(top), cb(each), None)
        if pid != before and edits:
            break
    else:
        insert_real.bad += 1
        return print("FAIL Notepad did not come to the front with a text box")
    time.sleep(2)
    e, wrong, empty = P(edits[-1]), [], C.create_unicode_buffer("")
    for t in TEXTS:
        u.SendMessageW(e, 0x0C, 0, C.addressof(empty))
        said = put(t.strip(), pid)
        time.sleep(.3)
        got = C.create_unicode_buffer(2000)
        u.SendMessageW(e, 0x0D, 2000, C.addressof(got))
        got.value = got.value.replace("\r", "\n")
        if got.value != t.strip():
            wrong.append((t, got.value, said))
    say("Notepad", len(TEXTS) - len(wrong), len(TEXTS), wrong)
    u.SendMessageW(e, 0x0C, 0, C.addressof(empty))
    # Closed as a person does: ended by force, Windows 11's Notepad comes up as an empty frame the next time.
    u.PostMessageW(P(top), 0x10, 0, 0)
    time.sleep(3)
    p.poll()


if __name__ == "__main__":
    if "--every-language" in sys.argv:          # Notepad with each one there is: the program that lost letters when they came fast
        import json
        import pathlib
        f = pathlib.Path(__file__).resolve().parents[2] / "tests" / "vectors" / "languages.json"
        notepad([(v.get("t") or v["a"])[:200] for v in json.loads(f.read_text(encoding="utf8")).values()])
    else:
        notepad()
        helpers()
    print("all right" if not insert_real.bad else f"{insert_real.bad} wrong")
    sys.exit(bool(insert_real.bad))

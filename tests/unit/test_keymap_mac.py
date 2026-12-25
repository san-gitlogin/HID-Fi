"""Every keyboard layout this Mac has: what the Companion reads (hidfi-keys), typed by the firmware's own code, must come out
right on that layout - as macOS itself says, asked here a second time, independently of the Companion. Read only; nothing
is typed and no setting is touched. The same on Windows: companion/tests/windows/layouts.py."""
import ctypes
import ctypes.util
import platform
import shutil
import subprocess

import pytest

from support import keys, layouts, paths
from support.layouts import CHARS, US_USAGE

pytestmark = [pytest.mark.unit, pytest.mark.skipif(platform.system() != "Darwin", reason="macOS layouts are read on a Mac"),
              pytest.mark.skipif(not shutil.which("cargo"), reason="needs cargo (the Companion's reader)")]
CODE = dict(zip([US_USAGE[c] for c in "`1234567890-=qwertyuiop[]\\asdfghjkl;'zxcvbnm,./"] + [0x64],
                [50, 18, 19, 20, 21, 23, 22, 26, 28, 25, 29, 27, 24, 12, 13, 14, 15, 17, 16, 32, 34, 31, 35, 33, 30, 42,
                 0, 1, 2, 3, 5, 4, 38, 40, 37, 41, 39, 6, 7, 8, 9, 11, 45, 46, 43, 47, 44, 10]))


class Mac:
    def __init__(self):
        self.hi = ctypes.CDLL(ctypes.util.find_library("Carbon"))
        self.cf = ctypes.CDLL(ctypes.util.find_library("CoreFoundation"))
        p, i = ctypes.c_void_p, ctypes.c_long
        for lib, name, res, args in ((self.hi, "TISCreateInputSourceList", p, [p, ctypes.c_bool]), (self.hi, "TISGetInputSourceProperty", p, [p, p]),
                                     (self.cf, "CFArrayGetCount", i, [p]), (self.cf, "CFArrayGetValueAtIndex", p, [p, i]),
                                     (self.cf, "CFDataGetBytePtr", p, [p]),
                                     (self.cf, "CFStringGetCString", ctypes.c_bool, [p, ctypes.c_char_p, i, ctypes.c_uint32])):
            f = getattr(lib, name)
            f.restype, f.argtypes = res, args
        self.hi.UCKeyTranslate.argtypes = [p, ctypes.c_uint16, ctypes.c_uint16, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32,
                                           ctypes.POINTER(ctypes.c_uint32), ctypes.c_ulong, ctypes.POINTER(ctypes.c_ulong), ctypes.c_void_p]
        self.list = self.hi.TISCreateInputSourceList(None, True)

    def prop(self, s, name):
        return self.hi.TISGetInputSourceProperty(s, ctypes.c_void_p.in_dll(self.hi, name))

    def layouts(self):
        for i in range(self.cf.CFArrayGetCount(self.list)):
            s = self.cf.CFArrayGetValueAtIndex(self.list, i)
            data = self.prop(s, "kTISPropertyUnicodeKeyLayoutData")
            if data:
                b = ctypes.create_string_buffer(200)
                self.cf.CFStringGetCString(self.prop(s, "kTISPropertyInputSourceID"), b, 200, 0x08000100)
                yield b.value.decode(), self.cf.CFDataGetBytePtr(data)

    def press(self, layout, code, mods, dead):
        out, n = (ctypes.c_uint16 * 8)(), ctypes.c_ulong()
        self.hi.UCKeyTranslate(layout, code, 0, mods, 40, 0, ctypes.byref(dead), 8, ctypes.byref(n), out)
        return bytes(out)[:2 * n.value].decode("utf-16-le", "replace")


def test_every_layout_of_this_mac_types_right():
    mac, exe = Mac(), keys.build()
    target = subprocess.run(["cargo", "run", "-q", "-p", "hidfi-keys", "--example", "layout", "all"], cwd=paths.REPO / "companion",
                            capture_output=True, text=True, timeout=600)
    assert target.returncode == 0, target.stderr[-2000:]
    read = dict(line.split("\t") for line in target.stdout.splitlines())
    here = list(mac.layouts())
    assert len(here) > 200 and {i for i, _ in here} == set(read)
    cmds = [{"cmd": "type", "text": "".join(CHARS), "_layout": read[i], "_os": "mac"} for i, _ in here]
    cmds += [{"cmd": "press", "keys": f"GUI+{c}", "_layout": read[i], "_os": "mac"} for i, _ in here for c in "ACQVZ"]
    out = keys.run(exe, cmds)
    wrong = []
    for (id_, data), r in zip(here, out):
        can = set()
        for code in CODE.values():
            for mods in (0, 2, 8, 10):
                dead = ctypes.c_uint32()
                got = mac.press(data, code, mods, dead)
                can.add(mac.press(data, 49, 0, dead) if dead.value else got)
        screen, before, dead = "", set(), ctypes.c_uint32()
        for _, mods, down in layouts.reports(r["keys"]):
            for u in down:
                if u not in before:
                    screen += mac.press(data, 49 if u == 0x2C else CODE[u], (2 if mods & 0x22 else 0) | (8 if mods & 0x40 else 0), dead)
            before = set(down)
        if screen != "".join(c for c in CHARS if c in can) or dead.value & 0xFFFF or r["held"]:   # the upper half is the last accent, not a waiting one
            wrong.append((id_, screen, "missing: " + "".join(c for c in screen if c not in can), dead.value, r["held"]))
    assert not wrong, wrong[:5]
    # With Cmd held macOS looks the key up again (Russian turns Latin): the key we press must mean that letter there.
    for k, r in enumerate(out[len(here):]):
        (id_, data), c = here[k // 5], "acqvz"[k % 5]
        if r["reply"]["reply"] == "no_key":
            assert all(mac.press(data, code, 1, ctypes.c_uint32()).lower() != c for code in CODE.values()), (id_, c)
        else:
            assert mac.press(data, CODE[layouts.reports(r["keys"])[1][2][0]], 1, ctypes.c_uint32()).lower() == c, (id_, c)

#!/usr/bin/env python3
"""The dashboard as HID-Fi sends it: compressed, with a mark for the browser to keep it by.

    python3 tools/build_page.py          writes hid_fi/web_page.h from hid_fi/web_ui.h
    python3 tools/build_page.py --check  is it up to date? (tests/static/test_page_is_small.py)

The page is edited in web_ui.h. Sent as it is, its 628 KB took 3 to 29 s over a busy WiFi, on every visit (2026-12-31, D-74)."""
import gzip, hashlib, pathlib, re, sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
SOURCE, OUT = ROOT / "hid_fi" / "web_ui.h", ROOT / "hid_fi" / "web_page.h"


def page():
    s = SOURCE.read_text(encoding="utf-8")
    return re.search(r'WEB_INTERFACE\[\] PROGMEM = R"rawliteral\((.*)\)rawliteral"', s, re.S).group(1).encode()


def written():
    """What web_page.h holds now: (page, mark)."""
    s = OUT.read_text(encoding="utf-8")
    body = s[s.index("{") + 1:s.index("}")]
    return gzip.decompress(bytes(int(x) for x in body.split(",") if x.strip())), re.search(r'WEB_PAGE_MARK\[\] = "\\"(\w+)\\""', s).group(1)


def mark(p):
    return hashlib.sha256(p).hexdigest()[:16]


def main():
    p = page()
    if "--check" in sys.argv:
        ok = OUT.exists() and written() == (p, mark(p))
        print("web_page.h is up to date" if ok else "web_page.h is older than web_ui.h: python3 tools/build_page.py")
        return 0 if ok else 1
    z = gzip.compress(p, 9, mtime=0)
    rows = "\n".join(",".join(map(str, z[i:i + 40])) + "," for i in range(0, len(z), 40))
    OUT.write_text("// Made by tools/build_page.py from web_ui.h: edit that one. The dashboard, compressed (gzip).\n#pragma once\n#include <stdint.h>\n"
                   f"const uint8_t WEB_PAGE[] PROGMEM = {{\n{rows}\n}};\nconst char WEB_PAGE_MARK[] = \"\\\"{mark(p)}\\\"\";\n", encoding="utf-8", newline="\n")
    print(f"{len(p)} bytes, sent as {len(z)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

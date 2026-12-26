"""The firmware's key-pressing handlers, compiled on the computer (tests/unit/firmware/keys_bench.cpp).

`run(commands)` sends commands as a phone would and returns, for each, the board's reply and every USB report with its time.
"""
import json
import os
import re
import subprocess

import pytest

from support import firmware, paths

HERE = paths.TESTS / "unit" / "firmware"
FW = paths.REPO / "hid_fi"
# (first banner, banner after the part), in the sketch's order. Everything between is the real code.
SECTIONS = [
    ("UNLOCK", "SET LOCK STATE"), ("TEST HID", "PING / STATUS / ECHO"), ("GESTURES", "MODE SWITCHES"),
    ("ACTIONS (for agents and scripts)", "DASHBOARD LAYOUT (custom buttons / knobs)"),
    ("DISCRETE KEY PRESS / RELEASE", "PASSWORD VAULT"), ("SAVED PC PASSWORDS", None),
]
FUNCTIONS = ["static bool macroVerb", "static bool runMacroLine", "void handleMacroRun", "void pressModifiersOnly",
             "void handleMouseClick", "void handleUnicodeTest", "void handleVaultType"]


def _banner(name):
    return f"// ==================== {name} ===================="


def _function(text, head):
    a = text.index("\n" + head + "(") + 1
    while not text[a:].split("{", 1)[0].count(")") or ";" in text[a:text.index("{", a)]:      # a prototype: the next one
        a = text.index("\n" + head + "(", a) + 1
    return text[a:text.index("\n}", a) + 3]


def _slices(text):
    parts = []
    for a, b in SECTIONS:
        i = text.index(_banner(a))
        parts.append(text[i:text.index(_banner(b), i) if b else len(text)])
    funcs = "\n".join(_function(text, f) for f in FUNCTIONS)
    body = "\n".join(parts + [funcs])
    body = re.sub(r'^#include .*$', "", body, flags=re.M)
    layout = '#include "kb_layout.h"' in text
    heads = re.findall(r"^((?:static )?(?:inline )?(?:void|bool|int|uint\w+|String|HostOS|const char\*|size_t) \w+\([^{};]*\)) \{", body, re.M)
    protos = "\n".join(re.sub(r"\s*=\s*[^,)]+", "", h) + ";" for h in heads if "(*" not in h)
    text = text + (FW / "kb_layout.h").read_text(encoding="utf-8") if layout else text
    pairs = re.findall(r'strcmp\(cmd, "(\w+)"\) == 0\)\s*\{?\s*(handle\w+)\((\w*)\)', text)
    have = set(re.findall(r"^void (handle\w+)\(", body, re.M)) | ({"handleKbLayout", "handleKbTest"} if layout else set())
    calls = "\n".join(f'    if (!strcmp(c, "{c}")) {{ {h}({"in" if a else ""}); return; }}' for c, h, a in pairs if h in have)
    # WS_OP_KEY: the on-screen keyboard's own frame, taken from the WebSocket handler
    ws = text[text.index("char name[24];"):]
    ws = ws[:ws.index("            }\n            break;")]
    ws = ws.replace("payload", "p")
    consts = "\n".join(re.findall(r"^#define (?:WAKE_DELAY|CAD_DELAY|POST_TYPE_DELAY|CHAR_DELAY|FAST_BURST_MS|TYPER_COMBO|MACRO_SLOTS|VAULT_SLOTS|UNICODE_TEST_SAMPLE)\b.*$", text, re.M))
    kinds = re.search(r"enum VaultKind[^;]*;", text)
    dispatch = ('static void keyFrame(const uint8_t* p, size_t len) {\n' + ws + '\n}\n'
                'static void dispatch(JsonDocument& in) {\n    const char* c = in["cmd"] | "";\n'
                '    if (!strcmp(c, "_frame")) { uint8_t b[64]; const char* k = in["key"] | ""; b[0] = 0; b[1] = in["down"] | false;\n'
                '        size_t n = strlen(k); memcpy(b + 2, k, n); if (in["byte"].is<int>()) { b[2] = in["byte"].as<int>(); n = 1; }\n'
                '        keyFrame(b, n + 2); return; }\n'
                '    if (!strcmp(c, "_line")) { runMacroLine(String(in["line"] | "")); return; }\n'
                + calls + '\n}\n')
    extra = "\n".join(_function(text, f) for f in ("static bool macroSlotKeys", "static void macroError", "static String vaultKey"))
    return "\n".join([consts, kinds.group(0) if kinds else "", "extern typer::T* typerQp;\n#define typerQ (*typerQp)", protos,
                      "void handleKbLayout(const JsonDocument& inDoc);\nvoid handleKbTest();\nvoid kmNoKey(const char* what);\nbool screenKey(const char* name, bool isDown);",
                      "extern uint8_t kbCharMs, typeCps;\nextern bool typeRhythm;\nextern int typerSkipped;", extra, "#define PC_SLOTS 8\n#include \"kb_layout.h\"\n" if layout else "", body, dispatch])


def build(change=None, tag="keys_bench"):
    """change: planted faults, [(find, replace)], each must match the sketch exactly once."""
    usb, _ = firmware.core_usb_src()
    if not usb:
        pytest.skip("ESP32 core not installed (arduino-cli core install esp32:esp32)")
    text = firmware.ino_text()
    headers = {h: (FW / h).read_text(encoding="utf-8") for h in ("typer.h", "combo.h", "keymap.h", "km_tables.h", "kb_layout.h") if (FW / h).exists()}
    for find, repl in change or []:
        hits = [text.count(find)] + [v.count(find) for v in headers.values()]
        assert sum(hits) == 1, f"planted fault: {find!r} is there {sum(hits)} times - update it"
        text = text.replace(find, repl)
        headers = {k: v.replace(find, repl) for k, v in headers.items()}
    # Its own folder in each worker: a file half written by one was compiled by another (2026-12-26).
    gen = paths.CACHE / f"{tag}-src{os.environ.get('PYTEST_XDIST_WORKER', '')}"
    gen.mkdir(parents=True, exist_ok=True)
    core = (usb / "USBHIDKeyboard.cpp").read_text(encoding="utf-8")
    core = core[core.index("size_t USBHIDKeyboard::pressRaw"):core.index("size_t USBHIDKeyboard::write")].replace("USBHIDKeyboard::", "Kbd::")
    lay = (usb / "keyboardLayout" / "KeyboardLayout_en_US.cpp").read_text(encoding="utf-8")
    codes = "\n".join(re.findall(r"^#define KEY_\w+\s+0x\w+.*$", (usb / "USBHIDKeyboard.h").read_text(encoding="utf-8"), re.M))
    files = {"gen_core.inc": core, "gen_layout.inc": lay[lay.index("extern const uint8_t KeyboardLayout_en_US"):],
             "gen_keycodes.inc": codes, "gen_keys.inc": _slices(text), **headers}
    for n, t in files.items():
        (gen / n).write_text(t, encoding="utf-8")
    from pathlib import Path
    lib = Path.home() / "Documents" / "Arduino" / "libraries" / "ArduinoJson" / "src"
    user = subprocess.run(["arduino-cli", "config", "get", "directories.user"], capture_output=True, text=True).stdout.strip()
    if user:
        lib = Path(user) / "libraries" / "ArduinoJson" / "src"
    if not lib.exists():
        pytest.skip("ArduinoJson not installed (arduino-cli lib install ArduinoJson)")
    return firmware.build_host(tag + os.environ.get('PYTEST_XDIST_WORKER', ''), HERE / "keys_bench.cpp", include_dirs=[gen, lib], extra_inputs=[gen / n for n in files])


def run(exe, commands):
    f = paths.CACHE / f"{exe.name}-{os.getpid()}.jsonl"          # workers run at the same time
    f.write_text("".join(json.dumps(c) + "\n" for c in commands), encoding="utf-8")
    r = subprocess.run([str(exe), "run", str(f)], capture_output=True, text=True, timeout=300)
    f.unlink()
    assert r.returncode == 0, r.stderr[-2000:]
    out = [json.loads(line) for line in r.stdout.splitlines()]
    assert len(out) == len(commands)
    return out

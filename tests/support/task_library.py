"""The dashboard's Computer tasks (hid_fi/web_ui.h TASKS, D-24), read for the per-OS checkers: id -> {os: command}
plus the flags (arg, danger, key). Board-key entries (no terminal) come back with key and no commands."""
import json
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def tasks():
    js = open(os.path.join(ROOT, "hid_fi", "web_ui.h"), encoding="utf-8").read()
    block = js[js.index("const TASKS=[") + len("const TASKS=["):js.index("\n];", js.index("const TASKS=["))]
    out = []
    for entry in re.split(r"\n  (?=\{id:)", block):
        entry = entry.strip().rstrip(",")
        if not entry.startswith("{id:"):
            continue
        fields = {}
        for k, v in re.findall(r'(\w+):("(?:[^"\\]|\\.)*")', entry):
            fields[k] = json.loads(v)
        out.append(fields)
    return out

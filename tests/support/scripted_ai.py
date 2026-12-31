#!/usr/bin/env python3
import json, socket, sys, time
a = sys.argv
env = json.load(open(a[a.index("--mcp-config")+1]))["mcpServers"]["hidfi"]["env"]["HIDFI_HANDS"]
port, tok = env.split(":")
s = socket.create_connection(("127.0.0.1", int(port))); f = s.makefile("rw"); f.write(tok + "\n"); f.flush()
open(a[0] + ".started", "a").write("x")
for line in sys.stdin:
    text = json.loads(line)["message"]["content"]
    open(a[0] + ".told", "a").write(text + "\n")
    said = []
    plan = next((p for w, p in json.load(open(a[0] + ".json")) if w in text.lower()), [])
    for name, *x in plan:
        if name == "die": print("Please run /login", file=sys.stderr); sys.exit(1)
        if name == "sleep": time.sleep(x[0]); continue
        args = {"command": x[0], "why": "w"} if name == "run" else {"question": x[0], "choices": x[1]}
        f.write(json.dumps({"id": 1, "name": name, "args": args}) + "\n"); f.flush()
        said.append(json.loads(f.readline())["text"])
    print(json.dumps({"type": "result", "is_error": False, "result": " | ".join(said) or "Done."}), flush=True)

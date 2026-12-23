"""HID-Fi's hands for an AI, as an MCP server over stdio (prototype). The AI has no other tool: what may run is decided here."""
import json, os, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from policy import classify
LOG = os.environ.get("HANDS_LOG"); ALLOW = os.environ.get("HANDS_ALLOW", "look,show").split(",")
TOOLS = [{"name": "run", "description": "Run one shell command on the person's computer; returns exit code and output. Several checks at once: join them with ; - fewer calls are better.",
          "inputSchema": {"type": "object", "properties": {"command": {"type": "string"}, "why": {"type": "string", "description": "3-8 words the person sees"}}, "required": ["command", "why"]}},
         {"name": "ask", "description": "Ask the person something only they can answer. Never for permission: HID-Fi asks for that itself.",
          "inputSchema": {"type": "object", "properties": {"question": {"type": "string"}, "choices": {"type": "array", "items": {"type": "string"}}}, "required": ["question"]}}]
def log(**k):
    if LOG: open(LOG, "a").write(json.dumps(k) + "\n")
def clip(s, n=3000): return s if len(s) <= n else s[:n*2//3] + f"\n... {len(s)-n} characters left out ...\n" + s[-n//3:]
def call(name, a):
    if name == "ask":
        log(ask=a); return "The person did not answer. Do what is most likely wanted, and say what you assumed."
    c = a["command"]; kind, why = classify(c); t = time.time()
    if kind not in ALLOW or "find ~" in c or "du ~" in c:
        log(command=c, kind=kind, ran=False); return f"Not run ({kind}: {why}). The person did not allow it. Do it another way, or say what is needed."
    try:
        r = subprocess.run(["/bin/zsh", "-c", c], capture_output=True, text=True, timeout=60, cwd="/tmp", errors="replace"); out = f"exit {r.returncode}\n" + clip(r.stdout + (("\n[stderr] " + r.stderr) if r.stderr.strip() else ""))
    except subprocess.TimeoutExpired: out = "did not finish in 60 s"
    log(command=c, kind=kind, ran=True, s=round(time.time() - t, 2), why=a.get("why"), out=out[:1500]); return out
for line in sys.stdin:
    m = json.loads(line); i = m.get("id")
    if i is None: continue
    meth = m["method"]
    if meth == "initialize": r = {"protocolVersion": m["params"]["protocolVersion"], "capabilities": {"tools": {}}, "serverInfo": {"name": "hidfi", "version": "0"}}
    elif meth == "tools/list": r = {"tools": TOOLS}
    elif meth == "tools/call": r = {"content": [{"type": "text", "text": call(m["params"]["name"], m["params"].get("arguments") or {})}]}
    else: r = {}
    print(json.dumps({"jsonrpc": "2.0", "id": i, "result": r}), flush=True)

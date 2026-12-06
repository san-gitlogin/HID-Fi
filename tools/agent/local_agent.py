"""A small local model drives the computer through HID-Fi: no cloud, no tokens billed, offline.

The hypothesis (docs/AI_CONTROL_RESEARCH.md): HID-Fi's observations are short text (a state
line, numbered controls, exact command output, "what changed"), so a model of a few billion
parameters running on this laptop can do everyday tasks that screenshot agents need a large
vision model for. Same tools as mcp_server.py, called in-process; Ollama's chat API with tools.

    python3 local_agent.py "What macOS version is this?"            # one task
    MODEL=qwen3:4b python3 local_agent.py ...

Memory guard (the owner's 18 GB Mac once panicked on a model that filled unified memory): the
model is loaded only with >= 5 GB available, with a capped context, and unloaded afterwards; a
run stops if available memory falls below 1.5 GB.
"""
import json
import os
import sys
import time
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mcp_server  # noqa: E402

MODEL = os.environ.get("MODEL", "qwen3:4b")
OLLAMA = "http://127.0.0.1:11434/api/chat"
NUM_CTX = 4096
LOAD_MIN_GB, RUN_MIN_GB = 5.0, 1.5
TOOLS_USED = ("see", "sh", "key", "click", "wait")

SYSTEM = ("You operate a real Mac through tools. Use them; never guess. Be brief. "
          "sh runs a shell command and returns its output. see reads the screen as text. "
          "Check every result: if exit is not 0, or it says no visible change, the step did not work - "
          "try another way. Key combos use GUI, CTRL, ALT, SHIFT (GUI+T). Find app commands with "
          "see menu and q = words; it shows the key combo. Never say done unless a tool result shows it. "
          "When you know the answer, reply with it in one short line and no tool call.")


def available_gb():
    out = os.popen("vm_stat").read()
    pages = {l.split(":")[0]: int(l.split(":")[1].strip().rstrip(".")) for l in out.splitlines()[1:] if ":" in l}
    free = pages.get("Pages free", 0) + pages.get("Pages inactive", 0) + pages.get("Pages speculative", 0)
    return free * 16384 / 2**30


def ollama_tools():
    out = []
    for t in mcp_server.TOOLS:
        if t["name"] in TOOLS_USED:
            schema = json.loads(json.dumps(t["inputSchema"]))
            schema.pop("additionalProperties", None)
            out.append({"type": "function", "function": {"name": t["name"], "description": t["description"],
                                                         "parameters": schema}})
    return out


def chat(messages):
    body = {"model": MODEL, "messages": messages, "tools": ollama_tools(), "stream": False, "think": False,
            "options": {"num_ctx": NUM_CTX, "temperature": 0}, "keep_alive": "2m"}
    req = urllib.request.Request(OLLAMA, data=json.dumps(body).encode(), headers={"Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=300) as r:
        return json.loads(r.read())


def unload():
    body = {"model": MODEL, "messages": [], "keep_alive": 0}
    try:
        urllib.request.urlopen(urllib.request.Request(OLLAMA, data=json.dumps(body).encode(),
                                                      headers={"Content-Type": "application/json"}), timeout=30).read()
    except Exception:
        pass


def loaded():
    try:
        with urllib.request.urlopen("http://127.0.0.1:11434/api/ps", timeout=5) as r:
            return any(m.get("name") == MODEL or m.get("model") == MODEL for m in json.loads(r.read()).get("models", []))
    except Exception:
        return False


def run(task, max_turns=10, agent=None):
    # A new load needs room; a model already resident only needs the running floor.
    import headroom
    why = headroom.check()
    if why:
        return {"ok": None, "why": why + " (guard)"}
    if not loaded() and available_gb() < LOAD_MIN_GB:
        return {"ok": None, "why": f"only {available_gb():.1f} GB available; not loading a model (guard)"}
    agent = agent or mcp_server.Agent()
    # qwen3 thinks aloud unless the USER turn says /no_think (the API's think flag is not enough)
    messages = [{"role": "system", "content": SYSTEM}, {"role": "user", "content": task + " /no_think"}]
    stats = {"turns": 0, "prompt_tokens": 0, "output_tokens": 0, "tool_calls": 0, "trace": []}
    t0 = time.monotonic()
    answer = ""
    for _ in range(max_turns):
        if available_gb() < RUN_MIN_GB:
            return {**stats, "ok": None, "why": "memory fell below the guard; stopped", "s": round(time.monotonic() - t0, 1)}
        r = chat(messages)
        stats["turns"] += 1
        stats["prompt_tokens"] += r.get("prompt_eval_count", 0)
        stats["output_tokens"] += r.get("eval_count", 0)
        msg = r["message"]
        messages.append({k: v for k, v in msg.items() if k in ("role", "content", "tool_calls")})
        calls = msg.get("tool_calls") or []
        if not calls:
            answer = msg.get("content", "").strip()
            if "</think>" in answer:              # some models think aloud even when asked not to
                answer = answer.split("</think>")[-1].strip()
            break
        for c in calls:
            fn = c["function"]["name"]
            args = c["function"].get("arguments") or {}
            if isinstance(args, str):
                try:
                    args = json.loads(args)
                except ValueError:
                    args = {}
            stats["tool_calls"] += 1
            text, _err = mcp_server.call(agent, fn, args)
            stats["trace"].append({"tool": fn, "args": args, "out": str(text)[:1500]})
            messages.append({"role": "tool", "content": str(text)[:4000], "tool_name": fn})
    return {**stats, "answer": answer, "s": round(time.monotonic() - t0, 1)}


if __name__ == "__main__":
    try:
        print(json.dumps(run(" ".join(sys.argv[1:]) or "Which app is in front?"), indent=1))
    finally:
        unload()

"""AUPT, prototype: a task that worked becomes a recipe HID-Fi runs by itself.

learn(request, log)  one Claude call, once: the commands that worked -> {name, says, params, steps[{run, save, check, why}]}
replay(recipe, vals) no AI: each step runs, its check decides, a value it prints can feed the next. A failed check stops it -
                     that is when Claude is called again, with exactly what failed.
Safety: every filled-in command goes through policy.classify at each run; values are passed as environment variables, never
pasted into the command text, so a value cannot become a command."""
import json, os, re, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from policy import classify
from compare import claude, RULE
LEARN = """Turn this finished task into a recipe the person's computer can repeat WITHOUT any AI, on another day, when the content has changed. Reply with ONLY JSON:
{"name":"2-5 words","says":["3 short ways a person would ask for it"],"params":[{"name":"UPPER_CASE","ask":"short question","default":"value from this time"}],
"steps":[{"why":"3-8 words","run":"one shell line","save":"UPPER_CASE variable that receives its trimmed stdout, or omit","check":"shell test, exit 0 only if this step truly worked"}]}
Rules: """ + RULE + """ Only tools seen working below. Values that change (names, latest item, dates) are looked up again each time, never copied from the results. Parameters and saved values are environment variables: use "$NAME" in double quotes; URL-encode with: jq -rn --arg q "$NAME" '$q|@uri'. A step that finds nothing must fail its check. As few steps as possible. The last step does what the person wanted to see (open ...)."""
def learn(request, log):
    x = claude(["--system-prompt", "You write precise, repeatable recipes.", "--setting-sources", "", "--strict-mcp-config", "--tools="], LEARN + "\n\nThe person asked: " + request + "\nWhat was run, in order:\n" + "\n".join(f"- [{'worked' if l.get('ran') else 'was blocked in this test, but is right'}] {l['command']}\n  -> {l.get('out','')[:500]}" for l in log))
    s = x["result"]; return json.loads(s[s.index("{"):s.rindex("}")+1]), x
def replay(rec, vals=None, allow=("look", "show"), dry_show=True, say=print):
    env = dict(os.environ); env.update({p["name"]: p["default"] for p in rec["params"]}); env.update(vals or {}); t = time.time()
    for i, st in enumerate(rec["steps"]):
        k, why = classify(st["run"]); kc, _ = classify(st.get("check") or "true")
        if k not in allow or kc != "look": return {"ok": False, "step": i, "why": f"needs the person: {k} ({why}) / check {kc}", "s": time.time()-t}
        if k == "show" and dry_show:
            shown = subprocess.run(["/bin/zsh", "-c", "open() { print -r -- \"$@\"; }; " + st["run"]], capture_output=True, text=True, env=env, timeout=60).stdout.strip(); say(f"   would show: {shown}"); env[st.get("save") or "_X"] = shown; continue
        r = subprocess.run(["/bin/zsh", "-c", st["run"]], capture_output=True, text=True, env=env, timeout=60, errors="replace")
        if st.get("save"): env[st["save"]] = r.stdout.strip()
        ok = subprocess.run(["/bin/zsh", "-c", st.get("check") or "true"], capture_output=True, env=env, timeout=60).returncode == 0
        say(f"   {i+1}. {st['why']}: {'ok' if ok else 'CHECK FAILED'} {env.get(st.get('save') or '', '')[:90]!r}")
        if not ok: return {"ok": False, "step": i, "why": f"check failed: {st.get('check')}", "out": (r.stdout + r.stderr)[-400:], "s": time.time()-t}
    return {"ok": True, "s": time.time()-t}

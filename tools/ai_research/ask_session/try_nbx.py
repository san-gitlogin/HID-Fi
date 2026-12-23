import json,compare,routine
R="find the YouTube channel THE NBX, find its latest live stream and open it on my screen, I want to watch it"
t,dt,taps,n,a=compare.new("!"+R); print(f"first time: {dt:.1f}s, tokens in {t['in']}, ${t['usd']:.4f}\n  {a[:250]!r}")
rec,x=routine.learn(R,[l for l in compare.LAST if l.get("command")]); print(f"learning, once: ${x['total_cost_usd']:.4f}"); print(json.dumps(rec,indent=1)[:2600]); json.dump(rec,open("/tmp/nbx.json","w"))
for v in (None,None,{rec["params"][0]["name"]:"NASA"} if rec["params"] else None): print("replay",v or "(as learned)"); print("  ",routine.replay(rec,v))

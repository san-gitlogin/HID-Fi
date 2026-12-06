"""R11: can a small LOCAL model run the computer through HID-Fi? Same tasks and success checks as
bench.py, driven by tools/agent/local_agent.py (Ollama, on this laptop, no cloud).

    python3 bench_local.py <scratch-folder> <model> [rounds] [--only=a,b]

Input tasks wait for the owner to be idle (broker owner_idle >= 120 s) and are skipped otherwise.
Results: local_<model>.jsonl in the scratch folder. Memory guard: see local_agent.py.
"""
import json
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "agent"))
OUT, MODEL = sys.argv[1], sys.argv[2]
os.environ["MODEL"] = MODEL
ROUNDS = int(sys.argv[3]) if len(sys.argv) > 3 and sys.argv[3].isdigit() else 1
sys.argv = [sys.argv[0], OUT] + [a for a in sys.argv[3:] if a.startswith("--only")]
import bench  # noqa: E402  (its tasks, setups and checks)
import router  # noqa: E402
ROUTE = "--route" in sys.argv[0:] or os.environ.get("HIDFI_ROUTE") == "1"
import local_agent  # noqa: E402
from broker import Client  # noqa: E402

INPUT_FREE = {"front"}            # tasks that only read: safe while the owner is at the computer


def main():
    path = os.path.join(OUT, f"{'routed' if ROUTE else 'local'}_{MODEL.replace(':', '_')}.jsonl")
    board = Client()
    try:
        for _ in range(ROUNDS):
            for task in bench.TASKS:
                if task["id"] not in INPUT_FREE and board({"broker": "owner_idle"})["seconds"] < 120:
                    print(json.dumps({"task": task["id"], "skipped": "owner is using the computer"}), flush=True)
                    continue
                bench.close_textedit_extras()
                task["setup"]()
                time.sleep(0.5)
                r = local_agent.run(task["prompt"])
                routed = "local"
                if ROUTE:
                    accept, why = router.grounded(r.get("answer", ""), r.get("trace") or [])
                    if not accept:                     # escalate: the same task, the cloud model
                        task["setup"]()
                        time.sleep(0.5)
                        bench.LEAN = True
                        c = bench.run(task, "hidfi")
                        routed = f"cloud ({why})"
                        r = {"answer": c.get("answer", ""), "turns": (r.get("turns") or 0), "s": (r.get("s") or 0) + c["s"],
                             "cloud_in": c["in_tok"], "cloud_out": c["out_tok"], "cloud_usd": c["usd"], "trace": r.get("trace")}
                        ok_cloud = c["ok"]
                ok = bool(task["check"](r.get("answer", ""))) if r.get("ok") is not None or "answer" in r else None
                if ROUTE and routed != "local":
                    ok = ok_cloud
                bench.close_textedit_extras()
                row = {"task": task["id"], "model": MODEL, "ok": ok, "routed": routed if ROUTE else "local",
                       "cloud_in": r.get("cloud_in", 0), "cloud_usd": r.get("cloud_usd", 0),
                       **{k: r.get(k) for k in ("turns", "tool_calls", "prompt_tokens", "output_tokens", "s", "why", "trace")},
                       "answer": (r.get("answer") or "")[:120]}
                with open(path, "a") as f:
                    f.write(json.dumps(row) + "\n")
                print(json.dumps({k: v for k, v in row.items() if k not in ("answer", "trace")}), flush=True)
    finally:
        local_agent.unload()


if __name__ == "__main__":
    main()

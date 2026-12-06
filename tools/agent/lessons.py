"""Learn from surprises (docs/AI_CONTROL_RESEARCH.md, idea 10): the system around the model
learns, because the model itself cannot be retrained by its user.

A lesson is one line the model wrote after it was surprised and found the fix, keyed by the
words that say when it applies ("zsh ls", "TextEdit fonts", "powershell 5.1 Get-ChildItem").
It comes back by itself the next time those words match what the agent is doing, earns weight
when the step it was shown for then succeeds, loses weight when it fails anyway, and is
dropped once it has been wrong more often than right.

Stored locally (~/.hidfi-agent/lessons.jsonl, this user only). Never holds command output or
screen text - only what the model chose to write as the lesson.
"""
import json
import os
import re
import time

PATH = os.environ.get("HIDFI_LESSONS", os.path.expanduser("~/.hidfi-agent/lessons.jsonl"))
MAX_LEN = 200
RECALL = 3
DROP_BELOW = -2


def words(text):
    return set(re.findall(r"[a-z0-9_.+-]+", text.lower()))


class Lessons:
    def __init__(self, path=PATH):
        self.path = path
        self.items = []
        if os.path.exists(path):
            with open(path, encoding="utf-8") as f:
                self.items = [json.loads(l) for l in f if l.strip()]

    def _save(self):
        os.makedirs(os.path.dirname(self.path), mode=0o700, exist_ok=True)
        tmp = self.path + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            for it in self.items:
                f.write(json.dumps(it, ensure_ascii=False) + "\n")
        os.chmod(tmp, 0o600)
        os.replace(tmp, self.path)

    def learn(self, when, lesson):
        when, lesson = " ".join(when.split())[:80], " ".join(lesson.split())[:MAX_LEN]
        if not when or not lesson:
            return "a lesson needs both: when it applies, and what to do"
        for it in self.items:                     # the same lesson again: strengthen, do not duplicate
            if it["when"].lower() == when.lower() and it["lesson"].lower() == lesson.lower():
                it["weight"] += 1
                self._save()
                return f"already known (#{it['id']}), weight {it['weight']}"
        nid = max((it["id"] for it in self.items), default=0) + 1
        self.items.append({"id": nid, "when": when, "lesson": lesson, "weight": 1, "shown": 0,
                           "helped": 0, "failed": 0, "t": int(time.time())})
        self._save()
        return f"learned #{nid}"

    def recall(self, context):
        """Lessons whose when-words all appear in the context, strongest first."""
        cw = words(context)
        hits = [it for it in self.items if words(it["when"]) and words(it["when"]) <= cw]
        hits.sort(key=lambda it: (-it["weight"], -it["t"]))
        return hits[:RECALL]

    def outcome(self, shown_ids, ok):
        """After a step that was shown these lessons: success earns weight, failure costs it."""
        if not shown_ids:
            return
        keep = []
        for it in self.items:
            if it["id"] in shown_ids:
                it["shown"] += 1
                it["helped" if ok else "failed"] += 1
                it["weight"] += 1 if ok else -1
            if it["weight"] > DROP_BELOW:
                keep.append(it)
        self.items = keep
        self._save()

    @staticmethod
    def render(hits):
        return "\n".join(f"lesson #{it['id']} ({it['when']}): {it['lesson']}" for it in hits)

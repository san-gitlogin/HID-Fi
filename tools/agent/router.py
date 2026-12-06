"""Local first, cloud when the evidence is missing (R11 follow-up).

A small local model answers most simple tasks for free but sometimes says things no tool showed
("Done." with no visible change; "3" when the listing had four lines). The router accepts its
answer only when the tool results back it; otherwise the task goes to the larger model.

Pure: works on a run's trace (local_agent.run: [{"tool", "args", "out"}]) and final answer.
"""
import re

FAIL_MARKS = ("no visible change", "not pressed", "refused", "not clicked", "still running", "no element",
              "no visible text", "Error", "not yet after")


def _exit_code(out):
    m = re.match(r"(?:stopped after [\d.]+s \(Ctrl\+C\), )?exit (-?\d+)", out)
    return int(m.group(1)) if m else None


def grounded(answer, trace):
    """(accept, reason). Accept only an answer the tools showed."""
    if not trace:
        return False, "no tool was used"
    a = answer.strip()
    if not a:
        return False, "no answer"
    # A small model that gives up ("TextEdit has no Fonts panel") has not done the task.
    if re.search(r"\b(cannot|can't|unable|not able|isn't|is not|does not have|no such|not an app)\b", a, re.I):
        return False, "the answer gives up"
    last = trace[-1]["out"]
    # A claim of success needs a last step that succeeded.
    claims_done = re.search(r"\b(done|opened|showing|created|renamed|finished)\b", a, re.I)
    if claims_done:
        code = _exit_code(last)
        if code not in (None, 0) or any(m in last for m in FAIL_MARKS):
            return False, "claims done after a step that did not work"
        if code is None and "+ " not in last and "clicked" not in last and "true after" not in last:
            return False, "claims done with no change shown"
    # Every number and every name-like word of a factual answer must appear in some tool output.
    outs = "\n".join(t["out"] for t in trace)
    numbers = re.findall(r"\d+(?:\.\d+)*", a)
    missing = [n for n in numbers if n not in outs]
    if missing:
        return False, f"{', '.join(missing)} appear in no tool output"
    return True, "every number in the answer was shown by a tool"

"""Causal perception: which of the OS's change notifications did the agent's own input cause?

The agent knows when each of its inputs entered the computer (it sent it through the
board). The OS reports changes (accessibility notifications, later screen damage) with
the time they arrived. Every notification is labelled:

    caused      inside an input's effect window, from an element that is not live
    live        from an element that changed on its own while nobody acted (learned
                from a quiet baseline: a terminal scrolling, a clock, a progress bar)
    background  everything else (other apps, the person)

Pure functions; tools/ai_research/causal_exp.py runs the measurement.
"""
from collections import Counter


def live_keys(baseline, min_count=2):
    """Elements that changed at least min_count times with no input at all."""
    c = Counter(e["key"] for e in baseline)
    return {k for k, n in c.items() if n >= min_count}


def attribute(inputs, events, window, live=frozenset(), lag=0.0):
    """inputs: [{"t0": sent, "t1": board done}], events: [{"t", "key", ...}] (both sorted by time).
    An event is caused when t0 + lag <= t <= t1 + window for some input. Returns labels."""
    labels, j = [], 0
    spans = sorted((i["t0"] + lag, i["t1"] + window) for i in inputs)
    for e in events:
        if e["key"] in live:
            labels.append("live")
            continue
        while j < len(spans) and spans[j][1] < e["t"]:
            j += 1
        hit = any(a <= e["t"] <= b for a, b in spans[j:j + 3])
        labels.append("caused" if hit else "background")
    return labels


def score(labels, truth):
    """truth: True where the event really came from the agent's input."""
    tp = sum(1 for l, t in zip(labels, truth) if l == "caused" and t)
    fp = sum(1 for l, t in zip(labels, truth) if l == "caused" and not t)
    fn = sum(1 for l, t in zip(labels, truth) if l != "caused" and t)
    precision = tp / (tp + fp) if tp + fp else 1.0
    recall = tp / (tp + fn) if tp + fn else 1.0
    return {"tp": tp, "fp": fp, "fn": fn, "precision": round(precision, 4), "recall": round(recall, 4)}


def percentiles(xs, ps=(50, 90, 99)):
    if not xs:
        return {}
    s = sorted(xs)
    return {f"p{p}": round(s[min(len(s) - 1, int(len(s) * p / 100))], 1) for p in ps}


def attribute_online(inputs, events, window, live=frozenset(), k=2):
    """The same labels, decided as events arrive, with no baseline needed.

    An element that changes while no input is in flight counts a "quiet" change; after k
    quiet changes it is live from then on. Only the past is used, as a running agent must.
    Returns (labels, live set at the end)."""
    spans = sorted((i["t0"], i["t1"] + window) for i in inputs)
    live, quiet, labels, j = set(live), {}, [], 0
    for e in events:
        while j < len(spans) and spans[j][1] < e["t"]:
            j += 1
        inside = any(a <= e["t"] <= b for a, b in spans[j:j + 3])
        if e["key"] in live:
            labels.append("live")
        elif inside:
            labels.append("caused")
        else:
            labels.append("background")
            quiet[e["key"]] = quiet.get(e["key"], 0) + 1
            if quiet[e["key"]] >= k:
                live.add(e["key"])
    return labels, live

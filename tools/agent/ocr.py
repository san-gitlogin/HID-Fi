"""Rung 3 of the ladder: words on screen, read by the OS's own text recognition (Apple Vision),
for apps whose accessibility says little (only 33% of macOS apps support it fully - Screen2AX;
Preview labelled 15% of its buttons here). Text and boxes, never a picture sent to the model.

Captures only the front window (the window server, Screen Recording permission), recognises
lines, and maps each box to screen points so `click text="..."` can aim at it.
"""
import Quartz
import Vision

import mac_ax


def front_window_info():
    pid = mac_ax.front_pid()
    for w in Quartz.CGWindowListCopyWindowInfo(
            Quartz.kCGWindowListOptionOnScreenOnly | Quartz.kCGWindowListExcludeDesktopElements, Quartz.kCGNullWindowID):
        if w.get("kCGWindowOwnerPID") == pid and w.get("kCGWindowLayer") == 0:
            return w
    return None


def lines(min_conf=0.4):
    """[(text, (x, y) centre in screen points, confidence)] for the front window, top to bottom."""
    w = front_window_info()
    if w is None:
        return []
    b = w["kCGWindowBounds"]
    img = Quartz.CGWindowListCreateImage(Quartz.CGRectNull, Quartz.kCGWindowListOptionIncludingWindow,
                                         w["kCGWindowNumber"], Quartz.kCGWindowImageBoundsIgnoreFraming)
    if img is None:
        return []
    req = Vision.VNRecognizeTextRequest.alloc().init()
    req.setRecognitionLevel_(Vision.VNRequestTextRecognitionLevelAccurate)
    req.setUsesLanguageCorrection_(False)            # UI labels are not prose
    handler = Vision.VNImageRequestHandler.alloc().initWithCGImage_options_(img, None)
    ok, _err = handler.performRequests_error_([req], None)
    out = []
    for obs in (req.results() or []):
        cand = obs.topCandidates_(1)
        if not cand:
            continue
        c = cand[0]
        if c.confidence() < min_conf:
            continue
        bb = obs.boundingBox()                       # normalised, origin bottom-left
        cx = b["X"] + (bb.origin.x + bb.size.width / 2) * b["Width"]
        cy = b["Y"] + (1 - (bb.origin.y + bb.size.height / 2)) * b["Height"]
        out.append((str(c.string()), (cx, cy), float(c.confidence()), c, b))
    out.sort(key=lambda t: (round(t[1][1] / 8), t[1][0]))
    return out


def _sub_point(entry, text):
    """Centre of `text` inside a recognised line (Vision boxes any substring), so "gamma" in
    "gamma delta" is clicked on "gamma", not on the middle of the line."""
    s, centre, _conf, cand, b = entry
    i = s.lower().find(text.lower())
    if i < 0:
        return centre
    from Foundation import NSMakeRange
    box, _err = cand.boundingBoxForRange_error_(NSMakeRange(i, len(text)), None)
    if box is None:
        return centre
    bb = box.boundingBox()
    return (b["X"] + (bb.origin.x + bb.size.width / 2) * b["Width"],
            b["Y"] + (1 - (bb.origin.y + bb.size.height / 2)) * b["Height"])


def find(text, found=None):
    """The best on-screen match for text, as (line text, point): an exact line first (its
    centre), then a line containing it (the substring's own centre)."""
    found = found if found is not None else lines()
    t = text.strip().lower()
    exact = [f for f in found if f[0].strip().lower() == t]
    if exact:
        return exact[0][0], exact[0][1]
    part = sorted((f for f in found if t in f[0].lower()), key=lambda f: len(f[0]))
    return (part[0][0], _sub_point(part[0], text.strip())) if part else None

"""E2: what a screenshot costs Claude on this Mac - full screen and each window, logical vs Retina.
Reads window bounds only (no pixels, no titles). Claude high-res tier: 28x28 patches, long edge <= 2576,
at most 4784 patches (platform.claude.com/docs/en/build-with-claude/vision)."""
import math
import Quartz
from AppKit import NSScreen

def tokens(w, h):
    s = min(1, 2576 / max(w, h)); w2, h2 = w * s, h * s
    while math.ceil(w2 / 28) * math.ceil(h2 / 28) > 4784:
        w2 *= 0.99; h2 *= 0.99
    return math.ceil(w2 / 28) * math.ceil(h2 / 28)

for sc in NSScreen.screens():
    f, k = sc.frame(), sc.backingScaleFactor()
    W, H = int(f.size.width), int(f.size.height)
    print(f"screen {W}x{H} pts @{k:g}x: logical {tokens(W, H)} tok, native {tokens(W * k, H * k)} tok")
for w in Quartz.CGWindowListCopyWindowInfo(Quartz.kCGWindowListOptionOnScreenOnly | Quartz.kCGWindowListExcludeDesktopElements, Quartz.kCGNullWindowID):
    b = w["kCGWindowBounds"]; W, H = int(b["Width"]), int(b["Height"])
    if w.get("kCGWindowLayer", 1) == 0 and W >= 200 and H >= 150:
        print(f"{w.get('kCGWindowOwnerName', '?'):15} {W}x{H} pts: logical {tokens(W, H)} tok, Retina {tokens(W * 2, H * 2)} tok")

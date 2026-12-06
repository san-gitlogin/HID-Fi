"""Live check that owner presence can FALL: a check that only ever shows "idle" would also pass
with a dead presence thread (2026-12-06: the first test of it could not fail). Posts one
zero-distance mouse event - input the broker did not send, as a person's would be - and
requires owner_idle to drop to about a second. Moves nothing; needs the broker running.
"""
import sys
import time

import Quartz

from broker import Client

b = Client()
before = b({"broker": "owner_idle"})["seconds"]
p = Quartz.CGEventGetLocation(Quartz.CGEventCreate(None))
Quartz.CGEventPost(Quartz.kCGHIDEventTap, Quartz.CGEventCreateMouseEvent(None, Quartz.kCGEventMouseMoved, p, 0))
time.sleep(1.0)
after = b({"broker": "owner_idle"})["seconds"]
ok = after < 2.0
print(f"owner idle {before}s -> {after}s after a simulated person: {'OK' if ok else 'BROKEN - presence is not seeing people'}")
sys.exit(0 if ok else 1)

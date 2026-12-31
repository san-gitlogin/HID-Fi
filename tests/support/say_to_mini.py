"""A sentence through the air to the Mini of this computer's own home (D-79): before a release with a new Mini program, by hand.

say_to_mini.py <volume> <seconds after> "<voice>|<text>" ... : says it, and what the Companion made of it. Volume is always put back."""
import subprocess,sys,time,signal,os,re
import spoken
osa=lambda c:subprocess.run(["osascript","-e",c],capture_output=True,text=True).stdout.strip()
LOG=os.path.expanduser("~/Library/Application Support/HID-Fi Companion/companion.log")
v0,m0=osa("output volume of (get volume settings)"),osa("output muted of (get volume settings)")
signal.signal(signal.SIGTERM,lambda *_:sys.exit(1))
front=lambda:osa('tell application "System Events" to get name of first process whose frontmost is true')
try:
    osa(f"set volume output volume {int(sys.argv[1])} without output muted")
    for s in sys.argv[3:]:
        v,t=s.split("|"); at=os.path.getsize(LOG); f0=front()
        if t.endswith((".wav",".aiff")): subprocess.run(["afplay",t])
        else: spoken.say("-v",v,t)
        t0=time.time(); got=[]
        while time.time()-t0<float(sys.argv[2]):
            with open(LOG) as f:
                f.seek(at); new=[re.sub(r"^\d+ \w+ +\S+ ","",x.strip()) for x in f if "Mini " in x or "task" in x.lower()]
            if len(new)>len(got): got=new; print(f"   {time.time()-t0:4.1f} s: {new[-1][:110]}",flush=True)
            if front()!=f0: print(f"   {time.time()-t0:4.1f} s: in front now: {front()}",flush=True); f0=front()
            time.sleep(.15)
        print(("OK  " if got else "NONE"),v,"|",os.path.basename(t),flush=True)
finally: osa(f"set volume output volume {v0} {'with' if m0=='true' else 'without'} output muted")

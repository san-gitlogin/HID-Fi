"""A computer running HID-Fi Companion, for the dashboard's Screen scenarios.

The real app (companion/) sends H.264, which Playwright's Chromium cannot decode,
so this stands in with a second page in the same browser: an animated canvas
sent over a real RTCPeerConnection (VP8, which the dashboard's viewer accepts
after H.264). Its signaling socket is played by `route_web_socket`, speaking the
app's protocol (companion/crates/hidfi-stream/src/server.rs):

  hello -> ready | error ;  offer -> answer ;  stats every second ;  end
  display -> display (a computer with several displays; `displays=n`)
  ask      -> asked (D-27: Claude Code on the computer; `ask_reply`, None = no answer)
  audio    (docs/AUDIO.md) with ready and on `set_sound`; a test tone in the
           picture's stream when the viewer asks for sound (`sound=None`: an app
           from before sound - no audio state, the audio section declined)

`behaviour` decides what it does with a viewer:
  "live"          accept: ready, answer, stats
  "refuse:<why>"  answer the hello with {"t":"error","reason":why}
  "silent"        accept the socket, say nothing (the viewer times out)
  "end:<why>"     accept, then end the session at once with that reason

The certificate is the page's own, so the board model is told its real
fingerprint and the dashboard's man-in-the-middle check runs for real.
"""
import json
import socket

PAGE = """<!doctype html><canvas id=c width=640 height=360></canvas><script>
const c=document.getElementById('c'),g=c.getContext('2d');let t=0;
setInterval(()=>{g.fillStyle='#0d1119';g.fillRect(0,0,640,360);g.fillStyle='#00d2ff';
  g.fillRect((t*9)%640,0,40,360);g.fillStyle='#fff';g.font='40px sans-serif';g.fillText('HID-Fi '+t,30,80);t++;},66);
window.CERT=null;
RTCPeerConnection.generateCertificate({name:'ECDSA',namedCurve:'P-256'}).then(x=>{window.CERT=x;});
window.answerOffer=async(offer,ip,sound)=>{
  const pc=new RTCPeerConnection({certificates:[window.CERT]});
  window.PC=pc;
  const track=c.captureStream(15).getVideoTracks()[0];
  await pc.setRemoteDescription({type:'offer',sdp:offer});
  const trs=pc.getTransceivers();
  const tr=trs.find(x=>x.receiver.track.kind==='video')||trs[0];
  const stream=new MediaStream([track]);
  await tr.sender.replaceTrack(track);
  tr.sender.setStreams(stream);
  tr.direction='sendonly';
  // Sound, in the picture's stream as the app sends it: a quiet tone.
  const at=trs.find(x=>x.receiver.track.kind==='audio');
  if(at){
    if(sound){
      const ac=new AudioContext(),o=ac.createOscillator(),g=ac.createGain(),d=ac.createMediaStreamDestination();
      g.gain.value=0.05;o.connect(g).connect(d);o.start();window.TONE=ac;
      const a=d.stream.getAudioTracks()[0];stream.addTrack(a);
      await at.sender.replaceTrack(a);at.sender.setStreams(stream);at.direction='sendonly';
    }else at.direction='inactive';
  }
  await pc.setLocalDescription(await pc.createAnswer());
  await new Promise(r=>{if(pc.iceGatheringState==='complete')return r();
    pc.onicegatheringstatechange=()=>{if(pc.iceGatheringState==='complete')r();};setTimeout(r,3000);});
  // Chromium hides host addresses behind random .local names; the viewer is in
  // the same browser and may not be able to resolve them, so name the address.
  return pc.localDescription.sdp.replace(/[0-9a-f-]{36}\\.local/g, ip);
};
</script>"""


def lan_ip():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(("10.255.255.255", 9))
        return s.getsockname()[0]
    except OSError:
        return "127.0.0.1"
    finally:
        s.close()


class FakePc:
    def __init__(self, browser, app, behaviour="live", displays=1, size=(640, 360), sound="on", mic="off"):
        """`app` is the companion_sim.FakeApp whose ip/port/fp the board hands out.
        `displays`: how many monitors it has (main first, as the app lists them).
        `size`: the picture it sends (a portrait monitor is taller than wide)."""
        self.ctx = browser.new_context()
        self.page = self.ctx.new_page()
        self.page.set_content(PAGE.replace("640", str(size[0])).replace("360", str(size[1])))
        self.page.wait_for_function("window.CERT !== null")
        fp = self.page.evaluate("CERT.getFingerprints().find(f => f.algorithm === 'sha-256').value")
        self.fp = fp.replace(":", "").lower()
        self.app = app
        app.fp = self.fp
        self.behaviour = behaviour
        self.ip = lan_ip()
        self.sockets = []
        self.hellos = []
        sizes = [(3024, 1964), (2560, 1440), (1080, 1920), (1920, 1080)]
        self.displays = [{"id": i + 1, "name": "Built-in display" if i == 0 else f"Display {i + 1}",
                          "width": sizes[i][0], "height": sizes[i][1], "main": i == 0} for i in range(displays)]
        self.asked = []          # display ids viewers asked for, in order
        # The app's sound switches (None: an app from before sound).
        self.sound = None if sound is None else {"system": sound, "mic": mic, "why": {"system": None, "mic": None}}
        self.offers = []         # each viewer's offer SDP
        self.prompts = []        # D-27: what each ask carried
        self.ask_reply = None    # D-27: {"text": ..., "code": n} or {"error": ...}
        # D-57: letters put into its window. None: an app from before that. "": all of it goes in; else the error it says.
        self.inserts, self.insert_held, self.inserted = None, False, []
        self.puts = None                      # D-58: None - an app from before; "" - it types them; "held"; else why not
        self.talks = False       # a Companion with conversations (docs/AI_NEXT.md); before v4.10 it ignores "task"
        self.conv, self.talk_log, self.talkers, self.told = 0, [], [], []
        self.slow_look = False   # "what were we talking about?" is answered late: see let_look()
        self.look_waits = False  # ... later still: only when the scenario says so
        self.held = []           # the sockets that wait for it, each with the answer as it was when asked
        self.recipes = []        # the tasks this computer remembers
        self.presses = {}        # id -> what the board is to press, until a dashboard takes it (task.rs `take`)
        self.mute_meant = False  # never answers which task was meant
        self.meant = None        # {"text", "id", "name", "values"}: words that can only mean one (recipe.rs `meant`)
        self.runs = []           # D-28: commands run hidden
        self.run_reply = None    # D-28: {"text": ..., "code": n} or {"error": ...}
        self.showing = {}        # socket -> display id it is shown

    def serve(self, viewer_page):
        url = f"ws://{self.app.ip}:{self.app.port}/"
        viewer_page.route_web_socket(url, self._socket)

    def _socket(self, ws):
        self.sockets.append(ws)

        def on_message(msg):
            try:
                m = json.loads(msg)
            except (TypeError, ValueError):
                return
            if m.get("t") == "hello":
                self.hellos.append(m)
                if self.behaviour.startswith("refuse:"):
                    ws.send(json.dumps({"t": "error", "reason": self.behaviour.split(":", 1)[1]}))
                    ws.close()
                elif self.behaviour.startswith("end:"):
                    # Accepts, then cannot capture (e.g. macOS Screen Recording not allowed).
                    ws.send(json.dumps({"t": "ready", "displays": self.displays, "display": self.displays[0]["id"]}))
                    ws.send(json.dumps({"t": "end", "reason": self.behaviour.split(":", 1)[1]}))
                elif self.behaviour == "live":
                    self.showing[id(ws)] = self.displays[0]["id"]
                    ready = {"t": "ready", "displays": self.displays, "display": self.displays[0]["id"]}
                    if self.sound is not None:
                        ready["audio"] = self.sound
                    if self.talks:
                        ready["talks"] = True
                    if self.inserts is not None:
                        ready["inserts"] = True
                    if self.puts is not None:
                        ready["puts"] = True
                    ws.send(json.dumps(ready))
            elif m.get("t") == "offer" and self.behaviour == "live":
                self.offers.append(m["sdp"])
                sdp = self.page.evaluate("([o, ip, s]) => answerOffer(o, ip, s)", [m["sdp"], self.ip, self.sound is not None])
                ws.send(json.dumps({"t": "answer", "sdp": sdp}))
                ws.send(json.dumps({"t": "stats", "fps": 15}))
            elif m.get("t") == "display":
                self.asked.append(m.get("id"))
                if any(d["id"] == m.get("id") for d in self.displays):
                    self.showing[id(ws)] = m["id"]
                    ws.send(json.dumps({"t": "display", "id": m["id"], "fallback": False}))
            elif m.get("t") == "ask":             # D-27: Claude Code on this computer, as ask_reply says
                self.prompts.append(m.get("prompt", ""))
                if self.ask_reply is not None:
                    ws.send(json.dumps({"t": "asked", **self.ask_reply}))
                    ws.close()
            elif m.get("t") == "insert" and self.inserts is not None:
                self.inserted.append(m["text"])
                self.insert_ws, n = ws, len(m["text"])
                if self.insert_held:
                    ws.send(json.dumps({"t": "inserting", "typed": 3, "of": n}))
                elif self.inserts in ("", "front"):
                    ws.send(json.dumps({"t": "inserted", "typed": n if not self.inserts else 4, "of": n, **({"error": "front"} if self.inserts else {})}))
                    ws.close()
                else:
                    ws.send(json.dumps({"t": "inserted", "typed": 0, "of": n, "error": self.inserts}))
                    ws.close()
            elif m.get("t") == "stop" and self.insert_held:
                ws.send(json.dumps({"t": "inserted", "typed": 3, "of": 9, "error": "stopped"}))
                ws.close()
            elif m.get("t") in ("task", "task_since") and self.talks:
                # docs/AI_NEXT.md: the conversation, as server.rs `talk` keeps it. What happens is the scenario's (happen()).
                if m["t"] == "task_since" and self.slow_look:
                    self.held.append((ws, json.dumps({"t": "task", "conv": self.conv, "upto": len(self.talk_log), "events": self.talk_log})))
                    return
                if m["t"] == "task":
                    self.let_look()         # at the worst moment: just before the answer to the new request
                    first = {"t": "asked_for", "text": m["request"]}
                    if self.meant and m["request"] == self.meant["text"] and not m.get("fresh"):
                        first.update(mine=True, asked=True, name=self.meant["name"])
                    self.conv, self.talk_log = self.conv + 1, [first]
                if not self.talk_log:
                    ws.send(json.dumps({"t": "task", "none": True}))
                    ws.close()
                    return
                self.told.append(m)
                if ws not in self.talkers:
                    self.talkers.append(ws)
                at = m.get("from", 0) if m["t"] == "task_since" and m.get("conv") == self.conv else 0
                ws.send(json.dumps({"t": "task", "conv": self.conv, "upto": len(self.talk_log), "events": self.talk_log[at:]}))
            elif m.get("t") in ("recipes", "recipe_save", "recipe_forget", "recipe_meant") and self.talks:
                # src/recipe.rs: always the whole list, as it is now.
                self.told.append(m)
                out = {"t": "recipes"}
                if m["t"] == "recipe_save":
                    if not m["recipe"].get("name"):
                        out["error"] = "it needs a name of up to 60 letters"
                    else:
                        rec = dict(m["recipe"], id=m["recipe"].get("id") or f"r{len(self.recipes) + 1}")
                        self.recipes = [x for x in self.recipes if x["id"] != rec["id"]] + [rec]
                        out["saved"] = rec["id"]
                        # As task.rs `kept`: said in the conversation that wrote it down, once.
                        last = next((e for e in reversed(self.talk_log) if e["t"] in ("recipe", "kept")), {})
                        if last.get("t") == "recipe" and (last.get("recipe") or {}).get("steps") == rec["steps"]:
                            self.happen({"t": "kept", "id": rec["id"], "name": rec["name"], "updated": bool(m["recipe"].get("id"))})
                if m["t"] == "recipe_meant" and self.mute_meant:
                    return
                if m["t"] == "recipe_meant" and self.meant and m["text"] == self.meant["text"]:
                    out["meant"] = {"id": self.meant["id"], "values": self.meant["values"]}
                if m["t"] == "recipe_forget":
                    self.recipes = [x for x in self.recipes if x["id"] != m["id"]]
                ws.send(json.dumps(dict(out, list=self.recipes)))
                if ws not in self.talkers:
                    ws.close()
            elif m.get("t") == "recipe_change" and self.talks:
                self.told.append(m)
                rec = next(x for x in self.recipes if x["id"] == m["id"])
                self.conv, self.talk_log = self.conv + 1, [{"t": "asked_for", "text": m["text"], "change": True,
                                                            "from": {"id": rec["id"], "name": rec["name"]}}]
                self.talkers.append(ws)
                ws.send(json.dumps({"t": "task", "conv": self.conv, "upto": 1, "events": self.talk_log}))
            elif m.get("t") == "recipe_run" and self.talks:
                self.told.append(m)
                self.let_look()
                rec = next(x for x in self.recipes if x["id"] == m["id"])
                self.conv, self.talk_log = self.conv + 1, [{"t": "asked_for", "mine": True, "from": {"id": rec["id"], "name": rec["name"]}, "text": ": ".join(
                    [rec["name"], ", ".join(m["values"].values())]).rstrip(": ")}]
                self.talkers.append(ws)
                ws.send(json.dumps({"t": "task", "conv": self.conv, "upto": 1, "events": self.talk_log}))
            elif m.get("t") == "press_take" and ws in self.talkers:
                todo = self.presses.pop(m["id"], None)
                if todo is not None:
                    ws.send(json.dumps({"t": "press_go", "id": m["id"], "do": todo}))
            elif m.get("t") == "press_insert" and ws in self.talkers and self.puts is not None:
                self.told.append(m)              # D-58: a text of the AI's that no key makes, put in here
                if self.puts != "held":
                    ws.send(json.dumps({"t": "press_inserted", "id": m["id"], "n": m["n"], "ok": not self.puts, "text": self.puts}))
            elif m.get("t") in ("allow", "answer", "more", "stop", "remember", "pressed", "press_hold") and ws in self.talkers:
                self.told.append(m)
                if m["t"] == "more":
                    self.happen({"t": "asked_for", "text": m["text"]})
                if m["t"] == "stop":
                    self.happen({"t": "ended", "reason": "stopped", "text": ""})
            elif m.get("t") == "run":             # D-28: one allowed command, run hidden, as run_reply says
                self.runs.append(m.get("command", ""))
                if self.run_reply == "refuse":     # an older or busy app: the phone types it instead
                    ws.send(json.dumps({"t": "error", "reason": "busy"}))
                    ws.close()
                elif self.run_reply == "drop":     # the connection goes while it runs (sleep, network)
                    ws.close()
                elif self.run_reply is not None:
                    ws.send(json.dumps({"t": "ran", **self.run_reply}))
                    ws.close()
            elif m.get("t") == "bye":
                ws.close()

        ws.on_message(on_message)

    def happen(self, *events):
        """Something happens in the conversation: kept, and told to every phone looking."""
        self.talk_log += events
        for ws in list(self.talkers):
            try:
                ws.send(json.dumps({"t": "task", "conv": self.conv, "upto": len(self.talk_log), "events": list(events)}))
            except Exception:
                self.talkers.remove(ws)

    def let_look(self, now=False):
        """The late answers arrive: what was so when they were asked, or (`now`) the conversation as it is by now."""
        if self.look_waits and not now:
            return
        for ws, then in self.held:
            try:
                ws.send(json.dumps({"t": "task", "conv": self.conv, "upto": len(self.talk_log), "events": self.talk_log}) if now else then)
            except Exception:
                pass                        # the page has hung up: that is right
            if now and ws not in self.talkers:
                self.talkers.append(ws)
        self.held = []

    def press(self, id, todo):
        """The AI wants something pressed: offered to every dashboard, given to the first."""
        self.presses[id] = todo
        self.happen({"t": "press", "id": id})

    def drop_line(self):
        """The phone's line to the computer goes (locked, WiFi); the conversation stays."""
        for ws in self.talkers:
            ws.close()
        self.talkers = []

    def set_sound(self, system=None, mic=None, why=None):
        """The person changes the app's sound switches (or a device goes): every
        viewer is told at once, as server.rs does."""
        if self.sound is None:
            return
        if system is not None:
            self.sound["system"] = system
        if mic is not None:
            self.sound["mic"] = mic
        if why is not None:
            self.sound["why"] = why
        for ws in self.sockets:
            try:
                ws.send(json.dumps({"t": "audio", **self.sound}))
            except Exception:
                pass

    def unplug_display(self, display_id):
        """A monitor is pulled out: its viewers move to the main display, told why."""
        self.displays = [d for d in self.displays if d["id"] != display_id or d["main"]]
        main = self.displays[0]["id"]
        # As server.rs does: the new list says which display each viewer now
        # watches; no separate "display" message for a list change.
        for ws in self.sockets:
            if self.showing.get(id(ws)) == display_id:
                self.showing[id(ws)] = main
            try:
                ws.send(json.dumps({"t": "displays", "displays": self.displays,
                                    "display": self.showing.get(id(ws), main)}))
            except Exception:
                pass

    def end(self, reason="Disconnected"):
        """The app ends every session (e.g. the board was unplugged from it)."""
        for ws in self.sockets:
            try:
                ws.send(json.dumps({"t": "end", "reason": reason}))
                ws.close()
            except Exception:
                pass
        try:
            self.page.evaluate("window.PC && window.PC.close()")
        except Exception:
            pass

    def close(self):
        self.ctx.close()

"""Opening the dashboard on one Viewport and walking it through every state.

A state is something a person can put the screen into: a tab, the keyboard
deck, the fullscreen pad, a sheet, an overlay, a message. Each is entered with
the dashboard's own functions - this is about how it is drawn, the BDD
scenarios cover how it is reached - and measured by responsive_probe.js.
"""
import json
from pathlib import Path

from support.board_sim import BoardSim, VAULT_SLOTS, PC_SLOTS, MACRO_SLOTS
from support import dashboard

PROBE_JS = (Path(__file__).parent / "responsive_probe.js").read_text(encoding="utf-8")

LONG = "Personal email for the family calendar and the school portal"
SSID32 = "Upstairs-Office-Mesh-5G-Extender"          # 32 bytes, the most a network name may be
VIEWS = ["pad", "keys", "short", "media", "game", "power", "setup"]


def crowded_board():
    """A board with the most a person could have put on it, every name as long as
    it may be: the layout has to hold up to the worst case, not the demo."""
    sim = BoardSim(pin="4826", host_os="windows")
    for s in range(VAULT_SLOTS):
        sim.vault[s] = {"label": f"{LONG} {s}", "type": ["password", "pin", "note"][s % 3], "secret": "x" * 40}
    for s in range(PC_SLOTS):
        sim.pcs[s] = {"name": f"Workstation in the second floor meeting room {s}", "os": ["windows", "mac", "linux"][s % 3],
                      "password": "pw"}
    for s in range(MACRO_SLOTS):
        sim.macros[s] = {"name": f"Morning stand-up notes template {s}", "steps": ["text hello", "key ENTER"]}
    sim.ui = json.dumps({
        "quick": [{"n": f"Toggle the microphone in the meeting app {i}", "i": "micoff", "t": "key", "v": "CTRL+SHIFT+M"}
                  for i in range(12)],
        "knobs": [{"n": f"Timeline scrub for the video editor {i}", "i": "knob", "t": "media", "up": 233, "dn": 234,
                   "step": 14, "mode": ["endless", "ranged"][i % 2]} for i in range(6)]})
    sim.networks = [{"ssid": SSID32[:32 - len(str(i))] + str(i), "rssi": -40 - 4 * i, "quality": "excellent",
                     "channel": 1 + i % 11, "encryption": "WPA2"} for i in range(14)]
    sim.ap_ssid = SSID32
    sim.sta.update(phase="online", ssid=SSID32, ip="192.168.100.254")
    sim.ap_clients = [{"ip": f"192.168.4.{i}", "mac": f"AA:BB:CC:00:11:{i:02X}", "rssi": -40, "quality": "excellent",
                       "dashboard": i % 2 == 0} for i in range(2, 9)]
    sim.host_asleep_unarmed = True
    return sim


# (state, how to enter it, how to leave it). Run in the page.
# A home of Minis with everything that makes a row long: names and rooms of 23 letters, every state, a shortcut elsewhere.
MINIS = ("$('btnMinis').hidden=false;$('miniN').textContent='3';clearTimeout(miniTimer);miniLoad=()=>{};MINI_CORE=2;MINI={computers:0,phrases:112};"
         "MINIS=[{node:1,name:'Wohnzimmerfernbedienung',room:'Schlafzimmer im Dachbod',is:'there',ago:3,hears:true,things:[{no:0,kind:'mic',name:'Microphone',value:1},"
         "{no:1,kind:'light',name:'Leselampe neben dem Bett',value:60,from:0,to:100,unit:1,set:true},{no:3,kind:'switch',name:'Ventilator an der Decke',value:1,from:0,to:1,set:true},"
         "{no:2,kind:'button',name:'Knopf',keys:'CTRL+ALT+SHIFT+BACKSPACE',core:2}]},"
         "{node:2,name:'Pooja room lamp',room:'Pooja room',is:'silent',ago:41,things:[{no:0,kind:'mic',name:'Microphone',value:0},{no:2,kind:'button',name:'Button',keys:'F18',core:3}]},"
         "{node:3,name:'Motor',room:'',is:'away',ago:90000,things:[{no:0,kind:'mic',name:'Microphone'},{no:2,kind:'button',name:'Button'},{no:4,kind:'number',name:'Temperature',value:213,scale:-1,unit:2,from:-400,to:1250},"
         "{no:5,kind:'switch',name:'Water pump',value:0,from:0,to:1,set:true,danger:2}]},"
         "{node:4,name:'New one',room:'Pooja room',is:'unknown',things:[]}];")
PAGE_STATES = [(f"tab {v}", f"go('{v}')", "") for v in VIEWS] + [
    ("top bar voice mic", "$('btnVoiceTop').hidden=false", "$('btnVoiceTop').hidden=true;taskBanner(null)"),
    ("tab minis", MINIS + "go('minis');miniDrawn='';miniPaint();['miniBlind','miniUnsaved'].forEach(i=>$(i).hidden=false)",
     "['miniBlind','miniUnsaved','btnMinis'].forEach(i=>$(i).hidden=true)"),
    ("tab short searched", "go('short');$('scq').value='a';renderSC()", "$('scq').value='';renderSC()"),
    # D-32: the terminal with a long command and a long line, and in full screen.
    ("terminal output", "go('ai');termLogStart('ls','ls -la ~/'+'Projects/'.repeat(12));termLogOut(['drwxr-xr-x '+'name'.repeat(40),'\\x1b[32mok\\x1b[0m']);"
     "termLogEnd('Done','ok',null)", ""),

    ("deck", "go('pad');if(getComputedStyle($('padkbd')).display==='none')$('btnDeck').click()",
     "if(getComputedStyle($('padkbd')).display!=='none')$('btnDeck').click()"),
    ("mouse buttons", "go('pad');if($('btnsMouse').style.display==='none')$('btnBtnView').click()",
     "if($('btnsMouse').style.display!=='none')$('btnBtnView').click()"),
    ("gamepad on", "GP.enabled=true;gpSync();go('game')", "GP.enabled=false;gpSync()"),
    # D-10: the banner a device on another network sees, on every screen, over a tab.
    ("net away banner", "go('pad');MDNS_NAME='esp-hid-da1a2c';try{sessionStorage.removeItem('netAwayX')}catch(e){};netAwayShow()",
     "$('netAway').hidden=true"),
    ("fullscreen pad", "go('pad');$('btnFs').click()", "$('btnFsExitTop').click()"),
    ("fullscreen deck", "go('pad');$('btnFs').click();if(getComputedStyle($('padkbd')).display==='none')$('btnDeck').click()",
     "if(getComputedStyle($('padkbd')).display!=='none')$('btnDeck').click();$('btnFsExitTop').click()"),
    # The conversation with the computer's AI: every kind of entry at once, and the two cards that need the person.
    ("ai conversation", "go('ai');TALK={conv:1,upto:9,ev:[],need:null,busy:true,over:false,tries:0,ws:{send(){},close(){}},pc:{}};"
     "$('talkCard').hidden=false;$('talkLog').textContent='';[{t:'asked_for',text:'open youtube, find the channel THE NBX and play their latest live stream'},"
     "{t:'step',n:1,why:'Find the channel THE NBX and its newest stream',command:'curl',kind:'look'},{t:'step_done',n:1,code:0,text:'x',ms:12300},"
     "{t:'said',text:'**GTA 6 Gameplay** is open on your screen.'},{t:'asked_for',text:'and note its link'},"
     "{t:'need_allow',id:1,why:'Add the link to notes.txt',command:'echo https://www.youtube.com/watch?v=AAAAAAAAAAA >> ~/Documents/notes.txt',once:false}]"
     ".forEach(talkEvent);talkPaint()", "talkClose()"),
    ("ai may see and press", "go('ai');TALK={conv:1,upto:9,ev:[],need:null,busy:true,over:false,tries:0,ws:{send(){},close(){}},pc:{}};"
     "$('talkCard').hidden=false;$('talkLog').textContent='';[{t:'asked_for',text:'find lofi beats in Spotify'},"
     "{t:'need_allow',id:7,why:'Search for it',command:'press CTRL+L\\ntype \"https://www.youtube.com/results?search_query=lofi+beats+to+study\"\\npress ENTER',once:true,what:'press'}]"
     ".forEach(talkEvent);talkPaint()", "talkClose()"),
    ("ai waking", "go('ai');wakeThen({id:'x',name:'SANTHOSH\\'s MacBook Pro',wake:false},false,'turn on my pc and play the latest live stream of THE NBX',null)", "talkClose()"),
    ("ai asleep tasks", "go('ai');$('mineBox').hidden=false;$('mineAsleep').hidden=false;"
     "$('mineAsleepText').textContent='SANTHOSH\\'s MacBook Pro is asleep. Your remembered tasks are kept there.'", "$('mineAsleep').hidden=true;$('mineBox').hidden=true"),
    ("ai question", "go('ai');TALK={conv:1,upto:9,ev:[],need:null,busy:true,over:false,tries:0,ws:{send(){},close(){}},pc:{}};"
     "$('talkCard').hidden=false;$('talkLog').textContent='';[{t:'asked_for',text:'remove the old one'},"
     "{t:'need_answer',id:1,question:'There are two older links. Which one should go?',choices:['The one from Monday','The one from last week','Both of them']}]"
     ".forEach(talkEvent);talkPaint()", "talkClose()"),
    ("ai keep task", "go('ai');TALK={conv:1,upto:9,ev:[],need:null,busy:false,over:false,tries:0,ws:{send(){},close(){}},pc:{}};"
     "$('talkCard').hidden=false;$('talkLog').textContent='';talkEvent({t:'recipe',recipe:{name:'Watch the latest live stream',says:[],"
     "params:[{name:'A',ask:'Which YouTube channel?',default:'THE NBX'}],steps:[{why:'Find it',run:'curl'}]}});talkPaint()", "talkClose()"),
]
SHEET_STATES = [
    ("sheet mini", MINIS + "miniEdit(1)"),
    ("sheet access pin", "askPin()"),
    ("sheet lan locked", "lanToldOnce=false;lanLocked()"),
    ("sheet knob", "knobEditor(0)"),
    ("sheet remembered task", "mineSheet({id:'r',name:'Watch the latest live stream of my favourite channel',says:['x'],asks:true,"
     "params:[{name:'A',ask:'Which YouTube channel, exactly as it is written?',default:'THE NBX'}],"
     "steps:[{why:'Find the channel by its name',run:'curl -sL https://www.youtube.com/results?search_query=THE+NBX | grep channelId'}]})"),
    ("sheet voice blocked", "voiceBlocked('https://192.168.0.5:8787/voice#x')"),
    ("sheet voice heard", "go('pad');VOICE_FROM='pad';voiceHeard('show me my IP address and disk space')"),
    ("sheet voice heard none", "go('screen');VOICE_FROM='screen';voiceHeard('rename my holiday photos by the date taken')"),
    ("sheet voice heard running", "go('pad');VOICE_FROM='pad';taskBanner('Disk space');voiceHeard('empty the trash')"),
    ("sheet which computer", "asleep=cb=>cb({pcs:[{id:'a',name:'SANTHOSH\\'s MacBook Pro',wake:true},{id:'b',name:'Living room PC',wake:true}],usb:false});"
     "wakeOr('x',null,()=>{})"),
    ("sheet voice shown", "go('pad');VOICE_FROM='pad';voiceShow('play the newest stream of my favourite channel')"),
    ("sheet voice needs update", "voiceNeedsUpdate('SANTHOSH\\'s MacBook Pro')"),
    ("sheet action", "quickEditor(0)"),
    ("sheet macro", "macroEditor(0)"),
    ("sheet text shortcut", "textEditor(-1,{n:'',i:'keycap',t:'text',v:''})"),
    ("sheet vault ask", f"vaultAsk('Type {LONG}','Typed into whatever has focus.',()=>{{}})"),
    ("sheet vault secret", f"showSecret({{label:'{LONG}',type:'password',secret:'{'x' * 64}'}})"),
    ("sheet vault edit", "vaultEditor(VAULT[0])"),
    ("sheet vault pin", "vaultPinEditor()"),
    ("sheet vault reset", "vaultAskAccess()"),
    ("sheet pc", "pcEditor(PCS[0])"),
    ("sheet pc keyboard", "KB={layout:'Portuguese (Brazil, ABNT2)',layout_from:'auto',layout_ok:true};pcEditor({slot:0,name:'Work',os:'windows',keys:'Canadian Multilingual'});"
                          "KB={layout:'US',layout_from:'none',layout_ok:true}"),
    ("sheet keyboards", "kbPick()"),                                             # D-56
    ("sheet keyboard test", "kbTest()"),
    ("sheet keyboard same", "kbTest();$('kb_go').click()"),
    ("sheet allow typing", f"insertAsk('{LONG[:40]}')"),                         # D-57
    ("sheet help", "go('setup');showHelp()"),
    ("sheet join", f"joinWifi('{SSID32}')"),
    ("sheet security info", "secInfo()"),
    ("sheet net own wifi", "MDNS_NAME='esp-hid-da1a2c';AP_SSID='ESP32-HID-DA1A2C';netOwnSheet()"),
    ("sheet net bring", f"MDNS_NAME='esp-hid-da1a2c';netBringSheet([{{ssid:'{SSID32}'}},{{ssid:'ARVISANTU C6'}},{{ssid:'Hometown'}},{{ssid:'Office'}}])"),
    ("sheet forgot pin", "forgotPin(false)"),
    ("sheet factory reset", "frSheet(null)"),
    ("sheet factory reset asked", f"frSheet({{name:'{LONG[:32]}',request:'{'a' * 32}'}})"),
    ("sheet dashboards", "showDashboards()"),
    ("sheet lost board", "MDNS_NAME='esp-hid-da1a2c';wsUp=false;lostAt=1;lostTold=false;lostHelp();wsUp=true"),
    ("sheet wake failed", "go('power');document.querySelector('[data-sys=\"wake\"]').click()"),
    ("sheet watch pick", "SCR.pcs=[{id:'a'.repeat(32),name:'Studio PC',online:true},"
                         "{id:'b'.repeat(32),name:'Kitchen laptop with a much longer name',online:false}];watchPick()"),
    ("sheet board full", "boardFull(8)"),
    ("sheet update", "otaSheetShow({version:'4.12.10',size:1781319,security:true,installable:true,"
                     f"risk:'{LONG} {LONG}',changelog:[{{version:'4.12.10',text:'{LONG}\\n'.repeat(12)}},"
                     "{version:'4.12.9',text:'Fixed.'},{version:'4.11.0',text:'A long section.\\n'.repeat(30)}]})"),
    # D-31: a task before Run (with an argument; a dangerous one with a long command), and the live panel in it.
    ("sheet task", "taskSheet({t:'Who is using a port',d:'Which app holds a port, such as 8080',"
                   "arg:'Port number, e.g. 8080',line:'lsof -nP -i :{a} 2>/dev/null | head -10'})"),
    ("sheet task danger", f"taskSheet({{t:'{LONG[:40]}',d:'{LONG}',danger:'Deletes everything in the trash, for good. {LONG}',"
                          f"line:'{'rm -rf ~/.Trash/* ' * 12}'}})"),
    ("sheet task result", "TASK_LAST={title:'Biggest things on the Desktop with a long name',line:'du -sh ~/Desktop/*'};"
                          "taskSheet({t:TASK_LAST.title,d:'The largest things on the Desktop',line:TASK_LAST.line});"
                          "$('btnTaskGo').hidden=true;$('sheetin').classList.add('tsrun');taskPanelTo($('taskSlot'));"
                          "taskSteps(['Typing','Running','Result'],1);"
                          "$('taskLines').textContent=('4.0G  /Users/someone/Desktop/'+'a-very-long-folder-name-'.repeat(4)+'\\n').repeat(30);"
                          "taskEnd('Biggest things on the Desktop with a long name','Failed (code 1)','The computer said: "
                          f"{LONG}','bad')"),
    ("sheet display pick", "SCR.displays=[{id:1,name:'Built-in display',width:3024,height:1964,main:true},"
                           "{id:2,name:'Display 2',width:2560,height:1440,main:false},"
                           "{id:3,name:'DELL U2723QE wide monitor on the left',width:3840,height:2160,main:false}];"
                           "SCR.disp=1;scrDispPick()"),
]
OVERLAY_STATES = [
    ("overlay boot", "bootStart('Switching the pointer to absolute. Windows will install the new device.')",
     "booting=false;$('boot').classList.remove('on')"),
    ("overlay apnew", f"apStart('{SSID32}','a-long-access-point-password-1234')", "apPending=false;$('apnew').classList.remove('on')"),
    ("overlay asw", "go('pad');aswOpen()", "aswClose(false)"),
    # The Screen tab's floating window, open and minimised, over another tab.
    ("overlay screen float", "go('screen');scrFloat(true);go('media')", "scrFloat(false)"),
    ("overlay screen float min", "go('screen');scrFloat(true);scrMinimise();go('media')", "scrFloat(false)"),
    # Watch only: the picture alone, its bar and the stage's zoom buttons.
    ("overlay watch", "watchEnter()", "watchLeave();go('pad')"),
    # The wall with four tiles, as a computer with four monitors gives it.
    ("overlay wall", "WALL.list=[1,2,3,4].map(i=>({id:i,name:'Display '+i,width:1920,height:1080,main:i===1}));"
                     "WALL.want=4;wallEnter()", "wallLeave();go('pad')"),
    ("overlay terminal", "go('ai');termFs(true)", "termFs(false)"),     # D-32: the terminal full screen
    ("toast", f"toast('{LONG} could not be saved because the board is full','bad')", ""),
]


def open_page(browser, vp, sim=None):
    """A fresh tab sized and behaving like the viewport's device, signed in, lists loaded."""
    sim = sim or crowded_board()
    ctx = browser.new_context(viewport={"width": vp.w, "height": vp.h}, device_scale_factor=vp.dpr,
                              is_mobile=vp.mobile, has_touch=vp.touch, reduced_motion="reduce")
    page = ctx.new_page()
    errors = []
    page.on("pageerror", lambda e: errors.append(str(e)))
    page.on("dialog", lambda d: d.accept())
    # The dashboard's own fullscreen, without the browser's: iPhones never have
    # the API, and on Android it only gives the page the whole screen - which is
    # the "standalone" size of every device in the matrix. Headless Chromium's
    # real fullscreen resizes the window asynchronously and would be measured
    # half way.
    page.add_init_script("Element.prototype.requestFullscreen=undefined;"
                         "Element.prototype.webkitRequestFullscreen=undefined;")
    page.add_init_script(PROBE_JS)
    page.add_init_script(SETTLE_JS)
    page.add_init_script(f"window.__hidfiInsets={json.dumps(list(vp.insets))};"
                         f"try{{sessionStorage.setItem('pin','{sim.pin}')}}catch(e){{}}")
    if any(vp.insets):
        cdp = ctx.new_cdp_session(page)
        t, r, b, l = vp.insets
        cdp.send("Emulation.setSafeAreaInsetsOverride", {"insets": {"top": t, "right": r, "bottom": b, "left": l}})
    sim.attach(page, dashboard.extract_html())
    page.goto(sim.URL, timeout=60000)          # generous: the whole ui tier runs at once
    page.wait_for_function("() => document.getElementById('ltext').textContent === 'live'", timeout=20000)
    # The page re-sends the session PIN by itself; the lists are then loaded once
    # more on purpose, because of the reconnect_lists known issue.
    page.wait_for_timeout(300)
    page.evaluate("syncAll()")
    page.wait_for_function("() => VAULT.length > 0 && PCS.length > 0", timeout=6000)
    page.wait_for_timeout(150)
    return ctx, page, sim, errors


SETTLE_JS = """window.__hidfiSettle = async () => {
  const frame = () => new Promise(r => requestAnimationFrame(() => r()));
  await frame();            // ResizeObserver work (a keyboard changing tier) lands here
  // Help text shortened for anything that arrived since (a reply, a list): the page as it stays, on any machine.
  if (typeof clampHints === 'function') { clampHints(); await frame(); }
  // Under load a frame can pass before even a 0.01 ms animation has run, and the
  // view would be measured mid-fade at opacity 0. Wait for the real end.
  const running = document.getAnimations().filter(a => a.playState === 'running' &&
                                                  isFinite(a.effect?.getComputedTiming().endTime));
  if (running.length) {
    await Promise.race([Promise.all(running.map(a => a.finished.catch(() => {}))), new Promise(r => setTimeout(r, 1500))]);
    await frame();
  }
};
window.__hidfiState = async (name, enter, leave, waitFor) => {
  await (new Function(enter))();
  // Some sheets open on the board's reply; under a full parallel run that can take seconds.
  // Seen: 6 s was not enough once (sheet macro, 529 scenarios in parallel).
  if (waitFor) {
    for (let i = 0; i < 300 && !document.querySelector(waitFor); i++) await new Promise(r => setTimeout(r, 50));
    if (!document.querySelector(waitFor))
      // Which way it failed: a reply owed on a live socket is a lost or misrouted answer,
      // not a slow machine (the flake under full load, open since 2026-11).
      return {bad: [name + ': did not open within 15 s - the board model never answered (socket up: ' +
                    (typeof wsUp !== 'undefined' && wsUp) + ', replies owed: ' +
                    (typeof waiters !== 'undefined' ? waiters.length : '?') + ')'], info: {}};
  }
  await window.__hidfiSettle();
  // A message from an earlier step (the sign-in's "Unlocked") would sit over the
  // top bar and read as covering it; messages are measured in their own state.
  if (name !== 'toast') document.querySelectorAll('#toasts .toast').forEach(t => t.remove());
  let r = window.__hidfiProbe(name);
  // On a very large screen a slow machine can still be mid-fade when it is measured
  // (CI: three different sheets read "nothing is drawn" on 2599x4160 to 7200x1449, never
  // locally). Look again before saying so - a state that is never drawn still fails.
  for (let i = 0; i < 6 && r.bad.some(b => b.endsWith('nothing is drawn for this state')); i++) {
    await new Promise(res => setTimeout(res, 500));
    await window.__hidfiSettle();
    r = window.__hidfiProbe(name);
  }
  if (leave) { (new Function(leave))(); await new Promise(r => setTimeout(r, 0)); await window.__hidfiSettle(); }
  return r;
};"""


def settle(page):
    page.evaluate("() => window.__hidfiSettle()")


def walk(page, states=("page", "sheet", "overlay")):
    """Every state, measured. Returns {state: {"bad": [...], "info": {...}}}."""
    out = {}
    plan = []
    if "page" in states:
        plan += [(n, a, b) for n, a, b in PAGE_STATES]
    if "sheet" in states:
        plan += [(n, a, "closeSheet()") for n, a in SHEET_STATES]
    if "overlay" in states:
        plan += OVERLAY_STATES
    for name, enter, leave in plan:
        wait = "#sheet.on" if name.startswith("sheet") else ""     # some open on the board's reply
        out[name] = page.evaluate("([n, e, l, w]) => window.__hidfiState(n, e, l, w)", [name, enter, leave, wait])
    page.evaluate("go('pad')")
    return out

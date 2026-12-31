// ============================================================================
//  web_ui.h - dashboard served at http://<ip>/  (firmware v3.6)
//
//  Split out of hid_fi.ino so the sketch stays readable.
//
//  Design notes that are not obvious from the markup:
//   * No emoji anywhere. Every glyph is an inline SVG symbol from one sprite,
//     drawn on a 24x24 grid with a 1.75 stroke, round caps/joins, so the whole
//     icon set reads as one family at any size.
//   * Pointer, joystick and knob traffic go out as binary WebSocket frames.
//     Nothing on an input hot path allocates, logs, or waits for a reply.
//   * One <use> reference per icon instance, so N buttons cost one path each.
//   * Views are all in the DOM but display:none + contain, so switching is a
//     class flip with no reflow of the inactive ones.
// ============================================================================
#pragma once

const char WEB_INTERFACE[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no,viewport-fit=cover">
<meta name="theme-color" content="#07090f">
<meta name="mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-status-bar-style" content="black-translucent">
<meta name="color-scheme" content="dark">
<link rel="icon" href="data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'%3E%3Crect width='24' height='24' rx='5' fill='%2300d2ff'/%3E%3Cg transform='translate(3.6 3.6) scale(.7)' fill='none' stroke='%2304121a' stroke-width='2.6' stroke-linecap='round' stroke-linejoin='round'%3E%3Cpath d='M11.67 21.45A8.9 8.9 0 1 1 21.45 11.67'/%3E%3Cpath d='M8.64 8.64 14.96 20.66 15.7 15.7 20.66 14.96Z' fill='%2304121a' stroke-width='1.8'/%3E%3C/g%3E%3C/svg%3E">
<meta name="apple-mobile-web-app-title" content="HID-Fi">
<title>HID-Fi</title>
<style>
:root{
  --bg:#07090f; --bg2:#0d1119; --surface:rgba(255,255,255,.045); --surface2:rgba(255,255,255,.075);
  --line:rgba(255,255,255,.10); --line2:rgba(0,210,255,.28);
  --fg:#eaf2f7; --fg2:#93a4b3; --fg3:#5f7180;
  --acc:#00d2ff; --acc2:#3a7bd5; --ok:#22d39a; --warn:#ffb02e; --bad:#ff5a5a;
  --r:14px; --r2:10px; --rail:212px; --railc:68px; --tab:60px;
  /* Width the rail is actually using. A media query cannot express "narrow by
     default but the user may override", so this is driven by a body class and
     the breakpoint only supplies the starting value. */
  --railw:var(--rail);
  --sp:14px; --ease:cubic-bezier(.2,.8,.2,1);
  /* Rotate a notched phone and the camera cutout moves to the left or the right
     depending on which way you turned it, while the home indicator stays at the
     bottom. Nothing in this layout may assume the viewport is the safe area.
     These are variables rather than bare env() so the values can be overridden
     to reproduce a notch on a desktop browser, which is the only way to test it. */
  --sat:env(safe-area-inset-top,0px);
  --sar:env(safe-area-inset-right,0px);
  --sab:env(safe-area-inset-bottom,0px);
  --sal:env(safe-area-inset-left,0px);
}
*{margin:0;padding:0;box-sizing:border-box;-webkit-tap-highlight-color:transparent}
html{-webkit-text-size-adjust:100%;height:100%}
body{
  height:100%;font:400 15px/1.45 -apple-system,BlinkMacSystemFont,'Segoe UI',Roboto,sans-serif;
  color:var(--fg);background:var(--bg);overflow:hidden;overscroll-behavior:none;
  /* manipulation drops the double-tap-to-zoom delay, and with it the double tap
     itself - the single most likely way to zoom a page you are tapping quickly. */
  touch-action:manipulation;
  /* Every hold in this UI means something - grab, latch a modifier, open an
     editor, raise the app switcher. Without this the phone starts selecting the
     button's own label instead, and pops up its copy bar over the control. */
  user-select:none;-webkit-user-select:none;-webkit-touch-callout:none;
}
/* the only things worth selecting are the ones you might want to copy out */
input,textarea,.log,.kv2 dd{user-select:text;-webkit-user-select:text;-webkit-touch-callout:default}
body::before{
  content:'';position:fixed;inset:0;z-index:-1;pointer-events:none;
  background:
    radial-gradient(70vw 50vh at 78% -8%,rgba(0,210,255,.13),transparent 60%),
    radial-gradient(60vw 45vh at 8% 106%,rgba(58,123,213,.14),transparent 60%),
    linear-gradient(170deg,#07090f,#0d1119 55%,#0a0f18);
}
button{font:inherit;color:inherit;background:none;border:none;cursor:pointer;touch-action:manipulation}
input,select,textarea{font:inherit;color:inherit}
.ic{width:22px;height:22px;flex:0 0 auto;fill:none;stroke:currentColor;stroke-width:1.75;stroke-linecap:round;stroke-linejoin:round;display:block}
.ic-sm{width:18px;height:18px}.ic-lg{width:26px;height:26px}
.sprite{position:absolute;width:0;height:0;overflow:hidden}

/* ---------------- shell ---------------- */
.app{display:flex;height:100%;width:100%}
.rail{
  /* The rail must GROW by the side inset, not just pad by it. With border-box a
     68px collapsed rail carrying 71px of padding has a zero-width content box,
     and the logo spills straight back out under the camera cutout. */
  width:calc(var(--railw) + var(--sal));flex:0 0 calc(var(--railw) + var(--sal));
  display:flex;flex-direction:column;gap:4px;
  padding:calc(16px + var(--sat)) 12px calc(16px + var(--sab));
  padding-left:calc(12px + var(--sal));
  border-right:1px solid var(--line);background:rgba(8,11,17,.7);backdrop-filter:blur(16px);
  transition:width .22s var(--ease),flex-basis .22s var(--ease);
}
.brand{display:flex;align-items:center;gap:11px;padding:6px 8px 18px}
.brand .mark{
  width:34px;height:34px;flex:0 0 34px;border-radius:10px;display:grid;place-items:center;
  background:linear-gradient(140deg,var(--acc),var(--acc2));color:#04121a;box-shadow:0 6px 18px rgba(0,210,255,.28);
}
.brand .mark .ic{stroke-width:2.1}
.brand .txt{min-width:0}
.brand b{display:block;font-size:14px;font-weight:650;letter-spacing:.2px;white-space:nowrap}
.brand span{display:block;font-size:11px;color:var(--fg3);white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.navbtn{
  display:flex;align-items:center;gap:12px;padding:11px 12px 11px 17px;border-radius:var(--r2);
  color:var(--fg2);position:relative;transition:background .16s,color .16s;width:100%;text-align:left;
}
.navbtn span{font-size:14px;font-weight:520;white-space:nowrap}
.navbtn:hover{background:var(--surface);color:var(--fg)}
.navbtn.on{background:linear-gradient(90deg,rgba(0,210,255,.16),rgba(0,210,255,.04));color:var(--fg)}
.navbtn.on::before{content:'';position:absolute;left:0;top:20%;height:60%;width:3px;border-radius:0 3px 3px 0;background:var(--acc)}
.rail .spacer{flex:1}
.linkstat{display:flex;align-items:center;justify-content:center;gap:9px;padding:10px 12px;border-radius:var(--r2);background:var(--surface);font-size:12px;color:var(--fg2)}
/* The nav list is the only part allowed to scroll, so a short landscape screen
   never pushes the brand or the collapse control off the ends. The scrollbar
   itself is hidden - it would sit inside a 68px rail and cover the icons. */
#navlist{flex:1 1 auto;min-height:0;overflow-y:auto;display:flex;flex-direction:column;gap:4px;
  scrollbar-width:none;-ms-overflow-style:none}
#navlist::-webkit-scrollbar{width:0;height:0;display:none}
.railtoggle{
  display:flex;align-items:center;gap:12px;padding:10px 12px;margin-top:4px;width:100%;
  border-radius:var(--r2);color:var(--fg3);font-size:13px;font-weight:520;text-align:left;
  transition:background .16s,color .16s;
}
.railtoggle:hover{background:var(--surface);color:var(--fg)}
.railtoggle .ic{transition:transform .22s var(--ease)}
.railtoggle span{white-space:nowrap}
/* collapsed rail: labels off, everything centred on the icon column */
body.rail-slim{--railw:var(--railc)}
body.rail-slim .rail .navbtn span,
body.rail-slim .brand .txt,
body.rail-slim .linkstat span:not(.dot),
body.rail-slim .railtoggle span{display:none}
body.rail-slim .navbtn{justify-content:center;padding:12px 0}
body.rail-slim .brand{justify-content:center;padding:6px 0 16px}
/* Collapsed, the status pill has no text left to hold, so the container is
   dropped and only the indicator remains - on the same centre line as the icons
   above it rather than floating in an empty grey box. */
body.rail-slim .linkstat{justify-content:center;padding:12px 0;background:none;border:none}
body.rail-slim .linkstat .dot{width:9px;height:9px;flex-basis:9px}
body.rail-slim .railtoggle{justify-content:center;padding:12px 0}
body.rail-slim .railtoggle .ic{transform:rotate(180deg)}

.content{flex:1;min-width:0;display:flex;flex-direction:column}
.topbar{
  display:flex;align-items:center;gap:10px;padding:12px 18px;padding-top:calc(12px + var(--sat));
  padding-right:calc(18px + var(--sar));
  border-bottom:1px solid var(--line);background:rgba(8,11,17,.55);backdrop-filter:blur(14px);
}
.topbar h1{font-size:17px;font-weight:620;letter-spacing:.2px;flex:1;min-width:0;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
/* Phones: the top bar holds the title, the round trip, the voice mic, help and refresh - the title must never be cut
   (measured 2026-12-17: with the mic, 8 of 9 titles were cut at 360-390 px). The compact pills of the smallest
   phones, and the dashboard count only when it says something (more than one). */
@media(max-width:430px){.topbar{gap:6px}.pill{height:27px;padding:0 9px;font-size:11px}
  .pill.conn{display:none}.pill.conn.multi{display:inline-flex}}
/* Narrower still: the round trip as its colour alone (the number stays in its title), then tighter spacing. */
@media(max-width:400px){#trtt{display:none}.topbar .pill:not(.conn){padding:0 9px}}
@media(max-width:359px){.topbar{gap:4px}.topbar .iconbtn{width:34px;height:34px}.topbar h1{font-size:14px}.topbar .pill{padding:0 7px}}
/* Minis: the icon with how many are in reach. On a phone the refresh button makes room for it - nothing here needs refreshing by hand. */
.minibtn{position:relative}.minibtn[hidden]{display:none}
.minibtn b{position:absolute;top:-4px;right:-4px;min-width:17px;height:17px;padding:0 4px;border-radius:9px;background:var(--acc);color:#04121a;font-size:10.5px;font-weight:700;line-height:17px;text-align:center;font-variant-numeric:tabular-nums}
.minibtn.warn b{background:var(--warn)}.minibtn.on{border-color:var(--acc);color:var(--acc)}
@media(max-width:430px){.minibtn:not([hidden])~#btnRefresh{display:none}}
/* The Minis' page: a room is a card, a Mini a box in it; on a wide screen the rooms stand beside each other. */
#miniRooms{display:grid;grid-template-columns:repeat(auto-fill,minmax(min(100%,390px),1fr));gap:var(--sp);margin-top:var(--sp);align-items:start}
.minis{display:grid;grid-template-columns:repeat(auto-fill,minmax(min(100%,265px),1fr));gap:10px}
.mini{display:flex;flex-direction:column;gap:10px;padding:13px;border-radius:var(--r2);background:var(--surface2);border:1px solid var(--line);min-width:0}
.mini.gone{opacity:.62}
.minih{display:flex;align-items:center;gap:10px}.minih .tx{flex:1;min-width:0}.minih b{display:block;font-size:14.5px;font-weight:600;overflow-wrap:anywhere}.minih .tx span{display:block;font-size:12px;color:var(--fg3)}
.mmic{display:flex;align-items:center;gap:8px;font-size:12.5px;color:var(--fg2)}.mmic span{flex:1;min-width:0}.mmic .btn{min-height:44px}.mmic .ic{width:16px;height:16px;flex:0 0 16px;color:var(--fg3)}
.mmic.hears{color:var(--acc)}.mmic.hears .ic{color:var(--acc);animation:mhear 1s ease-in-out infinite}.mmic.works .ic{color:var(--warn)}
@keyframes mhear{50%{opacity:.35}}@media(prefers-reduced-motion:reduce){.mmic.hears .ic{animation:none}}
.mini .chip.wait{opacity:.6;pointer-events:none}.mini .slider{margin:0}.mini .slider label{min-width:0;flex:0 1 auto;overflow-wrap:anywhere}
.mini .mval{font-size:12.5px;color:var(--fg2)}.mini .mval b{color:var(--fg);font-weight:600;font-variant-numeric:tabular-nums}
.minisum{display:flex;flex-wrap:wrap;gap:6px 16px;font-size:13px;color:var(--fg2)}.minisum span{display:inline-flex;align-items:center;gap:7px}
/* The rail carries the mark wherever the rail exists, so this is the stand-in
   for the widths where it does not - the phone layout switches it on below.
   Showing both put the same logo on screen twice. flex:0 0 auto for the same
   reason the icon buttons need it - otherwise a crowded bar squashes the tile
   while leaving the glyph full size, and the glyph spills past the corner. */
.topbar .tmark{
  display:none;
  width:30px;height:30px;flex:0 0 30px;border-radius:9px;place-items:center;
  background:linear-gradient(140deg,var(--acc),var(--acc2));color:#04121a;
  box-shadow:0 3px 10px rgba(0,210,255,.22);
}
.topbar .tmark .ic{width:19px;height:19px}
.pill{
  display:inline-flex;align-items:center;gap:6px;height:30px;padding:0 11px;border-radius:999px;flex:0 0 auto;
  background:var(--surface);border:1px solid var(--line);font-size:12px;color:var(--fg2);white-space:nowrap;
}
.pill b{color:var(--fg);font-weight:600;font-variant-numeric:tabular-nums}
.pill .ic{width:14px;height:14px;flex:0 0 14px;color:var(--fg3)}
/* More than one dashboard is normal - every phone that opens it is one - but it
   is also the first thing to check when the pointer feels slow, so it is worth
   noticing rather than hunting for in Settings. */
.pill.conn{cursor:pointer}
.pill.conn.multi .ic,.pill.conn.multi b{color:var(--warn)}
.dot{width:7px;height:7px;border-radius:50%;flex:0 0 7px;background:var(--fg3)}
.dot.ok{background:var(--ok);box-shadow:0 0 0 3px rgba(34,211,154,.15)}
.dot.bad{background:var(--bad);box-shadow:0 0 0 3px rgba(255,90,90,.15)}
.dot.warn{background:var(--warn);box-shadow:0 0 0 3px rgba(255,176,46,.15)}
/* flex:0 0 auto matters here. Without it these shrink under pressure from a
   crowded topbar while keeping their icon at full size, so the icon spills out
   past the rounded border and looks like it is overlapping the frame. */
.iconbtn{width:38px;height:38px;flex:0 0 auto;border-radius:11px;display:grid;place-items:center;color:var(--fg2);background:var(--surface);border:1px solid var(--line);transition:.16s}.iconbtn[hidden]{display:none}
.iconbtn:hover{color:var(--fg);border-color:var(--line2)}
.iconbtn:active{transform:scale(.93)}
.iconbtn.on{background:rgba(0,210,255,.18);border-color:var(--acc);color:var(--fg)}
/* Segmented control. The selected half is its own rounded pill sitting inside a
   padded track, rather than a square block clipped by the parent's radius -
   that clipping was shaving the corners off the highlight and the icons. */
.seg{display:flex;gap:2px;padding:2px;border:1px solid var(--line);border-radius:999px;
  background:var(--surface);flex:0 0 auto;max-width:100%}
.seg button{display:flex;align-items:center;justify-content:center;gap:5px;height:26px;padding:0 10px;
  flex:0 0 auto;min-width:0;font-size:11.5px;font-weight:560;border-radius:999px;
  color:var(--fg3);transition:background .16s,color .16s,box-shadow .16s}
.seg button.on{background:rgba(0,210,255,.18);color:var(--fg);
  box-shadow:inset 0 0 0 1px var(--acc),0 0 12px rgba(0,210,255,.30)}
.seg button:active{transform:scale(.95)}
.seg button .ic{flex:0 0 auto}

main{flex:1;overflow-y:auto;overscroll-behavior:contain;padding:var(--sp);--mt:var(--sp);
  padding-bottom:calc(var(--sp) + var(--sab));
  padding-right:calc(var(--sp) + var(--sar))}
/* No `contain:layout` here. Layout containment makes an element a containing block
   for position:fixed descendants, which broke the fullscreen trackpad: it anchored
   to the card instead of the viewport, and since it had left normal flow the card
   collapsed to zero height, so the pad's height:100% resolved to nothing. */
.view{display:none}
.view.on{display:block;animation:fade .2s var(--ease)}
@keyframes fade{from{opacity:0;transform:translateY(6px)}to{opacity:1;transform:none}}
/* min() on the track size matters: a bare minmax(300px,1fr) refuses to go below
   300px, so on a 320px phone the card ends up wider than the screen and gets
   clipped by body{overflow:hidden} - which is why the keyboard lost its right
   edge with no way to scroll to it.
   The max-width is the other end of the same problem: on a 3440px display the
   cards stretch to 3200px, which gives 300px keyboard keys and text lines nobody
   can read across. Capped and centred instead. */
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(300px,100%),1fr));gap:var(--sp);
  align-items:start;max-width:1600px;margin:0 auto}
/* min-width:0 because a grid item refuses to go under its own min-content by
   default, so one stubborn row inside a card made the card - and every other
   card in the row, since the tracks are equal - wider than a 280px screen */
.card{background:var(--surface);border:1px solid var(--line);border-radius:var(--r);padding:16px;min-width:0}
/* no overflow:hidden - it would clip the pad once it goes fullscreen */
.card.pad0{padding:0;border-radius:var(--r)}
.card.span{grid-column:1/-1}
.ch{display:flex;align-items:center;gap:9px;margin-bottom:13px;color:var(--acc)}
.ch h2{font-size:14px;font-weight:620;letter-spacing:.3px;text-transform:uppercase;flex:1;min-width:0;color:var(--fg)}
.ch .ic{color:var(--acc)}
.hint{font-size:12px;line-height:1.55;color:var(--fg3)}
details.tech{margin-top:8px}details.tech summary{font-size:12px;color:var(--fg3);cursor:pointer;list-style:none;min-height:32px;display:flex;align-items:center}
details.tech summary::before{content:'';width:6px;height:6px;border-right:1.5px solid currentColor;border-bottom:1.5px solid currentColor;transform:rotate(-45deg);margin-right:9px;transition:transform .2s}
details.tech[open] summary::before{transform:rotate(45deg)}
/* Rule 2: one short line of help; the rest behind More (clampHints). */
.hint.clamp{display:-webkit-box;-webkit-box-orient:vertical;-webkit-line-clamp:2;overflow:hidden}
.hintmore{background:none;border:0;padding:2px 4px 2px 0;min-height:28px;font:inherit;font-size:12px;font-weight:500;color:var(--fg2);cursor:pointer;display:flex;align-items:center;width:max-content;max-width:none;white-space:nowrap;flex:0 0 auto;margin-top:-2px}
.hintmore::after{content:'';display:inline-block;width:5px;height:5px;margin-left:6px;border-right:1.5px solid currentColor;border-bottom:1.5px solid currentColor;transform:translateY(-2px) rotate(45deg)}
.hintmore[aria-expanded="true"]::after{transform:translateY(1px) rotate(-135deg)}
.hintmore[hidden]{display:none}
.sep{height:1px;background:var(--line);margin:14px 0}

/* ---------------- buttons ---------------- */
.btn{
  display:inline-flex;align-items:center;justify-content:center;gap:8px;min-height:44px;padding:0 16px;
  border-radius:var(--r2);background:var(--surface2);border:1px solid var(--line);
  font-size:14px;font-weight:560;transition:transform .12s var(--ease),background .16s,border-color .16s;
}
.btn:hover{border-color:var(--line2)}
.btn:active{transform:scale(.965)}
/* docs/DESIGN_REVIEW.md rule 1: the accent is the one action colour (pri and ok are the same primary); green is a
   status, never a button; red is quiet until the sheet that confirms what cannot be undone. */
.btn.pri,.btn.ok{background:var(--acc);border-color:transparent;color:#04121a;font-weight:650}
.btn.pri:hover,.btn.ok:hover{border-color:transparent;filter:brightness(1.08)}
.btn.bad{background:rgba(255,90,90,.07);border-color:rgba(255,90,90,.32);color:#ff8f8f;font-weight:600}
.btn.bad:hover{border-color:rgba(255,90,90,.55)}
#sheet .btn.bad{background:var(--bad);border-color:transparent;color:#fff;font-weight:650}
/* Deleting from an editor is not the confirmation: quiet beside Save (rule 1). */
#sheet .btn.bad[id$="_del"]{background:rgba(255,90,90,.07);border-color:rgba(255,90,90,.32);color:#ff8f8f;font-weight:600}
.tile.tileadd{border-style:dashed;background:none;color:var(--fg2);grid-column:1/-1;flex-direction:row;gap:10px;min-height:64px}
.tile .mono,.mono{width:30px;height:30px;flex:0 0 auto;opacity:1;border-radius:9px;display:grid;place-items:center;font-size:12.5px;font-weight:650;
  letter-spacing:.02em;line-height:1;color:hsl(var(--mh) 90% 78%)!important;background:hsl(var(--mh) 70% 55% / .14);border:1px solid hsl(var(--mh) 70% 60% / .28)}
.icpick{display:flex;gap:8px;align-items:center}.icpick select{flex:1;min-width:0}
.icprev{flex:0 0 44px;height:44px;display:grid;place-items:center;border-radius:10px;background:var(--surface2);border:1px solid var(--line);color:var(--acc)}
/* Notices move to the top while a popup is open, so they never cover its buttons (rule 6). */
.toasts.top{bottom:auto;top:calc(12px + env(safe-area-inset-top))}
.btn.on{background:rgba(0,210,255,.2);border-color:var(--acc)}
.btn.sm{min-height:38px;font-size:13px;padding:0 12px}
/* Under 310px (a Galaxy Fold's cover screen) a row of three or four choices -
   Auto/macOS/Windows/Linux, the power modes, a PC's OS - cut "Windows" and
   "Performance" short. The side padding is what gives. */
@media(max-width:359px){#osSel .btn.sm,[data-pwr].btn,#pc_os .btn.sm{padding:0 4px;font-size:12px}}
@media(max-width:309px){#osSel .btn.sm,[data-pwr].btn,#pc_os .btn.sm{padding:0 4px;font-size:11px;letter-spacing:-.01em}}
.btn.blk{width:100%}
.row{display:flex;gap:9px;flex-wrap:wrap}.row[hidden]{display:none}
.row>*{flex:1 1 0;min-width:0}
.tiles{display:grid;grid-template-columns:repeat(auto-fit,minmax(88px,1fr));gap:9px}
.tile{
  display:flex;flex-direction:column;align-items:center;justify-content:center;gap:7px;
  min-height:76px;padding:10px 6px;border-radius:var(--r2);
  background:var(--surface2);border:1px solid var(--line);transition:transform .12s var(--ease),background .16s,border-color .16s;
}
.tile:hover{border-color:var(--line2)}
.tile:active{transform:scale(.94);background:rgba(0,210,255,.16)}
.tile.on{background:rgba(0,210,255,.2);border-color:var(--acc)}
/* Edit mode: a tap opens the tile's editor; the dashed edge says so. */
.tile.editing{border-style:dashed;border-color:var(--acc)}
/* latched state - the dashboard cannot read the host back, so this is what we
   believe we set, shown clearly enough that a desync is obvious */
.tile.act{background:rgba(255,90,90,.16);border-color:var(--bad);box-shadow:0 0 14px rgba(255,90,90,.22)}
.tile.act .ic{color:var(--bad)}
.tile.act span{color:var(--fg)}
.tile.act.cy{background:rgba(0,210,255,.18);border-color:var(--acc);box-shadow:0 0 14px rgba(0,210,255,.26)}
.tile.act.cy .ic{color:var(--acc)}
@keyframes flash{from{box-shadow:0 0 0 0 rgba(0,210,255,.45)}to{box-shadow:0 0 0 15px rgba(0,210,255,0)}}
.flash{animation:flash .45s var(--ease)}
.tile.danger:active{background:rgba(255,90,90,.2)}
.tile span{font-size:11px;font-weight:520;color:var(--fg2);text-align:center;line-height:1.25;
  display:-webkit-box;-webkit-line-clamp:2;-webkit-box-orient:vertical;overflow:hidden}
.tile .ic{color:var(--fg)}

/* ---------------- fields ---------------- */
.fld{margin:11px 0}
.fld label{display:block;font-size:11px;font-weight:620;letter-spacing:.5px;text-transform:uppercase;color:var(--fg3);margin-bottom:6px}
.fld input,.fld select,.fld textarea,.pwrow input{
  width:100%;min-height:44px;padding:11px 12px;border-radius:var(--r2);
  background:rgba(0,0,0,.32);border:1px solid var(--line);font-size:16px;transition:border-color .16s,box-shadow .16s;
}
.fld textarea{min-height:110px;font-family:ui-monospace,Menlo,Consolas,monospace;font-size:14px;resize:vertical}
.fld input:focus,.fld select:focus,.fld textarea:focus,.pwrow input:focus{outline:none;border-color:var(--acc);box-shadow:0 0 0 3px rgba(0,210,255,.13)}
.slider{display:flex;align-items:center;gap:12px;margin:12px 0}
.slider label{flex:0 0 66px;font-size:12px;color:var(--fg2)}
/* min-width:0 because a range input reports an intrinsic width of about 130px,
   and a flex item cannot go under that on its own - the row pushed the whole
   card wider than a 280px screen */
.slider input[type=range]{flex:1;min-width:0;height:30px;accent-color:var(--acc);background:none}
.slider .v{flex:0 0 38px;text-align:right;font-size:13px;font-variant-numeric:tabular-nums;color:var(--fg)}
.chips{display:flex;gap:8px;flex-wrap:wrap}
.chip{display:inline-flex;align-items:center;gap:7px;min-height:36px;padding:0 13px;border-radius:999px;
  background:var(--surface2);border:1px solid var(--line);font-size:12.5px;color:var(--fg2);transition:.16s}
.chip.on{background:rgba(0,210,255,.2);border-color:var(--acc);color:var(--fg)}
.chip.off{opacity:.45}
.scanfoot{display:flex;align-items:center;justify-content:space-between;gap:10px;margin-top:10px}
.scanfoot span{font-size:11.5px;color:var(--fg3)}
.zoomout{position:fixed;left:50%;transform:translateX(-50%);z-index:900;
  top:calc(8px + var(--sat));height:34px;padding:0 15px;border-radius:999px;
  font-size:12.5px;font-weight:600;color:#04121a;background:var(--acc);
  box-shadow:0 6px 20px rgba(0,0,0,.45);border:none}
.chip:active{transform:scale(.95)}

/* ---------------- trackpad ---------------- */
/* One height for the card, whichever face it is showing. The pad and the
   keyboard deck both read it, so flipping between them cannot move the page and
   a future change to the pad size cannot leave the deck behind. */
.padwrap{--padh:clamp(210px,38vh,340px);
  position:relative;border-radius:var(--r);overflow:hidden;background:#080b12;border:1px solid var(--line)}
/* inset:0 alone sizes this to the containing block, which is the one measurement
   that stays right when the root is zoomed for a large display - vw and vh do
   not follow that zoom and made the fullscreen pad overhang the screen. The
   dvh override below is for browsers whose chrome overlays the viewport; those
   are phones, and phones never reach the zoom breakpoints. */
.padwrap.fs{position:fixed;inset:0;z-index:600;border-radius:0;border:none;
  padding:env(safe-area-inset-top) env(safe-area-inset-right) env(safe-area-inset-bottom) env(safe-area-inset-left)}
@media(max-width:2399px){.padwrap.fs{width:100vw;height:100vh;height:100dvh}}
#padarea{
  position:relative;width:100%;height:var(--padh);touch-action:none;user-select:none;-webkit-user-select:none;
  background:
    radial-gradient(120% 90% at 50% 0%,rgba(0,210,255,.10),transparent 62%),
    repeating-linear-gradient(0deg,rgba(255,255,255,.028) 0 1px,transparent 1px 22px),
    repeating-linear-gradient(90deg,rgba(255,255,255,.028) 0 1px,transparent 1px 22px);
  transition:box-shadow .18s;
}
.padwrap.fs{--padh:100%}
.padwrap.fs #padarea{height:100%}
#padarea.live{box-shadow:inset 0 0 0 1.5px rgba(0,210,255,.5)}
#padarea.grab{box-shadow:inset 0 0 0 2px var(--ok)}

/* ---- keyboard deck: the same card, showing keys instead of the pad ----
   The deck takes its height from the identical clamp the pad uses, so flipping
   between them never moves the page under your thumb. */
#padkbd{display:none;flex-direction:column;gap:8px;padding:var(--dpad);box-sizing:border-box;
  height:var(--padh);--dpad:10px}
.padwrap.kb #padarea{display:none}
.padwrap.kb #padkbd{display:flex}
/* Everything in the corner that means "trackpad" steps aside. Grab is a pointer
   idea with no keyboard equivalent, and the badge reports pointer state. */
.padwrap.kb .padbadge,.padwrap.kb .padtools #btnGrab{display:none}
/* The fullscreen button bar is Left/Right/Grab. It has to be beaten on
   specificity, not order: .padwrap.fs .fsbar{display:flex} is declared later. */
.padwrap.kb .fsbar,.padwrap.fs.kb .fsbar{display:none}
/* In a card the deck is one block, but fullscreen gives it the whole screen and
   it may grow a nav cluster and a numpad beside the letters. Stretch rather than
   bottom align, because here the rows divide the available height instead of
   being measured from the top. */
#padkbd .kbd{margin:0;flex:1 1 auto;min-height:0;align-items:stretch}
#padkbd .kblock{min-height:0;justify-content:flex-end}
/* The function and navigation rows do not fit in a card-sized deck. They come
   back in fullscreen, and the Type tab carries them at every size - so nothing
   here is the only way to reach a key. */
#padkbd .krow.fn,#padkbd .krow.nav{display:none}
/* The rows divide whatever height the card has, rather than being computed from
   it. Working out key height by arithmetic meant every change to the padding or
   the type row could push the total past the card, and on short landscape
   screens it did. Sharing the space cannot overflow by construction; the cap
   stops keys becoming absurd on a tall display. */
#padkbd .krow{flex:1 1 0;min-height:0;max-height:60px}
#padkbd .krow button{min-height:0;height:100%}
/* The numpad is a grid of fixed rows everywhere else; in the deck it has to
   share the height like every other block or it overflows the screen. The cap
   matters: deck rows stop growing at 92px, and without the same ceiling here the
   numpad's five rows stretch past them and Num/ / / * stops sitting level with
   the number row. */
#padkbd .kpad{flex:1 1 auto;min-height:0;grid-auto-rows:minmax(0,1fr)}
#padkbd .kpad button{min-height:0;height:auto}
.padwrap.fs #padkbd .kpad{max-height:calc(92px * 5 + 6px * 4)}
@media(max-height:700px){
  #padkbd{gap:6px;--dpad:7px}
  .pkrow input,.pkrow .btn{height:34px}
}
/* Nothing is hidden for lack of height any more. The digits row used to go on a
   short screen, which was survivable while the compact layout kept every digit
   one tap away on the 123 layer - but the wider layouts have no 123 layer, so
   hiding that row took the numbers away entirely with no way to reach them. The
   rows share the card's height instead, which cannot overflow by construction.
   Shorter still and the type field goes, because the Type tab has one and keys
   people can hit matter more here. */
@media(max-height:360px){
  .padwrap:not(.fs) .pkrow{display:none}
  /* That row was what kept the keys out from under the two corner buttons. A
     screen this short is a phone on its side, wide but with no height to give,
     so the keys make room beside the buttons rather than below them. */
  .padwrap.kb:not(.fs) #padkbd{padding-top:48px}
}
@media(max-height:360px) and (min-width:560px){
  .padwrap.kb:not(.fs) #padkbd{padding-top:var(--dpad);padding-right:86px}
}
/* Below 310px the shared rule lets rows wrap onto a second line for readability.
   The Type tab can grow to absorb that; a deck locked to the pad's height cannot
   - letting it wrap was measured at 12.7px tall keys, which is not a key at all.
   So the deck keeps its strict columns and shrinks its labels instead, since a
   short label on a key you can hit beats a tidy one on a key you cannot. */
@media(max-width:309px){
  /* :not(.fn):not(.nav) is load bearing. This selector carries an id, so it
     outranks the auto-fit rule those two rows rely on, and without the guard
     "Ctrl+C" and "Alt+Tab" get a 23px column in fullscreen and are cut off. */
  #padkbd .kmain.c12 .krow:not(.fn):not(.nav){grid-template-columns:repeat(12,1fr)}
  /* Twelve columns in a 280px card only clears an 18px key if the gaps and the
     deck's own padding give their pixels back. .ic-sm is 18px and the column is
     narrower than that, so the glyphs come down with the text as well. */
  #padkbd{--dpad:2px;gap:4px}
  #padkbd .krow{gap:2px}
  #padkbd .krow button{font-size:9px;padding:0;border-radius:5px}
  #padkbd .krow button .ic{width:12px;height:12px}
}
/* The corner tools are two 34px buttons inset by 10px, so they occupy the last
   88px of the card. Measured from the card rather than the row, or the deck's
   own padding would silently eat into the gap and the Enter key would slide
   under the fullscreen button. */
.padwrap.kb .pkrow{padding-right:calc(88px - var(--dpad))}
.pkrow{display:flex;gap:7px;flex:0 0 auto}
/* width:0 is load bearing. A text input reports a default content width of about
   twenty characters, and a flex item's min-content contribution is what the grid
   track above sizes itself from - so without this the card grew ~50px wider than
   the trackpad face and pushed itself off the side of the screen. */
.pkrow input{flex:1 1 auto;width:0;min-width:0;height:38px;padding:0 11px;border-radius:10px;
  background:rgba(0,0,0,.34);border:1px solid var(--line);color:var(--fg);font-size:16px}
.pkrow .btn{flex:0 0 auto;height:38px;padding:0 12px}
@media(max-width:400px){.pkrow .btn{padding:0 9px;font-size:12px}}
/* Fullscreen has room for the whole keyboard. The tools and the exit pill live
   across the top, so the deck starts below them rather than reserving a corner.
   The extra bottom padding keeps the last row of keys - arrows and space - out
   from under Safari's toolbar, which env() does not always report. */
.padwrap.fs #padkbd{height:100%;padding-top:calc(58px + env(safe-area-inset-top));padding-bottom:16px}
.padwrap.fs.kb .pkrow{padding-right:0}
.padwrap.fs #padkbd .krow.fn,.padwrap.fs #padkbd .krow.nav{display:grid}
/* Fullscreen rows may run taller than in the card, but not without limit - on a
   4K display an unbounded row would give a single key the height of a laptop. */
.padwrap.fs #padkbd .krow{max-height:92px}
@media(max-height:520px){
  .padwrap.fs #padkbd .krow.fn,.padwrap.fs #padkbd .krow.nav{display:none}
}
/* the phone-width bleed below is for a full-width card and would run under the
   pad card's rounded corners; the id selector above keeps the deck out of it */
.padhint{
  position:absolute;left:50%;bottom:12px;transform:translateX(-50%);
  display:flex;gap:6px;flex-wrap:wrap;justify-content:center;max-width:calc(100% - 20px);
  pointer-events:none;transition:opacity .2s;
}
.padhint i{
  font-style:normal;font-size:10.5px;line-height:1;letter-spacing:.2px;color:var(--fg3);
  background:rgba(255,255,255,.05);border:1px solid rgba(255,255,255,.07);border-radius:999px;padding:5px 9px;white-space:nowrap;
}
#padarea.live .padhint{opacity:0}
@media(max-height:520px){.padhint{display:none}}
.padtools{position:absolute;top:10px;right:10px;display:flex;gap:7px;z-index:2}
.padtools .iconbtn{width:34px;height:34px;background:rgba(0,0,0,.45);backdrop-filter:blur(6px)}
.padbadge{position:absolute;top:10px;left:12px;font-size:11px;font-variant-numeric:tabular-nums;color:var(--acc);
  letter-spacing:.4px;pointer-events:none;z-index:2;text-transform:uppercase}
.blip{position:absolute;width:52px;height:52px;margin:-26px 0 0 -26px;border-radius:50%;pointer-events:none;
  background:radial-gradient(circle,rgba(0,210,255,.30),rgba(0,210,255,.06) 65%,transparent 70%);
  border:1px solid rgba(0,210,255,.45);will-change:transform}
/* long press progress - tells you the grab is coming instead of leaving you guessing */
.hold{position:absolute;width:58px;height:58px;margin:-29px 0 0 -29px;border-radius:50%;pointer-events:none;
  border:2px solid var(--ok);opacity:0;transform:scale(.32);will-change:transform,opacity}
.hold.go{animation:holdgrow linear forwards}
@keyframes holdgrow{from{opacity:.12;transform:scale(.32)}to{opacity:.9;transform:scale(1)}}
.padwrap.fs .fsbar{
  position:absolute;left:0;right:0;bottom:0;z-index:3;display:flex;gap:8px;padding:10px 12px;
  /* Safari draws its own toolbar over the bottom of the viewport and does not
     always report it through env(), so the bar is lifted clear by a floor value
     as well. Without this the Exit button sits underneath browser chrome and
     cannot be tapped at all. */
  padding-bottom:calc(10px + max(env(safe-area-inset-bottom), 20px));
  /* a phone on its side has the notch at one end of this bar */
  padding-left:calc(12px + env(safe-area-inset-left));padding-right:calc(12px + env(safe-area-inset-right));
  background:linear-gradient(0deg,rgba(6,8,13,.94),rgba(6,8,13,0));
}
.fsbar{display:none}
.padwrap.fs .fsbar{display:flex}
/* The bar holds pad controls only. Leaving fullscreen lives at the top, out of
   reach of the thumbs that are working the pad, so a drag cannot end the session
   by accident. */
.padwrap.fs .fsbar .btn{flex:1 1 0;min-width:0}
/* the hints would otherwise sit behind that bar */
.padwrap.fs .padhint{bottom:calc(80px + env(safe-area-inset-bottom))}
/* the labelled pill says it better than an icon, so the corner toggle steps
   aside and leaves Grab alone up there */
.padwrap.fs .padtools #btnFs{display:none}
/* During real fullscreen only padwrap is rendered, so the way out has to live
   inside it. Top-left, labelled, and clear of every browser's chrome. */
.fsexit{display:none}
.padwrap.fs .fsexit{
  display:inline-flex;align-items:center;gap:7px;position:absolute;z-index:4;
  top:calc(10px + env(safe-area-inset-top));left:calc(12px + env(safe-area-inset-left));
  height:36px;padding:0 14px;border-radius:999px;font-size:13px;font-weight:600;
  background:rgba(0,0,0,.55);backdrop-filter:blur(8px);
  border:1px solid rgba(255,255,255,.18);color:var(--fg);
}
.padwrap.fs .fsexit:active{transform:scale(.95);background:rgba(0,0,0,.72)}
.padwrap.fs .padtools{top:calc(10px + env(safe-area-inset-top));right:calc(10px + env(safe-area-inset-right))}
/* the app's own chrome must never sit over a fullscreen pad */
body.fsmode .tabbar,body.fsmode .topbar{display:none}

/* ---------------- knobs ---------------- */
.knobs{display:grid;grid-template-columns:repeat(auto-fit,minmax(146px,1fr));gap:14px}
.knob{display:flex;flex-direction:column;align-items:center;gap:10px;padding:14px 8px 12px;border-radius:var(--r2);
  background:var(--surface2);border:1px solid var(--line);position:relative}
.knob .dial{position:relative;width:100%;max-width:min(138px,34dvh);aspect-ratio:1;touch-action:none;user-select:none;cursor:grab}
.knob .dial:active{cursor:grabbing}
.knob .tks{position:absolute;inset:0;width:100%;height:100%;display:block;overflow:visible}
.tk{stroke:rgba(255,255,255,.16);stroke-width:1.9;stroke-linecap:round;transition:stroke .1s linear}
.tk.on{stroke:var(--acc)}
/* one soft bloom behind the lit ticks instead of a filter on each - filters per
   element are what makes a dial like this stutter on a phone */
.knob .glow{position:absolute;inset:6%;border-radius:50%;pointer-events:none;opacity:0;transition:opacity .18s;
  background:radial-gradient(circle,transparent 58%,rgba(0,210,255,.20) 72%,transparent 82%)}
.knob .dial.act .glow{opacity:1}
.knob .cap{
  position:absolute;inset:14%;border-radius:50%;pointer-events:none;
  background:radial-gradient(circle at 34% 26%,#333b47 0%,#1b212b 44%,#0b0e14 100%);
  border:1px solid rgba(255,255,255,.07);
  box-shadow:
    0 12px 24px rgba(0,0,0,.7),
    0 3px 6px rgba(0,0,0,.55),
    inset 0 1.5px 0 rgba(255,255,255,.13),
    inset 0 -12px 20px rgba(0,0,0,.6);
}
.knob .cap::after{
  content:'';position:absolute;inset:7%;border-radius:50%;
  background:linear-gradient(158deg,rgba(255,255,255,.07),transparent 52%);
}
.knob .ptr{position:absolute;inset:14%;border-radius:50%;pointer-events:none;will-change:transform}
.knob .ptr i{
  position:absolute;left:50%;top:8%;width:7px;height:7px;margin-left:-3.5px;border-radius:50%;
  background:var(--acc);box-shadow:0 0 8px 2px rgba(0,210,255,.7),0 0 3px rgba(255,255,255,.9);
}
.knob .kv{position:absolute;inset:0;display:grid;place-items:center;pointer-events:none;text-align:center}
.knob .kv em{display:block;font-style:normal;font-size:14px;font-weight:600;font-variant-numeric:tabular-nums;color:var(--fg2)}
.knob .mn,.knob .mx{position:absolute;bottom:2%;font-size:9px;letter-spacing:1px;color:var(--fg3);pointer-events:none}
.knob .mn{left:2%}.knob .mx{right:2%}
.knob .kn{display:flex;align-items:center;justify-content:center;gap:6px;font-size:12px;font-weight:560;
  color:var(--fg2);text-align:center;line-height:1.2}
.knob .kn .ic{width:16px;height:16px;color:var(--fg3)}
.knob .edit{position:absolute;top:6px;right:6px;width:28px;height:28px;border-radius:8px;display:grid;place-items:center;
  color:var(--fg3);opacity:0;transition:.16s;z-index:2}
.knob:hover .edit,.knob:focus-within .edit{opacity:1}
@media(hover:none){.knob .edit{opacity:.55}}

/* ---------------- beta badge ---------------- */
.beta{display:inline-block;margin-left:6px;padding:1px 6px;border-radius:6px;font-size:9px;
  font-weight:700;letter-spacing:.5px;text-transform:uppercase;vertical-align:middle;
  color:#ffcf6b;background:rgba(255,180,60,.14);border:1px solid rgba(255,180,60,.5)}
.navbtn .beta{font-size:8px;padding:0 4px;margin-left:5px}
.tabbar .hasbeta::after{content:"";position:absolute;top:9px;left:calc(50% + 10px);width:6px;height:6px;border-radius:50%;background:#ffcf6b}

/* ---------------- gamepad ---------------- */
/* always three across, whatever the width - a controller that stacks vertically
   on a phone is unusable, so the parts scale instead of wrapping */
.padlayout{display:grid;gap:10px;grid-template-columns:1fr auto 1fr;align-items:center}
.stick{width:100%;max-width:min(clamp(92px,25vw,190px),44dvh);aspect-ratio:1;margin:0 auto;position:relative;touch-action:none;user-select:none}
.stick .base{position:absolute;inset:0;border-radius:50%;
  background:radial-gradient(circle at 50% 38%,#182233,#0b1018 70%);
  border:1px solid var(--line);box-shadow:inset 0 8px 22px rgba(0,0,0,.6),0 4px 18px rgba(0,0,0,.4)}
.stick .ring{position:absolute;inset:13%;border-radius:50%;border:1px dashed rgba(255,255,255,.09)}
.stick .cross{position:absolute;inset:0;opacity:.22}
.stick .cross i{position:absolute;background:var(--fg3)}
.stick .cross i:nth-child(1){left:50%;top:8%;bottom:8%;width:1px;transform:translateX(-.5px)}
.stick .cross i:nth-child(2){top:50%;left:8%;right:8%;height:1px;transform:translateY(-.5px)}
.stick .cap{
  position:absolute;left:50%;top:50%;width:46%;height:46%;margin:-23% 0 0 -23%;border-radius:50%;
  background:radial-gradient(circle at 42% 32%,#3d4a5e,#141b26 72%);
  border:1px solid rgba(255,255,255,.14);
  box-shadow:0 8px 18px rgba(0,0,0,.55),inset 0 -6px 12px rgba(0,0,0,.5),inset 0 4px 8px rgba(255,255,255,.06);
  will-change:transform;transition:transform .16s var(--ease);
}
.stick.act .cap{transition:none}
.stick.act .base{border-color:var(--line2)}
.stick .lbl{position:absolute;left:0;right:0;bottom:-19px;text-align:center;font-size:10px;color:var(--fg3);letter-spacing:1px}
.dpad{width:clamp(102px,29vw,150px);aspect-ratio:1;position:relative;margin:0 auto;touch-action:none}
.dpad button{position:absolute;background:var(--surface2);border:1px solid var(--line);display:grid;place-items:center;color:var(--fg2)}
.dpad .u{left:33.3%;top:0;width:33.4%;height:34.7%;border-radius:10px 10px 0 0}
.dpad .d{left:33.3%;bottom:0;width:33.4%;height:34.7%;border-radius:0 0 10px 10px}
.dpad .l{top:33.3%;left:0;width:34.7%;height:33.4%;border-radius:10px 0 0 10px}
.dpad .r{top:33.3%;right:0;width:34.7%;height:33.4%;border-radius:0 10px 10px 0}
.dpad .c{position:absolute;left:33.3%;top:33.3%;width:33.4%;height:33.4%;background:var(--surface);border:1px solid var(--line)}
.dpad button:active,.dpad button.on{background:rgba(0,210,255,.25);border-color:var(--acc);color:var(--fg)}
.faces{width:clamp(102px,29vw,150px);aspect-ratio:1;position:relative;margin:0 auto}
.faces button{position:absolute;width:34.7%;height:34.7%;border-radius:50%;font-weight:700;font-size:clamp(12px,3.4vw,15px);
  background:var(--surface2);border:1px solid var(--line);display:grid;place-items:center}
.faces .n{left:32.7%;top:0}.faces .s{left:32.7%;bottom:0}.faces .w{left:0;top:32.7%}.faces .e{right:0;top:32.7%}
.faces .s{color:#7ee787;border-color:rgba(126,231,135,.35)}
.faces .e{color:#ff7b72;border-color:rgba(255,123,114,.35)}
.faces .w{color:#79c0ff;border-color:rgba(121,192,255,.35)}
.faces .n{color:#f2cc60;border-color:rgba(242,204,96,.35)}
.faces button:active,.faces button.on{background:rgba(0,210,255,.22);border-color:var(--acc)}
.gpoff{position:relative}
.gpoff::after{content:'';position:absolute;inset:-4px;border-radius:var(--r);background:rgba(7,9,15,.72);backdrop-filter:blur(2px)}
.gpoff>.gpmsg{position:absolute;inset:0;z-index:2;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:12px;text-align:center;padding:20px}
.gpoff>.gpmsg .ic{width:30px;height:30px;flex:0 0 auto;color:var(--fg3)}
.gpoff>.gpmsg p{max-width:34ch}

/* ---------------- keyboard ---------------- */
/* The keyboard is up to three blocks side by side, exactly as a physical one is:
   the alphanumeric block, the navigation cluster and the numpad. Which blocks
   exist is decided in JS from the measured width - see kbTier - so a wider
   screen gets more keys rather than the same few keys stretched.

   The flex ratios are the real proportions: ANSI main is 15u, the nav cluster is
   3u and the numpad is 4u. Giving the blocks those numbers means one key is the
   same width in all three, which is what makes them read as one keyboard.

   Blocks are bottom aligned, so the space bar and the arrow cluster share a
   baseline however many clusters sit above them. Every row is a grid, because
   flexbox could not hold the columns: with flex-basis:0 the unit width depends
   on the number of gaps in the row, so the up arrow and the down arrow landed a
   couple of pixels apart. */
.kbd{display:flex;align-items:flex-end;gap:10px;margin-top:12px;
  /* One row height for every block, or they cannot line up. Six rows plus the
     type field sit between the header and the tab bar, so a short window needs
     short keys and a tall one can afford more. */
  --kh:clamp(26px, calc((100dvh - 250px) / 7), 52px)}
.kblock{display:flex;flex-direction:column;gap:6px;min-width:0}
.kmain{flex:15 1 0}
/* The nav cluster is a fifth of the main block's width and its legends are
   words, so it is the one block whose type has to be sized from its own width
   rather than from the tier. It is a query container for that reason - and it
   holds no fixed descendant, so the containment it brings is harmless here. */
.kside{flex:3 1 0;container-type:inline-size}
.knum{flex:4 1 0}
.krow{display:grid;gap:6px}
/* Twelve columns for a phone held upright: enough for a left Shift, the letters,
   the slash, a right Shift and a real inverted-T arrow cluster, which ten could
   not hold at once. */
.kmain.c12 .krow{grid-template-columns:repeat(12,1fr)}
/* Rule 5 (docs/DESIGN_REVIEW.md): Esc + F1-F12 is 13 keys - on a phone it was 8 + 5. Esc spans two rows on the left,
   F1-F6 over F7-F12: two even rows, Esc where hands expect it. */
.kmain.c12 .krow.fn{grid-template-columns:repeat(7,1fr)}
.kmain.c12 .krow.fn>:first-child{grid-row:span 2;height:auto;max-height:none;align-self:stretch}
/* ANSI is exactly 15u wide, so sixty columns makes 1u four columns and every
   real key width - 1.25u, 1.5u, 1.75u, 2u, 2.25u, 2.75u, 6.25u - lands on a
   whole number. That is what makes these rows authentic rather than guessed. */
.kmain.ansi .krow{grid-template-columns:repeat(60,1fr)}
.kside .krow{grid-template-columns:repeat(3,1fr)}
.kpad{display:grid;grid-template-columns:repeat(4,1fr);grid-auto-rows:var(--kh);gap:6px}
/* On the compact layout the function and navigation rows carry long labels and
   leave the twelve column grid rather than truncate them. Neither holds an
   arrow, so nothing depends on their alignment. */
.kmain.c12 .krow.fn{grid-template-columns:repeat(7,1fr)}
.kmain.c12 .krow.nav{grid-template-columns:repeat(auto-fit,minmax(58px,1fr))}
.kgap{height:var(--kh)}
.krow button,.kpad button{
  min-width:0;padding:0 2px;border-radius:9px;height:var(--kh);
  background:var(--surface2);border:1px solid var(--line);font-size:13px;font-weight:560;
  overflow:hidden;text-overflow:ellipsis;white-space:nowrap;transition:transform .1s var(--ease),background .14s;
  /* fast repeated taps otherwise start selecting the key's own label and pop up
     the copy bar over the keyboard */
  user-select:none;-webkit-user-select:none;-webkit-touch-callout:none;
}
/* The tall Plus and Enter span two rows, so they have to grow with the gap too. */
.kpad button{height:auto;min-height:var(--kh)}
.krow button:active,.kpad button:active{transform:scale(.92);background:rgba(0,210,255,.28)}
.krow button.dn,.kpad button.dn{background:rgba(0,210,255,.34);border-color:var(--acc);transform:scale(.94)}
.krow button.mod{background:rgba(0,210,255,.08);color:var(--acc)}
.krow button.mod.on{background:rgba(0,210,255,.34);border-color:var(--acc);color:var(--fg)}
.krow button .ic,.kpad button .ic{margin:0 auto}
/* The wider layouts carry far more keys, so their caps have to be smaller or the
   labels collide. Sized per tier rather than per breakpoint, because what
   matters is how many keys are in the row, not how wide the window is. */
.kbd.t-ansi .krow button{font-size:12px}
.kbd.t-tkl .krow button,.kbd.t-full .krow button,
.kbd.t-tkl .kpad button,.kbd.t-full .kpad button{font-size:11.5px}
/* Three columns and two gaps, so one nav key is a shade under a third of the
   block: 9cqi keeps a five character legend like PrtSc inside its cap at every
   width. A fixed size cannot - 10px fitted the cluster on a laptop and cut Home
   in half on a 25px column, which is what shipped before this.
   The leading .kbd is load bearing: without it this loses to the tier rules
   above on specificity and the cluster silently keeps their 12px type. */
.kbd .kside .krow button{font-size:clamp(6px,9cqi,11px);padding:0 1px;letter-spacing:-.01em}
/* Phone keyboards win their key size by giving up page padding, not by shrinking
   the keys. Same trade here, so a 375px screen gets ~30px keys like iOS does. */
@media(max-width:430px){
  .krow,.kblock{gap:5px}
  .kbd{gap:6px}
  /* 1px of side padding rather than 2. With twelve columns a 360px phone gives a
     23px key, and the widest modifier cap needs every pixel back that the
     padding was taking. */
  .krow button{font-size:12px;border-radius:8px;padding:0 1px}
  .kmain.c12 .krow.fn{grid-template-columns:repeat(7,1fr)}
  .kmain.c12 .krow.nav{grid-template-columns:repeat(auto-fit,minmax(54px,1fr))}
  /* A phone keyboard buys its key size from the page margin, not by shrinking
     the keys. Same trade: the keys card gives up side padding and the keyboard
     itself bleeds a little past it. */
  #v-keys .card{padding-left:9px;padding-right:9px}
  .kbd{margin-left:-4px;margin-right:-4px}
}
/* The longest compact caps ("Ctrl", "Alt", "Tab", "?123") ran one or two pixels
   past a 21-23px key. Their type is a tenth smaller than their neighbours'; the
   keys stay the same size. Not below 310px, where the deck is already at 9px. */
@media(max-width:520px) and (min-width:431px){
  .kmain.c12 .krow button:is([data-k="#CTRL"],[data-k="#ALT"],[data-k="TAB"],[data-k^="@"]){
    font-size:11.5px;letter-spacing:-.03em;padding:0}
}
@media(max-width:430px) and (min-width:360px){
  .kmain.c12 .krow button:is([data-k="#CTRL"],[data-k="#ALT"],[data-k="TAB"],[data-k^="@"]){
    font-size:10.8px;letter-spacing:-.03em;padding:0}
}
@media(max-width:359px) and (min-width:310px){
  .kmain.c12 .krow button:is([data-k="#CTRL"],[data-k="#ALT"],[data-k="TAB"],[data-k^="@"]){
    font-size:9.5px;letter-spacing:-.03em;padding:0}
}
@media(max-width:359px){
  .krow,.kblock{gap:4px}
  .krow button{font-size:10.5px;border-radius:7px;padding:0 1px}
  .krow button .ic{width:15px;height:15px}
  .kmain.c12 .krow.fn{grid-template-columns:repeat(7,1fr)}
  .kmain.c12 .krow.nav{grid-template-columns:repeat(auto-fit,minmax(48px,1fr))}
  #v-keys .card{padding-left:7px;padding-right:7px}
  .kbd{margin-left:-5px;margin-right:-5px}
}
/* Past this a full-size layout is already on screen, so the cap only stops the
   keys becoming absurdly wide on a very large display. */
@media(min-width:1500px){
  .kbd{max-width:1460px;margin-left:auto;margin-right:auto}
}
/* Under about 440px of height the compact layout is tight, so the card heading
   steps aside to give the keys the room. Rows are never hidden: Esc, Del, PgUp
   and PgDn exist on those two rows and nowhere else, so dropping them would take
   keys away with no way to reach them. */
@media(max-height:440px){
  #v-keys .card>.ch{display:none}
  .kbd{--kh:clamp(24px, calc((100dvh - 150px) / 7), 44px);margin-top:8px}
}
/* Below about 300px a twelve column row gives 17px keys with the labels cut off.
   Wrapping is the lesser evil: arrow alignment is lost, but every key is
   readable and hittable, which matters more on a screen this small. */
@media(max-width:309px){
  .kmain.c12 .krow{grid-template-columns:repeat(auto-fit,minmax(30px,1fr))}
  .kmain.c12 .krow.nav{grid-template-columns:repeat(auto-fit,minmax(44px,1fr))}
  .krow button{font-size:10.5px}
  .krow button{font-size:10.5px}
}

/* ---------------- shortcuts ---------------- */
.scbar{display:flex;flex-wrap:wrap;gap:9px;align-items:center;margin-bottom:13px}
.scbar .seg{flex:1 1 210px}
.scbar .seg button{flex:1 1 0;padding:0 8px}
.scsearch{flex:2 1 170px;min-width:0;min-height:40px;padding:9px 12px;border-radius:var(--r2);
  background:rgba(0,0,0,.32);border:1px solid var(--line);font-size:16px}
.scsearch:focus{outline:none;border-color:var(--acc);box-shadow:0 0 0 3px rgba(0,210,255,.13)}
/* Collapsible group. No overflow:hidden - the header rounds its own top corners
   instead, so nothing is ever clipped against the card's radius. */
.scg{border:1px solid var(--line);border-radius:var(--r2);background:rgba(255,255,255,.02)}
.scg+.scg{margin-top:9px}
.scgh{display:flex;align-items:center;gap:10px;width:100%;padding:12px 13px;text-align:left;
  border-radius:var(--r2);transition:background .16s}
.scgh .ic{color:var(--acc)}
.scgh h2{flex:1;min-width:0;font-size:13px;font-weight:620;letter-spacing:.3px;text-transform:uppercase}
.scgh .cnt{font-size:11px;color:var(--fg3);font-variant-numeric:tabular-nums}
.scgh .chev{color:var(--fg3);transition:transform .18s var(--ease)}
.scg.open .scgh{background:rgba(0,210,255,.06);border-radius:var(--r2) var(--r2) 0 0}
.scg.open .scgh .chev{transform:rotate(180deg)}
/* 132px is the widest minimum that still gives two columns inside a card on a
   360px phone, once main, card and grid padding are taken out. */
/* The same 10px all round: the tiles never sit hard against the open heading. */
.scgrid{display:none;grid-template-columns:repeat(auto-fill,minmax(132px,1fr));gap:8px;padding:10px}
.scg.open .scgrid{display:grid}
/* label above, keys below - a wide row wastes most of a phone's width */
.sck{display:flex;flex-direction:column;align-items:flex-start;justify-content:space-between;gap:10px;
  min-height:72px;padding:10px;border-radius:10px;background:var(--surface2);border:1px solid var(--line);
  text-align:left;transition:transform .12s var(--ease),background .16s,border-color .16s}
.sck b{font-size:12.5px;font-weight:520;line-height:1.3;
  display:-webkit-box;-webkit-line-clamp:2;-webkit-box-orient:vertical;overflow:hidden}
.sck:active{transform:scale(.96);background:rgba(0,210,255,.18);border-color:var(--acc)}
.sck .keys{max-width:100%;justify-content:flex-start;flex-wrap:nowrap}
.keys.mac{gap:4px}.keys.mac .kcap.m{font-size:13px;min-width:25px;padding:0 5px}
.keys{display:flex;align-items:center;gap:3px;flex:0 0 auto;flex-wrap:wrap;justify-content:flex-end;max-width:56%}
/* a key cap, not a code span - the thicker bottom border is the whole illusion */
.kcap{display:inline-flex;align-items:center;justify-content:center;min-width:23px;height:23px;padding:0 6px;
  border-radius:6px;background:rgba(255,255,255,.07);border:1px solid var(--line);border-bottom-width:2px;
  font-size:11px;font-weight:600;color:var(--fg2);white-space:nowrap}
.kcap.m{color:var(--acc);background:rgba(0,210,255,.10);border-color:rgba(0,210,255,.30);border-bottom-width:2px}
.kjoin{font-size:10px;color:var(--fg3)}

/* ---------------- app switcher ---------------- */
/* Mirrors what the host is already drawing: Alt stays down, one Tab per step,
   and letting go is the thing that actually raises the window. */
.asw{position:fixed;inset:0;z-index:700;display:none;flex-direction:column;align-items:center;justify-content:center;
  gap:15px;padding:24px;background:rgba(4,6,10,.88);backdrop-filter:blur(8px);text-align:center}
.asw.on{display:flex}
.asw h3{font-size:18px;font-weight:620}
.asw p{font-size:13px;color:var(--fg3);max-width:330px;line-height:1.5}
/* Four way, because the host's switcher is a grid of thumbnails, not a list.
   Left and right step with Tab, up and down move a row with the arrow keys. */
.aswpad{display:grid;grid-template-columns:repeat(3,auto);gap:10px;justify-content:center;align-items:center}
#aswUp{grid-area:1/2}#aswPrev{grid-area:2/1}#aswN{grid-area:2/2}#aswNext{grid-area:2/3}#aswDown{grid-area:3/2}
.aswbig{width:66px;height:66px;border-radius:50%;display:grid;place-items:center;
  background:var(--surface2);border:1px solid var(--line);color:var(--fg);transition:transform .12s var(--ease),background .14s}
.aswbig .ic{width:28px;height:28px}
.aswbig:active,.aswbig.hot{background:rgba(0,210,255,.24);border-color:var(--acc);transform:scale(.93)}
.aswn{font-size:26px;font-weight:650;font-variant-numeric:tabular-nums;color:var(--acc);text-align:center}
.asw .row{width:min(330px,100%)}
.asw{padding:max(24px,env(safe-area-inset-top)) max(24px,env(safe-area-inset-right))
             max(24px,env(safe-area-inset-bottom)) max(24px,env(safe-area-inset-left))}
/* A phone on its side, Safari's toolbars showing, is ~340px tall: stacked, the
   buttons that let go of Alt fell off the bottom. Side by side it all fits, with
   no scrolling while a key is held. */
@media(max-height:480px){
  .asw{flex-flow:row wrap;align-content:center;gap:8px 24px;padding-top:max(10px,env(safe-area-inset-top));
       padding-bottom:max(10px,env(safe-area-inset-bottom))}
  .asw h3,.asw p{display:none}
  .aswbig{width:54px;height:54px}
  .aswpad{gap:6px}
  .asw .row{width:auto;flex-direction:column;align-items:stretch;min-width:150px}
}
/* this tile is slid across, not tapped, so the browser must not treat the drag
   as a scroll and steal the pointer half way through */
[data-gs="switch_app"]{touch-action:none}

/* ---------------- PIN entry ---------------- */
/* .pinrow .pinbox, not .pinbox alone - `.fld input` sets width:100% and would
   otherwise win on specificity and stretch every box across the card. */
.pinrow{display:flex;gap:10px;justify-content:center;margin:6px 0 2px}
.pinrow .pinbox{
  width:56px;height:64px;flex:0 0 auto;padding:0;text-align:center;
  font-size:26px;font-weight:650;font-variant-numeric:tabular-nums;
  border-radius:13px;background:rgba(0,0,0,.34);border:1px solid var(--line);
  caret-color:var(--acc);transition:border-color .15s,box-shadow .15s,background .15s;
}
.pinrow .pinbox:focus{outline:none;border-color:var(--acc);box-shadow:0 0 0 3px rgba(0,210,255,.16)}
.pwrow{display:flex;gap:8px;align-items:center}
/* Explanations: short headed lists, readable at a glance on a phone */
.explain h4{font-size:13px;font-weight:650;margin:16px 0 6px;color:var(--fg)}
.explain h4:first-of-type{margin-top:4px}
.explain ul{margin:0;padding-left:18px;display:grid;gap:6px}
.explain li{font-size:13px;line-height:1.5;color:var(--fg2)}
.explain li b{color:var(--fg)}
.explain code{font-family:ui-monospace,SFMono-Regular,Menlo,monospace;font-size:12.5px;background:rgba(0,0,0,.34);
  border:1px solid var(--line);border-radius:6px;padding:1px 6px;white-space:nowrap}
.pwrow input{flex:1 1 auto;width:0;min-width:0}
.pwrow .btn{flex:0 0 auto}

/* ---------------- colophon ---------------- */
.colophon{display:flex;flex-direction:column;align-items:center;text-align:center;gap:7px;padding:26px 18px}
.colophon .mark{width:46px;height:46px;fill:none;stroke:var(--acc);stroke-width:2;
  stroke-linecap:round;stroke-linejoin:round;color:var(--acc)}
.colophon .name{font-size:21px;font-weight:700;letter-spacing:.4px;color:var(--fg)}
.colophon .blurb{font-size:12.5px;color:var(--fg3);max-width:34ch;line-height:1.5}
.colophon .by{display:flex;align-items:center;gap:6px;margin-top:5px;font-size:13px;color:var(--fg2)}
.colophon .by .heart{width:14px;height:14px;color:#ff5a7a}
.colophon .ver{font-size:11px;color:var(--fg3);font-variant-numeric:tabular-nums;letter-spacing:.3px}
.pinrow .pinbox.filled{border-color:var(--acc2);background:rgba(0,210,255,.09)}
.pinrow.bad .pinbox{border-color:var(--bad);background:rgba(255,90,90,.10)}
.pinrow.bad{animation:shake .32s var(--ease)}
@keyframes shake{20%{transform:translateX(-6px)}60%{transform:translateX(6px)}100%{transform:none}}
@media(max-width:359px){.pinrow{gap:7px}.pinrow .pinbox{width:48px;height:56px;font-size:22px}}

/* ---------------- mouse view ---------------- */
/* Shaped like the thing it stands for, so left and right need no label to be
   understood. One radius value is shared by the shell and the clip below it. */
.mouse{--mshape:47% 47% 36% 36%/40% 40% 28% 28%;
  width:min(178px,62%);aspect-ratio:.72;margin:0 auto;position:relative}
.mouse .shell{position:absolute;inset:0;border-radius:var(--mshape);
  background:linear-gradient(170deg,rgba(255,255,255,.07),rgba(255,255,255,.02));
  border:1px solid var(--line);box-shadow:inset 0 -14px 26px rgba(0,0,0,.45),0 8px 22px rgba(0,0,0,.35)}
/* The halves are plain rectangles clipped by the shell's own outline, so a press
   lights exactly the shape of that button - curved at the shoulder, straight
   where the two meet - instead of an approximation of it. */
.mouse .btns{position:absolute;inset:0;border-radius:var(--mshape);overflow:hidden}
.mouse .btns button{position:absolute;top:0;height:47%;width:50%;padding:15% 0 0;
  background:none;border:0;color:var(--fg3);font-size:10.5px;font-weight:500;letter-spacing:.3px;
  display:flex;align-items:flex-start;justify-content:center;transition:background .13s,color .13s}
.mouse .btns .l{left:0}
.mouse .btns .r{right:0}
.mouse .btns button:active{background:rgba(0,210,255,.26);color:var(--fg)}
/* the line stops short of the wheel at both ends, so nothing shows through it */
.mouse .split{position:absolute;left:50%;top:2%;height:45%;width:1px;transform:translateX(-.5px);
  background:linear-gradient(var(--line) 0 24%,transparent 24% 80%,var(--line) 80% 100%)}
.mouse .m{position:absolute;left:39.5%;top:13%;width:21%;height:25%;padding:0;border-radius:999px;
  touch-action:none;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:14%;overflow:hidden;
}
/* Ridges, so it reads as something you drag rather than something you press. */
.mouse .m i{display:block;width:52%;height:1.5px;border-radius:1px;background:rgba(255,255,255,.22);
  transition:background .14s}
.mouse .m.spin i{background:rgba(0,210,255,.65)}
.mouse .m.spin{background:rgba(0,210,255,.20);border-color:var(--acc)}
  background:#131922;border:1px solid var(--line);transition:background .13s,border-color .13s}
.mouse .m:active{background:rgba(0,210,255,.32);border-color:var(--acc)}

/* ---------------- lists / logs ---------------- */
.list{display:flex;flex-direction:column;gap:7px}
.item{display:flex;align-items:center;gap:11px;padding:11px 12px;border-radius:var(--r2);background:var(--surface2);border:1px solid var(--line)}.item[hidden]{display:none}
.kbrow{width:100%;min-height:48px;font:inherit;color:inherit;text-align:left;cursor:pointer}
.kbrow[aria-checked=true]{border-color:var(--acc)}
.kbline{margin:10px 0;padding:12px;border-radius:var(--r2);background:var(--surface2);border:1px solid var(--line);font:15px/1.7 ui-monospace,Menlo,Consolas,monospace;word-spacing:.3em;overflow-wrap:anywhere;user-select:text}
.frchk{display:flex;gap:10px;align-items:flex-start;margin:12px 0 4px;font-size:14px;line-height:1.4;cursor:pointer}
.frchk input{width:28px;height:28px;flex:none;margin:0;accent-color:var(--bad)}
.frbig{width:100%;min-height:52px;font-size:16px}
.netaway{display:flex;flex-wrap:wrap;gap:10px;align-items:center;margin:0 0 var(--mt);padding:12px 14px;border-radius:var(--r);
  background:rgba(255,176,46,.10);border:1px solid rgba(255,176,46,.32)}
.netaway[hidden]{display:none}
/* D-24: a terminal task running on the computer - every phone sees it, with Stop */
.taskbanner{display:flex;gap:10px;align-items:center;margin:0 0 var(--mt);padding:10px 14px;border-radius:var(--r);
  background:rgba(74,163,255,.12);border:1px solid rgba(74,163,255,.35)}
.taskbanner[hidden]{display:none}
.taskbanner.ai{background:rgba(180,120,255,.12);border-color:rgba(180,120,255,.38)}
.taskbanner .tx{flex:1;min-width:0;overflow:hidden;display:-webkit-box;-webkit-box-orient:vertical;-webkit-line-clamp:2;line-height:1.35;overflow-wrap:anywhere}
.taskbanner.ai .tx{-webkit-line-clamp:4}
/* D-31: Computer tasks - one short card: a search that also asks, a tab per kind, rows that say what each does.
   Touch targets 44px and more, text never cut (a description wraps), nothing runs from the card. */
.taskfind{display:flex;align-items:center;gap:10px;margin-top:12px;padding:0 14px;min-height:50px;border-radius:12px;
  background:var(--surface2);border:1px solid var(--line)}
.taskfind:focus-within{border-color:var(--acc);box-shadow:0 0 0 3px rgba(0,210,255,.18)}
.taskfind .ic{flex:0 0 auto;width:20px;height:20px;color:var(--fg3)}
.taskfind .taskmic{flex:0 0 auto;width:36px;height:36px;margin-right:-6px;background:transparent;border-color:transparent}.taskfind .taskmic .ic{color:var(--acc)}
body:not(.gpon) .tabbar [data-v=game]{display:none}
.taskfind input{flex:1;min-width:0;height:48px;padding:0;background:none;border:0;outline:none;box-shadow:none;
  font-size:16px;color:var(--fg)}
/* a long request (voice brings whole sentences) wraps to two lines and ends in ..., never cut at both ends */
.taskaskbtn{min-height:50px;font-size:15px;display:-webkit-box;-webkit-box-orient:vertical;-webkit-line-clamp:2;white-space:normal;overflow:hidden;line-height:1.3;padding:10px 16px;text-align:center}
#askReplyRow[hidden]{display:none}
.taskfull{margin:8px 4px 0;font-size:14px;line-height:1.4;color:var(--fg2);overflow-wrap:anywhere}.taskfull[hidden]{display:none}
.askout{margin-top:12px;padding:14px;border-radius:12px;background:var(--surface);border:1px solid var(--line)}
.taskaskrow{margin-top:10px}
/* The conversation with the computer's AI: what the person said, each step on one quiet line, the answer, and - when it
   needs them - a card that cannot be missed. */
.talk [hidden]{display:none!important}
.talk .ch{gap:10px}.talk .ch h2{flex:0 1 auto}
/* Stop stays in reach while it works, however long the conversation has grown. */
.talk.live .ch{position:-webkit-sticky;position:sticky;top:calc(-1*var(--mt)); /* over main's own padding: nothing shows above it */
  z-index:3;margin:-8px -10px 5px;padding:8px 10px;background:#10141d;border-radius:0 0 12px 12px}
.talkstate{margin-left:auto;font-size:13px;color:var(--fg2);white-space:nowrap}
.talkstate.need{color:var(--warn);font-weight:600}.talkstate.busy{color:var(--acc)}
/* Each named: "* + *" here made the browser look at every element of the page in every tab switch (6 ms of 34). */
.talklog{margin-top:2px}.tme,.tsaid,.tstep,.tneed,.tkeep,.talklog>.tnote,.tthink{margin-top:12px}
.tme{margin-left:auto;width:fit-content;max-width:86%;padding:10px 15px;border-radius:18px 18px 5px 18px;background:rgba(0,210,255,.13);
  color:var(--fg);font-size:14.5px;line-height:1.45;overflow-wrap:anywhere}
.tsaid{max-width:66ch;font-size:15.5px;line-height:1.55;color:var(--fg);overflow-wrap:anywhere}.tsaid p{margin:0}.tsaid p+p,.tsaid ul{margin-top:8px}
.tsaid a{color:var(--acc)}
.tstep summary{display:flex;align-items:center;gap:11px;min-height:36px;list-style:none;cursor:pointer;font-size:13.5px;color:var(--fg2)}
.tstep+.tstep{margin-top:2px}.tstep summary::-webkit-details-marker{display:none}
.tstep summary>span{flex:1 1 auto;min-width:0;overflow-wrap:anywhere}.tstep summary>em{font-style:normal;color:var(--fg3);font-size:12.5px;white-space:nowrap}
.tdot{flex:0 0 18px;width:18px;height:18px;border-radius:50%;display:flex;align-items:center;justify-content:center;color:var(--ok)}
.twake{margin-top:14px}.minesleep{display:flex;align-items:center;gap:14px}.minesleep p{flex:1;margin:0;font-size:14px;line-height:1.45;color:var(--fg2)}.minesleep[hidden]{display:none}#tAskAuto[hidden]{display:none}
.tdot .ic{width:16px;height:16px}.tdot.bad{color:var(--warn)}
.tdot.run{border:2px solid rgba(0,210,255,.22);border-top-color:var(--acc);animation:tspin .8s linear infinite}
@keyframes tspin{to{transform:rotate(360deg)}}
.tstep pre{margin:4px 0 8px 29px;padding:10px 12px;border-radius:10px;background:#05080d;border:1px solid var(--line);font:12.5px/1.5 ui-monospace,Menlo,Consolas,monospace;
  color:var(--fg2);white-space:pre-wrap;overflow-wrap:anywhere;max-height:260px;overflow:auto}
.tstep pre.cmd{color:var(--fg)}
.tneed{scroll-margin:16px 0 calc(var(--tab) + 28px);padding:16px;border-radius:16px;background:rgba(255,176,46,.07);border:1px solid rgba(255,176,46,.34)}
.tneed b{display:block;font-size:15.5px;line-height:1.35}.tneed p{margin:6px 0 0;font-size:14px;line-height:1.5;color:var(--fg2)}
.tneed pre{margin:10px 0 0;padding:10px 12px;border-radius:10px;background:#05080d;border:1px solid var(--line);font:12.5px/1.5 ui-monospace,Menlo,Consolas,monospace;
  white-space:pre-wrap;overflow-wrap:anywhere;max-height:180px;overflow:auto}
.tneed .row,.tneed .tpick{display:flex;flex-wrap:wrap;gap:8px;margin-top:14px}.tneed .row .btn{flex:1 1 auto;min-width:96px;min-height:48px;white-space:nowrap}
.tneed .tpick .chip{min-height:44px;font-size:14px;color:var(--fg);white-space:normal;text-align:left}
.tneed .pwrow{margin-top:12px}
.tnote{font-size:13.5px;line-height:1.5;color:var(--fg2)}
.tthink{display:flex;align-items:center;gap:11px;font-size:13.5px;color:var(--fg2)}
.talkkeep{margin-top:14px;min-height:44px}.talkkeep .ic{color:var(--acc)}
/* Remembered tasks: written down once, run without any AI. */
.mine{margin-top:16px}.mine h3{margin:0 0 8px}.mine .taskrow .tico{background:rgba(0,210,255,.16);color:var(--acc)}
.tkeep{padding:16px;border-radius:16px;background:rgba(0,210,255,.05);border:1px solid var(--line2);scroll-margin:16px 0 calc(var(--tab) + 28px)}
.tkeep>b{display:block;font-size:15.5px}.tkeep p{margin:6px 0 0;font-size:14px;line-height:1.5;color:var(--fg2)}
.rblank{display:block;margin-top:14px}.rblank span{display:block;margin-bottom:6px;font-size:13px;color:var(--fg2)}.rblank .tsinput{width:100%;margin:0}.rblank+.btn{margin-top:10px}.rblank+.tsgo,.rblank+.hint{margin-top:16px}.tneed .pwrow .tsinput{margin:0}
.rsteps{margin:14px 0 0;padding:0;list-style:none;counter-reset:s}.rsteps li{counter-increment:s;display:block;padding:8px 0 8px 32px;position:relative;font-size:14px;line-height:1.45;color:var(--fg)}
.rsteps li::before{content:counter(s);position:absolute;left:0;top:8px;width:21px;height:21px;border-radius:50%;background:var(--surface2);color:var(--fg2);font-size:12px;line-height:21px;text-align:center}
.rsteps pre{margin:6px 0 0;padding:9px 11px;border-radius:9px;background:#05080d;border:1px solid var(--line);font:12px/1.5 ui-monospace,Menlo,Consolas,monospace;color:var(--fg2);white-space:pre-wrap;overflow-wrap:anywhere;max-height:150px;overflow:auto}
.tkeep .row{display:flex;gap:8px;margin-top:16px}.tkeep .row .btn{flex:1 1 auto;min-height:48px;white-space:nowrap}
.talkask{margin-top:16px}.talksend{flex:0 0 auto;width:36px;height:36px;margin-right:-6px;border-radius:50%;background:var(--acc);border-color:transparent}
.taskfind .talksend .ic{color:#04121a}
@media (prefers-reduced-motion:reduce){.tdot.run{animation:none!important}}
.taskaskrow[hidden]{display:none}
.taskaskrow #tAskAuto{margin-top:8px;min-height:44px;font-size:13px;white-space:normal;text-align:left;line-height:1.3;padding:8px 14px}
/* Every kind of task in view at once - a row that scrolls sideways hides the ones off screen (the responsive matrix
   found them "never fully on screen"), so the tabs wrap: two lines on a phone, one on a wide screen. */
.tasktabs{display:flex;flex-wrap:wrap;gap:7px;margin-top:14px}
.tasktabs[hidden]{display:none}
/* Phones: one row that scrolls sideways, not four rows of tabs above the first task (320 px: 290 px of
   tabs, one task on screen). Bleeds to the card's edges; the fade says there is more. */
@media(max-width:619px){
  .tasktabs{flex-wrap:nowrap;overflow-x:auto;overscroll-behavior-x:contain;
    scrollbar-width:none;margin-left:-16px;margin-right:-16px;padding:0 16px 2px;scroll-padding:0 16px;
    -webkit-mask-image:linear-gradient(90deg,transparent 0,#000 16px,#000 calc(100% - 28px),transparent);
    mask-image:linear-gradient(90deg,transparent 0,#000 16px,#000 calc(100% - 28px),transparent)}
  .tasktabs::-webkit-scrollbar{display:none}
}
.tasktab{flex:0 0 auto;display:inline-flex;align-items:center;gap:6px;min-height:44px;padding:0 12px;
  border-radius:999px;background:var(--surface2);border:1px solid var(--line);color:var(--fg2);font-size:13.5px;transition:.16s}
.tasktab .ic{width:16px;height:16px}
.tasktab[aria-selected=true]{background:rgba(0,210,255,.16);border-color:var(--acc);color:var(--fg)}
/* D-32 terminal: every command run on the computer, what it printed and how it ended. Theme colours only. */
.termmode{margin-left:auto;font-size:12px;color:var(--fg2);display:inline-flex;align-items:center;gap:6px;text-align:right}
.termmode::before{content:'';width:7px;height:7px;border-radius:50%;background:var(--fg3);flex:0 0 7px}
.termmode.hidden::before{background:var(--ok)}.termmode.typed::before{background:var(--warn)}
.term{position:relative;display:flex;flex-direction:column;margin-top:12px;height:min(62vh,560px);min-height:300px;
  background:#05070c;border:1px solid var(--line);border-radius:var(--r2);overflow:hidden}
.termbar{display:flex;align-items:center;gap:2px;padding:4px 6px 4px 12px;background:var(--bg2);border-bottom:1px solid var(--line);min-height:48px}
.termbar .sp{flex:1}
.termdot{display:inline-flex;gap:5px;margin-right:10px}.termdot i{width:9px;height:9px;border-radius:50%;background:var(--surface2);border:1px solid var(--line)}
.termwho{font-size:12.5px;color:var(--fg2);white-space:nowrap;overflow:hidden;text-overflow:ellipsis;min-width:0}
.termbar .iconbtn{width:40px;height:40px;flex:0 0 40px}
.termbar .iconbtn[aria-pressed=true]{color:var(--acc)}
.termlog{flex:1;overflow:auto;overscroll-behavior:contain;padding:12px 14px;color:#cfdbe3;
  font:var(--tsize,13px)/1.55 ui-monospace,SFMono-Regular,Menlo,Consolas,monospace}
.termlog:focus-visible{outline:2px solid var(--acc);outline-offset:-2px}
.termempty{color:var(--fg2);font:14px/1.55 -apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;max-width:560px}
.termempty p{margin:0 0 8px}.termempty b{color:var(--fg)}
.tent{margin-bottom:12px}
.tcmd{display:flex;gap:8px;align-items:baseline}
.tps{color:var(--acc);flex:0 0 auto;font-weight:600}
.tcmd .tl{color:var(--fg);flex:1;min-width:0;overflow-wrap:anywhere}
.tst{flex:0 0 auto;font-size:11px;color:var(--fg3);font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;
  padding:1px 8px;border-radius:999px;border:1px solid var(--line);white-space:nowrap}
.tst.ok{color:var(--ok);border-color:rgba(34,211,154,.35)}.tst.bad{color:var(--bad);border-color:rgba(255,90,90,.4)}
.tent.run .tst{color:var(--warn);border-color:rgba(255,176,46,.4)}
.tout{margin:4px 0 0;white-space:pre-wrap;overflow-wrap:anywhere;font:inherit;color:#cfdbe3}
.termlog.nowrap .tout{white-space:pre;word-break:normal}
.tout:empty{display:none}
.tnote{margin-top:4px;color:var(--fg2);font:13px/1.5 -apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif}
.a1{font-weight:700}.a2{opacity:.7}.a4{text-decoration:underline}
.a30{color:#6b7b88}.a31{color:var(--bad)}.a32{color:var(--ok)}.a33{color:var(--warn)}.a34{color:#5aa8ff}.a35{color:#d38cff}.a36{color:var(--acc)}.a37{color:var(--fg)}
.termjump{position:absolute;right:12px;bottom:70px;z-index:2;display:inline-flex;align-items:center;gap:6px;height:36px;padding:0 14px;
  border-radius:999px;background:var(--acc);color:#001018;font-weight:600;font-size:13px;border:0;box-shadow:0 6px 18px rgba(0,0,0,.4)}
.termjump[hidden]{display:none}
.termin{display:flex;align-items:center;gap:8px;padding:6px 6px 6px 14px;background:var(--bg2);border-top:1px solid var(--line)}
.termin:focus-within{box-shadow:inset 0 0 0 1px var(--line2)}
.termin input{flex:1;min-width:0;height:44px;background:transparent;border:0;outline:none;color:var(--fg);
  font:16px ui-monospace,SFMono-Regular,Menlo,Consolas,monospace}   /* 16 px: iOS does not zoom the page on focus */
.termin .btn{min-height:44px}.termin .btn[hidden]{display:none}
.term.fs{position:fixed;inset:0;z-index:1000;height:auto;min-height:0;border:0;border-radius:0;
  padding:var(--sat) var(--sar) var(--sab) var(--sal);background:#05070c}
body.termfs{overflow:hidden}
@media(prefers-reduced-motion:no-preference){.tent.run .tst{animation:tpulse 1.4s ease-in-out infinite}}
@keyframes tpulse{50%{opacity:.55}}
#termCard .ch{flex-wrap:wrap}
@media(max-width:619px){#termCard .termmode{flex-basis:100%;margin:6px 0 0;text-align:left}
  .termbar .iconbtn{width:44px;height:44px;flex-basis:44px}.termdot{display:none}
  #btnTermSmaller,#btnTermBigger{display:none}.term{height:min(64vh,560px)}}
.relnotes{margin:4px 0 10px;padding-left:20px}.relnotes li{margin:5px 0;color:var(--fg2)}.relnotes b{color:var(--fg)}
.tasklist{display:grid;grid-template-columns:repeat(auto-fill,minmax(min(100%,290px),1fr));gap:10px;margin-top:10px}
.taskrow{display:flex;align-items:center;gap:13px;width:100%;min-height:68px;padding:12px 14px;border-radius:13px;
  background:var(--surface2);border:1px solid var(--line);color:var(--fg);text-align:left;transition:transform .12s,border-color .16s}
.taskrow:hover{border-color:var(--line2)}
.taskrow:active,.taskrow.pressed{transform:scale(.985);border-color:var(--acc)}
.taskrow .tico{flex:0 0 42px;height:42px;border-radius:12px;display:grid;place-items:center;
  background:rgba(0,210,255,.10);color:var(--acc)}
.taskrow .tico .ic{width:21px;height:21px}
.taskrow.danger .tico{background:rgba(255,90,90,.12);color:var(--bad)}
.taskrow .tx{flex:1;min-width:0}
.taskrow .tx b{display:block;font-size:15px;font-weight:600;line-height:1.3}
.taskrow .tx span{display:block;margin-top:3px;font-size:13px;line-height:1.4;color:var(--fg2)}.item .tx b span.tag{display:inline-block;margin-top:0;font-size:10px;line-height:1.5;color:var(--ok)}
.taskrow .tx em{font-style:normal;font-weight:600;color:var(--fg2)}
.taskrow .go{flex:0 0 auto;color:var(--fg2);display:grid}
.taskrow .go .ic{width:18px;height:18px}
.tbadge{flex:0 0 auto;font-size:11.5px;font-weight:600;padding:4px 10px;border-radius:999px;color:var(--bad);
  background:rgba(255,90,90,.12);border:1px solid rgba(255,90,90,.32)}
.tasknone{margin-top:12px}
.tasknone[hidden]{display:none}
.taskown{margin-top:14px;border-top:1px solid var(--line);padding-top:6px}
.taskownbtn{display:flex;align-items:center;width:100%;min-height:44px;padding:0;background:none;border:0;font-size:14px;color:var(--fg2);text-align:left;white-space:nowrap;cursor:pointer}
.taskownbtn::after{content:'';width:7px;height:7px;margin-left:10px;border:solid var(--fg2);border-width:0 2px 2px 0;transform:rotate(45deg) translateY(-2px);transition:.16s}
.taskownbtn[aria-expanded=true]::after{transform:rotate(-135deg) translateY(-2px)}
.taskown .pwrow{margin-top:6px}
.taskown .pwrow[hidden]{display:none}
/* the run sheet, and the live panel (it moves between the sheet and the card) */
.tsd{margin:0 0 14px;font-size:15px;line-height:1.5;color:var(--fg2)}
.tswarn{margin-bottom:14px}
.tswarn .tx b{white-space:normal;font-size:14px;line-height:1.4}
.tswarn .tx span{white-space:normal}
.tsinput{display:block;width:100%;height:50px;margin:6px 0 4px;padding:0 14px;font-size:16px;color:var(--fg);
  background:var(--surface2);border:1px solid var(--line);border-radius:12px;outline:none}
.tsinput:focus{border-color:var(--acc);box-shadow:0 0 0 3px rgba(0,210,255,.16)}
.tsmeta{display:flex;gap:10px;align-items:flex-start;margin:14px 0 10px;font-size:13.5px;line-height:1.45;color:var(--fg2)}
.tsmeta .ic{flex:0 0 auto;width:18px;height:18px;margin-top:1px;color:var(--fg3)}
.tscmd summary{display:flex;align-items:center;min-height:44px;font-size:13.5px;color:var(--fg2);cursor:pointer}
.tscmd .tasklines{margin-top:2px}
.tsgo{min-height:56px;margin-top:12px;font-size:16px}
.tsgo[hidden]{display:none}
.taskout{margin-top:14px}
.taskout[hidden]{display:none}
.taskhome .taskout{padding:14px;border-radius:12px;background:var(--surface);border:1px solid var(--line)}
.tsteps{display:flex;gap:6px;margin:0 0 14px;padding:0;list-style:none}
.tsteps li{flex:1;position:relative;padding-top:11px;font-size:12.5px;text-align:center;color:var(--fg2)}
.tsteps li::before{content:'';position:absolute;top:0;left:0;right:0;height:4px;border-radius:2px;background:var(--line)}
.tsteps li.done::before{background:var(--ok)}
.tsteps li.now{color:var(--fg)}
.tsteps li.now::before{background:var(--acc);animation:tspulse 1.1s ease-in-out infinite}
.tsteps li.bad{color:var(--bad)}
.tsteps li.bad::before{background:var(--bad)}
@keyframes tspulse{50%{opacity:.35}}
.tprog{height:4px;margin:-6px 0 14px;border-radius:2px;background:var(--line);overflow:hidden}
.tprog[hidden]{display:none}
.tprog i{display:block;width:0;height:100%;background:var(--acc)}
.taskhead{display:flex;flex-wrap:wrap;gap:4px 12px;align-items:baseline}
.taskhead b{flex:1 1 160px;min-width:0;font-size:15px;line-height:1.35}
.taskstate{font-size:14px;font-weight:600;color:var(--fg2)}
.taskstate.ok{color:var(--ok)}.taskstate.bad{color:var(--bad)}
.tasktime{font-size:13px;color:var(--fg2);font-variant-numeric:tabular-nums}
.tasklines{margin:10px 0 0;max-height:40vh;overflow:auto;padding:12px;border-radius:10px;background:rgba(0,0,0,.38);
  font:13px/1.5 ui-monospace,SFMono-Regular,Menlo,monospace;white-space:pre-wrap;word-break:break-word;user-select:text}
.taskhome .tasklines{max-height:200px}
.tasklines:empty{display:none}
.taskout #taskWhy{margin-top:10px;font-size:13.5px;line-height:1.45}
.taskout #taskWhy:empty{display:none}
.taskbtns{display:flex;flex-wrap:wrap;gap:8px;margin-top:14px}
.taskbtns .btn{flex:1 1 110px;min-height:48px}
.taskbtns .btn[hidden]{display:none}
/* keyboard users see where they are: a clear ring on every task control (the browser's default is faint on dark) */
.taskrow:focus-visible,.tasktab:focus-visible,.tsgo:focus-visible,.taskbtns .btn:focus-visible,.taskaskbtn:focus-visible,
.taskownbtn:focus-visible,.tscmd summary:focus-visible,.taskclear:focus-visible,#tAskAuto:focus-visible,.tasklines:focus-visible{
  outline:3px solid var(--acc);outline-offset:2px}
.tscmd summary{list-style:none}
.tscmd summary::-webkit-details-marker{display:none}
.tscmd summary::after{content:'';width:7px;height:7px;margin-left:12px;border:solid var(--fg3);border-width:0 2px 2px 0;transform:rotate(45deg) translateY(-2px);transition:.16s}
.tscmd[open] summary::after{transform:rotate(-135deg) translateY(-2px)}
.sheetin.tsrun .tsmeta,.sheetin.tsrun .tscmd,.sheetin.tsrun .tswarn,.sheetin.tsrun label.lbl,.sheetin.tsrun .tsinput{display:none}
#taskSlot .taskhead b{display:none}
#taskSlot .taskout{margin-top:4px}
.tasklines.big{font-size:22px;line-height:1.35;padding:14px 16px;font-weight:600;letter-spacing:.01em}
.taskclear{margin-left:auto;width:36px;height:36px}
.taskclear[hidden]{display:none}
.taskhome .taskhead b{flex:1 1 120px}
/* Typing at a chosen pace (keyboard view): the progress row shows only while it types */
.typeprog{align-items:center;margin-top:10px}
.typeprog[hidden]{display:none}
.typeprog .hint{flex:1 1 150px;margin:0;font-variant-numeric:tabular-nums}
.tadv{display:none;padding:12px 13px 13px}
.scg.open .tadv{display:block}     /* display:flex above would otherwise beat the hidden attribute */
.netaway .tx{flex:1 1 260px;display:flex;flex-direction:column;gap:3px;font-size:13.5px}
.netaway .tx span{color:var(--fg2)}
.netawaybtns{display:flex;flex-wrap:wrap;gap:8px;align-items:center}
.warnbox{background:color-mix(in srgb,var(--bad) 12%,var(--surface2));border-color:color-mix(in srgb,var(--bad) 38%,var(--line));margin-bottom:12px}
.item .tx{flex:1;min-width:0}
/* Rule 4 (docs/DESIGN_REVIEW.md): a name or description wraps rather than losing its end. */
.item .tx b{display:block;font-size:13.5px;font-weight:560;overflow-wrap:anywhere}
.item .tx span{display:block;font-size:11.5px;color:var(--fg3);overflow-wrap:anywhere}
/* A saved email address is a long label next to three or four controls. The text
   is what gives way, never the buttons - they used to be squeezed into each
   other on a 375px phone. */
.item>.btn{flex:0 0 auto}
.item>.ic{flex:0 0 auto}
@media(max-width:400px){
  .item{gap:8px;padding:10px 10px}
  .item>.iconbtn{width:34px;height:34px;border-radius:10px}
  .item>.btn.sm{padding:0 10px;font-size:12.5px}
}
@media(max-width:340px){
  .item{gap:6px}
  .item>.ic{display:none}          /* buys back 30px on an iPhone SE */
  .item>.iconbtn{width:31px;height:31px}
}
.tag{display:inline-block;vertical-align:2px;margin-left:6px;padding:1px 7px;border-radius:999px;font-size:10px;font-weight:600;letter-spacing:.02em;color:var(--ok);background:color-mix(in srgb,var(--ok) 16%,transparent);border:1px solid color-mix(in srgb,var(--ok) 38%,transparent)}
.log{background:#04060a;border:1px solid var(--line);border-radius:var(--r2);padding:10px;
  font-family:ui-monospace,Menlo,Consolas,monospace;font-size:11.5px;color:#6ee7a8;max-height:190px;overflow-y:auto;margin-top:10px}
.log div{white-space:pre-wrap;word-break:break-all;margin:1px 0}
.log .e{color:#ff8080}
.kv2{display:grid;grid-template-columns:auto 1fr;gap:6px 14px;font-size:13px}
.kv2 dt{color:var(--fg3)}
.kv2 dd{text-align:right;font-variant-numeric:tabular-nums;overflow-wrap:anywhere}  /* words wrap whole; only a long address breaks */

/* ---------------- sheet / toast ---------------- */
.sheet{position:fixed;inset:0;z-index:800;display:none;align-items:flex-end;justify-content:center;
  background:rgba(4,6,10,.66);backdrop-filter:blur(3px)}
.sheet.on{display:flex}
.sheetin{width:100%;max-width:520px;max-height:88%;overflow-y:auto;background:var(--bg2);
  border:1px solid var(--line);border-radius:20px 20px 0 0;padding:18px;
  padding-bottom:calc(18px + env(safe-area-inset-bottom));animation:up .24s var(--ease)}
@media(min-width:640px){.sheet{align-items:center}.sheetin{border-radius:18px;animation:pop .2s var(--ease)}}
@keyframes up{from{transform:translateY(100%)}to{transform:none}}
@keyframes pop{from{transform:scale(.95);opacity:0}to{transform:none;opacity:1}}
.sheeth{display:flex;align-items:center;gap:10px;margin-bottom:12px}
.sheeth h3{flex:1;font-size:16px;font-weight:620}
/* Rule 6 (docs/DESIGN_REVIEW.md): notices sit low, above the tab bar - never over the header or the title. */
.toasts{position:fixed;left:50%;bottom:calc(var(--tab) + 14px + env(safe-area-inset-bottom));transform:translateX(-50%);z-index:900;
  display:flex;flex-direction:column;gap:8px;align-items:center;pointer-events:none;width:max-content;max-width:92vw}
/* reboot takes the USB device away and drops the socket - say so, and show the
   reconnect attempts, rather than looking dead */
.boot{position:fixed;inset:0;z-index:950;display:none;flex-direction:column;align-items:center;justify-content:center;
  gap:14px;background:rgba(5,7,12,.94);backdrop-filter:blur(6px);text-align:center;
  padding:max(24px,env(safe-area-inset-top)) max(24px,env(safe-area-inset-right))
          max(24px,env(safe-area-inset-bottom)) max(24px,env(safe-area-inset-left));
  overflow-y:auto}
.boot.on{display:flex}
/* Short screens: drop the decoration so the new network's details and Reload stay
   on screen; centring that never pushes the top off screen if it still overflows */
@media(max-height:480px){
  .boot{gap:8px;justify-content:safe center;padding-top:max(10px,env(safe-area-inset-top));
        padding-bottom:max(10px,env(safe-area-inset-bottom))}
  .boot>.ic{display:none}
}
.boot .sp{width:46px;height:46px;border-radius:50%;border:3px solid rgba(255,255,255,.12);
  border-top-color:var(--acc);animation:spin .9s linear infinite}
@keyframes spin{to{transform:rotate(360deg)}}
.boot b{font-size:16px;font-weight:620}
.boot span{font-size:13px;color:var(--fg3);max-width:300px}
.boot .bar{width:min(280px,70vw);height:4px;border-radius:2px;background:rgba(255,255,255,.1);overflow:hidden}
.boot .bar i{display:block;height:100%;width:0%;background:var(--acc);transition:width .35s linear}
/* the join progress bar lives in a card, not the boot overlay */
#joinBar{width:100%;height:4px;border-radius:2px;background:rgba(255,255,255,.1);overflow:hidden;margin-top:8px}
#joinBar i{display:block;height:100%;width:0%;background:var(--acc);transition:width .5s linear}
#otaBar{width:100%;height:4px;border-radius:2px;background:rgba(255,255,255,.1);overflow:hidden;margin-top:8px}
#otaBar i{display:block;height:100%;width:0%;background:var(--acc);transition:width .4s linear}
.otasec{display:flex;gap:8px;align-items:flex-start;padding:10px 12px;border-radius:12px;margin:10px 0;
  background:rgba(255,190,60,.12);border:1px solid rgba(255,190,60,.35)}
.otasec .ic{flex:0 0 auto;width:20px;height:20px}
.otacl{max-height:40vh;overflow:auto;margin:8px 0}
.otacl h4{margin:12px 0 4px;font-size:14px}
.otacl p{margin:0 0 6px;white-space:pre-wrap;font-size:13px;color:var(--fg2)}
/* the new credentials have to stay on screen - the phone is about to leave the
   network and there is nowhere else to read them from */
#apnewInfo{background:var(--surface);border:1px solid var(--line);border-radius:12px;
  padding:13px 15px;min-width:min(300px,82vw);gap:8px 16px;text-align:left}
#apnewInfo dd{font-weight:600;color:var(--fg);word-break:break-all}
/* A notice: a soft capsule, its icon in a round seal whose ring runs down with the time it stays. No coloured edge
   (the owner, 2026-12-23: a stripe down one side "looks pure AI design"). The colour is only in the seal. */
.toast{display:flex;align-items:center;gap:13px;padding:9px 22px 9px 9px;border-radius:27px;max-width:min(92vw,430px);
  font-size:14.5px;line-height:1.42;font-weight:500;color:var(--fg);background:#151c28;border:1px solid rgba(255,255,255,.08);
  box-shadow:0 14px 38px rgba(0,0,0,.55),0 2px 6px rgba(0,0,0,.35);animation:tin .26s var(--ease);transition:opacity .2s,transform .2s}
.toast span{min-width:0;padding:3px 0;overflow-wrap:break-word}
.seal{position:relative;width:34px;height:34px;flex:0 0 34px;display:flex;align-items:center;justify-content:center;border-radius:50%;
  color:var(--ok);background:rgba(34,211,154,.13)}
.seal .ring{position:absolute;left:0;top:0;width:34px;height:34px;transform:rotate(-90deg);fill:none;stroke:currentColor;stroke-width:2;
  stroke-linecap:round;stroke-dasharray:100.5;animation:tring linear forwards}
.toast.bad .seal{color:var(--bad);background:rgba(255,90,90,.14)}
.toast.info .seal{color:var(--acc);background:rgba(0,210,255,.13)}
.toast.warn .seal{color:var(--warn);background:rgba(255,176,46,.14)}
@keyframes tring{to{stroke-dashoffset:100.5}}
@media (prefers-reduced-motion:reduce){.seal .ring{animation:none!important}}
@media (min-width:900px){.toasts{bottom:24px}}
@keyframes tin{from{opacity:0;transform:translateY(10px)}to{opacity:1;transform:none}}

/* ---------------- screen: the computer's picture (companion app) ----------------
   Docked, the picture sits above the trackpad on a phone held upright and beside
   it on anything wider than tall. The trackpad is the Trackpad tab's own #padwrap,
   moved in while this tab is open, so every gesture and setting is the real one
   rather than a copy that could drift. */
.scrwrap{display:flex;flex-direction:column;gap:var(--sp);max-width:1600px;margin:0 auto}
.scrstageslot{min-width:0;position:relative}
/* The picture in a frame, like a window: a slim title bar above (who, which
   monitor, fps), a slim toolbar below, and nothing over the picture itself -
   seen live: the name badge and the buttons hid what was under them. */
.scrframe{position:relative;display:flex;flex-direction:column;background:#05070c;
  border:1px solid var(--line);border-radius:var(--r);overflow:hidden}
.scrframe.live{border-color:rgba(0,210,255,.32)}
.scrhead{display:flex;align-items:center;gap:7px;flex:0 0 auto;height:32px;padding:0 12px;
  background:rgba(13,17,25,.97);border-bottom:1px solid var(--line);font-size:12px;color:var(--fg2);
  white-space:nowrap;overflow:hidden;text-overflow:ellipsis;font-variant-numeric:tabular-nums}
.scrhead b{color:var(--fg);font-weight:600;overflow:hidden;text-overflow:ellipsis;min-width:0}
.scrhead .dot{flex:0 0 auto}
/* --scrar: the computer's own screen shape, set from the video, so a portrait
   monitor is not a thin strip in a wide box. */
.scrstage{position:relative;width:100%;aspect-ratio:var(--scrar,16/10);max-height:calc(56vh - 72px);max-height:calc(56dvh - 72px);
  min-height:150px;flex:0 0 auto;background:#05070c;overflow:hidden;
  touch-action:none;user-select:none;-webkit-user-select:none}
.scrstage video{position:absolute;left:0;top:0;width:100%;height:100%;object-fit:contain;
  transform-origin:0 0;background:#05070c;pointer-events:none}
.scrstage.empty video{visibility:hidden}
.scrmsg{position:absolute;inset:0;display:flex;flex-direction:column;align-items:center;justify-content:center;
  gap:9px;padding:20px 22px;text-align:center;color:var(--fg2);font-size:13px;line-height:1.5}
.scrmsg b{color:var(--fg);font-size:15px;font-weight:620}
.scrmsg .ic{width:30px;height:30px;color:var(--acc)}
.scrmsg .btn{margin-top:4px}
.scrmsg:empty{display:none}
/* ---- sound (docs/AUDIO.md): mute, volume, the first tap, what the computer shares ---- */
.snd{display:flex;align-items:center;gap:3px;margin-right:auto;min-width:0}
.snd[hidden]{display:none}
.snd .sndbtn.dim{opacity:.42}
.snd .sndvol{width:88px;accent-color:var(--acc);min-width:0}
.snd .sndvol[hidden],.snd .sndmic[hidden],.snd .sndtap[hidden]{display:none}
.snd .sndmic{display:inline-flex;align-items:center;color:var(--warn);padding:0 2px}
/* "Tap for sound": a pill over the picture, centred just above the toolbar (below a
   wall tile's bar), never squeezed among the toolbar's buttons (owner, 2026-11-26:
   "horribly aligned"). */
.scrtools,.wtile .wtbar{position:relative}
.snd .sndtap{position:absolute;left:50%;bottom:calc(100% + 12px);transform:translateX(-50%);z-index:4;
  font:600 13px/1 inherit;color:var(--bg);background:var(--acc);border:none;border-radius:999px;
  padding:0 16px;min-height:36px;white-space:nowrap;cursor:pointer;box-shadow:0 6px 20px rgba(0,0,0,.45)}
.wtbar .snd .sndtap{bottom:auto;top:calc(100% + 10px)}
.scrfloat .snd .sndvol{width:60px}
.wtbar .snd{margin-right:0}
.wtbar .snd .sndvol{width:64px}
.scrtools{display:flex;justify-content:flex-end;align-items:center;gap:4px;flex:0 0 auto;min-height:40px;
  padding:3px 6px;background:rgba(13,17,25,.97);border-top:1px solid var(--line)}
.scrtools .iconbtn{width:34px;height:34px;border-radius:9px;background:none;border:1px solid transparent}
@media(hover:hover){.scrtools .iconbtn:hover{background:rgba(255,255,255,.06);border-color:var(--line)}}
.scrframe.empty .scrtools .zm{display:none}
/* Docked slot while the picture is floating: says where it went, and brings it back. */
.scrhole{display:none;flex-direction:column;align-items:center;justify-content:center;gap:10px;min-height:120px;
  padding:18px;border:1px dashed var(--line);border-radius:var(--r);color:var(--fg3);font-size:13px;text-align:center}
.scrpadslot{min-width:0}
.scrpadslot .padwrap{--padh:clamp(180px,30vh,320px)}
/* The phone-landscape rule sizes #padarea by id; in this tab the pad follows --padh. */
#scrPadSlot #padarea{height:var(--padh)}
.scrpc .tag{margin-left:6px}
.scrcode{display:flex;gap:8px;margin-top:8px;flex-wrap:wrap}
a.btn{color:inherit;text-decoration:none}
.scrcode input{flex:1 1 140px;min-width:0;min-height:44px;padding:8px 12px;border-radius:10px;
  background:rgba(0,0,0,.32);border:1px solid var(--line2);font-size:22px;letter-spacing:.35em;
  font-variant-numeric:tabular-nums;text-align:center}
.scrcode .btn{flex:0 0 auto}
.scrnote{font-size:12px;color:var(--fg3);margin-top:6px;white-space:normal}
.scrnote.bad{color:var(--bad)}
/* Wider than tall: picture left, trackpad right, both as tall as the screen allows. */
@media(orientation:landscape) and (min-width:700px){
  .scrwrap{flex-direction:row;align-items:stretch}
  .scrstageslot{flex:1 1 auto}
  .scrframe{height:calc(100vh - 128px);height:calc(100dvh - 128px);min-height:220px}
  .scrstage{aspect-ratio:auto;flex:1 1 auto;height:auto;max-height:none;min-height:0}
  .scrpadslot{flex:0 0 clamp(280px,34%,520px)}
  .scrpadslot .padwrap{--padh:calc(100vh - 130px);--padh:calc(100dvh - 130px)}
}
/* A phone on its side: height is what is scarce, so the buttons share the
   title bar's row (name left, buttons right) and the picture gets the rest. */
@media(orientation:landscape) and (max-height:500px){
  .scrframe{display:grid;grid-template-columns:minmax(0,1fr) auto;grid-template-rows:auto minmax(0,1fr);
    height:calc(100vh - 72px);height:calc(100dvh - 72px);min-height:150px}
  .scrhead{grid-column:1;grid-row:1;height:auto;min-height:32px}
  .scrtools{grid-column:2;grid-row:1;min-height:32px;padding:1px 4px;border-top:none;border-bottom:1px solid var(--line)}
  .scrtools .iconbtn{width:30px;height:30px}
  .scrtools .snd .sndtap{bottom:auto;top:calc(100% + 10px)}   /* the toolbar is above the picture here */
  .scrstage{grid-column:1/3;grid-row:2;aspect-ratio:auto;height:auto;max-height:none;min-height:0}
  .scrpadslot .padwrap{--padh:calc(100vh - 74px);--padh:calc(100dvh - 74px)}
}
/* ...and below 768px the tab bar sits at the bottom: the frame stops above it. */
@media(orientation:landscape) and (max-height:500px) and (max-width:767px){
  .scrframe{height:calc(100vh - 72px - var(--tab) - var(--sab));height:calc(100dvh - 72px - var(--tab) - var(--sab));min-height:120px}
  .scrpadslot .padwrap{--padh:calc(100vh - 74px - var(--tab) - var(--sab));--padh:calc(100dvh - 74px - var(--tab) - var(--sab))}
}
/* ---- watch only (#watch): the picture alone, for a screen that just watches ----
   Decided before the first paint, so a screen opened to watch never shows the
   dashboard and then jumps: #watch:target matches from the URL alone, before
   any script runs; the script then sets html.watch, which carries the rest. */
html.watch .app,html.watch .tabbar,html.watch .scrfloat,
html:has(#watch:target) .app,html:has(#watch:target) .tabbar{display:none!important}
.watchwrap{display:none}
html.watch .watchwrap,html:has(#watch:target) .watchwrap{display:block;position:fixed;inset:0;z-index:300;background:#000}
html.watch .watchwrap .scrframe{position:absolute;inset:0;border:none;border-radius:0;background:#000}
html.watch .watchwrap .scrhead{display:none}
html.watch .watchwrap .scrstage{position:absolute;inset:0;width:auto;height:auto;max-height:none;aspect-ratio:auto;
  border:none;border-radius:0;background:#000}
html.watch .watchwrap .scrstage video{background:#000}
/* Full screen, the video player way: the controls float and fade when idle. */
html.watch .watchwrap .scrtools{position:absolute;z-index:2;right:calc(10px + var(--sar));bottom:calc(10px + var(--sab));
  min-height:0;padding:0;gap:6px;background:none;border:none;transition:opacity .25s var(--ease)}
html.watch .watchwrap .scrtools .iconbtn{border-radius:10px;background:rgba(8,11,17,.74);
  backdrop-filter:blur(8px);-webkit-backdrop-filter:blur(8px)}
html.watch .watchwrap #scrPop{display:none}
.watchbar{position:absolute;left:0;right:0;top:0;z-index:3;display:flex;align-items:center;gap:8px;
  padding:calc(10px + var(--sat)) calc(10px + var(--sar)) 10px calc(10px + var(--sal));
  background:linear-gradient(rgba(5,7,12,.86),rgba(5,7,12,0));transition:opacity .25s var(--ease)}
.watchbar .who{display:flex;align-items:center;gap:8px;min-width:0;flex:1 1 auto;height:38px;padding:0 12px;
  border-radius:11px;background:rgba(8,11,17,.74);border:1px solid var(--line);color:var(--fg);font-size:13px;
  font-weight:600;max-width:max-content}
.watchbar .who span{min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.watchbar .who i{font-style:normal;color:var(--fg3);font-weight:500;font-variant-numeric:tabular-nums;white-space:nowrap}
.watchbar .iconbtn{background:rgba(8,11,17,.74)}
/* Leaving and full screen sit at the right edge, where every video player keeps them. */
.watchbar #watchFs,.watchbar #watchFs[style*=none]+#watchExit{margin-left:auto}
html.watch .watchwrap.idle .watchbar,html.watch .watchwrap.idle .scrtools{opacity:0;pointer-events:none}
@media(hover:hover){html.watch .watchwrap.idle{cursor:none}}

/* ---- the floating window: the picture over any tab, moved and sized by hand ---- */
.scrfloat{position:fixed;z-index:450;left:0;top:0;width:320px;display:none;flex-direction:column;
  border-radius:12px;overflow:hidden;background:#05070c;border:1px solid var(--line2);
  box-shadow:0 18px 50px rgba(0,0,0,.62)}
.scrfloat.on{display:flex}
.scrfloat .fhead{display:flex;align-items:center;gap:6px;height:36px;padding:0 3px 0 11px;flex:0 0 auto;
  background:rgba(13,17,25,.97);cursor:grab;touch-action:none}
.scrfloat .fhead.drag{cursor:grabbing}
.scrfloat .fhead b{flex:1;min-width:0;font-size:12px;font-weight:600;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.scrfloat .fhead .iconbtn{width:30px;height:30px;border-radius:8px;background:none;border:none}
.scrfloat .fbody{position:relative}
.scrfloat .scrframe{border:none;border-radius:0}
.scrfloat .scrstage{max-height:none;height:auto;aspect-ratio:16/10;min-height:0}
.scrfloat .scrtools{min-height:34px;padding:2px 4px}
.scrfloat .scrtools .iconbtn{width:30px;height:30px}
.scrfloat #scrPop,.scrfloat #scrSolo,html.watch #scrSolo{display:none}
/* Its own title bar says who and how fast: the frame's would repeat it. */
.scrfloat .scrhead{display:none}
.scrtools [hidden]{display:none}
/* All monitors at once (#wall): a grid of live tiles, each with its own strip -
   nothing over the pictures. Shown before any script runs, like #watch. */
.wallwrap{display:none}
html.wall .app,html.wall .tabbar,html.wall .scrfloat,
html:has(#wall:target) .app,html:has(#wall:target) .tabbar{display:none!important}
html.wall .wallwrap,html:has(#wall:target) .wallwrap{display:flex;flex-direction:column;position:fixed;inset:0;z-index:300;background:#000}
.wallbar{display:flex;align-items:center;gap:8px;flex:0 0 auto;background:rgba(13,17,25,.97);
  padding:calc(6px + var(--sat)) calc(8px + var(--sar)) 6px calc(12px + var(--sal))}
.wallbar b{flex:1;min-width:0;font-size:13px;font-weight:600;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.wallbar .iconbtn{width:34px;height:34px;flex:0 0 auto}
.wallgrid{flex:1;min-height:0;display:grid;gap:4px;padding:4px calc(4px + var(--sar)) calc(4px + var(--sab)) calc(4px + var(--sal));
  grid-template-columns:1fr;grid-auto-rows:1fr}
.wallgrid[data-n="2"],.wallgrid[data-n="4"]{grid-template-columns:1fr 1fr}
.wallgrid[data-n="3"]{grid-template-columns:repeat(3,1fr)}
@media(max-aspect-ratio:1/1){.wallgrid[data-n="2"],.wallgrid[data-n="3"]{grid-template-columns:1fr}}
.wtile{display:flex;flex-direction:column;min-width:0;min-height:0;background:#05070c;border-radius:6px;overflow:hidden}
.wtile .wtbar{display:flex;align-items:center;gap:4px;height:32px;flex:0 0 auto;padding:0 2px 0 9px;background:rgba(13,17,25,.97)}
.wtile .wtbar b{flex:1;min-width:0;font-size:12px;font-weight:600;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.wtile .wtbar i{font-style:normal;font-size:11px;color:var(--fg3);font-variant-numeric:tabular-nums;white-space:nowrap}
.wtile .wtbar .iconbtn{width:28px;height:28px;border-radius:7px;background:none;border:none}
.wtile .wtpic{position:relative;flex:1;min-height:0}
.wtile video{position:absolute;inset:0;width:100%;height:100%;object-fit:contain;background:#000}
.wtile .wtmsg{position:absolute;inset:0;display:grid;place-items:center;padding:14px;text-align:center;font-size:13px;color:var(--fg2)}
.wtile .wtmsg:empty{display:none}
.wtile:fullscreen .wtbar{display:none}
/* First time, no computer yet: the steps, here, without needing the internet. */
.scrsteps{list-style:none;counter-reset:st;display:flex;flex-direction:column;gap:14px;margin:4px 0 12px}
.scrsteps li{counter-increment:st;position:relative;padding-left:34px;font-size:13.5px;color:var(--fg2);line-height:1.5}
.scrsteps li::before{content:counter(st);position:absolute;left:0;top:-1px;width:24px;height:24px;border-radius:50%;
  display:grid;place-items:center;border:1px solid var(--line2);color:var(--acc);font-size:12px;font-weight:600}
.scrsteps li b{color:var(--fg)}
.scrsteps .seg{display:inline-flex;margin:8px 0 6px}
.scrsteps p{margin:4px 0 6px}
.scrcmd{display:flex;gap:8px;align-items:stretch}
.scrcmd code{flex:1;min-width:0;font:12px/1.45 ui-monospace,'SF Mono',Menlo,Consolas,monospace;color:var(--fg);
  background:rgba(255,255,255,.05);border:1px solid var(--line);border-radius:8px;padding:8px 10px;
  overflow-wrap:anywhere;user-select:all;-webkit-user-select:all}
.scrfloat .fhead .fstat{flex:0 0 auto;font-size:11px;color:var(--fg3);white-space:nowrap;font-variant-numeric:tabular-nums}
.scrfloat .fhead .fstat:empty{display:none}
.scrfloat.min .fbody,.scrfloat.min .fsize{display:none}
.scrfloat.min{width:auto!important;max-width:calc(100vw - 16px)}
/* A screen under 400px tall has no room for the pill: just the way back. */
.scrfloat.min.tiny .fhead b,.scrfloat.min.tiny .fhead .dot,.scrfloat.min.tiny .fhead .fstat,.scrfloat.min.tiny #scrFDock,.scrfloat.min.tiny #scrFClose{display:none}
.scrfloat.min.tiny .fhead{padding:0 3px;gap:0}
/* While the window floats, the page gets that much more room to scroll on the
   side the window sits, so nothing under it is out of reach. */
main::before,main::after{content:'';display:block}
main::before{height:var(--flpadtop,0px)}
main::after{height:var(--flpad,0px)}
.fsize{position:absolute;right:0;bottom:0;width:24px;height:24px;cursor:nwse-resize;touch-action:none;z-index:3;
  background:linear-gradient(135deg,transparent 52%,rgba(0,210,255,.55) 52%)}

/* ---------------- mobile ---------------- */
.tabbar{display:none}
/* Below 1100px the rail starts collapsed, but that is only a default - the
   collapsed styling itself lives on body.rail-slim so the user's own choice can
   win at any width. RAIL.init() decides which applies. */
@media(max-width:767px){
  .rail{display:none}
  main{padding:12px;--mt:12px;padding-bottom:calc(var(--tab) + 12px + var(--sab));
       padding-left:calc(12px + var(--sal));padding-right:calc(12px + var(--sar))}
  .topbar{padding:10px 12px;padding-top:calc(10px + var(--sat));
          padding-left:calc(12px + var(--sal));padding-right:calc(12px + var(--sar))}
  .topbar h1{font-size:15px}
  .topbar .tmark{display:grid;width:26px;height:26px;flex:0 0 26px;border-radius:8px}
  .topbar .tmark .ic{width:17px;height:17px}
  .grid{grid-template-columns:1fr;gap:12px}
  .card{padding:14px;border-radius:12px}
  .tabbar{
    display:flex;position:fixed;left:0;right:0;bottom:0;z-index:500;height:calc(var(--tab) + var(--sab));
    padding-bottom:var(--sab);padding-left:var(--sal);padding-right:var(--sar);
    background:rgba(8,11,17,.94);backdrop-filter:blur(18px);border-top:1px solid var(--line);
  }
  .tabbar button{flex:1 1 0;min-width:0;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:3px;color:var(--fg3);position:relative}
  .tabbar button i{font-style:normal;font-size:9px;font-weight:560;letter-spacing:.1px;
    max-width:100%;padding:0 2px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
  .tabbar button.on{color:var(--acc)}
  .tabbar button.on::before{content:'';position:absolute;top:0;left:22%;right:22%;height:2px;border-radius:0 0 3px 3px;background:var(--acc)}
  .padwrap.fs{z-index:1000}
}
@media(max-width:359px){
  :root{--sp:10px}
  .tabbar button i{font-size:8.5px}
  .tabbar button .ic{width:19px;height:19px}
  .tiles{grid-template-columns:repeat(auto-fit,minmax(74px,1fr));gap:7px}
  .tile{min-height:70px}
  .tile span{font-size:10px}
  .knobs{grid-template-columns:repeat(auto-fit,minmax(110px,1fr))}
  .pill{height:27px;padding:0 9px;font-size:11px}
  /* At this width the title has nothing left to give, so the count only earns
     its place when it is saying something: more than one dashboard. */
  .pill.conn{display:none}
  .pill.conn.multi{display:inline-flex}
}
/* ---------------- landscape on a phone ----------------
   A phone on its side is wide enough to keep the rail, but only ~400px tall, and
   the width breakpoints above would happily give it a portrait layout. Height is
   what is scarce here, so the vertical chrome shrinks and the trackpad is sized
   from the space that is actually left. */
@media(orientation:landscape) and (max-height:500px){
  .topbar{padding-top:calc(7px + var(--sat));padding-bottom:7px}
  .topbar h1{font-size:15px}
  .topbar .tmark{width:26px;height:26px;flex:0 0 26px;border-radius:8px}
  .topbar .tmark .ic{width:17px;height:17px}
  .brand{padding:2px 0 8px}
  .rail{padding-top:calc(8px + var(--sat));padding-bottom:calc(8px + var(--sab));gap:2px}
  .navbtn{padding:8px 0}
  .linkstat{padding:7px 0}
  main{padding-top:9px;--mt:9px}
  .card{padding:12px}
  /* 38vh of 400px is 152px, which is not a trackpad. Take the room from the
     viewport instead, minus the topbar and the card's own padding. */
  #padarea{height:clamp(150px,calc(100vh - 150px),300px)}
  .padwrap{--padh:clamp(150px,calc(100vh - 150px),300px)}
  .padhint{display:none}
  .kbd{margin-top:8px}
}
/* ---------------- very large displays ----------------
   A 4K panel running at 100% OS scaling reports 3840 CSS pixels, so a 15px font
   is 15 real pixels on a 32 inch screen and the whole app reads like a stamp.
   zoom on the root is the one lever that scales everything - type, icons, hit
   targets, borders - and Chrome shrinks the initial containing block to match,
   so media queries and vh units simply behave as though the screen were the
   smaller size. Nothing else in this sheet has to know about it.

   Height is in every condition on purpose: a 5120x1440 ultrawide is wide but
   short, and scaling that by width alone would leave no vertical room at all.
   Each step aims for an effective viewport of roughly 1900-2300px wide. */
@media(min-width:2400px) and (min-height:1300px){:root{zoom:1.25}}
@media(min-width:3000px) and (min-height:1600px){:root{zoom:1.5}}
@media(min-width:3800px) and (min-height:2000px){:root{zoom:2}}
@media(min-width:5000px) and (min-height:2600px){:root{zoom:2.5}}
@media(min-width:5900px) and (min-height:3200px){:root{zoom:3}}
@media(min-width:7000px) and (min-height:4000px){:root{zoom:3.5}}
@media(prefers-reduced-motion:reduce){*{animation-duration:.01ms!important;transition-duration:.01ms!important}}
</style>
<script>
/* Older browsers: iOS 12 Safari (an iPad Air, an iPhone 5s), Chrome before 2022
   (an old Android tablet, a Raspberry Pi). docs/LEGACY_DEVICES.md has the list.
   A current browser leaves on the next line and nothing else here runs for it.
   An old one gets, once at load: the stylesheet rewritten into what it can read,
   pointer events made from touches, boxes kept to their ratio, and the screen's
   real height for dvh. Written as ES5 so even an engine older than the floor
   parses it and gets that far. */
(function(){
var S=window.CSS&&CSS.supports?function(p,v){try{return v===undefined?CSS.supports(p):CSS.supports(p,v);}catch(e){return false;}}:function(){return false;};
if(!window.__hidfiForceLegacy&&S('height','1dvh')&&S('aspect-ratio','1')&&S('color','color-mix(in srgb,red,red)')&&S('selector(:has(a))')&&('PointerEvent' in window))return;
var D=document,R=D.documentElement,L=window.__hidfiLegacy={pe:'PointerEvent' in window&&!window.__hidfiForceNoPointer,ar:[],ta:[],ms:0};
var t0=Date.now();

/* Flex gap: measured, since nothing reports it. */
var fg=(function(){
  if(window.__hidfiForceNoFlexGap)return false;
  var f=D.createElement('div');f.style.cssText='display:flex;flex-direction:column;row-gap:1px;position:absolute';
  f.appendChild(D.createElement('div'));f.appendChild(D.createElement('div'));R.appendChild(f);
  var ok=f.scrollHeight===1;R.removeChild(f);return ok;})();
L.fg=fg;
var arOk=S('aspect-ratio','1')&&!window.__hidfiForceNoAspect;

/* ---- the stylesheet ---- */
function close(s,i){var d=0;for(var j=i;j<s.length;j++){var c=s[j];if(c==='(')d++;else if(c===')'){d--;if(!d)return j;}}return s.length-1;}
function split(s,ch){var out=[],d=0,b=0;for(var i=0;i<s.length;i++){var c=s[i];if(c==='('||c==='[')d++;else if(c===')'||c===']')d--;else if(c===ch&&!d){out.push(s.slice(b,i));b=i+1;}}out.push(s.slice(b));return out;}
// :is(a,b) and :where(a,b) become the plain list they stand for.
function expand(sel){
  var m=/:(is|where)\(/.exec(sel);if(!m)return[sel];
  var o=m.index+m[0].length-1,c=close(sel,o),pre=sel.slice(0,m.index),post=sel.slice(c+1),out=[];
  split(sel.slice(o+1,c),',').forEach(function(a){expand(pre+a.trim()+post).forEach(function(x){out.push(x);});});
  return out;
}
function valid(sel){if(sel.indexOf(':')<0)return true;if(window.__hidfiForceBadSel&&window.__hidfiForceBadSel.test(sel))return false;try{D.querySelector(sel.replace(/::?(before|after|placeholder|selection|-webkit-[\w-]+|-moz-[\w-]+)/g,''));return true;}catch(e){return false;}}
// clamp(a,b,c) is exactly max(a,min(b,c)), which arrived years earlier.
function unclamp(v){var i;while((i=v.indexOf('clamp('))>=0){var c=close(v,i+5),a=split(v.slice(i+6,c),',');v=v.slice(0,i)+'max('+a[0].trim()+',min('+a[1].trim()+','+a[2].trim()+'))'+v.slice(c+1);}return v;}
var cv=D.createElement('canvas').getContext('2d'),rootCS=null;
function rgba(s){
  s=s.trim().replace(/var\((--[\w-]+)\)/g,function(_,n){rootCS=rootCS||getComputedStyle(R);return rootCS.getPropertyValue(n).trim();});
  cv.fillStyle='#000';cv.fillStyle=s;var f=cv.fillStyle;
  if(f[0]==='#')return[parseInt(f.substr(1,2),16),parseInt(f.substr(3,2),16),parseInt(f.substr(5,2),16),1];
  var n=f.match(/[\d.]+/g)||[0,0,0,0];return[+n[0],+n[1],+n[2],n[3]===undefined?1:+n[3]];
}
// color-mix(in srgb, A p%, B): mixed here, the way the spec does it (premultiplied).
function unmix(v){var i;while((i=v.indexOf('color-mix('))>=0){var c=close(v,i+9),a=split(v.slice(i+10,c),',');
  var A=a[1].trim(),B=a[2].trim(),pm=/\s([\d.]+)%\s*$/.exec(A),p=pm?pm[1]/100:.5;if(pm)A=A.slice(0,pm.index);
  var x=rgba(A),y=rgba(B),al=x[3]*p+y[3]*(1-p),ch=function(k){return al?Math.round((x[k]*x[3]*p+y[k]*y[3]*(1-p))/al):0;};
  v=v.slice(0,i)+'rgba('+ch(0)+','+ch(1)+','+ch(2)+','+(+al.toFixed(3))+')'+v.slice(c+1);}return v;}
function decls(body){var out=[];split(body,';').forEach(function(d){var k=d.indexOf(':');if(k>0)out.push([d.slice(0,k).trim(),d.slice(k+1).trim()]);});return out;}
// Parse into rules, at-rule blocks and raw statements, nested.
function parse(s){
  var out=[],i=0;
  while(i<s.length){
    var o=s.indexOf('{',i),sc=s.indexOf(';',i);
    if(o<0)break;
    var head=s.slice(i,o).trim();
    if(head[0]==='@'&&sc>=0&&sc<o){out.push({raw:s.slice(i,sc+1)});i=sc+1;continue;}
    var d=1,j=o+1;for(;j<s.length&&d;j++){if(s[j]==='{')d++;else if(s[j]==='}')d--;}
    var body=s.slice(o+1,j-1);
    if(/^@(media|supports)/.test(head))out.push({at:head,kids:parse(body)});
    else if(head[0]==='@')out.push({raw:head+'{'+body+'}'});
    else out.push({sel:head,d:decls(body)});
    i=j;
  }
  return out;
}
var gapSel=[],autoL=[],autoT=[];
function fix(nodes,ctx){
  var out=[];
  nodes.forEach(function(n){
    if(n.raw){out.push(n);return;}
    if(n.kids){out.push({at:n.at,kids:fix(n.kids,ctx.concat([n.at]))});return;}
    var sels=[];split(n.sel,',').forEach(function(s){expand(s.trim()).forEach(function(x){sels.push(x);});});
    var d=[],gap=false;
    n.d.forEach(function(p){
      var k=p[0],v=p[1];
      if(/[\d.](dvh|svh|lvh)\b/.test(v))v=v.replace(/(-?[\d.]+)(dvh|svh)\b/g,'calc(var(--lgvh,1vh)*$1)').replace(/(-?[\d.]+)lvh\b/g,'$1vh');
      if(v.indexOf('clamp(')>=0)v=unclamp(v);
      if(v.indexOf('color-mix(')>=0)v=unmix(v);
      if(k==='inset'){var q=v.split(/\s+/),t=q[0],r=q[1]||t,b=q[2]||t,l=q[3]||r;d.push(['top',t],['right',r],['bottom',b],['left',l]);return;}
      if(k==='aspect-ratio'&&!arOk){d.push(['--lgar',v]);L.ar.push(sels.join(','));return;}
      if(k==='touch-action'&&v==='none')L.ta.push(sels.join(','));
      if(k==='user-select')d.push(['-webkit-user-select',v]);
      if(k==='position'&&v==='sticky')d.push(['position','-webkit-sticky']);
      if(k==='gap'||k==='row-gap'||k==='column-gap')gap=true;
      if(/^margin/.test(k)&&/auto/.test(v)){var m=k==='margin'?split(v,' ').filter(Boolean):null,sides=m?{t:m[0],l:m[3]||m[1]||m[0]}:{t:k==='margin-top'?v:'',l:k==='margin-left'||k==='margin-inline'||k==='margin-inline-start'?v:''};
        if(/auto/.test(sides.l||''))autoL.push(sels.join(','));if(/auto/.test(sides.t||''))autoT.push(sels.join(','));}
      d.push([k,v]);
    });
    // A list holding something this browser cannot read would drop the whole
    // rule; split out only the parts it cannot read.
    var ok=[],bad=[];sels.forEach(function(s){(valid(s)?ok:bad).push(s);});
    if(ok.length)out.push({sel:ok.join(','),d:d});
    bad.forEach(function(s){out.push({sel:s,d:d});});
    if(gap&&ok.length)gapSel.push(ok.join(','));
  });
  return out;
}
function emit(nodes){return nodes.map(function(n){
  if(n.raw)return n.raw;if(n.kids)return n.at+'{'+emit(n.kids)+'}';
  return n.sel+'{'+n.d.map(function(p){return p[0]+':'+p[1];}).join(';')+'}';}).join('\n');}
var st=D.getElementsByTagName('style')[0];
if(st){
  var src=st.textContent.replace(/\/\*[\s\S]*?\*\//g,''),tree=parse(src);
  st.textContent=emit(fix(tree,[]));
  L.css=st.textContent;
}

/* ---- the real visible height, for what was dvh ---- */
function vh(){R.style.setProperty('--lgvh',(window.innerHeight/100)+'px');}
vh();window.addEventListener('resize',vh);window.addEventListener('orientationchange',function(){setTimeout(vh,300);});

/* ---- flex gap, where the browser has none ----
   Real gap goes only between the items actually laid out: not before the first,
   not next to one that is hidden or taken out of the flow. CSS cannot know which
   those are, so the browser's own layout is read and the gap is added as margin
   exactly there. Only what changed is redone: a key pressed redoes that key's
   row, not the page. */
var sim=!!window.__hidfiForceNoFlexGap,gSel=gapSel.join(','),aL=autoL.join(','),aT=autoT.join(',');
function m(el,sel){try{return !!sel&&(el.matches?el.matches(sel):el.webkitMatchesSelector(sel));}catch(e){return false;}}
function px(v){return v==='normal'?0:parseFloat(v)||0;}
var SIDE={l:'marginLeft',t:'marginTop',r:'marginRight',b:'marginBottom'},gen=1,wrote=false;
// Writes only what differs: a box already laid out costs reads, no writes, so
// nothing restyles and no transition can start.
function put(el,side,v){var k=SIDE[side],o='__lg'+side;
  if(v===null){if(el[o]!==undefined){if(el.style[k]!==el[o]){el.style[k]=el[o];wrote=true;}el[o]=undefined;}return;}
  if(el[o]===undefined)el[o]=el.style[k];if(el.style[k]!==v){el.style[k]=v;wrote=true;}}
// The page's own margins, remembered: read again only when the element itself
// changes (its class or style - the observer clears this) or the screen does.
// Reading means taking this code's margins off first, which would start any
// "transition: all" and read its first frame (seen: 8px read back, 16px
// written) - so that element alone is held still while it is read.
function fresh(el){var b=el.__lgb;return b&&b.g===gen;}
function gapFix(list){
  var i,j,c,k,ks,box=[],sims=[],held=[],need=[];
  var hold=function(e){if(e.__lgtr===undefined){e.__lgtr=e.style.transition;e.style.transition='none';held.push(e);}};
  // 1. take this code's writes off whatever has to be read again
  for(i=0;i<list.length;i++){c=list[i];
    if(!fresh(c)){hold(c);if(sim&&c.__lgg){c.style.rowGap=c.style.columnGap='';c.__lgg=0;}need.push(c);}
    for(j=0;j<c.children.length;j++){k=c.children[j];if(!fresh(k)){hold(k);for(var sd in SIDE)put(k,sd,null);need.push(k);}}}
  // 2. read: one style pass for all of it
  need.forEach(function(e){var cs=getComputedStyle(e),l=px(cs.marginLeft),t=px(cs.marginTop);
    e.__lgb={g:gen,l:l,t:t,r:px(cs.marginRight),b:px(cs.marginBottom),
      // an auto margin shows as the space it took, so only one that is there can be one
      autoL:!!l&&(m(e,aL)||e.style.marginLeft==='auto'),autoT:!!t&&(m(e,aT)||e.style.marginTop==='auto'),
      rg:px(cs.rowGap),cg:px(cs.columnGap)};});
  for(i=0;i<list.length;i++){c=list[i];var cb=c.__lgb,ccs=getComputedStyle(c);
    // How it lays out is read every time (cheap); its gap is remembered only
    // where the tests switch the real one off.
    var rg=sim?cb.rg:px(ccs.rowGap),cg=sim?cb.cg:px(ccs.columnGap),col=/column/.test(ccs.flexDirection),wrap=ccs.flexWrap!=='nowrap';
    if(!/flex/.test(ccs.display)||!rg&&!cg)continue;c.__lgw=wrap&&!col;if(c.__lgw&&wrapSet.indexOf(c)<0)wrapSet.push(c);
    var items=[];
    // Text is a flex item too: "<svg> Label" has the gap between icon and label.
    for(j=0;j<c.childNodes.length;j++){k=c.childNodes[j];
      if(k.nodeType===3){if(/\S/.test(k.nodeValue))items.push({text:true});continue;}
      if(k.nodeType!==1)continue;ks=getComputedStyle(k);
      if(ks.display==='none'||ks.position==='absolute'||ks.position==='fixed')continue;
      var kb=k.__lgb;items.push({el:k,l:kb.l,t:kb.t,r:kb.r,b:kb.b,autoL:kb.autoL,autoT:kb.autoT});}
    if(items.length>1)box.push({c:c,col:col,wrap:wrap,rg:rg,cg:cg,jc:ccs.justifyContent,items:items});
    if(sim){c.__lgg=1;sims.push(c);}}
  // (The tests run this in a browser that has flex gap, so there they switch it
  // off on each box - a real old browser simply ignores it.)
  sims.forEach(function(c){if(c.style.rowGap!=='0px')c.style.rowGap=c.style.columnGap='0px';});
  // 3. write. Every item but the first has the gap before it; the page's own
  // margin, if any, is kept and the gap added to it.
  var wraps=[],want=function(it,side,base,add){put(it.el,side,add?(base+add)+'px':(base?base+'px':null));};
  box.forEach(function(b){b.items.forEach(function(it,n){
    if(it.text)return;
    var nx=b.items[n+1];
    if(b.col){want(it,'t',it.t,n&&!it.autoT?b.rg:0);want(it,'b',it.b,nx&&nx.text?b.rg:0);want(it,'l',it.l,0);want(it,'r',it.r,0);}
    else if(!b.wrap){want(it,'l',it.l,n&&!it.autoL?b.cg:0);want(it,'r',it.r,nx&&nx.text?b.cg:0);want(it,'t',it.t,0);want(it,'b',it.b,0);}});
    if(b.wrap&&!b.col){b.items=b.items.filter(function(it){return !it.text;});wraps.push(b);}});
  // A wrapping row. The item that starts a line has no gap before it, so it
  // carries the gap on its right instead and the next item drops its own: each
  // line is then exactly as wide as with real gap, so lines break where gap
  // breaks them. Where they break is worked out here, by flexbox's own rule
  // with real gap - an item joins the line if the line, a gap and the item fit -
  // not read back from the layout: an item marked as starting a line can stop
  // fitting because of that mark (seen: Haptics, 297 of 303px, sent down a
  // line). The row's width is read again after laying out, for a row that sizes
  // to its content. Lines after the first get the row gap above.
  var lay=function(b){var its=b.items;its.forEach(function(it,n){
      var ml=0,mr=0,nx=its[n+1],pv=its[n-1];
      if(n&&!it.st&&!it.autoL)ml=b.cg;
      it.carry=false;
      if(n&&it.st){
        if(nx&&!nx.st){mr=b.cg;it.carry=true;}
        // Alone on its line: no margin of its own (one that grows would come up
        // short - seen: the Combo button, 271 of 280px). What keeps it off the
        // line above is room after that line's last item, where a left-aligned
        // row leaves it unseen - and only if that line has the room; if not,
        // the item could never have fitted there. Centred or right-aligned rows
        // split the gap around the item instead.
        else if(/center/.test(b.jc)){ml=b.cg/2;mr=b.cg/2;}
        else if(/end|right/.test(b.jc))ml=b.cg;
        else if(pv.slack>=b.cg-.5)pv.mr2=b.cg;
      }
      it.ml=ml;it.mr=mr;it.mt=n&&it.line?b.rg:0;});
    its.forEach(function(it,n){if(n&&its[n-1].carry)it.ml=0;});
    its.forEach(function(it){want(it,'l',it.l,it.ml);want(it,'r',it.r,it.mr+(it.mr2||0));want(it,'t',it.t,it.autoT?0:it.mt);want(it,'b',it.b,0);it.mr2=0;});};
  // Line starts are kept on the items, so a row that has not changed is one
  // read and no writes. Its width is read again only if laying it out wrote
  // something (a row that sizes to its content can change width).
  var roomOf=function(b){var cs2=getComputedStyle(b.c);return b.c.clientWidth-px(cs2.paddingLeft)-px(cs2.paddingRight);};
  for(var pass=0;pass<3&&wraps.length;pass++){
    var room=wraps.map(roomOf),changed=false;
    var ws=wraps.map(function(b){return b.items.map(function(it){return it.el.getBoundingClientRect().width+it.l+it.r;});});
    wraps.forEach(function(b,bi){var W=room[bi]+.5,line=0,ln=0;b.items.forEach(function(it,n){var w=ws[bi][n],st=!n||line+b.cg+w>W;
      if(st&&n){b.items[n-1].slack=W-.5-line;ln++;}it.line=ln;if(st!==it.el.__lgst){it.el.__lgst=st;changed=true;}it.st=st;
      line=st?w:line+b.cg+w;});b.items[b.items.length-1].slack=0;});
    var before=wrote;wrote=false;wraps.forEach(lay);var laid=wrote;wrote=wrote||before;
    // Nothing moved and nothing written: done in one read. Otherwise read once
    // more - widths of items that grow, and of a row sized to its content,
    // follow the margins just written.
    if(!laid&&!changed)break;if(!laid&&pass)break;
  }
  if(held.length){void D.body.offsetWidth;held.forEach(function(e){e.style.transition=e.__lgtr;e.__lgtr=undefined;});}
}

/* ---- boxes kept to their ratio ---- */
var arSel=L.ar.join(','),arSet=[];
function ratio(v){v=(v||'').trim();if(!v||v==='auto')return 0;var p=v.split('/');var r=p.length>1?parseFloat(p[0])/parseFloat(p[1]):parseFloat(p[0]);return r>0?r:0;}
function arFix(){
  if(!arSel)return;
  var els=D.querySelectorAll(arSel),seen=[];
  for(var i=0;i<els.length;i++){var e=els[i],r=ratio(getComputedStyle(e).getPropertyValue('--lgar'));
    if(!r){if(e.__lgh){e.style.height='';e.__lgh=0;}continue;}
    var w=e.getBoundingClientRect().width;if(!w)continue;
    var h=Math.round(w/r*100)/100;if(e.__lgh!==h){e.style.height=h+'px';e.__lgh=h;}seen.push(e);}
  arSet.forEach(function(e){if(seen.indexOf(e)<0&&e.__lgh){e.style.height='';e.__lgh=0;}});arSet=seen;
}

/* ---- when to redo them: at most once a frame, only what changed ---- */
var useGap=!fg&&!!gSel,all=true,wide=false,dirty=[],q=0,mo=null,mark=0,wrapSet=[];
function isBox(e){if(e.__lgk===undefined)e.__lgk=m(e,gSel);return e.__lgk;}
// later(): everything. later(el): what el can affect. later(0,true): the width
// changed - only a row that wraps depends on width, so only those.
function later(el,w){if(w)wide=true;else if(el)dirty.push(el);else all=true;if(!q)q=requestAnimationFrame(run);}
function run(){
  q=0;
  // Nothing while the page is still arriving: on a slow CPU (an iPad Air, a busy
  // CI runner) a frame comes before the page has loaded, and a pass then used up
  // "everything" on half a page - the rail, the top bar and the tabs were never
  // done (seen: 5 of 6 loads at 6x slower). What was asked for is kept for the
  // pass at load, which does everything.
  if(D.readyState==='loading')return;
  var t1=Date.now();wrote=false;
  if(useGap){var list=[],seen=++mark;
    // Whether an element is one of the boxes is asked of it once and kept (its
    // class changing asks again): running the whole list of gap rules over every
    // changed part of the page was most of a tab switch on an iPad Air.
    var add=function(x){if(x&&x.nodeType===1&&x.__lgs!==seen&&isBox(x)){x.__lgs=seen;list.push(x);}};
    var walk=function(r){add(r);var a=r.getElementsByTagName('*');for(var n=0;n<a.length;n++)add(a[n]);};
    if(all)walk(D.body);
    else{var roots=dirty.filter(function(d,n){if(!d.parentNode)return false;for(var o=0;o<dirty.length;o++)if(o!==n&&dirty[o]!==d&&dirty[o].contains(d))return false;return dirty.indexOf(d)===n;});
      roots.forEach(function(r){add(r.parentElement);walk(r);});
      if(wide)wrapSet.forEach(add);}
    // Only what is on screen: a hidden tab is done when it is shown (its class
    // changes, which brings it here). Seen on an iPad Air: every box on every
    // tab, eight times at load, was a second of work.
    list=list.filter(function(c){return c.getClientRects().length>0;});
    if(list.length)gapFix(list);}
  var ar=all||wide||wrote||list&&list.length||dirty.some(function(d){return m(d,arSel)||!!(d.querySelector&&arSel&&d.querySelector(arSel));});
  all=wide=false;dirty=[];
  if(ar)arFix();
  if(mo)mo.takeRecords();     // what this just wrote is not news
  L.runs=(L.runs||0)+1;L.runMs=(L.runMs||0)+Date.now()-t1;   // what it costs, for docs/LEGACY_DEVICES.md
}
L.redo=function(){later();};
L.busy=function(){return !!q;};      // a pass is queued for the next frame (tests wait on it)
if(useGap||arSel){
  // A new size can also show or hide things (media queries): everything on screen.
  window.addEventListener('resize',function(){gen++;later();});
  window.addEventListener('orientationchange',function(){setTimeout(function(){gen++;later();},300);});
  window.addEventListener('load',function(){later(0,true);});
  // A size that animates (the rail opening) is measured again once it lands;
  // colours, fades and movement never change a box.
  D.addEventListener('transitionend',function(e){if(/width|height|flex|grid|padding|margin|left|right|top|bottom|font|zoom|^--/.test(e.propertyName))later(0,true);},true);
  // A style change that only moves or fades something (a stick's cap under the
  // finger, every frame) cannot change a box or a gap.
  var motion=/(^|;)\s*(transform|opacity|animation-duration|color|transition)\s*:[^;]*/g;
  var same=function(a,b){return (a||'').replace(motion,'').replace(/[\s;]/g,'')===(b||'').replace(motion,'').replace(/[\s;]/g,'');};
  D.addEventListener('DOMContentLoaded',function(){
    all=true;run();
    // Only what can change a layout: elements arriving or leaving, a class,
    // hidden flag, inline style or a <details> opening ("Run your own command", D-31) changing. Text changing (the pad's badge,
    // every frame of a drag) is not watched, and neither are this code's writes.
    mo=new MutationObserver(function(ms){for(var i=0;i<ms.length;i++){var x=ms[i];
      if(x.type==='attributes'){if(x.attributeName!=='style'||!same(x.oldValue,x.target.getAttribute('style'))){x.target.__lgb=null;if(x.attributeName==='class')x.target.__lgk=undefined;later(x.target);}continue;}
      var el=false,j;for(j=0;j<x.addedNodes.length;j++)if(x.addedNodes[j].nodeType===1){el=true;later(x.addedNodes[j]);}
      for(j=0;j<x.removedNodes.length;j++)if(x.removedNodes[j].nodeType===1)el=true;
      if(el)later(x.target);}});
    mo.observe(D.body,{childList:true,subtree:true,attributes:true,attributeOldValue:true,attributeFilter:['class','hidden','style','open']});
  });
}

/* ---- pointer events, from touches and the mouse ---- */
if(!L.pe){
  var EP=Element.prototype;
  if(!EP.setPointerCapture){EP.setPointerCapture=function(){};EP.releasePointerCapture=function(){};EP.hasPointerCapture=function(){return false;};}
  var taSel=L.ta.join(','),start={},own={},lastTouch=0,mDown=null;
  var near=function(el,sel){for(;el&&el.nodeType===1;el=el.parentElement)if(el.matches?el.matches(sel):el.webkitMatchesSelector(sel))return true;return false;};
  var fire=function(type,el,p,id,kind,buttons,bubbles){
    var e=D.createEvent('Event');e.initEvent(type,bubbles!==false,true);
    e.pointerId=id;e.pointerType=kind;e.isPrimary=id===1||id===2;e.button=0;e.buttons=buttons;
    e.clientX=p.clientX;e.clientY=p.clientY;e.pageX=p.pageX;e.pageY=p.pageY;e.screenX=p.screenX;e.screenY=p.screenY;
    e.width=e.height=1;e.pressure=buttons?.5:0;e.hidfiShim=true;
    el.dispatchEvent(e);return e;};
  var elOf=function(t){var el=t.target;return el&&el.nodeType===1?el:(el&&el.parentElement)||D.body;};
  D.addEventListener('touchstart',function(ev){lastTouch=Date.now();
    for(var i=0;i<ev.changedTouches.length;i++){var t=ev.changedTouches[i],el=elOf(t);start[t.identifier]=el;
      own[t.identifier]=!!taSel&&near(el,taSel);fire('pointerdown',el,t,t.identifier+2,'touch',1);}},{passive:false,capture:true});
  D.addEventListener('touchmove',function(ev){lastTouch=Date.now();var stop=false;
    for(var i=0;i<ev.changedTouches.length;i++){var t=ev.changedTouches[i],el=start[t.identifier];if(!el)continue;
      if(own[t.identifier])stop=true;fire('pointermove',el,t,t.identifier+2,'touch',1);}
    // touch-action:none, which this browser ignores: the element owns the finger.
    if(stop&&ev.cancelable)ev.preventDefault();},{passive:false,capture:true});
  var lift=function(kind){return function(ev){lastTouch=Date.now();
    for(var i=0;i<ev.changedTouches.length;i++){var t=ev.changedTouches[i],el=start[t.identifier];if(!el)continue;
      fire(kind,el,t,t.identifier+2,'touch',0);fire('pointerleave',el,t,t.identifier+2,'touch',0,false);
      delete start[t.identifier];delete own[t.identifier];}};};
  D.addEventListener('touchend',lift('pointerup'),{passive:false,capture:true});
  D.addEventListener('touchcancel',lift('pointercancel'),{passive:false,capture:true});
  // A mouse (an old desktop browser). Taps also send mouse events afterwards;
  // those are the same finger again and are ignored.
  var mouse=function(kind){return function(ev){if(Date.now()-lastTouch<1500)return;
    var el=kind==='pointerdown'?(mDown=ev.target):(mDown||ev.target),b=kind==='pointerup'?0:(ev.buttons||(mDown?1:0));
    if(kind==='pointerup')mDown=null;fire(kind,el,ev,1,'mouse',b);};};
  D.addEventListener('mousedown',mouse('pointerdown'),true);D.addEventListener('mousemove',mouse('pointermove'),true);
  D.addEventListener('mouseup',mouse('pointerup'),true);
  D.addEventListener('mouseleave',function(ev){if(Date.now()-lastTouch<1500||ev.target===D)return;fire('pointerleave',ev.target,ev,1,'mouse',0,false);},true);
}
L.ms=Date.now()-t0;
})();
</script>
</head>
<body>

<svg class="sprite" aria-hidden="true"><defs>
<!-- The mark: a pointer that is itself the transmitter. Two arcs break from its
     tip, which is the whole product in one glyph - touch here, cursor there. -->
<symbol id="i-logo" viewBox="0 0 24 24"><path style="stroke-width:2.2" d="M11.67 21.45A8.9 8.9 0 1 1 21.45 11.67"/><path style="fill:currentColor;stroke-width:1.5" d="M8.64 8.64 14.96 20.66 15.7 15.7 20.66 14.96Z"/></symbol>
<symbol id="i-cursor" viewBox="0 0 24 24"><path d="M5 3l5.5 16.5 2.6-6.9 6.9-2.6z"/></symbol>
<symbol id="i-hand" viewBox="0 0 24 24"><path d="M8.6 11.8V6.1a1.7 1.7 0 0 1 3.4 0v4.6"/><path d="M12 10.7V5.2a1.7 1.7 0 0 1 3.4 0v5.5"/><path d="M15.4 11V7.4a1.7 1.7 0 0 1 3.4 0V14a6.6 6.6 0 0 1-6.6 6.6h-.6a6.6 6.6 0 0 1-5.5-3l-2.3-3.5a1.75 1.75 0 0 1 2.9-1.9l1.9 2.6"/></symbol>
<symbol id="i-keyboard" viewBox="0 0 24 24"><rect x="2" y="5" width="20" height="14" rx="2.5"/><path d="M6 9h.01M10 9h.01M14 9h.01M18 9h.01M6 12.5h.01M10 12.5h.01M14 12.5h.01M18 12.5h.01M8 16h8"/></symbol>
<symbol id="i-knob" viewBox="0 0 24 24"><circle cx="12" cy="12" r="6.6"/><path d="M12 5.4v3.4"/><path d="M4.3 19.7 6 18M19.7 19.7 18 18M2.6 12h1.8M19.6 12h1.8"/></symbol>
<symbol id="i-gamepad" viewBox="0 0 24 24"><path d="M7 11h3M8.5 9.5v3M15 11h.01M17.5 13h.01"/><path d="M17.4 6H6.6a4.6 4.6 0 0 0-4.5 3.7l-1 5A4.2 4.2 0 0 0 5.2 19c1.2 0 1.9-.6 2.6-1.4L9.2 16h5.6l1.4 1.6c.7.8 1.4 1.4 2.6 1.4a4.2 4.2 0 0 0 4.1-4.3l-1-5A4.6 4.6 0 0 0 17.4 6Z"/></symbol>
<symbol id="i-power" viewBox="0 0 24 24"><path d="M12 3v9"/><path d="M6.4 6.4a8 8 0 1 0 11.2 0"/></symbol>
<symbol id="i-settings" viewBox="0 0 24 24"><path d="M4 6h10M18 6h2M4 12h2M10 12h10M4 18h7M15 18h5"/><circle cx="16" cy="6" r="2"/><circle cx="8" cy="12" r="2"/><circle cx="13" cy="18" r="2"/></symbol>
<symbol id="i-lock" viewBox="0 0 24 24"><rect x="4" y="10.5" width="16" height="10.5" rx="2.5"/><path d="M8 10.5V7a4 4 0 0 1 8 0v3.6"/></symbol>
<symbol id="i-unlock" viewBox="0 0 24 24"><rect x="4" y="10.5" width="16" height="10.5" rx="2.5"/><path d="M8 10.5V7a4 4 0 0 1 7.5-1.9"/></symbol>
<symbol id="i-mic" viewBox="0 0 24 24"><rect x="9" y="2.5" width="6" height="11" rx="3"/><path d="M5.5 11a6.5 6.5 0 0 0 13 0M12 17.5V21M8.5 21h7"/></symbol>
<symbol id="i-micoff" viewBox="0 0 24 24"><path d="M9 9v2.5a3 3 0 0 0 4.9 2.3M15 11.4V5.5a3 3 0 0 0-5.6-1.5"/><path d="M5.5 11a6.5 6.5 0 0 0 9.8 5.6M18.5 11v.6M12 17.5V21M8.5 21h7M3 3l18 18"/></symbol>
<symbol id="i-phone" viewBox="0 0 24 24"><path d="M20.6 16.7v2.6a1.9 1.9 0 0 1-2.1 1.9 18.6 18.6 0 0 1-8.1-2.9 18.4 18.4 0 0 1-5.7-5.7A18.6 18.6 0 0 1 1.8 4.5 1.9 1.9 0 0 1 3.7 2.4h2.6a1.9 1.9 0 0 1 1.9 1.7 12 12 0 0 0 .7 2.6 1.9 1.9 0 0 1-.5 2L7.2 10a15 15 0 0 0 5.7 5.7l1.3-1.2a1.9 1.9 0 0 1 2-.5 12 12 0 0 0 2.6.7 1.9 1.9 0 0 1 1.7 1.9Z"/></symbol>
<symbol id="i-phoneoff" viewBox="0 0 24 24"><g transform="translate(12 12) rotate(135) scale(.86) translate(-12 -12)" stroke-width="2.03"><path d="M20.6 16.7v2.6a1.9 1.9 0 0 1-2.1 1.9 18.6 18.6 0 0 1-8.1-2.9 18.4 18.4 0 0 1-5.7-5.7A18.6 18.6 0 0 1 1.8 4.5 1.9 1.9 0 0 1 3.7 2.4h2.6a1.9 1.9 0 0 1 1.9 1.7 12 12 0 0 0 .7 2.6 1.9 1.9 0 0 1-.5 2L7.2 10a15 15 0 0 0 5.7 5.7l1.3-1.2a1.9 1.9 0 0 1 2-.5 12 12 0 0 0 2.6.7 1.9 1.9 0 0 1 1.7 1.9Z"/></g></symbol>
<symbol id="i-monitor" viewBox="0 0 24 24"><rect x="2.5" y="4" width="19" height="12.5" rx="2"/><path d="M8.5 20.5h7M12 16.5v4"/></symbol>
<symbol id="i-displays" viewBox="0 0 24 24"><rect x="2.5" y="8.5" width="13" height="9" rx="1.5"/><path d="M7 21h4M9 17.5V21"/><path d="M7 8.5V5.5A1.5 1.5 0 0 1 8.5 4h11.5a1.5 1.5 0 0 1 1.5 1.5v7a1.5 1.5 0 0 1-1.5 1.5h-4.5"/></symbol>
<symbol id="i-vol" viewBox="0 0 24 24"><path d="M11 5 6.5 8.8H3.5v6.4h3L11 19z"/><path d="M15 9.5a3.5 3.5 0 0 1 0 5M17.8 6.8a7.5 7.5 0 0 1 0 10.4"/></symbol>
<symbol id="i-volx" viewBox="0 0 24 24"><path d="M11 5 6.5 8.8H3.5v6.4h3L11 19z"/><path d="m16 10 4.5 4.5M20.5 10 16 14.5"/></symbol>
<symbol id="i-play" viewBox="0 0 24 24"><path d="M7 4.8v14.4l12-7.2z"/></symbol>
<symbol id="i-prev" viewBox="0 0 24 24"><path d="M18 5.5v13L8.5 12zM5.5 5.5v13"/></symbol>
<symbol id="i-next" viewBox="0 0 24 24"><path d="M6 5.5v13L15.5 12zM18.5 5.5v13"/></symbol>
<symbol id="i-stop" viewBox="0 0 24 24"><rect x="6" y="6" width="12" height="12" rx="2"/></symbol>
<symbol id="i-pause" viewBox="0 0 24 24"><rect x="6.5" y="5" width="3.6" height="14" rx="1"/><rect x="13.9" y="5" width="3.6" height="14" rx="1"/></symbol>
<symbol id="i-sun" viewBox="0 0 24 24"><circle cx="12" cy="12" r="3.4"/><path d="M12 1.6v3.4M12 19v3.4M1.6 12h3.4M19 12h3.4M4.4 4.4l2.4 2.4M17.2 17.2l2.4 2.4M4.4 19.6l2.4-2.4M17.2 6.8l2.4-2.4"/></symbol>
<symbol id="i-sundim" viewBox="0 0 24 24"><circle cx="12" cy="12" r="3.4"/><path d="M12 3.3v1.7M12 19v1.7M3.3 12h1.7M19 12h1.7M5.85 5.85l1.2 1.2M16.95 16.95l1.2 1.2M5.85 18.15l1.2-1.2M16.95 7.05l1.2-1.2"/></symbol>
<symbol id="i-scrollnat" viewBox="0 0 24 24"><path d="M8 20.5V4.5M4.5 8 8 4.5 11.5 8"/><path d="M16 20.5V4.5M12.5 8 16 4.5 19.5 8"/></symbol>
<symbol id="i-scrollstd" viewBox="0 0 24 24"><path d="M8 20.5V4.5M4.5 8 8 4.5 11.5 8"/><path d="M16 4.5v16M12.5 17 16 20.5 19.5 17"/></symbol>
<symbol id="i-max" viewBox="0 0 24 24"><path d="M9 3.5H3.5V9M15 3.5h5.5V9M9 20.5H3.5V15M15 20.5h5.5V15"/></symbol>
<symbol id="i-min" viewBox="0 0 24 24"><path d="M3.5 9H9V3.5M20.5 9H15V3.5M3.5 15H9v5.5M20.5 15H15v5.5"/></symbol>
<symbol id="i-x" viewBox="0 0 24 24"><path d="M5.5 5.5 18.5 18.5M18.5 5.5 5.5 18.5"/></symbol>
<symbol id="i-plus" viewBox="0 0 24 24"><path d="M12 5v14M5 12h14"/></symbol>
<symbol id="i-trash" viewBox="0 0 24 24"><path d="M3.5 6.5h17M8.5 6.5V4.5A1 1 0 0 1 9.5 3.5h5a1 1 0 0 1 1 1v2M6 6.5l1 13a1.5 1.5 0 0 0 1.5 1.4h7A1.5 1.5 0 0 0 17 19.5l1-13M10 10.5v6M14 10.5v6"/></symbol>
<symbol id="i-check" viewBox="0 0 24 24"><path d="m4.5 12.5 5 5 10-11"/></symbol>
<symbol id="i-edit" viewBox="0 0 24 24"><path d="M4 20h4l10.5-10.5a2.8 2.8 0 0 0-4-4L4 16z"/><path d="M13.5 6.5 17.5 10.5"/></symbol>
<symbol id="i-info" viewBox="0 0 24 24"><circle cx="12" cy="12" r="9"/><path d="M12 11v5.5M12 7.8h.01"/></symbol>
<symbol id="i-wifi" viewBox="0 0 24 24"><path d="M2.5 9a15 15 0 0 1 19 0M5.8 12.7a10 10 0 0 1 12.4 0M9.2 16.4a5 5 0 0 1 5.6 0M12 20h.01"/></symbol>
<!-- Two devices, side by side rather than overlapping: strokes that cross each
     other turn to mush at the 14px this is actually drawn at. -->
<symbol id="i-devices" viewBox="0 0 24 24"><rect x="2.5" y="6" width="8" height="12.5" rx="1.8"/><rect x="13.5" y="3.5" width="8" height="17" rx="2"/></symbol>
<symbol id="i-shield" viewBox="0 0 24 24"><path d="M12 2.5 20 5.5v6c0 5-3.4 8.9-8 10.5-4.6-1.6-8-5.5-8-10.5v-6z"/><path d="m9 12 2 2 4-4"/></symbol>
<symbol id="i-eye" viewBox="0 0 24 24"><path d="M2.5 12S6.1 5.8 12 5.8 21.5 12 21.5 12 17.9 18.2 12 18.2 2.5 12 2.5 12Z"/><circle cx="12" cy="12" r="2.9"/></symbol>
<symbol id="i-key" viewBox="0 0 24 24"><circle cx="7.6" cy="16.4" r="4.1"/><path d="m10.5 13.5 8-8M15.6 8.4l2.4 2.4M18.5 5.5l2.4 2.4"/></symbol>
<symbol id="i-heart" viewBox="0 0 24 24"><path style="fill:currentColor;stroke:none" d="M12 20.7 4.3 13a4.7 4.7 0 0 1 6.6-6.6l1.1 1 1.1-1A4.7 4.7 0 1 1 19.7 13Z"/></symbol>
<symbol id="i-cpu" viewBox="0 0 24 24"><rect x="5.5" y="5.5" width="13" height="13" rx="2"/><rect x="9.5" y="9.5" width="5" height="5" rx="1"/><path d="M9 2.5V5M15 2.5V5M9 19v2.5M15 19v2.5M2.5 9H5M2.5 15H5M19 9h2.5M19 15h2.5"/></symbol>
<symbol id="i-layers" viewBox="0 0 24 24"><path d="m12 2.8 9 4.7-9 4.7-9-4.7z"/><path d="m3 12.5 9 4.7 9-4.7M3 17.2l9 4.7 9-4.7"/></symbol>
<symbol id="i-present" viewBox="0 0 24 24"><rect x="2.5" y="3.5" width="19" height="12" rx="2"/><path d="M12 15.5v3M8.5 21.5 12 18.5l3.5 3M7 11l3-3 2.5 2.5L17 6"/></symbol>
<symbol id="i-clock" viewBox="0 0 24 24"><circle cx="12" cy="12" r="9"/><path d="M12 7v5.3l3.2 2"/></symbol>
<symbol id="i-refresh" viewBox="0 0 24 24"><path d="M20.5 12a8.5 8.5 0 1 1-2.6-6.1"/><path d="M20.5 4.5V10H15"/></symbol>
<symbol id="i-spark" viewBox="0 0 24 24"><path d="M10.5 3.5c.7 4.1 2.9 6.3 7 7-4.1.7-6.3 2.9-7 7-.7-4.1-2.9-6.3-7-7 4.1-.7 6.3-2.9 7-7z"/><path d="M18.5 15c.3 1.7 1.1 2.5 2.8 2.8-1.7.3-2.5 1.1-2.8 2.8-.3-1.7-1.1-2.5-2.8-2.8 1.7-.3 2.5-1.1 2.8-2.8z"/></symbol>
<symbol id="i-term" viewBox="0 0 24 24"><rect x="2.5" y="4" width="19" height="16" rx="2.5"/><path d="m7 9.5 3 2.5-3 2.5M13 15h4"/></symbol>
<symbol id="i-bolt" viewBox="0 0 24 24"><path d="M13.5 2.5 4.5 13.5h6l-.5 8 9.5-11h-6.5z"/></symbol>
<symbol id="i-up" viewBox="0 0 24 24"><path d="M12 19V5M6 11l6-6 6 6"/></symbol>
<symbol id="i-down" viewBox="0 0 24 24"><path d="M12 5v14M6 13l6 6 6-6"/></symbol>
<symbol id="i-left" viewBox="0 0 24 24"><path d="M19 12H5M11 6l-6 6 6 6"/></symbol>
<symbol id="i-right" viewBox="0 0 24 24"><path d="M5 12h14M13 6l6 6-6 6"/></symbol>
<symbol id="i-enter" viewBox="0 0 24 24"><path d="M20 5v7.5a3 3 0 0 1-3 3H4.5"/><path d="m9 10.5-4.5 5 4.5 5"/></symbol>
<symbol id="i-bksp" viewBox="0 0 24 24"><path d="M21 5H9.2a2 2 0 0 0-1.5.7l-4.6 5.6a1 1 0 0 0 0 1.4l4.6 5.6a2 2 0 0 0 1.5.7H21a1.5 1.5 0 0 0 1.5-1.5v-11A1.5 1.5 0 0 0 21 5Z"/><path d="m12 10 5 4M17 10l-5 4"/></symbol>
<symbol id="i-search" viewBox="0 0 24 24"><circle cx="11" cy="11" r="6.5"/><path d="m16 16 4.5 4.5"/></symbol>
<symbol id="i-home" viewBox="0 0 24 24"><path d="m3.5 10.5 8.5-7 8.5 7"/><path d="M5.5 9.5V20h13V9.5"/><path d="M10 20v-5.5h4V20"/></symbol>
<symbol id="i-copy" viewBox="0 0 24 24"><rect x="8.5" y="8.5" width="12" height="12" rx="2"/><path d="M4.5 15.5h-.5a1.5 1.5 0 0 1-1.5-1.5V4a1.5 1.5 0 0 1 1.5-1.5h10A1.5 1.5 0 0 1 15.5 4v.5"/></symbol>
<symbol id="i-save" viewBox="0 0 24 24"><path d="M19.5 21H4.5A1.5 1.5 0 0 1 3 19.5v-15A1.5 1.5 0 0 1 4.5 3h11L21 8.5v11A1.5 1.5 0 0 1 19.5 21Z"/><path d="M7.5 3v6h8V3.5M7.5 21v-6h9v6"/></symbol>
<symbol id="i-drag" viewBox="0 0 24 24"><circle cx="9" cy="6" r="1.4"/><circle cx="15" cy="6" r="1.4"/><circle cx="9" cy="12" r="1.4"/><circle cx="15" cy="12" r="1.4"/><circle cx="9" cy="18" r="1.4"/><circle cx="15" cy="18" r="1.4"/></symbol>
<symbol id="i-click" viewBox="0 0 24 24"><path d="M9 3.5v3M4.6 5.6l2 2M3.5 10.5h3M14.5 3.5l-2 2"/><path d="M10 9.5 20.5 13l-4.4 1.6L14.5 19z"/></symbol>
<symbol id="i-scroll" viewBox="0 0 24 24"><rect x="7.5" y="2.5" width="9" height="19" rx="4.5"/><path d="M12 6.5v3"/></symbol>
<symbol id="i-media" viewBox="0 0 24 24"><path d="M9.5 17.5V5.2l11-2.2v12.3"/><circle cx="6.6" cy="17.8" r="2.9"/><circle cx="17.6" cy="15.3" r="2.9"/></symbol>
<symbol id="i-command" viewBox="0 0 24 24"><rect x="9" y="9" width="6" height="6"/><path d="M9 9H6.5a2.5 2.5 0 1 1 2.5-2.5V9zM15 9h2.5a2.5 2.5 0 1 0-2.5-2.5V9zM9 15H6.5a2.5 2.5 0 1 0 2.5 2.5V15zM15 15h2.5a2.5 2.5 0 1 1-2.5 2.5V15z"/></symbol>
<!-- A single mechanical keycap: outer body, raised top face, legend on the face.
     The text is filled rather than stroked, so it stays crisp as it shrinks. -->
<symbol id="i-keycap" viewBox="0 0 24 24"><rect x="3" y="3.5" width="18" height="17" rx="3.2"/><rect x="5.8" y="6.2" width="12.4" height="9.6" rx="2"/><text x="12" y="12.6" text-anchor="middle" font-size="5.1" font-weight="700" fill="currentColor" stroke="none" font-family="-apple-system,'Segoe UI',Roboto,sans-serif">Ctrl</text></symbol>
<symbol id="i-appswitch" viewBox="0 0 24 24"><rect x="2.8" y="2.8" width="13" height="13" rx="2.5"/><path d="M2.8 6.9h13"/><rect x="8.2" y="8.2" width="13" height="13" rx="2.5"/><path d="M8.2 12.3h13"/></symbol>
<symbol id="i-menukey" viewBox="0 0 24 24"><rect x="4" y="4" width="16" height="16" rx="2.5"/><path d="M8 9h8M8 12.5h8M8 16h5"/></symbol>
<!-- Screen sharing. A monitor showing a live picture, a window inside a window
     for floating, a lens for zoom, corners round a box for fit. -->
<symbol id="i-screen" viewBox="0 0 24 24"><rect x="2.5" y="4" width="19" height="13" rx="2"/><path d="M8.5 20.5h7M12 17v3.5"/><path d="M10.2 8.3v5.4l4.4-2.7z"/></symbol>
<symbol id="i-float" viewBox="0 0 24 24"><rect x="2.5" y="4.5" width="19" height="15" rx="2"/><rect x="11.5" y="11" width="7.5" height="6" rx="1.3"/></symbol>
<symbol id="i-dock" viewBox="0 0 24 24"><rect x="2.5" y="4.5" width="19" height="15" rx="2"/><path d="m8.5 8.5 6 6M15 9.5v5.5H9.5"/></symbol>
<symbol id="i-zoomin" viewBox="0 0 24 24"><circle cx="10.5" cy="10.5" r="6.5"/><path d="m15.5 15.5 5 5M10.5 7.8v5.4M7.8 10.5h5.4"/></symbol>
<symbol id="i-zoomout" viewBox="0 0 24 24"><circle cx="10.5" cy="10.5" r="6.5"/><path d="m15.5 15.5 5 5M7.8 10.5h5.4"/></symbol>
<symbol id="i-grid" viewBox="0 0 24 24"><rect x="3.5" y="4.5" width="7.5" height="6.5" rx="1.2"/><rect x="13" y="4.5" width="7.5" height="6.5" rx="1.2"/><rect x="3.5" y="13" width="7.5" height="6.5" rx="1.2"/><rect x="13" y="13" width="7.5" height="6.5" rx="1.2"/></symbol>
<symbol id="i-newwin" viewBox="0 0 24 24"><path d="M10.5 4.5h-5a2 2 0 0 0-2 2v12a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2v-5"/><path d="M14 3.5h6.5V10M20.5 3.5l-9 9"/></symbol>
<symbol id="i-fit" viewBox="0 0 24 24"><path d="M3.5 8.5v-5h5M20.5 8.5v-5h-5M3.5 15.5v5h5M20.5 15.5v5h-5"/><rect x="8" y="8.5" width="8" height="7" rx="1.3"/></symbol>
<symbol id="i-mini" viewBox="0 0 24 24"><rect x="6" y="3.5" width="12" height="17" rx="3.2"/><path d="M12 7.2v4.2M9.4 10.2a2.6 2.6 0 0 0 5.2 0"/><circle cx="12" cy="16.4" r="1.15" fill="currentColor" stroke="none"/></symbol>
</defs></svg>

<div class="app">
  <aside class="rail" id="rail">
    <div class="brand">
      <div class="mark"><svg class="ic"><use href="#i-logo"/></svg></div>
      <div class="txt"><b id="brandname">HID-Fi</b><span id="brandsub">connecting</span></div>
    </div>
    <div id="navlist"></div>
    <div class="linkstat"><span class="dot" id="ldot"></span><span id="ltext">offline</span></div>
    <button class="railtoggle" id="btnRail" aria-label="Collapse sidebar">
      <svg class="ic"><use href="#i-left"/></svg><span>Collapse</span>
    </button>
  </aside>

  <div class="content">
    <header class="topbar">
      <div class="tmark" aria-hidden="true"><svg class="ic"><use href="#i-logo"/></svg></div>
      <h1 id="vtitle">Trackpad</h1>
      <div class="pill" title="round trip over the socket"><span class="dot" id="tdot"></span><b id="trtt">--</b></div>
      <div class="pill conn" id="connPill" role="button" tabindex="0" aria-label="Connected dashboards" title="dashboards connected to this board"><svg class="ic"><use href="#i-devices"/></svg><b id="connN">--</b></div>
      <button class="iconbtn" id="btnVoiceTop" type="button" aria-label="Voice command - say what to do on the computer" title="Voice command" hidden><svg class="ic"><use href="#i-mic"/></svg></button>
      <button class="iconbtn minibtn" id="btnMinis" type="button" aria-label="Minis" title="Minis" hidden><svg class="ic"><use href="#i-mini"/></svg><b id="miniN" aria-hidden="true"></b></button>
      <button class="iconbtn" id="btnInfo" aria-label="Gestures"><svg class="ic"><use href="#i-info"/></svg></button>
      <button class="iconbtn" id="btnRefresh" aria-label="Refresh"><svg class="ic"><use href="#i-refresh"/></svg></button>
    </header>

    <main id="main">
    <div class="taskbanner" id="taskBanner" hidden role="status">
      <svg class="ic"><use href="#i-term"/></svg>
      <div class="tx"><b>Running on the computer:</b> <span id="taskBannerText"></span></div>
      <button class="btn sm bad" id="btnTaskBannerStop">Stop</button>
    </div>
    <div class="taskbanner ai" id="talkBar" hidden role="status">
      <svg class="ic"><use href="#i-spark"/></svg>
      <div class="tx" id="talkBarText"></div>
      <button class="btn sm" id="btnTalkGo">Show</button>
      <button class="btn sm bad" id="btnTalkBarStop">Stop</button>
    </div>
    <div class="taskbanner ai" id="aiBanner" hidden role="status">
      <svg class="ic"><use href="#i-term"/></svg>
      <div class="tx" id="aiBannerText"></div>
      <button class="btn sm bad" id="btnAiHold">Pause the AI</button>
    </div>
    <div class="netaway" id="netAway" hidden role="status">
      <div class="tx"><b>This device is on a different network from the board</b>
        <span>so <b id="netAwayName">its name</b> won't open from here. Bring the board to this device's Wi-Fi, or join the board's own Wi-Fi - the same address works there.</span></div>
      <div class="netawaybtns"><button class="btn sm" id="netBring">Bring the board here</button>
        <button class="btn sm" id="netOwn">Use the board's own Wi-Fi</button>
        <button class="iconbtn" id="netAwayX" aria-label="Dismiss"><svg class="ic ic-sm"><use href="#i-x"/></svg></button></div>
    </div>

    <!-- ============ TRACKPAD ============ -->
    <section class="view on" id="v-pad">
      <div class="grid">
        <div class="card pad0 span">
          <div class="padwrap" id="padwrap">
            <div class="padbadge" id="padbadge"></div>
            <button class="fsexit" id="btnFsExitTop"><svg class="ic ic-sm"><use href="#i-min"/></svg>Exit fullscreen</button>
            <div class="padtools">
              <button class="iconbtn" id="btnDeck" aria-label="Show keyboard"><svg class="ic"><use href="#i-keyboard"/></svg></button>
              <button class="iconbtn" id="btnGrab" aria-label="Grab mode"><svg class="ic"><use href="#i-hand"/></svg></button>
              <button class="iconbtn" id="btnFs" aria-label="Fullscreen"><svg class="ic"><use href="#i-max"/></svg></button>
            </div>
            <div id="padarea">
              <div class="padhint" id="padhint">
                <i>1 finger move</i><i>tap click</i><i>hold grab</i><i>2 scroll</i><i>3 swipe</i>
              </div>
            </div>
            <div id="padkbd">
              <div class="pkrow">
                <input id="pkText" placeholder="Type in any language" autocomplete="off" autocapitalize="off" autocorrect="off" spellcheck="false">
                <button class="btn sm" id="pkSend">Send</button>
                <button class="btn sm ok" id="pkEnter" aria-label="Send and press Enter"><svg class="ic ic-sm"><use href="#i-enter"/></svg></button>
              </div>
              <div class="kbd" id="kbd2"></div>
            </div>
            <div class="fsbar">
              <button class="btn sm" data-mb="1">Left</button>
              <button class="btn sm" data-mb="2">Right</button>
              <button class="btn sm" id="btnGrab2"><svg class="ic ic-sm"><use href="#i-hand"/></svg>Grab</button>
            </div>
          </div>
        </div>

        <div class="card">
          <div class="ch"><svg class="ic"><use href="#i-click"/></svg><h2>Buttons</h2>
            <button class="iconbtn" id="btnBtnView" aria-label="Switch button layout"><svg class="ic"><use href="#i-cursor"/></svg></button>
          </div>
          <div id="btnsRow">
            <div class="row">
              <button class="btn" data-mb="1">Left</button>
              <button class="btn" data-mb="2">Right</button>
              <button class="btn" data-mb="4">Middle</button>
            </div>
            <div class="row" style="margin-top:9px">
              <button class="btn sm" data-mb2="1">Double click</button>
              <button class="btn sm" id="btnGrab3"><svg class="ic ic-sm"><use href="#i-hand"/></svg>Grab / drag</button>
            </div>
          </div>
          <div id="btnsMouse" style="display:none">
            <div class="mouse">
              <div class="shell"></div>
              <div class="btns">
                <button class="l" data-mb="1">Left</button>
                <button class="r" data-mb="2">Right</button>
              </div>
              <span class="split"></span>
              <button class="m" id="mWheel" aria-label="Scroll wheel - drag to scroll, tap to middle click"><i></i><i></i><i></i><i></i></button>
            </div>
            <div class="row" style="margin-top:10px">
              <button class="btn sm" data-mb2="1">Double click</button>
              <button class="btn sm" id="btnGrab4"><svg class="ic ic-sm"><use href="#i-hand"/></svg>Grab / drag</button>
            </div>
          </div>
          <div class="sep"></div>
          <div class="ch"><svg class="ic"><use href="#i-layers"/></svg><h2>Gestures</h2></div>
          <div class="tiles">
            <button class="tile" data-gs="task_view"><svg class="ic"><use href="#i-layers"/></svg><span>Task view</span></button>
            <button class="tile" data-gs="desktop_left"><svg class="ic"><use href="#i-left"/></svg><span>Desktop left</span></button>
            <button class="tile" data-gs="desktop_right"><svg class="ic"><use href="#i-right"/></svg><span>Desktop right</span></button>
            <button class="tile" data-gs="switch_app"><svg class="ic"><use href="#i-appswitch"/></svg><span>Switch app</span></button>
            <button class="tile" data-gs="back"><svg class="ic"><use href="#i-left"/></svg><span>Back</span></button>
            <button class="tile" data-gs="forward"><svg class="ic"><use href="#i-right"/></svg><span>Forward</span></button>
          </div>
          <p class="hint" style="margin-top:10px">Hold <b>Switch app</b> to keep the host's switcher open, then slide to pick a window - sideways along the row, up and down between rows. Let go and it comes forward.</p>
        </div>

        <div class="card">
          <div class="ch"><svg class="ic"><use href="#i-settings"/></svg><h2>Feel</h2></div>
          <div class="slider"><label>Speed</label><input type="range" id="sSens" min="0.5" max="6" step="0.1"><span class="v" id="vSens"></span></div>
          <div class="slider"><label>Accel</label><input type="range" id="sAcc" min="0" max="3" step="0.1"><span class="v" id="vAcc"></span></div>
          <div class="slider"><label>Scroll</label><input type="range" id="sScr" min="0.3" max="4" step="0.1"><span class="v" id="vScr"></span></div>
          <div class="slider"><label>Glide</label><input type="range" id="sMom" min="0" max="0.97" step="0.01"><span class="v" id="vMom"></span></div>
          <div class="fld" style="margin-bottom:0"><label>Scroll direction</label>
            <div class="seg" id="scrollSeg" style="width:100%">
              <button data-scroll="mac" style="flex:1 1 0"><svg class="ic ic-sm"><use href="#i-scrollnat"/></svg><span>Natural</span></button>
              <button data-scroll="win" style="flex:1 1 0"><svg class="ic ic-sm"><use href="#i-scrollstd"/></svg><span>Classic</span></button>
            </div>
            <p class="hint" style="margin-top:8px">Both arrows the same way means the page follows your fingers. Arrows opposed means it moves against them, like a mouse wheel. macOS defaults to Natural; Windows laptops ship either way, so pick whichever matches the trackpad you already use.</p>
          </div>
          <div class="chips" style="margin-top:12px">
            <button class="chip" id="tTap"><svg class="ic ic-sm"><use href="#i-click"/></svg>Tap to click</button>
            <button class="chip" id="t3D"><svg class="ic ic-sm"><use href="#i-hand"/></svg>Three finger drag</button>
            <button class="chip" id="t3A"><svg class="ic ic-sm"><use href="#i-appswitch"/></svg>Three finger app switch</button>
            <button class="chip" id="tHap"><svg class="ic ic-sm"><use href="#i-bolt"/></svg>Haptics</button>
          </div>
          <p class="hint" style="margin-top:10px">Glide 0 stops the cursor dead when you lift off. Three finger drag replaces the three finger swipes with a drag, which never sends a click first. Turn off Three finger app switch and a sideways three finger swipe changes virtual desktop instead, which is what macOS does.</p>
          <p class="hint" id="hapNote" style="margin-top:8px;display:none"></p>
        </div>
      </div>
    </section>

    <!-- ============ SCREEN ============ -->
    <section class="view" id="v-screen">
      <div class="scrwrap" id="scrWrap">
        <div class="scrstageslot" id="scrStageSlot">
          <div class="scrframe empty" id="scrFrame">
          <div class="scrhead" id="scrBadge"></div>
          <div class="scrstage empty" id="scrStage">
            <video id="scrVideo" autoplay muted playsinline></video>
            <div class="scrmsg" id="scrMsg"></div>
          </div>
            <div class="scrtools" id="scrTools">
              <div class="snd" id="scrSnd" hidden>
                <button class="iconbtn sndbtn" data-snd="btn" aria-label="Sound" aria-pressed="false"><svg class="ic ic-sm"><use href="#i-volx"/></svg></button>
                <input class="sndvol" data-snd="vol" type="range" min="0" max="100" step="1" value="100" aria-label="Volume">
                <span class="sndmic" data-snd="mic" title="This computer's microphone is shared" hidden><svg class="ic ic-sm"><use href="#i-mic"/></svg></span>
                <button class="sndtap" data-snd="tap" hidden>Tap for sound</button>
              </div>
              <button class="iconbtn zm" id="scrOut" aria-label="Zoom out"><svg class="ic ic-sm"><use href="#i-zoomout"/></svg></button>
              <button class="iconbtn zm" id="scrIn" aria-label="Zoom in"><svg class="ic ic-sm"><use href="#i-zoomin"/></svg></button>
              <button class="iconbtn zm" id="scrFit" aria-label="Fit the whole screen"><svg class="ic ic-sm"><use href="#i-fit"/></svg></button>
              <button class="iconbtn" id="scrWall" aria-label="All monitors at once" hidden><svg class="ic ic-sm"><use href="#i-grid"/></svg></button>
              <button class="iconbtn" id="scrDisp" aria-label="Choose the display" hidden><svg class="ic ic-sm"><use href="#i-displays"/></svg></button>
              <button class="iconbtn" id="scrPop" aria-label="Float over other tabs"><svg class="ic ic-sm"><use href="#i-float"/></svg></button>
              <button class="iconbtn" id="scrSolo" aria-label="Open the screen on its own"><svg class="ic ic-sm"><use href="#i-newwin"/></svg></button>
            </div>
          </div>
          <div class="scrhole" id="scrHole">
            <span>The screen is in its floating window.</span>
            <button class="btn sm" id="scrHoleDock"><svg class="ic ic-sm"><use href="#i-dock"/></svg>Bring it back here</button>
          </div>
        </div>
        <div class="scrpadslot" id="scrPadSlot"></div>
      </div>
      <div class="grid" style="margin-top:var(--sp)">
        <div class="card span">
          <div class="ch"><svg class="ic"><use href="#i-screen"/></svg><h2>Computers</h2></div>
          <div class="list" id="scrList"><p class="hint">Asking the board...</p></div>
          <p class="hint" id="scrHelp" style="margin-top:10px"></p>
          <a class="btn sm" id="scrGuide" style="margin-top:12px" href="https://github.com/san-gitlogin/HID-Fi/blob/main/docs/COMPANION.md" target="_blank" rel="noopener"><svg class="ic ic-sm"><use href="#i-newwin"/></svg>Full install guide (online)</a>
        </div>
      </div>
    </section>

    <!-- ============ KEYBOARD ============ -->
    <section class="view" id="v-keys">
      <div class="grid">
        <div class="card span">
          <div class="ch"><svg class="ic"><use href="#i-keyboard"/></svg><h2>Type</h2></div>
          <div class="row">
            <input id="typeText" class="fldin" placeholder="Type in any language" style="flex:3 1 200px;min-height:44px;padding:11px 12px;border-radius:10px;background:rgba(0,0,0,.32);border:1px solid var(--line);font-size:16px">
            <button class="btn pri" style="flex:1 1 90px" id="btnType">Send</button>
            <button class="btn" style="flex:1 1 100px" id="btnTypeEnter"><svg class="ic ic-sm"><use href="#i-enter"/></svg>Enter</button>
          </div>
          <div class="row typeprog" id="insProg" hidden>
            <p class="hint" id="insProgTx" aria-live="polite"></p>
            <button class="btn sm bad" id="btnInsStop">Stop</button>
          </div>
          <div class="row typeprog" id="typeProg" hidden>
            <p class="hint" id="typeProgTx" aria-live="polite"></p>
            <button class="btn sm" id="btnTypePause" aria-pressed="false"><svg class="ic ic-sm"><use href="#i-pause"/></svg><span>Pause</span></button>
            <button class="btn sm bad" id="btnTypeStop"><svg class="ic ic-sm"><use href="#i-stop"/></svg><span>Stop</span></button>
          </div>
          <div class="kbd" id="kbd"></div>
          <div class="row" style="margin-top:11px">
            <input id="customKeys" placeholder="e.g. Ctrl+Shift+Esc" style="flex:3 1 200px;min-height:44px;padding:11px 12px;border-radius:10px;background:rgba(0,0,0,.32);border:1px solid var(--line);font-size:16px">
            <button class="btn" style="flex:1 1 90px" id="btnCombo">Press</button>
          </div>
        </div>

        <div class="card span">
          <div class="ch"><svg class="ic"><use href="#i-term"/></svg><h2>Macros</h2>
            <button class="iconbtn" id="btnMacroEdit" aria-label="Edit macros" aria-pressed="false"><svg class="ic"><use href="#i-edit"/></svg></button>
            <button class="iconbtn" id="btnMacroNew" aria-label="New macro"><svg class="ic"><use href="#i-plus"/></svg></button>
          </div>
          <div class="tiles" id="macroTiles"></div>
          <p class="hint" id="macroHint" style="margin-top:10px"></p>
        </div>

        <div class="card span">
          <div class="scg" id="typeAdv">
            <button class="scgh" id="typeAdvBtn" aria-expanded="false" aria-controls="typeAdvBody"><svg class="ic"><use href="#i-clock"/></svg><h2>Typing speed</h2><span class="cnt" id="typeAdvSum">Fastest</span><svg class="ic ic-sm chev"><use href="#i-down"/></svg></button>
            <div class="tadv" id="typeAdvBody">
              <div class="seg" id="typePaceSeg" style="width:100%">
                <button data-cps="0" style="flex:1 1 0">Fastest</button>
                <button data-cps="30" style="flex:1 1 0">Quick</button>
                <button data-cps="12" style="flex:1 1 0">Natural</button>
                <button data-cps="5" style="flex:1 1 0">Slow</button>
              </div>
              <div class="slider" style="margin-top:12px"><label>Pace</label><input type="range" id="sCps" min="1" max="60" step="1" aria-label="Characters a second"><span class="v" id="vCps"></span></div>
              <div class="chips" style="margin-top:10px">
                <button class="chip" id="tRhythm" aria-pressed="false"><svg class="ic ic-sm"><use href="#i-hand"/></svg>Natural rhythm</button>
              </div>
              <p class="hint" style="margin-top:10px">How fast the board types the text you send from this tab, in characters a second. Fastest is the board's own pace, about 50 a second. A slower pace suits screen recordings and apps that miss fast typing; Natural rhythm varies each gap a little, as a person types. While it types, Pause and Stop appear under the text box. Shortcuts, macros and saved passwords always go at full speed.</p>
            </div>
          </div>
        </div>
      </div>
    </section>

    <!-- ============ SHORTCUTS ============ -->
    <section class="view" id="v-short">
      <div class="grid">
        <div class="card span">
          <div class="ch"><svg class="ic"><use href="#i-keycap"/></svg><h2>Text shortcuts</h2>
            <button class="iconbtn" id="btnSnipEdit" aria-label="Edit text shortcuts" aria-pressed="false"><svg class="ic"><use href="#i-edit"/></svg></button>
            <button class="iconbtn" id="btnSnipNew" aria-label="New text shortcut"><svg class="ic"><use href="#i-plus"/></svg></button>
          </div>
          <div class="tiles" id="snipTiles"></div>
          <p class="hint" id="snipHint" style="margin-top:10px"></p>
        </div>

        <div class="card span">
          <div class="ch"><svg class="ic"><use href="#i-shield"/></svg><h2>Passwords</h2>
            <button class="iconbtn" id="btnVaultNew" aria-label="New password"><svg class="ic"><use href="#i-plus"/></svg></button>
          </div>
          <div class="list" id="vaultList"></div>
          <p class="hint" id="vaultHint" style="margin-top:10px"></p>
          <div class="row" style="margin-top:10px">
            <button class="btn sm" id="btnVaultPin">Vault PIN</button>
            <button class="btn sm bad" id="btnVaultWipe">Erase vault</button>
          </div>
        </div>

        <div class="card span">
          <div class="ch"><svg class="ic"><use href="#i-bolt"/></svg><h2>Open an app</h2></div>
          <div class="pwrow">
            <input id="appName" placeholder="App name" autocomplete="off" spellcheck="false" enterkeyhint="go">
            <button class="btn ok" id="btnOpenApp">Open</button>
          </div>
          <div class="chips" id="appChips" style="margin-top:12px"></div>
          <p class="hint" id="appHint" style="margin-top:10px"></p>
        </div>



        <div class="card span">
          <div class="scbar">
            <div class="seg" id="osSeg">
              <button data-os="mac"><span>macOS</span></button>
              <button data-os="win"><span>Windows</span></button>
              <button data-os="linux"><span>Linux</span></button>
            </div>
            <input class="scsearch" id="scq" placeholder="Search shortcuts" autocomplete="off" spellcheck="false">
          </div>
          <p class="hint" id="scNote"></p>
          <div id="scList" style="margin-top:14px"></div>
        </div>
      </div>
    </section>

    <!-- ============ AI (D-32) ============ -->
    <section class="view" id="v-ai">
      <div class="grid">
        <div class="card span talk" id="talkCard" hidden>
          <div class="ch"><svg class="ic"><use href="#i-spark"/></svg><h2 id="talkWho">Claude</h2>
            <span class="talkstate" id="talkState" role="status" aria-live="polite"></span>
            <button class="btn sm" id="btnTalkStop">Stop</button>
            <button class="iconbtn" id="btnTalkClose" aria-label="Close this conversation" hidden><svg class="ic"><use href="#i-x"/></svg></button></div>
          <div class="talklog" id="talkLog" role="log" aria-label="The conversation"></div>
          <button class="chip talkkeep" id="btnTalkFresh" type="button" hidden>Not that - ask Claude</button>
          <button class="chip talkkeep" id="btnTalkKeep" type="button" hidden><svg class="ic ic-sm"><use href="#i-heart"/></svg>Remember this task</button>
          <div class="taskfind talkask" id="talkAsk">
            <input id="talkMore" placeholder="Ask for more" aria-label="Ask for more" autocomplete="off" enterkeyhint="send" maxlength="2000">
            <button class="iconbtn taskmic" id="btnTalkMic" type="button" aria-label="Say it instead" hidden><svg class="ic"><use href="#i-mic"/></svg></button>
            <button class="iconbtn talksend" id="btnTalkSend" type="button" aria-label="Send"><svg class="ic"><use href="#i-up"/></svg></button>
          </div>
        </div>
        <div class="card span" id="taskCard">
          <div class="ch"><svg class="ic"><use href="#i-term"/></svg><h2>Computer tasks</h2></div>
          <p class="hint">Everyday jobs on the computer this board is plugged into. Tap one to see what it does - nothing runs until you press Run.</p>
          <div class="taskfind">
            <svg class="ic"><use href="#i-search"/></svg>
            <input id="taskAsk" type="search" placeholder="Find a task, or ask Claude" aria-label="Find a task, or ask Claude in your own words" autocomplete="off" enterkeyhint="search">
            <button class="iconbtn taskmic" id="btnVoice" type="button" aria-label="Say it instead - voice, turned into text on your computer"><svg class="ic"><use href="#i-mic"/></svg></button>
          </div>
          <p class="taskfull" id="taskFull" hidden></p>
          <div class="taskout askout" id="askOut" hidden role="region" aria-label="Claude's answer">
            <p class="hint" id="askWhy" role="status" aria-live="polite"></p>
            <pre class="tasklines" id="askCmd"></pre>
            <div class="pwrow" id="askReplyRow" hidden>
              <input id="askReply" placeholder="Your answer" aria-label="Your answer to the question" autocomplete="off" enterkeyhint="send">
              <button class="btn ok" id="btnAskReply">Send</button></div>
            <div class="taskbtns"><button class="btn ok" id="btnAskRun" hidden>Run it</button>
              <button class="btn" id="btnAskNext" hidden>Continue</button>
              <button class="btn bad" id="btnAskStop">Stop</button></div>
          </div>
          <div class="mine" id="mineBox" hidden><h3 class="lbl">Remembered</h3><div class="minesleep" id="mineAsleep" hidden><p id="mineAsleepText"></p><button class="btn sm" id="btnMineWake" type="button">Wake it</button></div><div class="tasklist" id="mineList"></div></div>
          <div class="tasktabs" id="taskTabs" role="tablist" aria-label="Kinds of task"></div>
          <div class="tasklist" id="taskChips" role="tabpanel" aria-label="Tasks"></div>
          <p class="hint tasknone" id="taskNone" hidden>No task matches that. Claude on the computer can do it for you:</p>
          <div class="taskaskrow" id="taskAskRow" hidden>
            <button class="btn ok blk taskaskbtn" id="btnTaskAsk">Ask Claude</button>
            <button class="chip" id="tAskAuto" aria-pressed="false">Let Claude run read-only steps without asking</button>
          </div>
          <div class="taskown" id="taskOwn">
            <button class="taskownbtn" id="btnTaskOwn" aria-expanded="false" aria-controls="taskOwnBox">Run your own command</button>
            <div class="pwrow" id="taskOwnBox" hidden>
              <input id="taskLine" placeholder="A command for this computer" aria-label="Your own command" autocomplete="off" spellcheck="false" autocapitalize="off" enterkeyhint="go">
              <button class="btn" id="btnTaskLine">Run</button>
            </div>
          </div>
          <div class="taskhome" id="taskHome">
            <div class="taskout" id="taskOut" hidden role="region" aria-label="The task">
              <ol class="tsteps" id="taskSteps" aria-hidden="true">
                <li data-st="open">Terminal</li><li data-st="type">Typing</li><li data-st="run">Running</li><li data-st="end">Result</li>
              </ol>
              <div class="tprog" id="taskProgRow" hidden><i id="taskProg"></i></div>
              <div class="taskhead"><b id="taskTitle"></b><span class="taskstate" id="taskState" role="status" aria-live="polite"></span><span class="tasktime" id="taskTime"></span>
                <button class="iconbtn taskclear" id="btnTaskClear" aria-label="Clear this result" hidden><svg class="ic"><use href="#i-x"/></svg></button></div>
              <pre class="tasklines" id="taskLines" tabindex="0" aria-label="What the computer printed"></pre>
              <p class="hint" id="taskWhy" role="status" aria-live="polite"></p>
              <div class="taskbtns">
                <button class="btn bad" id="btnTaskStop">Stop</button>
                <button class="btn" id="btnTaskCopy" hidden>Copy</button>
                <button class="btn" id="btnTaskAgain" hidden>Run again</button>
              </div>
            </div>
          </div>
        </div>

        <div class="card span" id="termCard">
          <div class="ch"><svg class="ic"><use href="#i-term"/></svg><h2>Terminal</h2>
            <span class="termmode" id="termMode" role="status" aria-live="polite"></span></div>
          <div class="term" id="term" role="region" aria-label="Terminal">
            <div class="termbar">
              <span class="termdot" aria-hidden="true"><i></i><i></i><i></i></span>
              <span class="termwho" id="termWho">Computer</span>
              <span class="sp"></span>
              <button class="iconbtn" id="btnTermSmaller" aria-label="Smaller text"><svg class="ic"><use href="#i-zoomout"/></svg></button>
              <button class="iconbtn" id="btnTermBigger" aria-label="Bigger text"><svg class="ic"><use href="#i-zoomin"/></svg></button>
              <button class="iconbtn" id="btnTermWrap" aria-label="Wrap long lines" aria-pressed="true"><svg class="ic"><use href="#i-enter"/></svg></button>
              <button class="iconbtn" id="btnTermCopy" aria-label="Copy everything"><svg class="ic"><use href="#i-copy"/></svg></button>
              <button class="iconbtn" id="btnTermClear" aria-label="Clear the terminal"><svg class="ic"><use href="#i-trash"/></svg></button>
              <button class="iconbtn" id="btnTermFs" aria-label="Full screen" aria-pressed="false"><svg class="ic"><use href="#i-max"/></svg></button>
            </div>
            <div class="termlog" id="termLog" tabindex="0" role="log" aria-live="polite" aria-label="Commands and what the computer printed">
              <div class="termempty" id="termEmpty">
                <p><b>Run a command on the computer this board is plugged into.</b></p>
                <p>Type it below or pick a task above - its output shows here. One at a time; not for programs that wait for typing (top, vim).</p>
              </div>
            </div>
            <button class="termjump" id="btnTermJump" hidden>Jump to latest<svg class="ic ic-sm"><use href="#i-down"/></svg></button>
            <form class="termin" id="termIn" autocomplete="off">
              <span class="tps" aria-hidden="true">$</span>
              <input id="termLine" placeholder="Type a command" aria-label="Command to run on the computer" autocomplete="off" autocorrect="off" spellcheck="false" autocapitalize="off" enterkeyhint="go">
              <button class="btn bad sm" type="button" id="btnTermStop" hidden>Stop</button>
              <button class="btn ok sm" type="submit" id="btnTermRun">Run</button>
            </form>
          </div>
          <p class="hint" id="termHint" role="status" aria-live="polite"></p>
        </div>
      </div>
    </section>

    <!-- ============ MEDIA ============ -->
    <section class="view" id="v-media">
      <div class="grid">
        <div class="card span">
          <div class="ch"><svg class="ic"><use href="#i-knob"/></svg><h2>Knobs</h2>
            <button class="iconbtn" id="btnKnobNew" aria-label="New knob"><svg class="ic"><use href="#i-plus"/></svg></button>
          </div>
          <div class="knobs" id="knobs"></div>
          <p class="hint" style="margin-top:11px">Turn a knob with your finger. Each detent is one step, with a haptic tick. The board cannot read the PC's current volume, so the dial shows your turn, not an absolute level.</p>
        </div>

        <div class="card">
          <div class="ch"><svg class="ic"><use href="#i-play"/></svg><h2>Playback</h2></div>
          <div class="tiles">
            <button class="tile" data-md="prev"><svg class="ic"><use href="#i-prev"/></svg><span>Previous</span></button>
            <button class="tile" data-md="play_pause"><svg class="ic"><use href="#i-play"/></svg><span>Play / pause</span></button>
            <button class="tile" data-md="next"><svg class="ic"><use href="#i-next"/></svg><span>Next</span></button>
            <button class="tile" data-md="stop"><svg class="ic"><use href="#i-stop"/></svg><span>Stop</span></button>
            <button class="tile" data-md="mute"><svg class="ic"><use href="#i-volx"/></svg><span>Mute</span></button>
            <button class="tile" data-md="brightness_down"><svg class="ic"><use href="#i-sundim"/></svg><span>Dimmer</span></button>
            <button class="tile" data-md="brightness_up"><svg class="ic"><use href="#i-sun"/></svg><span>Brighter</span></button>
            <button class="tile" data-md="search"><svg class="ic"><use href="#i-search"/></svg><span>Search</span></button>
          </div>
        </div>

        <div class="card">
          <div class="ch"><svg class="ic"><use href="#i-bolt"/></svg><h2>Quick actions</h2>
            <button class="iconbtn" id="btnQuickEdit" aria-label="Edit quick actions" aria-pressed="false"><svg class="ic"><use href="#i-edit"/></svg></button>
            <button class="iconbtn" id="btnQuickNew" aria-label="New action"><svg class="ic"><use href="#i-plus"/></svg></button>
          </div>
          <div class="tiles" id="quickTiles"></div>
          <p class="hint" style="margin-top:10px">Mic mute, call answer and hang up are not standard USB keys - they differ per laptop and per app. Each button here is editable, so set it to whatever your machine actually uses.</p>
        </div>
      </div>
    </section>

    <!-- ============ GAMEPAD ============ -->
    <section class="view" id="v-game">
      <div class="grid">
        <div class="card span" id="gpCard">
          <div class="ch"><svg class="ic"><use href="#i-gamepad"/></svg><h2>Controller <span class="beta">Beta</span></h2>
            <button class="iconbtn" id="btnGpToggle" aria-label="Toggle gamepad"><svg class="ic"><use href="#i-power"/></svg></button>
          </div>
          <div id="gpWrap">
            <div class="padlayout">
              <div>
                <div class="stick" id="stickL">
                  <div class="base"></div><div class="ring"></div>
                  <div class="cross"><i></i><i></i></div>
                  <div class="cap"></div><div class="lbl">L STICK</div>
                </div>
              </div>
              <div class="dpad">
                <button class="u" data-hat="1"><svg class="ic ic-sm"><use href="#i-up"/></svg></button>
                <button class="l" data-hat="7"><svg class="ic ic-sm"><use href="#i-left"/></svg></button>
                <div class="c"></div>
                <button class="r" data-hat="3"><svg class="ic ic-sm"><use href="#i-right"/></svg></button>
                <button class="d" data-hat="5"><svg class="ic ic-sm"><use href="#i-down"/></svg></button>
              </div>
              <div>
                <div class="stick" id="stickR">
                  <div class="base"></div><div class="ring"></div>
                  <div class="cross"><i></i><i></i></div>
                  <div class="cap"></div><div class="lbl">R STICK</div>
                </div>
              </div>
            </div>
            <div class="sep"></div>
            <div class="padlayout">
              <div class="row">
                <button class="btn sm" data-gb="6">LB</button>
                <button class="btn sm" data-gb="8">LT</button>
              </div>
              <div class="faces">
                <button class="n" data-gb="4">Y</button>
                <button class="w" data-gb="3">X</button>
                <button class="e" data-gb="1">B</button>
                <button class="s" data-gb="0">A</button>
              </div>
              <div class="row">
                <button class="btn sm" data-gb="7">RB</button>
                <button class="btn sm" data-gb="9">RT</button>
              </div>
            </div>
            <div class="row" style="margin-top:14px;max-width:340px;margin-inline:auto">
              <button class="btn sm" data-gb="10">Back</button>
              <button class="btn sm" data-gb="11">Start</button>
            </div>
          </div>
        </div>
      </div>
    </section>

    <!-- ============ POWER / SESSION ============ -->
    <section class="view" id="v-power">
      <div class="grid">
        <div class="card">
          <div class="ch"><svg class="ic"><use href="#i-unlock"/></svg><h2>Session</h2></div>
          <div class="fld"><label>PC password</label><input type="password" id="unlockPw" autocomplete="off" placeholder="Typed as keystrokes"></div>
          <div class="chips"><button class="chip" id="tCad">Use Ctrl+Alt+Del</button></div>
          <button class="btn pri blk" id="btnUnlock" style="margin-top:12px"><svg class="ic ic-sm"><use href="#i-unlock"/></svg>Unlock PC</button>
          <div class="row" style="margin-top:9px">
            <button class="btn sm" id="btnLock"><svg class="ic ic-sm"><use href="#i-lock"/></svg>Lock</button>
            <button class="btn sm" id="btnLockUnlock">Lock then unlock</button>
          </div>
          <div class="sep"></div>
          <div class="ch"><svg class="ic"><use href="#i-shield"/></svg><h2>Saved PCs</h2>
            <button class="iconbtn" id="btnPcNew" aria-label="Save this PC"><svg class="ic"><use href="#i-plus"/></svg></button>
          </div>
          <div class="list" id="pcList"></div>
          <p class="hint" id="pcHint" style="margin-top:10px"></p>
          <div class="sep"></div>
          <div class="row">
            <button class="btn sm" data-sys="sleep">Sleep PC</button>
            <button class="btn sm" data-sys="wake">Wake PC</button>
          </div>
          <div class="row" id="wolRow" style="margin-top:8px" hidden></div>
          <p class="hint" id="wolHint" style="margin-top:8px" hidden></p>
        </div>

        <div class="card">
          <div class="ch"><svg class="ic"><use href="#i-present"/></svg><h2>Presenter</h2></div>
          <div class="row">
            <button class="btn" data-pr="prev"><svg class="ic ic-sm"><use href="#i-left"/></svg>Prev</button>
            <button class="btn" data-pr="next">Next<svg class="ic ic-sm"><use href="#i-right"/></svg></button>
          </div>
          <div class="row" style="margin-top:9px">
            <button class="btn sm ok" data-pr="start">Start</button>
            <button class="btn sm" data-pr="black">Black</button>
            <button class="btn sm" data-pr="white">White</button>
            <button class="btn sm" data-pr="end">End</button>
          </div>
          <div class="sep"></div>
          <div class="item">
            <svg class="ic"><use href="#i-clock"/></svg>
            <div class="tx"><b id="presTime">00:00</b><span>Talk timer</span></div>
            <button class="iconbtn" id="btnPresPlay"><svg class="ic"><use href="#i-play"/></svg></button>
            <button class="iconbtn" id="btnPresReset"><svg class="ic"><use href="#i-refresh"/></svg></button>
          </div>
        </div>

        <div class="card">
          <div class="ch"><svg class="ic"><use href="#i-cursor"/></svg><h2>Stay awake</h2></div>
          <div class="item"><svg class="ic"><use href="#i-bolt"/></svg>
            <div class="tx"><b id="wigState">Idle</b><span>Net-zero cursor jiggle</span></div>
          </div>
          <div class="row" style="margin-top:10px">
            <button class="btn sm ok" id="btnWigStart">Start</button>
            <button class="btn sm" id="btnWigStop">Stop</button>
          </div>
          <div class="slider"><label>Every</label><input type="range" id="wigInt" min="1" max="60" step="1"><span class="v" id="wigIntV"></span></div>
        </div>
      </div>
    </section>

    <!-- ============ SETTINGS ============ -->
    <section class="view" id="v-minis">
      <div class="grid">
        <div class="card span" id="miniCard">
          <div class="ch"><svg class="ic"><use href="#i-mini"/></svg><h2>Your Minis</h2></div>
          <div class="minisum" id="miniSum"></div>
          <div class="item warnbox" id="miniBlind" style="margin-top:12px" hidden><span class="dot bad"></span>
            <div class="tx"><b>This board hears none of them</b><span style="white-space:normal">All went silent at once, so it is most likely this board's radio or place, not your Minis. Restart the board, or move it a little.</span></div>
          </div>
          <p class="hint" id="miniProg" role="status" style="margin-top:10px" hidden></p>
          <p class="hint" id="miniUnsaved" style="margin-top:10px" hidden>Your last change works already. The board writes it down once nobody has used it for three seconds, so leave it plugged in until this line is gone.</p>
        </div>
      </div>
      <div id="miniRooms"></div>
    </section>

    <section class="view" id="v-setup">
      <div class="grid">
        <div class="card">
          <div class="ch"><svg class="ic"><use href="#i-devices"/></svg><h2>This board</h2></div>
          <label class="lbl" for="boardName">Its name</label>
          <div class="pwrow"><input id="boardName" maxlength="64" placeholder="e.g. Studio, Office PC" autocomplete="off" spellcheck="false" enterkeyhint="done">
            <button class="btn ok" id="btnBoardName">Save</button></div>
          <p class="hint" id="boardNameHint">Shown on every phone and computer. Its WiFi stays <b id="boardNameWifi">-</b>.</p>
        </div>
        <div class="card">
          <div class="ch"><svg class="ic"><use href="#i-cpu"/></svg><h2>Computer</h2></div>
          <div class="item"><svg class="ic"><use href="#i-cpu"/></svg>
            <div class="tx"><b id="osName">Detecting&hellip;</b><span id="osSub">Working out whether this is a Mac or a PC</span></div>
          </div>
          <div class="row" id="osSel" style="margin-top:12px">
            <button class="btn sm" data-os-set="auto">Auto</button>
            <button class="btn sm" data-os-set="mac">macOS</button>
            <button class="btn sm" data-os-set="win">Windows</button>
            <button class="btn sm" data-os-set="linux">Linux</button>
          </div>
          <details class="tech" id="osTech"><summary id="osTechSum">Technical details</summary><p class="hint" id="osDiag" style="margin-top:8px;font-variant-numeric:tabular-nums"></p></details>
          <p class="hint" style="margin-top:10px">The board works out whether it is plugged into a Mac or a PC from the way the computer reads its USB descriptors &mdash; it never types anything to find out &mdash; and picks the matching lock shortcut, gestures, app switcher and keyboard. Auto lets it decide and re-checks whenever you move the board to another computer; the others pin it, which you need if it called a Linux box Windows, because it cannot tell those two apart on its own.</p>

          <div class="sep"></div>
          <div class="ch"><svg class="ic"><use href="#i-keyboard"/></svg><h2>Keyboard layout</h2></div>
          <div class="item"><svg class="ic"><use href="#i-keyboard"/></svg>
            <div class="tx"><b id="kbName">US</b><span id="kbSub" style="white-space:normal"></span></div>
          </div>
          <p class="hint" id="kbHint" style="margin-top:8px"></p>
          <div class="row" style="margin-top:12px">
            <button class="btn sm" id="btnKbPick">Change</button>
            <button class="btn sm" id="btnKbTest">Test</button>
          </div>
          <div class="chips" style="margin-top:10px"><button class="chip" id="tKbPlaces" aria-pressed="false">On-screen keys by place, for games</button></div>

          <div class="sep"></div>
          <div class="ch"><svg class="ic"><use href="#i-keyboard"/></svg><h2>Mac setup</h2></div>
          <p class="hint">First time on a Mac there are two one-off steps. macOS asks to allow the accessory &mdash; choose Allow while the Mac is <b>unlocked</b>, or it cannot connect. Then the Keyboard Setup Assistant asks the board to identify its keyboard. Tap these two, in order, when it asks, instead of hunting for keys on your own keyboard:</p>
          <div class="row" style="margin-top:12px">
            <button class="btn sm" id="btnIdZ">1&nbsp;&middot;&nbsp;Key by left Shift</button>
            <button class="btn sm" id="btnIdSlash">2&nbsp;&middot;&nbsp;Key by right Shift</button>
          </div>
          <p class="hint" style="margin-top:10px">The assistant asks for two places on the keyboard, so the answer is always these same two keys, whatever language the Mac is set to.</p>

          <div class="sep"></div>
          <div class="ch"><svg class="ic"><use href="#i-keyboard"/></svg><h2>Emoji and symbols</h2></div>
          <p class="hint">A keyboard sends keys, not characters, so emoji, accents and curly quotes need the computer's own Unicode entry switched on once. Until then they are turned into plain quotes and dashes, or skipped.</p>
          <p class="hint" style="margin-top:8px"><b>macOS:</b> System Settings &rarr; Keyboard &rarr; Input Sources &rarr; Edit &rarr; + &rarr; Others &rarr; <b>Unicode Hex Input</b>, and make it the input source you use. It types normal text exactly like ABC. <b>Linux:</b> works out of the box in GTK apps with IBus (GNOME). Then turn it on here:</p>
          <div class="chips" style="margin-top:10px">
            <button class="chip" data-uni="mac">macOS is set up</button>
            <button class="chip" data-uni-test="mac">Test on macOS</button>
          </div>
          <div class="chips" style="margin-top:8px">
            <button class="chip" data-uni="linux">Linux is set up</button>
            <button class="chip" data-uni-test="linux">Test on Linux</button>
          </div>
          <p class="hint" style="margin-top:8px">Not sure? Click into a text box on the computer, then tap Test. It types &eacute; and a smiley the Unicode way and asks what you saw &mdash; only a yes turns it on. If the computer is not set up yet you will see a few stray symbols instead; delete them.</p>
          <p class="hint" style="margin-top:8px">Windows has no built-in way to type an emoji from a keyboard, so on a PC they are still skipped.</p>
        </div>

        <div class="card">
          <div class="ch"><svg class="ic"><use href="#i-wifi"/></svg><h2>Network</h2></div>
          <dl class="kv2" id="netInfo"></dl>
          <div class="item" id="joinBox" style="display:none;margin-top:12px">
            <span class="dot" id="joinDot"></span>
            <div class="tx"><b id="joinTitle">Joining</b><span id="joinMsg" style="white-space:normal"></span></div>
          </div>
          <div class="bar" id="joinBar" style="display:none"><i></i></div>
          <p class="hint" style="margin:12px 0 6px"><b>Saved networks</b> &mdash; up to five. The board joins the one you use it over (your paired computer's first), so it stays where your devices can reach it; the strongest only when it has nothing else to go on. <b>Prefer</b> another to move it there.</p>
          <div class="list" id="savedNets"></div>
          <button class="btn sm blk" id="btnScan" style="margin-top:12px">Scan networks</button>
          <div class="list" id="wifiList" style="margin-top:10px"></div>
          <div class="chips" style="margin-top:12px"><button class="chip" id="tStatic">Use a fixed IP</button></div>
          <div id="staticFields" style="display:none">
            <div class="fld"><label>IP address</label><input id="stIp" inputmode="decimal" autocomplete="off" placeholder="192.168.1.50"></div>
            <div class="fld"><label>Gateway (your router)</label><input id="stGw" inputmode="decimal" autocomplete="off" placeholder="192.168.1.1"></div>
            <div class="fld"><label>Subnet mask</label><input id="stMask" inputmode="decimal" autocomplete="off" placeholder="255.255.255.0"></div>
            <div class="fld"><label>DNS (optional)</label><input id="stDns" inputmode="decimal" autocomplete="off" placeholder="same as gateway"></div>
            <p class="hint">Pick an address outside your router's DHCP range, or it may hand the same one to something else later. If the address cannot be reached the board falls back to DHCP by itself and tells you here.</p>
          </div>
          <div class="sep"></div>
          <div class="ch"><svg class="ic"><use href="#i-shield"/></svg><h2>Access point</h2></div>
          <div class="fld"><label>Network name <span id="apBytes" style="float:right;font-weight:500;letter-spacing:0;text-transform:none"></span></label><input id="apSsid" autocomplete="off" data-nofill maxlength="32" placeholder="ESP32-HID-XXXXXX"></div>
          <div class="fld"><label>Password</label><input type="password" id="apPass" autocomplete="off" data-nofill placeholder="Blank keeps the current one"></div>
          <div class="chips" style="margin-bottom:12px"><button class="chip" id="tApOpen">No password (open network)</button>
            <button class="chip" id="tShare">Share the home internet</button></div>
          <p class="hint" id="shareHint" style="margin:-4px 0 12px"></p>
          <div class="item" id="apAdvice" style="display:none;margin-bottom:12px"><svg class="ic"><use href="#i-shield"/></svg>
            <div class="tx"><b id="apAdviceTitle"></b><span id="apAdviceText" style="white-space:normal"></span></div>
          </div>
          <button class="btn ok blk" id="btnAp">Change access point</button>
          <p class="hint" style="margin-top:10px">This password is also the proof of ownership asked for when the first access PIN is set over your home network, so keep it to yourself. Forgot it? Recover it over USB with the board in hand - its COM cable, or on a board without one, recovery mode (BOOT held 8 seconds) - using the recovery tool or the HID-Fi Companion. Holding the board is what makes you its owner. Leaving the password blank keeps the one already set, so you can rename the network without retyping it. Removing the password is a separate, deliberate choice &mdash; that is what the toggle is for. Emoji and accents work in the name, because a network name is raw bytes; the limit is 32 <b>bytes</b> though, and one emoji uses four. The access point restarts the moment you apply, so this phone will drop and you will have to reconnect.</p>
        </div>

        <div class="card">
          <div class="ch"><svg class="ic"><use href="#i-shield"/></svg><h2>Access PIN</h2>
            <button class="iconbtn" id="btnSecInfo" aria-label="How the PIN and passwords work"><svg class="ic"><use href="#i-info"/></svg></button>
          </div>
          <div class="item warnbox" id="lanWarn" style="display:none">
            <span class="dot bad"></span>
            <div class="tx"><b>Reachable from your whole network</b><span style="white-space:normal">This board is joined to a home network, so every device on it can reach this page, not just people in radio range. Wireless control is blocked until you set a PIN.</span></div>
          </div>
          <div class="item"><svg class="ic"><use href="#i-lock"/></svg>
            <div class="tx"><b id="authState">Off</b><span>Gates WiFi only, never USB serial</span></div>
          </div>
          <div class="fld" style="margin-bottom:0"><label>New 4 digit PIN</label>
            <div class="pinrow" id="pinSet">
              <input class="pinbox" type="password" inputmode="numeric" pattern="[0-9]*" maxlength="1" autocomplete="off" aria-label="PIN digit 1">
              <input class="pinbox" type="password" inputmode="numeric" pattern="[0-9]*" maxlength="1" autocomplete="off" aria-label="PIN digit 2">
              <input class="pinbox" type="password" inputmode="numeric" pattern="[0-9]*" maxlength="1" autocomplete="off" aria-label="PIN digit 3">
              <input class="pinbox" type="password" inputmode="numeric" pattern="[0-9]*" maxlength="1" autocomplete="off" aria-label="PIN digit 4">
            </div>
          </div>
          <div class="fld" id="pinProof" style="display:none;margin:12px 0 0"><label>This board's WiFi password</label>
            <div class="pwrow"><input type="password" id="pinProofPw" autocomplete="off" data-nofill aria-describedby="pinProofWhy">
              <button type="button" class="btn sm" id="pinProofEye">Show</button></div>
            <p class="hint" id="pinProofWhy" style="margin-top:6px">Needed once, to set the first PIN. It proves the board is yours: it is the password your phone uses to join the board's own WiFi, which someone else on your home network does not have.</p>
          </div>
          <div class="row" style="margin-top:12px">
            <button class="btn sm bad" id="btnPinOff">Turn off</button>
            <button class="btn sm" id="btnPinForgot">Forgot the PIN?</button>
            <button class="btn ok" id="btnPin">Set PIN</button>
          </div>
          <p class="hint" style="margin-top:10px">The access PIN lets a phone use this board. Without one, anyone who joins the board's own WiFi can type on this PC. Wrong PINs lock out only the phone that typed them, for longer each time, up to five minutes a try. The board's own WiFi and the USB cable are never locked out, so you can always get back in. The vault can have its own, separate vault PIN on the Keys tab.</p>
        </div>

        <div class="card">
          <div class="ch"><svg class="ic"><use href="#i-gamepad"/></svg><h2>Gamepad <em class="beta">beta</em></h2></div>
          <p class="hint">A game controller for the computer. It stays out of the tab bar on a phone until you switch it on.</p>
          <button class="btn blk" id="btnOpenGame" style="margin-top:10px">Open the gamepad</button>
        </div>
        <div class="card">
          <div class="ch"><svg class="ic"><use href="#i-cursor"/></svg><h2>Pointer mode</h2></div>
          <div class="item"><svg class="ic"><use href="#i-cursor"/></svg>
            <div class="tx"><b id="ptrMode">Relative</b><span>Both pointers are always there: switching is instant</span></div>
          </div>
          <div class="row" style="margin-top:10px">
            <button class="btn sm" data-ptr="relative">Relative</button>
            <button class="btn sm" data-ptr="absolute">Absolute</button>
          </div>

          <div class="sep"></div>
          <div class="ch"><svg class="ic"><use href="#i-term"/></svg><h2>AI agent link</h2></div>
          <div class="chips" style="margin-bottom:8px"><button class="chip" id="tAgentLink">Let a paired computer drive the board over USB</button></div>
          <p class="hint">For an AI assistant on this computer: the HID-Fi Companion you paired can type and point through the board's own USB cable, every command signed so nothing else can. Off until you switch it on; switching restarts the board, and a Mac may then ask "Allow accessory to connect?" - choose Allow, or the keyboard waits for it. Needs an access PIN to switch on from here.</p>
        </div>

        <div class="card">
          <div class="ch"><svg class="ic"><use href="#i-bolt"/></svg><h2>Power</h2></div>
          <div class="item"><svg class="ic"><use href="#i-bolt"/></svg>
            <div class="tx"><b id="pwrState">Balanced</b><span id="pwrSub">Radio awake</span></div>
          </div>
          <div class="row" style="margin-top:10px">
            <button class="btn sm" data-pwr="performance">Performance</button>
            <button class="btn sm" data-pwr="balanced">Balanced</button>
            <button class="btn sm" data-pwr="saver">Saver</button>
          </div>
          <div class="chips" style="margin-top:12px"><button class="chip" id="tApOff">Turn the access point off when unused</button></div>
          <p class="hint" style="margin-top:10px">Almost all of this board's power goes to the radio. Keeping it awake is what makes the pointer feel instant, and letting it sleep is what saves power, so the two cannot both be had at once. Balanced keeps it awake while you are using it and lets it sleep once nobody is connected, which costs you nothing you can feel. Saver keeps it asleep always, and you will see the pointer stutter.</p>
          <p class="hint">The access point keeps broadcasting even with nobody on it, so switching it off once the board is on your home network is the only setting here that saves a lot. It also removes a way in. Hold the BOOT button for two seconds to bring it straight back.</p>
        </div>

        <div class="card span">
          <div class="ch"><svg class="ic"><use href="#i-cpu"/></svg><h2>Device</h2></div>
          <dl class="kv2" id="devInfo"></dl>
          <div class="sep"></div>
          <div class="ch"><svg class="ic"><use href="#i-wifi"/></svg><h2>Connected clients</h2>
            <button class="iconbtn" id="btnClients" aria-label="Refresh clients"><svg class="ic"><use href="#i-refresh"/></svg></button>
          </div>
          <div class="list" id="clientList"></div>
          <div class="sep"></div>
          <div class="ch"><svg class="ic"><use href="#i-save"/></svg><h2>Stored on the board</h2>
            <button class="iconbtn" id="btnStorage" aria-label="Refresh storage"><svg class="ic"><use href="#i-refresh"/></svg></button>
          </div>
          <dl class="kv2" id="storeInfo"></dl>
          <p class="hint" style="margin-top:10px">Everything here survives a reboot and a firmware upgrade &mdash; only an erase clears it. No password or PIN is ever read back, by any command; they show as set or not set.</p>
          <div class="row" style="margin-top:12px">
            <button class="btn sm" id="btnTestHid">Test HID</button>
            <button class="btn sm bad" id="btnWifiReset">Reset WiFi</button>
          </div>
          <div class="log" id="log"></div>
        </div>

        <div class="card span" id="otaCard">
          <div class="ch"><svg class="ic"><use href="#i-refresh"/></svg><h2>Updates</h2></div>
          <div class="item"><svg class="ic"><use href="#i-cpu"/></svg>
            <div class="tx"><b id="otaState">&mdash;</b><span id="otaSub"></span></div>
          </div>
          <div class="bar" id="otaBar" style="display:none"><i></i></div>
          <div class="row" style="margin-top:10px">
            <button class="btn sm" id="btnOtaCheck">Check now</button>
            <button class="btn sm ok" id="btnOtaShow" style="display:none">See the update</button>
            <button class="btn sm ok" id="btnOtaApply" style="display:none">Restart now</button>
            <button class="btn sm" id="btnOtaCancel" style="display:none">Cancel</button>
          </div>
          <div class="chips" style="margin-top:12px">
            <button class="chip" id="tOtaAuto">Look for updates by itself</button>
            <button class="chip" id="tOtaAutoSec">Install security updates by itself</button>
          </div>
          <p class="hint" style="margin-top:10px">Nothing is downloaded or installed until you say so. The new version goes in beside the one that runs, and is kept only after it has started properly &mdash; otherwise the board goes back to the one before by itself. Your settings, PINs, passwords, macros, tiles and pairings stay.</p>
        </div>

        <div class="card span" id="frCard">
          <div class="ch"><svg class="ic"><use href="#i-trash"/></svg><h2>Factory reset</h2></div>
          <p class="hint" style="margin:0">Puts the board back as new. It erases the access PIN and every setting, your home WiFi networks, stored passwords, macros, saved PCs and paired computers. It keeps its own WiFi name, the WiFi password it came with, and its firmware.</p>
          <div class="row" style="margin-top:12px"><button class="btn sm bad" id="btnFactory">Factory reset&hellip;</button></div>
        </div>

        <div class="card span colophon">
          <svg class="mark" viewBox="0 0 48 48" aria-hidden="true"><use href="#i-logo"/></svg>
          <div class="name">HID&#8209;Fi</div>
          <div class="blurb">A phone-shaped keyboard, mouse and controller for any PC</div>
          <div class="by">With <svg class="heart" viewBox="0 0 24 24" aria-hidden="true"><use href="#i-heart"/></svg> by Santhosh</div>
          <div class="ver" id="colVer">&mdash;</div>
          <div class="ver">Built and tested on ESP32&#8209;S3 N16R8</div>
        </div>
      </div>
    </section>

    </main>
  </div>
</div>

<i id="watch" hidden></i>
<i id="wall" hidden></i>
<div class="wallwrap" id="wallWrap" role="region" aria-label="All monitors">
  <div class="wallbar">
    <b id="wallName">All monitors</b>
    <div class="seg" id="wallLayout" aria-label="How many monitors"></div>
    <button class="iconbtn" id="wallPopAll" aria-label="Open each monitor in its own window"><svg class="ic"><use href="#i-newwin"/></svg></button>
    <button class="iconbtn" id="wallFs" aria-label="Full screen"><svg class="ic"><use href="#i-max"/></svg></button>
    <button class="iconbtn" id="wallExit" aria-label="Back to the dashboard"><svg class="ic"><use href="#i-x"/></svg></button>
  </div>
  <div class="wallgrid" id="wallGrid" data-n="1"></div>
</div>
<div class="watchwrap" id="watchWrap">
  <div class="watchbar" id="watchBar">
    <button class="who" id="watchWho" aria-label="Choose the computer"><span class="dot" id="watchDot"></span><span id="watchName">Screen</span><i id="watchFps"></i></button>
    <button class="iconbtn" id="watchFs" aria-label="Full screen"><svg class="ic"><use href="#i-max"/></svg></button>
    <button class="iconbtn" id="watchExit" aria-label="Back to the dashboard"><svg class="ic"><use href="#i-x"/></svg></button>
  </div>
</div>
<div class="scrfloat" id="scrFloat" role="dialog" aria-label="Computer screen">
  <div class="fhead" id="scrFHead"><span class="dot" id="scrFDot"></span><b id="scrFName">Screen</b><span class="fstat" id="scrFStat"></span>
    <button class="iconbtn" id="scrFMin" aria-label="Minimise the screen"><svg class="ic ic-sm"><use href="#i-min"/></svg></button>
    <button class="iconbtn" id="scrFDock" aria-label="Back to the Screen tab"><svg class="ic ic-sm"><use href="#i-dock"/></svg></button>
    <button class="iconbtn" id="scrFClose" aria-label="Close the screen"><svg class="ic ic-sm"><use href="#i-x"/></svg></button>
  </div>
  <div class="fbody" id="scrFBody"></div>
  <div class="fsize" id="scrFSize" aria-hidden="true"></div>
</div>
<nav class="tabbar" id="tabbar"></nav>
<div class="sheet" id="sheet"><div class="sheetin" id="sheetin" role="dialog" aria-modal="true" aria-labelledby="sheetTitle"></div></div>
<div class="boot" id="boot">
  <div class="sp"></div>
  <b id="bootTitle">Rebooting the board</b>
  <span id="bootMsg">USB is re-enumerating on the PC.</span>
  <div class="bar"><i id="bootBar"></i></div>
  <span id="bootTry">waiting for the board to come back</span>
</div>
<div class="asw" id="asw">
  <h3>Switch app</h3>
  <div class="aswpad">
    <button class="aswbig" id="aswUp" aria-label="Row up"><svg class="ic"><use href="#i-up"/></svg></button>
    <button class="aswbig" id="aswPrev" aria-label="Previous window"><svg class="ic"><use href="#i-left"/></svg></button>
    <div class="aswn" id="aswN">1</div>
    <button class="aswbig" id="aswNext" aria-label="Next window"><svg class="ic"><use href="#i-right"/></svg></button>
    <button class="aswbig" id="aswDown" aria-label="Row down"><svg class="ic"><use href="#i-down"/></svg></button>
  </div>
  <p id="aswHint"></p>
  <div class="row">
    <button class="btn sm" id="aswCancel">Cancel</button>
    <button class="btn pri" id="aswGo">Switch to it</button>
  </div>
</div>
<div class="boot" id="apnew">
  <svg class="ic" style="width:44px;height:44px;color:var(--acc)"><use href="#i-wifi"/></svg>
  <b>Access point changed</b>
  <span>Join the new network in your phone's WiFi settings. This page reconnects on its own once you do.</span>
  <dl class="kv2" id="apnewInfo"></dl>
  <span id="apnewTry">waiting for you to reconnect</span>
  <button class="btn pri" id="apnewReload">Reload now</button>
</div>
<div class="toasts" id="toasts"></div>

<script>
'use strict';
// =====================================================================
//  transport
// =====================================================================
const OP={MOVE:1,BTN:2,ABS:3,PING:4,GPAD:5,CONS:6,KEY:7};
let ws=null,wsUp=false,pingId=1,pings=new Map(),authOK=true,tries=0;
const bMove=new DataView(new ArrayBuffer(7));
const bBtn=new DataView(new ArrayBuffer(4));
const bAbs=new DataView(new ArrayBuffer(5));
const bPing=new DataView(new ArrayBuffer(5));
const bGp=new DataView(new ArrayBuffer(10));
const bCon=new DataView(new ArrayBuffer(3));
// The board answers commands in the order they arrive, one reply each, so this
// queue only stays aligned if EVERY command pushes exactly one slot and EVERY
// reply consumes exactly one - refusals included.
//
// Both halves of that were broken. A command sent without a callback pushed
// nothing but was still answered, and `auth_required` returned without
// consuming a slot. Either one shifts every later reply onto the wrong
// handler for the life of the socket. It showed up as an empty Keys tab while
// the board was holding the entries: the vault's answer was being delivered to
// another card's callback, and no amount of refreshing could fix it.
const waiters=[];
function settle(m){
  if(!waiters.length)return;
  const cb=waiters.shift();
  if(cb){try{cb(m);}catch(e){}}
}
// The scan is a plain GET rather than a socket command, so it has to carry the
// PIN itself. A header, not a query string, so it stays out of browser history
// and any log the request passes through.
function pinHeader(){
  try{const p=sessionStorage.getItem('pin');if(p)return{'X-Auth':p};}catch(e){}
  return {};
}

// Every handler here is bound to *this* socket rather than to whatever `ws`
// happens to point at when it fires, and a second connection is never opened
// while one is alive.
//
// Both mattered. A close arriving from a connection that had already been
// replaced used to mark the transport down, clear the live socket's pending
// callbacks and schedule yet another connect - so a tab left open across a few
// board reboots quietly accumulated connections. The board counted each as a
// separate dashboard, and the pointer stream had to share the phone's radio
// with all of them: fine at rest, hundreds of milliseconds while moving. A
// freshly opened tab was always smooth, which is what gave it away.
function connect(){
  if(ws&&(ws.readyState===0||ws.readyState===1))return;   // CONNECTING or OPEN
  let sock;
  try{sock=new WebSocket('ws://'+location.hostname+':81/');}
  catch(e){link(false);return setTimeout(connect,1500);}
  ws=sock;
  sock.binaryType='arraybuffer';
  const live=()=>ws===sock;
  let opened=false;
  sock.onopen=()=>{if(!live())return;
    opened=true;
    if(fullTold){fullTold=false;closeSheet();toast('Connected','ok');}
    lostAt=0;lostTold=false;
    wsUp=true;tries=0;link(true);bootDone();apDone();
    const p=sessionStorage.getItem('pin');if(p)send({cmd:'auth',token:p,host:location.hostname});
    send({cmd:'key_release_all'});      // clear anything a previous session left held
    refresh();loadCfg();loadMacros();loadPcs();loadVault();loadSavedNets();loadClients();loadStorage();voiceAvail();
    scrAgain(true);if(curView==='screen'||SCR.float||WATCH.on||WALL.on)scrList();};
  sock.onclose=()=>{if(!live())return;
    if(!opened)checkFull();             // turned away before it opened: full, or unreachable
    if(!lostAt)lostAt=Date.now();
    // Replies this socket still owed will never come: say so to whoever asked
    // (with null), or they wait forever - seen live: the Screen tab stuck on
    // "Connecting..." after a phone slept, until the page was reloaded.
    const lost=waiters.splice(0);
    setTimeout(()=>lost.forEach(cb=>{if(cb)try{cb(null);}catch(e){}}),0);
    wsUp=false;link(false);aswAbort();tries++;setTimeout(connect,1200);};
  sock.onerror=()=>{try{sock.close();}catch(e){}};
  sock.onmessage=ev=>{
    if(!live())return;
    if(ev.data instanceof ArrayBuffer){
      const d=new DataView(ev.data);
      if(d.getUint8(0)===0x81){const id=d.getUint32(1,true),t=pings.get(id);
        if(t){const r=Math.round(performance.now()-t);pings.delete(id);
          $('trtt').textContent=r+' ms';$('tdot').className='dot '+(r<40?'ok':r<120?'warn':'bad');$('tdot').parentNode.title='Round trip over the socket: '+r+' ms';$('tdot').parentNode.setAttribute('aria-label','Round trip '+r+' ms');}}
      return;
    }
    let m;try{m=JSON.parse(ev.data);}catch(e){return;}
    // Pushed by the board rather than answering anything, so it takes no slot.
    if(m.event){if(m.event==='host_os')applyHostOs(m.host_os,m.host_os_source,m.host_os_detected);
      else if(m.event==='sta_online'){if(m.mdns)MDNS_NAME=m.mdns;noteHomeIp(m.ip);refresh();}
      else if(m.event==='factory_reset_request')frAsk({name:m.name,request:m.request});
      else if(m.event==='ap_restored')toast('The board\'s own WiFi is back on: '+(m.ap_ssid||''),'ok');
      // D-02: it moves to where it is used - never while someone signed in over the
      // home network is on it, so this reaches pages on its own WiFi.
      else if(m.event==='type_done'){showTyping(0,false);
        if(m.stopped==='layout')toast('Stopped: the computer\'s keyboard changed. '+m.typed+' typed, '+m.left+' left out','bad');}
      else if(m.event==='kb_layout')paintKb(m);
      else if(m.event==='no_key')noKey(m);
      else if(m.event==='wifi_moving')toast((m.why==='looking'?'Nobody used the board on '+(m.from||'')+' - trying ':'Moving to the network it is used over: ')+(m.to||''),'ok');
      else if(m.event==='companion_pending'){toast((m.name||'A computer')+' wants to share its screen','info');scrList();}
      else if(m.event==='companion_online')scrList();
      else if(m.event==='mini_task')talkElsewhere();
      else if(m.event==='ota_progress'||m.event==='ota')otaEvent(m);
      else if(m.event==='term')termEvent(m);
      else if(m.event==='agent_use')aiUse(m.who);
      else if(m.event==='agent_hold'){AI_HELD=!!m.on;if(m.who)AI_WHO=m.who;aiPaint();if(AI_HELD&&TALK&&TALK.putCb&&TALK.ws)TALK.ws.send(JSON.stringify({t:'press_hold'}));}
      return;}
    if(m.reply==='status'||m.reply==='pong')applyStatus(m);
    // D-56: nothing was pressed. Said here, because a shortcut button does not wait for an answer.
    if(m.reply==='no_key')noKey(m);
    // With a PIN set the board greets every new socket with a bare auth_required
    // before it has been asked anything. That greeting answers no command, so it
    // must not take a reply slot - when it did, every later reply on the socket
    // went to the previous command's callback, and after a reconnect the vault,
    // saved PCs and macros came up empty. A refusal always carries a message.
    if(m.reply==='auth_required'&&!m.message){
      authOK=false;
      if(!sessionStorage.getItem('pin'))askPin();   // a kept PIN is already on its way
      return;
    }
    if(m.reply==='auth_required'){authOK=false;askPinFor();return settle(m);}
    if(m.reply==='lan_locked'){lanLocked();return settle(m);}
    // loadCfg here, once: on a PIN-locked board the layout asked for at connect
    // was refused, so after signing in a person saw the default tiles - and an
    // edit saved those over the board's real layout. Not in syncAll(), which
    // runs after every write and would redraw tiles and knobs under a finger.
    if(m.reply==='auth_ok'){authOK=true;pinAskDone(true);toast('Unlocked','ok');syncAll();loadCfg();netWhere();voiceAvail();aiArrive();}
    if(m.reply==='auth_failed'){authOK=false;sessionStorage.removeItem('pin');
      askPin();pinAskDone(false,m.retry_in?('Wrong PIN. Locked for '+m.retry_in+'s.'):'That PIN was not right.');}
    // Refused unchecked, so it may be wrong: kept, it would be re-sent on every
    // reconnect and spend another attempt the moment the lock ran out.
    if(m.reply==='auth_locked'){authOK=false;sessionStorage.removeItem('pin');
      askPin();pinAskDone(false,'Too many wrong PINs. Try again in '+(m.retry_in||0)+'s.');}
    if(m.reply&&m.reply!=='mouse_moved')logline((m.status==='ok'?'ok ':'!! ')+(m.reply||m.message||''),m.status!=='ok');
    settle(m);
  };
}
// ---- when the home network has a bad night --------------------------------------
// A router reboot can hand the board a new address. A page opened at the old one
// then has nothing to reconnect to, so after a while it says how to find the
// board instead of spinning: its .local name (which follows it), its own WiFi,
// or the USB cable. And the first time this phone sees a new address, it says so.
// Once in a while, not per tap: a key without an answer is tapped again.
let noKeyAt=0;
function noKey(m){
  if(Date.now()-noKeyAt<4000)return;
  noKeyAt=Date.now();
  toast('The computer\'s keyboard ('+(m.layout||'?')+') has no key for '+(m.key||m.keys||'that')+'. Nothing was pressed','bad');
}
let MDNS_NAME='',AP_SSID='',lostAt=0,lostTold=false;
const onBoardAp=()=>/^192\.168\.4\./.test(location.hostname);
const byName=()=>/\.local$/i.test(location.hostname);
function noteHomeIp(ip){
  if(!ip)return;
  let was='';try{was=localStorage.getItem('homeIp')||'';localStorage.setItem('homeIp',ip);}catch(e){}
  if(was&&was!==ip){
    toast('The board\'s home-network address changed to '+ip,'ok');
    logline('home address '+was+' -> '+ip);
  }
}
function lostHelp(){
  if(lostTold||wsUp||!lostAt||Date.now()-lostAt<12000||onBoardAp())return;
  lostTold=true;
  const nm=MDNS_NAME?MDNS_NAME+'.local':'';
  sheet('Cannot reach the board',
    '<p class="hint">Nothing has answered at '+esc(location.hostname)+' for a while. The board may be restarting, or your router may have given it a new address after a restart of its own. This page keeps trying.</p>'+
    '<div class="list" style="margin-top:12px">'+
    (nm&&!byName()?'<div class="item">'+ico('wifi')+'<div class="tx"><b>Open it by name</b><span style="white-space:normal">'+
      '<a href="http://'+esc(nm)+'/" id="lostByName">http://'+esc(nm)+'/</a> follows the board to its new address. Bookmark that one.</span></div></div>':'')+
    item('shield','Or join its own WiFi','Connect to the board\'s network ('+esc(AP_SSID||'ESP32-HID-...')+') and open http://192.168.4.1/. Settings shows its home address.')+
    item('cpu','Or use the USB cable','python3 tools/hidfi.py find lists it, or ./flash_esp.sh --recover shows the address.')+
    '</div>',null);
}
setInterval(lostHelp,2000);
// The board answers over HTTP but turns this page's socket away: every page it
// can serve at once is taken (ws_max). Say that - not "offline", and not a PIN
// box that cannot work without the socket.
let fullTold=false;
function checkFull(){
  fetch('/api/status').then(r=>r.json()).then(d=>{
    if(wsUp||fullTold||!d.ws_max||(d.ws_clients|0)<d.ws_max)return;
    fullTold=true;lostTold=true;
    boardFull(d.ws_max);
  }).catch(()=>{});
}
function boardFull(max){
    sheet('This board is full',
      '<p class="hint">It is already serving '+max+' dashboard pages, the most it can at once. Close a dashboard '+
      'tab or a watch window on another device, or one left open somewhere. This page connects by itself the '+
      'moment one closes.</p>',null);
}
function link(up){
  $('ldot').className='dot '+(up?'ok':'bad');
  $('ltext').textContent=up?'live':'offline';
  $('brandsub').textContent=up?'connected':'reconnecting';
  if(!up){$('trtt').textContent='--';$('tdot').className='dot';}
}
function send(o,cb){
  if(wsUp){
    waiters.push(cb||null);            // a slot even with no callback, or the queue drifts
    try{ws.send(JSON.stringify(o));return;}catch(e){waiters.pop();}
  }
  const pin=sessionStorage.getItem('pin');
  fetch('/api/command',{method:'POST',headers:{'Content-Type':'application/json'},
    body:JSON.stringify(pin?Object.assign({token:pin},o):o)})
    // Every way out answers the caller: a refusal is still a reply, and no
    // answer is null - never silence, which left callers waiting forever.
    .then(r=>r.json()).then(d=>{if(d.reply==='auth_required')askPin();
      else if(d.reply==='lan_locked')lanLocked();
      if(cb)cb(d);})
    .catch(e=>{logline('net '+e.message,true);if(cb)cb(null);});
}
// Shown once per page load, not on every blocked command, or a dashboard that
// polls status would bury the user in sheets.
let lanToldOnce=false;
function lanLocked(){
  if(lanToldOnce)return toast('Set a PIN to use this over your network','bad');
  lanToldOnce=true;
  sheet('A PIN is needed on this network',
    '<p class="hint">On the board\'s own access point an attacker has to be within radio range of you. On your home network every device can reach this page, including anything already compromised and anything a guest brought in. This board types into a logged-in PC, so wireless control stays blocked until a PIN is set.</p>'+
    '<div class="list" style="margin-top:12px">'+
    item('shield','Set a PIN','Open Settings, choose four digits and enter this board\'s WiFi password - the one a phone uses to join the board\'s own network. It proves the board is yours.')+
    item('wifi','Or use the access point','Connect to the board\'s own network instead. No PIN is required there.')+
    item('cpu','Or use the USB cable','Serial is never gated, so it is always a way back in.')+
    '</div>'+
    '<button class="btn ok blk" id="lan_go" style="margin-top:12px">Take me to Settings</button>',
    ()=>{$('lan_go').onclick=()=>{closeSheet();go('setup');};});
}
// Hot paths: no logging, no reply, and a hard stop if the socket backs up.
// Keys ride the same binary channel as the pointer. As JSON each keystroke cost
// a 1KB parse, a long strcmp walk and a reply frame nobody reads; as three bytes
// it costs none of that, which is what makes fast typing land in order.
// Each key's two frames (down, up) are built the first time it is used and
// reused after: a key press allocates nothing, so it never waits on a collector.
const KEYF=new Map();
function keyFrame(name,down){
  let f=KEYF.get(name);
  if(f===undefined){
    const n=new TextEncoder().encode(name);
    f=n.length<=22?[0,1].map(d=>{const b=new Uint8Array(2+n.length);b[0]=OP.KEY;b[1]=d;b.set(n,2);return b.buffer;}):null;
    KEYF.set(name,f);
  }
  return f&&f[down?1:0];
}
function txKey(name,down){
  if(wsUp&&authOK){
    const b=keyFrame(name,down);
    if(b){try{ws.send(b);return;}catch(e){}}
  }
  // socket down, not yet authenticated, or an unusually long key name
  send({cmd:down?'key_down':'key_up',key:name});
}
function txMove(dx,dy,w,p){
  if(!wsUp||!authOK||ws.bufferedAmount>2048)return;
  bMove.setUint8(0,OP.MOVE);bMove.setInt16(1,dx,true);bMove.setInt16(3,dy,true);
  bMove.setInt8(5,w);bMove.setInt8(6,p);
  try{ws.send(bMove.buffer);}catch(e){}
}
function txBtn(mask,action,count){
  if(wsUp&&authOK){
    bBtn.setUint8(0,OP.BTN);bBtn.setUint8(1,mask);bBtn.setUint8(2,action);bBtn.setUint8(3,count||1);
    try{ws.send(bBtn.buffer);}catch(e){}buzz(8);return;
  }
  const n={1:'left',2:'right',4:'middle'};
  send(action===2?{cmd:'mouse_click',button:n[mask],count:count||1}
      :{cmd:action===1?'mouse_press':'mouse_release',button:n[mask]});
}
function txAbs(x,y){
  if(!wsUp||!authOK)return send({cmd:'mouse_abs',x:x,y:y});
  bAbs.setUint8(0,OP.ABS);bAbs.setUint16(1,x,true);bAbs.setUint16(3,y,true);
  try{ws.send(bAbs.buffer);}catch(e){}
}
function txGamepad(lx,ly,rx,ry,hat,btns){
  if(!wsUp||!authOK||ws.bufferedAmount>2048)return;
  bGp.setUint8(0,OP.GPAD);bGp.setInt8(1,lx);bGp.setInt8(2,ly);bGp.setInt8(3,rx);bGp.setInt8(4,ry);
  bGp.setUint8(5,hat);bGp.setUint32(6,btns>>>0,true);
  try{ws.send(bGp.buffer);}catch(e){}
}
function txConsumer(usage){
  if(!wsUp||!authOK)return send({cmd:'media',usage:usage});
  bCon.setUint8(0,OP.CONS);bCon.setUint16(1,usage,true);
  try{ws.send(bCon.buffer);}catch(e){}
}
setInterval(()=>{
  if(!wsUp||document.hidden)return;
  const id=pingId++&0xffffffff;pings.set(id,performance.now());
  if(pings.size>8)pings.clear();
  bPing.setUint8(0,OP.PING);bPing.setUint32(1,id,true);
  try{ws.send(bPing.buffer);}catch(e){}
},2000);

// =====================================================================
//  helpers
// =====================================================================
const $=id=>document.getElementById(id);
const ico=(n,c)=>'<svg class="ic'+(c?' '+c:'')+'"><use href="#i-'+n+'"/></svg>';
const esc=s=>{const d=document.createElement('div');d.textContent=s==null?'':s;return d.innerHTML;};
// iOS Safari ignores autocomplete="off". A text field followed by a password
// field reads to it as a login form, so tapping the AutoFill key while joining a
// network silently rewrote the access point's own name and password. Password
// managers skip a field that is readonly, and releasing it on first touch keeps
// the field behaving normally for the person actually typing in it.
function guardAutofill(el){
  if(!el||el.dataset.guarded)return;
  el.dataset.guarded='1';
  el.setAttribute('readonly','');
  const free=()=>el.removeAttribute('readonly');
  ['focus','pointerdown','touchstart'].forEach(ev=>el.addEventListener(ev,free));
}
const clamp=(v,a,b)=>v<a?a:v>b?b:v;
// Android and desktop Chrome have the Vibration API. Safari never implemented it
// on iOS, so there are no haptics there at all through a web page - iOS 17.4 will
// play a system tick when a switch control is toggled, and that is the only hook
// a browser page is given. Best effort, and the Feel panel says which one is live.
let hapticEl=null;
const HAPTIC=(()=>{
  if(navigator.vibrate)return 'vibrate';
  try{
    const i=document.createElement('input');
    if(!('switch' in i))return null;
    i.type='checkbox';i.setAttribute('switch','');
    i.setAttribute('aria-hidden','true');i.tabIndex=-1;
    i.style.cssText='position:fixed;left:-9999px;top:0;width:1px;height:1px;opacity:0;pointer-events:none';
    document.addEventListener('DOMContentLoaded',()=>document.body.appendChild(i));
    if(document.body)document.body.appendChild(i);
    hapticEl=i;
    return 'switch';
  }catch(e){}
  return null;
})();
function buzz(ms){
  if(!S.hap||!HAPTIC)return;
  try{
    if(HAPTIC==='vibrate'){navigator.vibrate(ms);return;}
    if(hapticEl){hapticEl.checked=!hapticEl.checked;hapticEl.dispatchEvent(new Event('change',{bubbles:true}));}
  }catch(e){}
}
function toast(msg,kind){
  const t=document.createElement('div');t.className='toast'+(kind?' '+kind:'');
  t.setAttribute('role',kind==='bad'?'alert':'status');
  // Long enough to read: about 1 s per 15 characters, 2.3 s at least, 6 s at most - the ring shows how long is left.
  const stay=Math.min(6000,Math.max(2300,msg.length*65));
  t.innerHTML='<div class="seal" aria-hidden="true"><svg class="ring" viewBox="0 0 34 34" style="animation-duration:'+stay+'ms">'+
    '<circle cx="17" cy="17" r="16"/></svg>'+ico(kind==='bad'?'x':kind==='info'||kind==='warn'?'info':'check','ic-sm')+'</div>'+
    '<span>'+esc(msg)+'</span>';
  $('toasts').classList.toggle('top',$('sheet').classList.contains('on'));
  $('toasts').appendChild(t);
  setTimeout(()=>{t.style.opacity='0';t.style.transform='translateY(8px)';setTimeout(()=>t.remove(),220);},stay);
}
function logline(m,bad){
  const b=$('log');if(!b)return;
  const d=document.createElement('div');if(bad)d.className='e';
  d.textContent=new Date().toLocaleTimeString()+'  '+m;
  b.appendChild(d);b.scrollTop=b.scrollHeight;
  while(b.children.length>50)b.removeChild(b.firstChild);
}
// =====================================================================
//  PIN entry
// =====================================================================
// Four boxes, digits only. The guards are deliberately layered: keydown blocks
// the keystroke, input scrubs whatever still landed (phone keyboards, autofill
// and voice input can all bypass keydown), and paste is handled on its own so
// copying a PIN in fills all four.
function bindPin(rowId,onFull){
  const row=$(rowId), bs=[].slice.call(row.querySelectorAll('.pinbox'));
  const val=()=>bs.map(b=>b.value).join('');
  const paint=()=>bs.forEach(b=>b.classList.toggle('filled',!!b.value));
  bs.forEach((b,i)=>{
    b.addEventListener('keydown',e=>{
      if(e.key==='Backspace'&&!b.value&&i>0){
        bs[i-1].value='';bs[i-1].focus();paint();e.preventDefault();return;
      }
      if(e.key==='ArrowLeft'&&i>0){bs[i-1].focus();e.preventDefault();return;}
      if(e.key==='ArrowRight'&&i<bs.length-1){bs[i+1].focus();e.preventDefault();return;}
      if(e.key==='Enter'){if(onFull&&val().length===bs.length)onFull(val());return;}
      // one printable character that is not a digit never reaches the field
      if(e.key.length===1&&!e.ctrlKey&&!e.metaKey&&!/[0-9]/.test(e.key)){e.preventDefault();return;}
      // maxlength would otherwise swallow a digit typed over a full box
      if(/^[0-9]$/.test(e.key)&&b.value&&!e.ctrlKey&&!e.metaKey)b.value='';
    });
    b.addEventListener('input',()=>{
      const d=b.value.replace(/[^0-9]/g,'');
      b.value=d.slice(-1);                    // keep the last digit if several arrived
      row.classList.remove('bad');
      paint();
      if(b.value&&i<bs.length-1)bs[i+1].focus();
      if(val().length===bs.length&&onFull)onFull(val());
    });
    b.addEventListener('paste',e=>{
      e.preventDefault();
      const d=((e.clipboardData||window.clipboardData).getData('text')||'').replace(/[^0-9]/g,'').slice(0,bs.length);
      if(!d)return;
      bs.forEach((x,j)=>{x.value=d[j]||'';});
      paint();
      bs[Math.min(d.length,bs.length-1)].focus();
      if(d.length===bs.length&&onFull)onFull(d);
    });
    // Only while it still has the focus: select() on a box that lost it takes
    // the focus back, and two boxes' late select()s then hand it to and fro
    // every few ms for good - a digit typed the instant a box was focused set
    // that off, and the next digits landed in the wrong boxes.
    b.addEventListener('focus',()=>setTimeout(()=>{if(document.activeElement===b)b.select();},0));
  });
  return{
    value:val,
    clear(){bs.forEach(b=>{b.value='';});paint();row.classList.remove('bad');},
    focus(){bs[0].focus();},
    reject(){row.classList.add('bad');buzz(30);setTimeout(()=>{this.clear();this.focus();},420);}
  };
}

// The board asks for a PIN when it wants one. Only ever show one prompt.
let pinAsking=false;
// After the person closed the PIN prompt, it comes back for what they do next - a tap or key that needs the PIN,
// after the close - not for the page's own background refreshes (which would reopen it at once).
let pinDismissed=0,lastUserAt=0;
['pointerdown','keydown'].forEach(t=>addEventListener(t,()=>{lastUserAt=Date.now();},true));
function askPinFor(){
  const now=Date.now();
  if(pinDismissed&&!(lastUserAt>pinDismissed&&now-lastUserAt<3000))return;
  askPin();
}
function askPin(){
  if(pinAsking)return;
  pinAsking=true;
  sheet('Access PIN',
    '<p class="hint">This board is locked. Enter its 4 digit PIN.</p>'+
    '<div class="pinrow" id="pinAsk">'+
      [0,1,2,3].map(i=>'<input class="pinbox" type="password" inputmode="numeric" pattern="[0-9]*" '+
        'maxlength="1" autocomplete="off" aria-label="PIN digit '+(i+1)+'">').join('')+
    '</div>'+
    '<p class="hint" id="pinAskMsg" style="margin-top:12px"></p>'+
    '<button class="btn sm" id="pinAskForgot" style="margin-top:6px">Forgot the PIN?</button>',
    ()=>{
      $('pinAskForgot').onclick=()=>{pinAsking=false;PIN_ASK=null;forgotPin(true);};
      const p=bindPin('pinAsk',v=>{
        sessionStorage.setItem('pin',v);
        send({cmd:'auth',token:v,host:location.hostname});
      });
      PIN_ASK=p;p.focus();
    });
}
let PIN_ASK=null;
// Recovery mode open: someone held BOOT for 8 seconds. Said once when it opens,
// so an owner who did not do it knows the board was in someone's hands.
let REC_OPEN=false;
// Recovery lives on USB only: holding the board is ownership - its COM cable, or
// recovery mode on a board without one (docs/RECOVERY_MODE.md). Both sheets say
// exactly what to do, for whichever computer is at hand.
const RECOVER_CMD={win:'.\\flash_esp.ps1 -Recover',mac:'./flash_esp.sh --recover',linux:'./flash_esp.sh --recover'};
function recoverSteps(){
  return '<h4>On a computer, with the board in hand</h4><ul>'+
    '<li><b>With a COM port:</b> plug the board\'s <b>COM</b> port into any computer - the one it types into is fine.</li>'+
    '<li id="recPress"><b>Without one</b> (the HID-Fi Dongle): leave it plugged in, hold <b>BOOT</b> for 8 seconds (a pin in the pinhole), then let go. It restarts with recovery mode open on its own USB for 5 minutes.</li>'+
    '<li>Then open the <b>HID-Fi Companion</b> on that computer, which offers recovery for the board, or open a terminal in the HID-Fi folder and run:<br>Windows <code>'+esc(RECOVER_CMD.win)+'</code><br>'+
      'macOS or Linux <code>'+esc(RECOVER_CMD.mac)+'</code></li>'+
    '<li>It finds the board by itself and offers: show this board\'s WiFi password, set a new one, or reset the access PIN.</li></ul>';
}
function forgotPin(fromPrompt){
  sheet('Forgot the access PIN',
    '<div class="explain"><p class="hint">For safety a PIN can only be reset with the board in hand - over WiFi, no one can, not even you. That is what stops someone on your network taking the board over.</p>'+
    recoverSteps()+
    '<h4>What happens to stored passwords</h4><ul>'+
    '<li>If the vault has its own <b>vault PIN</b>, every stored password is kept.</li>'+
    '<li>If it does not, resetting the access PIN erases them - the access PIN was what guarded them. The tool says which before it changes anything, and asks you to type ERASE.</li></ul></div>'+
    '<button class="btn blk" id="fpDone" style="margin-top:14px">'+ico('check','ic-sm')+(fromPrompt?'Back to the PIN':'Done')+'</button>',
    ()=>{$('fpDone').onclick=()=>{closeSheet();if(fromPrompt)askPin();};});
}
function secInfo(){
  sheet('PIN, passwords and recovery',
    '<div class="explain">'+
    '<h4>Three things, three jobs</h4><ul>'+
    '<li><b>The board\'s WiFi password</b> - joins a phone to the board\'s own network. Each board makes its own; it is also your proof of ownership when the first access PIN is set.</li>'+
    '<li><b>Access PIN</b> - four digits that let a phone use the board. Asked for on every new connection.</li>'+
    '<li><b>Vault PIN</b> (optional, on the Keys tab) - guards stored passwords separately, so they survive a reset of the access PIN.</li></ul>'+
    '<h4>Where you are decides what is needed</h4><ul>'+
    '<li><b>On the board\'s own WiFi</b> - only people you gave its password to can be here.</li>'+
    '<li><b>On your home network</b> - every device on it can reach the board, so nothing works until an access PIN is set, and setting the first one needs the board\'s WiFi password.</li>'+
    '<li><b>Over USB</b> - the COM cable, or recovery mode (BOOT held 8 seconds) on a board without one. Holding the board makes you its owner. Recovery happens only here.</li></ul>'+
    '<h4>If you forget something</h4><ul>'+
    '<li><b>The WiFi password</b> - sign in over your home network and change it in Settings, or read it with the recovery tool over USB. Stored passwords are kept.</li>'+
    '<li><b>The access PIN</b> - reset it with the recovery tool over USB. Stored passwords are kept if the vault has its own vault PIN; otherwise they are erased.</li>'+
    '<li><b>Both</b> - the recovery tool does both, in that order.</li>'+
    '<li><b>The vault PIN</b> - reset it on the Keys tab with the access PIN. The stored passwords are erased; that is what makes the vault PIN worth having.</li>'+
    '<li><b>Moving the board</b> to another computer or network, or updating its firmware, changes nothing.</li></ul>'+
    '<h4>If someone else tries</h4><ul>'+
    '<li><b>Someone on your home network</b> cannot set a PIN without the board\'s WiFi password, and cannot use it without the PIN.</li>'+
    '<li><b>Wrong PINs</b> lock out only the device that typed them. Many wrong PINs from the home network lock the home network out for ten minutes - the board\'s own WiFi and the USB cable keep working.</li>'+
    '<li><b>A neighbour in WiFi range</b> does not know this board\'s password - it is unique to this board.</li>'+
    '<li><b>Someone who joins and never signs in</b> is disconnected after 20 seconds, so they cannot hold every connection.</li>'+
    '<li><b>Anyone holding the board</b> can recover it - keep it where you would keep a house key.</li></ul>'+
    recoverSteps()+'</div>'+
    '<button class="btn blk" id="siDone" style="margin-top:14px">'+ico('check','ic-sm')+'Got it</button>',
    ()=>{$('siDone').onclick=closeSheet;});
}
function pinAskDone(ok,msg){
  if(!pinAsking)return;
  if(ok){pinAsking=false;PIN_ASK=null;pinDismissed=0;closeSheet();return;}
  if(PIN_ASK)PIN_ASK.reject();
  const m=$('pinAskMsg');if(m)m.textContent=msg||'That PIN was not right.';
}

// ---- reboot progress ----
// A reboot drops the socket and re-enumerates USB, so the page would otherwise
// just look frozen. Show it, and count the reconnect attempts.
let booting=false,bootT0=0;
function bootStart(what){
  booting=true;bootT0=Date.now();tries=0;
  $('bootTitle').textContent='Rebooting the board';
  $('bootMsg').textContent=what||'USB is re-enumerating on the PC.';
  $('bootTry').textContent='waiting for the board to come back';
  $('bootBar').style.width='4%';
  $('boot').classList.add('on');
  bootTick();
}
function bootTick(){
  if(!booting)return;
  const secs=(Date.now()-bootT0)/1000;
  $('bootBar').style.width=Math.min(94,8+secs*11)+'%';
  $('bootTry').textContent=tries?('reconnecting, attempt '+tries):'waiting for the board to come back';
  if(secs>25){
    $('bootTitle').textContent='Still waiting';
    $('bootMsg').textContent='If the board does not return, check the USB cable and reload the page.';
  }
  setTimeout(bootTick,700);
}
function bootDone(){
  if(!booting)return;
  booting=false;
  $('bootBar').style.width='100%';
  setTimeout(()=>{$('boot').classList.remove('on');toast('Board is back','ok');},450);
}

// ---- access point changed ----
// Changing the AP drops this phone off the network mid-request, so the reply
// never arrives. Show the new details and wait for the socket to come back.
let apPending=false;
function apStart(ssid,pass){
  apPending=true;tries=0;
  $('apnewInfo').innerHTML=row('Network',ssid)+row('Password',pass||'open, no password');
  $('apnewTry').textContent='waiting for you to reconnect';
  $('apnew').classList.add('on');
  apTick();
}
function apTick(){
  if(!apPending)return;
  $('apnewTry').textContent=tries?('still looking, attempt '+tries):'waiting for you to reconnect';
  setTimeout(apTick,700);
}
function apDone(){
  if(!apPending)return;
  apPending=false;
  $('apnew').classList.remove('on');
  toast('Reconnected','ok');
}
// ---- a device on a different network from the board (docs/DECISIONS.md D-10) ----
// A board can be on one home network at a time, and its .local name only works on
// that one (and on its own WiFi). A page opened by address may have been routed in
// from another network (a router behind a router). It checks the name: reachable, it
// is right on the board's network and says so (net_here); not, it says what to do -
// no IP addresses to remember.
const NETW={done:false,away:false};
function netWhere(){
  if(NETW.done||!MDNS_NAME)return;
  const h=location.hostname;
  if(!/^\d+\.\d+\.\d+\.\d+$/.test(h)||h==='192.168.4.1')return;   // opened by name, or on its own WiFi
  NETW.done=true;
  let late=false;
  const t=setTimeout(()=>{late=true;netAwayShow();},2500);
  fetch('http://'+MDNS_NAME+'.local/api/ping',{mode:'no-cors',cache:'no-store'})
    .then(()=>{if(late)return;clearTimeout(t);send({cmd:'net_here'});})
    .catch(()=>{if(late)return;clearTimeout(t);netAwayShow();});
}
function netAwayShow(){
  let x=false;try{x=sessionStorage.getItem('netAwayX')==='1';}catch(e){}
  if(x)return;
  NETW.away=true;
  $('netAwayName').textContent=MDNS_NAME+'.local';
  $('netAway').hidden=false;
}
$('netAwayX').onclick=()=>{$('netAway').hidden=true;try{sessionStorage.setItem('netAwayX','1');}catch(e){}};
$('netOwn').onclick=()=>netOwnSheet();
// Which saved network is this device on? Its browser cannot tell the board, so it asks;
// the board then moves there. Someone using it on its network now is asked about first.
$('netBring').onclick=()=>send({cmd:'wifi_networks'},r=>{
  const n=(r&&r.networks||[]).filter(x=>!x.current);
  if(!n.length){toast('The board has no other saved network - add this device\'s WiFi in Settings first','bad');return;}
  netBringSheet(n);
});
function netOwnSheet(){
  sheet('Use the board\'s own WiFi',
    '<p class="hint">On this device, join the WiFi <b>'+esc(AP_SSID||'ESP32-HID-...')+'</b> with the board\'s WiFi password, '+
    'then open <b>http://'+esc(MDNS_NAME)+'.local</b>. The same address works there and on its home network.</p>');
}
function netBringSheet(n){
  sheet('Which WiFi is this device on?',
    '<p class="hint">The board moves to it, and <b>'+esc(MDNS_NAME)+'.local</b> opens from here a few seconds later.</p>'+
    '<div class="list">'+n.map(x=>'<button class="item" data-bring="'+esc(x.ssid)+'">'+ico('wifi')+'<div class="tx"><b>'+esc(x.ssid)+'</b></div></button>').join('')+'</div>',
    ()=>document.querySelectorAll('[data-bring]').forEach(b=>b.onclick=()=>netBring(b.dataset.bring,false)));
}
function netBring(ssid,force){
  send({cmd:'wifi_prefer',ssid:ssid,now:true,force:force},r=>{
    if(!r||r.status!=='ok'){toast((r&&r.message)||'Could not move it','bad');return;}
    if(r.busy){
      if(confirm('Someone is using the board on its network right now. Moving it cuts them off until they join "'+ssid+'" too. Move it anyway?'))netBring(ssid,true);
      return;
    }
    closeSheet();$('netAway').hidden=true;
    toast('Moving the board to '+ssid+' - open '+MDNS_NAME+'.local in a few seconds','ok');
  });
}

function sheet(title,html,onOpen){
  if(typeof taskPanelHome==='function')taskPanelHome();       // a task panel in the old sheet goes home first
  $('sheetin').classList.remove('tsrun');
  $('sheetin').innerHTML='<div class="sheeth"><h3 id="sheetTitle">'+esc(title)+'</h3>'+
    '<button class="iconbtn" onclick="closeSheet()" aria-label="Close">'+ico('x')+'</button></div>'+html;
  $('sheet').classList.add('on');
  ['kn_i','q_i'].forEach(iconPickWire);      // an icon picker shows the icon it picks
  $('toasts').classList.add('top');          // notices already up move clear of the popup
  if(onOpen)onOpen();
}
function closeSheet(){
  $('toasts').classList.remove('top');
  // The PIN prompt closed without a PIN: the next action that needs one asks again (it never did - found
  // by the voice tests, 2026-12-17: after closing it, a locked action asked for nothing until a reload).
  if(pinAsking&&$('pinAsk')){pinAsking=false;PIN_ASK=null;pinDismissed=Date.now();}
  if(typeof taskSheetClosed==='function')taskSheetClosed();   // D-31: the task's panel goes back to its card
  if(typeof frStop==='function'&&frStop())toast('Cancelled - nothing was changed');
  $('sheet').classList.remove('on');
  if(typeof frWaiting!=='undefined'&&frWaiting){const r=frWaiting;frWaiting=null;setTimeout(()=>frAsk(r),250);}
}
$('sheet').addEventListener('click',e=>{if(e.target===$('sheet'))closeSheet();});
document.addEventListener('keydown',e=>{if(e.key==='Escape'&&$('sheet').classList.contains('on'))closeSheet();});

// =====================================================================
//  settings (local feel) + layout config (on the board)
// =====================================================================
const S={sens:2.2,acc:1.2,scr:1.5,mom:.9,nat:false,tap:true,hap:true,f3drag:false,f3app:true};
try{Object.assign(S,JSON.parse(localStorage.getItem('feel')||'{}'));}catch(e){}
const saveFeel=()=>{try{localStorage.setItem('feel',JSON.stringify(S));}catch(e){}};

// Host OS globals, declared here (not with the rest of the host-OS block lower
// down) because defCfg() below reads OS the moment CFG is seeded. 'mac'|'win'|'linux'.
let OS='win';               // the computer's OS
let OS_SRC='pending';       // 'auto' | 'manual' | 'pending' | 'undetermined'
let OS_DET='';              // what the board detected, even when OS is pinned by hand
let ASW_MOD='ALT';          // modifier the app switcher holds: ALT on PC, GUI on Mac
let scOsManual=false;       // user tapped a shortcut OS tab, so stop following the host
function osTok(s){return s==='mac'?'mac':s==='linux'?'linux':(s==='windows'||s==='win')?'win':'';}

// The default quick actions differ by computer: a Mac mutes Teams with Cmd, grabs
// a region shot with Cmd+Shift+4, and has Mission Control where Windows has the
// projector menu. Knobs are media-usage codes, which are OS-neutral. These seed a
// fresh board only; once you edit or the board has a saved set, that wins.
function defCfg(){
  const mac=OS==='mac';
  return {
    quick:[
      {n:'Mic mute',i:'micoff',t:'key',v:mac?'GUI+SHIFT+M':'CTRL+SHIFT+M',tog:1},
      {n:'Answer',i:'phone',t:'key',v:'F10'},
      {n:'Hang up',i:'phoneoff',t:'key',v:'F11'},
      mac?{n:'Mission Control',i:'layers',t:'gesture',v:'task_view'}
         :{n:'Display',i:'monitor',t:'key',v:'GUI+P'},
      {n:'Lock PC',i:'lock',t:'cmd',v:'lock'},
      {n:'Screenshot',i:'copy',t:'key',v:mac?'GUI+SHIFT+4':'GUI+SHIFT+S'}
    ],
    knobs:[{n:'Volume',i:'vol',t:'media',up:233,dn:234,step:14,mode:'endless'}]
  };
}
let cfgIsDefault=true;                 // false once the board has a saved set or the user edits
let CFG=defCfg();
function loadCfg(){
  send({cmd:'ui_get'},r=>{
    if(r&&r.data){try{const p=JSON.parse(r.data);if(p&&p.quick&&p.knobs){CFG=p;cfgIsDefault=false;}}catch(e){}}
    if(cfgIsDefault)CFG=defCfg();       // no saved set: seed for whatever OS we know now
    renderQuick();renderKnobs();
  });
}
function saveCfg(){
  cfgIsDefault=false;                   // this is the user's set now, not a per-OS default
  send({cmd:'ui_save',data:JSON.stringify(CFG)},r=>{
    if(r&&r.status==='ok')toast('Saved to board','ok');
    // Refused: the change only happened here. Say why, and show the board's set
    // again - a deleted tile used to vanish, then come back on the next load.
    else{toast('Not saved: '+((r&&r.message)||'no answer from the board'),'bad');loadCfg();}
  });
}

// =====================================================================
//  navigation
// =====================================================================
// `s` is the tab bar label. Seven tabs across a phone leaves about 50px each,
// so the bar gets its own shorter wording rather than an ellipsis.
const VIEWS=[
  {id:'pad',  t:'Trackpad',  s:'Pad',   i:'cursor'},
  {id:'screen',t:'Screen',   s:'Screen',i:'screen'},
  {id:'keys', t:'Keyboard',  s:'Type',  i:'keyboard'},
  {id:'short',t:'Keys',      s:'Keys',  i:'keycap'},
  {id:'ai',   t:'AI',        s:'AI',    i:'spark'},     // D-32: everything AI in one place
  {id:'media',t:'Media',     s:'Media', i:'media'},
  {id:'game', t:'Gamepad',   s:'Game',  i:'gamepad', beta:1},
  {id:'power',t:'Session',   s:'Power', i:'power'},
  {id:'setup',t:'Settings',  s:'Setup', i:'settings'}
];
// Pages that are no tab: opened from the top bar, not in the tab bar, not reached by swiping.
const PAGES=[{id:'minis',t:'Minis',i:'mini'}];
const ALLVIEWS=VIEWS.concat(PAGES);
let curView='pad';
// =====================================================================
//  sidebar width - a default from the viewport, overridable by the user
// =====================================================================
const RAIL={
  slim:false, manual:false,
  init(){
    try{
      const v=localStorage.getItem('railslim');
      if(v!==null){this.manual=true;this.slim=(v==='1');}
    }catch(e){}
    if(!this.manual)this.slim=innerWidth<1100;
    this.apply();
    // Rotating a phone changes the width by hundreds of pixels. Follow that, but
    // only while the user has not expressed a preference of their own.
    addEventListener('resize',()=>{
      if(this.manual)return;
      const s=innerWidth<1100;
      if(s!==this.slim){this.slim=s;this.apply();}
    });
  },
  toggle(){
    this.slim=!this.slim;this.manual=true;
    try{localStorage.setItem('railslim',this.slim?'1':'0');}catch(e){}
    this.apply();buzz(8);
  },
  apply(){
    document.body.classList.toggle('rail-slim',this.slim);
    const b=$('btnRail');
    if(b)b.setAttribute('aria-label',this.slim?'Expand sidebar':'Collapse sidebar');
  }
};

function buildNav(){
  const beta=v=>v.beta?'<em class="beta">beta</em>':'';
  $('navlist').innerHTML=VIEWS.map(v=>
    '<button class="navbtn" data-v="'+v.id+'">'+ico(v.i)+'<span>'+v.t+beta(v)+'</span></button>').join('');
  $('tabbar').innerHTML=VIEWS.map(v=>
    '<button data-v="'+v.id+'"'+(v.beta?' class="hasbeta"':'')+'>'+ico(v.i)+'<i>'+(v.s||v.t)+'</i></button>').join('');
  document.querySelectorAll('[data-v]').forEach(b=>b.onclick=()=>go(b.dataset.v));
  if($('btnOpenGame'))$('btnOpenGame').onclick=()=>go('game');
}
// docs/DESIGN_REVIEW.md rule 2: a help line longer than three lines shows two, and "More" opens the rest.
// Any .hint in a tab, now or added later; the full text stays in the page for screen readers.
let hintTimer=0,hintN=0;
function hintClamp(h,long){
  const clamped=h.classList.contains('clamp');
  let m=h.nextElementSibling&&h.nextElementSibling.classList.contains('hintmore')?h.nextElementSibling:null;
  if(!long){if(clamped)h.classList.remove('clamp');if(m)m.remove();return;}
  if(!clamped)h.classList.add('clamp');
  if(!h.id)h.id='hint'+(++hintN);     // in page order: the same on every load
  if(m)return;
  m=document.createElement('button');m.type='button';m.className='hintmore';m.setAttribute('aria-controls',h.id);
  m.textContent='More';m.setAttribute('aria-expanded','false');h.after(m);
  m.addEventListener('click',()=>{const open=h.dataset.open!=='1';h.dataset.open=open?'1':'';h.classList.toggle('clamp',!open);
    m.textContent=open?'Less':'More';m.setAttribute('aria-expanded',open);});
}
const hintsOf=v=>[].filter.call(v.querySelectorAll('.hint'),h=>!h.closest('#sheet')&&h.dataset.open!=='1');
function clampHints(){
  const v=document.querySelector('.view.on');if(!v)return;
  // Measured as it stands - nothing is toggled to measure, and a short hint is never touched: the old-browser gap
  // layer re-reads every element that changes, and touching them all moved rows (tests/ui/legacy). All measured first,
  // then all changed: one layout, not one per hint.
  hintsOf(v).map(h=>[h,!!h.offsetParent&&h.scrollHeight>(parseFloat(getComputedStyle(h).lineHeight)||18)*3.4])
    .forEach(([h,long])=>hintClamp(h,long));
  hintObs.takeRecords();
}
// A tab about to be laid out: the plainly long ones at once, by their length, so the page is laid out once and not
// twice (Settings has 15). clampHints then measures and puts right any this got wrong.
function clampAhead(v,width){
  if(width>0)hintsOf(v).forEach(h=>{if(!h.classList.contains('clamp')&&!h.hidden&&h.style.display!=='none'&&
    h.textContent.length*6>(width-60)*4.5)hintClamp(h,true);});
}
// Text that arrives later (a reply, a list): in the frame that draws it, once per frame, and only for the tabs' own text.
function clampSoon(){if(!hintTimer)hintTimer=requestAnimationFrame(()=>{hintTimer=0;clampHints();});}
// Its own changes are dropped, and a list that brings no help text costs nothing (a Settings switch took 6 layouts, now 4).
const hintObs=new MutationObserver(ms=>{if(ms.some(x=>{const e=x.target.nodeType===1?x.target:x.target.parentElement;
  return e&&e.closest('.view.on')&&(e.closest('.hint')||
    [].some.call(x.addedNodes,n=>n.nodeType===1&&(n.classList.contains('hint')||n.querySelector('.hint'))));}))clampSoon();});
hintObs.observe(document.documentElement,{subtree:true,childList:true,characterData:true});
addEventListener('resize',clampHints);
function go(id){
  if(id==='minis'&&curView!=='minis')MINI_BACK=curView;       // the icon goes back to where one was
  curView=id;
  clampAhead($('v-'+id),$('main').clientWidth);
  ALLVIEWS.forEach(v=>$('v-'+v.id).classList.toggle('on',v.id===id));
  $('btnMinis').classList.toggle('on',id==='minis');
  document.querySelectorAll('[data-v]').forEach(b=>b.classList.toggle('on',b.dataset.v===id));
  const v=ALLVIEWS.find(x=>x.id===id);
  $('vtitle').textContent=v?v.t:'';
  $('btnInfo').setAttribute('aria-label',(v?v.t:'')+' help');
  $('main').scrollTop=0;
  // Before the tab is first drawn: 60 ms later the page jumped under the finger, and fast test machines measured it
  // before the jump while CI's slow one measured it after (2026-12-23).
  // Here, because the line above has just laid the page out: measuring now costs nothing more.
  clampHints();
  if(!WATCH.on&&!WALL.on){try{location.hash=id;}catch(e){}}
  scrView(id);
  // Who is connected changes while the page is open; show it as it is now.
  if(id==='setup'&&wsUp)loadClients();
  if(id==='minis')miniLoad();
  if(id==='ai'&&wsUp){termModeCheck();talkResume();mineLoad();}      // signed out, this asks for the PIN
  talkBar();
  if(id==='power'&&wsUp)wolList();
}
window.addEventListener('hashchange',()=>{
  const id=location.hash.replace('#','');
  if(id==='watch'){if(WALL.on)wallLeave();if(!WATCH.on)watchEnter();return;}
  if(id==='wall'){if(WATCH.on)watchLeave();if(!WALL.on)wallEnter();return;}
  if(WATCH.on)watchLeave();
  if(WALL.on)wallLeave();
  if(ALLVIEWS.some(v=>v.id===id)&&id!==curView)go(id);
});

// =====================================================================
//  swipe between tabs
// =====================================================================
// Deliberately hard to trigger. A tab switch that fires while you are working
// the pad, dragging something, or scrolling a long list would be far worse than
// no gesture at all, so every rule below is a reason to give up rather than to
// act, and the listeners are passive - this can never swallow a scroll.
(function(){
  // Anything that already interprets a finger opts out entirely. The pad is the
  // whole point of this list: it owns its own gestures and must never share one.
  const KEEP='#padwrap,.kbd,.knob,.mouse,.seg,input,textarea,select,button,a,label,'
            +'[data-k],[data-mb],[data-md],[contenteditable],'
            // The computer's screen, every part of its frame. Seen live: panning a
            // zoomed-in picture sideways changed tab and took the picture away.
            +'.scrframe,.scrstage,.scrhead,.scrtools,.scrhole,.scrpadslot,.stick,.dpad,[data-gs]';
  // Whatever handles its own touches says so with touch-action: the pad, the
  // knobs, the sticks, the picture. A swipe that starts on one belongs to it -
  // including surfaces added later that nobody remembers to list here. A row
  // that scrolls sideways owns a sideways finger too.
  const owned=el=>{
    for(let e=el;e&&e!==main;e=e.parentElement){
      if(e.matches(KEEP))return true;
      const cs=getComputedStyle(e);
      if(/none|pan-y|pinch-zoom/.test(cs.touchAction)&&!/pan-x|manipulation|auto/.test(cs.touchAction))return true;
      if(/auto|scroll/.test(cs.overflowX)&&e.scrollWidth>e.clientWidth+1)return true;
    }
    return false;
  };
  // While a computer's screen is being watched on its tab - connecting, live or
  // reconnecting, fitted or zoomed - no sideways finger on that tab is a tab
  // change: the person is looking at the picture, not navigating away from it.
  const watching=()=>curView==='screen'&&!!(SCR.h||SCR.retryT||SCR.state==='live'||SCR.state==='reconnecting');
  const DIST=64;      // shorter than this is a stray finger, not a swipe
  const RATIO=2.2;    // and it has to be decisively sideways, not a diagonal
  const MAXMS=600;    // a flick. Anything slower is a drag or a scroll
  const HOLDMS=250;   // sat still first? that is a hold - never a swipe
  const SLOP=10;
  let id=-1,x0=0,y0=0,t0=0,dead=true,moved=false;
  const main=$('main');

  // Touch events, not pointer events: the page allows panning (touch-action:
  // manipulation), so the moment a finger travels sideways the browser claims it
  // and sends pointercancel - the swipe could never finish. Touch events keep
  // coming during a pan, and only fingers make them, so a mouse never swipes.
  const at=(e,which)=>{for(const t of e[which])if(t.identifier===id)return t;return null;};
  main.addEventListener('touchstart',e=>{
    if(id!==-1||e.touches.length>1){dead=true;return;}   // a second finger cancels it
    const t=e.changedTouches[0];
    if(watching()||owned(e.target)){dead=true;return;}
    id=t.identifier;x0=t.clientX;y0=t.clientY;t0=performance.now();
    dead=false;moved=false;
  },{passive:true});

  main.addEventListener('touchmove',e=>{
    const t=at(e,'changedTouches');
    if(dead||!t)return;
    const dx=t.clientX-x0,dy=t.clientY-y0;
    if(moved)return;
    if(Math.abs(dx)<SLOP&&Math.abs(dy)<SLOP)return;
    moved=true;
    // Judge the direction on the first real movement. Committing here means a
    // finger that starts downwards keeps scrolling even if it curves sideways.
    if(performance.now()-t0>HOLDMS||Math.abs(dx)<=Math.abs(dy))dead=true;
  },{passive:true});

  main.addEventListener('touchend',e=>{
    const t=at(e,'changedTouches');
    if(!t)return;
    const dx=t.clientX-x0,dy=t.clientY-y0,dt=performance.now()-t0;
    id=-1;
    if(dead||!moved)return;
    // Never while the pad owns the host: a held button or key would be stranded.
    if(FS.on||dragging||grabLock||held.size||pts.size||watching())return;
    if(dt>MAXMS||Math.abs(dx)<DIST||Math.abs(dx)<RATIO*Math.abs(dy))return;
    const here=VIEWS.findIndex(v=>v.id===curView);if(here<0)return;     // a page that is no tab has no neighbours
    const i=here+(dx<0?1:-1);
    if(i<0||i>=VIEWS.length)return;   // stop at the ends rather than wrap around
    go(VIEWS[i].id);buzz(12);
  },{passive:true});
  main.addEventListener('touchcancel',e=>{if(at(e,'changedTouches')){id=-1;dead=true;}},{passive:true});
})();

// =====================================================================
//  trackpad
// =====================================================================
const pad=$('padarea'),padwrap=$('padwrap');
const pts=new Map();
let accX=0,accY=0,scrollPx=0,panPx=0;
let vx=0,vy=0,lastT=0,momRAF=0;
// Scroll carries its own velocity. It used to borrow the pointer's, which is only
// ever written by one-finger moves, so lifting two fingers flung the cursor using
// whatever the last single-finger drag had left behind.
let svx=0,svy=0,scrollRAF=0;
// Where the three-finger slide last stepped the app switcher from.
let aswBaseX=0,aswBaseY=0;
const ASW_STEP=56;
let mode=0,maxPts=0,startX=0,startY=0,fired=false;
let pinchBase=0,pinchAcc=0;
let dragging=false,grabLock=false,lastTapAt=-Infinity,holdTimer=0,downPt=null,primaryId=-1,dtapArmed=false;

// Tuned to the platform values these gestures have to coexist with:
//   TAP_MS/TAP_PX  - a tap the OS would accept as a click
//   DTAP_MS        - under GetDoubleClickTime(), 500 ms on Windows by default
//   HOLD_MS        - Android + UIKit long press is 500 ms; 350 feels better for a grab
//   HOLD_PX        - finger jitter on glass, roughly Android's touch slop
//   DRAG_MS/PX     - how long to wait after a second tap before calling it a drag
//   NUDGE_PX       - must exceed SM_CXDOUBLECLK (4 px) - see beginDrag()
const TAP_MS=300,TAP_PX=12,HOLD_MS=350,HOLD_PX=14,DTAP_MS=450,DRAG_MS=250,DRAG_PX=8,NUDGE_PX=6;

const holdRing=document.createElement('div');
holdRing.className='hold';pad.appendChild(holdRing);

function padXY(e){const r=pad.getBoundingClientRect();return{x:e.clientX-r.left,y:e.clientY-r.top};}
function blip(id,x,y){
  let el=$('b'+id);
  if(!el){el=document.createElement('div');el.className='blip';el.id='b'+id;pad.appendChild(el);}
  el.style.transform='translate3d('+x+'px,'+y+'px,0)';
}
function unblip(id){const el=$('b'+id);if(el)el.remove();}
function spread(){const a=[...pts.values()];return a.length<2?0:Math.hypot(a[0].x-a[1].x,a[0].y-a[1].y);}
let GRAB_DROPPED=false;
function setGrab(on){
  grabLock=on;
  if(on&&!dragging){txBtn(1,1,1);dragging=true;}
  if(!on&&dragging){txBtn(1,0,1);dragging=false;}
  pad.classList.toggle('grab',on);
  ['btnGrab','btnGrab2','btnGrab3','btnGrab4'].forEach(id=>{const b=$(id);if(b)b.classList.toggle('on',on);});
  buzz(on?18:8);
  badge();   // the label is state, not something only a touch may refresh
}
// nudge: Windows fuses a click and an immediately following press into a double
// click when both land within SM_CXDOUBLECLK (4 px). On a title bar that arrives
// as WM_NCLBUTTONDBLCLK and maximises the window instead of grabbing it, so shift
// the pointer first and the two stay separate events.
function beginDrag(nudge){
  if(dragging)return;
  if(nudge)txMove(NUDGE_PX,0,0,0);
  txBtn(1,1,1);dragging=true;pad.classList.add('grab');buzz(22);badge();
}
function endDrag(){
  if(!dragging||grabLock)return;
  txBtn(1,0,1);dragging=false;pad.classList.remove('grab');badge();
}
function startHold(x,y){
  clearTimeout(holdTimer);
  holdRing.style.left=x+'px';holdRing.style.top=y+'px';
  holdRing.style.animationDuration=HOLD_MS+'ms';
  holdRing.classList.remove('go');void holdRing.offsetWidth;holdRing.classList.add('go');
  holdTimer=setTimeout(()=>{if(pts.size===1)beginDrag(false);holdRing.classList.remove('go');},HOLD_MS);
}
function cancelHold(){clearTimeout(holdTimer);holdTimer=0;holdRing.classList.remove('go');}

pad.addEventListener('pointerdown',e=>{
  pad.setPointerCapture(e.pointerId);
  const p=padXY(e);
  pts.set(e.pointerId,{x:p.x,y:p.y,x0:p.x,y0:p.y,t0:performance.now()});
  blip(e.pointerId,p.x,p.y);
  pad.classList.add('live');
  if(pts.size>maxPts)maxPts=pts.size;

  if(pts.size===1){
    stopMomentum();stopScrollMomentum();maxPts=1;fired=false;mode=1;primaryId=e.pointerId;
    startX=p.x;startY=p.y;lastT=performance.now();vx=vy=0;downPt=p;
    // A second contact soon after a tap is ambiguous: lift quickly and it is a
    // double click, move or keep holding and it is a drag. Wait and see, the way
    // a precision trackpad does - deciding immediately broke double click.
    if(performance.now()-lastTapAt<DTAP_MS){
      lastTapAt=-Infinity;dtapArmed=true;   // never 0: performance.now() starts there, and a page's first taps would pair up
      clearTimeout(holdTimer);
      holdTimer=setTimeout(()=>{
        if(pts.size===1&&dtapArmed){dtapArmed=false;beginDrag(true);}
      },DRAG_MS);
    }
    else startHold(p.x,p.y);
  }else{
    cancelHold();dtapArmed=false;
    // A gesture is starting, so nothing the pointer was doing may continue.
    stopMomentum();stopScrollMomentum();
    if(pts.size===2){mode=2;pinchBase=spread();pinchAcc=0;}
    else{
      mode=3;
      if(S.f3drag){fired=true;beginDrag(false);}   // macOS-style three finger drag
    }
  }
  badge();e.preventDefault();
},{passive:false});

function onMove(e){
  const p=pts.get(e.pointerId);if(!p)return;
  const l=padXY(e),dx=l.x-p.x,dy=l.y-p.y;
  p.x=l.x;p.y=l.y;blip(e.pointerId,l.x,l.y);
  const now=performance.now(),dt=Math.max(1,now-lastT);lastT=now;

  // maxPts, not pts.size: once two fingers have been down this contact belongs to
  // a gesture, and lifting one of them must not hand the last finger the pointer.
  // Real trackpads gate on contact count the same way - you take your hand off and
  // touch again to point. Without this, the tail of a two-finger scroll flicks the
  // cursor across the screen because the fingers never leave at the same instant.
  if(mode===1&&pts.size===1&&maxPts===1){
    if(Math.hypot(l.x-startX,l.y-startY)>HOLD_PX)cancelHold();
    // moving after the second tap settles it: this is a drag, not a double click
    if(dtapArmed&&Math.hypot(l.x-startX,l.y-startY)>DRAG_PX){
      dtapArmed=false;cancelHold();beginDrag(true);
    }
    const sp=Math.hypot(dx,dy)/dt;
    const g=S.sens*(1+S.acc*Math.min(sp,4));
    accX+=dx*g;accY+=dy*g;kick();
    vx=dx*g/dt;vy=dy*g/dt;
  }else if(mode===3&&S.f3drag){
    if(e.pointerId===primaryId){          // one finger's delta, not the sum of three
      const g=S.sens*(1+S.acc*Math.min(Math.hypot(dx,dy)/dt,4));
      accX+=dx*g;accY+=dy*g;kick();
    }
  }else if(mode===3&&S.f3app){
    // Windows draws the switcher while your fingers are still down and commits
    // when you lift. Deciding only on lift meant choosing a window blind.
    if(e.pointerId===primaryId){
      const sx=l.x-startX, sy=l.y-startY;
      if(!ASW.open&&Math.abs(sx)>44&&Math.abs(sx)>Math.abs(sy)){
        aswOpen();aswBaseX=l.x;aswBaseY=l.y;
      }
      if(ASW.open){
        while(l.x-aswBaseX>=ASW_STEP){aswBaseX+=ASW_STEP;aswStep(1);}
        while(aswBaseX-l.x>=ASW_STEP){aswBaseX-=ASW_STEP;aswStep(-1);}
        while(l.y-aswBaseY>=ASW_STEP){aswBaseY+=ASW_STEP;aswArrow('DOWN');}
        while(aswBaseY-l.y>=ASW_STEP){aswBaseY-=ASW_STEP;aswArrow('UP');}
      }
    }
  }else if(mode===2&&pts.size===2&&maxPts===2){
    const sp=spread();
    if(pinchBase>0&&Math.abs(sp-pinchBase)>26){
      pinchAcc+=sp-pinchBase;pinchBase=sp;
      if(Math.abs(pinchAcc)>32){send({cmd:'gesture',name:pinchAcc>0?'zoom_in':'zoom_out'});pinchAcc=0;buzz(6);}
    }else{
      const sy=dy*S.scr*(S.nat?1:-1), sx=dx*S.scr*(S.nat?-1:1);
      scrollPx+=sy;panPx+=sx;kick();
      svy=sy/dt;svx=sx/dt;
    }
  }
  e.preventDefault();
}
pad.addEventListener('pointerrawupdate' in window?'pointerrawupdate':'pointermove',onMove,{passive:false});
if('onpointerrawupdate' in window)pad.addEventListener('pointermove',e=>e.preventDefault(),{passive:false});

function onUp(e){
  const p=pts.get(e.pointerId);
  pts.delete(e.pointerId);unblip(e.pointerId);
  cancelHold();

  if(pts.size===0&&dragging&&!grabLock){endDrag();fired=true;}

  if(pts.size===0&&p&&!fired){
    const dt=performance.now()-p.t0, moved=Math.hypot(p.x-p.x0,p.y-p.y0);
    if(maxPts===3){
      // The switcher was already open and tracking, so lifting is the choice.
      if(ASW.open){fired=true;aswClose(true);}
      else{
        // This finger's own travel. Measuring the last finger to lift against the
        // first finger's starting point mixed two contacts that sit 80px apart,
        // so a straight three-finger swipe up came out as a sideways one.
        const sx=p.x-p.x0, sy=p.y-p.y0;
        if(Math.hypot(sx,sy)>52){
          fired=true;
          send({cmd:'gesture',name:Math.abs(sx)>Math.abs(sy)?(sx>0?'desktop_right':'desktop_left'):(sy<0?'task_view':'show_desktop')});
          buzz(14);
        }else if(dt<TAP_MS&&moved<14){fired=true;txBtn(4,2,1);}
      }
    }
    else if(maxPts===2){
      if(dt<300&&moved<14){fired=true;txBtn(2,2,1);buzz(10);}
      else scrollGlide();          // coast the scroll, never the pointer
    }
    else if(maxPts===1){
      // lifted quickly after a second tap and never moved: that is a double click
      if(dtapArmed&&dt<TAP_MS&&moved<TAP_PX){fired=true;txBtn(1,2,1);buzz(8);}
      else if(S.tap&&dt<TAP_MS&&moved<TAP_PX){fired=true;txBtn(1,2,1);lastTapAt=performance.now();}
      else glide();
    }
  }
  dtapArmed=false;
  // Alt is held while the switcher is up. If the last finger has gone and nothing
  // above committed it, close it here rather than leave the PC with Alt down.
  if(pts.size===0&&ASW.open)aswClose(true);

  if(pts.size===0){maxPts=0;mode=0;pad.classList.remove('live');}
  else if(dragging&&S.f3drag){
    // fingers come off one at a time - stay in drag until the last one lifts
    if(e.pointerId===primaryId)primaryId=pts.keys().next().value;
  }
  else if(pts.size===1)mode=1;
  else if(pts.size===2){mode=2;pinchBase=spread();}
  badge();e.preventDefault();
}
pad.addEventListener('pointerup',onUp,{passive:false});
pad.addEventListener('pointercancel',onUp,{passive:false});
pad.addEventListener('wheel',e=>{scrollPx+=(e.deltaY>0?1:-1)*24*S.scr*(S.nat?-1:1);kick();e.preventDefault();},{passive:false});
pad.addEventListener('contextmenu',e=>e.preventDefault());
// The browser must never act on a finger on the pad - above all, never zoom the
// page on a double tap. touch-action:none says so, but iOS Safari can lose it:
// its map of which areas handle their own touches goes stale once the page has
// scrolled, which is exactly the Screen tab, where the pad sits under the
// picture (reported there; the Trackpad tab, unscrolled, never showed it).
// Cancelling the touches themselves holds on every engine. The pad has already
// had its pointer events by now, and nothing in it needs a synthesized click.
['touchstart','touchend'].forEach(k=>pad.addEventListener(k,e=>{if(e.cancelable)e.preventDefault();},{passive:false}));
pad.addEventListener('dblclick',e=>e.preventDefault());

function badge(){
  $('padbadge').textContent=dragging?'grab':pts.size?pts.size+(pts.size>1?' fingers':' finger'):'';
}
function glide(){
  if(S.mom<=0||dragging||grabLock)return;
  if(maxPts!==1)return;            // never fling the pointer after a gesture
  if(Math.hypot(vx,vy)<.35)return;
  cancelAnimationFrame(momRAF);
  const step=()=>{
    vx*=S.mom;vy*=S.mom;
    if(Math.hypot(vx,vy)<.06){momRAF=0;return;}
    accX+=vx*16;accY+=vy*16;kick();
    momRAF=requestAnimationFrame(step);
  };
  momRAF=requestAnimationFrame(step);
}
function stopMomentum(){if(momRAF){cancelAnimationFrame(momRAF);momRAF=0;}vx=vy=0;}
// The same coasting a real trackpad gives a flicked scroll, on the scroll axis.
function scrollGlide(){
  if(S.mom<=0)return;
  if(Math.hypot(svx,svy)<.35)return;
  cancelAnimationFrame(scrollRAF);
  const step=()=>{
    svx*=S.mom;svy*=S.mom;
    if(Math.hypot(svx,svy)<.06){scrollRAF=0;return;}
    scrollPx+=svy*16;panPx+=svx*16;kick();
    scrollRAF=requestAnimationFrame(step);
  };
  scrollRAF=requestAnimationFrame(step);
}
function stopScrollMomentum(){if(scrollRAF){cancelAnimationFrame(scrollRAF);scrollRAF=0;}svx=svy=0;}

// Movement leaves from the finger's own event, not on the next frame: a page
// that is slow to redraw (an old phone changing what it shows) must never hold
// the pointer back, and nothing runs while nobody is touching. At most one write
// per 8 ms, the USB polling interval; what arrives in between goes on a timer.
const MOVE_MS=8;
let lastTx=-1e9,flushT=0;
function kick(){
  if(flushT)return;
  const wait=lastTx+MOVE_MS-performance.now();
  if(wait<=0)flush();else flushT=setTimeout(()=>{flushT=0;flush();},wait);
}
function flush(){
  let dx=Math.round(accX),dy=Math.round(accY);
  accX-=dx;accY-=dy;
  let w=0,p=0;
  if(Math.abs(scrollPx)>=24){w=Math.trunc(scrollPx/24);scrollPx-=w*24;}
  if(Math.abs(panPx)>=42){p=Math.trunc(panPx/42);panPx-=p*42;}
  if(dx||dy||w||p){txMove(clamp(dx,-2000,2000),clamp(dy,-2000,2000),clamp(w,-120,120),clamp(p,-120,120));lastTx=performance.now();}
}

// =====================================================================
//  fullscreen - explicit state machine, survives ESC / system exit / back
// =====================================================================
const FS={
  on:false,pushed:false,home:null,after:null,
  supported(){return !!(padwrap.requestFullscreen||padwrap.webkitRequestFullscreen);},
  enter(){
    if(this.on)return;
    this.on=true;
    // iOS Safari makes any -webkit-overflow-scrolling container a containing
    // block for position:fixed children, and an animating ancestor does the same
    // on every browser. Either one traps the pad inside main, underneath the
    // header. Reparenting to body is the only thing that cannot be defeated by
    // an ancestor, so the pad is moved rather than restyled.
    this.home=padwrap.parentNode;
    this.after=padwrap.nextSibling;
    document.body.appendChild(padwrap);
    padwrap.classList.add('fs');document.body.classList.add('fsmode');
    document.body.style.overflow='hidden';
    if(this.supported()){try{(padwrap.requestFullscreen||padwrap.webkitRequestFullscreen).call(padwrap);}catch(e){}}
    if(!this.pushed){try{history.pushState({fs:1},'');this.pushed=true;}catch(e){}}
    // Fullscreen hands the deck the whole screen, which is usually a different
    // tier. The observer only fires if the width changed, and on a wide page it
    // may not have, so ask for the rebuild directly.
    if($('kbd2'))buildKbdIn('kbd2');
    this.sync();
  },
  exit(fromPop){
    if(!this.on)return;
    this.on=false;padwrap.classList.remove('fs');document.body.classList.remove('fsmode');
    document.body.style.overflow='';
    if(this.home){this.home.insertBefore(padwrap,this.after||null);this.home=null;this.after=null;}
    if(document.fullscreenElement||document.webkitFullscreenElement){
      try{(document.exitFullscreen||document.webkitExitFullscreen).call(document);}catch(e){}
    }
    if(this.pushed&&!fromPop){try{history.back();}catch(e){}}
    this.pushed=false;
    if($('kbd2'))buildKbdIn('kbd2');
    this.sync();
  },
  toggle(){this.on?this.exit():this.enter();},
  sync(){
    const b=$('btnFs');
    b.innerHTML=ico(this.on?'min':'max');
    b.classList.toggle('on',this.on);
  }
};
// the browser can drop out of fullscreen without telling us (ESC, gesture)
['fullscreenchange','webkitfullscreenchange'].forEach(ev=>
  document.addEventListener(ev,()=>{
    const active=!!(document.fullscreenElement||document.webkitFullscreenElement);
    if(!active&&FS.on&&FS.supported())FS.exit();
  }));
window.addEventListener('popstate',()=>{if(FS.on)FS.exit(true);});
// Escape is what anyone on a desktop reaches for, and iOS Safari never enters
// real fullscreen, so its own gesture is not available either.
document.addEventListener('keydown',e=>{if(e.key==='Escape'&&FS.on)FS.exit();});
$('btnFs').onclick=()=>FS.toggle();
$('btnFsExitTop').onclick=()=>FS.exit();

// =====================================================================
//  keyboard deck - the pad card showing keys instead of the trackpad
// =====================================================================
// The dedicated Type tab is untouched. This is the same keyboard in the place
// your hand already is, so a click and the typing that follows it do not cost a
// trip across the app.
const DECK={
  on:false,
  set(on,quiet){
    if(on===this.on&&quiet)return;
    this.on=on;
    // Neither half may leave the host holding something down. Going to keys
    // drops a grabbed mouse button; coming back drops any latched modifier.
    if(on){
      if(grabLock)setGrab(false);
      endDrag();
      cancelHold();
      stopMomentum();
    }else{
      releaseAllHeld();
    }
    padwrap.classList.toggle('kb',on);
    // The deck has no width until it is shown, so the tier it was last built at
    // is stale the moment it appears. ResizeObserver only reports that a frame
    // later, which is one painted frame of the wrong layout - and at a narrow
    // width that means ANSI keys squeezed to 15px. Rebuild now instead.
    if(on&&$('kbd2'))buildKbdIn('kbd2');
    const b=$('btnDeck');
    b.innerHTML=ico(on?'cursor':'keyboard');
    b.setAttribute('aria-label',on?'Show trackpad':'Show keyboard');
    b.classList.toggle('on',on);
    if(!quiet){try{localStorage.setItem('deck',on?'1':'0');}catch(e){}}
  },
  toggle(){this.set(!this.on);buzz(this.on?14:8);}
};
$('btnDeck').onclick=()=>DECK.toggle();
$('pkSend').onclick=()=>doType(false,'pkText');
$('pkEnter').onclick=()=>doType(true,'pkText');
$('pkText').addEventListener('keydown',e=>{
  if(e.key==='Enter'){e.preventDefault();doType(true,'pkText');}
});

// =====================================================================
//  knobs
// =====================================================================
// Two behaviours, because only one of them is honest for volume:
//  endless - a rotary encoder, exactly like the volume knob on a keyboard.
//            It only ever sends up/down ticks, so it cannot drift out of sync
//            with the PC. No end stops, no assumed level. This is the default.
//  ranged  - 0..100 with end stops, for a knob where an absolute value is real.
const SWEEP=270, START=-135;
const RING={};
function tickRing(endless){
  const key=endless?'e':'r';
  if(RING[key])return RING[key];
  const n=endless?36:33, span=endless?360:SWEEP, from=endless?-90:135;
  const step=endless?span/n:span/(n-1);
  let s='';
  for(let i=0;i<n;i++){
    const a=(from+step*i)*Math.PI/180, c=Math.cos(a), y=Math.sin(a);
    s+='<line class="tk" x1="'+(50+42.5*c).toFixed(1)+'" y1="'+(50+42.5*y).toFixed(1)+
       '" x2="'+(50+47.5*c).toFixed(1)+'" y2="'+(50+47.5*y).toFixed(1)+'"/>';
  }
  return RING[key]=s;
}
function renderKnobs(){
  const host=$('knobs');
  host.innerHTML=CFG.knobs.map((k,i)=>{
    const endless=(k.mode||'endless')==='endless';
    return '<div class="knob"><button class="edit" data-kedit="'+i+'">'+ico('edit','ic-sm')+'</button>'+
    '<div class="dial" data-knob="'+i+'">'+
      '<div class="glow"></div>'+
      '<svg class="tks" viewBox="0 0 100 100">'+tickRing(endless)+'</svg>'+
      '<div class="cap"></div>'+
      '<div class="ptr" id="kp'+i+'"><i></i></div>'+
      '<div class="kv"><em id="kt'+i+'"></em></div>'+
      (endless?'':'<span class="mn">MIN</span><span class="mx">MAX</span>')+
    '</div><div class="kn">'+ico(k.i,'ic-sm')+'<span>'+esc(k.n)+'</span></div></div>';
  }).join('')+
    '<button class="knob" id="knobAdd" style="justify-content:center;color:var(--fg3)">'+
    ico('plus','ic-lg')+'<div class="kn">New knob</div></button>';

  host.querySelectorAll('[data-knob]').forEach(el=>bindKnob(el,+el.dataset.knob));
  host.querySelectorAll('[data-kedit]').forEach(b=>b.onclick=e=>{e.stopPropagation();knobEditor(+b.dataset.kedit);});
  const add=$('knobAdd');if(add)add.onclick=()=>knobEditor(-1);
  CFG.knobs.forEach((k,i)=>paintKnob(i,(k.mode||'endless')==='endless'?0:(k.pos===undefined?.5:k.pos)));
}
// endless: ang is absolute degrees, a lit cluster follows the indicator round.
// ranged:  ang is 0..1 of the sweep, lit from MIN up to the indicator.
function paintKnob(i,ang){
  const k=CFG.knobs[i], endless=(k.mode||'endless')==='endless';
  const p=$('kp'+i);if(!p)return;
  p.style.transform='rotate('+(endless?ang:START+SWEEP*ang)+'deg)';
  const tks=p.parentElement.querySelectorAll('.tk');
  if(endless){
    const n=tks.length, at=((Math.round(ang/(360/n))%n)+n)%n;
    for(let t=0;t<n;t++){
      let d=Math.abs(t-at);if(d>n/2)d=n-d;
      const on=d<=2;
      if(on!==tks[t].classList.contains('on'))tks[t].classList.toggle('on',on);
    }
  }else{
    const lit=Math.round(ang*(tks.length-1));
    for(let t=0;t<tks.length;t++){
      const on=t<=lit;
      if(on!==tks[t].classList.contains('on'))tks[t].classList.toggle('on',on);
    }
  }
}
function bindKnob(el,idx){
  const k=CFG.knobs[idx];
  const endless=(k.mode||'endless')==='endless';
  let active=false,lastAng=0,acc=0,steps=0,fade=0,press=0,moved=false;
  let ang=endless?0:(k.pos===undefined?.5:k.pos);
  // The centre is measured when the finger lands, not on every move: the knob
  // turning restyles it, and measuring then made a slow phone recalculate.
  let kcx=0,kcy=0;
  const centre=()=>{const r=el.getBoundingClientRect();kcx=r.left+r.width/2;kcy=r.top+r.height/2;};
  const angOf=e=>Math.atan2(e.clientY-kcy,e.clientX-kcx)*180/Math.PI;
  const show=t=>{const n=$('kt'+idx);if(n)n.textContent=t;};

  el.addEventListener('pointerdown',e=>{
    active=true;moved=false;el.classList.add('act');el.setPointerCapture(e.pointerId);
    centre();lastAng=angOf(e);clearTimeout(fade);
    // press and hold without turning = mute, the way a real volume knob clicks in
    press=setTimeout(()=>{if(!moved&&k.t==='media'){toggleMute();show('mute');buzz(24);}},450);
    e.preventDefault();
  },{passive:false});

  el.addEventListener('pointermove',e=>{
    if(!active)return;
    const a=angOf(e);let d=a-lastAng;
    if(d>180)d-=360;if(d<-180)d+=360;
    lastAng=a;
    if(Math.abs(d)>1.5){moved=true;clearTimeout(press);}
    acc+=d;
    if(endless){ang+=d;}
    else{
      const before=ang;
      ang=clamp(ang+d/SWEEP,0,1);
      if(ang===before)acc=0;            // hit an end stop, stop sending
    }
    paintKnob(idx,ang);
    const st=k.step||14;
    while(Math.abs(acc)>=st){
      const dir=acc>0?1:-1;acc-=dir*st;steps+=dir;
      if(k.t==='media')txConsumer(dir>0?k.up:k.dn);
      else send({cmd:'press',keys:dir>0?k.up:k.dn});
      buzz(7);
      show(endless?((steps>0?'+':'')+steps):Math.round(ang*100)+'%');
    }
    e.preventDefault();
  },{passive:false});

  const stop=e=>{
    if(!active)return;
    active=false;el.classList.remove('act');clearTimeout(press);
    if(!endless)k.pos=ang;
    acc=0;
    clearTimeout(fade);
    fade=setTimeout(()=>{show('');steps=0;},1800);
    e.preventDefault();
  };
  el.addEventListener('pointerup',stop,{passive:false});
  el.addEventListener('pointercancel',stop,{passive:false});
}
const MEDIA_USAGES=[['Volume up',233],['Volume down',234],['Mute',226],['Next track',181],['Previous track',182],
  ['Brighter',111],['Dimmer',112],['Play / pause',205],['Stop',183]];
function knobEditor(idx){
  const isNew=idx<0;
  const k=isNew?{n:'New knob',i:'knob',t:'media',up:233,dn:234,step:14,mode:'endless'}:CFG.knobs[idx];
  const opt=(v,l,sel)=>'<option value="'+v+'"'+(sel?' selected':'')+'>'+esc(l)+'</option>';
  sheet(isNew?'New knob':'Edit knob',
    '<div class="fld"><label>Name</label><input id="kn_n" value="'+esc(k.n)+'"></div>'+
    '<div class="fld"><label>Icon</label><div class="icpick"><span class="icprev" id="kn_i_pv">'+ico(k.i||'bolt')+'</span>'+
      '<select id="kn_i">'+iconOpts(k.i)+'</select></div></div>'+
    '<div class="fld"><label>Action type</label><select id="kn_t">'+
      opt('media','Media key',k.t==='media')+opt('key','Keyboard combo',k.t==='key')+'</select></div>'+
    '<div class="fld"><label>Turn right</label><select id="kn_up_m">'+
      MEDIA_USAGES.map(m=>opt(m[1],m[0],m[1]==k.up)).join('')+'</select>'+
      '<input id="kn_up_k" style="margin-top:8px" placeholder="e.g. '+(OS==='mac'?'GUI+PLUS':'CTRL+PLUS')+'" value="'+(k.t==='key'?esc(k.up):'')+'"></div>'+
    '<div class="fld"><label>Turn left</label><select id="kn_dn_m">'+
      MEDIA_USAGES.map(m=>opt(m[1],m[0],m[1]==k.dn)).join('')+'</select>'+
      '<input id="kn_dn_k" style="margin-top:8px" placeholder="e.g. '+(OS==='mac'?'GUI+MINUS':'CTRL+MINUS')+'" value="'+(k.t==='key'?esc(k.dn):'')+'"></div>'+
    '<div class="fld"><label>Behaviour</label><select id="kn_m">'+
      opt('endless','Endless - like a keyboard volume knob',(k.mode||'endless')==='endless')+
      opt('ranged','Ranged 0 to 100 with end stops',k.mode==='ranged')+'</select>'+
      '<p class="hint" style="margin-top:6px">Endless only sends up and down ticks, so it can never drift out of step with the PC. Ranged shows a level, but the board cannot read the PC back, so it is only what you set here.</p></div>'+
    '<div class="fld"><label>Degrees per step (<span id="kn_sv">'+(k.step||14)+'</span>)</label>'+
      '<input type="range" id="kn_s" min="5" max="40" step="1" value="'+(k.step||14)+'"></div>'+
    '<div class="row" style="margin-top:14px">'+
      (isNew?'':'<button class="btn sm bad" id="kn_del">'+ico('trash','ic-sm')+'Delete</button>')+
      '<button class="btn ok" id="kn_ok">'+ico('check','ic-sm')+'Save</button></div>',
    ()=>{
      const syncType=()=>{
        const t=$('kn_t').value;
        $('kn_up_m').style.display=t==='media'?'':'none';
        $('kn_dn_m').style.display=t==='media'?'':'none';
        $('kn_up_k').style.display=t==='key'?'':'none';
        $('kn_dn_k').style.display=t==='key'?'':'none';
      };
      $('kn_t').onchange=syncType;syncType();
      $('kn_s').oninput=()=>{$('kn_sv').textContent=$('kn_s').value;};
      $('kn_ok').onclick=()=>{
        const t=$('kn_t').value;
        const o={n:$('kn_n').value||'Knob',i:$('kn_i').value,t:t,step:+$('kn_s').value,mode:$('kn_m').value,
          up:t==='media'?+$('kn_up_m').value:$('kn_up_k').value,
          dn:t==='media'?+$('kn_dn_m').value:$('kn_dn_k').value};
        if(isNew)CFG.knobs.push(o);else CFG.knobs[idx]=o;
        renderKnobs();saveCfg();closeSheet();
      };
      const del=$('kn_del');
      if(del)del.onclick=()=>{CFG.knobs.splice(idx,1);renderKnobs();saveCfg();closeSheet();};
    });
}

// =====================================================================
//  quick actions
// =====================================================================
const ICON_CHOICES=['bolt','mic','micoff','phone','phoneoff','monitor','vol','volx','sun','sundim',
  'lock','unlock','power','layers','present','search','home','copy','term','clock','knob','media',
  'command','keycap','appswitch','play','shield','cpu'];
// What each icon is called in the picker (docs/DESIGN_REVIEW.md rule 3: words, not internal ids).
const ICON_NAMES={bolt:'Lightning',mic:'Microphone',micoff:'Microphone off',phone:'Phone',phoneoff:'Hang up',monitor:'Screen',
  vol:'Volume',volx:'Mute',sun:'Brightness',sundim:'Dimmer',lock:'Lock',unlock:'Unlock',power:'Power',layers:'Windows',
  present:'Presentation',search:'Search',home:'Home',copy:'Copy',term:'Terminal',clock:'Clock',knob:'Knob',media:'Music',
  command:'Command key',keycap:'Key',appswitch:'App switcher',play:'Play',shield:'Shield',cpu:'Chip'};
// The picker with the chosen icon shown beside it, kept in step as it changes.
function iconOpts(cur){
  return ICON_CHOICES.map(n=>'<option value="'+n+'"'+(n===cur?' selected':'')+'>'+esc(ICON_NAMES[n]||n)+'</option>').join('');
}
function iconPickWire(id){const s=$(id);if(s)s.addEventListener('change',()=>{$(id+'_pv').innerHTML=ico(s.value);});}
// Edit mode, per card: a tile opens its editor (with Delete) instead of running.
// Seen live: a long press was the only way in, nothing said so, and nobody
// found it - so a person could not delete a macro or a tile at all.
const EDIT={snip:false,macro:false,quick:false};
const EDIT_HINT={
  snip:['Click a field on the computer, then tap a shortcut: it types the text, key by key - for forms that refuse paste. Stored on the board.',
        'Tap a shortcut to change or delete it. Tap the tick when you are done.'],
  macro:['Stored on the board, so every device that opens this dashboard sees the same macros.',
         'Tap a macro to change or delete it. Tap the tick when you are done.'],
  quick:['',
         'Tap an action to change or delete it. Tap the tick when you are done.']};
function paintEdit(k){
  const b=$({snip:'btnSnipEdit',macro:'btnMacroEdit',quick:'btnQuickEdit'}[k]);
  if(b){b.innerHTML=ico(EDIT[k]?'check':'edit');b.classList.toggle('on',EDIT[k]);b.setAttribute('aria-pressed',EDIT[k]?'true':'false');
    b.setAttribute('aria-label',(EDIT[k]?'Done editing ':'Edit ')+{snip:'text shortcuts',macro:'macros',quick:'quick actions'}[k]);}
  const h=$({snip:'snipHint',macro:'macroHint',quick:''}[k]);
  if(h)h.textContent=EDIT_HINT[k][EDIT[k]?1:0];
}
function toggleEdit(k){EDIT[k]=!EDIT[k];paintEdit(k);({snip:renderSnips,macro:renderMacros,quick:renderQuick}[k])();buzz(8);}
// No hold-to-edit anywhere: people rest a finger on a tile to scroll, and a
// hold that opened an editor (and once also ran the macro, and once closed
// again on the lift) got in their way. Editing is the Edit button only.
// Text shortcuts live in CFG.quick (t:'text') - stored with the layout - but are
// shown on the Keys tab, where a person looks for typing, not on Media.
function renderSnips(){
  const host=$('snipTiles');if(!host)return;
  const list=CFG.quick.map((q,i)=>[q,i]).filter(([q])=>q.t==='text');
  host.innerHTML=list.map(([q,i])=>
    '<button class="tile'+(EDIT.snip?' editing':'')+'" data-snip="'+i+'">'+ico(EDIT.snip?'edit':(q.i||'keycap'))+'<span>'+esc(q.n)+'</span></button>').join('')+
    (list.length?'':'<button class="tile tileadd" id="snipAdd">'+ico('plus')+'<span>Add a text shortcut</span></button>');
  // Empty: the Add tile is the one way in - no pencil with nothing to edit, no second "+" (DESIGN_REVIEW finding 9).
  $('btnSnipEdit').hidden=!list.length;$('btnSnipNew').hidden=!list.length;
  host.querySelectorAll('[data-snip]').forEach(b=>{
    const i=+b.dataset.snip;
    b.onclick=()=>{if(EDIT.snip)quickEditor(i,'text');else runQuick(CFG.quick[i],b);};
  });
  const a=$('snipAdd');if(a)a.onclick=()=>quickEditor(-1,'text');
  paintEdit('snip');
}
function renderQuick(){
  $('quickTiles').innerHTML=CFG.quick.map((q,i)=>q.t==='text'?'':
    '<button class="tile'+(EDIT.quick?' editing':'')+'" data-q="'+i+'">'+ico(EDIT.quick?'edit':q.i)+'<span>'+esc(q.n)+'</span></button>').join('')+
    '<button class="tile" id="quickAdd" style="color:var(--fg3)">'+ico('plus')+'<span>Add</span></button>';
  $('quickTiles').querySelectorAll('[data-q]').forEach(b=>{
    const i=+b.dataset.q;
    if(CFG.quick[i]&&CFG.quick[i].tog)b.classList.add('cy');
    b.onclick=()=>{if(EDIT.quick)quickEditor(i);else runQuick(CFG.quick[i],b);};
  });
  $('quickAdd').onclick=()=>quickEditor(-1);
  paintEdit('quick');
  renderSnips();
}
function runQuick(q,el){
  if(!q)return;
  if(q.t==='key')send({cmd:'press',keys:q.v});
  else if(q.t==='media')send({cmd:'media',key:q.v});
  else if(q.t==='gesture')send({cmd:'gesture',name:q.v});
  else if(q.t==='cmd')send({cmd:q.v});
  // Text typed into whatever field has the focus - for a form that refuses
  // paste and Tab: click the field, tap the tile.
  else if(q.t==='text')send({cmd:'type',text:q.v});
  buzz(10);
  if(el){
    el.classList.remove('flash');void el.offsetWidth;el.classList.add('flash');
    if(q.tog)el.classList.toggle('act');   // latched: what we believe we set
  }
}
// The board cannot read the PC back, so mute is tracked as intent. Tap again to undo.
let muted=false;
function toggleMute(){
  muted=!muted;
  txConsumer(226);
  document.querySelectorAll('[data-md="mute"]').forEach(b=>b.classList.toggle('act',muted));
  return muted;
}
// Suggestions shown in the quick-action editor, tuned to the computer: a Mac gets
// Cmd-based mute/screenshot/Spotlight, a PC gets the Windows set.
function keyPresets(){
  return OS==='mac'
    ? ['GUI+SHIFT+M','GUI+SHIFT+4','GUI+SHIFT+5','GUI+SPACE','CTRL+UP','GUI+H','GUI+M','GUI+W','F10','F11','CTRL+GUI+Q','GUI+Q']
    : ['CTRL+SHIFT+M','ALT+A','CTRL+D','F4','F7','F10','F11','GUI+P','GUI+SHIFT+S','GUI+L','CTRL+SHIFT+S','CTRL+SHIFT+H'];
}
function quickEditor(idx,mode){
  const isNew=idx<0;
  const q=isNew?(mode==='text'?{n:'',i:'keycap',t:'text',v:''}:{n:'New action',i:'bolt',t:'key',v:'F1'}):CFG.quick[idx];
  if(mode==='text'||q.t==='text')return textEditor(idx,q);
  const opt=(v,l,sel)=>'<option value="'+v+'"'+(sel?' selected':'')+'>'+esc(l)+'</option>';
  sheet(isNew?'New action':'Edit action',
    '<div class="fld"><label>Label</label><input id="q_n" value="'+esc(q.n)+'"></div>'+
    '<div class="fld"><label>Icon</label><div class="icpick"><span class="icprev" id="q_i_pv">'+ico(q.i||'bolt')+'</span>'+
      '<select id="q_i">'+iconOpts(q.i)+'</select></div></div>'+
    '<div class="fld"><label>Type</label><select id="q_t">'+
      opt('key','Keyboard combo',q.t==='key')+opt('media','Media key',q.t==='media')+
      opt('gesture','Gesture',q.t==='gesture')+opt('cmd','Board command',q.t==='cmd')+'</select></div>'+
    '<div class="fld"><label>Value</label><input id="q_v" list="q_presets" value="'+esc(q.v)+'">'+
      '<datalist id="q_presets">'+keyPresets().map(k=>'<option value="'+k+'">').join('')+'</datalist></div>'+
    '<p class="hint">Mic mute and call keys vary by laptop and app. '+(OS==='mac'
      ?'Teams on a Mac uses Cmd+Shift+M, Zoom uses Cmd+Shift+A'
      :'Teams uses CTRL+SHIFT+M, Zoom uses ALT+A')+', and many laptops map them to an F-key.</p>'+
    '<div class="row" style="margin-top:14px">'+
      (isNew?'':'<button class="btn sm bad" id="q_del">'+ico('trash','ic-sm')+'Delete</button>')+
      '<button class="btn sm" id="q_test">Test</button>'+
      '<button class="btn ok" id="q_ok">'+ico('check','ic-sm')+'Save</button></div>',
    ()=>{
      const read=()=>({n:$('q_n').value||'Action',i:$('q_i').value,t:$('q_t').value,v:$('q_v').value});
      $('q_test').onclick=()=>runQuick(read());
      $('q_ok').onclick=()=>{
        const o=read();
        if(isNew)CFG.quick.push(o);else CFG.quick[idx]=o;
        renderQuick();saveCfg();closeSheet();
      };
      const del=$('q_del');
      if(del)del.onclick=()=>{CFG.quick.splice(idx,1);renderQuick();saveCfg();closeSheet();};
    });
}

// A text shortcut: a label and the text it types. Saving re-checks that it fits
// the board's layout before the tile is shown, so a tile never appears that the
// board refused.
function textEditor(idx,q){
  const isNew=idx<0;
  sheet(isNew?'New text shortcut':'Edit text shortcut',
    '<div class="fld"><label>Label</label><input id="s_n" value="'+esc(q.n)+'" placeholder="Shown on the tile"></div>'+
    '<div class="fld"><label>Text it types</label><input id="s_v" value="'+esc(q.v)+'" autocomplete="off" autocapitalize="off" spellcheck="false"></div>'+
    '<p class="hint">Not for passwords: anyone with this board\'s USB cable can read a shortcut back. Use the vault for those.</p>'+
    '<div class="row" style="margin-top:14px">'+
      (isNew?'':'<button class="btn sm bad" id="s_del">'+ico('trash','ic-sm')+'Delete</button>')+
      '<button class="btn sm" id="s_test">Test</button>'+
      '<button class="btn ok" id="s_ok">'+ico('check','ic-sm')+'Save</button></div>',
    ()=>{
      const read=()=>({n:$('s_n').value.trim()||$('s_v').value.trim().slice(0,16)||'Text',i:'keycap',t:'text',v:$('s_v').value});
      $('s_test').onclick=()=>{const o=read();if(!o.v)return toast('Nothing to type','bad');runQuick(o);};
      $('s_ok').onclick=()=>{
        const o=read();if(!o.v)return toast('Nothing to type','bad');
        if(isNew)CFG.quick.push(o);else CFG.quick[idx]=o;
        renderQuick();saveCfg();closeSheet();
      };
      const del=$('s_del');
      if(del)del.onclick=()=>{CFG.quick.splice(idx,1);renderQuick();saveCfg();closeSheet();};
    });
}
$('btnSnipNew').onclick=()=>quickEditor(-1,'text');
$('btnSnipEdit').onclick=()=>toggleEdit('snip');
$('btnQuickEdit').onclick=()=>toggleEdit('quick');
$('btnMacroEdit').onclick=()=>toggleEdit('macro');

// =====================================================================
//  gamepad
// =====================================================================
const GP={lx:0,ly:0,rx:0,ry:0,hat:0,btns:0,dirty:false,enabled:false};
function bindStick(el,axis){
  const cap=el.querySelector('.cap');
  let on=false,r=0;
  const set=(dx,dy)=>{
    cap.style.transform='translate3d('+dx+'px,'+dy+'px,0)';
    const nx=Math.round(clamp(dx/r,-1,1)*127), ny=Math.round(clamp(dy/r,-1,1)*127);
    if(axis==='l'){GP.lx=nx;GP.ly=ny;}else{GP.rx=nx;GP.ry=ny;}
    GP.dirty=true;gpKick();
  };
  // Measured once when the finger lands - the stick does not move while held,
  // and measuring on every move made a slow phone restyle each time (the cap
  // had just moved).
  let cx=0,cy=0;
  el.addEventListener('pointerdown',e=>{
    on=true;el.classList.add('act');el.setPointerCapture(e.pointerId);
    const b=el.getBoundingClientRect();r=b.width*0.27;cx=b.left+b.width/2;cy=b.top+b.height/2;
    move(e);e.preventDefault();
  },{passive:false});
  const move=e=>{
    let dx=e.clientX-cx, dy=e.clientY-cy;
    const d=Math.hypot(dx,dy);
    if(d>r){dx=dx/d*r;dy=dy/d*r;}
    set(dx,dy);
  };
  el.addEventListener('pointermove',e=>{if(on){move(e);e.preventDefault();}},{passive:false});
  const up=e=>{
    if(!on)return;on=false;el.classList.remove('act');
    cap.style.transform='translate3d(0,0,0)';set(0,0);buzz(6);e.preventDefault();
  };
  el.addEventListener('pointerup',up,{passive:false});
  el.addEventListener('pointercancel',up,{passive:false});
}
// Like the trackpad: the state leaves from the touch itself, at most every 8 ms,
// and nothing runs while the gamepad is not being used. (Sent once a frame, a
// button pressed and let go within one frame never reached the computer.)
const GP_MS=8;
let gpLast=-1e9,gpT=0;
function gpKick(){
  if(gpT)return;
  const wait=gpLast+GP_MS-performance.now();
  if(wait<=0)gpFlush();else gpT=setTimeout(()=>{gpT=0;gpFlush();},wait);
}
function gpFlush(){
  if(GP.dirty&&GP.enabled){txGamepad(GP.lx,GP.ly,GP.rx,GP.ry,GP.hat,GP.btns);GP.dirty=false;gpLast=performance.now();}
}
function bindGpButtons(){
  document.querySelectorAll('[data-gb]').forEach(b=>{
    const bit=1<<(+b.dataset.gb);
    const dn=e=>{GP.btns|=bit;GP.dirty=true;gpKick();b.classList.add('on');buzz(6);e.preventDefault();};
    const up=e=>{GP.btns&=~bit;GP.dirty=true;gpKick();b.classList.remove('on');e.preventDefault();};
    b.addEventListener('pointerdown',dn,{passive:false});
    b.addEventListener('pointerup',up,{passive:false});
    b.addEventListener('pointercancel',up,{passive:false});
    b.addEventListener('pointerleave',up,{passive:false});
  });
  document.querySelectorAll('[data-hat]').forEach(b=>{
    const v=+b.dataset.hat;
    const dn=e=>{GP.hat=v;GP.dirty=true;gpKick();b.classList.add('on');buzz(6);e.preventDefault();};
    const up=e=>{GP.hat=0;GP.dirty=true;gpKick();b.classList.remove('on');e.preventDefault();};
    b.addEventListener('pointerdown',dn,{passive:false});
    b.addEventListener('pointerup',up,{passive:false});
    b.addEventListener('pointercancel',up,{passive:false});
    b.addEventListener('pointerleave',up,{passive:false});
  });
}
function gpSync(){
  document.body.classList.toggle('gpon',!!GP.enabled);   // the phone's tab bar shows Gamepad only while it is on
  const c=$('gpCard');
  c.classList.toggle('gpoff',!GP.enabled);
  let msg=c.querySelector('.gpmsg');
  if(!GP.enabled){
    if(!msg){
      msg=document.createElement('div');msg.className='gpmsg';
      // No wrapper div: .gpmsg is the flex column itself, so the icon, the text
      // and the button share one centre line.
      msg.innerHTML=ico('gamepad','ic-lg')+
        '<p class="hint" style="margin:0;max-width:280px">The controller is a second USB device, off by default so it does not clutter the host. Turning it on reboots the board. <b>This tab is beta and not fully tested yet.</b></p>'+
        '<button class="btn pri" id="gpEnable">Enable controller</button>';
      c.appendChild(msg);
      msg.querySelector('#gpEnable').onclick=()=>{
        send({cmd:'gamepad_enable',on:true,reboot:true});
        bootStart('Adding the controller device.');
      };
    }
  }else if(msg)msg.remove();
  $('btnGpToggle').classList.toggle('on',GP.enabled);
}
$('btnGpToggle').onclick=()=>{
  if(!confirm((GP.enabled?'Disable':'Enable')+' the controller? The board reboots.'))return;
  send({cmd:'gamepad_enable',on:!GP.enabled,reboot:true});
  bootStart((GP.enabled?'Removing':'Adding')+' the controller device.');
};

// =====================================================================
//  keyboard
// =====================================================================
//  keyboard layouts
// =====================================================================
// A physical keyboard does not shrink its keys as the board gets smaller - it
// drops whole blocks. A 60% has no arrows, a 65% adds them, a 75% adds the
// function row, a TKL adds the navigation cluster and a full-size adds the
// numpad. This grows the same way, so a wide screen gets *more keys* rather
// than the same few keys stretched across it.
//
// Every key is [label, name, width, class]. Width is in quarter-units, so 4 is
// one key. A null name is dead space, which real keyboards have and which is
// what makes the function row and the arrow cluster read correctly.
//
// ANSI is exactly 15u wide, so the main block is a 60 column grid and 1u is 4
// columns. Every real key width is then a whole number of columns: 1.25u = 5,
// 1.5u = 6, 1.75u = 7, 2u = 8, 2.25u = 9, 2.75u = 11, 6.25u = 25. That is what
// lets the rows be authentic instead of approximated.
//
// Labels are raw HTML because several are inline SVG, so any symbol that means
// something in HTML is pre-escaped here rather than at render time.
const ANSI_COLS=60;
const GAP=w=>[null,null,w];

// Esc + three groups of four, TKL spacing: 1u + 1u gap + 4u + .5u + 4u + .5u + 4u.
const ANSI_FN=[
 ['Esc','ESC',4],GAP(4),
 ['F1','F1',4],['F2','F2',4],['F3','F3',4],['F4','F4',4],GAP(2),
 ['F5','F5',4],['F6','F6',4],['F7','F7',4],['F8','F8',4],GAP(2),
 ['F9','F9',4],['F10','F10',4],['F11','F11',4],['F12','F12',4]
];
const ANSI_MAIN=[
 [['`','`',4],['1','1',4],['2','2',4],['3','3',4],['4','4',4],['5','5',4],['6','6',4],['7','7',4],['8','8',4],['9','9',4],['0','0',4],['-','-',4],['=','=',4],[ico('bksp','ic-sm'),'BACKSPACE',8]],
 [['Tab','TAB',6],['Q','q',4],['W','w',4],['E','e',4],['R','r',4],['T','t',4],['Y','y',4],['U','u',4],['I','i',4],['O','o',4],['P','p',4],['[','[',4],[']',']',4],['\\','\\',6]],
 [['\u21ea','CAPSLOCK',7],['A','a',4],['S','s',4],['D','d',4],['F','f',4],['G','g',4],['H','h',4],['J','j',4],['K','k',4],['L','l',4],[';',';',4],['&#39;',"'",4],[ico('enter','ic-sm'),'ENTER',9]],
 [['\u21e7','#SHIFT',9,'mod'],['Z','z',4],['X','x',4],['C','c',4],['V','v',4],['B','b',4],['N','n',4],['M','m',4],[',',',',4],['.','.',4],['/','/',4],['\u21e7','#SHIFT',11,'mod']],
 [['Ctrl','#CTRL',5,'mod'],['Win','#GUI',5,'mod'],['Alt','#ALT',5,'mod'],['Space','SPACE',25],['Alt','#ALT',5,'mod'],['Win','#GUI',5,'mod'],[ico('menukey','ic-sm'),'MENU',5],['Ctrl','#CTRL',5,'mod']]
];
// 65% right-hand column: the keys a compact layout reaches through its nav row,
// kept reachable here so moving up a tier never takes a key away. Six rows, to
// line up with the main block's function row plus five - and the row that pairs
// with the function row is the empty one, so hiding it in the deck costs no key.
const NAV_65=[
 [GAP(3)],
 [['Del','DELETE',1],['Home','HOME',1],['End','END',1]],
 [['Ins','INSERT',1],['PgUp','PAGEUP',1],['PgDn','PAGEDOWN',1]],
 [GAP(3)],
 [GAP(1),[ico('up','ic-sm'),'UP',1],GAP(1)],
 [[ico('left','ic-sm'),'LEFT',1],[ico('down','ic-sm'),'DOWN',1],[ico('right','ic-sm'),'RIGHT',1]]
];
// TKL right-hand block: the 3x2 navigation cluster above the same arrow T. Six
// rows, because its top row sits level with the function row exactly as it does
// on a real board - PrtSc above Ins, not beside the number row.
const NAV_TKL=[
 [['PrtSc','PRINTSCREEN',1],['ScrLk','SCROLLLOCK',1],['Pause','PAUSE',1]],
 [['Ins','INSERT',1],['Home','HOME',1],['PgUp','PAGEUP',1]],
 [['Del','DELETE',1],['End','END',1],['PgDn','PAGEDOWN',1]],
 [GAP(3)],
 [GAP(1),[ico('up','ic-sm'),'UP',1],GAP(1)],
 [[ico('left','ic-sm'),'LEFT',1],[ico('down','ic-sm'),'DOWN',1],[ico('right','ic-sm'),'RIGHT',1]]
];
// Numpad, placed explicitly because the tall Plus and Enter and the double
// width Zero cannot be expressed as a list of rows.
// [label, name, column, row, colSpan, rowSpan]
const NUMPAD=[
 ['Num','NUMLOCK',1,1],['/','KPSLASH',2,1],['*','KPSTAR',3,1],['-','KPMINUS',4,1],
 ['7','KP7',1,2],['8','KP8',2,2],['9','KP9',3,2],['+','KPPLUS',4,2,1,2],
 ['4','KP4',1,3],['5','KP5',2,3],['6','KP6',3,3],
 ['1','KP1',1,4],['2','KP2',2,4],['3','KP3',3,4],[ico('enter','ic-sm'),'KPENTER',4,4,1,2],
 ['0','KP0',1,5,2,1],['.','KPDOT',3,5]
];

// ---------------------------------------------------------------------
// Compact layout, for a phone held upright. Twelve columns, and the symbols
// live on a 123 layer because there is no room for them beside the letters.
// The slash still sits immediately left of the right Shift, and Up directly
// above Down, so the muscle memory matches the wider layouts.
const KROWS_ABC=[
 {fn:1,keys:[['Esc','ESC',1],['F1','F1',1],['F2','F2',1],['F3','F3',1],['F4','F4',1],['F5','F5',1],['F6','F6',1],['F7','F7',1],['F8','F8',1],['F9','F9',1],['F10','F10',1],['F11','F11',1],['F12','F12',1]]},
 {num:1,keys:[['1','1',1],['2','2',1],['3','3',1],['4','4',1],['5','5',1],['6','6',1],['7','7',1],['8','8',1],['9','9',1],['0','0',1],['-','-',1],[ico('bksp','ic-sm'),'BACKSPACE',1]]},
 {keys:[['Tab','TAB',1],['Q','q',1],['W','w',1],['E','e',1],['R','r',1],['T','t',1],['Y','y',1],['U','u',1],['I','i',1],['O','o',1],['P','p',1],['\\','\\',1]]},
 {keys:[['\u21ea','CAPSLOCK',1],['A','a',1],['S','s',1],['D','d',1],['F','f',1],['G','g',1],['H','h',1],['J','j',1],['K','k',1],['L','l',1],[';',';',1],[ico('enter','ic-sm'),'ENTER',1]]},
 {keys:[['\u21e7','#SHIFT',1,'mod'],['Z','z',1],['X','x',1],['C','c',1],['V','v',1],['B','b',1],['N','n',1],['M','m',1],['/','/',1],
        ['\u21e7','#SHIFT',1,'mod'],[ico('up','ic-sm'),'UP',1]]},
 {keys:[['123','@sym',1,'mod'],['Ctrl','#CTRL',1,'mod'],['Alt','#ALT',1,'mod'],['Win','#GUI',1,'mod'],['Space','SPACE',5],
        [ico('left','ic-sm'),'LEFT',1],[ico('down','ic-sm'),'DOWN',1],[ico('right','ic-sm'),'RIGHT',1]]},
 {nav:1,keys:[['Home','HOME',1],['End','END',1],['PgUp','PAGEUP',1],['PgDn','PAGEDOWN',1],['Del','DELETE',1]]}
];
// Copy, paste, undo and the app switcher are Command based on a Mac, so unlike
// every other key in the tables these cannot be baked in - they are appended to
// the nav row at build time, which buildKbd() reruns whenever the OS changes.
const NAV_COMBOS=()=>OS==='mac'
 ? [['\u2318C','GUI+C',1],['\u2318V','GUI+V',1],['\u2318Z','GUI+Z',1],['\u2318Tab','GUI+TAB',1]]
 : [['Ctrl+C','CTRL+C',1],['Ctrl+V','CTRL+V',1],['Ctrl+Z','CTRL+Z',1],['Alt+Tab','ALT+TAB',1]];
// Every printable ASCII symbol is reachable here. Nothing outside ASCII is
// offered, because the board types through a US HID map - a character it cannot
// represent would silently do nothing, which is worse than not showing it.
// Same twelve column geometry as the letter layer, so Backspace, Enter, the
// right Shift, the slash and the arrows never move under the thumb.
const KROWS_SYM=[
 {fn:1,keys:[['Esc','ESC',1],['F1','F1',1],['F2','F2',1],['F3','F3',1],['F4','F4',1],['F5','F5',1],['F6','F6',1],['F7','F7',1],['F8','F8',1],['F9','F9',1],['F10','F10',1],['F11','F11',1],['F12','F12',1]]},
 {num:1,keys:[['1','1',1],['2','2',1],['3','3',1],['4','4',1],['5','5',1],['6','6',1],['7','7',1],['8','8',1],['9','9',1],['0','0',1],['=','=',1],[ico('bksp','ic-sm'),'BACKSPACE',1]]},
 {keys:[['Tab','TAB',1],['!','!',1],['@','@',1],['#','#',1],['$','$',1],['%','%',1],['^','^',1],['&amp;','&',1],['*','*',1],['(','(',1],[')',')',1],['|','|',1]]},
 {keys:[['_','_',1],['+','+',1],['[','[',1],[']',']',1],['{','{',1],['}','}',1],['&lt;','<',1],['&gt;','>',1],['`','`',1],['~','~',1],[':',':',1],[ico('enter','ic-sm'),'ENTER',1]]},
 {keys:[[';',';',1],['&#39;',"'",1],['&quot;','"',1],[',',',',1],['.','.',1],['?','?',1],['-','-',1],['\\','\\',1],['/','/',1],
        ['\u21e7','#SHIFT',1,'mod'],[ico('up','ic-sm'),'UP',1]]},
 {keys:[['ABC','@abc',1,'mod'],['Ctrl','#CTRL',1,'mod'],['Alt','#ALT',1,'mod'],['Win','#GUI',1,'mod'],['Space','SPACE',5],
        [ico('left','ic-sm'),'LEFT',1],[ico('down','ic-sm'),'DOWN',1],[ico('right','ic-sm'),'RIGHT',1]]},
 {nav:1,keys:[['Home','HOME',1],['End','END',1],['PgUp','PAGEUP',1],['PgDn','PAGEDOWN',1],['Del','DELETE',1]]}
];

// Which layout the container is wide enough for. Measured on the keyboard, not
// the window, because the deck inside the trackpad card is far narrower than
// the page it sits on.
// ANSI needs 620px: from 500 it was measured cutting Esc and F10-F12 to "F..."
// and shrinking the side cluster's legends to 7px. Compact reaches every key.
const KB_TIERS=[['full',1300],['tkl',1010],['ansi',620],['compact',0]];
function kbTier(w){for(const t of KB_TIERS)if(w>=t[1])return t[0];return 'compact';}
let KLAYER='abc';
const mods=new Set();
const held=new Set();
function keyDown(k){if(held.has(k))return;held.add(k);txKey(k,1);}
function keyUp(k){if(!held.has(k))return;held.delete(k);txKey(k,0);}
// Anything still held has to be let go before the keys under the fingers change,
// or the host is left with a modifier down and no button to lift it.
function releaseAllHeld(){
  [...held].forEach(k=>keyUp(k));
  mods.clear();
  document.querySelectorAll('.kbd .mod.on').forEach(x=>x.classList.remove('on'));
}
// The same key exists on both keyboards, so a modifier latched on one has to
// light up on the other - they drive a single host, not one each.
function syncMods(){
  document.querySelectorAll('.kbd [data-k]').forEach(b=>{
    const raw=b.dataset.k;
    if(raw[0]!=='#')return;
    b.classList.toggle('on',mods.has(raw.slice(1)));
  });
}
// Built into any number of containers. KLAYER is shared deliberately: switching
// to symbols on the deck should not leave the Type tab on letters.
const KBDS=['kbd','kbd2'];
const kbTierOf={};          // hostId -> tier last rendered, so a resize is cheap

// A modifier's cap is relabelled per computer OS - Alt/Opt, Win/Cmd/Super - so a
// Mac user is not hunting for a key called Win. Everything else keeps the label
// baked into the row. The double quote has to be escaped for the attribute
// itself, not just for display, or data-k=""" truncates and that key silently
// stops working.
function kBtn(k){
  if(!k||k[1]===null)return '<span class="kgap" style="grid-column:span '+(k?k[2]:1)+'"></span>';
  return '<button class="'+(k[3]||'')+'" style="grid-column:span '+k[2]+'"'+
         ' data-k="'+esc(k[1]).replace(/"/g,'&quot;')+'">'+(modLabel(k[1])||k[0])+'</button>';
}
const kRow=(keys,cls)=>'<div class="krow'+(cls?' '+cls:'')+'">'+keys.map(kBtn).join('')+'</div>';

function kbBlocks(tier){
  if(tier==='compact'){
    const rows=KLAYER==='abc'?KROWS_ABC:KROWS_SYM;
    return '<div class="kblock kmain c12">'+
      rows.map(r=>kRow(r.nav?r.keys.concat(NAV_COMBOS()):r.keys,
                       r.fn?'fn':r.nav?'nav':r.num?'num':'')).join('')+'</div>';
  }
  // The function row is never optional above compact: Esc lives nowhere else, and
  // a tier that drops it would take a key away from a *wider* screen.
  let main='<div class="kblock kmain ansi">'+kRow(ANSI_FN,'fn');
  // The digits row is tagged rather than counted: a positional selector silently
  // moved onto the letters when the function row stopped being the first child.
  main+=ANSI_MAIN.map((r,i)=>kRow(r,i===0?'num':'')).join('')+'</div>';

  // The right-hand column always ends with the arrow T, so its bottom row lines
  // up with the main block's bottom row however many clusters sit above it.
  // Its top row is tagged fn for the same reason the numpad's spacer is: the
  // deck hides the function row, and a block that keeps six rows while the main
  // block shows five divides the same height differently and stops lining up.
  const tkl=(tier==='tkl'||tier==='full');
  const right='<div class="kblock kside c3">'+
    (tkl?NAV_TKL:NAV_65).map((r,i)=>kRow(r,i===0?'fn':'')).join('')+'</div>';

  let num='';
  if(tier==='full'){
    num='<div class="kblock knum">'+kRow([GAP(4)],'fn')+'<div class="kpad">'+
      NUMPAD.map(k=>'<button style="grid-column:'+k[2]+(k[4]?' / span '+k[4]:'')+
        ';grid-row:'+k[3]+(k[5]?' / span '+k[5]:'')+'"'+
        ' data-k="'+esc(k[1]).replace(/"/g,'&quot;')+'">'+k[0]+'</button>').join('')+
      '</div></div>';
  }
  return main+right+num;
}

function kbTierFor(host){
  const w=host.clientWidth||host.getBoundingClientRect().width;
  let t=kbTier(w);
  // The deck is locked to the trackpad card's height, so in a card it cannot
  // afford a function row or a nav cluster however wide the page is. Fullscreen
  // is the exception: there it has the whole screen, and capping it would be the
  // "big screen, few keys" problem this tiering exists to remove.
  const pw=document.getElementById('padwrap');
  const fs=pw&&pw.classList.contains('fs');
  if(host.id==='kbd2'&&t!=='compact'&&!fs)t='ansi';
  return t;
}

function buildKbd(){KBDS.forEach(id=>{if($(id))buildKbdIn(id);});}

// Re-render only when the tier actually changes. A resize that does not cross a
// threshold costs one width read, which matters because rebuilding drops every
// listener and would fight a key held down at the time.
function kbWatch(){
  if(!window.ResizeObserver)return;
  KBDS.forEach(id=>{
    const h=$(id); if(!h||h._kro)return;
    h._kro=new ResizeObserver(()=>{ if(kbTierFor(h)!==kbTierOf[id])buildKbdIn(id); });
    h._kro.observe(h);
  });
}

function buildKbdIn(hostId){
  const host=$(hostId);
  const tier=kbTierFor(host);
  kbTierOf[hostId]=tier;
  host.className='kbd t-'+tier;
  host.innerHTML=kbBlocks(tier);

  // Real down/up per key rather than a click, so two fingers can chord: hold Alt
  // with one and strike Tab with another, exactly like a physical keyboard.
  // A quick tap on a modifier still latches it, for one-handed use.
  host.querySelectorAll('[data-k]').forEach(b=>{
    const raw=b.dataset.k;
    // Layer switches are not keys - they must not send anything to the host.
    if(raw[0]==='@'){
      b.onclick=()=>{releaseAllHeld();KLAYER=raw.slice(1);buildKbd();buzz(8);};
      return;
    }
    const isMod=raw[0]==='#', key=isMod?raw.slice(1):raw;
    let t0=0,usedWith=false,dropped=false;

    b.addEventListener('pointerdown',e=>{
      b.setPointerCapture(e.pointerId);
      t0=performance.now();usedWith=false;dropped=false;
      if(isMod&&mods.has(key)){          // tap a latched modifier again to drop it
        dropped=true;                    // and the lift that follows must not latch it again
        mods.delete(key);keyUp(key);b.classList.remove('dn');syncMods();buzz(5);e.preventDefault();return;
      }
      if(!isMod)mods.forEach(()=>{usedWith=true;});
      keyDown(key);b.classList.add('dn');buzz(isMod?5:8);
      e.preventDefault();
    },{passive:false});

    const up=e=>{
      b.classList.remove('dn');
      if(dropped){dropped=false;e.preventDefault();return;}
      if(isMod){
        // short tap with nothing struck while held -> latch it for the next key
        if(performance.now()-t0<350&&!usedWith){mods.add(key);}
        else{mods.delete(key);keyUp(key);}
        syncMods();
      }else{
        keyUp(key);
        mods.forEach(m=>{keyUp(m);});          // latched modifiers fire once
        mods.clear();
        syncMods();
      }
      e.preventDefault();
    };
    b.addEventListener('pointerup',up,{passive:false});
    b.addEventListener('pointercancel',up,{passive:false});
  });
  // A rebuild across a tier change throws away the old caps, so the latched
  // modifiers have to be re-lit on the new ones.
  syncMods();
}

// =====================================================================
//  shortcuts
// =====================================================================
// Columns are [label, macOS, Windows, Linux]. An empty column means that OS has
// no equivalent and the row is hidden for it rather than faked.
//
// Every combo here resolves to a real HID key. pressKeyCombo() upper-cases the
// string, splits on '+', looks each token up in mapKeyName(), and falls back to
// pressing a single character. So GUI+. and CTRL+- work, but a literal '+' can
// never appear as a token - that is why PLUS and EQUALS exist as names.
const SC=[
['Essentials','copy',[
['Copy','GUI+C','CTRL+C','CTRL+C'],
['Cut','GUI+X','CTRL+X','CTRL+X'],
['Paste','GUI+V','CTRL+V','CTRL+V'],
['Paste without formatting','GUI+ALT+SHIFT+V','CTRL+SHIFT+V','CTRL+SHIFT+V'],
['Undo','GUI+Z','CTRL+Z','CTRL+Z'],
['Redo','GUI+SHIFT+Z','CTRL+Y','CTRL+SHIFT+Z'],
['Select all','GUI+A','CTRL+A','CTRL+A'],
['Save','GUI+S','CTRL+S','CTRL+S'],
['Save as','GUI+SHIFT+S','CTRL+SHIFT+S','CTRL+SHIFT+S'],
['New','GUI+N','CTRL+N','CTRL+N'],
['Open','GUI+O','CTRL+O','CTRL+O'],
['Print','GUI+P','CTRL+P','CTRL+P'],
['Find','GUI+F','CTRL+F','CTRL+F'],
['Find next','GUI+G','F3','CTRL+G'],
['Find previous','GUI+SHIFT+G','SHIFT+F3','CTRL+SHIFT+G'],
['Replace','GUI+ALT+F','CTRL+H','CTRL+H'],
['Close window','GUI+W','CTRL+W','CTRL+W'],
['Quit application','GUI+Q','ALT+F4','CTRL+Q'],
['Preferences','GUI+,','CTRL+,','CTRL+,'],
['Bold','GUI+B','CTRL+B','CTRL+B'],
['Italic','GUI+I','CTRL+I','CTRL+I'],
['Underline','GUI+U','CTRL+U','CTRL+U']
]],
['Moving and selecting text','keyboard',[
['Word left','ALT+LEFT','CTRL+LEFT','CTRL+LEFT'],
['Word right','ALT+RIGHT','CTRL+RIGHT','CTRL+RIGHT'],
['Start of line','GUI+LEFT','HOME','HOME'],
['End of line','GUI+RIGHT','END','END'],
['Start of document','GUI+UP','CTRL+HOME','CTRL+HOME'],
['End of document','GUI+DOWN','CTRL+END','CTRL+END'],
['Select word left','ALT+SHIFT+LEFT','CTRL+SHIFT+LEFT','CTRL+SHIFT+LEFT'],
['Select word right','ALT+SHIFT+RIGHT','CTRL+SHIFT+RIGHT','CTRL+SHIFT+RIGHT'],
['Select to start of line','GUI+SHIFT+LEFT','SHIFT+HOME','SHIFT+HOME'],
['Select to end of line','GUI+SHIFT+RIGHT','SHIFT+END','SHIFT+END'],
['Select to start of document','GUI+SHIFT+UP','CTRL+SHIFT+HOME','CTRL+SHIFT+HOME'],
['Select to end of document','GUI+SHIFT+DOWN','CTRL+SHIFT+END','CTRL+SHIFT+END'],
['Delete word left','ALT+BACKSPACE','CTRL+BACKSPACE','CTRL+BACKSPACE'],
['Delete word right','ALT+DELETE','CTRL+DELETE','CTRL+DELETE'],
['Delete to start of line','GUI+BACKSPACE','',''],
['Page up','PAGEUP','PAGEUP','PAGEUP'],
['Page down','PAGEDOWN','PAGEDOWN','PAGEDOWN']
]],
['Windows and desktops','appswitch',[
['Switch app','GUI+TAB','ALT+TAB','ALT+TAB'],
['Switch app backwards','GUI+SHIFT+TAB','ALT+SHIFT+TAB','ALT+SHIFT+TAB'],
['Next window in this app','GUI+`','','GUI+`'],
['Mission Control / Task view','CTRL+UP','GUI+TAB','GUI'],
['Application windows','CTRL+DOWN','',''],
['Show desktop','F11','GUI+D','GUI+D'],
['Minimise window','GUI+M','GUI+DOWN','GUI+H'],
['Maximise / full screen','CTRL+GUI+F','GUI+UP','GUI+UP'],
['Snap window left','','GUI+LEFT','GUI+LEFT'],
['Snap window right','','GUI+RIGHT','GUI+RIGHT'],
['Next desktop','CTRL+RIGHT','CTRL+GUI+RIGHT','GUI+PAGEDOWN'],
['Previous desktop','CTRL+LEFT','CTRL+GUI+LEFT','GUI+PAGEUP'],
['New desktop','','CTRL+GUI+D',''],
['Close desktop','','CTRL+GUI+F4',''],
['Close the active window','GUI+W','ALT+F4','ALT+F4'],
['Hide this app','GUI+H','',''],
['Hide other apps','GUI+ALT+H','',''],
['Minimise all windows','GUI+ALT+M','GUI+M',''],
['Restore minimised windows','','GUI+SHIFT+M',''],
['Minimise all but this window','','GUI+HOME',''],
['Close all windows of this app','GUI+ALT+W','',''],
['Restore window size','','GUI+SHIFT+DOWN',''],
['Snap layouts','','GUI+Z',''],
['Peek at the desktop','','GUI+,',''],
['Move window to left screen','','GUI+SHIFT+LEFT','GUI+SHIFT+LEFT'],
['Move window to right screen','','GUI+SHIFT+RIGHT','GUI+SHIFT+RIGHT'],
['Move window to next desktop','','','GUI+SHIFT+PAGEDOWN'],
['Move window to previous desktop','','','GUI+SHIFT+PAGEUP'],
['Switch windows','','','GUI+TAB'],
['Cycle windows in open order','','ALT+ESC','ALT+ESC'],
['Window menu','','ALT+SPACE',''],
['Show or hide the Dock','GUI+ALT+D','','']
]],
['System','cpu',[
['Lock the screen','CTRL+GUI+Q','GUI+L','GUI+L'],
['Search','GUI+SPACE','GUI+S','GUI'],
['Start menu / launcher','','GUI','GUI'],
['Settings','','GUI+I',''],
['File manager','','GUI+E','GUI+E'],
['Run dialog','','GUI+R','ALT+F2'],
['Terminal','','','CTRL+ALT+T'],
['Force quit / Task Manager','GUI+ALT+ESC','CTRL+SHIFT+ESC',''],
['Security screen','','CTRL+ALT+DELETE',''],
['Power off dialog','','','CTRL+ALT+DELETE'],
['Quick link menu','','GUI+X',''],
['Clipboard history','','GUI+V',''],
['Emoji picker','CTRL+GUI+SPACE','GUI+.','CTRL+.'],
['Project to a second screen','','GUI+P',''],
['System information','','GUI+PAUSE',''],
['Dictation','','GUI+H',''],
['Screen reader','','CTRL+GUI+ENTER',''],
['Magnifier zoom in','GUI+ALT+EQUALS','GUI+PLUS',''],
['Magnifier zoom out','GUI+ALT+MINUS','GUI+MINUS',''],
['Context menu','','MENU','MENU'],
['Context menu (no Menu key)','','SHIFT+F10','SHIFT+F10'],
['All apps','','','GUI+A'],
['Notifications','','GUI+N','GUI+V'],
['Quick settings','','GUI+A',''],
['Widgets','','GUI+W',''],
['Cast to a display','','GUI+K',''],
['Game Bar','','GUI+G',''],
['Accessibility settings','','GUI+U',''],
['Mute the microphone in a call','','GUI+ALT+K',''],
['Start menu (no Win key)','','CTRL+ESC',''],
['Menu bar','CTRL+F2','F10',''],
['Dock','CTRL+F3','',''],
['Top bar','','','CTRL+ALT+TAB'],
['Help menu','GUI+SHIFT+/','',''],
['Spotlight in a Finder window','GUI+ALT+SPACE','',''],
['Log out','GUI+SHIFT+Q','',''],
['Refresh','','F5','']
]],
['Screenshots','monitor',[
['Whole screen','GUI+SHIFT+3','GUI+PRINTSCREEN','SHIFT+PRINTSCREEN'],
['Selected area','GUI+SHIFT+4','GUI+SHIFT+S','PRINTSCREEN'],
['Active window','','ALT+PRINTSCREEN','ALT+PRINTSCREEN'],
['Screenshot toolbar','GUI+SHIFT+5','',''],
['Start screen recording','','GUI+ALT+R','CTRL+SHIFT+ALT+R'],
['Copy the active window','','ALT+PRINTSCREEN','']
]],
['Browser','search',[
['New tab','GUI+T','CTRL+T','CTRL+T'],
['Close tab','GUI+W','CTRL+W','CTRL+W'],
['Reopen closed tab','GUI+SHIFT+T','CTRL+SHIFT+T','CTRL+SHIFT+T'],
['Next tab','CTRL+TAB','CTRL+TAB','CTRL+TAB'],
['Previous tab','CTRL+SHIFT+TAB','CTRL+SHIFT+TAB','CTRL+SHIFT+TAB'],
['First tab','GUI+1','CTRL+1','CTRL+1'],
['Last tab','GUI+9','CTRL+9','CTRL+9'],
['New window','GUI+N','CTRL+N','CTRL+N'],
['Private window','GUI+SHIFT+N','CTRL+SHIFT+N','CTRL+SHIFT+N'],
['Address bar','GUI+L','CTRL+L','CTRL+L'],
['Reload','GUI+R','CTRL+R','CTRL+R'],
['Reload ignoring cache','GUI+SHIFT+R','CTRL+SHIFT+R','CTRL+SHIFT+R'],
['Back','GUI+LEFT','ALT+LEFT','ALT+LEFT'],
['Forward','GUI+RIGHT','ALT+RIGHT','ALT+RIGHT'],
['Home page','GUI+SHIFT+H','ALT+HOME','ALT+HOME'],
['Bookmark this page','GUI+D','CTRL+D','CTRL+D'],
['Bookmark manager','GUI+ALT+B','CTRL+SHIFT+O','CTRL+SHIFT+O'],
['History','GUI+Y','CTRL+H','CTRL+H'],
['Downloads','GUI+SHIFT+J','CTRL+J','CTRL+J'],
['Developer tools','GUI+ALT+I','F12','F12'],
['Inspect element','GUI+SHIFT+C','CTRL+SHIFT+C','CTRL+SHIFT+C'],
['JavaScript console','GUI+ALT+J','CTRL+SHIFT+J','CTRL+SHIFT+J'],
['View page source','GUI+ALT+U','CTRL+U','CTRL+U'],
['Zoom in','GUI+EQUALS','CTRL+EQUALS','CTRL+EQUALS'],
['Zoom out','GUI+MINUS','CTRL+MINUS','CTRL+MINUS'],
['Reset zoom','GUI+0','CTRL+0','CTRL+0'],
['Full screen','CTRL+GUI+F','F11','F11'],
['Clear browsing data','GUI+SHIFT+DELETE','CTRL+SHIFT+DELETE','CTRL+SHIFT+DELETE']
]],
['Files','home',[
['New folder','GUI+SHIFT+N','CTRL+SHIFT+N','CTRL+SHIFT+N'],
['Rename','ENTER','F2','F2'],
['Open the selected item','GUI+DOWN','ENTER','ENTER'],
['Go up a folder','GUI+UP','ALT+UP','ALT+UP'],
['Back','GUI+LEFT','ALT+LEFT','ALT+LEFT'],
['Forward','GUI+RIGHT','ALT+RIGHT','ALT+RIGHT'],
['Move to trash','GUI+BACKSPACE','DELETE','DELETE'],
['Delete permanently','GUI+ALT+BACKSPACE','SHIFT+DELETE','SHIFT+DELETE'],
['Get info / properties','GUI+I','ALT+ENTER','CTRL+I'],
['Show hidden files','GUI+SHIFT+.','CTRL+H','CTRL+H'],
['Search in this folder','GUI+F','CTRL+F','CTRL+F'],
['Copy the path','GUI+ALT+C','CTRL+SHIFT+C','CTRL+SHIFT+C'],
['Duplicate','GUI+D','',''],
['New window','GUI+N','CTRL+N','CTRL+N'],
['Select all','GUI+A','CTRL+A','CTRL+A'],
['Address bar / go to folder','GUI+SHIFT+G','ALT+D','CTRL+L'],
['Quick Look','SPACE','',''],
['Preview pane','GUI+SHIFT+P','ALT+P',''],
['Details pane','','ALT+SHIFT+P',''],
['Refresh','','F5',''],
['New tab','GUI+T','CTRL+T',''],
['Empty the trash','GUI+SHIFT+BACKSPACE','',''],
['Eject','GUI+E','',''],
['Home folder','GUI+SHIFT+H','',''],
['Desktop folder','GUI+SHIFT+D','',''],
['Documents folder','GUI+SHIFT+O','',''],
['Downloads folder','GUI+ALT+L','',''],
['Recents','GUI+SHIFT+F','',''],
['Utilities folder','GUI+SHIFT+U','',''],
['iCloud Drive','GUI+SHIFT+I','',''],
['AirDrop','GUI+SHIFT+R','',''],
['Network','GUI+SHIFT+K','',''],
['Connect to server','GUI+K','',''],
['View as icons','GUI+1','',''],
['View as list','GUI+2','',''],
['View as columns','GUI+3','',''],
['View as gallery','GUI+4','','']
]],
['More text tricks','keyboard',[
['Start of line or paragraph','CTRL+A','',''],
['End of line or paragraph','CTRL+E','',''],
['Delete to end of paragraph','CTRL+K','',''],
['Put back what Ctrl-K cut','CTRL+Y','',''],
['Swap two characters','CTRL+T','',''],
['Look up the word','CTRL+GUI+D','',''],
['Check spelling','GUI+;','',''],
['Copy style','GUI+ALT+C','',''],
['Paste style','GUI+ALT+V','',''],
['Terminal copy','','','CTRL+SHIFT+C'],
['Terminal paste','','','CTRL+SHIFT+V']
]]
];
const SC_COL={mac:1,win:2,linux:3};
const SC_NAME={mac:'macOS',win:'Windows',linux:'Linux'};
// The same physical key is called something different on each platform, so the
// caps are relabelled rather than showing the wire name.
const SC_MOD={
  GUI:{mac:'Cmd',win:'Win',linux:'Super'},
  ALT:{mac:'Option',win:'Alt',linux:'Alt'},
  CTRL:{mac:'Ctrl',win:'Ctrl',linux:'Ctrl'},
  SHIFT:{mac:'Shift',win:'Shift',linux:'Shift'}
};
const SC_KEY={ENTER:'Enter',ESC:'Esc',TAB:'Tab',SPACE:'Space',BACKSPACE:'Backspace',DELETE:'Delete',
  HOME:'Home',END:'End',PAGEUP:'PgUp',PAGEDOWN:'PgDn',UP:'Up',DOWN:'Down',LEFT:'Left',RIGHT:'Right',
  PRINTSCREEN:'PrtSc',PAUSE:'Pause',MENU:'Menu',PLUS:'+',MINUS:'-',EQUALS:'='};
// ---------------------------------------------------------------------
//  host OS  (the computer, not the phone)
// ---------------------------------------------------------------------
// The board tells us what it is plugged into by watching how the host enumerates
// it, and reports it as host_os in every status. That one fact drives three
// things on this side: which modifier the app switcher holds, how the modifier
// keys are labelled, and - unless you are browsing another - which shortcuts
// show. The firmware owns the same value for the lock shortcut and the gestures,
// so the two never disagree. SC_OS below is the *shortcuts* filter and defaults
// to OS; tapping a shortcut OS tab pins it (scOsManual) so browsing is not
// fought.
// (OS, OS_SRC, ASW_MOD, scOsManual and osTok are declared earlier, above defCfg,
//  because defCfg() reads OS while seeding CFG near the top of the script.)
// Short cap labels per computer OS. Unicode technical symbols like the ones
// already used on the keyboard, never emoji (see AGENTS.md).
// All three are single glyphs, which is what lets the modifier row survive a
// twelve column grid: "Win" needed 24px in a 22px key on a 360px phone and was
// clipped, while the glyph fits any width. Mac uses its own key symbols, which
// is both what a Mac user reads and narrow enough never to clip.
const KB_MODLABEL={
  '#CTRL' :{mac:'⌃',win:'Ctrl',linux:'Ctrl'},   // ⌃
  '#ALT'  :{mac:'⌥',win:'Alt', linux:'Alt'},     // ⌥
  '#GUI'  :{mac:'⌘',win:'⊞', linux:'◆'},  // ⌘  /  ⊞ (Windows)  /  ◆ (Super)
  '#SHIFT':{mac:'⇧',win:'⇧',linux:'⇧'} // ⇧
};
function modLabel(dataK){const m=KB_MODLABEL[dataK];return m?(m[OS]||m.win):null;}
function applyHostOs(os,src,det){
  if(src)OS_SRC=src;
  if(det!==undefined)OS_DET=osTok(det);
  const n=osTok(os);
  if(!n||n===OS){                        // 'unknown'/'pending' -> keep what we have
    // The shortcuts start from the phone's own OS, so a PC that matches the
    // initial guess still has to take them over (an iPhone driving Windows).
    if(n&&!scOsManual&&SC_OS!==n){SC_OS=n;if(typeof renderSC==='function')renderSC();}
    paintOsUi();return;
  }
  OS=n;
  ASW_MOD=(n==='mac')?'GUI':'ALT';
  if(!scOsManual){SC_OS=n;if(typeof renderSC==='function')renderSC();}
  if(typeof buildKbd==='function')buildKbd();
  // Re-seed the quick actions for the new OS, but only while they are still the
  // untouched defaults - never overwrite a set the board saved or the user edited.
  if(typeof cfgIsDefault!=='undefined'&&cfgIsDefault&&typeof defCfg==='function'){
    CFG=defCfg(); if(typeof renderQuick==='function'){renderQuick();renderKnobs();}
  }
  paintGestureLabels();
  paintOsUi();
}
// The trackpad gesture tiles carry the same command on every OS, but their names
// do not: a Space is a Desktop on Windows, Mission Control is Task View. Relabel
// them for the detected computer so the tile says what will actually happen.
const GS_LABEL={
  task_view:   {mac:'Mission Control',win:'Task view',   linux:'Activities'},
  desktop_left:{mac:'Space left',      win:'Desktop left', linux:'Workspace left'},
  desktop_right:{mac:'Space right',    win:'Desktop right',linux:'Workspace right'}
};
function paintGestureLabels(){
  document.querySelectorAll('[data-gs]').forEach(b=>{
    const m=GS_LABEL[b.dataset.gs]; if(!m)return;
    const sp=b.querySelector('span'); if(sp)sp.textContent=m[OS]||m.win;
  });
}
// Reflects the current OS and its source in the Settings selector. Safe to call
// before the Settings markup exists, since an early status can arrive first.
// Open an app the way a person would: the computer's own search, the name, Enter.
// The board does it ({cmd:'open'}), for the OS it is plugged into - so these
// follow the computer, not the shortcut tab being browsed. Each name is what a
// default install's launcher finds.
const APPS={
  win:['Notepad','Calculator','File Explorer','Settings','Task Manager','Command Prompt','Paint'],
  mac:['Safari','Finder','Terminal','TextEdit','Calculator','Notes','Activity Monitor','System Settings'],
  linux:['Terminal','Files','Settings','Text Editor','Calculator','Firefox']
};
const APP_VIA={win:'Start',mac:'Spotlight',linux:'the Activities overview'};
function renderApps(){
  const box=$('appChips');if(!box)return;
  box.innerHTML=(APPS[OS]||APPS.win).map(a=>'<button class="chip" data-app="'+esc(a)+'">'+esc(a)+'</button>').join('');
  box.querySelectorAll('[data-app]').forEach(b=>b.onclick=()=>openApp(b.dataset.app));
  $('appHint').textContent='Opens through '+(APP_VIA[OS]||APP_VIA.win)+' on the '+SC_NAME[OS]+
    ' computer: it types the name and presses Enter, so use the name its search shows.';
}
function openApp(name){
  name=(name||'').trim();
  if(!name)return toast('Type the app\'s name','bad');
  send({cmd:'open',app:name},r=>{
    if(r&&r.status==='ok'){toast('Opening '+name,'ok');buzz(8);}
    else toast((r&&r.message)||'Could not open it','bad');
  });
}
// ==================== COMPUTER TASKS (D-24) ====================
// Everyday jobs as one exact command per OS. {a} is what the person types for the task, checked by TASK_ARG
// first so it can never become a second command. Nothing here needs an AI.
const TASK_ARG=/^[A-Za-z0-9 ._-]{1,60}$/;
const TASKS=[
  {id:"ip",c:"Network",t:"My IP address",d:"This computer's address on your network",i:"wifi",
   mac:"ipconfig getifaddr en0 || ipconfig getifaddr en1",
   windows:"Get-NetIPAddress -AddressFamily IPv4 | ?{$_.IPAddress -notlike '127.*' -and $_.IPAddress -notlike '169.254.*'} | ft InterfaceAlias,IPAddress -AutoSize",
   linux:"hostname -I"},
  {id:"pubip",c:"Network",t:"My public IP",d:"Your address as the internet sees it",i:"wifi",
   mac:"curl -s --max-time 8 https://api.ipify.org && echo || echo 'No internet'",
   windows:"try { Invoke-RestMethod -TimeoutSec 8 https://api.ipify.org } catch { 'No internet' }",
   linux:"curl -s --max-time 8 https://api.ipify.org && echo || echo 'No internet'"},
  {id:"ping",c:"Network",t:"Is the internet working",d:"Checks that the internet answers, and how fast",i:"bolt",
   mac:"ping -c 3 -t 6 1.1.1.1 | tail -2 || echo 'No reply from the internet'",
   windows:"$r=Test-Connection 1.1.1.1 -Count 3 -ErrorAction SilentlyContinue; if($r){'Average {0:N0} ms' -f ($r | Measure-Object ResponseTime -Average).Average}else{'No reply from the internet'}",
   linux:"ping -c 3 -W 2 1.1.1.1 | tail -2 || echo 'No reply from the internet'"},
  {id:"wifi",c:"Network",t:"Wi-Fi",d:"Network name and signal strength",i:"wifi",
   mac:"networksetup -getairportpower en0; ipconfig getsummary en0 | awk -F' : ' '/ SSID|RSSI/{print}' | head -3",
   windows:"$w=netsh wlan show interfaces 2>&1 | Select-String 'State|SSID|Signal|Receive rate'; if($w){$w}else{'No Wi-Fi on this computer'}; $global:LASTEXITCODE=0",
   linux:"nmcli -t -f active,ssid,signal dev wifi 2>/dev/null | grep '^yes' || echo 'No Wi-Fi information (nmcli)'"},
  {id:"dns",c:"Network",t:"DNS servers",d:"Which servers turn names into addresses",i:"search",
   mac:"scutil --dns | awk '/nameserver\\[/{print $3}' | sort -u",
   windows:"Get-DnsClientServerAddress -AddressFamily IPv4 | ?{$_.ServerAddresses} | ft InterfaceAlias,ServerAddresses -AutoSize",
   linux:"resolvectl dns 2>/dev/null || grep nameserver /etc/resolv.conf"},
  {id:"ports",c:"Network",t:"Programs listening on the network",d:"Apps waiting for connections",i:"devices",
   mac:"lsof -nP -iTCP -sTCP:LISTEN 2>/dev/null | awk 'NR==1||!s[$1$9]++' | head -20 | grep . || echo 'Nothing is listening'",
   windows:"Get-NetTCPConnection -State Listen | sort LocalPort -Unique | select -First 20 LocalPort,@{n='Program';e={(Get-Process -Id $_.OwningProcess -ErrorAction SilentlyContinue).ProcessName}} | ft -AutoSize",
   linux:"ss -ltnp 2>/dev/null | tail -n +2 | head -20 | grep . || echo 'Nothing is listening (or ss is not installed)'"},
  {id:"whoport",c:"Network",t:"Who is using a port",d:"Which app holds a port, such as 8080",i:"devices",arg:"Port number, e.g. 8080",
   mac:"lsof -nP -i :{a} 2>/dev/null | head -10 | grep . || echo 'Nothing is using port {a}'",
   windows:"$c=Get-NetTCPConnection -LocalPort {a} -ErrorAction SilentlyContinue; if($c){$c | %{Get-Process -Id $_.OwningProcess} | select -Unique Id,ProcessName | ft -AutoSize}else{'Nothing is using port {a}'}",
   linux:"ss -ltnp 'sport = :{a}' 2>/dev/null | tail -n +2 | grep . || echo 'Nothing is using port {a}'"},
  {id:"osinfo",c:"System",t:"Which system is this",d:"Name and version of the system",i:"info",
   mac:"sw_vers; uname -m",
   windows:"Get-CimInstance Win32_OperatingSystem | ft Caption,Version,OSArchitecture -AutoSize",
   linux:"grep -E '^(NAME|VERSION)=' /etc/os-release; uname -r"},
  {id:"cpu",c:"System",t:"Processor",d:"Processor model and cores",i:"cpu",
   mac:"sysctl -n machdep.cpu.brand_string; echo \"$(sysctl -n hw.ncpu) cores\"",
   windows:"Get-CimInstance Win32_Processor | ft Name,NumberOfCores,NumberOfLogicalProcessors -AutoSize",
   linux:"lscpu | grep -E 'Model name|^CPU\\(s\\)'"},
  {id:"memory",c:"System",t:"Memory in use",d:"How much memory is used, and how much is free",i:"layers",
   mac:"top -l 1 -n 0 | grep PhysMem",
   windows:"$o=Get-CimInstance Win32_OperatingSystem; 'Free {0:N1} GB of {1:N1} GB' -f ($o.FreePhysicalMemory/1MB),($o.TotalVisibleMemorySize/1MB)",
   linux:"free -h"},
  {id:"busy",c:"System",t:"What is slowing it down",d:"The apps using the most processor right now",i:"cpu",
   mac:"ps -Aceo pid,pcpu,pmem,comm -r | head -12",
   windows:"Get-Process | sort CPU -Descending | select -First 12 Id,ProcessName,@{n='CPU s';e={[math]::Round($_.CPU,1)}},@{n='MB';e={[math]::Round($_.WS/1MB)}} | ft -AutoSize",
   linux:"ps -eo pid,pcpu,pmem,comm --sort=-pcpu | head -12"},
  {id:"memhogs",c:"System",t:"What uses the most memory",d:"The apps using the most memory",i:"layers",
   mac:"top -l 1 -o mem -n 12 -stats pid,command,mem | tail -13",
   windows:"Get-Process | sort WS -Descending | select -First 12 Id,ProcessName,@{n='MB';e={[math]::Round($_.WS/1MB)}} | ft -AutoSize",
   linux:"ps -eo pid,pmem,comm --sort=-rss | head -12"},
  {id:"uptime",c:"System",t:"Time since restart",d:"How long since it was last started",i:"clock",
   mac:"uptime",
   windows:"(Get-Date) - (Get-CimInstance Win32_OperatingSystem).LastBootUpTime | ft Days,Hours,Minutes -AutoSize",
   linux:"uptime -p"},
  {id:"users",c:"System",t:"Who is signed in",d:"Who is signed in right now",i:"devices",
   mac:"who | grep . || echo \"$(whoami) (no login sessions)\"",
   windows:"query user 2>$null; if (-not $?) { whoami }",
   linux:"who | grep . || echo \"$(whoami) (no login sessions)\""},
  {id:"time",c:"System",t:"Date and time",d:"The computer's date, time and time zone",i:"clock",
   mac:"date",
   windows:"Get-Date",
   linux:"date"},
  {id:"disk",c:"Storage",t:"Disk space",d:"Free space on the main disk",i:"save",
   mac:"df -h /",
   windows:"Get-PSDrive -PSProvider FileSystem | ft Name,@{n='Free GB';e={[math]::Round($_.Free/1GB,1)}},@{n='Used GB';e={[math]::Round($_.Used/1GB,1)}} -AutoSize",
   linux:"df -h /"},
  {id:"drives",c:"Storage",t:"All drives",d:"Every disk, and how full each one is",i:"save",
   mac:"df -h | grep -E '^/dev/'",
   windows:"Get-CimInstance Win32_LogicalDisk | ft DeviceID,VolumeName,@{n='Size GB';e={[math]::Round($_.Size/1GB)}},@{n='Free GB';e={[math]::Round($_.FreeSpace/1GB)}} -AutoSize",
   linux:"lsblk -o NAME,SIZE,TYPE,MOUNTPOINT"},
  {id:"downloads",c:"Storage",t:"Biggest downloads",d:"The largest files in Downloads",i:"down",
   mac:"du -sh ~/Downloads/* 2>/dev/null | sort -rh | head -12 | grep . || echo 'Downloads is empty'",
   windows:"$f=gci $env:USERPROFILE\\Downloads -File | sort Length -Descending | select -First 12 Name,@{n='MB';e={[math]::Round($_.Length/1MB,1)}}; if($f){$f | ft -AutoSize}else{'Downloads is empty'}",
   linux:"du -sh ~/Downloads/* 2>/dev/null | sort -rh | head -12 | grep . || echo 'Downloads is empty'"},
  {id:"desktop",c:"Storage",t:"Biggest things on the Desktop",d:"The largest things on the Desktop",i:"grid",
   mac:"du -sh ~/Desktop/* 2>/dev/null | sort -rh | head -10 | grep . || echo 'The Desktop is empty'",
   windows:"$f=gci $env:USERPROFILE\\Desktop | sort Length -Descending | select -First 10 Name,@{n='MB';e={[math]::Round($_.Length/1MB,1)}}; if($f){$f | ft -AutoSize}else{'The Desktop is empty'}",
   linux:"du -sh ~/Desktop/* 2>/dev/null | sort -rh | head -10 | grep . || echo 'The Desktop is empty'"},
  {id:"find",c:"Storage",t:"Find a file",d:"Search for a file by part of its name",i:"search",arg:"Part of the file name",
   mac:"mdfind -name '{a}' 2>/dev/null | head -20 | grep . || echo 'No file named like {a}'",
   windows:"$f=gci $env:USERPROFILE -Recurse -File -Filter '*{a}*' -ErrorAction SilentlyContinue | select -First 20 -Expand FullName; if($f){$f}else{'No file named like {a}'}",
   linux:"find ~ -iname '*{a}*' 2>/dev/null | head -20 | grep . || echo 'No file named like {a}'"},
  {id:"recent",c:"Storage",t:"Newest downloads",d:"The latest files in Downloads",i:"down",
   mac:"ls -t ~/Downloads 2>/dev/null | head -10 | grep . || echo 'Downloads is empty'",
   windows:"$f=gci $env:USERPROFILE\\Downloads | sort LastWriteTime -Descending | select -First 10 Name,LastWriteTime; if($f){$f | ft -AutoSize}else{'Downloads is empty'}",
   linux:"ls -t ~/Downloads 2>/dev/null | head -10 | grep . || echo 'Downloads is empty'"},
  {id:"trash",c:"Storage",t:"Empty the trash",d:"Deletes everything in the trash, for good",i:"trash",danger:"Everything in the trash is deleted for good.",
   mac:"osascript -e 'tell application \"Finder\" to empty trash' && echo 'Trash emptied'",
   windows:"Clear-RecycleBin -Force -ErrorAction Stop; 'Recycle Bin emptied'",
   linux:"rm -rf ~/.local/share/Trash/files/* ~/.local/share/Trash/info/* && echo 'Trash emptied'"},
  {id:"quit",c:"Apps",t:"Quit an app",d:"Closes an app by its name",i:"x",arg:"App name, as the computer shows it",
   mac:"[ \"$(osascript -e 'application \"{a}\" is running' 2>/dev/null)\" = true ] && osascript -e 'quit app \"{a}\"' && echo 'Asked {a} to quit' || { echo 'No app named {a} is running'; exit 1; }",
   windows:"$p=Get-Process -Name '{a}' -ErrorAction Stop; $p | %{ [void]$_.CloseMainWindow() }; 'Asked {a} to close'",
   linux:"pkill -TERM -x \"$(printf %.15s '{a}')\" && echo 'Asked {a} to close' || { echo 'No app named {a} is running'; exit 1; }"},
  {id:"forcequit",c:"Apps",t:"Force an app to close",d:"Closes an app that stopped answering - unsaved work is lost",i:"x",arg:"App name, as the computer shows it",danger:"Unsaved work in that app is lost.",
   mac:"pkill -9 -x '{a}' && echo 'Closed {a}' || { echo 'No app named {a} is running'; exit 1; }",
   windows:"$p=Get-Process -Name '{a}' -ErrorAction SilentlyContinue; if($p){$p | Stop-Process -Force; 'Closed {a}'}else{'No app named {a} is running'; exit 1}",
   linux:"pkill -9 -x \"$(printf %.15s '{a}')\" && echo 'Closed {a}' || { echo 'No app named {a} is running'; exit 1; }"},
  {id:"startup",c:"Apps",t:"Apps that start with the computer",d:"Apps that open when the computer starts",i:"power",
   mac:"osascript -e 'tell application \"System Events\" to get the name of every login item' 2>&1",
   windows:"Get-CimInstance Win32_StartupCommand | ft Name,Location -AutoSize",
   linux:"ls ~/.config/autostart 2>/dev/null | grep . || echo 'No apps start with the computer'"},
  {id:"services",c:"Apps",t:"Services running",d:"Background services that are running",i:"layers",
   mac:"launchctl list | awk 'NR>1 && $1!=\"-\"{print $3}' | head -25",
   windows:"Get-Service | ?{$_.Status -eq 'Running'} | select -First 25 Name,DisplayName | ft -AutoSize",
   linux:"systemctl list-units --type=service --state=running --no-pager 2>/dev/null | head -25 | grep . || echo 'No service list here (no systemd)'"},
  {id:"svc",c:"Apps",t:"Is a service running",d:"Checks whether one service is running",i:"check",arg:"Service name",
   mac:"launchctl list | grep -i '{a}' | grep . || echo 'No service named like {a}'",
   windows:"$s=Get-Service -Name '*{a}*' -ErrorAction SilentlyContinue; if($s){$s | ft Name,Status,StartType -AutoSize}else{'No service named like {a}'}",
   linux:"systemctl status '{a}' --no-pager 2>&1 | head -8"},
  {id:"display",c:"Screen & power",t:"Screen and resolution",d:"Screens connected, and their resolution",i:"monitor",
   mac:"system_profiler SPDisplaysDataType 2>/dev/null | grep -E 'Resolution|Display Type|Main Display' | sed 's/^ *//'",
   windows:"try { Add-Type -AssemblyName System.Windows.Forms; $s=[System.Windows.Forms.Screen]::AllScreens } catch { $s=$null }; if($s){$s | ft DeviceName,@{n='Size';e={'{0}x{1}' -f $_.Bounds.Width,$_.Bounds.Height}},Primary -AutoSize}else{$v=Get-CimInstance Win32_VideoController | ?{$_.CurrentHorizontalResolution}; if($v){$v | ft Name,CurrentHorizontalResolution,CurrentVerticalResolution -AutoSize}else{'No screen information here'}}",
   linux:"xrandr --current 2>/dev/null | grep '\\*' || echo 'No display information here'"},
  {id:"volume",c:"Screen & power",t:"Volume level",d:"The current sound level",i:"vol",
   mac:"echo \"Volume $(osascript -e 'output volume of (get volume settings)')%\"",
   windows:"'Windows has no command for the level - use Volume up and down below'",
   linux:"v=$(pactl get-sink-volume @DEFAULT_SINK@ 2>/dev/null | head -1); [ -n \"$v\" ] || v=$(amixer get Master 2>/dev/null | tail -1); echo \"${v:-No sound system found (pactl, amixer)}\""},
  {id:"batt",c:"Screen & power",t:"Battery",d:"Charge level, and whether it is charging",i:"bolt",
   mac:"pmset -g batt",
   windows:"$b=Get-CimInstance Win32_Battery; if($b){$b | ft EstimatedChargeRemaining,BatteryStatus -AutoSize}else{'No battery: a desktop, or one Windows cannot see'}",
   linux:"cat /sys/class/power_supply/BAT*/capacity 2>/dev/null || echo 'No battery found'"},
  {id:"lock",c:"Screen & power",t:"Lock the computer",d:"Locks the screen at once",i:"lock",
   mac:"pmset displaysleepnow",
   windows:"rundll32.exe user32.dll,LockWorkStation",
   linux:"loginctl lock-session"},
  {id:"sleep",c:"Screen & power",t:"Put it to sleep",d:"Puts the computer to sleep",i:"sundim",danger:"The computer sleeps now.",
   mac:"pmset sleepnow",
   windows:"rundll32.exe powrprof.dll,SetSuspendState 0,1,0",
   linux:"systemctl suspend"},
  {id:"restart",c:"Screen & power",t:"Restart",d:"Restarts the computer",i:"refresh",danger:"Everything open closes; unsaved work may be lost.",
   mac:"osascript -e 'tell application \"System Events\" to restart'",
   windows:"Restart-Computer -Force",
   linux:"systemctl reboot"},
  {id:"shutdown",c:"Screen & power",t:"Shut down",d:"Turns the computer off",i:"power",danger:"Everything open closes; unsaved work may be lost.",
   mac:"osascript -e 'tell application \"System Events\" to shut down'",
   windows:"Stop-Computer -Force",
   linux:"systemctl poweroff"},
  {id:"updates",c:"Updates",t:"Updates",d:"Updates waiting to be installed",i:"refresh",
   mac:"softwareupdate -l 2>&1 | tail -8",
   windows:"Get-HotFix | sort InstalledOn -Descending | select -First 6 HotFixID,Description,InstalledOn | ft -AutoSize",
   linux:"apt list --upgradable 2>/dev/null | head -15 || dnf -q check-update 2>/dev/null | head -15"},
  {id:"clip",c:"Updates",t:"What is on the clipboard",d:"What is copied right now",i:"copy",
   mac:"pbpaste | head -20 | grep . || echo 'The clipboard is empty'",
   windows:"$c=Get-Clipboard; if($c){$c | select -First 20}else{'The clipboard is empty'}",
   linux:"(xclip -o -selection clipboard 2>/dev/null || wl-paste 2>/dev/null) | head -20 | grep . || echo 'The clipboard is empty, or no clipboard tool (xclip, wl-paste)'"},
  {id:"vol_up",c:"Board keys",t:"Volume up",d:"The board presses the key - no terminal",i:"vol",key:"volume_up"},
  {id:"vol_down",c:"Board keys",t:"Volume down",d:"The board presses the key - no terminal",i:"vol",key:"volume_down"},
  {id:"mute",c:"Board keys",t:"Mute",d:"The board presses the key - no terminal",i:"volx",key:"mute"},
  {id:"play",c:"Board keys",t:"Play / pause",d:"The board presses the key - no terminal",i:"play",key:"play_pause"},
  {id:"next",c:"Board keys",t:"Next track",d:"The board presses the key - no terminal",i:"next",key:"next"},
  {id:"bright_up",c:"Board keys",t:"Brighter screen",d:"The board presses the key - no terminal",i:"sun",key:"brightness_up"},
  {id:"bright_down",c:"Board keys",t:"Dimmer screen",d:"The board presses the key - no terminal",i:"sundim",key:"brightness_down"},
];
let TASK=null;                        // the running task on this page: {title, line, danger, hidden, t0}
let TASK_LAST=null;                   // the last one run, for Run again
let TASK_TAB='Network';try{TASK_TAB=localStorage.getItem('taskTab')||TASK_TAB;}catch(e){}
const TASK_GROUPS=[['Network','wifi'],['System','cpu'],['Storage','save'],['Apps','grid'],['Screen & power','monitor'],
  ['Updates','refresh'],['Board keys','keycap']];
function taskOsName(){return OS==='win'?'windows':OS;}
function taskOsKnown(){return OS_SRC==='manual'||!!OS_DET;}
function taskWhere(){return taskOsKnown()?({mac:'Mac',windows:'Windows PC',linux:'Linux computer'})[taskOsName()]:'computer';}
// D-31: one short card - a search that also asks Claude, a tab per kind of task, rows that say what each does.
// Nothing runs from the card: a row opens a sheet that shows what will happen and has the Run button.
function taskQuery(){return ($('taskAsk').value||'').trim().toLowerCase();}
// Search said the way people talk (D-36: voice gives whole sentences - "show me my IP address"): filler words are
// left out, every remaining word matching is best; else the tasks matching at least half of them, most first.
const TASK_FILLER=new Set(('show me please can could would you tell what whats is are the a an my i am on of to for give '+
  'find check like want hey now how which do does there it this that some any get let lets').split(' '));
function taskMatches(words){
  const hay=t=>(t.t+' '+(t.d||'')+' '+t.c).toLowerCase();
  const all=TASKS.filter(t=>words.every(w=>hay(t).includes(w)));
  if(all.length)return all;
  const key=words.map(w=>w.replace(/[^a-z0-9]/g,'')).filter(w=>w&&!TASK_FILLER.has(w));
  if(!key.length)return [];
  const scored=TASKS.map(t=>({t,n:key.filter(w=>hay(t).includes(w)).length})).filter(x=>x.n*2>=key.length&&x.n>0);
  return scored.sort((a,b)=>b.n-a.n).map(x=>x.t);
}
function renderTasks(){
  minePaint();
  const list=$('taskChips'),tabs=$('taskTabs');if(!list)return;
  // What is in the search, whole, when the box cannot show it (a sentence said by voice).
  const inp=$('taskAsk'),full=$('taskFull');
  if(full){const over=inp.value.length>0&&inp.scrollWidth>inp.clientWidth+2;full.hidden=!over;full.textContent=over?inp.value:'';}
  const q=taskQuery(),words=q.split(/\s+/).filter(Boolean);
  if(!TASK_GROUPS.some(g=>g[0]===TASK_TAB))TASK_TAB='Network';
  tabs.hidden=!!q;
  if(!tabs.childNodes.length)TASK_GROUPS.forEach(([g,i])=>{
    const b=document.createElement('button');b.className='tasktab';b.setAttribute('role','tab');b.setAttribute('aria-controls','taskChips');b.dataset.taskgroup=g;
    b.innerHTML=ico(i)+'<span>'+esc(g)+'</span>';b.onclick=()=>{TASK_TAB=g;try{localStorage.setItem('taskTab',g);}catch(e){}renderTasks();};
    tabs.appendChild(b);});
  tabs.querySelectorAll('.tasktab').forEach(b=>{const on=b.dataset.taskgroup===TASK_TAB;b.setAttribute('aria-selected',on);b.tabIndex=on?0:-1;});
  // In the phone's one-row strip the chosen tab is always in sight (a remembered tab can be the last one).
  const sel=tabs.querySelector('[aria-selected=true]');if(sel&&tabs.scrollWidth>tabs.clientWidth)tabs.scrollLeft=Math.max(0,sel.offsetLeft-tabs.offsetLeft-16-(tabs.clientWidth-sel.offsetWidth)/2);
  const shown=q?taskMatches(words):TASKS.filter(t=>t.c===TASK_TAB);
  list.innerHTML='';
  list.setAttribute('role',q?'group':'tabpanel');list.setAttribute('aria-label',q?'Tasks that match':TASK_TAB+' tasks');
  shown.forEach(t=>{
    const b=document.createElement('button');
    b.className='taskrow'+(t.danger?' danger':'');b.dataset.task=t.id;
    b.innerHTML='<span class="tico">'+ico(t.i||'term')+'</span><span class="tx"><b>'+esc(t.t)+'</b><span>'+
      (q?'<em>'+esc(t.c)+'</em> - ':'')+esc(t.d||'')+'</span></span>'+
      (t.danger?'<span class="tbadge">Asks twice</span>':t.key?'':'<span class="go">'+ico('right')+'</span>');
    b.onclick=()=>pickTask(t,b);list.appendChild(b);});
  $('taskNone').hidden=!(q&&!shown.length);
  const ask=$('btnTaskAsk');$('taskAskRow').hidden=!q&&$('askOut').hidden;
  if(q){const qv=$('taskAsk').value.trim();ask.textContent=(shown.length?'Or ask Claude: "':'Ask Claude: "')+qv.slice(0,40)+(qv.length>40?'\u2026':'')+'"';
    ask.className='btn blk taskaskbtn'+(shown.length?'':' ok');}
}
function pickTask(t,row){
  if(t.key){                                // the board's own key: pressed at once, no terminal, nothing to confirm
    if(row){row.classList.add('pressed');setTimeout(()=>row.classList.remove('pressed'),350);}
    return send({cmd:'media',key:t.key},r=>{if(r&&r.status==='ok'){toast(t.t,'ok');buzz(8);}else toast((r&&r.message)||'The board did not press it','bad');});
  }
  taskSheet({t:t.t,d:t.d,danger:t.danger,arg:t.arg,line:t[taskOsName()]});
}
// The sheet: what it does, what it will type (or run hidden), and Run. The live panel then moves into it, so the
// result is where the person is looking - before, it landed 1500 px down a long card.
let TASK_OPENER=null;                  // the row (or button) a task sheet came from: focus goes back to it
function taskSheet(t){
  TASK_OPENER=document.activeElement;
  const danger=(typeof t.danger==='string'&&t.danger)||(t.danger||t.custom&&DANGER.test(t.line)?'This command changes or deletes things on the computer.':'');
  sheet(t.t,
    '<p class="tsd">'+esc(t.d||'')+'</p>'+
    (danger?'<div class="item warnbox tswarn" role="alert">'+ico('shield')+'<div class="tx"><b>'+esc(danger)+'</b><span>You will be asked twice.</span></div></div>':'')+
    (t.arg?'<label class="lbl" for="taskArg">'+esc(t.arg)+'</label><input id="taskArg" class="tsinput" autocomplete="off" spellcheck="false" autocapitalize="off" enterkeyhint="go">':'')+
    '<div class="tsmeta">'+ico('info')+'<span id="taskHow">Runs on the '+esc(taskWhere())+'.</span></div>'+
    '<details class="tscmd"><summary>Show the exact command</summary><pre class="tasklines" id="taskCmdPre"></pre></details>'+
    '<button class="btn '+(danger?'bad':'ok')+' blk tsgo" id="btnTaskGo">Run on the '+esc(taskWhere())+'</button>'+
    '<div id="taskSlot"></div>',
    ()=>{
      const line=()=>t.arg?t.line.split('{a}').join(($('taskArg').value||'').trim()||'...'):t.line;
      const pre=()=>{$('taskCmdPre').textContent=line();};pre();
      if(t.arg){$('taskArg').placeholder=t.arg;$('taskArg').addEventListener('input',pre);
        $('taskArg').addEventListener('keydown',e=>{if(e.key==='Enter')$('btnTaskGo').click();});}
      let armed=0;
      $('btnTaskGo').onclick=()=>{
        let l=t.line,title=t.t;
        if(t.arg){const a=($('taskArg').value||'').trim();
          if(!TASK_ARG.test(a)){$('taskArg').focus();return toast('Letters, numbers, spaces, dots, dashes and underscores only','bad');}
          l=t.line.split('{a}').join(a);title=t.t+': '+a;}
        if(danger&&Date.now()-armed>5000){            // asks twice, on the button itself - no pop-up
          armed=Date.now();const g=$('btnTaskGo');g.textContent='Tap again to run it';buzz(20);
          setTimeout(()=>{if(g.isConnected&&Date.now()-armed>=5000)g.textContent='Run on the '+taskWhere();},5100);return;
        }
        $('btnTaskGo').hidden=true;$('sheetin').classList.add('tsrun');
        runTask(title,l,danger,true);
      };
      taskHow(t.line);
      setTimeout(()=>{const f=t.arg?$('taskArg'):$('btnTaskGo');if(f)f.focus();},60);
    });
}
// How it will run, said before Run: hidden through the Companion, or typed - with how long typing takes.
function taskHow(line){
  const how=$('taskHow');if(!how)return;
  how.textContent='Runs on the '+taskWhere()+'. '+taskTypeNote(line);
  send({cmd:'companion_list'},r=>{
    const pc=(r&&r.status==='ok'&&Array.isArray(r.paired)?r.paired:[]).find(p=>p.online);
    if(pc&&how.isConnected)how.textContent='Runs on the '+taskWhere()+', through HID-Fi Companion on '+(pc.name||'it')+
      ' - hidden, no window, usually under a second. If that is not this computer, the board types it instead.';
  });
}
function taskTypeSecs(line){
  const os=taskOsName(),over={mac:430,windows:940,linux:300}[os]||430,open={mac:4,windows:2.5,linux:2}[os]||4;
  const ms=os==='mac'?1:2;                           // term_task.h TERM_CHAR_MS(_MAC)
  // base64 and the wrapper, each key pressed and released, plus the USB report itself (measured on a Mac,
  // 2026-12-12: "My IP address" 5.2-5.4 s in all - about 4 s of it macOS opening Terminal)
  return open+((line||'').length*4/3+over)*(2*ms+0.6)/1000;
}
function taskTypeNote(line){return 'The board opens a terminal and types it - about '+Math.max(2,Math.round(taskTypeSecs(line)))+' s - then the window closes by itself.';}
function runTask(title,line,danger,confirmed,typedOnly){
  line=(line||'').trim();
  if(!line)return toast('Type a command','bad');
  if(!confirmed)return taskSheet({t:title||'Your command',d:'Runs exactly what you typed.',line:line,custom:true});
  TASK_LAST={title:title,line:line,danger:danger};
  taskPanelTo($('taskSlot')||$('taskHome'));
  $('taskLines').textContent='';$('taskLines').classList.remove('big');
  TASK={title:title,line:line,t0:Date.now()};taskTick();
  termLogStart(title,line);
  taskSteps(['Companion','Running','Result'],0);
  taskShow(title,'Starting...','');
  // D-31: a paired HID-Fi Companion on this computer runs it hidden - no terminal, no typing. Else the board types.
  (typedOnly?(l,d)=>d(null):compRun)(line,res=>{
    if(!TASK||TASK.title!==title)return;
    if(res)return taskHiddenDone(title,res);
    taskSteps(['Typing','Running','Result'],0);
    const o={cmd:'term_run',line:line,title:title};
    if(taskOsKnown())o.os=taskOsName();
    send(o,r=>{
      if(r&&r.status==='ok'){TASK.title=r.title||title;TASK.typed=Date.now();taskShow(TASK.title,'Opening a terminal...','');termLogState('Typed by the board');buzz(8);}
      else{TASK=null;taskRefused(r||{});}
    });
  },()=>{if(TASK){TASK.hidden=true;taskShow(title,'Running hidden...','');termLogState('Running hidden');termButtons();taskSteps(['Companion','Running','Result'],1);}});
}
// A Companion online for this board's computer runs the command (D-28 {"t":"run"}); done(null) when none could.
function compRun(command,done,started){
  send({cmd:'companion_list'},r=>{
    compRunOn((r&&r.status==='ok'&&Array.isArray(r.paired)?r.paired:[]).filter(p=>p.online),command,done,started);
  });
}
function compRunOn(pcs,command,done,started){
  const pc=pcs.shift();if(!pc)return done(null);
  send({cmd:'screen_ticket',id:pc.id},t=>{
    if(!t||t.status!=='ok')return compRunOn(pcs,command,done,started);
    let ws,over=false,ran=false;
    const next=()=>{if(over)return;over=true;clearTimeout(tm);try{ws.close();}catch(e){}
      if(ran)done({code:-1,error:'lost'});else compRunOn(pcs,command,done,started);};
    let tm=setTimeout(next,5000);                  // no answer to hello: try the next one, or type it
    try{ws=new WebSocket('ws://'+t.ip+':'+t.port+'/');}catch(e){return next();}
    ws.onopen=()=>ws.send(JSON.stringify({t:'hello',tn:t.tn,vn:t.vn,ticket:t.ticket}));
    ws.onerror=next;ws.onclose=()=>{if(!over)next();};
    ws.onmessage=ev=>{
      let m;try{m=JSON.parse(ev.data);}catch(e){return;}
      if(m.t==='ready'){ran=true;clearTimeout(tm);tm=setTimeout(next,130000);if(started)started(pc);
        return ws.send(JSON.stringify({t:'run',command:command}));}
      if(m.t==='error'){ran=false;return next();}   // busy, or an app too old to run: the board types it
      if(m.t!=='ran')return;
      over=true;clearTimeout(tm);try{ws.close();}catch(e){}
      done({code:m.code,text:String(m.text||''),error:m.error,pc:pc});
    };
  });
}
function taskHiddenDone(title,res){
  TASK=null;taskTick();
  const pre=$('taskLines');pre.textContent=res.text||'';
  const lines=(res.text||'').trim().split('\n').filter(Boolean);
  if(res.error==='lost')return taskEnd(title,'No result','The connection to the HID-Fi Companion dropped while it ran. Try again.','bad');
  if(res.error)return taskEnd(title,'Still running','It did not finish in 2 minutes. It may be waiting for something - a password or a question.','bad');
  if(res.code===0)taskEnd(title,'Done','Ran hidden on the computer'+(lines.length?'':' and printed nothing')+'.','ok');
  else taskEnd(title,'Failed (code '+res.code+')',lines.length?'The computer said: '+lines[lines.length-1]:'It stopped with an error and printed nothing.','bad');
}
// Every way a task can be refused, said so the person knows what to do next.
function taskRefused(r){
  const e=r.error;
  if(e==='no_link'){
    taskEnd('Not started','Not started', 'Results come back over the board\'s USB link, which is off. Switch on Settings > AI agent link (the board restarts), then try again.','bad');
  }else if(e==='os_unknown'){
    taskEnd('Not started','Not started', 'The board does not know which computer this is yet. Choose it in Settings > Computer, then try again.','bad');
  }else if(e==='busy'){
    taskEnd(r.title||'A task','Running','Another task is still running on the computer. Wait for it, or press Stop.','bad');
  }else{taskEnd('Not started','Not started',r.message||'The board did not start it.','bad');toast(r.message||'The board did not start it','bad');}
}
// The live panel lives in the card, and moves into the sheet while the sheet is open.
function taskPanelTo(el){const o=$('taskOut');if(el&&o.parentNode!==el)el.appendChild(o);taskClearable();}
function taskPanelHome(){if($('taskOut').parentNode!==$('taskHome')){$('taskHome').appendChild($('taskOut'));taskClearable();}}
function taskSheetClosed(){
  taskPanelHome();
  const o=TASK_OPENER;TASK_OPENER=null;if(o&&o.isConnected&&o.focus)setTimeout(()=>o.focus(),0);
}
function taskClearable(){$('btnTaskClear').hidden=!!TASK||$('taskOut').parentNode!==$('taskHome');}
function taskClear(){$('taskOut').hidden=true;$('taskLines').textContent='';}
function taskSteps(names,at,bad){
  const ol=$('taskSteps');
  if(ol.dataset.names!==names.join('|')){ol.dataset.names=names.join('|');ol.innerHTML=names.map(n=>'<li>'+esc(n)+'</li>').join('');}
  ol.querySelectorAll('li').forEach((li,i)=>{li.className=i<at?'done':i===at?(bad?'bad':'now'):'';});
}
function taskProg(secs){                     // the typing, as a bar: an estimate, so it never looks frozen
  const row=$('taskProgRow'),bar=$('taskProg');
  if(secs===null){row.hidden=true;bar.style.transition='none';bar.style.width='0';return;}
  row.hidden=false;bar.style.transition='none';bar.style.width='0';void bar.offsetWidth;
  bar.style.transition='width '+secs+'s linear';bar.style.width='96%';
}
let taskTimer=0;
function taskTick(){
  clearInterval(taskTimer);
  const paint=()=>{const t=$('taskTime');if(t)t.textContent=TASK?Math.round((Date.now()-TASK.t0)/1000)+' s':'';};
  paint();if(TASK)taskTimer=setInterval(paint,1000);
}
function taskShow(title,state,why,kind){
  $('taskOut').hidden=false;$('taskTitle').textContent=title;
  const st=$('taskState');st.textContent=state;st.className='taskstate'+(kind?' '+kind:'');
  $('taskWhy').textContent=why||'';
  $('btnTaskStop').hidden=!TASK||!!TASK.hidden;
  const fin=!TASK;
  $('btnTaskCopy').hidden=!(fin&&$('taskLines').textContent.trim());
  taskClearable();
  $('btnTaskAgain').hidden=!(fin&&TASK_LAST&&TASK_LAST.line);
}
function taskEnd(title,state,why,kind){
  taskProg(null);taskTick();
  const pre=$('taskLines'),ls=pre.textContent.trim().split('\n');
  pre.classList.toggle('big',kind==='ok'&&ls.length<=3&&ls.every(l=>l.length<=40)&&!!ls[0]);   // an address reads at a glance
  const ol=$('taskSteps'),n=ol.querySelectorAll('li').length;taskSteps((ol.dataset.names||'Result').split('|'),n-1,kind==='bad');
  if(kind==='ok')taskSteps(ol.dataset.names.split('|'),n);
  taskShow(title,state,why,kind);
  const g=$('btnTaskGo');if(g)g.hidden=true;
  termLogEnd(state,kind,$('taskLines').textContent,why);
}
function taskCopy(){
  const text=$('taskLines').textContent;
  const done=()=>toast('Copied','ok');
  if(navigator.clipboard&&window.isSecureContext)return navigator.clipboard.writeText(text).then(done,()=>toast('Could not copy','bad'));
  const ta=document.createElement('textarea');ta.value=text;ta.setAttribute('readonly','');ta.style.position='fixed';ta.style.opacity='0';
  document.body.appendChild(ta);ta.select();let ok=false;try{ok=document.execCommand('copy');}catch(e){}ta.remove();
  ok?done():toast('Could not copy - select the text instead','bad');
}
function taskAgain(){const l=TASK_LAST;if(!l)return;if(l.danger)return taskSheet({t:l.title,d:'',danger:l.danger,line:l.line});runTask(l.title,l.line,'',true);}
function taskBanner(title){const b=$('taskBanner');if(!b)return;b.hidden=!title;if(title)$('taskBannerText').textContent=title;}
function termEvent(m){
  const mine=TASK&&TASK.title===m.title;
  if(m.phase==='typing'||m.phase==='typed'||m.phase==='running'||m.phase==='retrying'){
    taskBanner(m.title);
    if(mine){
      if(m.phase==='typing'){taskSteps(['Typing','Running','Result'],0);taskProg(taskTypeSecs(TASK.line));}
      if(m.phase==='retrying'){taskSteps(['Typing','Running','Result'],0);taskProg(taskTypeSecs(TASK.line)*4);}
      if(m.phase==='typed'||m.phase==='running'){taskProg(null);taskSteps(['Typing','Running','Result'],1);}
      taskShow(m.title,m.phase==='running'?'Running...':m.phase==='typed'?'Waiting for the computer...':
      m.phase==='retrying'?'Typing it again, more slowly...':'Opening a terminal and typing...',
      m.phase==='retrying'?'The fast typing did not arrive whole on this computer, so nothing ran. Trying once more at a safe pace.':'');
    }
    return;
  }
  if(m.phase==='out'){                    // a batch of lines (the board sends them together)
    if(mine)termLogOut(m.lines||[m.line]);
    if(mine){const pre=$('taskLines');(m.lines||[m.line]).forEach(l=>{if(pre.childNodes.length<400)pre.appendChild(document.createTextNode(l+'\n'));});pre.scrollTop=pre.scrollHeight;
      taskSteps(['Typing','Running','Result'],1);}
    return;
  }
  taskBanner(null);
  if(!mine)return;
  TASK=null;
  setTimeout(()=>askTaskEnded(m),0);   // D-26: an AI step's output feeds Continue
  const lines=$('taskLines').textContent.trim().split('\n').filter(Boolean);
  if(m.phase==='done'){
    if(m.code===0)taskEnd(m.title,'Done','The computer finished it'+(lines.length?'':' and printed nothing')+'.','ok');
    else taskEnd(m.title,'Failed (code '+m.code+')',lines.length?'The computer said: '+lines[lines.length-1]:'It stopped with an error and printed nothing.','bad');
  }else if(m.phase==='no_result'){
    taskEnd(m.title,'No result','Nothing came back from the computer. Is it locked or asleep? Did the terminal open in front? The keys may have gone to another window.','bad');
  }else if(m.phase==='timeout'){
    taskEnd(m.title,'Still running','It started but did not finish in time. It may be waiting for something - a password or a question in the terminal.','bad');
  }else if(m.phase==='garbled'){
    taskEnd(m.title,'Not run','The command arrived changed twice, so it was not run. Is another app catching keys, or a remote desktop in between? Try again.','bad');
  }else if(m.phase==='stopped'){
    taskEnd(m.title,'Stopped','Ctrl+C was typed into the terminal.','bad');
  }else if(m.phase==='lost'){
    taskEnd(m.title,'No result','The connection to the board dropped while it ran, so its result was lost. It may have finished on the computer - run it again to see.','bad');
  }
}
// =====================================================================
//  D-32 terminal: every command run on the computer - a task, Claude's step, or one typed here -
//  what it printed and how it ended. Fed by runTask/termEvent/taskEnd; nothing new on the board.
// =====================================================================
const TERM={hist:[],hi:-1,cur:null,wrap:true,size:13,armed:null,follow:true};
try{TERM.hist=JSON.parse(localStorage.getItem('termHist')||'[]').slice(-50);
  TERM.wrap=localStorage.getItem('termWrap')!=='0';TERM.size=Math.min(18,Math.max(11,+localStorage.getItem('termSize')||13));}catch(e){}
const TERM_DANGER=/(^|[;&|]\s*|\s)(sudo|rm|rmdir|shutdown|reboot|halt|mkfs|dd|diskutil\s+erase|format|del|rd|Remove-Item|Stop-Computer|Restart-Computer)(\s|$)/i;
// Colour codes a program prints, drawn in the theme's colours; every other escape sequence is dropped.
function termAnsi(text){
  const f=document.createDocumentFragment();let cls=[];
  String(text).replace(/\x1b\[[0-9;?]*[A-La-ln-z]/g,'').split(/\x1b\[([0-9;]*)m/).forEach((part,i)=>{
    if(i%2){part.split(';').map(Number).forEach(n=>{if(!n)cls=[];else if(n===39)cls=cls.filter(c=>c<30||c>37);
      else if(n===1||n===2||n===4)cls.push(n);else if(n>=30&&n<=37)cls=cls.filter(c=>c<30||c>37).concat(n);
      else if(n>=90&&n<=97)cls=cls.filter(c=>c<30||c>37).concat(n-60);});return;}
    if(!part)return;
    if(!cls.length){f.appendChild(document.createTextNode(part));return;}
    const sp=document.createElement('span');sp.className=cls.map(c=>'a'+c).join(' ');sp.textContent=part;f.appendChild(sp);});
  return f;
}
function termNear(){const l=$('termLog');return l.scrollHeight-l.scrollTop-l.clientHeight<48;}
function termFollow(){const l=$('termLog');if(!l)return;if(TERM.follow)l.scrollTop=l.scrollHeight;$('btnTermJump').hidden=TERM.follow;}
function termLogStart(title,line){
  const log=$('termLog');if(!log)return;
  if(TERM.cur)termLogEnd('Replaced','',null);
  $('termEmpty').hidden=true;
  const e=document.createElement('div');e.className='tent run';
  e.innerHTML='<div class="tcmd"><span class="tps" aria-hidden="true">$</span><span class="tl"></span><span class="tst">Starting</span></div><pre class="tout"></pre>';
  e.querySelector('.tl').textContent=line;if(title&&title!==line)e.title=title;
  log.appendChild(e);
  while(log.querySelectorAll('.tent').length>60)log.querySelector('.tent').remove();
  TERM.cur={el:e,t0:Date.now()};TERM.follow=true;termFollow();termButtons();
}
function termLogState(text){if(TERM.cur)TERM.cur.el.querySelector('.tst').textContent=text;}
function termLogOut(lines){
  if(!TERM.cur)return;const o=TERM.cur.el.querySelector('.tout');
  lines.forEach(l=>o.appendChild(termAnsi(l+'\n')));termFollow();
}
// why: what the card says. Said here too when the command did not run or gave no result - a red
// "Not started" alone left the person guessing (the agent link off, another task running...).
function termLogEnd(state,kind,text,why){
  if(!TERM.cur)return;const e=TERM.cur.el;
  if(state==='Running'&&kind==='bad')state='Not started';    // busy: another task holds the computer
  if(why&&kind==='bad'&&!/^Failed/.test(state)){const n=document.createElement('div');n.className='tnote';n.textContent=why;e.appendChild(n);}
  if(text!=null){const o=e.querySelector('.tout');o.textContent='';o.appendChild(termAnsi(String(text).replace(/\n+$/,'')));}
  const st=e.querySelector('.tst');st.textContent=state+' \u00b7 '+((Date.now()-TERM.cur.t0)/1000).toFixed(1)+' s';
  st.className='tst'+(kind?' '+kind:'');e.classList.remove('run');TERM.cur=null;termFollow();termButtons();
  if(kind==='ok')termModeCheck();
}
function termButtons(){
  const run=!!TERM.cur;
  // Run stays enabled while one runs: a disabled submit swallows Enter in silence; termRun says why it waits.
  $('btnTermStop').hidden=!run||!!(TASK&&TASK.hidden);$('btnTermRun').setAttribute('aria-disabled',run);
}
// How a command will run, said before it runs: hidden and at once through the Companion, or typed by the board.
function termModeCheck(){
  const m=$('termMode');if(!m)return;
  send({cmd:'companion_list'},r=>{
    const on=(r&&r.status==='ok'&&Array.isArray(r.paired)?r.paired:[]).filter(p=>p.online);
    $('termWho').textContent=on.length?(on[0].name||'Computer')+' \u00b7 '+taskOsLabel():taskOsLabel();
    m.className='termmode '+(on.length?'hidden':'typed');
    m.textContent=on.length?'Runs hidden through HID-Fi Companion - at once':'Typed by the board - about 5 s each';
  });
}
function taskOsLabel(){const o=taskOsKnown()?taskOsName():'';return o==='mac'?'Mac':o==='windows'?'Windows PC':o==='linux'?'Linux computer':'Computer';}
function termRun(){
  const inp=$('termLine'),line=inp.value.trim();
  if(!line)return termHint('Type a command first.');
  if(TASK)return termHint('A command is already running. Wait for it, or press Stop.');
  if(TERM_DANGER.test(line)&&TERM.armed!==line){TERM.armed=line;buzz(12);
    return termHint('This one can delete, restart or shut down. Press Run again to run it.');}
  TERM.armed=null;termHint('');
  TERM.hist=TERM.hist.filter(h=>h!==line).concat(line).slice(-50);TERM.hi=-1;
  try{localStorage.setItem('termHist',JSON.stringify(TERM.hist));}catch(e){}
  inp.value='';
  runTask(line.length>60?line.slice(0,57)+'...':line,line,false,true);
}
function termHint(t){$('termHint').textContent=t;}
function termHistKey(e){
  const inp=$('termLine');
  if(e.key==='ArrowUp'&&TERM.hist.length){e.preventDefault();TERM.hi=TERM.hi<0?TERM.hist.length-1:Math.max(0,TERM.hi-1);inp.value=TERM.hist[TERM.hi];}
  else if(e.key==='ArrowDown'&&TERM.hi>=0){e.preventDefault();TERM.hi++;if(TERM.hi>=TERM.hist.length){TERM.hi=-1;inp.value='';}else inp.value=TERM.hist[TERM.hi];}
  else if(e.key==='c'&&e.ctrlKey&&TERM.cur&&!inp.value){e.preventDefault();taskStop();}
}
function termApply(){
  const l=$('termLog');l.classList.toggle('nowrap',!TERM.wrap);l.style.setProperty('--tsize',TERM.size+'px');
  $('btnTermWrap').setAttribute('aria-pressed',TERM.wrap);
  try{localStorage.setItem('termWrap',TERM.wrap?'1':'0');localStorage.setItem('termSize',TERM.size);}catch(e){}
}
function termFs(on){
  // Full screen from the page itself: an ancestor that blurs makes "fixed" mean its own box, so the
  // terminal is lifted to <body> while full screen and put back after.
  const t=$('term');
  if(on&&t.parentNode!==document.body){TERM.home=t.nextSibling;document.body.appendChild(t);}
  if(!on&&TERM.home!==undefined){$('termCard').insertBefore(t,TERM.home);TERM.home=undefined;}
  t.classList.toggle('fs',on);document.body.classList.toggle('termfs',on);
  const b=$('btnTermFs');b.setAttribute('aria-pressed',on);b.setAttribute('aria-label',on?'Leave full screen':'Full screen');
  b.querySelector('use').setAttribute('href',on?'#i-min':'#i-max');TERM.follow=true;termFollow();
}
function termCopy(){
  const text=[...document.querySelectorAll('#termLog .tent')].map(e=>'$ '+e.querySelector('.tl').textContent+'\n'+e.querySelector('.tout').textContent).join('\n');
  if(!text)return toast('Nothing to copy yet','bad');
  const done=()=>toast('Copied','ok');
  if(navigator.clipboard&&window.isSecureContext)return navigator.clipboard.writeText(text).then(done,()=>toast('Could not copy','bad'));
  const ta=document.createElement('textarea');ta.value=text;document.body.appendChild(ta);ta.select();
  try{document.execCommand('copy');done();}catch(e){toast('Could not copy','bad');}ta.remove();
}
function termInit(){
  if(!$('term'))return;
  termApply();
  $('termIn').onsubmit=e=>{e.preventDefault();termRun();};
  $('termLine').addEventListener('keydown',termHistKey);
  $('termLine').addEventListener('input',()=>{if(TERM.armed&&$('termLine').value.trim()!==TERM.armed){TERM.armed=null;termHint('');}});
  $('btnTermStop').onclick=taskStop;
  $('btnTermWrap').onclick=()=>{TERM.wrap=!TERM.wrap;termApply();};
  $('btnTermBigger').onclick=()=>{TERM.size=Math.min(18,TERM.size+1);termApply();};
  $('btnTermSmaller').onclick=()=>{TERM.size=Math.max(11,TERM.size-1);termApply();};
  $('btnTermCopy').onclick=termCopy;
  $('btnTermClear').onclick=()=>{document.querySelectorAll('#termLog .tent:not(.run)').forEach(e=>e.remove());
    $('termEmpty').hidden=!!document.querySelector('#termLog .tent');termHint('');};
  $('btnTermFs').onclick=()=>termFs(!$('term').classList.contains('fs'));
  $('btnTermJump').onclick=()=>{TERM.follow=true;termFollow();};
  $('termLog').addEventListener('scroll',()=>{TERM.follow=termNear();$('btnTermJump').hidden=TERM.follow;},{passive:true});
  document.addEventListener('keydown',e=>{if(e.key==='Escape'&&$('term').classList.contains('fs'))termFs(false);});
}
// D-35: Wake-on-LAN from the board - for a paired computer asleep (WiFi with Wake on WLAN, or cabled), even one
// the board is not plugged into. The board learns each computer's address while its Companion runs on this network.
function wolList(){
  send({cmd:'companion_list'},r=>{
    const row=$('wolRow'),hint=$('wolHint');if(!row)return;
    const pcs=(r&&r.status==='ok'&&Array.isArray(r.paired))?r.paired:[];
    const can=pcs.filter(p=>p.wake);row.innerHTML='';
    can.forEach(p=>{const b=document.createElement('button');b.className='btn sm';b.dataset.wol=p.id;
      b.innerHTML=ico('wifi','ic-sm')+'Wake '+esc(p.name)+' over WiFi';b.onclick=()=>wolSend(p.id,p.name);row.appendChild(b);});
    row.hidden=!can.length;
    hint.hidden=!pcs.length||can.length===pcs.length;
    hint.textContent='Wake over WiFi: a paired computer shows here once its HID-Fi Companion has run on this network. '+
      'It wakes a computer that is asleep - most laptops cannot be switched on this way once they are shut down.';
  });
}
function wolSend(id,name){
  send({cmd:'wol',id:id},r=>{
    if(r&&r.status==='ok'){toast('Wake sent to '+name+'. A sleeping computer that allows it wakes in a few seconds.','ok');buzz(8);}
    else toast((r&&r.message)||'The board did not send it','bad');
  });
}
// D-36: voice. The board's page is plain HTTP, and a browser lends the microphone only to a secure page, so
// HID-Fi Companion serves a small HTTPS voice page on its screen port (its own certificate - accepted once
// per phone). The window is opened on the tap itself (a popup opened later is blocked), then pointed at the
// Companion with a board-signed ticket. What comes back is text in the search box - nothing runs by itself.
let VOICE_ORIGIN='',VOICE_WIN=null,VOICE_PC='';
// What a phone's browser shows for the computer's own certificate, in its words (Safari differs from Chrome).
function certHelp(){return /iPhone|iPad|iPod/.test(navigator.userAgent)||(/Macintosh/.test(navigator.userAgent)&&navigator.maxTouchPoints>1)?
  'tap Show Details, then visit this website':'choose Advanced, then Proceed';}
// D-36: voice from any tab (the mic in the top bar) - the person stays where they are; what was said comes
// back there. A second tap while one is starting does nothing.
let VOICE_FROM='ai',VOICE_STARTING=0;
function voiceStart(){
  if(Date.now()-VOICE_STARTING<4000)return;
  VOICE_STARTING=Date.now();VOICE_FROM=curView;
  const w=VOICE_WIN=window.open('','hidfi-voice');
  const fail=m=>{VOICE_STARTING=0;try{w&&w.close();}catch(e){}toast(m,'bad');};
  toast('Opening voice on your computer...','ok');
  send({cmd:'companion_list'},r=>{
    // Signed out: the board asks for the PIN itself (askPin); not "no Companion".
    if(r&&r.reply==='auth_required'){VOICE_STARTING=0;try{w&&w.close();}catch(e){}VOICE_WIN=null;return;}
    const on=((r&&r.status==='ok'&&Array.isArray(r.paired))?r.paired:[]).filter(p=>p.online),pc=on.find(p=>p.voice);
    if(!on.length)return fail('Voice needs HID-Fi Companion running on the computer this board is plugged into.');
    // D-36: a Companion from before voice has no voice page - opening it only says "cannot connect"
    // (the owner's iPhone, 2026-12-17). Say what to do instead.
    if(!pc){try{w&&w.close();}catch(e){}VOICE_WIN=null;return voiceNeedsUpdate(on[0].name);}
    VOICE_PC=pc.id;
    send({cmd:'screen_ticket',id:pc.id,for:'voice'},t=>{
      if(!t||t.status!=='ok')return fail((t&&t.message)||'The board did not give a voice ticket.');
      VOICE_ORIGIN='https://'+t.ip+':'+t.port;
      const url=VOICE_ORIGIN+'/voice#'+new URLSearchParams({tn:t.tn,vn:t.vn,ticket:t.ticket,back:location.origin+'/#ai'}).toString();
      if(w&&!w.closed){w.location=url;
        toast('First time on this phone? '+certHelp().replace(/^./,c=>c.toUpperCase())+' - it is your own computer.','ok');return;}
      voiceBlocked(url);
    });
  });
}
// The computer's Companion is from before voice (or its voice page could not start).
function voiceNeedsUpdate(name){
  sheet('Voice','<p>Voice is turned into text by HID-Fi Companion on <b>'+esc(name)+'</b>, and the version there '+
    'does not have it yet.</p><p class="hint">On that computer: click the HID-Fi Companion icon in the menu bar '+
    '(the system tray on Windows), choose <b>Check for updates</b>, then install. Its window then says '+
    '"Voice is ready".</p><button class="btn ok blk" id="voiceOk" style="margin-top:12px">OK</button>',
    ()=>{$('voiceOk').onclick=closeSheet;});
}
// The browser blocked the new tab: one more tap opens it (a tap is always allowed to).
function voiceBlocked(url){
  sheet('Voice','<p class="hint">Voice opens in its own tab, served by HID-Fi Companion on your computer. The first time, '+
    'your phone asks about its certificate: '+certHelp()+'.</p><button class="btn ok blk" id="voiceGo" '+
    'style="margin-top:12px">Open voice</button>',()=>{$('voiceGo').onclick=()=>{VOICE_WIN=window.open(url,'hidfi-voice');closeSheet();};});
}
window.addEventListener('message',ev=>{
  // The voice page's Dashboard button: this page opened it, so this page closes it - Safari then shows this tab
  // (a tab cannot close itself, nor switch tabs by name: both measured on the owner's iPhone 18.7).
  if(VOICE_ORIGIN&&ev.origin===VOICE_ORIGIN&&ev.data&&ev.data.type==='hidfi-voice-close'){
    VOICE_STARTING=0;if(VOICE_WIN&&!VOICE_WIN.closed){try{VOICE_WIN.close();}catch(e){}}return;
  }
  // The voice page's ticket was refused (accepting the certificate the first time can outlast it): a fresh
  // one, sent only to that Companion's page.
  if(VOICE_ORIGIN&&ev.origin===VOICE_ORIGIN&&ev.data&&ev.data.type==='hidfi-voice-ticket'&&VOICE_PC&&ev.source){
    send({cmd:'screen_ticket',id:VOICE_PC,for:'voice'},t=>{
      if(t&&t.status==='ok'&&'https://'+t.ip+':'+t.port===VOICE_ORIGIN)
        try{ev.source.postMessage({type:'hidfi-voice-ticket',tn:t.tn,vn:t.vn,ticket:t.ticket},VOICE_ORIGIN);}catch(e){}
    });
    return;
  }
  if(!VOICE_ORIGIN||ev.origin!==VOICE_ORIGIN||!ev.data||ev.data.type!=='hidfi-voice')return;   // only our Companion's page
  const text=String(ev.data.text||'').slice(0,300).trim();if(!text)return;
  VOICE_STARTING=0;
  voiceHeard(text);
  // Back from voice by itself: this page opened it, so this page may close it (Safari will not let it close itself).
  if(ev.data.back&&VOICE_WIN&&!VOICE_WIN.closed){try{VOICE_WIN.close();}catch(e){}try{window.focus();}catch(e){}}
  toast('Heard: '+text,'ok');buzz(8);
});
// What was said: in the AI tab's search, and - when the person started from another tab - a card right there
// with what matched, so they keep seeing the screen (or whatever they were on). Nothing runs without a tap.
function voiceHeard(text){
  if(talkHeard(text))return;
  // "Play NBX": a task this computer remembers, said by voice, runs at once - no tap, no AI.
  mineMeant(text,(m,v)=>{if(m&&!(TALK&&TALK.busy&&!TALK.over)&&!$('sheet').classList.contains('on')){$('taskAsk').value='';renderTasks();mineRun(m,v||{});toast('Running "'+m.name+'"','ok');}else voiceShow(text);});
}
function voiceShow(text){
  const a=$('taskAsk');a.value=text;renderTasks();
  if(VOICE_FROM==='ai'||curView==='ai'){if(curView!=='ai')go('ai');a.focus();return;}
  // A card already open (a PIN prompt, a task asking to be tapped twice, a form half filled) is never replaced:
  // the words wait in the AI tab's search, and the person is told.
  if($('sheet').classList.contains('on')){toast('Heard: '+text+' - it is in the AI tab','ok');return;}
  const hits=taskMatches(taskQuery().split(/\s+/).filter(Boolean)).slice(0,5),running=!$('taskBanner').hidden;
  sheet('You said','<p class="tsd voicesaid">"'+esc(text)+'"</p>'+
    (running?'<div class="item warnbox" role="alert">'+ico('term')+'<div class="tx"><b>Something is running on the computer: '+
      esc($('taskBannerText').textContent)+'</b><span>Stop it from the bar at the top, or wait for it to finish.</span></div></div>':'')+
    (hits.length?'<div class="vhits" id="voiceHits"></div>':'<p class="hint">No task matches that.</p>')+
    '<div class="row" style="margin-top:12px"><button class="btn" id="voiceToAi">Open in the AI tab</button>'+
    '<button class="btn" id="voiceAsk">'+(hits.length?'Ask ':'Ask ')+esc(aiName())+'</button></div>',
    ()=>{
      const box=$('voiceHits');
      if(box)hits.forEach(t=>{const b=document.createElement('button');b.className='taskrow'+(t.danger?' danger':'');
        b.innerHTML='<span class="tico">'+ico(t.i||'term')+'</span><span class="tx"><b>'+esc(t.t)+'</b><span>'+esc(t.d||'')+'</span></span>'+
          (t.danger?'<span class="tbadge">Asks twice</span>':'');
        b.onclick=()=>pickTask(t,b);box.appendChild(b);});
      $('voiceToAi').onclick=()=>{closeSheet();go('ai');$('taskAsk').focus();};
      $('voiceAsk').onclick=()=>{closeSheet();go('ai');askStart();};
    });
}
// Whether to show the top bar's mic: a computer with voice is online (checked on connect and every 30 s).
function voiceAvail(){
  if(!wsUp||document.hidden)return;
  send({cmd:'companion_list'},r=>{
    if(!r||r.status!=='ok'||!Array.isArray(r.paired))return;
    $('btnVoiceTop').hidden=!r.paired.some(p=>p.online&&p.voice);
  });
}
setInterval(voiceAvail,30000);
function taskStop(){send({cmd:'term_stop'},r=>{if(r&&r.status==='ok'&&!r.stopped)taskBanner(null);});}
// ==================== AN AI USING THE BOARD (D-25) ====================
// The paired computer's AI drives the board through the agent link: every phone says so, by the computer's
// name, and any phone can pause it at once (keys released, its commands refused until resumed).
let AI_WHO='', AI_HELD=false, AI_SEEN=0, aiTimer=0;
function aiPaint(){
  const b=$('aiBanner');if(!b)return;
  const active=AI_WHO&&(Date.now()-AI_SEEN<8000);
  b.hidden=!(active||AI_HELD);
  if(AI_HELD){$('aiBannerText').textContent='The AI'+(AI_WHO?' on '+AI_WHO:'')+' is paused: it cannot type or move the pointer.';$('btnAiHold').textContent='Let it continue';}
  else if(active){$('aiBannerText').textContent='An AI on '+AI_WHO+' is using the board right now.';$('btnAiHold').textContent='Pause the AI';}
  clearTimeout(aiTimer);if(active&&!AI_HELD)aiTimer=setTimeout(aiPaint,8100-(Date.now()-AI_SEEN));
}
function aiUse(who){AI_WHO=who||AI_WHO;AI_SEEN=Date.now();aiPaint();}
function aiHoldToggle(){
  const on=!AI_HELD;
  send({cmd:'agent_hold',on:on},r=>{
    if(r&&r.status==='ok'){AI_HELD=!!r.on;aiPaint();toast(r.on?'The AI is paused':'The AI can continue','ok');buzz(8);}
    else toast((r&&r.message)||'The board did not change it','bad');
  });
}
// ==================== ASK IN YOUR OWN WORDS (D-27) ====================
// Claude on the person's own computer, with their own subscription: the board types `claude -p` (Claude Code)
// into a terminal task (D-24) with a short instruction and the request; Claude answers with ONE command as JSON
// and that answer comes back down the USB cable. The person sees the command and its reason and runs it only
// when they say so; Continue gives Claude what it printed. No API key, no AI on the board, no internet on the
// phone. Claude Code runs with --tools= (none): it answers, it does not act.
const DANGER=/\b(rm\s+-[a-z]*r|rm\s+-[a-z]*f|rmdir|mkfs|dd\s+if=|diskpart|format\s+[a-z]:|shutdown|reboot|halt|sudo|del\s+\/[sq]|rd\s+\/s|Remove-Item\b[^|]*-Recurse|Format-Volume|Clear-Disk|Stop-Computer|Restart-Computer|kill\s+-9|killall|chmod\s+-R|chown\s+-R|>\s*\/dev\/)/i;
const ASK_RULES={
 "windows":"Windows PowerShell 5.1: cmdlets only, never Unix tools (df, du, grep, head, ls -l); first N lines: Select-Object -First N; to fail, exit 1.",
 "mac":"zsh on macOS, BSD flags; find files with mdfind; never walk the whole home folder (find ~, du ~).",
 "linux":"bash on Linux, GNU tools; ss -ltnp for ports; ip a for addresses."
};
const ASK_TITLE='Asking Claude';
let ASK=null;                      // {request, steps:[{command, output, code}], proposal, waiting, pending}
function askPrompt(){
  const os=taskOsName();
  // D-28: Claude does the job a step at a time - a command, or a key the board presses (volume, brightness, media,
  // a shortcut) - and sees each result before the next.
  let p='You do this for the person, one step at a time; each result comes back to you. Reply with ONLY JSON, no code '+
    'fences, no other words - ONE of: {"command":"ONE line, never interactive, for '+(ASK_RULES[os]||'')+' Prefer '+
    'read-only; when nothing is found say so in words","explain":"one plain sentence","danger":true if it deletes, '+
    'kills, shuts down or changes settings} | {"action":"media","key":"volume_up|volume_down|mute|play_pause|next|'+
    'prev|brightness_up|brightness_down","times":1-10,"explain":"..."} | {"action":"press","keys":"a shortcut like '+
    (os==='mac'?'GUI+CTRL+Q':'GUI+L')+'","explain":"..."} | {"question":"..."} if you must ask | {"done":true,'+
    '"summary":"what was done, in plain words"} when the steps below did it. Request: '+ASK.request;
  ASK.steps.forEach((st,i)=>{p+=' | Step '+(i+1)+': '+st.command+' -> exit '+st.code+': '+(st.output||'(nothing)').replace(/\s+/g,' ').slice(-240);});
  // The conversation so far: what was asked back, and what the person answered (a follow-up keeps the context).
  (ASK.chat||[]).forEach(c=>{p+=' | You asked: '+c.q+' -> the person answered: '+c.a;});
  return p;
}
// The prompt as one quoted argument for this computer's shell, piped into Claude Code.
function askLine(){
  const p=askPrompt();
  if(taskOsName()==='windows')return "'"+p.replace(/'/g,"''")+"' | claude -p --model sonnet --tools=";
  return "printf '%s' '"+p.replace(/'/g,"'\\''")+"' | claude -p --model sonnet --tools=";
}
function askReply(){
  const v=($('askReply').value||'').trim();
  if(!ASK||!ASK.pending)return;
  if(!v)return toast('Type your answer','bad');
  if((ASK.chat||[]).length>=6)return toast('That is a long conversation - start a new request with all the details','bad');
  ASK.chat=(ASK.chat||[]).concat([{q:ASK.pending,a:v.slice(0,400)}]);ASK.pending=null;
  $('askReplyRow').hidden=true;askAI();
}
function askShow(why,cmd,run,next){
  $('askReplyRow').hidden=true;
  $('askOut').hidden=false;$('askWhy').textContent=why||'';$('askCmd').textContent=cmd||'';
  $('btnAskRun').hidden=!run;$('btnAskNext').hidden=!next;
  $('taskAskRow').hidden=false;
}
// Option B (D-27): a paired HID-Fi Companion online asks Claude itself - no terminal window, no typing. Its
// ticket gate admits only a board plugged into its own computer, so the answer is about the computer the board
// types into. Anything else (no Companion, another computer, an older app, a dropped socket): type it (askType).
function askAI(){
  if(!taskOsKnown())return askShow('The board does not know which computer this is yet. Choose it in Settings > Computer, then ask again.','',false,false);
  askShow('Asking Claude on the computer...','',false,false);
  send({cmd:'companion_list'},r=>{
    const pcs=(r&&r.status==='ok'&&Array.isArray(r.paired)?r.paired:[]).filter(p=>p.online);
    askViaCompanion(pcs,()=>askType());
  });
}
function askViaCompanion(pcs,fallback){
  const pc=pcs.shift();if(!pc)return fallback();
  send({cmd:'screen_ticket',id:pc.id},t=>{
    if(!t||t.status!=='ok')return askViaCompanion(pcs,fallback);
    let ws,done=false;
    const next=()=>{if(done)return;done=true;try{ws.close();}catch(e){}askViaCompanion(pcs,fallback);};
    const timer=setTimeout(()=>{if(!done){done=true;try{ws.close();}catch(e){}askShow('Claude did not answer in time. Is the computer awake and online? Try again.','',false,false);}},170000);
    try{ws=new WebSocket('ws://'+t.ip+':'+t.port+'/');}catch(e){clearTimeout(timer);return next();}
    ws.onopen=()=>ws.send(JSON.stringify({t:'hello',tn:t.tn,vn:t.vn,ticket:t.ticket}));
    ws.onerror=()=>{clearTimeout(timer);next();};
    ws.onmessage=ev=>{
      let m;try{m=JSON.parse(ev.data);}catch(e){return;}
      if(m.t==='ready')return ws.send(JSON.stringify({t:'ask',prompt:askPrompt()}));
      if(m.t==='error'){clearTimeout(timer);return next();}          // closed (not this computer), busy...
      if(m.t!=='asked')return;
      done=true;clearTimeout(timer);try{ws.close();}catch(e){}
      if(m.error==='no_claude')return askAnswered({phase:'done',code:127},'command not found: claude');
      if(m.error==='timeout')return askAnswered({phase:'timeout'},'');
      if(m.error)return askShow(m.error==='busy'?'Claude is still answering another question on that computer. Try again in a moment.':'That request is too long - start a new one.','',false,false);
      ASK.pc=pc;                         // D-28: its steps run there too, hidden
      ASK.ai=m.ai||'claude';             // D-37: which AI answered
      ASK.waiting=true;askAnswered({phase:'done',code:m.code},String(m.text||''));
    };
  });
}
// Option A: type `claude -p` into a terminal task.
// D-37: the AI that answered, by its name (Claude Code, or Antigravity - Google's successor to Gemini CLI).
function aiName(){return ASK&&ASK.ai==='antigravity'?'Antigravity':'Claude';}
function askType(){
  const line=askLine();
  if(line.length>1500)return askShow('That is too long to type - start a new request.','',false,false);
  askShow('Asking Claude on the computer...','',false,false);
  ASK.waiting=true;
  send({cmd:'term_run',line:line,title:ASK_TITLE,os:taskOsName()},r=>{
    if(r&&r.status==='ok'){TASK={title:ASK_TITLE,typed:Date.now()};taskShow(ASK_TITLE,'Starting...','');$('taskLines').textContent='';termLogStart(ASK_TITLE,line);termLogState('Typed by the board');}
    else{ASK.waiting=false;taskRefused(r||{});askShow($('taskWhy').textContent||((r&&r.message)||'The board did not start it'),'',false,false);}
  });
}
// Claude's answer arrived (the "Asking Claude" task ended): read it, or say what went wrong.
function askAnswered(m,out){
  ASK.waiting=false;
  if(ASK.stopped)return askShow('Stopped. Nothing more will run.','',false,false);   // an answer after Stop is dropped
  if(/command not found|not recognized as the name|No such file or directory.*claude/i.test(out))
    return askShow('No AI on this computer yet. Install Claude Code (claude.com/claude-code) or Google\'s Antigravity CLI (antigravity.google) and sign in - then ask again. The everyday tasks above work without it.','',false,false);
  if(/\/login|not logged in|Invalid API key|authentication/i.test(out))
    return askShow('Claude Code is not signed in on this computer. Open a terminal there, run claude and type /login, then ask again.','',false,false);
  if(/usage limit|rate limit|limit reached|resets at/i.test(out))
    return askShow('Your Claude plan\'s limit is reached for now. Ask again after it resets - the everyday tasks above still work.','',false,false);
  if(m.phase!=='done')return askShow(aiName()+' did not answer in time. Is the computer awake and online? Try again.','',false,false);
  let a=null;try{a=JSON.parse(out.slice(out.indexOf('{'),out.lastIndexOf('}')+1));}catch(e){}
  if(!a)return askShow(aiName()+'\'s answer was not a command. Try asking another way.','',false,false);
  if(a.question){
    // Answered right here: the conversation goes on, with every step so far.
    ASK.pending=String(a.question).slice(0,400);
    askShow(aiName()+' asks: '+ASK.pending,'',false,false);
    $('askReplyRow').hidden=false;$('askReply').value='';$('askReply').focus();return;
  }
  if(a.done)return askShow('Finished. '+(a.summary||''),'',false,false);
  if(a.action==='media'||a.action==='press'){
    const key=String(a.key||''),keys=String(a.keys||'');
    if(a.action==='media'&&!/^(volume_up|volume_down|mute|play_pause|next|prev|brightness_up|brightness_down)$/.test(key))
      return askShow('Claude asked for a key the board does not have. Try asking another way.','',false,false);
    if(a.action==='press'&&!/^[A-Za-z0-9_+]{1,40}$/.test(keys))
      return askShow('Claude asked for a shortcut the board cannot press. Try asking another way.','',false,false);
    ASK.proposal={action:a.action,key:key,keys:keys,times:Math.max(1,Math.min(10,a.times|0||1)),explain:a.explain||'',
      command:a.action==='media'?'media '+key+(a.times>1?' x'+a.times:''):'press '+keys,danger:false};
  }else{
    const cmd=String(a.command||'').trim();
    if(!cmd||/[\r\n]/.test(cmd))return askShow('Claude\'s answer was not a single command. Try asking another way.','',false,false);
    ASK.proposal={command:cmd,explain:a.explain||'',danger:!!a.danger||DANGER.test(cmd)};
  }
  askShow((a.explain||'')+(ASK.proposal.danger?' This one changes or deletes things.':''),ASK.proposal.command,true,false);
  if(askAutoOn()&&!ASK.proposal.danger)askRun(true);     // read-only steps, when the person allowed that
}
function askAutoOn(){try{return localStorage.getItem('askAuto')==='1';}catch(e){return false;}}
// ==================== A CONVERSATION WITH THE COMPUTER'S AI (docs/AI_NEXT.md) ====================
// One request, one Claude on the computer, for as long as it takes: it works with HID-Fi's hands only, HID-Fi judges each
// command, and what needs the person comes here. The computer keeps the conversation: this page only shows it, and gets
// all of it again after a lock, a reload or a lost line. An older Companion, or none: the old way (askOld).
let TALK=null,talkLook=0;   // talkLook: counts what makes a quiet look for the conversation before pointless
// ---- waking the computer first (D-43) ----
// "Turn on my PC and play NBX": the first half is the board's to do. What is left is what the computer is asked.
const WAKE_ASK=/^\s*(?:please\s+)?(?:(?:turn|switch|power)\s+on|wake(?:\s+up)?|(?:turn|switch|power|wake)(?=\s+(?:my|the|this)?\s*(?:pc|computer|mac|macbook|laptop)\s+(?:on|up)\b))\s+(?:(?:my|the|this)\s+)?(?:pc|computer|mac|macbook|laptop)(?:\s+(?:on|up))?\s*(?:$|[.!]\s*$|(?:,|\band\b|\bthen\b)[\s,]*(?:(?:and|then)\b[\s,]*)*)/i;
function wakeSplit(q){const m=WAKE_ASK.exec(q);return m?{wake:true,rest:q.slice(m[0].length).trim()}:{wake:false,rest:q};}
const WAKE_FOR=90000;
// The computers that could be asleep, when the board can tell: {pcs,usb}; null: nothing here is asleep.
// usb: the one this board is plugged into has suspended its USB. Never asked first: a computer that answers is awake.
function asleep(cb){
  send({cmd:'status'},d=>{
    if(!d||d.usb_suspended===undefined)return cb(null);
    send({cmd:'companion_list'},r=>{
      const pcs=(r&&r.status==='ok'&&Array.isArray(r.paired)?r.paired:[]).slice().sort((a,b)=>(a.seen_s===undefined?1e9:a.seen_s)-(b.seen_s===undefined?1e9:b.seen_s));
      const usb=!!d.usb_suspended,off=d.usb_mounted===false;
      if(!pcs.length||!(usb||off))return cb(null);       // awake: its app is not running, and a wake would not start it
      cb({pcs:pcs,usb:usb});
    });
  });
}
// Wakes it, shows that, and goes on with `first` when its Companion answers. `what` is what the person asked.
function wakeThen(pc,usb,what,first){
  if(TALK)talkClose();
  const me=TALK={waking:true,conv:0,upto:0,ev:[],need:null,busy:true,over:false,tries:0,ws:null,pc:pc,t0:Date.now()};
  $('askOut').hidden=true;$('talkLog').textContent='';$('talkCard').hidden=false;$('taskAsk').value='';renderTasks();
  talkEvent({t:'asked_for',text:what});talkEvent({t:'step',n:0,why:'Waking '+pc.name,command:'wake'});
  const row=$('talkLog').querySelector('.tstep');row.querySelector('.cmd').remove();
  talkPaint();$('talkCard').scrollIntoView({block:'nearest'});
  const mine=()=>TALK===me&&!me.over;
  let refused=false,sent=false;
  const knock=()=>{
    if(usb)send({cmd:'system',action:'wake'},r=>{if(r&&r.status==='ok'){if(r.was_suspended&&!r.remote_wakeup)refused=true;else sent=true;}});
    if(pc.wake)send({cmd:'wol',id:pc.id},r=>{if(r&&r.status==='ok')sent=true;});
  };
  const failed=()=>{
    if(!mine())return;
    talkEvent({t:'step_done',n:0,code:1,text:'',ms:Date.now()-me.t0});
    $('talkLog').appendChild(talkEl('p','tnote',!sent&&refused?pc.name+' does not let this board wake it. Wake it yourself, then ask again.'+(OS==='win'?' To allow it for next time: Device Manager > the HID keyboard > Power Management > allow it to wake the computer.':''):
      !sent&&!pc.wake?'The board cannot reach '+pc.name+': it is off, or not on the USB cable. Switch it on, then ask again.':
      pc.name+' did not wake. If it is shut down, only its power button starts it. If it is awake, check that HID-Fi Companion is running there.'));
    const b=talkEl('button','chip twake','Try again');b.type='button';b.onclick=()=>{TALK=null;wakeThen(pc,usb,what,first);};$('talkLog').appendChild(b);
    me.over=true;me.busy=false;talkPaint();
  };
  const look=()=>{
    if(!mine())return;
    const age=Date.now()-me.t0;
    if(age>WAKE_FOR||(age>12000&&!sent))return failed();
    send({cmd:'companion_list'},r=>{
      if(!mine())return;
      const now=(r&&Array.isArray(r.paired)?r.paired:[]).find(p=>p.id===pc.id&&p.online);
      const again=()=>{if(mine())setTimeout(look,2000);};
      if(!now)return again();
      if(!first){talkClose();mineLoad();return toast(pc.name+' is awake','ok');}
      talkOpen(now,first,again);           // it answers a moment after it is back: asked until it does
    });
  };
  knock();setTimeout(()=>{if(mine())knock();},6000);setTimeout(look,2500);
}
// Nothing answered. Asleep: wake it (`first` comes after). Otherwise: `or`.
function wakeOr(what,first,or){
  asleep(a=>{
    if(!a)return or();
    // On the cable: the one seen last here. Off it: the board can only call one it has learned.
    const can=a.usb?a.pcs.slice(0,1):a.pcs.filter(p=>p.wake);
    if(!can.length)return a.pcs.length===1?wakeThen(a.pcs[0],a.usb,what,first):or();
    if(can.length===1)return wakeThen(can[0],a.usb,what,first);
    sheet('Which computer?','<p class="hint">None of them answers. The board can wake these over the network.</p><div class="row" id="wakeWhich" style="margin-top:14px"></div>',()=>{
      can.forEach(p=>{const b=talkEl('button','btn',p.name);b.type='button';b.onclick=()=>{closeSheet();wakeThen(p,false,what,first);};$('wakeWhich').appendChild(b);});});
  });
}
function talkStart(q,fresh){
  const said=q,w=wakeSplit(q);q=w.rest;if(q)talkLook++;
  if(!taskOsKnown())return askShow('The board does not know which computer this is yet. Choose it in Settings > Computer, then ask again.','',false,false);
  send({cmd:'companion_list'},r=>{
    const pcs=(r&&r.status==='ok'&&Array.isArray(r.paired)?r.paired:[]).filter(p=>p.online);
    if(!q){                                   // only "turn on my PC"
      if(pcs.length)return toast(pcs[0].name+' is already awake','ok');
      return wakeOr(said,null,()=>askShow('The board sees no computer asleep that it could wake.','',false,false));
    }
    const first={t:'task',request:q,fresh:!!fresh};
    const next=()=>{const pc=pcs.shift();if(!pc)return wakeOr(said,first,()=>askOld(q));talkOpen(pc,first,next);};
    next();
  });
}
// The AI tab is in front and the board answers: by a tap, or because the page began there (a reload, the phone's icon) and
// has just been let in. The tap alone was not enough: after a reload the remembered tasks were missing (2026-12-23).
// Called once signed in: without a PIN the board opens no way to the computer (pin_required), so there is nothing to load.
function aiArrive(){if(curView==='ai'&&wsUp&&authOK){termModeCheck();talkResume();mineLoad();}}
// The conversation this computer already has, if any (this page was reloaded, or another phone began it).
function talkResume(){
  // Given up on while the phone slept or the WiFi was away: asked for once more, now that somebody looks.
  if(TALK&&TALK.lost&&!TALK.ws&&wsUp){const was=TALK;was.lost=false;return talkOpen(was.pc,{t:'task_since',conv:was.conv,from:0,back:1},()=>{was.lost=true;});}
  if(TALK||!wsUp)return;
  // Somebody who asks something before this is answered wants that, not the answer to the request before (2026-12-24).
  const n=++talkLook,still=()=>n===talkLook&&!TALK;
  send({cmd:'companion_list'},r=>{
    if(!still()||!r||r.status!=='ok'||!Array.isArray(r.paired))return;
    const pc=r.paired.find(p=>p.online);if(pc)talkOpen(pc,{t:'task_since',conv:0,from:0},()=>{},still);
  });
}
// A Mini was asked for something on a computer, and the board says so: its questions are answered here. A conversation that is
// open on this page brings its own news; one that is over makes room, but only once there is another.
function talkElsewhere(){
  const was=TALK;if(!wsUp||!authOK||(was&&(was.ws||was.waking||!was.over)))return;
  const n=++talkLook,still=()=>n===talkLook&&TALK===was;
  send({cmd:'companion_list'},r=>{
    if(!still()||!r||r.status!=='ok'||!Array.isArray(r.paired))return;
    r.paired.filter(p=>p.online).forEach(pc=>talkOpen(pc,{t:'task_since',conv:0,from:0,look:1},()=>{},still));
  });
}
function talkOpen(pc,first,otherwise,still){
  send({cmd:'screen_ticket',id:pc.id},t=>{
    if(still&&!still())return;
    if(!t||t.status!=='ok')return otherwise();
    let ws,known=false,puts=false;
    try{ws=new WebSocket('ws://'+t.ip+':'+t.port+'/');}catch(e){return otherwise();}
    const no=()=>{if(!known){known=true;clearTimeout(old);try{ws.close();}catch(e){}otherwise();}};
    const old=setTimeout(no,8000);
    ws.onopen=()=>ws.send(JSON.stringify({t:'hello',tn:t.tn,vn:t.vn,ticket:t.ticket}));
    ws.onmessage=ev=>{
      let m;try{m=JSON.parse(ev.data);}catch(e){return;}
      if(m.t==='ready'){puts=!!m.puts;return m.talks?ws.send(JSON.stringify(first)):no();}      // an app from before this
      if(m.t==='error')return no();
      if(known&&(!TALK||TALK.ws!==ws))return;       // closed here meanwhile, or another one took its place
      if(m.t==='press_go')return talkPress(m);
      if(m.t==='press_inserted')return void(TALK&&TALK.putCb&&TALK.putCb(m));
      if(m.t==='recipes'){const cb=TALK&&TALK.mineCb;if(cb){TALK.mineCb=null;cb(m);}else if(!known){no();mineGot(m);}else mineGot(m);return;}
      if(m.t!=='task')return;
      clearTimeout(old);
      if(m.none){known=true;if(first.look)try{ws.close();}catch(e){}else if(first.t==='task_since'&&TALK&&TALK.ws===null)talkGone('closed');return;}
      // Too late, or this conversation is open on another line already: it would be shown twice.
      if(!known&&((still&&!still())||(first.t==='task_since'&&TALK&&(TALK.ws||first.look)&&TALK.conv===m.conv))){known=true;try{ws.close();}catch(e){}return;}
      if(!known){known=true;
        if(TALK&&TALK.waking)toast(pc.name+' is awake','ok');
        if(!TALK||TALK.waking||first.back||first.t!=='task_since'||TALK.conv!==m.conv)TALK={conv:m.conv,upto:0,ev:[],need:null,busy:false,over:false,tries:0};
        TALK.pc=pc;TALK.ws=ws;TALK.puts=puts;TALK.putCb=null;TALK.tries=0;$('talkCard').hidden=false;
        if(first.t==='task'){$('taskAsk').value='';renderTasks();$('askOut').hidden=true;}
        if(first.t!=='task_since')$('talkCard').scrollIntoView({block:'nearest'});}     // asked from further down, too: the list of remembered tasks
      if(m.conv!==TALK.conv){TALK.conv=m.conv;TALK.ev=[];$('talkLog').textContent='';TALK.over=false;TALK.need=TALK.screen=null;}
      if(!TALK.ev.length)$('talkLog').textContent='';
      const follow=talkAtEnd();TALK.upto=m.upto;(m.events||[]).forEach(talkEvent);talkPaint();if(follow)talkFollow();
    };
    ws.onclose=ws.onerror=()=>{
      if(!known){known=true;clearTimeout(old);return otherwise();}
      if(!TALK||TALK.ws!==ws)return;
      TALK.ws=null;if(TALK.over)return;
      const wait=Math.min(15000,1000*Math.pow(2,TALK.tries++));talkPaint();
      setTimeout(()=>{if(TALK&&!TALK.ws&&!TALK.over)talkOpen(TALK.pc,{t:'task_since',conv:TALK.conv,from:TALK.upto},()=>{if(TALK&&!TALK.ws&&TALK.tries<8){TALK.tries++;setTimeout(talkAgain,4000);}else talkGone();});},wait);
    };
  });
}
// Somebody who sees the end of the conversation goes on seeing it; somebody who scrolled up to read is left there.
function talkBelow(){const l=$('talkLog').lastElementChild,m=document.querySelector('main');      // how far its end is under the edge; the tab bar covers main's padding
  return l?l.getBoundingClientRect().bottom-m.getBoundingClientRect().bottom+(parseFloat(getComputedStyle(m).paddingBottom)||0):0;}
function talkAtEnd(){return curView==='ai'&&!!$('talkLog').lastElementChild&&talkBelow()<40;}
function talkFollow(){const by=talkBelow();if(by>0&&!TALK.need)document.querySelector('main').scrollTop+=by+8;}
function talkAgain(){if(TALK&&!TALK.ws&&!TALK.over)talkOpen(TALK.pc,{t:'task_since',conv:TALK.conv,from:TALK.upto},()=>talkGone());}
// 'closed': the computer answers and no longer keeps it. Else it does not answer - for now.
function talkGone(why){
  if(!TALK)return;
  if(TALK.goneNote){TALK.goneNote.remove();TALK.goneNote=null;TALK.over=false;}
  if(!TALK.over){talkEvent({t:'ended',reason:why||'gone',text:''});TALK.goneNote=$('talkLog').lastElementChild;TALK.lost=!why;}
  talkPaint();
}
function talkSay(m){if(TALK&&TALK.ws){try{TALK.ws.send(JSON.stringify(m));return true;}catch(e){}}toast('The computer is not answering just now - it is being asked again','bad');return false;}
// A new mark in place of the turning one: Safari on the iPhone went on turning the same element after its class had changed,
// and every tick stood crooked (seen on the owner's phone, 2026-12-23).
function talkDot(old,icon,bad){const n=talkEl('i','tdot'+(bad?' bad':''));n.innerHTML=ico(icon,'ic-sm');old.replaceWith(n);}
function talkEl(tag,cls,text){const e=document.createElement(tag);if(cls)e.className=cls;if(text!==undefined)e.textContent=text;return e;}
const TALK_END={left:'It is done here.',stopped:'Stopped. Nothing more runs.',gone:'The computer does not answer just now. This goes on when it can be reached again.',
  closed:'This conversation is closed on the computer. Ask something new any time.',
  no_ai:'No AI on this computer yet. Install Claude Code (claude.com/claude-code) and sign in, then ask again. The everyday tasks below work without it.',
  not_signed_in:'Claude Code is not signed in on this computer. Open a terminal there, run claude and type /login, then ask again.',
  limit:'Your Claude plan\'s limit is reached for now. Ask again after it resets - the everyday tasks below still work.',
  too_long:'That is too long for one request. Say it shorter.'};
function talkEvent(e){
  const log=$('talkLog');TALK.ev.push(e);
  if(e.t==='asked_for'){log.appendChild(talkEl('div','tme',e.text));TALK.busy=true;TALK.over=false;TALK.worked=0;TALK.mine=!!e.mine;TALK.by=e.by||'';
    if(e.from)TALK.from=e.from;if(e.change)log.appendChild(talkEl('p','tnote','A change to "'+e.from.name+'": it is done once this way, then you can keep it.'));
    TALK.asked=e.mine&&e.asked?e.text:'';if(TALK.asked)log.appendChild(talkEl('p','tnote','You taught it this: "'+e.name+'"'));}
  else if(e.t==='recipe'){TALK.busy=false;TALK.worked=0;TALK.think='';log.querySelectorAll('.tkeep').forEach(k=>k.remove());talkRecipe(e);}
  else if(e.t==='kept'){const k=log.querySelector('.tkeep');if(k)k.parentNode.replaceChild(talkKept(e.updated,e.name),k);}      // here before a reload, or on another phone
  else if(e.t==='step'){
    const d=talkEl('details','tstep'),s=talkEl('summary');d.dataset.n=e.n;
    s.appendChild(talkEl('i','tdot run'));s.appendChild(talkEl('span','',e.why||'Working'));s.appendChild(talkEl('em'));
    d.appendChild(s);d.appendChild(talkEl('pre','cmd',(/^(press |type "|look at the screen)/.test(e.command)?'':'$ ')+e.command));log.appendChild(d);TALK.busy=true;
  }else if(e.t==='step_done'){
    if(!e.code)TALK.worked=(TALK.worked||0)+1;
    const all=log.querySelectorAll('.tstep[data-n="'+(e.n|0)+'"]'),d=all[all.length-1];
    if(d){talkDot(d.querySelector('.tdot'),e.code?'info':'check',!!e.code);
      d.querySelector('em').textContent=e.ms>=950?(e.ms/1000).toFixed(e.ms<9500?1:0)+' s':'';
      if(e.text)d.appendChild(talkEl('pre','',e.text));}
  }else if(e.t==='press'){if(TALK.ws)try{TALK.ws.send(JSON.stringify({t:'press_take',id:e.id}));}catch(x){}}   // an old one is no longer given out
  else if(e.t==='need_allow'||e.t==='need_answer')talkNeed(e);
  else if(e.t==='said'){const p=talkEl('div','tsaid');p.innerHTML=mdLite(e.text);log.appendChild(p);TALK.busy=false;}
  else if(e.t==='ended'){
    log.querySelectorAll('.tdot.run').forEach(i=>talkDot(i,'stop',true));
    log.appendChild(talkEl('p','tnote',TALK_END[e.reason]||('It could not go on'+(e.text?': '+e.text.slice(0,200):'.'))));
    TALK.busy=false;TALK.over=true;
  }
  // The computer itself asks something, for a permission say, and holds the command: only somebody at it can answer
  if(TALK.screen&&e.reason!=='gone'){TALK.screen.remove();TALK.screen=null;}
  if(e.t==='on_screen'&&e.open){
    const c=TALK.screen=talkEl('div','tneed');c.setAttribute('role','status');
    c.appendChild(talkEl('b','','A question is on the computer\'s screen'));
    c.appendChild(talkEl('p','','The computer itself wants your permission for this. Choose there, then it goes on by itself.'));log.appendChild(c);buzz(20);
  }
  if(e.t!=='need_allow'&&e.t!=='need_answer'&&TALK.need)talkNeedOver('');   // answered, here or on another phone
}
// ---- real keys for the AI (D-44): the computer hands a pressing to one page, once; this page passes it to the board ----
function talkPress(m){
  const me=TALK,ws=TALK&&TALK.ws,todo=Array.isArray(m.do)?m.do.slice(0,12):[];let at=-1;
  const end=(ok,text)=>{try{ws.send(JSON.stringify({t:'pressed',id:m.id,ok:ok,text:text||''}));}catch(e){}};
  const next=()=>{
    if(TALK!==me||me.over)return end(false,'stopped');
    if(AI_HELD)return end(false,'the person paused the AI on the board');
    const d=todo[++at];if(!d)return end(true);
    // No key makes it (Tamil, an emoji), or it is longer than the board takes: the computer puts that one in, in its turn (D-58).
    const put=()=>{
      if(!me.puts)return end(false,'no key of the computer\'s keyboard makes some of these letters - a newer HID-Fi Companion on it can type them');
      me.putCb=a=>{me.putCb=null;a.ok?setTimeout(next,150):end(false,a.text||'it could not be typed');};
      try{ws.send(JSON.stringify({t:'press_insert',id:m.id,n:at}));}catch(e){me.putCb=null;}
    };
    if(d.text&&new TextEncoder().encode(d.text).length>3900)return put();
    const o=d.keys?{cmd:'press',keys:d.keys}:d.text?{cmd:'type',text:d.text,whole:true}:d.media?{cmd:'media',key:d.media}:null;
    if(!o)return end(false,'this dashboard does not know that');
    send(o,r=>{
      if(d.text&&r&&r.error==='not_whole')return put();
      if(!r||r.status!=='ok')return end(false,(r&&r.message)||'the board did not answer');
      if(r.unknown&&r.unknown.length)return end(false,'the board does not know '+[].concat(r.unknown).join(', '));
      if(r.skipped)return end(false,'some characters could not be typed');
      // Text is typed after the answer: what comes next waits for its last key.
      setTimeout(next,d.text?150+(r.queued||d.text.length)*1000/(r.cps||50)*1.3:120);
    });
  };
  if(ws)next();
}
function talkNeed(e){
  const c=talkEl('div','tneed');c.setAttribute('role','group');
  if(e.t==='need_allow'){
    const who=TALK.by||aiName(),see=e.what==='see',press=e.what==='press',inApp=press&&(/\nin (.+)$/.exec(e.command||'')||[])[1];
    c.appendChild(talkEl('b','',see?'May '+who+' see your screen?':press?(e.once?'Press these keys?':'May it press keys for this task?'):e.once?'Check this one first':'May it change things for this task?'));
    c.appendChild(talkEl('p','',(e.why?e.why+'. ':'')+(see?'A picture of the whole screen goes to '+who+', now and when it needs one again for this task. Close what it should not see.':
      press&&e.once?(inApp?'The board presses them only while '+inApp+' is in front. ':'The board presses them in whatever is in front on the computer. ')+'Typing and Enter can run or send something, so it is asked every time.':
      e.once?'It can delete, end something, use admin rights or send data out - so it is asked every time.'
      :'Your yes covers ordinary changes until this task is done. Deleting is always asked again.')));
    if(e.command)c.appendChild(talkEl('pre','',e.command));
    const r=talkEl('div','row'),y=talkEl('button','btn'+(e.once?'':' ok'),e.once?'Allow this once':'Allow for this task'),n=talkEl('button','btn','No');
    y.onclick=()=>talkAllow(true);n.onclick=()=>talkAllow(false);r.appendChild(y);r.appendChild(n);c.appendChild(r);
  }else{
    c.appendChild(talkEl('b','',e.question));
    if(e.choices&&e.choices.length){const k=talkEl('div','tpick');e.choices.forEach(x=>{const b=talkEl('button','chip',x);b.onclick=()=>talkAnswer(x);k.appendChild(b);});c.appendChild(k);}
    const r=talkEl('div','pwrow'),i=talkEl('input'),b=talkEl('button','btn ok','Send');
    i.className='tsinput';i.placeholder='Your answer';i.setAttribute('aria-label','Your answer');i.autocomplete='off';i.enterKeyHint='send';i.maxLength=1000;
    i.onkeydown=k=>{if(k.key==='Enter'){k.preventDefault();b.click();}};
    b.onclick=()=>{const v=i.value.trim();if(!v)return toast('Type your answer','bad');talkAnswer(v);};
    r.appendChild(i);r.appendChild(b);c.appendChild(r);
  }
  $('talkLog').appendChild(c);TALK.need={id:e.id,allow:e.t==='need_allow',once:!!e.once,see:e.what==='see',el:c};buzz(20);
  if(curView==='ai')setTimeout(()=>{if(c.parentNode)c.scrollIntoView({block:'nearest'});},60);   // all of it, its buttons too
  if(curView!=='ai')toast((aiName())+' needs an answer from you - in the AI tab','warn');
}
function talkNeedOver(text){const n=TALK.need;if(!n)return;TALK.need=null;if(text)n.el.parentNode.replaceChild(talkEl('p','tnote',text),n.el);else n.el.remove();}
function talkAllow(yes){const n=TALK&&TALK.need;if(!n||!n.allow||!talkSay({t:'allow',id:n.id,yes:yes}))return;talkNeedOver(yes?(n.see?'You let it see the screen for this task.':n.once?'You allowed this one.':'You allowed changes for this task.'):'You said no.');talkPaint();}
function talkAnswer(v){const n=TALK&&TALK.need;if(!n||n.allow||!talkSay({t:'answer',id:n.id,text:v}))return;
  const q=n.el.querySelector('b').textContent;talkNeedOver(q);$('talkLog').appendChild(talkEl('div','tme',v));talkPaint();}
// ---- remembered tasks (AUPT): the computer keeps them (src/recipe.rs); a run needs no AI ----
let MINE=[],mineKnown=false;      // known: the computer said which there are
// One question to the computer that keeps them; `cb` gets the answer, or null.
function mineAsk(m,cb){
  if(TALK&&TALK.ws&&talkSay(m)){TALK.mineCb=cb;return;}
  send({cmd:'companion_list'},r=>{
    const pc=(r&&r.status==='ok'&&Array.isArray(r.paired)?r.paired:[]).find(p=>p.online);if(!pc)return cb(null);
    send({cmd:'screen_ticket',id:pc.id},t=>{
      if(!t||t.status!=='ok')return cb(null);
      let ws,done=false;const end=x=>{if(done)return;done=true;clearTimeout(late);try{ws.close();}catch(e){}cb(x);};
      const late=setTimeout(()=>end(null),8000);
      try{ws=new WebSocket('ws://'+t.ip+':'+t.port+'/');}catch(e){return end(null);}
      ws.onopen=()=>ws.send(JSON.stringify({t:'hello',tn:t.tn,vn:t.vn,ticket:t.ticket}));
      ws.onerror=ws.onclose=()=>end(null);
      ws.onmessage=ev=>{let x;try{x=JSON.parse(ev.data);}catch(e){return;}
        if(x.t==='ready')return x.talks?ws.send(JSON.stringify(m)):end(null);
        if(x.t==='recipes')end(x);else if(x.t==='error')end(null);};
    });
  });
}
function mineGot(x){if(x&&Array.isArray(x.list)){MINE=x.list;mineKnown=true;$('tAskAuto').hidden=true;      // that app judges each command itself
  $('mineAsleep').hidden=true;
  try{localStorage.setItem('mineN',MINE.length);}catch(e){}minePaint();}}
// They are kept on the computer: while it sleeps, say so and offer to wake it, instead of showing none.
function mineLoad(){mineAsk({t:'recipes'},x=>{
  if(x)return mineGot(x);
  let had=0;try{had=+localStorage.getItem('mineN')||0;}catch(e){}
  if(had)asleep(a=>{if(!a||curView!=='ai')return;MINE=[];minePaint();$('mineBox').hidden=false;$('mineAsleep').hidden=false;
    $('mineAsleepText').textContent=a.pcs[0].name+' is asleep. Your remembered tasks are kept there.';});
});}
function mineMatches(){
  const q=taskQuery().split(/\s+/).filter(w=>w&&!TASK_FILLER.has(w));
  if(!q.length)return MINE;
  const hay=m=>(m.name+' '+(m.says||[]).join(' ')+' '+(m.params||[]).map(p=>p.default).join(' ')).toLowerCase();
  return MINE.filter(m=>q.filter(w=>hay(m).includes(w)).length*2>=q.length);
}
function minePaint(){
  const l=mineMatches(),box=$('mineList');$('mineBox').hidden=!l.length&&$('mineAsleep').hidden;box.textContent='';
  l.forEach(m=>{const b=document.createElement('button');b.className='taskrow';b.type='button';
    const d=(m.params||[]).map(p=>p.default).filter(Boolean).join(', ');
    b.innerHTML='<span class="tico">'+ico('heart')+'</span><span class="tx"><b>'+esc(m.name)+'</b><span>'+esc(d||(m.says||[])[0]||'Runs without any AI')+'</span></span>'+
      (m.asks?'<span class="tbadge">Asks first</span>':'')+'<span class="go">'+ico('play')+'</span>';
    b.onclick=()=>mineSheet(m);box.appendChild(b);});
}
function rBlanks(m,id){return (m.params||[]).map((p,i)=>'<label class="rblank"><span>'+esc(p.ask)+'</span><input class="tsinput" id="'+id+i+'" value="'+esc(p.default)+'" autocomplete="off" spellcheck="false" maxlength="300"></label>').join('');}
// A step is a command, or keys for one app (D-45).
function rKeys(s){return s.press.map(p=>p.keys?'press '+p.keys.toUpperCase():p.text?'type "'+p.text+'"':'press '+String(p.media||'').replace(/_/g,' ')).join('\n')+(s.app?'\nin '+s.app:'');}
function rSteps(m){return '<ol class="rsteps">'+m.steps.map(s=>'<li>'+esc(s.why)+'<pre>'+esc(s.press&&s.press.length?rKeys(s):s.run)+'</pre></li>').join('')+'</ol>';}
// Which remembered task do these words mean, beyond doubt? The computer decides (src/recipe.rs), nothing runs yet.
// No answer in 3 s counts as "none", and an answer after that is dropped: words are never lost, a task never starts late.
function mineMeant(text,done){
  if(!MINE.length)return done(null);
  text=wakeSplit(text).rest;if(!text)return done(null);
  let over=false;const cb=(m,v)=>{if(over)return;over=true;clearTimeout(late);done(m,v);},late=setTimeout(()=>cb(null),3000);
  mineAsk({t:'recipe_meant',text:text},x=>{const w=x&&x.meant,m=w&&MINE.find(r=>r.id===w.id);cb(m||null,w&&w.values);});
}
// Words that came with a link (the phone's Shortcut, the voice page): shown ready to run, never run by themselves -
// any page can hold a link.
function mineOffer(text,left){
  if(!wsUp||!authOK){if(left>0)setTimeout(()=>mineOffer(text,left-1),500);return;}
  mineAsk({t:'recipes'},x=>{mineGot(x);mineMeant(text,(m,v)=>{if(m&&!$('sheet').classList.contains('on'))mineSheet(m,v);});});
}
function mineSheet(m,given){
  if(given)m=Object.assign({},m,{params:(m.params||[]).map(p=>Object.assign({},p,{default:given[p.name]||p.default}))});
  sheet(m.name,'<p class="tsd">'+((m.params||[]).length?'Change what you like, or just run it.':'Runs on the '+esc(taskWhere())+', without any AI.')+'</p>'+
    rBlanks(m,'mv')+(m.asks?'<p class="hint">One of its steps types, deletes or sends something, so it asks you first each time.</p>':'')+
    '<button class="btn ok blk tsgo" id="btnMineRun">Run it</button>'+
    '<details class="tscmd"><summary>What it does, and change it</summary><label class="rblank"><span>Its name</span><input class="tsinput" id="mineName" value="'+esc(m.name)+'" maxlength="60" autocomplete="off"></label>'+rSteps(m)+
    '<label class="rblank"><span>Add to it, or change what it does</span><input class="tsinput" id="mineChange" placeholder="and also set the volume to 30" autocomplete="off" maxlength="2000" enterkeyhint="send"></label><button class="btn blk" id="btnMineChange">'+esc(aiName())+' tries it this way</button>'+
    '<div class="row" style="margin-top:14px"><button class="btn" id="btnMineSave">Save the name and these values</button><button class="btn" id="btnMineForget">Forget it</button></div></details>',
    ()=>{
      const vals=()=>(m.params||[]).map((p,i)=>$('mv'+i).value.trim());
      $('btnMineRun').onclick=()=>{const v={};vals().forEach((x,i)=>{v[m.params[i].name]=x;});closeSheet();mineRun(m,v);};
      const change=()=>{const t=$('mineChange').value.trim();if(!t)return $('mineChange').focus();closeSheet();mineStart({t:'recipe_change',id:m.id,text:t},t);};
      $('btnMineChange').onclick=change;$('mineChange').onkeydown=k=>{if(k.key==='Enter'){k.preventDefault();change();}};
      $('btnMineSave').onclick=()=>{
        const n=JSON.parse(JSON.stringify(m));delete n.asks;n.name=$('mineName').value.trim();vals().forEach((x,i)=>{if(x)n.params[i].default=x;});
        mineAsk({t:'recipe_save',recipe:n},x=>{mineGot(x);if(x&&x.saved){closeSheet();toast('Saved','ok');}else toast(x&&x.error?'Not saved: '+x.error:'The computer did not answer','bad');});};
      let armed=0;
      $('btnMineForget').onclick=()=>{const b=$('btnMineForget');
        if(Date.now()-armed>5000){armed=Date.now();b.textContent='Tap again to forget it';return;}
        mineAsk({t:'recipe_forget',id:m.id},x=>{mineGot(x);if(x&&!x.error){closeSheet();toast('Forgotten','ok');}else toast('The computer did not answer','bad');});};
    });
}
function mineRun(m,values){
  const v=(m.params||[]).map(p=>(values||{})[p.name]||p.default).filter(Boolean).join(', ');
  mineStart({t:'recipe_run',id:m.id,values:values},m.name+(v?': '+v:''));
}
// A run of a remembered task, or a change to it: a conversation of its own.
function mineStart(msg,what){
  if(TALK&&TALK.busy&&!TALK.over)return toast('It is still working on something else - stop that first','bad');
  if(TALK)talkClose();
  talkLook++;
  send({cmd:'companion_list'},r=>{
    const pc=(r&&r.status==='ok'&&Array.isArray(r.paired)?r.paired:[]).find(p=>p.online);
    if(!pc)return wakeOr(what,msg,()=>toast('HID-Fi Companion is not running on the computer','bad'));
    talkOpen(pc,msg,()=>wakeOr(what,msg,()=>toast('The computer did not start it - try again','bad')));
  });
}
// What the AI wrote down, to look at before it is kept.
function talkKept(updated,name){return talkEl('p','tnote',(updated?'Updated "':'Kept as "')+name+'". Find it under Remembered, below.');}
function talkRecipe(e){
  const m=e.recipe;
  if(!m)return $('talkLog').appendChild(talkEl('p','tnote','This one cannot be remembered: '+(e.problem||'it does not repeat')));
  const c=talkEl('div','tkeep'),was=TALK&&TALK.from&&(!mineKnown||MINE.some(r=>r.id===TALK.from.id))?TALK.from:null;c.setAttribute('role','group');
  c.innerHTML=(was?'<b>Update "'+esc(was.name)+'"?</b><p>It then runs this new way, by itself and without any AI. Or keep both.</p>':'<b>Keep this task?</b><p>From now on it runs by itself, without any AI, and looks things up fresh each time.</p>')+
    '<label class="rblank"><span>Its name</span><input class="tsinput" id="keepName" value="'+esc(was?was.name:m.name)+'" maxlength="60" autocomplete="off"></label>'+rBlanks(m,'kv')+
    '<details class="tscmd"><summary>Its '+m.steps.length+' step'+(m.steps.length===1?'':'s')+'</summary>'+rSteps(m)+'</details>'+
    '<div class="row"><button class="btn ok" id="btnKeep">'+(was?'Update it':'Keep it')+'</button>'+(was?'<button class="btn" id="btnKeepNew">Keep both</button>':'')+'<button class="btn" id="btnKeepNot">Not now</button></div>';
  $('talkLog').appendChild(c);
  const keep=id=>{
    m.id=id;if(!id&&was&&$('keepName').value.trim()===was.name)$('keepName').value=m.name===was.name?m.name.slice(0,58)+' 2':m.name;     // two of one name cannot be told apart
    m.name=$('keepName').value.trim();(m.params||[]).forEach((p,i)=>{const v=$('kv'+i).value.trim();if(v)p.default=v;});
    mineAsk({t:'recipe_save',recipe:m},x=>{mineGot(x);
      if(x&&x.saved){if(c.parentNode)c.parentNode.replaceChild(talkKept(id,m.name),c);buzz(10);}
      else toast(x&&x.error?'Not kept: '+x.error:'The computer did not answer','bad');});};
  $('btnKeep').onclick=()=>keep(was?was.id:'');if(was)$('btnKeepNew').onclick=()=>keep('');
  $('btnKeepNot').onclick=()=>c.remove();
  if(curView==='ai')setTimeout(()=>{if(c.parentNode)c.scrollIntoView({block:'nearest'});},60);
}
function talkKeep(){if(TALK&&!TALK.busy&&talkSay({t:'remember'})){TALK.busy=true;TALK.worked=0;TALK.think='Writing it down, and trying whether it works by itself\u2026';talkPaint();}}
function talkMore(){
  const i=$('talkMore'),v=i.value.trim();if(!v)return i.focus();
  if(!TALK||TALK.over){i.value='';return talkStart(v);}
  if(TALK.busy)return toast('It is still working - stop it, or wait for its answer','bad');
  if(talkSay({t:'more',text:v}))i.value='';
}
function talkStop(){
  if(TALK&&TALK.waking&&!TALK.over){talkEvent({t:'ended',reason:'stopped',text:''});return talkPaint();}
  if(TALK&&!TALK.over)talkSay({t:'stop'});}
function talkClose(){const w=TALK&&TALK.ws;TALK=null;if(w)try{w.close();}catch(e){}$('talkCard').hidden=true;$('talkLog').textContent='';talkBar();}
function talkBar(){const b=$('talkBar');if(!b)return;const on=!!TALK&&!TALK.over&&(TALK.busy||TALK.need)&&curView!=='ai';
  if(b.hidden===on)b.hidden=!on;      // only when it changes: this runs in every tab switch, and a write costs a layout
  if(on)$('talkBarText').textContent=TALK.screen?'A question is on the computer\'s screen':TALK.need?aiName()+' needs an answer from you':aiName()+' is working on the computer';}
function talkPaint(){
  if(!TALK)return;
  $('talkWho').textContent=TALK.waking?'HID-Fi':TALK.by?TALK.by:TALK.mine?'Remembered task':aiName();
  const st=$('talkState'),log=$('talkLog');let th=log.querySelector('.tthink');
  const busy=TALK.busy&&!TALK.over,state=TALK.waking?'':!TALK.ws&&!TALK.over?'Reconnecting\u2026':TALK.need||TALK.screen?'Needs you':busy?'Working\u2026':'';
  st.textContent=state;st.className='talkstate'+(TALK.need||TALK.screen?' need':busy?' busy':'');
  $('btnTalkStop').hidden=!busy;$('btnTalkClose').hidden=busy;$('talkCard').classList.toggle('live',busy);
  const think=busy&&!TALK.need&&!log.querySelector('.tdot.run');
  if(th&&!think)th.remove();
  if(think){if(!th){th=talkEl('div','tthink');th.appendChild(talkEl('i','tdot run'));th.appendChild(talkEl('span'));}th.lastChild.textContent=TALK.think||'Thinking\u2026';log.appendChild(th);}
  $('btnTalkKeep').hidden=busy||TALK.over||TALK.mine||!!TALK.by||!TALK.worked||!!log.querySelector('.tkeep');
  $('btnTalkFresh').textContent='Not that - ask '+aiName();$('btnTalkFresh').hidden=busy||!TALK.asked;
  $('talkAsk').hidden=busy;$('btnTalkMic').hidden=$('btnVoiceTop').hidden;
  $('talkMore').placeholder=TALK.over?'Ask something new':'Ask for more';talkBar();
}
// Said out loud while a conversation is open: a word to stop it, the answer it waits for, or the next request.
function talkHeard(text){
  if(!TALK||TALK.over)return false;
  const t=text.trim().replace(/[.!]+$/,'');
  if(TALK.busy&&/^(stop|cancel|halt|wait|abort|never mind)\b/i.test(t)){talkStop();return true;}
  if(TALK.need){
    if(!TALK.need.allow){talkAnswer(t);return true;}
    if(/^(no|nope|don'?t)\b/i.test(t)){talkAllow(false);return true;}
    if(/^(yes|yeah|ok|okay|allow|go ahead|sure)\b/i.test(t)){if(!TALK.need.once)talkAllow(true);else toast('This one needs a tap: read the command first','warn');return true;}
    return false;
  }
  if(!TALK.busy&&curView==='ai')return talkSay({t:'more',text:t});
  return false;
}
function askStart(){
  const q=($('taskAsk').value||'').trim();
  if(!q)return toast('Type what you want done','bad');
  talkStart(q);
}
function askOld(q){
  ASK={request:q,steps:[],chat:[],proposal:null,pc:null,stopped:false};askAI();
}
const ASK_MAX_STEPS=8;
function askRun(auto){
  const p=ASK&&ASK.proposal;if(!p||ASK.stopped)return;
  if(!auto){
    if(!confirm((p.action?'Let the board press this?':'Run this on the computer?')+'\n\n'+p.command))return;
    if(p.danger&&!confirm('This command changes or deletes things on the computer.\n\nRun it?'))return;
  }
  ASK.proposal=null;
  $('btnAskRun').hidden=true;
  if(p.action){                              // a key the board presses itself
    const one=p.action==='media'?{cmd:'media',key:p.key}:{cmd:'press',keys:p.keys};
    let n=p.action==='media'?p.times:1,code=0;
    const go=()=>send(one,r=>{if(!r||r.status!=='ok')code=1;if(--n>0)return go();askStepDone(p,code,code?(r&&r.message)||'the board refused it':'pressed');});
    return go();
  }
  if(ASK.pc)return askRunHidden(p);
  runTask(ASK.request.slice(0,60),p.command,'',true);
  ASK.pending=p;
}
// D-28: through the Companion that answered - hidden, no window. Without one (or if it fails), typed.
function askRunHidden(p){
  askShow('Running: '+p.command,'',false,false);
  send({cmd:'screen_ticket',id:ASK.pc.id},t=>{
    const typed=()=>{ASK.pc=null;runTask(ASK.request.slice(0,60),p.command,'',true,true);ASK.pending=p;};
    if(!t||t.status!=='ok')return typed();
    let ws,done=false;
    try{ws=new WebSocket('ws://'+t.ip+':'+t.port+'/');}catch(e){return typed();}
    ws.onopen=()=>ws.send(JSON.stringify({t:'hello',tn:t.tn,vn:t.vn,ticket:t.ticket}));
    ws.onerror=()=>{if(!done){done=true;typed();}};
    ws.onmessage=ev=>{
      let m;try{m=JSON.parse(ev.data);}catch(e){return;}
      if(m.t==='ready')return ws.send(JSON.stringify({t:'run',command:p.command}));
      if(m.t==='error'){if(!done){done=true;try{ws.close();}catch(e){}typed();}return;}
      if(m.t!=='ran')return;
      done=true;try{ws.close();}catch(e){}
      if(m.error)return askStepDone(p,m.error,m.error==='timeout'?'it did not finish in 2 minutes':m.error);
      $('taskLines').textContent=String(m.text||'');$('taskOut').hidden=false;$('taskTitle').textContent=ASK.request.slice(0,60);
      askStepDone(p,m.code,String(m.text||''));
    };
  });
}
function askStepDone(p,code,output){
  ASK.steps.push({command:p.command,explain:p.explain,code:code,output:output});
  const log=ASK.steps.map((st,i)=>(i+1)+'. '+st.command+' -> '+(st.code===0?'ok':'code '+st.code)).join('\n');
  if(ASK.stopped)return askShow('Stopped after step '+ASK.steps.length+'.',log,false,false);
  if(ASK.steps.length>=ASK_MAX_STEPS)return askShow('Stopped after '+ASK_MAX_STEPS+' steps - ask again to go on.',log,false,true);
  askShow('Step '+ASK.steps.length+' done. Claude is reading the result...',log,false,false);
  askAI();                                   // Claude sees the result and takes the next step
}
function askStop(){if(ASK){ASK.stopped=true;askShow('Stopped. Nothing more will run.','',false,false);}}
// A task ended: Claude's answer, or the output of Claude's command for Continue.
function askTaskEnded(m){
  if(!ASK)return;
  const out=$('taskLines').textContent;
  if(ASK.waiting&&m.title===ASK_TITLE)return askAnswered(m,out);
  if(!ASK.pending)return;
  const p=ASK.pending;ASK.pending=null;
  askStepDone(p,m.phase==='done'?m.code:m.phase,out);
}
function paintOsUi(){
  renderApps();
  const sel=document.getElementById('osSel');
  if(sel)sel.querySelectorAll('[data-os-set]').forEach(b=>
    b.classList.toggle('on', b.dataset.osSet===(OS_SRC==='manual'?OS:'auto')));
  const name={mac:'macOS',win:'Windows',linux:'Linux'}[OS]||'Unknown';
  const nm=document.getElementById('osName');
  if(nm)nm.textContent=OS_SRC==='pending'?'Detecting…'
    :OS_SRC==='undetermined'?'Not identified':name;
  // Ctrl+Alt+Del is Windows-only; on a Mac it does nothing and would break the
  // unlock flow, so the option is hidden and cleared there.
  const cad=document.getElementById('tCad');
  if(cad){cad.style.display=(OS==='mac')?'none':'';if(OS==='mac')cad.classList.remove('on');}
  const sub=document.getElementById('osSub');
  if(!sub)return;
  // A pin set on one computer follows the board to the next one - which is how a
  // board set up on a Mac ends up holding Cmd on a PC and opening the Start menu.
  // Say that out loud instead of letting it look like detection failing.
  const detName={mac:'macOS',win:'Windows',linux:'Linux'}[OS_DET];
  sub.textContent =
      (OS_SRC==='manual'&&detName&&OS_DET!==OS)
        ? 'Set by hand. This computer looks like '+detName+' \u2014 tap Auto to follow it.'
    : OS_SRC==='manual'       ? 'Set by hand'
    : OS_SRC==='auto'         ? 'Detected while this computer connected'
    : OS_SRC==='undetermined' ? 'This computer did not identify itself \u2014 pick one above'
    :                           'Working out whether this is a Mac or a PC';
}

let SC_OS='win';
try{
  const saved=localStorage.getItem('scos');
  if(saved&&SC_COL[saved]){SC_OS=saved;scOsManual=true;}   // a pinned browse choice
  else{
    // Only a first guess from the phone, until the board reports the real
    // computer OS through host_os and applyHostOs() takes over.
    const ua=navigator.userAgent||'';
    SC_OS=/Mac|iPhone|iPad|iPod/.test(ua)?'mac'
         :(/Linux|X11/.test(ua)&&!/Android/.test(ua))?'linux':'win';
  }
}catch(e){}
// Which groups are open. Essentials starts open so the screen is not a wall of
// closed headings on a first visit.
let SC_OPEN={0:1};
try{const o=JSON.parse(localStorage.getItem('scopen')||'null');if(o)SC_OPEN=o;}catch(e){}
const saveSCOpen=()=>{try{localStorage.setItem('scopen',JSON.stringify(SC_OPEN));}catch(e){}};

// Rule 5 (docs/DESIGN_REVIEW.md): a combination never splits across lines. On a Mac the modifiers are the symbols
// macOS's own menus use (⌘ ⌥ ⇧ ⌃), with no "+" between keys - as a Mac person reads them; the full names are read
// aloud. "Cmd + Option + Shift + V" was wider than a phone's tile and broke mid-way.
const SC_SYM={GUI:'\u2318',ALT:'\u2325',SHIFT:'\u21e7',CTRL:'\u2303'};
function caps(combo){
  const parts=combo.split('+'),mac=SC_OS==='mac';
  const said=parts.map(t=>{const k=t.toUpperCase(),m=SC_MOD[k];return m?m[SC_OS]:(SC_KEY[k]||k);}).join(' ');
  return '<span class="keys'+(mac?' mac':'')+'" role="img" aria-label="'+esc(said)+'">'+parts.map((t,i)=>{
    const k=t.toUpperCase(), m=SC_MOD[k];
    const lbl=m?(mac?SC_SYM[k]:m[SC_OS]):(SC_KEY[k]||k);
    return (i&&!mac?'<span class="kjoin">+</span>':'')+
           '<span class="kcap'+(m?' m':'')+'" aria-hidden="true">'+esc(lbl)+'</span>';
  }).join('')+'</span>';
}
function renderSC(){
  const q=($('scq').value||'').trim().toLowerCase(), col=SC_COL[SC_OS];
  let h='', n=0;
  SC.forEach((g,i)=>{
    const rows=g[2].filter(r=>r[col]&&
      (!q||r[0].toLowerCase().indexOf(q)>=0||r[col].toLowerCase().indexOf(q)>=0));
    if(!rows.length)return;
    n+=rows.length;
    // A search only shows what matched, so collapsing those away would hide the
    // answer. Open them for the duration without disturbing the saved state.
    const open=q?true:!!SC_OPEN[i];
    h+='<div class="scg'+(open?' open':'')+'">'+
      '<button class="scgh" data-gi="'+i+'" aria-expanded="'+open+'">'+ico(g[1])+
        '<h2>'+esc(g[0])+'</h2><span class="cnt">'+rows.length+'</span>'+
        ico('down','ic-sm chev')+'</button>'+
      '<div class="scgrid">'+
      rows.map(r=>'<button class="sck" data-sc="'+esc(r[col])+'">'+
        '<b>'+esc(r[0])+'</b>'+caps(r[col])+'</button>').join('')+
      '</div></div>';
  });
  $('scList').innerHTML=h||'<p class="hint">Nothing matches that search.</p>';
  $('scList').querySelectorAll('[data-sc]').forEach(b=>b.onclick=()=>{
    send({cmd:'press',keys:b.dataset.sc});buzz(10);
    b.classList.remove('flash');void b.offsetWidth;b.classList.add('flash');
  });
  // Toggle the class rather than re-render, so the page does not jump back to
  // the top every time a group is opened.
  $('scList').querySelectorAll('[data-gi]').forEach(hd=>hd.onclick=()=>{
    const g=hd.parentElement, on=!g.classList.contains('open');
    g.classList.toggle('open',on);
    hd.setAttribute('aria-expanded',on);
    SC_OPEN[hd.dataset.gi]=on?1:0;saveSCOpen();buzz(6);
  });
  $('scNote').textContent=n+' '+SC_NAME[SC_OS]+' shortcut'+(n===1?'':'s')+
    '. Tap a heading to open it, then tap a shortcut to press it on the PC.';
  document.querySelectorAll('[data-os]').forEach(b=>b.classList.toggle('on',b.dataset.os===SC_OS));
}

// =====================================================================
//  app switcher
// =====================================================================
// Alt+Tab is not one keystroke. It is a modifier held down while Tab is struck
// against it, and releasing the modifier is what actually raises the window.
// Sending ALT+TAB as a combo can therefore only ever toggle between the last two
// windows. This holds Alt open instead, so the host keeps its own switcher on
// screen and we just feed it Tabs.
const ASW={open:false,step:1,idle:0};
function aswHint(latched){
  $('aswHint').textContent=latched
    ? 'Tap the arrows to move through the windows, then Switch to it.'
    : 'Keep holding and slide in any direction. Let go to switch.';
}
function aswTab(dir){
  if(dir<0){keyDown('SHIFT');keyDown('TAB');keyUp('TAB');keyUp('SHIFT');}
  else{keyDown('TAB');keyUp('TAB');}
}
function aswOpen(){
  if(ASW.open)return;
  ASW.open=true;ASW.step=1;
  keyDown(ASW_MOD);          // Alt+Tab on a PC, Cmd+Tab on a Mac
  aswTab(1);
  $('aswN').textContent='1';
  $('asw').classList.add('on');
  aswHint(false);buzz(20);aswAlive();
}
function aswStep(dir){
  if(!ASW.open)return;
  aswTab(dir);
  ASW.step=Math.max(1,ASW.step+dir);
  $('aswN').textContent=ASW.step;
  buzz(7);aswAlive();
}
// Rows are moved with the arrow keys, not Tab, so they do not disturb the step
// count - that is tracking position along the row.
function aswArrow(k){
  if(!ASW.open)return;
  keyDown(k);keyUp(k);
  buzz(7);aswAlive();
}
// Alt held forever would be a dead PC, so the switcher commits itself if it is
// left alone.
function aswAlive(){clearTimeout(ASW.idle);ASW.idle=setTimeout(()=>aswClose(true),15000);}
function aswClose(commit){
  if(!ASW.open)return;
  clearTimeout(ASW.idle);
  if(!commit){keyDown('ESC');keyUp('ESC');}
  keyUp('TAB');keyUp('SHIFT');keyUp(ASW_MOD);keyUp('ALT');keyUp('GUI');
  ASW.open=false;
  $('asw').classList.remove('on');
  buzz(commit?14:6);
}
// The socket went away, so the board has already released everything for us.
// Just drop our own idea of what is held.
function aswAbort(){
  if(!ASW.open)return;
  clearTimeout(ASW.idle);ASW.open=false;
  $('asw').classList.remove('on');
}
function bindAppSwitch(b){
  const STEP_PX=56;
  let t=0,x0=0,y0=0,ax=0,ay=0,moved=0,down=false;
  b.addEventListener('pointerdown',e=>{
    down=true;x0=e.clientX;y0=e.clientY;ax=0;ay=0;moved=0;
    b.setPointerCapture(e.pointerId);
    clearTimeout(t);t=setTimeout(()=>{if(down)aswOpen();},HOLD_MS);
    e.preventDefault();
  },{passive:false});
  b.addEventListener('pointermove',e=>{
    if(!down)return;
    const dx=e.clientX-x0, dy=e.clientY-y0;
    moved=Math.max(moved,Math.hypot(dx,dy));
    if(!ASW.open){if(moved>HOLD_PX)clearTimeout(t);return;}
    const wx=Math.trunc(dx/STEP_PX), wy=Math.trunc(dy/STEP_PX);
    while(ax<wx){ax++;aswStep(1);}
    while(ax>wx){ax--;aswStep(-1);}
    while(ay<wy){ay++;aswArrow('DOWN');}
    while(ay>wy){ay--;aswArrow('UP');}
    e.preventDefault();
  },{passive:false});
  const up=e=>{
    if(!down)return;
    down=false;clearTimeout(t);
    // Slid while holding: they picked a window, so let go of Alt and raise it.
    // Held without sliding: keep it up and latched so it can be tapped instead,
    // because one thumb cannot both hold this and reach the arrows.
    if(ASW.open){if(moved>DRAG_PX)aswClose(true);else aswHint(true);}
    else{send({cmd:'gesture',name:'switch_app'});buzz(9);}
    e.preventDefault();
  };
  b.addEventListener('pointerup',up,{passive:false});
  b.addEventListener('pointercancel',e=>{
    if(!down)return;
    down=false;clearTimeout(t);
    if(ASW.open)aswHint(true);
  },{passive:false});
}

// =====================================================================
//  macros
// =====================================================================
let MACROS=[];
function loadMacros(){
  send({cmd:'macro_list'},r=>{MACROS=(r&&r.macros)||[];renderMacros();});
}
// A macro has no icon of its own: its initials, in a tint picked from its name, tell tiles apart at a glance
// (DESIGN_REVIEW finding 8 - every tile wore the same terminal icon). Letters and digits only; the name stays below.
function monogram(name){
  const w=String(name||'').split(/[^\p{L}\p{N}]+/u).filter(Boolean);
  const t=((w[0]||'?')[0]+(w[1]?w[1][0]:'')).toUpperCase();
  let h=0;for(const c of String(name))h=(h*31+c.charCodeAt(0))>>>0;
  return '<span class="mono" style="--mh:'+[190,160,215,265,30,330][h%6]+'" aria-hidden="true">'+esc(t)+'</span>';
}
function renderMacros(){
  const host=$('macroTiles');
  // The saved macros, in slot order - not a grid of empty slots. Up to
  // MACRO_SLOTS (32); the + in the card header adds one.
  const saved=MACROS.slice().sort((a,b)=>a.slot-b.slot);
  host.innerHTML=saved.map(m=>
    '<button class="tile'+(EDIT.macro?' editing':'')+'" data-ms="'+m.slot+'">'+
       (EDIT.macro?ico('edit'):monogram(m.name))+'<span>'+esc(m.name)+'</span></button>').join('')+
    (saved.length?'':'<button class="tile tileadd" id="macroAdd">'+ico('plus')+'<span>Add a macro</span></button>');
  const add=$('macroAdd');if(add)add.onclick=newMacro;
  host.querySelectorAll('[data-ms]').forEach(b=>{
    const i=+b.dataset.ms, m=MACROS.find(x=>x.slot===i);
    b.onclick=()=>{
      if(m&&!EDIT.macro){send({cmd:'macro_run',slot:i});buzz(12);toast('Running '+m.name);}else macroEditor(i);};
  });
  paintEdit('macro');
}
const MACRO_SLOTS=32;     // hid_fi.ino
function newMacro(){
  for(let i=0;i<MACRO_SLOTS;i++)if(!MACROS.find(m=>m.slot===i))return macroEditor(i);
  toast('All '+MACRO_SLOTS+' macros used - delete one first','bad');
}
function macroEditor(slot){
  send({cmd:'macro_get',slot:slot},r=>{
    const name=(r&&r.name)||'', steps=(r&&r.steps)?r.steps.join('\n'):'';
    sheet(r&&r.name?'Edit macro':'New macro',
      '<div class="fld"><label>Name</label><input id="m_n" value="'+esc(name)+'"></div>'+
      '<div class="fld"><label>Steps, one per line</label><textarea id="m_s" spellcheck="false">'+esc(steps)+'</textarea></div>'+
      '<p class="hint">Verbs: <b>key</b> COMBO &middot; <b>text</b> literal &middot; <b>delay</b> ms &middot; <b>click</b> left|right|middle. A line without a verb is typed as it is.</p>'+
      '<div class="row" style="margin-top:14px">'+
        (r&&r.name?'<button class="btn sm bad" id="m_del">'+ico('trash','ic-sm')+'Delete</button>':'')+
        '<button class="btn ok" id="m_ok">'+ico('check','ic-sm')+'Save</button></div>',
      ()=>{
        $('m_ok').onclick=()=>{
          const lines=$('m_s').value.split('\n').map(s=>s.trim()).filter(Boolean);
          if(!lines.length)return toast('No steps','bad');
          send({cmd:'macro_save',slot:slot,name:$('m_n').value||('Macro '+(slot+1)),steps:lines},r=>{
            // The board may refuse (too long, macros full, storage nearly full):
            // say so and keep the editor open, never "saved".
            if(r&&r.status==='ok'){toast('Macro saved','ok');loadMacros();closeSheet();}
            else toast((r&&r.message)||'Not saved - no answer from the board','bad');});
        };
        if($('m_del'))$('m_del').onclick=()=>send({cmd:'macro_delete',slot:slot},r=>{
          if(r&&r.status==='ok'){toast('Macro deleted','ok');loadMacros();closeSheet();}
          else toast((r&&r.message)||'Not deleted - no answer from the board','bad');});
      });
  });
}

// =====================================================================
//  password vault
// =====================================================================
// Secrets the board types for you. The board never sends one back except to the
// one request that asks for it and proves the PIN in the same breath, so this
// page holds nothing: every action asks again, including typing. That is on
// purpose - the keystrokes ARE the secret, and the board cannot see which
// window they land in.
let VAULT=[],V_AUTH=false,V_PINSET=false;
const V_KIND={password:'Password',pin:'PIN'};
function loadVault(){
  send({cmd:'vault_list'},r=>{
    VAULT=(r&&r.entries)||[];
    V_AUTH=!!(r&&r.auth_set);
    V_PINSET=!!(r&&r.vault_pin_set);
    renderVault();
  });
}
// The PIN prompt that guards getting a secret OUT - reading one or typing one.
// Four boxes rather than a text field, because it is the same act as unlocking
// the board and should look like it. Nothing is remembered between two of
// these, so there is no window during which the vault is open.
function vaultAsk(title,note,run){
  sheet(title,
    '<p class="hint">'+note+'</p>'+
    '<p class="hint" style="margin-top:10px">'+(V_PINSET?'Vault PIN':'Access PIN')+'</p>'+
    '<div class="pinrow" id="vpinRow">'+
      [0,1,2,3].map(i=>'<input class="pinbox" type="password" inputmode="numeric" pattern="[0-9]*" '+
        'maxlength="1" autocomplete="off" aria-label="PIN digit '+(i+1)+'">').join('')+
    '</div>'+
    '<p class="hint" id="vpinMsg" style="margin-top:10px;color:var(--bad)"></p>',
    ()=>{
      const p=bindPin('vpinRow',v=>{
        run(v,r=>{
          const m=$('vpinMsg');
          if(m)m.textContent=(r&&r.message)||'That PIN was not right.'+
            (r&&r.retry_in?' Try again in '+r.retry_in+'s.':'');
          p.reject();
        });
      });
      p.focus();
    });
}
function renderVault(){
  $('vaultList').innerHTML=VAULT.length
    ? VAULT.map(v=>'<div class="item">'+ico('key')+
        '<div class="tx"><b>'+esc(v.label)+'</b><span>'+(V_KIND[v.type]||'Password')+'</span></div>'+
        '<button class="btn sm" data-vtype="'+v.slot+'">Type</button>'+
        '<button class="iconbtn" data-vshow="'+v.slot+'" aria-label="Show">'+ico('eye','ic-sm')+'</button>'+
        '<button class="iconbtn" data-ved="'+v.slot+'" aria-label="Edit">'+ico('edit','ic-sm')+'</button>'+
        '</div>').join('')
    : '<p class="hint">Nothing saved yet.</p>';

  $('vaultList').querySelectorAll('[data-vtype]').forEach(b=>b.onclick=()=>{
    const v=VAULT.find(x=>x.slot===+b.dataset.vtype); if(!v)return;
    const what=v.type==='pin'?'PIN':'password';
    vaultAsk('Type on the computer',
      'This types the '+what+' saved for <b>'+esc(v.label)+'</b> wherever the cursor is on the computer. '+
      'Put the cursor in the right box first \u2014 the board cannot see where it is typing.',
      (pin,fail)=>send({cmd:'vault_type',slot:v.slot,pin:pin},r=>{
        if(r&&r.reply==='vault_typed'){closeSheet();toast('Typed on the computer','ok');buzz(12);}
        else fail(r);
      }));
  });

  $('vaultList').querySelectorAll('[data-vshow]').forEach(b=>b.onclick=()=>{
    const v=VAULT.find(x=>x.slot===+b.dataset.vshow); if(!v)return;
    const what=v.type==='pin'?'PIN':'password';
    vaultAsk('Show this '+what,
      'This shows the '+what+' saved for <b>'+esc(v.label)+'</b> on this screen.',
      (pin,fail)=>send({cmd:'vault_get',slot:v.slot,pin:pin},r=>{
        if(r&&r.reply==='vault_secret')showSecret(r); else fail(r);
      }));
  });

  $('vaultList').querySelectorAll('[data-ved]').forEach(b=>b.onclick=()=>{
    vaultEditor(VAULT.find(x=>x.slot===+b.dataset.ved));
  });

  $('btnVaultPin').textContent=V_PINSET?'Change vault PIN':'Add a vault PIN';
  $('btnVaultWipe').style.display=VAULT.length?'':'none';
  $('vaultHint').innerHTML=V_AUTH
    ? (V_PINSET
        ? 'Reading or typing one asks for the <b>vault PIN</b>, every time. Saving and editing do not \u2014 nothing there gives a stored secret back.'
        : 'Reading or typing one asks for the <b>access PIN</b>, every time. Give the vault a PIN of its own so unlocking the dashboard is not the same as unlocking your passwords.')
    : 'Set an access PIN under Settings before storing anything. Without one, anybody in radio range could have these typed out.';
}
// A reveal is deliberately plain: shown once, in this sheet, and gone when it is
// closed. Nothing is written to storage and nothing is copied for you.
function showSecret(r){
  sheet(esc(r.label),
    '<p class="hint">'+(V_KIND[r.type]||'Password')+', stored on the board.</p>'+
    '<div class="fld" style="margin-top:12px"><label>Secret</label>'+
      '<input id="vshow" readonly value="'+esc(r.secret)+'" '+
      'style="font-family:ui-monospace,SFMono-Regular,Menlo,monospace;font-size:17px"></div>'+
    '<p class="hint">Close this when you are done. It is not kept anywhere on this page.</p>'+
    '<button class="btn blk" id="vshowClose" style="margin-top:12px">'+ico('check','ic-sm')+'Done</button>',
    ()=>{ $('vshowClose').onclick=closeSheet; });
}
// No argument adds; passing an entry edits it. Neither asks for the vault PIN:
// saving cannot disclose anything, and the stored secret is never sent here to
// be put back in the field - leaving it empty keeps what is on the board.
function vaultEditor(edit){
  if(!V_AUTH)return toast('Set an access PIN first','bad');
  const kind=edit?(edit.type==='pin'?'pin':'password'):'password';
  const opt=(v,t)=>'<button class="btn sm'+(v===kind?' on':'')+'" data-vk="'+v+'">'+t+'</button>';
  sheet(edit?'Edit stored secret':'Store a password',
    '<div class="fld"><label>What it is for</label>'+
      '<input id="v_l" placeholder="Netflix, work email\u2026" autocomplete="off" value="'+esc(edit?edit.label:'')+'"></div>'+
    '<div class="fld"><label>Kind</label><div class="row" id="v_k">'+opt('password','Password')+opt('pin','PIN')+'</div></div>'+
    '<div class="fld"><label id="v_slab">'+(edit?'New password':'Password')+'</label>'+
      '<input type="password" id="v_s" autocomplete="off" autocapitalize="off" spellcheck="false" placeholder="'+
      (edit?'Leave empty to keep the stored one':'Any length')+'"></div>'+
    '<p class="hint" id="v_msg" style="color:var(--bad)"></p>'+
    '<p class="hint">Flash on this board is not encrypted, so anyone who physically takes it can read what is stored here. The PIN is what stops someone in radio range using it.</p>'+
    '<button class="btn ok blk" id="v_ok" style="margin-top:12px">'+ico('check','ic-sm')+'Save</button>'+
    (edit?'<button class="btn bad blk" id="v_del" style="margin-top:8px">'+ico('trash','ic-sm')+'Delete this</button>':''),
    ()=>{
      let k=kind;
      const f=$('v_s');
      // A PIN is digits. Say so with the keypad, and enforce it as it is typed
      // rather than letting the board reject it after the fact.
      const paintKind=()=>{
        const pin=k==='pin';
        f.setAttribute('inputmode',pin?'numeric':'text');
        f.placeholder=edit?('Leave empty to keep the stored one'):(pin?'Digits only, any length':'Any length');
        $('v_slab').textContent=(edit?'New ':'')+(pin?'PIN':'Password');
        if(pin)f.value=f.value.replace(/[^0-9]/g,'');
      };
      f.addEventListener('input',()=>{if(k==='pin')f.value=f.value.replace(/[^0-9]/g,'');});
      $('v_k').querySelectorAll('[data-vk]').forEach(b=>b.onclick=()=>{
        k=b.dataset.vk;
        $('v_k').querySelectorAll('[data-vk]').forEach(x=>x.classList.toggle('on',x===b));
        paintKind();
      });
      paintKind();
      $('v_ok').onclick=()=>{
        const l=$('v_l').value.trim(), s=f.value;
        if(!l)return toast('Give it a name','bad');
        if(!s&&!edit)return toast(k==='pin'?'Enter the PIN':'Enter the password','bad');
        if(s&&k==='pin'&&!/^[0-9]+$/.test(s))return toast('A PIN can only contain digits','bad');
        const m={cmd:'vault_save',label:l,type:k};
        if(s)m.secret=s;
        if(edit)m.slot=edit.slot;
        send(m,r=>{
          if(r&&r.reply==='vault_saved'){toast(edit?'Updated':'Stored on the board','ok');closeSheet();syncAll();}
          else{const e=$('v_msg');if(e)e.textContent=(r&&r.message)||'Save failed';}
        });
      };
      // Deleting cannot be undone and the board cannot show you what you are
      // about to lose, so it asks before it happens.
      if(edit)$('v_del').onclick=()=>{
        if(!confirm('Delete "'+edit.label+'"?\n\nThe stored '+(edit.type==='pin'?'PIN':'password')+
                    ' will be erased from the board. This cannot be undone.'))return;
        send({cmd:'vault_delete',slot:edit.slot},r=>{
          if(r&&r.reply==='vault_deleted'){toast('Deleted');closeSheet();syncAll();}
          else{const e=$('v_msg');if(e)e.textContent=(r&&r.message)||'Could not delete it';}
        });
      };
    });
}
// Giving the vault its own PIN is the browser behaviour: the thing that unlocks
// the dashboard stops being the thing that unlocks the secrets.
//
// Changing it needs the current one. Resetting a forgotten one needs the access
// PIN - and erases the vault, because otherwise the access PIN would quietly be
// a way to read everything and the second PIN would be decorative.
function vaultPinEditor(){
  if(!V_AUTH)return toast('Set an access PIN first','bad');
  const rows=(id,label)=>
    '<p class="hint" style="margin-top:12px">'+label+'</p>'+
    '<div class="pinrow" id="'+id+'">'+
      [0,1,2,3].map(i=>'<input class="pinbox" type="password" inputmode="numeric" pattern="[0-9]*" '+
        'maxlength="1" autocomplete="off" aria-label="'+label+' digit '+(i+1)+'">').join('')+
    '</div>';
  const mode=V_PINSET?'change':'add';
  sheet(V_PINSET?'Change vault PIN':'Add a vault PIN',
    '<p class="hint">'+(V_PINSET
      ? 'The vault has its own four digit PIN. Enter it to change it, or leave the new one empty to go back to using the access PIN.'
      : 'Right now the access PIN opens your stored passwords. Give the vault a PIN of its own and unlocking the dashboard stops being the same thing.')+'</p>'+
    rows('vpCur',V_PINSET?'Current vault PIN':'Access PIN')+
    rows('vpNew',V_PINSET?'New vault PIN (or leave empty to remove)':'New vault PIN')+
    '<p class="hint" id="vp_msg" style="margin-top:10px;color:var(--bad)"></p>'+
    '<button class="btn ok blk" id="vp_ok" style="margin-top:12px">'+ico('shield','ic-sm')+'Save</button>'+
    (V_PINSET?'<button class="btn bad blk" id="vp_forgot" style="margin-top:8px">'+ico('trash','ic-sm')+'Forgotten it?</button>':''),
    ()=>{
      const cur=bindPin('vpCur'), nw=bindPin('vpNew');
      const fail=r=>{const e=$('vp_msg');if(e)e.textContent=(r&&r.message)||'Could not change it';cur.reject();};
      $('vp_ok').onclick=()=>{
        const c=cur.value(), n=nw.value();
        if(c.length!==4)return toast('Enter all four digits','bad');
        if(n.length&&n.length!==4)return toast('A vault PIN is four digits','bad');
        const m={cmd:'vault_pin',new_pin:n};
        mode==='change'?m.pin=c:m.access=c;
        send(m,r=>{
          if(r&&r.reply==='vault_pin_set'){
            toast(n?'Vault PIN saved':'Vault PIN removed','ok');closeSheet();syncAll();
          }else fail(r);
        });
      };
      // The only way past a forgotten vault PIN, and it costs what it guarded.
      if(V_PINSET)$('vp_forgot').onclick=()=>{
        if(!confirm('Reset the vault PIN with your access PIN?\n\n'+
                    'Every stored password will be erased. That is the only way to '+
                    'reset a PIN you cannot produce \u2014 otherwise the access PIN would be '+
                    'a way to read them.'))return;
        vaultAskAccess();
      };
    });
}
// Reset path: proves the access PIN, sets a new vault PIN, and takes the vault
// with it. Split out so the confirmation above is read before the PIN is asked.
function vaultAskAccess(){
  sheet('Reset vault PIN',
    '<p class="hint">Enter the <b>access PIN</b> to set a new vault PIN. Everything stored in the vault will be erased.</p>'+
    '<p class="hint" style="margin-top:12px">Access PIN</p>'+
    '<div class="pinrow" id="vrAcc">'+
      [0,1,2,3].map(i=>'<input class="pinbox" type="password" inputmode="numeric" pattern="[0-9]*" '+
        'maxlength="1" autocomplete="off" aria-label="Access PIN digit '+(i+1)+'">').join('')+
    '</div>'+
    '<p class="hint" style="margin-top:12px">New vault PIN (or leave empty to remove it)</p>'+
    '<div class="pinrow" id="vrNew">'+
      [0,1,2,3].map(i=>'<input class="pinbox" type="password" inputmode="numeric" pattern="[0-9]*" '+
        'maxlength="1" autocomplete="off" aria-label="New vault PIN digit '+(i+1)+'">').join('')+
    '</div>'+
    '<p class="hint" id="vr_msg" style="margin-top:10px;color:var(--bad)"></p>'+
    '<button class="btn bad blk" id="vr_ok" style="margin-top:12px">'+ico('trash','ic-sm')+'Reset and erase</button>',
    ()=>{
      const acc=bindPin('vrAcc'), nw=bindPin('vrNew');
      acc.focus();
      $('vr_ok').onclick=()=>{
        const a=acc.value(), n=nw.value();
        if(a.length!==4)return toast('Enter all four digits','bad');
        if(n.length&&n.length!==4)return toast('A vault PIN is four digits','bad');
        send({cmd:'vault_pin',access:a,new_pin:n},r=>{
          if(r&&r.reply==='vault_pin_set'){
            toast('Vault reset','ok');closeSheet();syncAll();
          }else{
            const e=$('vr_msg');if(e)e.textContent=(r&&r.message)||'Wrong access PIN';acc.reject();
          }
        });
      };
    });
}
// Ungated on the board, because destroying secrets reveals none of them and it
// is the only way back from a forgotten vault PIN. Guarded here by two prompts.
function vaultWipe(){
  if(!VAULT.length)return toast('Nothing stored');
  if(!confirm('Erase the whole vault?\n\nAll '+VAULT.length+' stored '+
              (VAULT.length===1?'secret':'secrets')+' will be destroyed. This cannot be undone.'))return;
  if(!confirm('Really erase everything?\n\nThis is the last warning.'))return;
  send({cmd:'vault_wipe'},()=>{toast('Vault erased');syncAll();});
}

// =====================================================================
//  factory reset (docs/FACTORY_RESET.md)
// =====================================================================
// A plain warning, a checkbox and a 10 s countdown with one large Cancel - never a
// word to type (harder for some people, no safer). `req` approves a computer that is
// not paired; the board checks the PIN like every other command.
const FR_LOSE=['The access PIN and every setting','Your home WiFi networks','Stored passwords (the vault)','Macros and saved PCs','Paired computers (screen sharing)'];
let frTimer=null, frShown='', frWaiting=null;
// A request never covers another dialog (the PIN prompt above all): it waits, and
// opens when that one closes.
function frAsk(req){
  if(!req||!req.request||frShown===req.request)return;
  if($('sheet').classList.contains('on')){frWaiting=req;return;}
  frSheet(req);
}
function frStop(){if(frTimer){clearInterval(frTimer);frTimer=null;return true;}return false;}
function frSheet(req){
  frStop();
  if(req)frShown=req.request;
  const who=req?'<p class="hint" style="margin:0 0 10px"><b>'+esc(req.name)+'</b> asks to factory reset this board. Approve only if that is you.</p>':'';
  sheet(req?'Factory reset requested':'Factory reset', who+
    '<div class="item warnbox"><span class="dot bad"></span><div class="tx"><b>Everything on this board will be erased</b>'+
    '<span style="white-space:normal">'+FR_LOSE.map(esc).join(' &middot; ')+'</span></div></div>'+
    '<p class="hint" style="margin:0">It keeps its own WiFi name'+(AP_SSID?' ('+esc(AP_SSID)+')':'')+', the WiFi password it came with, and its firmware. Afterwards, join that WiFi again to set it up.</p>'+
    '<label class="frchk"><input type="checkbox" id="frOk"> <span>I understand everything on this board will be erased</span></label>'+
    '<p class="hint" id="frMsg" role="status" aria-live="polite" style="margin:6px 0 0"></p>'+
    '<div class="row" id="frBtns" style="margin-top:12px">'+
    (req?'<button class="btn sm" id="frNo">Decline</button>':'<button class="btn sm" id="frCancel">Cancel</button>')+
    '<button class="btn bad" id="frGo" disabled>'+(req?'Approve and reset':'Factory reset')+'</button></div>', ()=>{
      $('frOk').onchange=()=>{$('frGo').disabled=!$('frOk').checked;};
      $('frGo').onclick=()=>frCountdown(req);
      if($('frCancel'))$('frCancel').onclick=closeSheet;
      if($('frNo'))$('frNo').onclick=()=>send({cmd:'factory_reset_decline',request:req.request},r=>{
        toast(r&&r.status==='ok'?'Declined - nothing was changed':'That request is no longer waiting');closeSheet();});
    });
}
function frCountdown(req){
  let n=10;
  $('frOk').disabled=true;
  $('frBtns').innerHTML='<button class="btn frbig" id="frStop">Cancel ('+n+')</button>';
  $('frMsg').textContent='Erasing in '+n+' seconds. Tap Cancel to stop - nothing has changed yet.';
  $('frStop').onclick=()=>{frStop();toast('Cancelled - nothing was changed');closeSheet();};
  $('frStop').focus();
  frTimer=setInterval(()=>{
    n--;
    if(n>0){$('frStop').textContent='Cancel ('+n+')';$('frMsg').textContent='Erasing in '+n+' seconds. Tap Cancel to stop - nothing has changed yet.';return;}
    frStop();
    $('frBtns').innerHTML='';
    $('frMsg').textContent='Erasing...';
    const body={cmd:'factory_reset',confirm:true};
    if(req)body.request=req.request;
    send(body,r=>{
      if(r&&r.reply==='factory_reset'){
        $('frMsg').innerHTML='<b>Erased.</b> The board is restarting as new. Join its WiFi'+(AP_SSID?' <b>'+esc(AP_SSID)+'</b>':'')+' again to set it up.';
      }else{
        $('frMsg').textContent='Nothing was changed: '+((r&&r.message)||'the board did not answer');
        $('frBtns').innerHTML='<button class="btn sm" onclick="closeSheet()">Close</button>';
      }
    });
  },1000);
}

// =====================================================================
//  saved PCs
// =====================================================================
// Names come back from the board, passwords never do. Unlocking sends the slot
// number and the board looks the password up itself, so the secret only ever
// travels once - when you save it. Each slot also carries the OS of that
// computer, because the board may be plugged into a different one by the time
// the slot is used and the two login windows want different keystrokes.
let PCS=[],PC_AUTH=false;
// What the board did, not what was asked. (noKey has already said why a lock had no key.)
function lockSaid(r){
  if(r&&r.status==='ok')return toast('Locked','ok');
  if(!r||r.reply!=='no_key')toast((r&&r.message)||'The board did not answer. The computer may still be open','bad');
}
function unlockSaid(r){
  if(r&&r.status==='ok')return toast(r.reply==='unlock_done'?'Unlock sent':'Already unlocked','ok');
  toast((r&&r.message)||'The board did not answer','bad');
}
const PC_OSN={mac:'macOS',windows:'Windows',linux:'Linux'};
function loadPcs(){
  send({cmd:'pc_list'},r=>{
    PCS=(r&&r.profiles)||[];PC_AUTH=!!(r&&r.auth_set);
    renderPcs();
  });
}
function renderPcs(){
  $('pcList').innerHTML=PCS.length
    ? PCS.map(p=>'<div class="item">'+ico('cpu')+
        '<div class="tx"><b>'+esc(p.name)+'</b><span>'+
          (PC_OSN[p.os]||'Follows this computer')+(p.keys&&p.keys!=='US'?' \u00b7 '+esc(p.keys)+' keyboard':'')+'</span></div>'+
        '<button class="btn sm" data-pcgo="'+p.slot+'">Unlock</button>'+
        '<button class="iconbtn" data-pced="'+p.slot+'" aria-label="Edit">'+ico('edit','ic-sm')+'</button>'+
        '<button class="iconbtn" data-pcdel="'+p.slot+'" aria-label="Forget">'+ico('trash','ic-sm')+'</button>'+
        '</div>').join('')
    : '<p class="hint">Nothing saved yet.</p>';
  $('pcList').querySelectorAll('[data-pcgo]').forEach(b=>b.onclick=()=>{
    send({cmd:'unlock',profile:+b.dataset.pcgo,ctrl_alt_del:$('tCad').classList.contains('on')},r=>{
      unlockSaid(r);refresh();});
    buzz(12);
  });
  $('pcList').querySelectorAll('[data-pced]').forEach(b=>b.onclick=()=>{
    pcEditor(PCS.find(p=>p.slot===+b.dataset.pced));
  });
  $('pcList').querySelectorAll('[data-pcdel]').forEach(b=>b.onclick=()=>{
    const p=PCS.find(q=>q.slot===+b.dataset.pcdel);
    if(!confirm('Forget "'+((p&&p.name)||'this PC')+'"?\n\nThe password stored on the board will be deleted. This cannot be undone.'))return;
    send({cmd:'pc_delete',slot:+b.dataset.pcdel},()=>{toast('Forgotten');syncAll();});
  });
  $('pcHint').textContent=PC_AUTH
    ? 'Stored on the board, so every phone sees them. A saved password is never sent back to this page - unlocking just names the slot.'
    : 'Set an access PIN under Settings before saving a password. Without one, anybody in radio range could unlock this PC with a single request.';
}
// No argument saves a new PC; passing a profile edits that slot. Editing never
// asks for the password again - the board keeps the stored one when the field
// is left empty, because this page has no way to show it back.
// The sign-in screen has no Companion to ask, so a saved PC keeps its keyboard itself. Shown only when there is a choice.
function kbField(edit){
  const had=edit&&edit.keys&&edit.keys!=='US'?edit.keys:'', now=KB.layout!=='US'?KB.layout:'';
  if(!had&&!now)return '';
  const b=(v,t,on)=>'<button class="btn sm'+(on?' on':'')+'" data-pckb="'+v+'">'+esc(t)+'</button>';
  const use=now&&KB.layout_ok;
  return '<div class="fld"><label>Keyboard at its sign-in screen</label><div class="row" id="pc_kb">'+
    (had?b('keep',had,true):'')+(use&&now!==had?b('here',now,!edit):'')+b('us','US, as before',!had&&!(use&&!edit))+'</div><p class="hint">'+
    (now&&!KB.layout_ok&&now!==had?'This computer types '+esc(now)+'. Test that first (Settings, Keyboard layout), and it can be used here.'
      :'Usually the one the computer uses every day. If the password is refused, try the other.')+'</p></div>';
}
function pcEditor(edit){
  if(!PC_AUTH)return toast('Set an access PIN first','bad');
  const osNow=(OS==='mac'?'mac':OS==='linux'?'linux':'windows');
  const cur=edit?(edit.os&&PC_OSN[edit.os]?edit.os:'auto'):osNow;
  const opt=(v,t)=>'<button class="btn sm'+(v===cur?' on':'')+'" data-pcos="'+v+'">'+t+'</button>';
  sheet(edit?'Edit saved PC':'Save this PC',
    '<div class="fld"><label>Name</label><input id="pc_n" placeholder="Work laptop" autocomplete="off" value="'+esc(edit?edit.name:'')+'"></div>'+
    '<div class="fld"><label>This computer is</label><div class="row" id="pc_os">'+
      opt('windows','Windows')+opt('mac','macOS')+opt('linux','Linux')+opt('auto','Auto')+
    '</div><p class="hint">Its login screen is woken differently on each, and the board may be plugged into another computer by the time you use this. Auto follows whatever is attached.</p></div>'+
    kbField(edit)+
    '<div class="fld"><label>PC password</label><input type="password" id="pc_p" autocomplete="off" placeholder="'+(edit?'Leave empty to keep the saved one':'')+'" value="'+esc(edit?'':$('unlockPw').value)+'"></div>'+
    '<p class="hint">The board stores this in flash, which is not encrypted. Anyone who takes the board can read it, so treat it like a written-down password. The access PIN is what stops someone in radio range using it.</p>'+
    '<button class="btn ok blk" id="pc_ok" style="margin-top:14px">'+ico('check','ic-sm')+'Save</button>',
    ()=>{
      let os=cur;
      $('pc_os').querySelectorAll('[data-pcos]').forEach(b=>b.onclick=()=>{
        os=b.dataset.pcos;
        $('pc_os').querySelectorAll('[data-pcos]').forEach(x=>x.classList.toggle('on',x===b));
      });
      if($('pc_kb'))$('pc_kb').querySelectorAll('[data-pckb]').forEach(b=>b.onclick=()=>
        $('pc_kb').querySelectorAll('[data-pckb]').forEach(x=>x.classList.toggle('on',x===b)));
      $('pc_ok').onclick=()=>{
        const n=$('pc_n').value.trim(), p=$('pc_p').value;
        if(!n)return toast('A name is needed','bad');
        if(!p&&!edit)return toast('Name and password are both needed','bad');
        const m={cmd:'pc_save',name:n,os:os};
        if(p)m.password=p;
        if(edit)m.slot=edit.slot;
        const kb=$('pc_kb')&&$('pc_kb').querySelector('.on');
        if(kb&&kb.dataset.pckb!=='keep')m.keys=kb.dataset.pckb;
        send(m,r=>{
          if(r&&r.status==='ok'){toast(edit?'Updated':'Saved on the board','ok');$('unlockPw').value='';closeSheet();syncAll();}
          else toast((r&&r.message)||'Save failed','bad');
        });
      };
    });
}

// =====================================================================
//  status
// =====================================================================
// Everything the board stores is shown in more than one place, so nothing may
// depend on the user pressing Refresh. Anything that changes state on the board
// calls syncAll(); the status poll below catches changes made from another
// phone, and applyStatus() rebuilds whatever a change to the PIN affects.
let AUTH_SET=null;
let AP_OPEN=false;
function syncAll(){refresh();loadMacros();loadPcs();loadVault();loadSavedNets();loadClients();loadStorage();
  scrAgain();if(curView==='screen'||SCR.float||WATCH.on||WALL.on)scrList();}
function refresh(){
  if(wsUp)send({cmd:'status'});
  else fetch('/api/status').then(r=>r.json()).then(applyStatus).catch(()=>{});
}
function paintUni(d){
  document.querySelectorAll('[data-uni]').forEach(b=>b.classList.toggle('on',!!d['unicode_'+b.dataset.uni]));
}
// ---- the computer's keyboard layout (D-56) -----------------------------------------
// A keyboard sends places and the computer makes the letters, so the board has to know that computer's layout. The
// Companion reads it; without it a person picks it here. US is the board's own way and needs nothing.
let KB={layout:'US',layout_from:'none',layout_ok:true};
const KB_FROM={auto:'Read from the computer by HID-Fi Companion',hand:'Picked by hand',us:'You chose to type as on a US keyboard',
  hand_other:'The one you picked is for another kind of computer, so US is used here',none:'HID-Fi types as on a US keyboard'};
function paintKb(d){
  if(d.layout===undefined)return;
  KB={layout:d.layout,layout_from:d.layout_from,layout_ok:d.layout_ok};
  $('kbName').textContent=KB.layout;
  $('kbSub').textContent=KB_FROM[KB.layout_from]||'';
  $('kbHint').textContent=KB.layout!=='US'
    ?(KB.layout_ok?'Tested. Text, shortcuts and passwords all use it.'
      :'Text and shortcuts use it. Passwords will too, once you have tested it.')
    :KB.layout_from==='none'?'Another keyboard on the computer, like French? Pick it here. HID-Fi Companion finds it by itself.':'';
  $('btnKbTest').classList.toggle('ok',KB.layout!=='US'&&!KB.layout_ok);
  kbPlaces(d.layout_places);
}
function kbPlaces(on){$('tKbPlaces').classList.toggle('on',!!on);$('tKbPlaces').setAttribute('aria-pressed',!!on);}
function kbPick(){
  send({cmd:'kb_layout'},r=>{
    if(!r||r.reply!=='kb_layout')return toast((r&&r.message)||'The board did not answer','bad');
    const row=(id,name,sub)=>'<button class="item kbrow" role="radio" aria-checked="'+(r.use===id)+'" data-kb="'+esc(id)+'">'+
      '<div class="tx"><b>'+esc(name)+'</b>'+(sub?'<span style="white-space:normal">'+esc(sub)+'</span>':'')+'</div>'+(r.use===id?ico('check','ic-sm'):'')+'</button>';
    sheet('The computer\'s keyboard',
      '<p class="hint">The one the <b>computer</b> is set to, not this phone.</p>'+
      (r.known.length?'<div class="fld"><label for="kb_q">Find</label><input id="kb_q" autocomplete="off" spellcheck="false" placeholder="French, German\u2026"></div>':'')+
      '<div class="list" role="radiogroup" aria-label="Keyboard layouts" id="kb_l">'+
      row('auto','Automatic',r.read?'HID-Fi Companion says: '+r.read:'Needs HID-Fi Companion running on the computer')+
      row('us','US, as before','Presses the keys of a US keyboard')+
      r.known.map(k=>row(k.id,k.name)).join('')+'</div>'+
      (r.known.length?'<p class="hint" id="kb_none" style="display:none">Not in this list. HID-Fi Companion on the computer reads any layout.</p>'
        :'<p class="hint">Choose the computer (macOS, Windows or Linux) first to see its layouts.</p>'),
      ()=>{
        const rows=[...$('kb_l').querySelectorAll('[data-kb]')];
        rows.forEach(b=>b.onclick=()=>{
          send({cmd:'kb_layout',use:b.dataset.kb},q=>{
            if(!q||q.reply!=='kb_layout')return toast((q&&q.message)||'Not changed','bad');
            paintKb(q);closeSheet();buzz(8);
            toast(q.layout==='US'?'Typing as on a US keyboard':'Keyboard: '+q.layout+(q.layout_ok?'':'. Test it, so passwords can use it'),'ok');
          });
        });
        const q=$('kb_q');
        if(q)q.oninput=()=>{
          const w=q.value.trim().toLowerCase();let n=0;
          rows.forEach(b=>{const on=!w||b.textContent.toLowerCase().includes(w);b.style.display=on?'':'none';if(on)n++;});
          $('kb_none').style.display=n?'none':'';
        };
      });
  });
}
// HID is one way: only a person can say what the computer showed. Their yes counts for exactly this layout.
function kbTest(){
  sheet('Test the keyboard',
    '<p class="hint">On the computer, click into an <b>empty text box</b>, like a new note. Not a password box: you have to see the letters.</p>'+
    '<button class="btn ok blk" id="kb_go" style="margin-top:14px">'+ico('keyboard','ic-sm')+'Type the test line</button>',
    ()=>{$('kb_go').onclick=()=>{
      $('kb_go').disabled=true;
      send({cmd:'kb_test'},r=>{
        if(!r||r.reply!=='kb_test'){closeSheet();return toast((r&&r.message)||'Test failed','bad');}
        sheet('Is it the same?',
          '<p class="hint">The computer should show exactly this:</p>'+
          '<p class="kbline" id="kb_line">'+esc(r.line)+'</p>'+
          (r.missing?'<p class="hint">Left out, because this keyboard has no key for them: <b>'+esc(r.missing)+'</b></p>':'')+
          '<button class="btn ok blk" id="kb_yes" style="margin-top:14px">'+ico('check','ic-sm')+'Yes, exactly the same</button>'+
          '<button class="btn blk" id="kb_no" style="margin-top:8px">No, something is different</button>',
          ()=>{
            $('kb_yes').onclick=()=>{
              if(r.layout==='US'){closeSheet();return toast('Good. Nothing to change','ok');}
              send({cmd:'kb_layout',right:r.hash},q=>{
                closeSheet();
                if(q&&q.reply==='kb_layout'){paintKb(q);toast('Passwords use this keyboard too now','ok');}
                else toast((q&&q.message)||'Not saved','bad');
              });
            };
            $('kb_no').onclick=()=>{toast('Then it has another layout. Pick it here','info');kbPick();};
          });
      });
    };});
}
function paintShare(on,active,waiting){
  const b=$('tShare');if(!b)return;
  b.classList.toggle('on',!!on);
  $('shareHint').textContent=!on?'':active
    ?'Phones on the board\'s WiFi have internet. Rejoin the board\'s WiFi on a phone that was already on it.'
    :'Waiting for '+(waiting||'the home network')+' - sharing starts by itself.';
}
// ---- updates (docs/OTA.md) -------------------------------------------------------
// The board does the work; this only shows where it is and asks for consent.
// Nothing downloads before "Update now", and nothing restarts the board before
// "Restart now" (or the security switch the person turned on).
const OTA_ERR={no_connection:'Could not reach the update server.',bad_signature:'An update was offered that HID-Fi did not sign. It was ignored.',
  bad_manifest:'The update description could not be read.',hash:'The download was damaged. Nothing was changed.',
  image:'The new version was not valid. Nothing was changed.',flash_verify:'Writing it did not check out. Nothing was changed.',
  flash_read:'Writing it did not check out. Nothing was changed.',flash_write:'Writing it failed. Nothing was changed.',
  begin:'Could not start writing. Nothing was changed.',switch:'Could not switch to it. Nothing was changed.',
  memory:'Not enough memory just now. Try again.',cancelled:'Cancelled. Nothing was changed.',
  too_old:'This board is too old to update over the air - update it once with the cable (see FLASHING.md).',
  too_big:'This update does not fit this board.',wrong_chip:'This update is for another kind of board.'};
const OTA_WHY={did_not_start:'it did not start properly',network:'it could not get back on your network',
  usb_hid:'its keyboard and mouse did not start',test_build:'it was a test build'};
let OTA={};
function otaMb(n){return (n/1048576).toFixed(1)+' MB';}
function otaVer(s){return String(s||'').replace('hid_fi_','');}
function paintOta(d){
  Object.assign(OTA,d);
  const st=$('otaState'),sub=$('otaSub'),bar=$('otaBar'),fw=otaVer(OTA.firmware||'');
  const show=(id,on)=>{$(id).style.display=on?'':'none';};
  ['btnOtaShow','btnOtaApply','btnOtaCancel'].forEach(i=>show(i,false));
  show('btnOtaCheck',true);
  $('btnOtaCheck').disabled=false;$('btnOtaCancel').disabled=false;
  bar.style.display='none';
  $('tOtaAuto').classList.toggle('on',!!OTA.ota_auto);
  $('tOtaAutoSec').classList.toggle('on',!!OTA.ota_auto_security);
  const step=OTA.ota_step||'idle';
  const err=OTA.ota_error&&OTA.ota_error!=='not_newer'?(OTA_ERR[OTA.ota_error]||('Stopped: '+OTA.ota_error)):'';
  if(OTA.ota_layout&&OTA.ota_layout!=='two_slot'){
    st.textContent='One cable update needed';
    sub.textContent='This board still has the older layout. Flash it once from a computer (FLASHING.md) and it can update over the air from then on.';
    show('btnOtaCheck',false);return;
  }
  if(OTA.ota_state==='pending_verify'){
    st.textContent='Checking the new version '+fw;
    sub.textContent='Keyboard and mouse work. It is kept once it has run a minute without trouble.';
    $('btnOtaCheck').disabled=true;return;
  }
  if(step==='checking'){st.textContent='Looking for updates\u2026';sub.textContent='';$('btnOtaCheck').disabled=true;return;}
  if(step==='downloading'||step==='verifying'||step==='switching'){
    const pct=OTA.ota_total?Math.min(100,Math.round(100*OTA.ota_bytes/OTA.ota_total)):0;
    st.textContent=step==='downloading'?('Updating: '+pct+'%'):step==='verifying'?'Checking the download\u2026':'Switching\u2026';
    sub.textContent=OTA.ota_paused?'Paused while you use the keyboard or mouse - it goes on when you stop.':
      step==='downloading'&&OTA.ota_total?(otaMb(OTA.ota_bytes)+' of '+otaMb(OTA.ota_total)+'. Keyboard and mouse keep working.'):'Keyboard and mouse keep working.';
    bar.style.display='';bar.firstElementChild.style.width=(step==='downloading'?pct:100)+'%';
    show('btnOtaCancel',true);$('btnOtaCancel').disabled=step==='switching';
    $('btnOtaCheck').disabled=true;return;
  }
  if(step==='ready'){
    st.textContent='Ready: restart into '+(OTA.ota_available||'the new version');
    sub.textContent='The board restarts once; keyboard and mouse stop for about ten seconds. It waits until nobody is typing.';
    show('btnOtaApply',true);show('btnOtaCancel',true);$('btnOtaCheck').disabled=true;return;
  }
  // The power went, or the board restarted, while it was downloading: say so until the next try, and that nothing was lost.
  const cut=OTA.ota_interrupted?'The update to v'+otaVer(OTA.ota_interrupted)+' stopped part way: the board lost power or restarted. '+
    'Nothing was changed. '+(OTA.ota_available?'Start it again when you are ready.':'Tap Check now to start again.'):'';
  if(OTA.ota_available){
    st.textContent='Update available: '+OTA.ota_available;
    sub.textContent=err||cut||('You run '+fw+'. Nothing is downloaded until you say so.');
    show('btnOtaShow',true);return;
  }
  st.textContent='HID-Fi '+fw;
  sub.textContent=err||cut||OTA.note||(OTA.ota_auto?'Up to date. It looks for updates once a day.':'Tap Check now to look for updates.');
  // Ask the board what happened only when the outcome changes - not on every status poll.
  const res=OTA.ota_result||'none';
  if(res!==OTA.seenResult){OTA.seenResult=res;if(res==='rolled_back'||res==='updated')otaOutcome();}
}
// After a restart: say once what happened (the board keeps it until the next update).
function otaOutcome(){
  send({cmd:'ota_status'},r=>{
    if(!r||r.status!=='ok'||!r.to)return;
    let seen='';try{seen=localStorage.getItem('otaSeen')||'';}catch(e){}
    const key=r.ota_result+':'+r.to;
    if(r.ota_result==='rolled_back'){
      OTA.note='The update to '+otaVer(r.to)+' was not kept: '+(OTA_WHY[r.why]||r.why||'it failed')+'. HID-Fi went back to '+otaVer(r.firmware)+' by itself.';
      paintOta({});
    }
    // Announced once, and only when it is news: the board says "fresh" in the session
    // the update ended. A phone opening the dashboard days later is not told again.
    if(seen===key||r.fresh===false)return;
    try{localStorage.setItem('otaSeen',key);}catch(e){}
    if(r.ota_result==='updated')toast('Updated to '+otaVer(r.to),'ok');
    else toast('The update was not kept - HID-Fi went back to '+otaVer(r.firmware),'bad');
  });
}
function otaEvent(m){
  if(m.event==='ota'){refresh();return;}
  paintOta({ota_step:m.step,ota_bytes:m.bytes,ota_total:m.total,ota_error:m.error!==undefined?m.error:OTA.ota_error});
  if(m.step==='idle'||m.step==='ready')refresh();
}
function otaSheet(){
  send({cmd:'ota_status'},r=>{
    const a=r&&r.release;
    if(!a||!a.installable){toast('No update to install','bad');refresh();return;}
    otaSheetShow(a);
  });
}
// Release notes arrive as the CHANGELOG's Markdown (signed in the manifest). Shown raw (v4.8) they read
// "**An AI tab** (D-32): ..." in one run-on paragraph. Escaped FIRST - nothing in a manifest becomes markup -
// then: "- " items as a list, **bold**, `code`, and decision numbers (D-nn) left out (nobody outside knows them).
function mdLite(t){
  let h='',inList=false,item='',isLi=false;
  const fmt=x=>esc(x).replace(/\s*\((?:D-\d+(?:, )?)+\)/g,'').replace(/\*\*([^*]+)\*\*/g,'<b>$1</b>').replace(/`([^`]+)`/g,'<code>$1</code>');
  const flush=()=>{if(item)h+=isLi?'<li>'+fmt(item)+'</li>':'<p>'+fmt(item)+'</p>';item='';};
  String(t||'').split('\n').forEach(l=>{
    const m=l.match(/^\s*[-*]\s+(.*)$/);
    if(m){flush();if(!inList){h+='<ul class="relnotes">';inList=true;}item=m[1];isLi=true;}
    else if(!l.trim()){flush();if(inList){h+='</ul>';inList=false;}isLi=false;}
    else{if(!item){isLi=inList;}item+=(item?' ':'')+l.trim();}
  });
  flush();if(inList)h+='</ul>';
  return h;
}
function otaSheetShow(a){
    let h='<div class="otainfo"><b>HID-Fi '+esc(a.version)+'</b> &middot; '+otaMb(a.size)+' to download</div>';
    if(a.security)h+='<div class="otasec"><svg class="ic"><use href="#i-shield"/></svg><div><b>Security update.</b> '+esc(a.risk||'')+'</div></div>';
    h+='<div class="otacl">';
    (a.changelog||[]).forEach(s=>{h+='<h4>'+esc(s.version)+'</h4>'+mdLite(s.text);});
    h+='</div><p class="hint">The board restarts once at the end; keyboard and mouse stop for about ten seconds. '+
      'Settings, PINs, passwords, macros, tiles and pairings stay. If the new version does not start properly, the board goes back by itself.</p>'+
      '<div class="row" style="margin-top:12px"><button class="btn ok" id="btnOtaInstall">Update now</button>'+
      '<button class="btn" id="btnOtaLater">Later</button></div>';
    sheet('Update available',h,()=>{
      $('btnOtaInstall').onclick=()=>{send({cmd:'ota_install'},q=>{
        if(q&&q.status==='ok'){closeSheet();toast('Updating - keyboard and mouse keep working','ok');}
        else toast((q&&OTA_ERR[q.message])||'Could not start the update','bad');
        refresh();});};
      $('btnOtaLater').onclick=closeSheet;
    });
}

// The board's name (hid_cfg "bname"): in the sidebar, the browser tab, and Settings.
let BOARD_NAME='';
function applyBoardName(n){
  BOARD_NAME=n||'';
  $('brandname').textContent=BOARD_NAME||'HID-Fi';
  document.title=BOARD_NAME?BOARD_NAME+' - HID-Fi':'HID-Fi';
  const i=$('boardName');if(i&&document.activeElement!==i&&!i.dataset.dirty)i.value=BOARD_NAME;
}
function boardNameProblem(v){
  const t=v.trim();if(/[\u0000-\u001f\u007f]/.test(t))return 'A name is one line, without line breaks';
  const n=new TextEncoder().encode(t).length;
  return n>32?'Too long by '+(n-32)+' byte'+(n-32===1?'':'s')+' - up to 32 letters (emoji and accents count as more)':'';
}
function boardNameSave(){
  const i=$('boardName'),v=i.value.trim(),bad=boardNameProblem(v);
  if(bad)return toast(bad,'bad');
  send({cmd:'board_name',name:v},r=>{
    if(r&&r.status==='ok'){i.dataset.dirty='';applyBoardName(r.name);toast(r.name?'Named \u201c'+r.name+'\u201d':'Name cleared','ok');buzz(8);}
    else if(r&&r.reply!=='auth_required')toast((r&&r.message)||'The board did not save the name','bad');
  });
}
// A mode as a person reads it: "relative" -> "Relative" (the board's word stays in the protocol).
function modeWord(m){m=String(m||'');return m.charAt(0).toUpperCase()+m.slice(1);}
function applyStatus(d){
  if('name' in d)applyBoardName(d.name);
  if('lan_exposed' in d)miniSeen(d);          // a whole status, not a part of one
  if(d.ap_ssid&&$('boardNameWifi'))$('boardNameWifi').textContent=d.ap_ssid;
  if('type_cps' in d){applyTypePace(d.type_cps,d.type_rhythm);if(TYPE_CPS||!d.typing)showTyping(d.typing?d.type_left:0,d.type_paused);}
  if(d.ap_share!==undefined)paintShare(d.ap_share,d.ap_share_active,d.wifi_connected?'the access point':'the home network');
  if(d.mdns)MDNS_NAME=d.mdns;
  if(d.ap_ssid)AP_SSID=d.ap_ssid;
  if(d.mdns&&authOK)netWhere();
  if(d.wifi_connected&&d.wifi_ip)noteHomeIp(d.wifi_ip);
  if(d.wifi_connected!==undefined&&SCR.homeNet!==!!d.wifi_connected){SCR.homeNet=!!d.wifi_connected;if(!SCR.pcs.length)scrRenderList();}
  if(!d)return;
  // Seen live: a board with only its COM cable in the Mac listed just the old
  // laptop, "not running", and never said why the Mac did not show up.
  if(d.usb_mounted!==undefined&&SCR.usbOff!==(d.usb_mounted===false)){SCR.usbOff=d.usb_mounted===false;scrRenderList();}
  if(d.host_os)applyHostOs(d.host_os,d.host_os_source,d.host_os_detected);  // The evidence behind the verdict, in the UI rather than only on the serial
  // port: a detection argument is settled by reading these, not by guessing at
  // what a given host does during enumeration.
  const od=$('osDiag');
  if(od&&d.detect_phase!==undefined){
    od.textContent='Signals seen: string reads \u00d7'+(d.usb_str_reqs|0)+
      ' (re-reads \u00d7'+(d.usb_str_rereads|0)+')'+
      ' \u00b7 SET_IDLE \u00d7'+(d.usb_set_idle|0)+
      ' \u00b7 lock-key reports \u00d7'+(d.usb_led_reports|0)+
      ' \u00b7 control requests \u00d7'+(d.usb_ctrl_reqs|0)+
      ' \u00b7 '+d.detect_phase+' \u2192 '+(d.host_os_detected||'?')+
      (d.usb_str_seq?' \u00b7 indices '+d.usb_str_seq:'');
  }
  if(d.recovery!==undefined){
    const r=d.recovery===true;
    if(r&&!REC_OPEN)toast(d.recovery_kind==='reset'
      ?'A paired computer is factory resetting this board over its USB cable'
      :'Recovery mode is open on this board\'s USB - BOOT was held. It closes in '+Math.max(1,Math.ceil((d.recovery_left_s|0)/60))+' min');
    REC_OPEN=r;
  }
  if(d.reset_request)frAsk(d.reset_request);
  if(d.unicode_mac!==undefined)paintUni(d);
  paintKb(d);
  if(d.pointer_mode)$('ptrMode').textContent=modeWord(d.pointer_mode);
  if(d.agent_link!==undefined&&$('tAgentLink'))$('tAgentLink').classList.toggle('on',!!d.agent_link);
  taskBanner(d.term?d.term.title:null);   // D-24: a task another phone started shows here too
  // A task typed from here that the board no longer runs, whose end this page never heard (the socket
  // dropped while it ran): end it and say so - else every later command waits "already running" for ever.
  if(TASK&&TASK.typed&&!TASK.hidden&&(!d.term||d.term.title!==TASK.title)&&Date.now()-TASK.typed>3000)
    termEvent({event:'term',phase:'lost',title:TASK.title});
  if(d.agent_held!==undefined){AI_HELD=!!d.agent_held;if(d.agent_who)AI_WHO=d.agent_who;
    if(d.agent_active)aiUse(d.agent_active);else aiPaint();}   // D-25
  // Screen sharing: counts only. A change means a computer came, went or asked
  // to pair - worth re-reading the list, but only where it is shown.
  if(d.comp_paired!==undefined){
    const k=d.comp_paired+'/'+d.comp_online+'/'+d.comp_pending;
    if(k!==SCR.counts){SCR.counts=k;if(curView==='screen'||SCR.float||WATCH.on||WALL.on||d.comp_pending)scrList();}
  }
  // How many dashboards the board is serving. Polled, so a second phone opening
  // this page shows up here on its own - and so does a tab that was left open
  // somewhere and is still holding a socket.
  if(d.ws_clients!==undefined){
    // Devices, not pages: a phone with the dashboard and a watch window is one.
    const pages=d.ws_clients|0, n=d.ws_devices!==undefined?d.ws_devices|0:pages, ap=d.ap_clients|0;
    $('connN').textContent=n;
    const pill=$('connPill');
    pill.classList.toggle('multi',n>1);
    pill.title=(n===1?'1 device':n+' devices')+(pages>n?' ('+pages+' pages)':'')+' connected to this board'+
      (ap?' \u00b7 '+ap+' device'+(ap===1?'':'s')+' on its access point':'')+
      (n>1?' \u2014 they share the link, so the pointer can feel slower':'');
  }
  // The access PIN decides what half the dashboard is allowed to offer, and it
  // can be turned on from Settings or from another phone entirely. Notice it
  // changing and rebuild whatever depended on it, rather than leaving the other
  // tabs showing a stale "set a PIN first".
  if(d.ap_open!==undefined)AP_OPEN=!!d.ap_open;
  if(d.auth_set!==undefined){
    $('pinProof').style.display=(!d.auth_set&&!AP_OPEN)?'':'none';
    // Nothing to turn off or forget until a PIN exists.
    $('btnPinOff').style.display=$('btnPinForgot').style.display=d.auth_set?'':'none';
    $('authState').textContent=d.auth_set?'On':'Off';
    if(AUTH_SET!==null&&AUTH_SET!==!!d.auth_set){loadPcs();loadVault();}
    AUTH_SET=!!d.auth_set;
  }
  // Being reachable from a whole network instead of only from radio range is a
  // real change in exposure, and it is invisible unless we say so.
  if(d.lan_exposed!==undefined)$('lanWarn').style.display=d.lan_exposed?'':'none';
  if(d.ap_pass_default!==undefined||d.ap_pass_generated!==undefined){
    const adv=$('apAdvice');
    if(d.ap_pass_default){
      adv.style.display='';adv.classList.add('warnbox');
      $('apAdviceTitle').textContent='Change this password';
      $('apAdviceText').textContent='This board still uses the password every board used to ship with, so anyone who has seen this project knows it. Choose your own below.';
    }else if(d.ap_pass_generated){
      adv.style.display='';adv.classList.remove('warnbox');
      $('apAdviceTitle').textContent='Recommended: choose your own password';
      $('apAdviceText').textContent='This board made its own WiFi password, unique to it. Keeping it is fine; one you choose is easier to remember. You can always read it back over the USB cable.';
    }else adv.style.display='none';
  }
  if(d.power_mode)paintPower(d);
  if(d.ota_state!==undefined)paintOta(d);
  if(d.gamepad!==undefined&&d.gamepad!==GP.enabled){GP.enabled=d.gamepad;gpSync();gpKick();}
  if(d.wiggle_mode!==undefined)$('wigState').textContent=d.wiggle_active?('Active - '+d.wiggle_mode):'Idle';
  if(d.firmware){
    $('brandsub').textContent=d.firmware.replace('hid_fi_','');
    $('colVer').textContent=d.firmware.replace('hid_fi_','')+(d.chip?' \u00b7 '+d.chip:'');
  }
  if(d.ap_ssid!==undefined){
    if(!$('apSsid').value)$('apSsid').value=d.ap_ssid;
    // RSSI only means something to people who already know what it means, so it
    // is shown as words with the number kept for anyone debugging.
    const sig=r=>r>=-55?'strong':r>=-67?'good':r>=-75?'weak':'very weak';
    // The board has one radio, so the access point and the home network are always
    // on the same channel. Saying which one decided it explains why the access
    // point moves when you join a network.
    const chan=d.channel
      ? (d.channel+' \u00b7 2.4 GHz'+(d.wifi_connected?', set by '+d.wifi_ssid:''))
      : '-';
    $('netInfo').innerHTML=
      row('Access point',d.ap_running===false?'off to save power':d.ap_ssid)+row('AP address',d.ap_ip)+
      row('mDNS',d.mdns?d.mdns+'.local':'-')+
      row('Home network',d.wifi_connected
        ? (d.wifi_ssid+'  '+sig(d.wifi_rssi)+' ('+d.wifi_rssi+' dBm)')
        : d.sta_away
          ? ('none of your '+(d.sta_known||'')+' saved network'+(d.sta_known===1?'':'s')+' in range \u00b7 looking again soon')
        : d.sta_phase==='reconnecting'
          ? ('reconnecting to '+(d.sta_target||'it')+(d.sta_down_s!=null?' \u00b7 away '+upt(d.sta_down_s):'')+(d.sta_reason?' \u00b7 '+d.sta_reason:''))
          : (d.sta_phase==='failed'?'join failed':'not connected'))+
      (d.wifi_connected?row('Address on it',d.wifi_ip+(d.sta_ip_mode==='static'?'  fixed':d.sta_ip_mode==='dhcp_fallback'?'  from router':'')):
        (d.sta_last_ip?row('Last address',d.sta_last_ip):''))+
      (d.sta_prev_ip?row('Address before',d.sta_prev_ip+'  (changed '+d.sta_ip_changes+'\u00d7 since start)'):'')+
      (d.sta_drops?row('Dropped since start',d.sta_drops+'\u00d7, rejoined by itself'+(d.wifi_connected?'':' when it can')):'')+
      (d.mdns&&d.wifi_connected?row('Bookmark this','http://'+d.mdns+'.local/ \u2014 follows the board if its address changes'):'')+
      row('Channel',chan)+
      (d.mac?row('MAC (home network)',d.mac):'')+
      (d.ap_mac?row('MAC (access point)',d.ap_mac):'')+
      row('AP clients',d.ap_clients)+row('Socket clients',d.ws_clients);
    $('devInfo').innerHTML=
      row('Firmware',d.firmware)+row('Uptime',upt(d.uptime_sec))+
      // the die, not the air: for comparing and for a trend (docs/COMMANDS.md, temp_c)
      (d.temp_c===undefined?'':row('Chip temperature',d.temp_c==null?'not available':
        d.temp_c.toFixed(1)+' \u00b0C'+(d.temp_peak_c!=null?'  (peak '+d.temp_peak_c.toFixed(1)+' \u00b0C since start)':'')))+
      row('Free heap',bytes(d.free_heap)+(d.heap_floor?'  (lowest '+bytes(d.heap_floor)+')':''))+
      row('PSRAM',bytes(d.free_psram)+' / '+bytes(d.total_psram))+
      row('HID',d.hid_ready?'ready':'not ready')+
      row('USB',d.usb_mounted===false?'not connected':(d.usb_suspended?'host asleep':'awake'))+
      row('Pointer',d.pointer_mode)+
      row('PC state',d.pc_state)+row('Commands',d.cmd_count+' total, '+d.wifi_cmd_count+' wireless');
  }
}
// The mode is what you asked for; radio_awake is what is actually happening,
// which is the honest answer to "why does it feel slow right now".
function paintPower(d){
  if(d.power_mode||d.mode)$('pwrState').textContent=({performance:'Performance',balanced:'Balanced',saver:'Saver'})[d.power_mode||d.mode]||'Balanced';
  // Espressif: modem sleep works in station-only mode, so while the access point is
  // on the radio stays awake whatever the mode asks (docs/HARDWARE.md, "Heat").
  const bits=[d.radio_awake===false?(d.ap_running===false?'Radio sleeping':'Radio stays awake: the access point keeps it on'):'Radio awake'];
  if(d.ap_running===false)bits.push('access point off, hold BOOT to restore');
  $('pwrSub').textContent=bits.join(' \u00b7 ');
  document.querySelectorAll('[data-pwr]').forEach(b=>b.classList.toggle('on',b.dataset.pwr===(d.power_mode||d.mode)));
  if(d.ap_auto_off!==undefined)$('tApOff').classList.toggle('on',!!d.ap_auto_off);
}
const row=(k,v)=>'<dt>'+esc(k)+'</dt><dd>'+esc(v)+'</dd>';
const upt=s=>s<60?s+'s':s<3600?Math.floor(s/60)+'m '+(s%60)+'s':Math.floor(s/3600)+'h '+Math.floor((s%3600)/60)+'m';
const bytes=b=>b>1048576?(b/1048576).toFixed(1)+' MB':b>1024?(b/1024).toFixed(0)+' KB':b+' B';

// =====================================================================
//  help - one sheet per view, so the info button is never generic
// =====================================================================
const HELP={
 minis:['Minis',[
  ['mic','Say "Hi ESP"','Then what you want: "turn on the kitchen light". As long as sound leaves the Mini its blue light is on, with a short wink every second. Muted, it hears nobody, and only a hand switches it on again: here or in HID-Fi Companion, never a voice.'],
  ['eye','What its light says','Slowly on and off: the computer works on it. Two short flashes again and again: it needs an answer, here or on another dashboard. One long one: done.'],
  ['bolt','Three slow blinks','The Mini heard you, but nobody can help right now: no computer listens, and this board does not know that sentence by itself.'],
  ['power','Lamps and switches','Tap one. It changes here when the thing itself has said that it did it.'],
  ['edit','The pencil','Name, room, and which shortcut its button presses on this computer.'],
  ['cpu','Without a computer','This board understands whole sentences made of your names and rooms. A new name is learnt by itself.']
 ],'A Mini is not an alarm system: never rely on it for smoke, gas, health or a door lock.'],
 pad:['Trackpad gestures',[
  ['cursor','One finger','Move the pointer.'],
  ['click','Tap','Left click.'],
  ['hand','Press and hold, then move','The reliable grab. A ring fills, the pad turns green, and the button is held down - use this for a window title bar or the hand tool in an image viewer.'],
  ['drag','Tap, then press again','Lift straight away and it is a double click. Move or keep holding and it becomes a drag instead.'],
  ['scroll','Two fingers','Scroll vertically and horizontally. Pinch to zoom.'],
  ['click','Two finger tap','Right click.'],
  ['layers','Three fingers','Slide sideways and the app switcher opens while your fingers are still down, stepping window by window - lift when the one you want is highlighted, exactly like a Windows touchpad. Up is task view, down shows the desktop. Tap for middle click.'],
  ['appswitch','Hold Switch app','Holds Alt down so the host keeps its switcher open. Slide to pick a window, let go to raise it.'],
  ['keyboard','Keyboard button','Flips this card between the trackpad and a keyboard, so you can click and then type without leaving the page. Grab is released for you on the way in, and any held key on the way out.'],
  ['layers','Swipe sideways','A quick flick across empty space moves to the next or previous tab. It is ignored on the pad, the keyboard, a key, a knob, a stick, the computer\'s screen, during a hold, with two fingers, on anything slower than a flick, and anywhere on the Screen tab while a screen is shown there.']
 ],'For long drags use Grab in the pad toolbar - it holds the button down until you tap it again. If you drag windows a lot, turn on Three finger drag under Feel: it never sends a click first, so nothing can be misread as a double click.'],

 keys:['Keyboard',[
  ['keyboard','Type field','Sends the text as keystrokes. Enter sends it and presses Return at the end.'],
  ['hand','Hold a modifier','Hold Ctrl, Alt, Shift or Win with one finger and strike another key with a second finger, exactly like a physical keyboard.'],
  ['click','Tap a modifier','A quick tap latches it for the next key only, for one-handed use. Tap it again to drop it.'],
  ['layers','123 and ABC','The key on the left of the bottom row swaps letters for symbols. Every printable ASCII character is on one of the two layers, and digits are on both.'],
  ['cursor','Also on the trackpad','The same keyboard sits on the Trackpad tab behind the keyboard button, for when you need a few keystrokes without leaving the pointer. Both share one state, so a modifier latched on either applies to both.'],
  ['term','Custom combo','Type something like CTRL+SHIFT+ESC and press it.'],
  ['save','Macros','Eight slots stored on the board, so every phone sees the same ones. Long press a slot to edit. Verbs are key, text, delay and click.']
 ],'Anything held is released if this page closes or the board loses the socket, so a modifier cannot get stuck down on the PC.'],

 short:['Shortcuts',[
  ['command','Pick your OS','macOS, Windows and Linux use different keys. The choice is remembered on this phone.'],
  ['search','Search','Filters on the name or on the keys themselves. Matching groups open automatically.'],
  ['layers','Groups','Tap a heading to open or close it. Whatever you leave open is remembered.'],
  ['bolt','Tap to send','Tapping a shortcut presses it on the PC straight away.'],
  ['search','Open an app','Type a name, or tap one, and the board opens it through the computer\'s own search.']
 ],'Only combos this board can actually send are listed. Where an operating system has no equivalent, the shortcut is hidden for it rather than shown as a button that would do nothing.'],

 media:['Media and knobs',[
  ['knob','Turn a knob','Drag around the dial. Each detent is one step, with a haptic tick.'],
  ['volx','Press and hold a knob','Holding without turning mutes, the way a real volume knob clicks in.'],
  ['edit','Edit anything','The pencil on a knob, or a long press on a quick action, opens its editor. Changes are saved on the board.'],
  ['play','Playback','Standard USB media keys, understood by Windows, macOS and Linux with no driver.'],
  ['bolt','Quick actions','Mic mute and call keys differ per laptop and per app, so every button here is editable.']
 ],'The board cannot read the PC back, so a knob shows the turn you just made, not the level the machine is actually at. Mute is tracked as intent - tap it again to undo.'],

 game:['Controller',[
  ['gamepad','Enable it first','The controller is a second USB device, off by default so it does not clutter the host. Turning it on reboots the board.'],
  ['cursor','Sticks','Drag inside a stick. It springs back to centre when you let go.'],
  ['layers','Buttons and D-pad','Press and hold works, so you can hold a trigger and move a stick at the same time.']
 ],'It reports as a standard gamepad, so anything that reads XInput or DirectInput will see it.'],

 power:['Session',[
  ['unlock','Unlock','Types your PC password as keystrokes. Nothing is typed until you ask for it.'],
  ['shield','Saved PCs','A password saved here lives on the board, so any phone can unlock that machine without retyping it. It is never sent back to this page.'],
  ['lock','Lock','Sends Win+L on a PC, Ctrl+Cmd+Q on a Mac. Lock then unlock does both, three seconds apart.'],
  ['present','Presenter','Arrow keys and F5, plus B and W for a black or white slide in PowerPoint.'],
  ['clock','Talk timer','Runs in this browser only. It never touches the PC.'],
  ['bolt','Stay awake','Nudges the cursor and puts it straight back, so the net movement is zero and nothing drifts across the screen.']
 ],'A sleeping PC has the USB bus suspended and reads nothing the board sends, so Wake asks the bus to resume first. That only works if the PC is set to allow this device to wake it. Saving a PC password needs an access PIN, because flash is not encrypted and anyone in radio range could otherwise use it.'],

 setup:['Settings',[
  ['wifi','Network','The board always runs its own access point and can join your home network at the same time. It is never one or the other, so a failed join can never lock you out.'],
  ['cpu','Fixed IP','Optional. Pick an address outside the router DHCP range. If it cannot be used the board falls back to DHCP by itself and says so.'],
  ['shield','Access point','Change the default password. Every board ships with the same one, so it protects nothing until you do. Removing the password is a separate toggle, never just an empty field.'],
  ['wifi','Two MAC addresses','One for the home network, which is what a router DHCP list or MAC filter shows, and one for the access point, which is what a phone sees. Same radio, different addresses.'],
  ['layers','Connected clients','Everything joined to the access point, with signal and address. Names are not shown because a WiFi client never has to give one, and phones randomise their address as well.'],
  ['save','Stored on the board','What is in permanent memory and how full it is. Passwords and PINs only ever report as set or not set.'],
  ['shield','Access PIN','Four digits, gating wireless clients only. USB serial is never gated, so you can always recover over the cable.'],
  ['lock','On a home network','Radio range is a limit. A network is not. Once the board joins one, every device on that network can reach it, so wireless control is refused until a PIN is set.'],
  ['lock','Wrong PINs','The board locks out for longer after each wrong guess, up to five minutes a try, so 10,000 combinations cannot be walked through.'],
  ['shield','Where your WiFi password goes','Type it while you are on the board\'s own access point and WPA2 covers it the whole way - nothing else is in between. There is no HTTPS here, because a board this size cannot hold a certificate anyone could trust, so over your home network the same form travels in the clear and anyone able to watch that network could read it. Join from the access point.'],
  ['bolt','Power','The radio is where the power goes, and keeping it awake is what makes the pointer feel instant. Balanced keeps it awake while you are connected and lets it sleep when you are not.'],
  ['cursor','Pointer mode','Relative moves by deltas like a mouse. Absolute moves the board\'s own cursor to a coordinate. The board has both pointers at once, so switching is instant and nothing restarts.'],
  ['cpu','Test HID','Types HID_OK on the PC, which proves the USB keyboard is alive.']
 ],'A join can only fail for a handful of reasons: the board is 2.4 GHz only and cannot see a 5 GHz network at all, and anything else is almost always the password. Reset WiFi clears only the saved home network - the access point name and password stay exactly as they are. If power saving has switched the access point off, holding BOOT for two seconds always brings it back.']
};
function showHelp(){
  const h=HELP[curView];
  if(!h)return;
  sheet(h[0],'<div class="list">'+h[1].map(r=>item(r[0],r[1],r[2])).join('')+'</div>'+
    (h[2]?'<p class="hint" style="margin-top:12px">'+esc(h[2])+'</p>':''));
}

// =====================================================================
//  wiring
// =====================================================================
function bindAll(){
  document.querySelectorAll('[data-mb]').forEach(b=>b.onclick=()=>txBtn(+b.dataset.mb,2,1));
  document.querySelectorAll('[data-mb2]').forEach(b=>b.onclick=()=>txBtn(+b.dataset.mb2,2,2));
  document.querySelectorAll('[data-gs]').forEach(b=>{
    // Switch app is the one gesture with a held state, so it gets its own binding
    // and keeps the plain tap as a straight there-and-back Alt+Tab.
    if(b.dataset.gs==='switch_app')return bindAppSwitch(b);
    b.onclick=()=>{send({cmd:'gesture',name:b.dataset.gs});buzz(9);};
  });
  $('aswPrev').onclick=()=>aswStep(-1);
  $('aswNext').onclick=()=>aswStep(1);
  $('aswUp').onclick=()=>aswArrow('UP');
  $('aswDown').onclick=()=>aswArrow('DOWN');
  $('aswGo').onclick=()=>aswClose(true);
  $('aswCancel').onclick=()=>aswClose(false);

  document.querySelectorAll('[data-os]').forEach(b=>b.onclick=()=>{
    SC_OS=b.dataset.os;
    scOsManual=true;                 // browsing another OS, so stop following the host
    try{localStorage.setItem('scos',SC_OS);}catch(e){}
    renderSC();buzz(8);toast(SC_NAME[SC_OS]+' shortcuts');
  });
  // The computer's OS lives on the board, so this drives set_host_os and the
  // reply (or the pushed host_os event) reskins everything through applyHostOs.
  document.querySelectorAll('#osSel [data-os-set]').forEach(b=>b.onclick=()=>{
    send({cmd:'set_host_os',os:b.dataset.osSet},r=>{if(r&&r.host_os)applyHostOs(r.host_os,r.host_os_source,r.host_os_detected);});
    buzz(8);
    toast(b.dataset.osSet==='auto'?'Detecting the computer':SC_NAME[b.dataset.osSet]||'Set');
  });
  document.querySelectorAll('[data-uni]').forEach(b=>b.onclick=()=>{
    const on=!b.classList.contains('on');
    send({cmd:'set_unicode',os:b.dataset.uni,on:on},r=>{if(r&&r.reply==='unicode_set')paintUni(r);});
    buzz(8);
    toast(on?'Emoji and symbols on for '+SC_NAME[b.dataset.uni]:'Emoji and symbols off for '+SC_NAME[b.dataset.uni]);
  });
  $('btnKbPick').onclick=kbPick;
  $('btnKbTest').onclick=kbTest;
  $('tKbPlaces').onclick=()=>send({cmd:'kb_layout',places:!$('tKbPlaces').classList.contains('on')},r=>{
    if(!r||r.reply!=='kb_layout')return toast((r&&r.message)||'Not changed','bad');
    paintKb(r);toast(r.layout_places?'On-screen keys press places':'On-screen keys press letters','ok');
  });
  // HID is one way, so the board cannot see whether the sample arrived. The
  // user is the only witness - their answer, not the send, flips the setting.
  document.querySelectorAll('[data-uni-test]').forEach(b=>b.onclick=()=>{
    const os=b.dataset.uniTest, name=SC_NAME[os];
    if(!confirm('Click into a text box on the '+name+' computer first.\n\nType the test sample there now?'))return;
    send({cmd:'unicode_test',os:os},r=>{
      if(!r||r.reply!=='unicode_test_sent')return toast((r&&r.message)||'Test failed','bad');
      setTimeout(()=>{
        if(confirm('Did exactly '+r.sample+' appear on the computer?\n\nOK = yes, turn it on. Cancel = no.')){
          send({cmd:'set_unicode',os:os,on:true},q=>{if(q&&q.reply==='unicode_set')paintUni(q);});
          toast('Emoji and symbols on for '+name,'ok');
        }else toast(name+' is not set up yet - follow the steps above, then test again','bad');
      },400);
    });
    buzz(8);
  });
  // The Keyboard Setup Assistant asks for the key beside each Shift; the board is
  // answers by place, so the computer's layout does not matter. One tap each.
  if($('btnIdZ'))$('btnIdZ').onclick=()=>{send({cmd:'press',keys:'POS_Z'});buzz(10);toast('Sent the key by left Shift');};
  if($('btnIdSlash'))$('btnIdSlash').onclick=()=>{send({cmd:'press',keys:'POS_SLASH'});buzz(10);toast('Sent the key by right Shift');};
  $('scq').oninput=renderSC;
  document.querySelectorAll('[data-md]').forEach(b=>b.onclick=()=>{
    if(b.dataset.md==='mute'){toggleMute();buzz(10);return;}
    send({cmd:'media',key:b.dataset.md});buzz(9);
    b.classList.remove('flash');void b.offsetWidth;b.classList.add('flash');
  });
  document.querySelectorAll('[data-sys]').forEach(b=>b.onclick=()=>{
    if(!confirm('Send '+b.dataset.sys+' to the PC?'))return;
    send({cmd:'system',action:b.dataset.sys},r=>{
      if(r&&r.action==='wake'&&r.was_suspended&&!r.remote_wakeup){
        toast('The PC is not set to allow USB wake','bad');
        sheet('Wake did not work',
          '<p class="hint">The host had the USB bus suspended and refused the resume, which means this device is not armed as a wake source. Nothing the board sends can wake it until that is changed.</p>'+
          '<div class="list" style="margin-top:12px">'+
          item('cpu','On the PC','Device Manager, find the HID keyboard under Human Interface Devices, Power Management tab, tick Allow this device to wake the computer.')+
          item('bolt','In the BIOS','Enable wake on USB. It is often called USB Wake Support or Wake on USB.')+
          item('power','Modern Standby','Some laptops only wake from the power button by design, whatever the USB settings say.')+
          '</div>');
      }else if(r&&r.action==='wake'){toast('Wake sent','ok');}
      refresh();
    });
  });
  document.querySelectorAll('[data-pr]').forEach(b=>b.onclick=()=>{send({cmd:'presenter',action:b.dataset.pr});buzz(8);});
  // D-19: both pointers always exist, so the mode is a saved preference that applies at once.
  document.querySelectorAll('[data-ptr]').forEach(b=>b.onclick=()=>{
    send({cmd:'pointer_mode',mode:b.dataset.ptr},r=>{
      if(r&&r.status==='ok'){$('ptrMode').textContent=modeWord(r.mode);toast('Pointer: '+modeWord(r.mode),'ok');buzz(8);}
      syncAll();
    });});

  // macOS = content follows your fingers, Windows = classic wheel direction.
  // It flips both axes, not just vertical.
  document.querySelectorAll('[data-scroll]').forEach(b=>b.onclick=()=>{
    S.nat=(b.dataset.scroll==='mac');saveFeel();syncScroll();buzz(8);
    toast(S.nat?'macOS scrolling':'Windows scrolling');
  });

  ['btnGrab','btnGrab2','btnGrab3','btnGrab4'].forEach(id=>{const b=$(id);if(b)b.onclick=()=>setGrab(!grabLock);});
  bindWheel($('mWheel'));

  // Two ways to show the same three buttons: a plain row, or the shape of a mouse.
  const setBtnView=m=>{
    $('btnsRow').style.display=m?'none':'';
    $('btnsMouse').style.display=m?'':'none';
    $('btnBtnView').classList.toggle('on',m);
    try{localStorage.setItem('btnview',m?'mouse':'row');}catch(e){}
  };
  let btnMouse=false;
  try{btnMouse=localStorage.getItem('btnview')==='mouse';}catch(e){}
  setBtnView(btnMouse);
  $('btnBtnView').onclick=()=>{btnMouse=!btnMouse;setBtnView(btnMouse);buzz(8);};
  $('btnMinis').onclick=()=>go(curView==='minis'?MINI_BACK:'minis');
  $('btnRefresh').onclick=()=>{syncAll();toast('Refreshed');};
  $('btnInfo').onclick=showHelp;

  $('btnInsStop').onclick=()=>{if(INS&&INS.ws)try{INS.ws.send('{"t":"stop"}');}catch(e){}};
  $('btnType').onclick=()=>doType(false);
  $('btnTypeEnter').onclick=()=>doType(true);
  // Typing speed (Advanced, closed by default) and Pause/Stop while it types.
  $('typeAdvBtn').onclick=()=>{
    const on=!$('typeAdv').classList.contains('open');
    $('typeAdv').classList.toggle('open',on);$('typeAdvBtn').setAttribute('aria-expanded',on);buzz(6);
  };
  document.querySelectorAll('[data-cps]').forEach(b=>b.onclick=()=>{setTypePace(+b.dataset.cps,TYPE_RHY);buzz(8);});
  $('sCps').oninput=()=>{$('vCps').textContent=$('sCps').value+'/s';};
  $('sCps').onchange=()=>setTypePace(+$('sCps').value,TYPE_RHY);
  $('tRhythm').onclick=()=>{if(TYPE_CPS)setTypePace(TYPE_CPS,!TYPE_RHY);buzz(8);};
  $('btnTypePause').onclick=()=>{
    send({cmd:'type_pause',on:!TYPE_PAUSED},r=>{if(r&&r.status==='ok')showTyping(r.left,r.paused);});buzz(8);
  };
  $('btnTypeStop').onclick=()=>{
    send({cmd:'type_stop'},r=>{
      showTyping(0,false);
      if(r&&r.dropped>0)toast('Stopped: '+r.dropped+' character'+(r.dropped>1?'s were':' was')+' not typed','ok');
    });buzz(10);
  };
  // The phone's own Go key should do the obvious thing rather than nothing.
  $('typeText').addEventListener('keydown',e=>{
    if(e.key==='Enter'){e.preventDefault();doType(true);}
  });
  $('customKeys').addEventListener('keydown',e=>{
    if(e.key==='Enter'){e.preventDefault();$('btnCombo').click();}
  });
  $('btnCombo').onclick=()=>{const v=$('customKeys').value;if(v)send({cmd:'press',keys:v});};
  $('btnMacroNew').onclick=newMacro;
  $('btnKnobNew').onclick=()=>knobEditor(-1);
  $('btnQuickNew').onclick=()=>quickEditor(-1);
  $('btnPcNew').onclick=()=>pcEditor();   // not pcEditor itself: the click event is not a PC to edit
  $('btnOpenApp').onclick=()=>openApp($('appName').value);
  renderTasks();
  $('taskAsk').addEventListener('input',renderTasks);
  $('btnVoice').onclick=voiceStart;
  $('btnVoiceTop').onclick=voiceStart;
  $('taskTabs').addEventListener('keydown',e=>{                 // arrow keys move between the tabs (ARIA tabs)
    const g=TASK_GROUPS.map(x=>x[0]),i=g.indexOf(TASK_TAB);
    const j=e.key==='ArrowRight'?i+1:e.key==='ArrowLeft'?i-1:e.key==='Home'?0:e.key==='End'?g.length-1:-9;
    if(j===-9)return;e.preventDefault();TASK_TAB=g[(j+g.length)%g.length];try{localStorage.setItem('taskTab',TASK_TAB);}catch(e2){}
    renderTasks();const b=$('taskTabs').querySelector('[aria-selected=true]');if(b)b.focus();});
  $('btnTaskCopy').onclick=taskCopy;
  $('btnTaskAgain').onclick=taskAgain;
  $('btnTaskClear').onclick=taskClear;
  $('btnTaskLine').onclick=()=>runTask('Your command',$('taskLine').value);
  $('btnTaskOwn').onclick=()=>{const b=$('btnTaskOwn'),open=b.getAttribute('aria-expanded')!=='true';
    b.setAttribute('aria-expanded',open);$('taskOwnBox').hidden=!open;if(open)$('taskLine').focus();};
  $('taskLine').addEventListener('keydown',e=>{if(e.key==='Enter')$('btnTaskLine').click();});
  $('btnTaskStop').onclick=taskStop;
  termInit();
  $('btnTaskBannerStop').onclick=taskStop;
  $('btnAiHold').onclick=aiHoldToggle;
  $('btnTaskAsk').onclick=askStart;
  $('btnBoardName').onclick=boardNameSave;
  $('boardName').addEventListener('input',e=>{e.target.dataset.dirty='1';});
  $('boardName').addEventListener('keydown',e=>{if(e.key==='Enter'){e.preventDefault();boardNameSave();}});
  $('btnAskReply').onclick=askReply;
  $('btnTalkStop').onclick=talkStop;$('btnTalkClose').onclick=talkClose;$('btnTalkSend').onclick=talkMore;$('btnTalkMic').onclick=voiceStart;
  $('talkMore').addEventListener('keydown',e=>{if(e.key==='Enter'){e.preventDefault();talkMore();}});
  $('btnTalkKeep').onclick=talkKeep;
  $('btnMineWake').onclick=()=>wakeOr('Wake the computer',null,()=>{mineLoad();toast('It is awake','ok');});
  $('btnTalkFresh').onclick=()=>{const q=TALK&&TALK.asked;if(q&&!talkSay({t:'task',request:q,fresh:true}))talkStart(q,true);};
  $('btnTalkGo').onclick=()=>go('ai');$('btnTalkBarStop').onclick=talkStop;
  $('askReply').addEventListener('keydown',e=>{if(e.key==='Enter'){e.preventDefault();askReply();}});
  $('taskAsk').addEventListener('keydown',e=>{     // Enter asks Claude only when no task matches; else the list is the answer
    if(e.key!=='Enter')return;e.preventDefault();
    // "Play nbx" that can only mean a remembered task: run, as when it is said aloud.
    const q=$('taskAsk').value.trim();if(q)return mineMeant(q,(m,v)=>{if(m&&!(TALK&&TALK.busy&&!TALK.over)){$('taskAsk').value='';$('taskAsk').blur();renderTasks();mineRun(m,v||{});}else taskEnter();});
    taskEnter();});
  const taskEnter=()=>{
    const first=$('taskChips').querySelector('.taskrow');if(first&&taskQuery())first.focus();else askStart();};
  $('btnAskRun').onclick=()=>askRun(false);
  $('btnAskNext').onclick=()=>{if(ASK){ASK.stopped=false;askAI();}};
  $('btnAskStop').onclick=askStop;
  $('tAskAuto').classList.toggle('on',askAutoOn());$('tAskAuto').setAttribute('aria-pressed',askAutoOn());
  $('tAskAuto').onclick=()=>{const on=!askAutoOn();try{localStorage.setItem('askAuto',on?'1':'0');}catch(e){}
    $('tAskAuto').classList.toggle('on',on);$('tAskAuto').setAttribute('aria-pressed',on);toast(on?'Claude runs read-only steps without asking - changes still ask':'Claude asks before every step','ok');};
  $('appName').addEventListener('keydown',e=>{if(e.key==='Enter'){e.preventDefault();openApp($('appName').value);}});
  $('btnVaultNew').onclick=()=>vaultEditor();
  $('btnVaultPin').onclick=vaultPinEditor;
  $('btnVaultWipe').onclick=vaultWipe;

  $('btnUnlock').onclick=()=>{
    const pw=$('unlockPw').value;if(!pw)return toast('Enter the password','bad');
    // The board cannot see the real lock state, so if it wrongly believes the PC
    // is already unlocked it would refuse. A tap here is a deliberate ask, so on
    // that reply we offer to type anyway rather than dead-end.
    const go=force=>send({cmd:'unlock',password:pw,ctrl_alt_del:$('tCad').classList.contains('on'),force:!!force},r=>{
      if(r&&r.reply==='already_unlocked'){
        if(confirm('The board thinks this computer is already unlocked. Type the password anyway?'))go(true);
        return;
      }
      unlockSaid(r);refresh();
    });
    go(false);
  };
  $('btnLock').onclick=()=>send({cmd:'lock'},r=>{lockSaid(r);refresh();});
  $('btnLockUnlock').onclick=()=>{
    const pw=$('unlockPw').value;if(!pw)return toast('Enter the password','bad');
    send({cmd:'lock',force:true},r=>{
      if(!r||r.status!=='ok')return lockSaid(r);              // not locked: a password typed now would land in an open window
      toast('Locking, unlocking in 3s');
      setTimeout(()=>send({cmd:'unlock',password:pw,ctrl_alt_del:$('tCad').classList.contains('on'),force:true},
        q=>{unlockSaid(q);refresh();}),3000);
    });
  };
  $('tCad').onclick=()=>$('tCad').classList.toggle('on');

  $('btnWigStart').onclick=()=>send({cmd:'wiggle',mode:'interval',amplitude:5,
    interval_ms:(+$('wigInt').value||10)*1000,force:true},()=>{toast('Wiggle on','ok');refresh();});
  $('btnWigStop').onclick=()=>send({cmd:'wiggle_stop'},()=>{toast('Wiggle off');refresh();});
  $('wigInt').oninput=()=>$('wigIntV').textContent=$('wigInt').value+'s';
  $('wigInt').value=10;$('wigIntV').textContent='10s';

  $('btnScan').onclick=scanWifi;
  document.querySelectorAll('[data-pwr]').forEach(b=>b.onclick=()=>{
    if(b.dataset.pwr==='saver'&&!confirm('Saver keeps the radio asleep, so the pointer will stutter. Use it anyway?'))return;
    send({cmd:'power_mode',mode:b.dataset.pwr},r=>{if(r&&r.status==='ok'){paintPower(r);toast('Power: '+r.mode,'ok');}});
    buzz(8);
  });
  $('btnOtaCheck').onclick=()=>send({cmd:'ota_check'},r=>{
    if(r&&r.status==='ok')paintOta({ota_step:'checking'});else toast((r&&r.message)==='busy'?'Already busy':'Could not check now','bad');});
  $('btnOtaShow').onclick=otaSheet;
  $('btnOtaApply').onclick=()=>send({cmd:'ota_apply'},r=>{
    if(r&&r.status==='ok')toast(r.waiting_for_idle?'Restarting as soon as nobody is typing':'Restarting now','ok');refresh();});
  $('btnOtaCancel').onclick=()=>send({cmd:'ota_cancel'},r=>{
    if(r&&r.status==='ok')toast(r.done==='switched_back'?'Cancelled - the board stays on this version':'Cancelled','ok');
    else toast('Just switching - try again in a moment','bad');
    refresh();});
  $('tOtaAuto').onclick=()=>{
    const on=!$('tOtaAuto').classList.contains('on');
    send({cmd:'ota_settings',auto:on},r=>{if(r&&r.status==='ok')paintOta({ota_auto:r.auto,ota_auto_security:r.auto_security});});
  };
  $('tOtaAutoSec').onclick=()=>{
    const on=!$('tOtaAutoSec').classList.contains('on');
    if(on&&!confirm('Install updates that fix security problems by themselves, as soon as they are found?\n\nThe board restarts once for each, only when nobody is typing. Other updates still wait for you.'))return;
    send({cmd:'ota_settings',auto_security:on},r=>{if(r&&r.status==='ok')paintOta({ota_auto:r.auto,ota_auto_security:r.auto_security});});
  };
  $('tApOff').onclick=()=>{
    const on=!$('tApOff').classList.contains('on');
    if(on&&!confirm('Switch the access point off once the board is on your home network and nobody has used it for ten minutes?\n\nHold BOOT for two seconds to bring it back.'))return;
    send({cmd:'power_mode',ap_auto_off:on},r=>{if(r&&r.status==='ok')paintPower(r);});
  };
  $('tStatic').onclick=()=>{
    const on=!$('tStatic').classList.contains('on');
    $('tStatic').classList.toggle('on',on);
    $('staticFields').style.display=on?'':'none';
  };
  $('btnAp').onclick=()=>{
    const s=$('apSsid').value.trim(), p=$('apPass').value;
    const open=$('tApOpen').classList.contains('on');
    if(!s)return toast('A network name is required','bad');
    // 802.11 limits the SSID to 32 BYTES. Emoji are four bytes each, so the
    // character count on screen is not the number that matters.
    const bytes=new TextEncoder().encode(s).length;
    if(bytes>32)return toast('Name is '+bytes+' bytes, the limit is 32','bad');
    if(/[\x00-\x1f\x7f]/.test(s))return toast('That name contains characters a network cannot carry','bad');
    if(!open&&p.length&&p.length<8)return toast('Password needs 8 characters or more','bad');
    if(new TextEncoder().encode(p).length>63)return toast('Password can be at most 63 bytes','bad');
    if(open&&!confirm('Remove the password from "'+s+'"?\n\nAnyone nearby will be able to join and type on this PC.'))return;
    if(!confirm('Change the access point to "'+s+'"? This phone will drop off the network straight away.'))return;
    send({cmd:'ap_configure',ssid:s,password:open?'':p,open:open},r=>{
      if(r&&r.status==='error')toast(r.message||'Rejected','bad');
    });
    apStart(s,open?'':p);
    $('apPass').value='';
  };
  // Phones on the board's own WiFi lose the internet. Sharing gives it back, at a
  // price worth stating before it is paid.
  $('tShare').onclick=()=>{
    const on=!$('tShare').classList.contains('on');
    if(on&&!confirm('Share your home internet with phones on the board\'s WiFi?\n\n'+
      '- Anything that joins the board\'s WiFi can then reach your home network.\n'+
      '- Web traffic shares the radio with the pointer, so both can feel slower.\n\n'+
      'Usually better: stay on your home WiFi and open the board by its address.'))return;
    send({cmd:'internet_share',on:on},r=>{
      if(r&&r.status==='ok'){paintShare(r.on,r.active,r.waiting_for);toast(on?'Sharing the home internet':'Not sharing','ok');}
      else toast((r&&r.message)||'Could not change it','bad');
    });
  };
  // D-21: the agent link from the dashboard - a choice, explained before it is made, PIN-gated on the board
  $('tAgentLink').onclick=()=>{
    const on=!$('tAgentLink').classList.contains('on');
    if(on&&!confirm('Switch on the AI agent link?\n\n'+
      '- The HID-Fi Companion paired with this board can then type and point on this computer through the USB cable.\n'+
      '- Every command is signed with that pairing, so no other program can use it.\n'+
      '- The board restarts now to add the link. If your Mac asks "Allow accessory to connect?", choose Allow.'))return;
    send({cmd:'agent_link',on:on},r=>{
      if(r&&r.status==='ok'){$('tAgentLink').classList.toggle('on',!!r.on);
        // each USB layout is a new accessory to a Mac: it holds the keyboard until someone allows it (2026-12-10)
        toast(r.changed?((r.on?'Agent link on - the board is restarting':'Agent link off - the board is restarting')+'. If your Mac asks "Allow accessory to connect?", choose Allow.'):(r.on?'Agent link already on':'Agent link already off'),'ok');}
      else toast((r&&r.message)||'Could not change it','bad');
    });
  };
  $('tApOpen').onclick=()=>{
    const on=!$('tApOpen').classList.contains('on');
    $('tApOpen').classList.toggle('on',on);
    $('apPass').disabled=on;
    $('apPass').placeholder=on?'not used - the network will be open'
                              :'Blank keeps the current one';
  };
  $('btnClients').onclick=loadClients;
  $('connPill').onclick=showDashboards;
  $('connPill').onkeydown=e=>{if(e.key==='Enter'||e.key===' '){e.preventDefault();showDashboards();}};
  $('btnStorage').onclick=loadStorage;
  // Live byte count, because "how long is my name" has a surprising answer once
  // an emoji is in it.
  const apCount=()=>{
    const v=$('apSsid').value, b=new TextEncoder().encode(v).length;
    const el=$('apBytes');
    if(!el)return;
    el.textContent=b+' / 32 bytes';
    el.style.color=b>32?'var(--bad)':b>26?'var(--warn)':'var(--fg3)';
  };
  $('apSsid').addEventListener('input',apCount);apCount();
  $('apnewReload').onclick=()=>location.reload();
  const pinSet=bindPin('pinSet');
  // The board erases the vault when the access PIN is replaced by someone who
  // could not produce the old one. This page usually can, so it sends it and
  // the user keeps their passwords through an ordinary PIN change.
  const applyPin=v=>{
    const m={cmd:'set_auth',token:v,old:sessionStorage.getItem('pin')||''};
    // The first PIN needs the board's WiFi password (unless its WiFi is open).
    if(v&&!AUTH_SET&&!AP_OPEN){
      const pw=$('pinProofPw').value;
      if(!pw){toast('Enter this board\'s WiFi password first','bad');$('pinProofPw').focus();pinSet.reject();return;}
      m.ap_password=pw;
    }
    send(m,r=>{
    if(r&&r.reply==='ap_password_required'){toast(r.message||'That is not this board\'s WiFi password','bad');pinSet.reject();return;}
    if(r&&r.status==='ok'){
      $('pinProofPw').value='';
      v?sessionStorage.setItem('pin',v):sessionStorage.removeItem('pin');
      toast(v?'PIN set':'PIN turned off','ok');
      if(r.vault_wiped)toast('Stored passwords were erased with the old PIN','bad');
      pinSet.clear();
      syncAll();
    }else{toast((r&&r.message)||'Failed','bad');pinSet.reject();}
    });
  };
  $('btnPin').onclick=()=>{
    const v=pinSet.value();
    if(v.length!==4){toast('Enter all four digits','bad');pinSet.reject();return;}
    applyPin(v);
  };
  // Without a PIN the vault guards nothing, so the board will not keep it. Say
  // that before it happens rather than in a toast afterwards.
  $('btnPinOff').onclick=()=>{
    if(!confirm('Turn the PIN off? Anyone in radio range could then type on this PC.'))return;
    if(VAULT.length&&!confirm('Your '+VAULT.length+' stored '+
        (VAULT.length===1?'password':'passwords')+' will also be erased.\n\n'+
        'Without a PIN there is nothing guarding them, so the board does not keep them.'))return;
    applyPin('');
  };
  $('btnTestHid').onclick=()=>send({cmd:'test_hid'});
  $('btnSecInfo').onclick=secInfo;
  $('btnFactory').onclick=()=>frSheet(null);
  $('btnPinForgot').onclick=()=>forgotPin(false);
  $('pinProofEye').onclick=()=>{
    const p=$('pinProofPw'), show=p.type==='password';
    p.type=show?'text':'password';$('pinProofEye').textContent=show?'Hide':'Show';
  };
  guardAutofill($('pinProofPw'));
  $('btnWifiReset').onclick=()=>{if(confirm('Clear saved home-network credentials?'))send({cmd:'wifi_disconnect'});};

  $('btnPresPlay').onclick=()=>presToggle();
  $('btnPresReset').onclick=()=>{presT=0;presStop();renderPres();};

  const bind=(id,vid,key,fmt)=>{
    const el=$(id);el.value=S[key];$(vid).textContent=fmt(S[key]);
    el.oninput=()=>{S[key]=parseFloat(el.value);$(vid).textContent=fmt(S[key]);saveFeel();};
  };
  bind('sSens','vSens','sens',v=>v.toFixed(1));
  bind('sAcc','vAcc','acc',v=>v.toFixed(1));
  bind('sScr','vScr','scr',v=>v.toFixed(1));
  bind('sMom','vMom','mom',v=>v<=0?'off':v.toFixed(2));
  [['tTap','tap'],['t3D','f3drag'],['t3A','f3app'],['tHap','hap']].forEach(([id,k])=>{
    const el=$(id);el.classList.toggle('on',!!S[k]);
    el.onclick=()=>{S[k]=!S[k];el.classList.toggle('on',S[k]);saveFeel();if(k==='hap'&&S[k])buzz(18);};
  });
  // Saying nothing would look like a broken switch on every iPhone.
  if(!HAPTIC){
    $('tHap').classList.add('off');
    $('hapNote').style.display='';
    $('hapNote').textContent='Haptics are not available in this browser. iOS Safari has never '
      +'supported the web vibration API, so no page served from the board can buzz your phone. '
      +'Android Chrome and Firefox can. Everything else works exactly the same either way.';
  }else if(HAPTIC==='switch'){
    $('hapNote').style.display='';
    $('hapNote').textContent='Haptics here use the system tick iOS plays for a switch control, '
      +'which is the only one a web page is allowed. It is lighter than the buzz on Android.';
  }
  syncScroll();
}
function syncScroll(){
  document.querySelectorAll('[data-scroll]').forEach(b=>
    b.classList.toggle('on',(b.dataset.scroll==='mac')===!!S.nat));
}
// =====================================================================
//  scroll wheel on the mouse graphic
// =====================================================================
// A real wheel gives you a detent every few degrees, so this counts pixels into
// notches rather than streaming a continuous delta - that is what makes it feel
// like a wheel instead of a slider. A drag that never reaches one notch is a
// middle click, which is what the button used to be.
const WHEEL_PX=16;
function bindWheel(el){
  if(!el)return;
  let y0=0, acc=0, notches=0, t0=0;
  el.addEventListener('pointerdown',e=>{
    el.setPointerCapture(e.pointerId);
    y0=e.clientY; acc=0; notches=0; t0=performance.now();
    el.classList.add('spin');
    e.preventDefault();
  },{passive:false});

  el.addEventListener('pointermove',e=>{
    if(!t0)return;
    acc+=e.clientY-y0; y0=e.clientY;
    while(Math.abs(acc)>=WHEEL_PX){
      const dir=acc>0?-1:1;                    // drag down scrolls down
      acc-=Math.sign(acc)*WHEEL_PX;
      notches++;
      txMove(0,0,S.nat?-dir:dir,0);
      buzz(4);
    }
    e.preventDefault();
  },{passive:false});

  const up=e=>{
    if(!t0)return;
    el.classList.remove('spin');
    // never moved far enough to turn the wheel -> it was a press
    if(notches===0&&performance.now()-t0<600){txBtn(4,2,1);buzz(9);}
    t0=0;
    e.preventDefault();
  };
  el.addEventListener('pointerup',up,{passive:false});
  el.addEventListener('pointercancel',up,{passive:false});
}

// =====================================================================
//  connected clients + what is stored on the board
// =====================================================================
// Every open dashboard, whichever network it came over. The header's number
// counts these, so this is what answers "why does it say 3?" - usually a tab
// left open on a laptop, which reconnects by itself whenever the board restarts.
function dashListHtml(r){
  // One row per device (address); its pages - a dashboard, a watch window - together.
  const g=[];
  ((r&&r.dashboards)||[]).forEach(x=>{const o=g.find(y=>y.ip===x.ip);
    if(o){o.pages++;o.you=o.you||x.you;o.signed_in=o.signed_in||x.signed_in;}else g.push(Object.assign({pages:1},x));});
  if(!g.length)return '<p class="hint">No dashboards are open.</p>';
  return g.map(x=>
    '<div class="item" data-dash="'+esc(x.ip)+'">'+ico(x.network==='board'?'wifi':'devices')+
    '<div class="tx"><b>'+esc(x.ip)+(x.you?' <span class="tag">this device</span>':'')+'</b>'+
    '<span>'+(x.network==='board'?'on the board\u2019s own WiFi':'over your home network')+
    (x.pages>1?' \u00b7 '+x.pages+' pages open':'')+
    (AUTH_SET?(x.signed_in?' \u00b7 signed in':' \u00b7 not signed in'):'')+'</span></div></div>').join('')+
    '<p class="hint" style="margin-top:10px">A browser tab left open anywhere counts, and reconnects by itself '+
    'when the board restarts. Close the tab to remove it.'+(AUTH_SET?'':' Set an access PIN so only devices that know it can connect.')+'</p>';
}
function showDashboards(){
  sheet('Connected dashboards','<div class="list" id="dashList"><p class="hint">Asking the board...</p></div>');
  send({cmd:'clients'},r=>{
    const l=$('dashList');if(!l)return;
    l.innerHTML=(r&&r.status==='ok')?dashListHtml(r):'<p class="hint">Could not read the list.</p>';
  });
}
// ---- Minis: the small boards of this home, on the board that is their Core ----
// Six come in one answer. Names, rooms and shortcuts are in the home's book on the board; a page only asks and tells.
let MINIS=[],MINI=null,MINI_CORE=0,miniBusy=false,miniHold=false,miniDrawn='',MINI_BACK='pad',miniTimer=0;
const MINI_WAIT={};                       // "node/thing" -> number of the order that is on its way
function miniSeen(st){                    // from every status: "minis" is there only on the Core of a home
  const b=$('btnMinis'),home=st.minis!==undefined,n=st.minis_there||0;
  b.hidden=!home;
  if(home){
    $('miniN').textContent=n;b.classList.toggle('warn',n<st.minis);
    b.setAttribute('aria-label','Minis: '+n+' of '+st.minis+' in reach');b.title=n+' of '+st.minis+' in reach';
  }else if(curView==='minis')go(MINI_BACK);   // the home is gone: nothing to show here
}
// "busy" is a matter of milliseconds: the board was just talking to a Mini.
function miniAsk(o,cb,n){
  send(o,r=>{if(r&&r.busy&&(n||0)<8)setTimeout(()=>miniAsk(o,cb,(n||0)+1),120);else cb(r);});
}
// As long as the page is open it asks again: every 2 s, and quickly while an order is on its way.
function miniLoad(from,got,first){
  clearTimeout(miniTimer);
  if(curView!=='minis'||document.hidden){miniBusy=false;return;}
  if(miniBusy&&!from)return;
  miniBusy=true;got=got||[];
  miniAsk({cmd:'mini_list',from:from||1},r=>{
    if(!r||r.status!=='ok'||!r.home){miniBusy=false;miniAgain();return;}
    got=got.concat(r.nodes||[]);first=first||r;
    if(r.next){miniLoad(r.next,got,first);return;}
    miniBusy=false;MINIS=got;MINI=first;MINI_CORE=first.core;
    miniDone(first.did||[]);
    miniProgram(first.program);
    $('miniBlind').hidden=!first.blind;$('miniUnsaved').hidden=!first.unsaved;
    miniPaint();miniAgain();
  });
}
function miniAgain(){clearTimeout(miniTimer);if(curView==='minis')miniTimer=setTimeout(miniLoad,Object.keys(MINI_WAIT).length?200:2000);}
document.addEventListener('visibilitychange',()=>{if(!document.hidden&&curView==='minis')miniLoad();});
function miniAgo(s){return s<60?s+' s':s<3600?Math.floor(s/60)+' min':s<86400?Math.floor(s/3600)+' h':(s<172800?'1 day':Math.floor(s/86400)+' days');}
function miniState(m){
  return m.is==='there'?['ok','In reach']:m.is==='silent'?['warn','Silent for '+miniAgo(m.ago||0)]:
    m.is==='away'?['bad',m.ago===undefined?'Not heard since this board started':'Out of reach for '+miniAgo(m.ago)]:
    ['','Not heard yet'];
}
const MINI_UNIT={1:' %',2:' \u00b0C'};
function miniVal(t,v){return (t.scale?+(v*Math.pow(10,t.scale)).toFixed(Math.max(0,-t.scale)):v)+(MINI_UNIT[t.unit]||'');}
// What the thing itself has said. Nothing is changed on this page before that.
const MINI_WHY={1:'This Mini has no such thing any more',2:'It cannot be set to that',3:'It wants a yes first',4:'That only works by hand, at the thing itself',
  103:'Nobody knows whether it was done: the Mini did not answer',104:'Not done: the Mini is not in reach'};
function miniDone(did){
  for(const k in MINI_WAIT){
    const d=did.find(x=>x.id===MINI_WAIT[k].id),late=Date.now()-MINI_WAIT[k].at>6000;
    if(!d&&!late)continue;
    delete MINI_WAIT[k];miniDrawn='';
    if(!d)toast('The board has not said what became of it','warn');
    else if(!d.ok)toast(MINI_WHY[d.why]||'It was not done','bad');
    else{const m=MINIS.find(x=>x.node===d.node),t=m&&(m.things||[]).find(x=>x.no===d.thing);if(t&&t.want!==undefined)t.value=t.want;}
  }
}
function miniSet(node,no,v,yes){
  const m=MINIS.find(x=>x.node===node),t=m&&(m.things||[]).find(x=>x.no===no);if(!t)return;
  if(t.danger&&!yes){
    if(!confirm((v===t.from?'Turn off':'Turn on')+' "'+t.name+'"'+(m.room?' in '+m.room:'')+'?'+(t.danger>2?'\n\nMake sure nobody is in danger: you cannot see it from here.':''))){miniDrawn='';miniPaint();return;}
    yes=true;
  }
  const k=node+'/'+no;MINI_WAIT[k]={id:0,at:Date.now()};miniDrawn='';miniPaint();
  miniAsk({cmd:'mini_set',node:node,thing:no,value:v,yes:!!yes},r=>{
    if(!r||r.status!=='ok'){delete MINI_WAIT[k];miniDrawn='';miniPaint();toast((r&&r.message)||'The board did not answer','bad');return;}
    if(MINI_WAIT[k])MINI_WAIT[k].id=r.id;
    clearTimeout(miniTimer);miniTimer=setTimeout(miniLoad,60);
  });
}
function miniMic(m){
  const t=(m.things||[]).find(x=>x.kind==='mic');if(!t)return '';
  const off=m.is==='away'||m.is==='unknown',s=off?['','micoff','Nothing is known about its microphone']:t.value===0?['muted','micoff','Muted: it hears nobody']:
    m.hears?['hears','mic','Somebody is speaking to it']:m.works?['works','mic','Working on what was said']:['','mic','Waits for "Hi ESP"'];
  const w=MINI_WAIT[m.node+'/'+t.no],b=!t.set||m.is!=='there'||t.value===undefined?'':'<button class="btn sm" data-mic="'+t.no+'" data-n="'+m.node+'" data-v="'+(t.value?0:1)+'"'+(w?' disabled':'')+' aria-label="'+(t.value?'Mute ':'Let listen: ')+esc(m.name)+'">'+(t.value?'Mute':'Let it listen')+'</button>';
  return '<div class="mmic '+s[0]+'">'+ico(s[1])+'<span>'+esc(s[2])+'</span>'+b+'</div>';
}
function miniThings(m){
  const chips=[],rows=[],vals=[],gone=m.is==='away';
  (m.things||[]).forEach(t=>{
    const at=' data-n="'+m.node+'" data-t="'+t.no+'"',w=MINI_WAIT[m.node+'/'+t.no]?' wait':'',dis=gone?' disabled':'';
    if(t.kind==='mic')return;
    if(t.kind==='button'){vals.push('<div class="mval">'+esc(t.name)+(t.keys?' presses <b>'+esc(t.keys)+'</b>'+(t.core===MINI_CORE?'':' on another computer'):' presses nothing yet')+'</div>');return;}
    if(t.set&&(t.kind==='light'||t.kind==='switch')&&t.from===0)
      chips.push('<button class="chip'+(t.value?' on':'')+w+'" aria-pressed="'+!!t.value+'"'+at+dis+'>'+ico(t.kind==='light'?'sun':'power','ic-sm')+esc(t.name)+'</button>');
    if(t.set&&t.to-t.from>1&&(t.kind==='light'||t.kind==='number'))
      rows.push('<div class="slider"><label>'+esc(t.kind==='light'&&t.from===0?'Brightness':t.name)+'</label><input type="range" min="'+t.from+'" max="'+t.to+'" step="'+(t.step||1)+'" value="'+(t.value===undefined?t.from:t.value)+'" aria-label="'+esc(t.name+(t.kind==='light'&&t.from===0?', brightness':''))+'"'+at+dis+'><span class="v">'+(t.value===undefined?'?':esc(miniVal(t,t.value)))+'</span></div>');
    else if(!t.set&&t.value!==undefined)vals.push('<div class="mval">'+esc(t.name)+' <b>'+esc(miniVal(t,t.value))+'</b></div>');
  });
  return (chips.length?'<div class="chips">'+chips.join('')+'</div>':'')+rows.join('')+vals.join('');
}
function miniPaint(){
  if(miniHold)return;                      // a finger is on a slider: nothing moves under it
  const now=JSON.stringify([MINIS.map(m=>Object.assign({},m,{ago:miniState(m)[1]})),MINI&&[MINI.computers,MINI.phrases],Object.keys(MINI_WAIT)]);
  if(now===miniDrawn)return;
  miniDrawn=now;
  const there=MINIS.filter(m=>m.is==='there').length,rest=MINIS.length-there;
  const who=!MINI?'':MINI.computers?['ok',(MINI.computers>1?MINI.computers+' computers understand':'Your computer understands')+' what you say']:
    MINI.phrases?['ok','No computer listens: this board understands '+MINI.phrases+' sentences by itself']:['warn','Nobody can understand speech right now; lamps and buttons work'];
  $('miniSum').innerHTML='<span><i class="dot '+(there?'ok':'')+'"></i>'+there+' in reach</span>'+(rest?'<span><i class="dot warn"></i>'+rest+' not in reach</span>':'')+
    (who&&MINIS.length?'<span><i class="dot '+who[0]+'"></i>'+esc(who[1])+'</span>':'');
  if(!MINIS.length){$('miniRooms').innerHTML='<p class="hint" style="padding:14px 4px">No Mini belongs to this home yet. Plug one into your computer to add it.</p>';return;}
  const rooms={};MINIS.forEach(m=>{(rooms[m.room||'']=rooms[m.room||'']||[]).push(m);});
  $('miniRooms').innerHTML=Object.keys(rooms).sort((a,b)=>!a?1:!b?-1:a.localeCompare(b)).map(k=>
    '<div class="card"><div class="ch">'+ico('home')+'<h2>'+esc(k||'No room yet')+'</h2></div><div class="minis">'+
    rooms[k].sort((a,b)=>a.name.localeCompare(b.name)).map(m=>{
      const s=miniState(m);
      return '<div class="mini'+(m.is==='away'?' gone':'')+'" data-mini-box="'+m.node+'"><div class="minih"><span class="dot '+s[0]+'"></span><div class="tx"><b>'+esc(m.name)+'</b><span>'+esc(s[1])+'</span></div>'+
        '<button class="iconbtn" data-mini="'+m.node+'" aria-label="Change '+esc(m.name)+'">'+ico('edit','ic-sm')+'</button></div>'+miniMic(m)+miniThings(m)+'</div>';
    }).join('')+'</div></div>').join('');
  const box=$('miniRooms');
  box.querySelectorAll('[data-mini]').forEach(b=>b.onclick=()=>miniEdit(+b.dataset.mini));
  box.querySelectorAll('[data-mic]').forEach(b=>b.onclick=()=>{
    const t=MINIS.find(x=>x.node===+b.dataset.n).things.find(x=>x.no===+b.dataset.mic);t.want=+b.dataset.v;miniSet(+b.dataset.n,+b.dataset.mic,t.want);});
  box.querySelectorAll('.chip[data-t]').forEach(b=>b.onclick=()=>{
    const t=MINIS.find(x=>x.node===+b.dataset.n).things.find(x=>x.no===+b.dataset.t);t.want=t.value?t.from:t.to;miniSet(+b.dataset.n,+b.dataset.t,t.want);});
  box.querySelectorAll('input[type=range]').forEach(b=>{
    const t=MINIS.find(x=>x.node===+b.dataset.n).things.find(x=>x.no===+b.dataset.t);
    b.oninput=()=>{miniHold=true;b.nextElementSibling.textContent=miniVal(t,+b.value);};
    b.onchange=()=>{miniHold=false;t.want=+b.value;miniSet(+b.dataset.n,+b.dataset.t,t.want);};
    b.onpointercancel=()=>{miniHold=false;miniDrawn='';miniPaint();};
  });
}
// A new program for the Minis: the computer's app brings it (its window has the button), and here one sees how far it is.
function miniOlder(a,b){a=a.split('.').map(Number);b=b.split('.').map(Number);for(let i=0;i<3;i++)if(a[i]!==b[i])return a[i]<b[i];return false;}
function miniProgram(p){
  const e=$('miniProg'),back=MINIS.filter(m=>m.back),with_=MINIS.filter(m=>m.v),done=p?with_.filter(m=>!miniOlder(m.v,p.v)).length:0;
  let t=!p?'':p.is===1?'A new program for your Minis is coming from your computer.':
    p.is===3?'Your Minis are getting version '+p.v+' over the air: '+done+' of '+with_.length+' have it. One tries it first, then the others follow. Everything goes on working.':'';
  if(back.length)t+=(t?' ':'')+back.map(m=>m.name).join(', ')+(back.length>1?' have':' has')+' tried the new program, and it did not work there: the old one is back.';
  e.hidden=!t;if(e.textContent!==t)e.textContent=t;
}
function miniEdit(node){
  const m=MINIS.find(x=>x.node===node);if(!m)return;
  const bs=(m.things||[]).filter(t=>t.kind==='button');
  sheet('Edit Mini',
    '<div class="fld"><label for="mi_n">Name</label><input id="mi_n" maxlength="23" autocomplete="off" data-nofill value="'+esc(m.name)+'"></div>'+
    '<div class="fld"><label for="mi_r">Room</label><input id="mi_r" maxlength="23" autocomplete="off" data-nofill placeholder="e.g. Kitchen" value="'+esc(m.room)+'"></div>'+
    bs.map(t=>'<div class="fld"><label for="mi_k'+t.no+'">'+esc(t.name)+' presses</label>'+
      '<input id="mi_k'+t.no+'" maxlength="46" autocomplete="off" autocapitalize="characters" spellcheck="false" data-nofill placeholder="e.g. '+(OS==='mac'?'CMD+SHIFT+M':'CTRL+SHIFT+M')+'" value="'+esc(t.keys||'')+'">'+
      (t.keys&&t.core!==MINI_CORE?'<p class="hint" style="margin-top:6px">It presses this on another computer now. Change it here, and it is this computer\u2019s.</p>':'')+'</div>').join('')+
    (m.v?'<p class="hint">Its program: version '+esc(m.v)+'</p>':'')+
    (bs.length?'<p class="hint">The shortcut goes to the computer this board is plugged into. Empty: the button does nothing. F13 to F24 are on no ordinary keyboard, so no program uses them yet.</p>':'')+
    '<div class="row" style="margin-top:14px"><button class="btn sm bad" id="mi_del">'+ico('trash','ic-sm')+'Remove</button>'+
    '<button class="btn ok" id="mi_ok">'+ico('check','ic-sm')+'Save</button></div>',
    ()=>{
      $('mi_ok').onclick=()=>{
        const n=$('mi_n').value.trim(),r=$('mi_r').value.trim(),todo=[];
        if(n!==m.name||r!==(m.room||''))todo.push({cmd:'mini_name',node:node,name:n,room:r});
        bs.forEach(t=>{const v=$('mi_k'+t.no).value.trim();if(v!==(t.keys||''))todo.push({cmd:'mini_key',node:node,button:t.no,keys:v});});
        const next=()=>{
          if(!todo.length){closeSheet();miniLoad();return;}
          miniAsk(todo.shift(),a=>{
            if(a&&a.status==='ok')next();
            else{toast((a&&a.message)||'The board did not answer','bad');miniLoad();}     // the sheet stays: nothing typed is lost
          });
        };
        next();
      };
      $('mi_del').onclick=()=>{
        if(!confirm('Remove "'+m.name+'" from this home?\n\nIts buttons do nothing here from now on. To use it again, set it up at your computer, over its cable.'))return;
        miniAsk({cmd:'mini_remove',node:node},a=>{
          if(a&&a.status==='ok'){toast('Removed '+m.name,'ok');closeSheet();miniLoad();}
          else toast((a&&a.message)||'The board did not answer','bad');
        });
      };
    });
}
function loadClients(){
  const l=$('clientList');
  l.innerHTML='<p class="hint">Asking the board...</p>';
  send({cmd:'clients'},r=>{
    if(!r||r.status!=='ok'){l.innerHTML='<p class="hint">'+(r&&r.reply==='auth_required'
      ?'Enter the access PIN to see who is connected.':'Could not read the client list.')+'</p>';return;}
    const dash='<p class="hint" style="margin:0 0 8px"><b>Dashboards open</b></p>'+dashListHtml(r)+
      '<p class="hint" style="margin:14px 0 8px"><b>On the board\u2019s own WiFi</b></p>';
    if(!r.clients||!r.clients.length){
      l.innerHTML=dash+'<p class="hint">Nothing is connected to the board\u2019s access point right now.</p>';
      return;
    }
    l.innerHTML=dash+r.clients.map(c=>
      '<div class="item">'+ico('wifi')+
      '<div class="tx"><b>'+esc(c.ip||'no address yet')+
      (c.dashboard?' <span class="tag">dashboard open</span>':'')+
      '</b><span>'+esc(c.mac)+
      (c.quality?' &middot; '+esc(c.quality):'')+'</span></div></div>').join('')+
      (r.note?'<p class="hint" style="margin-top:10px">'+esc(r.note)+'</p>':'');
  });
}
function loadStorage(){
  const l=$('storeInfo');
  l.innerHTML=row('Reading','...');
  send({cmd:'storage_info'},r=>{
    if(!r||r.status!=='ok'){l.innerHTML=row('Storage',r&&r.reply==='auth_required'?'enter the access PIN to see it':'could not be read');return;}
    const yn=v=>v?'yes':'no';
    const n=r.nvs||{}, c=r.hid_cfg||{}, w=r.wifi_cfg||{};
    l.innerHTML=
      (n.total_entries?row('Flash entries used',n.used_entries+' of '+n.total_entries+'  ('+n.percent_used+'%)'):'')+
      (n.namespaces?row('Namespaces',n.namespaces):'')+
      row('Pointer mode',c.pointer_mode||'-')+
      row('Gamepad',yn(c.gamepad))+
      row('Access PIN',yn(c.pin_set))+
      row('Power mode',c.power_mode||'-')+
      row('AP auto off',yn(c.ap_auto_off))+
      row('Dashboard layout',(c.ui_bytes||0)+' bytes')+
      row('Home network',w.sta_ssid?w.sta_ssid:'none saved')+
      row('Its password',yn(w.sta_pass_set))+
      row('Fixed IP',w.static_ip?w.static_ip+' via '+(w.static_gw||'?'):'not set')+
      row('AP name',w.ap_ssid?w.ap_ssid:'default')+
      row('AP password',w.ap_open?'none - open network':yn(w.ap_pass_set));
  });
}
const item=(i,t,d)=>'<div class="item">'+ico(i)+'<div class="tx"><b>'+esc(t)+'</b><span style="white-space:normal">'+esc(d)+'</span></div></div>';
// ---- typing speed (keyboard view, Advanced) ------------------------------------
let TYPE_CPS=0,TYPE_RHY=false,TYPE_PAUSED=false;
function applyTypePace(cps,rhy){
  TYPE_CPS=cps|0;TYPE_RHY=!!rhy;
  $('typeAdvSum').textContent=TYPE_CPS?TYPE_CPS+'/s':'Fastest';
  document.querySelectorAll('[data-cps]').forEach(b=>b.classList.toggle('on',(+b.dataset.cps)===TYPE_CPS));
  if(TYPE_CPS)$('sCps').value=TYPE_CPS;
  $('vCps').textContent=TYPE_CPS?TYPE_CPS+'/s':'Fastest';
  $('tRhythm').classList.toggle('on',TYPE_RHY&&TYPE_CPS>0);
  $('tRhythm').setAttribute('aria-pressed',TYPE_RHY&&TYPE_CPS>0);
  $('tRhythm').disabled=!TYPE_CPS;      // a rhythm needs a pace
}
function setTypePace(cps,rhy){
  send({cmd:'type_settings',cps:cps,rhythm:!!rhy},r=>{
    if(r&&r.status==='ok')applyTypePace(r.cps,r.rhythm);
    else if(r)toast(r.message||'The board did not take the typing speed','bad');
  });
}
// The progress row: shown while text types at a chosen pace, with Pause and Stop.
function showTyping(left,paused){
  TYPE_PAUSED=!!paused&&left>0;
  const p=$('typeProg');p.hidden=!(left>0);
  if(!(left>0))return;
  $('typeProgTx').textContent=(TYPE_PAUSED?'Paused - ':'Typing - ')+left+' character'+(left===1?'':'s')+' to go';
  $('btnTypePause').querySelector('span').textContent=TYPE_PAUSED?'Resume':'Pause';
  $('btnTypePause').querySelector('use').setAttribute('href',TYPE_PAUSED?'#i-play':'#i-pause');
  $('btnTypePause').setAttribute('aria-pressed',TYPE_PAUSED);
}
function doType(withEnter,srcId){
  const el=$(srcId||'typeText');
  const v=el.value;
  // An empty box with Enter pressed is not a mistake - it is someone who typed
  // with the on-screen keys and now wants to submit. Send a bare Return.
  if(!v){
    if(withEnter){send({cmd:'press',keys:'ENTER'});buzz(8);return;}
    return toast('Type something first','bad');
  }
  el.value='';
  buzz(8);
  // Keys first: "whole" types all of it or nothing. What no key makes goes to the Companion as one text (D-57).
  // The board takes 4096 bytes at once - some 1300 letters of Tamil or Japanese; the Companion takes four times that.
  if(new TextEncoder().encode(v).length>3900)return insertText(v,withEnter,el);
  if(/[^\x00-\x7f]/.test(v)||KB.layout!=='US')
    return send({cmd:'type',text:v,enter:withEnter,whole:true},r=>r&&r.error==='not_whole'?insertText(v,withEnter,el):typeSaid(r,v,el));
  typeByKeys(v,withEnter,el);
}
// The board folds smart quotes and dashes back to plain ones itself, and says how many characters it had to leave out.
function typeByKeys(v,withEnter,el){send({cmd:'type',text:v,enter:withEnter},r=>typeSaid(r,v,el));}
// Not typed: the words go back into the box, or they were lost with it.
function typeSaid(r,v,el){
  if(r&&r.status==='error'){if(el&&!el.value)el.value=v;return toast(r.message||'The board did not type it','bad');}
  if(r&&r.skipped>0)toast(r.skipped+(r.skipped>1?' characters were':' character was')+' skipped. '+
    (KB.layout!=='US'&&/[!-~]/.test(v)?'The computer\'s keyboard ('+KB.layout+') may have no key for '+(r.skipped>1?'them':'it')
    :'HID-Fi Companion on the computer types any language, emoji too'),'bad');
  // At a chosen pace the text takes a while: say so, with Pause and Stop.
  if(r&&r.status==='ok'&&r.cps>0&&r.queued>0)showTyping(r.queued,TYPE_PAUSED);
}
// ---- any language, through HID-Fi Companion on the computer (D-57) --------------------
let INS=null;                              // the text going in now: its socket, so Stop reaches it
const INS_WHY={
  front:'Another window came to the front on the computer, so it stopped.',
  admin:'That window runs as administrator, and Windows lets no other program type into it.',
  refused:'The computer did not take it.',busy:'Another text is still going in. Wait for it, or stop it.',
  too_long:'That is too long to put in at once.',stopped:'Stopped.'};
function insertText(v,withEnter,el){
  if(INS){el.value=el.value||v;return toast(INS_WHY.busy,'bad');}
  const keep=()=>{if(!el.value)el.value=v;};      // nothing arrived: the person still has the words
  const none=()=>{typeByKeys(v,withEnter,el);};       // no Companion that can: what keys make, as before, and the rest is said
  INS={ws:null};
  const over=()=>{INS=null;$('insProg').hidden=true;};
  send({cmd:'companion_list'},l=>{
    const pcs=((l&&l.paired)||[]).filter(p=>p.online);
    const next=()=>{
      const pc=pcs.shift();
      if(!pc){over();return none();}
      send({cmd:'screen_ticket',id:pc.id},t=>{
        if(!t||t.status!=='ok')return next();
        let ws,began=false,done=false;
        try{ws=new WebSocket('ws://'+t.ip+':'+t.port+'/');}catch(e){return next();}
        const skip=()=>{if(done)return;done=true;clearTimeout(late);try{ws.close();}catch(e){}next();};
        const late=setTimeout(skip,6000);
        ws.onopen=()=>ws.send(JSON.stringify({t:'hello',tn:t.tn,vn:t.vn,ticket:t.ticket}));
        ws.onmessage=ev=>{
          let m;try{m=JSON.parse(ev.data);}catch(e){return;}
          if(m.t==='error')return skip();          // the board is in another computer, or it is full
          if(m.t==='ready'){
            if(!m.inserts)return skip();           // a Companion from before this
            began=true;clearTimeout(late);if(INS)INS.ws=ws;
            return ws.send(JSON.stringify({t:'insert',text:v+(withEnter?'\n':'')}));
          }
          if(m.t==='inserting'){$('insProg').hidden=false;$('insProgTx').textContent='Typing - '+(m.of-m.typed)+' to go';return;}
          if(m.t!=='inserted')return;
          done=true;over();try{ws.close();}catch(e){}
          if(!m.error)return buzz(8);
          if(m.error==='permission'){keep();return insertAsk(pc.name);}
          if(!m.typed)keep();
          toast((INS_WHY[m.error]||'It did not go in.')+(m.typed?' '+m.typed+' of '+m.of+' typed':' Nothing was typed'),m.error==='stopped'?'info':'bad');
        };
        ws.onclose=ws.onerror=()=>{
          if(done)return;
          if(!began)return skip();
          done=true;over();toast('The connection was lost while typing. Look at the computer to see how much is there','bad');
        };
      });
    };
    next();
  });
}
function insertAsk(name){
  sheet('Allow it on the computer',
    '<p class="hint">These letters are on no key, so HID-Fi Companion has to put them in. macOS asks for your permission once, on '+esc(name)+':</p>'+
    '<div class="list" style="margin-top:12px">'+
    item('cpu','Open System Settings','Privacy & Security, then Accessibility')+
    item('check','Switch on HID-Fi Companion','Then come back here and send it again. Your text is still in the box.')+'</div>');
}
// The board starts the scan and returns straight away, then we ask again until
// results appear. It used to block the whole board for two to four seconds.
function scanWifi(){
  const l=$('wifiList');
  l.innerHTML='<p class="hint">Looking for networks nearby...</p>';
  let tries=0;
  // A scan is a snapshot. Networks come and go, and the one you are waiting for
  // may simply not have been up yet, so the result always carries a way to ask
  // again rather than making you hunt back up the page for the button.
  const again=n=>'<div class="scanfoot">'
    +'<span>'+(n===null?'':n+(n===1?' network':' networks')+' &middot; ')+'just now</span>'
    +'<button class="btn sm" id="btnRescan">Scan again</button></div>';
  const wire=()=>{const b=$('btnRescan');if(b)b.onclick=()=>{buzz(8);scanWifi();};};
  const paint=d=>{
    if(!d.networks||!d.networks.length){
      l.innerHTML='<p class="hint">No networks found. Only 2.4 GHz networks can be seen by this board, and a hidden network never appears in a scan - it still joins if you know its name.</p>'+again(0);
      return wire();
    }
    l.innerHTML=d.networks.map(n=>
      '<button class="item" data-ssid="'+esc(n.ssid)+'">'+ico('wifi')+
      '<div class="tx"><b>'+esc(n.ssid)+'</b><span>'+esc(n.quality||'')+' &middot; '+esc(n.encryption)+' &middot; ch '+n.channel+'</span></div>'+
      ico('right','ic-sm')+'</button>').join('')+again(d.networks.length);
    l.querySelectorAll('[data-ssid]').forEach(b=>b.onclick=()=>joinWifi(b.dataset.ssid));
    wire();
  };
  const poll=()=>fetch('/api/scan',{headers:pinHeader()}).then(r=>r.json()).then(d=>{
    // Refused over a home network without the PIN: say so, rather than "no networks".
    if(d.reply==='lan_locked'){
      l.innerHTML='<p class="hint">'+esc(d.message||'Set an access PIN before scanning over your home network.')+
        ' Or scan from the board\u2019s own access point, where no PIN is needed.</p>'+again(null);
      return wire();
    }
    if(d.busy){l.innerHTML='<p class="hint">'+esc(d.message||'The board is busy.')+'</p>'+again(null);return wire();}
    if(d.scanning){
      if(++tries>15){l.innerHTML='<p class="hint">The scan is taking longer than expected.</p>'+again(null);return wire();}
      return setTimeout(poll,600);
    }
    paint(d);
  }).catch(()=>{l.innerHTML='<p class="hint">Scan failed. Check you are still connected to the board.</p>'+again(null);wire();});
  poll();
}
function joinWifi(ssid){
  sheet('Join '+ssid,
    '<div class="fld"><label>Password</label>'+
      '<div class="pwrow"><input type="password" id="w_p" autocomplete="off" data-nofill>'+
      '<button type="button" class="btn sm" id="w_eye">Show</button></div></div>'+
    (($('tStatic').classList.contains('on'))
      ? '<p class="hint">Requesting the fixed address you entered. If the router will not give it, the board falls back to DHCP and says so.</p>'
      : '<p class="hint">The router will assign an address. Turn on <b>Use a fixed IP</b> first if you want a specific one.</p>')+
    '<p class="hint">'+(location.hostname==='192.168.4.1'
      ? 'You are on the board\'s own access point, so WPA2 covers this password the whole way to it.'
      : 'You are not on the board\'s access point. There is no HTTPS here, so this password will cross your network in the clear - join from the access point instead if that network is shared.')+'</p>'+
    '<button class="btn ok blk" id="w_go" style="margin-top:12px">Connect</button>',
    ()=>{
    guardAutofill($('w_p'));
    $('w_eye').onclick=()=>{
      const p=$('w_p');
      const show=p.type==='password';
      p.type=show?'text':'password';
      $('w_eye').textContent=show?'Hide':'Show';
    };
    $('w_go').onclick=()=>{
      const o={cmd:'wifi_configure',ssid:ssid,password:$('w_p').value};
      if($('tStatic').classList.contains('on')){
        o.ip=$('stIp').value.trim();o.gateway=$('stGw').value.trim();
        o.subnet=$('stMask').value.trim();o.dns=$('stDns').value.trim();
        if(!o.ip||!o.gateway)return toast('A fixed IP needs an address and a gateway','bad');
      }
      closeSheet();
      // The board answers immediately and joins in the background, so from here
      // we just poll and narrate. Nothing blocks and the AP never drops.
      send(o,r=>{if(r&&r.status==='error')toast(r.message||'Rejected','bad');});
      joinWatch(ssid);
    };});
}

// ---- live join feedback ----
// The board is never unreachable during a join because its own access point
// stays up throughout, so we can keep asking it what is happening.
let joinPoll=0;
// Saved networks: the board remembers up to five and joins the one it is used over
// (docs/DECISIONS.md D-02). Passwords never come back; only names, whether each has
// worked, and which one is preferred.
function loadSavedNets(){
  send({cmd:'wifi_networks'},r=>{
    const l=$('savedNets');if(!l||!r||r.status!=='ok')return;
    const n=r.networks||[];
    if(!n.length){l.innerHTML='<p class="hint">None yet. Scan below and pick your network.</p>';return;}
    l.innerHTML=n.map(x=>
      '<div class="item">'+ico('wifi')+'<div class="tx"><b>'+esc(x.ssid)+
      (x.preferred?' <span class="tag">preferred</span>':'')+
      (x.current?' <span class="tag">connected</span>':'')+(x.static?' <span class="tag">fixed IP</span>':'')+'</b>'+
      '<span>'+(x.refused?'the router refused the password - enter it again':
        x.password_changed?'the router no longer takes the saved password - changed? Scan, pick it, enter the new one':
        x.computer?'your paired computer uses this one':x.used?'you have used the board over this one':
        x.proven?'has worked before':'not joined yet')+'</span></div>'+
      (x.preferred?'':'<button class="btn sm" data-prefer="'+esc(x.ssid)+'" aria-label="Prefer '+esc(x.ssid)+'">Prefer</button>')+
      '<button class="iconbtn" data-forget="'+esc(x.ssid)+'" aria-label="Forget '+esc(x.ssid)+'">'+ico('trash','ic-sm')+'</button></div>').join('');
    l.querySelectorAll('[data-prefer]').forEach(b=>b.onclick=()=>{
      const ssid=b.dataset.prefer, on=n.find(x=>x.current);
      // Moving now takes the board away from this page until the phone is on that
      // network too, so it is asked; otherwise it moves when nobody is using it here.
      const now=!!on&&confirm('Move the board to "'+ssid+'" now?\n\nThis page loses it until your phone is on "'+ssid+
        '" too. Cancel, and it moves there by itself when nobody is using it on "'+on.ssid+'".');
      send({cmd:'wifi_prefer',ssid:ssid,now:now},r=>{
        if(!r||r.status!=='ok'){toast((r&&r.message)||'Could not change it','bad');return;}
        toast(r.on_it||!on?ssid+' is preferred':now?'Moving to '+ssid:ssid+' is preferred - the board moves there when nobody is using it here','ok');
        loadSavedNets();refresh();
      });
    });
    l.querySelectorAll('[data-forget]').forEach(b=>b.onclick=()=>{
      const ssid=b.dataset.forget, cur=n.find(x=>x.ssid===ssid&&x.current);
      if(!confirm('Forget "'+ssid+'"? The board will not join it again unless you add it.'+
        (cur?'\n\nIt is connected to it now: it leaves, and looks for another saved network.':'')))return;
      send({cmd:'wifi_forget',ssid:ssid},r=>{
        if(r&&r.status==='ok'){toast('Forgot '+ssid,'ok');loadSavedNets();refresh();}
        else toast((r&&r.message)||'Could not forget it','bad');
      });
    });
  });
}
function joinWatch(ssid){
  clearInterval(joinPoll);
  $('joinBox').style.display='';
  $('joinBar').style.display='';
  $('joinDot').className='dot warn';
  $('joinTitle').textContent='Joining '+ssid;
  $('joinMsg').textContent='Asking the router for a place on the network.';
  joinPoll=setInterval(()=>send({cmd:'wifi_status'},joinPaint),700);
}
function joinPaint(r){
  if(!r)return;
  const p=r.sta_phase, bar=$('joinBar').firstElementChild;
  if(p==='connecting'){
    $('joinDot').className='dot warn';
    $('joinTitle').textContent='Joining '+(r.sta_target||'');
    $('joinMsg').textContent=r.want_ip?('Requesting '+r.want_ip+'.'):'Waiting for an address from the router.';
    bar.style.width='60%';
    return;
  }
  clearInterval(joinPoll);joinPoll=0;
  bar.style.width='100%';
  if(p==='online'){
    $('joinDot').className='dot ok';
    $('joinTitle').textContent='Connected as '+r.sta_ip;
    const how={static:'Fixed address, exactly as asked.',
               dhcp_fallback:'The fixed address did not work, so this one came from the router.',
               dhcp:'Address assigned by the router.'}[r.sta_ip_mode]||'';
    // A laptop that joined the board's WiFi to set this up keeps it as a known network, and
    // can move onto it by itself later - a Mac did, mid-session (2026-11-24): no internet.
    $('joinMsg').textContent=(r.sta_error?r.sta_error+' ':'')+how+
      ' The board is still running its own access point as well, so both ways in work.'+
      ' Set this up from a laptop? In its WiFi settings, turn off Auto-Join (Windows: Connect automatically) for '+
      (AP_SSID||'the board\'s WiFi')+', so it never moves onto it by itself.';
    toast('Connected as '+r.sta_ip,'ok');
    refresh();loadSavedNets();
  }else if(p==='failed'){
    $('joinDot').className='dot bad';
    $('joinTitle').textContent='Could not join';
    $('joinMsg').textContent=(r.sta_error||'The router did not accept the connection.')+
      ' The access point is unaffected, so you have not lost the dashboard.';
    toast('Join failed','bad');
  }else{
    $('joinBox').style.display='none';$('joinBar').style.display='none';
  }
}
let presT=0,presTimer=0;
function presToggle(){presTimer?presStop():presStart();}
function presStart(){presTimer=setInterval(()=>{presT++;renderPres();},1000);$('btnPresPlay').innerHTML=ico('stop');}
function presStop(){clearInterval(presTimer);presTimer=0;$('btnPresPlay').innerHTML=ico('play');}
function renderPres(){
  $('presTime').textContent=String(Math.floor(presT/60)).padStart(2,'0')+':'+String(presT%60).padStart(2,'0');
}

// =====================================================================
//  screen - the computer's own picture, from the HID-Fi Companion app
// =====================================================================
// The board pairs the computer and hands out a one-use ticket; the picture
// then comes straight from the computer over WebRTC (watchScreen, below), so
// the board's radio keeps carrying only the mouse and keyboard. Watching runs
// only while someone can see it: this tab open or the floating window shown,
// and the page visible. Anything else stops the stream, which also stops the
// computer capturing and encoding.
const SCR={
  pcs:[],pend:[],pinSet:true,loaded:false,
  sel:null,h:null,state:'idle',why:'',fps:0,name:'',ip:'',
  tries:0,retryT:0,float:false,min:false,counts:'',
  z:{s:1,x:0,y:0},notes:{},
  // The computer's displays, and the one shown (its id); empty with one display.
  displays:[],disp:null,
  // First-time guide: the OS whose install steps are shown; the board's WiFi.
  guideOs:null,homeNet:null
};
// Watch only (#watch): the picture alone on a screen that just watches, while
// another device does the controlling. Declared here, before anything can call
// it; the page marked html.watch before its first paint.
const WATCH={on:location.hash==='#watch',idleT:0};
// All monitors at once (#wall): declared here, before anything at load reads it.
const WALL={on:location.hash==='#wall',want:0,list:[],tiles:[]};
const scrVideo=$('scrVideo'),scrStage=$('scrStage'),scrFrame=$('scrFrame');
// The picture's frame (title bar, picture, toolbar) is what moves between the
// tab, the floating window and the watch view; zoom and pan work on the stage.
function scrEmpty(on){scrStage.classList.toggle('empty',on);scrFrame.classList.toggle('empty',on);}
function scrShape(){
  const w=scrVideo.videoWidth,h=scrVideo.videoHeight;
  if(w&&h)scrFrame.style.setProperty('--scrar',(w/h).toFixed(4));
}
scrVideo.addEventListener('resize',scrShape);
scrVideo.addEventListener('loadedmetadata',scrShape);
const PADHOME={parent:padwrap.parentNode,next:padwrap.nextSibling};
function scrList(){
  send({cmd:'companion_list'},r=>{
    if(!r||r.status!=='ok')return;
    SCR.loaded=true;SCR.pinSet=!!r.pin_set;
    SCR.pcs=Array.isArray(r.paired)?r.paired:[];SCR.pend=Array.isArray(r.pending)?r.pending:[];
    const ids=SCR.pcs.map(p=>p.id);
    if(SCR.sel&&ids.indexOf(SCR.sel)<0){scrStop('idle');SCR.sel=null;}
    if(!SCR.sel){
      let keep='';try{keep=localStorage.getItem('scrpc')||'';}catch(e){}
      const on=SCR.pcs.filter(p=>p.online);
      SCR.sel=ids.indexOf(keep)>=0?keep:(on.length===1?on[0].id:(SCR.pcs.length===1?SCR.pcs[0].id:null));
    }
    scrRenderList();scrSync();
    if(WALL.on)wallFit();
  });
}
function scrPc(){return SCR.pcs.find(p=>p.id===SCR.sel)||null;}
// The list is rebuilt from the board's answer, which arrives every few seconds
// while a pairing is under way. A code half typed must survive that, and keep
// its focus, or the box empties under your thumb.
// ---- first time: what to do, step by step, on the board itself ----
// (a phone on the board's own WiFi has no internet for a guide on GitHub)
const SCR_INSTALL={
  mac:{name:'macOS',how:'Download it, open the .dmg, drag HID-Fi Companion to Applications and open it from there.',
    link:'https://github.com/san-gitlogin/HID-Fi/releases/latest',linkText:'Download for Mac',
    allow:'macOS asks to let it find devices on your network: choose Allow. To show the screen, it asks for '+
      'Screen Recording: switch HID-Fi Companion on in System Settings, then choose Quit & Reopen.',
    where:'Open it from Applications. It lives in the menu bar, at the top of the screen.'},
  win:{name:'Windows',how:'In PowerShell (Start, type PowerShell), paste this and press Enter:',
    cmd:'irm https://raw.githubusercontent.com/san-gitlogin/HID-Fi/main/companion/package/install-windows.ps1 | iex',
    allow:'Windows asks once for administrator approval, to let your phone connect: choose Yes. Your WiFi must be '+
      'set to Private (Settings, Network & internet).',
    where:'Open it from the Start menu. Its icon sits by the clock, maybe under the ^ arrow.'},
  linux:{name:'Linux',how:'In a terminal, paste this and press Enter:',
    cmd:'curl -fsSL https://raw.githubusercontent.com/san-gitlogin/HID-Fi/main/companion/package/install-linux.sh | sh',
    allow:'Log in with an X11 (Xorg) session; Wayland is not supported yet. GNOME shows its tray icon only with the '+
      'AppIndicator extension; without it the app still works.',
    where:'Open HID-Fi Companion from your applications menu.'}
};
function scrGuideHtml(){
  // The board knows which OS the computer runs: start on that one.
  const os=SCR.guideOs||(SCR_INSTALL[OS]?OS:'win'),g=SCR_INSTALL[os];
  return (SCR.homeNet===false?'<div class="item">'+ico('wifi')+'<div class="tx"><b style="white-space:normal">First, join the board to your home WiFi</b>'+
      '<span style="white-space:normal">The computer finds the board there.</span></div>'+
      '<button class="btn sm" id="scrToNet">Settings</button></div>':'')+
    '<ol class="scrsteps">'+
    '<li><b>Install HID-Fi Companion</b> on the computer this board is plugged into.'+
      '<div class="seg">'+Object.keys(SCR_INSTALL).map(k=>'<button class="'+(k===os?'on':'')+'" data-scros="'+k+'">'+
      SCR_INSTALL[k].name+'</button>').join('')+'</div>'+
      '<p>'+esc(g.how)+'</p>'+
      (g.cmd?'<div class="scrcmd"><code>'+esc(g.cmd)+'</code><button class="btn sm" data-scrcopy="'+os+'">Copy</button></div>'
        :'<a class="btn sm" href="'+g.link+'" target="_blank" rel="noopener">'+ico('newwin','ic-sm')+g.linkText+'</a>')+'</li>'+
    '<li><b>Open it.</b> It finds this board through the USB cable by itself, and shows up here, asking to pair.'+
      '<p class="hint" style="margin-top:6px">'+esc(g.allow)+'</p></li>'+
    '<li><b>Tap Pair here</b>, then type the six-digit code the computer shows. Only once.</li></ol>'+
    '<p class="hint">Nothing here after a minute? Check that the board\u2019s USB port (not COM) is in that computer, '+
    'that the computer is on the same WiFi as the board, and that HID-Fi Companion is running: its icon is in the '+
    'menu bar, or by the clock.</p>';
}
// Copy works on a plain-http page too (the board serves no https): the older
// way, when the clipboard API is not offered.
function copyText(s){
  const old=()=>{const a=document.createElement('textarea');a.value=s;a.setAttribute('readonly','');
    a.style.cssText='position:fixed;opacity:0;left:0;top:0';document.body.appendChild(a);a.select();
    let ok=false;try{ok=document.execCommand('copy');}catch(e){}a.remove();
    toast(ok?'Copied':'Select the line and copy it',ok?'ok':'warn');};
  try{navigator.clipboard.writeText(s).then(()=>toast('Copied','ok'),old);}catch(e){old();}
}
function scrRenderList(){
  const l=$('scrList');if(!l)return;
  const typed={},act=document.activeElement;
  l.querySelectorAll('[data-scrcode]').forEach(i=>{typed[i.dataset.scrcode]=i.value;});
  const focused=act&&act.dataset&&act.dataset.scrcode;
  let h='';
  if(!SCR.pinSet){
    h+='<div class="item">'+ico('shield')+'<div class="tx"><b>Set an access PIN first</b>'+
      '<span style="white-space:normal">A computer\u2019s screen is only shared with a board that has one.</span></div>'+
      '<button class="btn sm" id="scrToSetup">Settings</button></div>';
  }
  if(SCR.usbOff){
    h+='<div class="item" id="scrUsbOff">'+ico('info')+'<div class="tx"><b>This board\u2019s USB port is not in a computer</b>'+
      '<span style="white-space:normal">To control and watch a computer, plug the port marked USB (not COM) into it. '+
      'HID-Fi Companion on that computer then asks to pair here, or shows it ready if it already is.</span></div></div>';
  }
  SCR.pend.forEach(p=>{
    const n=SCR.notes[p.id]||'';
    h+='<div class="item scrpc" data-pend="'+p.id+'">'+ico('devices')+'<div class="tx"><b>'+esc(p.name)+'</b>';
    if(p.state==='pending'){
      h+='<span>wants to share its screen \u00b7 '+esc(p.ip)+'</span></div>'+
        '<button class="btn sm ok" data-scrpair="'+p.id+'">Pair</button>'+
        '<button class="btn sm" data-scrno="'+p.id+'">Not now</button></div>';
    }else if(p.state==='aborted'){
      h+='<span style="white-space:normal">Three wrong codes. Choose Pair again in HID-Fi Companion on that computer.</span></div>'+
        '<button class="btn sm" data-scrno="'+p.id+'">Dismiss</button></div>';
    }else{
      h+='<span style="white-space:normal">Type the six digits HID-Fi Companion shows on '+esc(p.name)+'.</span>'+
        '<div class="scrcode"><input data-scrcode="'+p.id+'" inputmode="numeric" pattern="[0-9]*" maxlength="6" '+
        'autocomplete="one-time-code" placeholder="000000" aria-label="Pairing code shown on '+esc(p.name)+'">'+
        '<button class="btn sm ok" data-scrok="'+p.id+'">Pair</button></div>'+
        (n?'<p class="scrnote'+(n.bad?' bad':'')+'">'+esc(n.t)+'</p>':'')+'</div>'+
        '<button class="btn sm" data-scrno="'+p.id+'">Cancel</button></div>';
    }
  });
  SCR.pcs.forEach(p=>{
    const watching=p.id===SCR.sel&&(SCR.state==='live'||SCR.state==='reconnecting');
    h+='<div class="item scrpc" data-pc="'+p.id+'">'+ico('monitor')+'<div class="tx"><b>'+esc(p.name)+'</b><span>'+
      (watching?'on screen':p.online?'ready':SCR.usbOff?'not reachable - the board is not plugged into it':'not running - start HID-Fi Companion on it')+
      (p.online&&p.ip?' \u00b7 '+esc(p.ip):'')+'</span></div>'+
      (p.id===SCR.sel&&(SCR.h||SCR.retryT)?'':'<button class="btn sm" data-scrwatch="'+p.id+'"'+(p.online?'':' disabled')+'>Show</button>')+
      '<button class="iconbtn" data-scrdel="'+p.id+'" aria-label="Remove '+esc(p.name)+'">'+ico('trash','ic-sm')+'</button></div>';
  });
  if(!h)h=scrGuideHtml();
  l.innerHTML=h;
  l.querySelectorAll('[data-scrcode]').forEach(i=>{
    if(typed[i.dataset.scrcode])i.value=typed[i.dataset.scrcode];
    if(focused===i.dataset.scrcode)i.focus();
  });
  $('scrHelp').textContent='';
}
function scrNote(id,t,bad){SCR.notes[id]={t:t,bad:!!bad};scrRenderList();}
function scrPair(id){
  send({cmd:'companion_pair',id:id},r=>{
    if(r&&r.status==='ok'){delete SCR.notes[id];buzz(8);}
    else toast((r&&r.message)||'Could not start pairing','bad');
    scrList();
  });
}
function scrConfirm(id){
  const i=document.querySelector('[data-scrcode="'+id+'"]');
  const code=(i&&i.value||'').replace(/\D/g,'');
  if(code.length!==6)return scrNote(id,'The code has six digits.',true);
  send({cmd:'companion_pair',id:id,code:code},r=>{
    // The computer just paired is the one wanted on screen, whatever was before.
    if(r&&r.status==='ok'){delete SCR.notes[id];toast('Paired with '+(r.name||'the computer'),'ok');buzz(14);
      if(SCR.sel!==id)scrStop('idle');SCR.sel=id;try{localStorage.setItem('scrpc',id);}catch(e){}}
    else if(r&&r.reply==='wrong_code'){if(i)i.value='';scrNote(id,'That is not the code on the computer. '+r.tries_left+' '+(r.tries_left===1?'try':'tries')+' left.',true);}
    else if(r&&r.reply==='not_ready')scrNote(id,'The computer has not shown its code yet. Give it a second.',true);
    else toast((r&&r.message)||'Pairing failed','bad');
    scrList();
  });
}
function scrForget(id,pending){
  const pc=SCR.pcs.find(p=>p.id===id);
  if(!pending&&!confirm('Remove "'+((pc&&pc.name)||'this computer')+'"?\n\nIts screen can no longer be shown here until it is paired again.'))return;
  if(id===SCR.sel){scrStop('idle');SCR.sel=null;try{localStorage.removeItem('scrpc');}catch(e){}}
  delete SCR.notes[id];
  send({cmd:'companion_unpair',id:id},()=>scrList());
}
function scrChoose(id){
  if(SCR.sel!==id)scrStop('idle');
  SCR.sel=id;SCR.tries=0;try{localStorage.setItem('scrpc',id);}catch(e){}
  if(curView!=='screen'&&!SCR.float&&!WATCH.on)go('screen');
  scrSync();scrRenderList();
}
// The wall runs its own sessions: the single picture stops, freeing its place.
function scrWant(){return (curView==='screen'||SCR.float||WATCH.on)&&!WALL.on&&!document.hidden&&!!SCR.sel;}
function scrSync(){
  if(scrWant()){if(!SCR.h&&!SCR.retryT&&SCR.state!=='ticket')scrStart();}
  else if(SCR.h||SCR.retryT||SCR.state==='ticket')scrStop('idle');
  scrPaint();
}
function scrStart(){
  const pc=scrPc();if(!pc)return;
  SCR.name=pc.name;SCR.ip=pc.ip||'';
  if(!pc.online){SCR.state='offline';scrPaint();return;}   // a companion_online event retries
  SCR.state='ticket';scrPaint();
  send({cmd:'screen_ticket',id:pc.id},r=>{
    if(SCR.state!=='ticket')return;            // stopped, or given up for lost (scrAgain)
    if(!r){SCR.state='idle';scrRetry();scrPaint();return;}   // lost with the link: ask again
    if(!scrWant()){SCR.state='idle';scrPaint();return;}
    if(!r||r.status!=='ok'){
      if(r&&r.reply==='pc_offline'){pc.online=false;SCR.state='offline';scrRenderList();}
      else{SCR.state='refused';SCR.why=(r&&r.reply)||'error';scrRetry();}
      scrPaint();return;
    }
    SCR.ip=r.ip;SCR.state='connecting';
    sndReset(SND.main);
    SCR.h=watchScreen(r,scrVideo,scrOn,{audio:true});
  });
}
function scrOn(s){
  if(s.indexOf('audio')===0)return sndOn(SND.main,s);
  if(s==='connecting')SCR.state='connecting';
  else if(s==='live'){SCR.state='live';SCR.tries=0;SCR.why='';scrEmpty(false);scrRenderList();}
  else if(s==='reconnect')SCR.state='reconnecting';
  else if(s.indexOf('stats:')===0){SCR.fps=parseInt(s.slice(6),10)||0;}
  else if(s.indexOf('displays:')===0){
    let m;try{m=JSON.parse(s.slice(9));}catch(e){return;}
    const list=m.displays||[], was=SCR.disp, wasName=scrDispName(was);
    SCR.displays=list;SCR.disp=m.display;
    // The display shown left the list (unplugged): the computer moved this
    // screen to the main one - say so, by name.
    if(was!==null&&was!==m.display&&!list.some(d=>d.id===was))
      toast(wasName+' is not connected: showing '+scrDispName(m.display)+' instead','warn');
    // Back to the display chosen last time for this computer, when it is there
    // (also when it is plugged back in after being pulled out).
    const want=scrDispSaved();
    if(want!==null&&want!==SCR.disp&&SCR.displays.some(d=>d.id===want)&&SCR.h)SCR.h.display(want);
  }
  else if(s.indexOf('display:')===0){
    let m;try{m=JSON.parse(s.slice(8));}catch(e){return;}
    const was=scrDispName(SCR.disp);
    SCR.disp=m.id;
    if(m.fallback)toast(was+' is not connected: showing '+scrDispName(m.id)+' instead','warn');
  }
  else{
    SCR.h=null;
    sndOn(SND.main,s);
    const why=s.slice(s.indexOf(':')+1);
    SCR.state=s.indexOf('refused')===0?'refused':'ended';SCR.why=why;
    if(why!=='stopped'){scrEmpty(true);scrRenderList();}
    // A wrong certificate is someone in the middle: retrying would only repeat
    // it. Busy means six screens already watch: wait for one to close, slowly.
    // Everything else is the network.
    if(why==='busy'||why==='permission'||why==='capture')SCR.tries=Math.max(SCR.tries,3);
    if(why!=='stopped'&&why!=='fingerprint')scrRetry();
  }
  scrPaint();
}
// Back with the board (reconnected, signed in again): try at once, not after
// whatever back-off the failures while it was away had built up.
// `fresh`: a new link, so a ticket asked on the old one will never be answered.
function scrAgain(fresh){
  if(SCR.retryT){clearTimeout(SCR.retryT);SCR.retryT=0;}
  SCR.tries=0;
  if(fresh&&SCR.state==='ticket'&&!SCR.h)SCR.state='idle';
}
function scrRetry(){
  if(SCR.retryT||!scrWant())return;
  const d=Math.min(15000,1000*Math.pow(2,SCR.tries++));
  SCR.retryT=setTimeout(()=>{SCR.retryT=0;if(scrWant()&&!SCR.h)scrStart();},d);
}
// ---- displays: a computer with several shows any of them ----
function scrDispName(id){
  const d=SCR.displays.find(x=>x.id===id);
  return d?d.name:'the main display';
}
function scrDispSaved(){
  // A window popped out of the wall (?d=<id>#watch) shows that monitor.
  const q=new URLSearchParams(location.search).get('d');
  if(WATCH.on&&q!==null&&q!=='')return +q;
  try{const v=localStorage.getItem('scrdisp:'+SCR.sel);return v===null?null:+v;}catch(e){return null;}
}
function scrDispShow(id){
  if(!SCR.h)return;
  SCR.h.display(id);
  try{localStorage.setItem('scrdisp:'+SCR.sel,String(id));}catch(e){}
}
function scrDispPick(){
  if(SCR.displays.length<2)return;
  sheet('Choose the display','<div class="list">'+SCR.displays.map(d=>
    '<div class="item">'+ico('monitor')+'<div class="tx"><b>'+esc(d.name)+
    (d.id===SCR.disp?' <span class="tag">showing</span>':'')+'</b><span>'+
    (d.width&&d.height?d.width+' \u00d7 '+d.height:'')+(d.main?' \u00b7 main display':'')+'</span></div>'+
    '<button class="btn sm" data-disppick="'+d.id+'"'+(d.id===SCR.disp?' disabled':'')+'>Show</button></div>').join('')+'</div>',
    ()=>document.querySelectorAll('[data-disppick]').forEach(b=>b.onclick=()=>{closeSheet();scrDispShow(+b.dataset.disppick);}));
}
function scrStop(state){
  if(SCR.retryT){clearTimeout(SCR.retryT);SCR.retryT=0;}
  const h=SCR.h;SCR.h=null;
  if(h)h.stop();
  try{scrVideo.srcObject=null;}catch(e){}
  if(typeof SND!=='undefined'&&SND.main)sndReset(SND.main);
  scrEmpty(true);
  SCR.state=state||'idle';SCR.fps=0;SCR.tries=0;SCR.displays=[];SCR.disp=null;
  scrPaint();
}
function scrMsgHtml(){
  const n=esc(SCR.name||'the computer');
  if(!SCR.loaded)return '<span>Asking the board...</span>';
  if(!SCR.pinSet)return ico('shield')+'<b>Set an access PIN to share screens</b><span>Settings, Access PIN.</span>';
  if(!SCR.pcs.length)return ico('screen')+'<b>See a computer\u2019s screen here</b>'+
    '<span>'+(WATCH.on?'Set it up first on the dashboard\u2019s Screen tab: three steps, once.'
      :'Three steps, once: install a small app on the computer, open it, pair. Below.')+'</span>';
  if(!SCR.sel)return ico('screen')+(WATCH.on?'<b>Choose a computer</b><button class="btn sm" id="watchPick2">Choose</button>':'<b>Choose a computer below</b>');
  switch(SCR.state){
    case 'live':return '';
    // The board knows the computer's OS: say where the app is on that one.
    case 'offline':return ico('monitor')+'<b>'+n+' is not reachable</b><span>Start HID-Fi Companion on it. '+
      (SCR_INSTALL[OS]?esc(SCR_INSTALL[OS].where)+' ':'')+'The picture appears by itself once it is running.</span>';
    case 'ticket':case 'connecting':case 'idle':
      // Retrying after a failure: keep saying why, not just "connecting".
      if(!(SCR.tries&&SCR.why))return '<span>Connecting to '+n+'...</span>';
    case 'reconnecting':return '';
  }
  const w=SCR.why;
  if(w==='busy')return ico('eye')+'<b>'+n+' is already on six screens</b><span>This one joins by itself when one of them closes.</span>';
  // The computer refused to record its own screen (macOS asks per app, and
  // per version of an app built by hand: a switch can look on and not be).
  if(w==='permission')return ico('shield')+'<b>'+n+' is not allowed to record its screen yet</b><span>On it: System Settings, '+
    'Privacy &amp; Security, Screen &amp; System Audio Recording: switch on HID-Fi Companion. If it already looks on, switch '+
    'it off and on again. Then choose Quit &amp; Reopen. The picture appears here by itself.</span>';
  if(w==='capture')return ico('monitor')+'<b>'+n+' could not capture its screen</b><span>HID-Fi Companion on it could not '+
    'start. Trying again...</span>';
  if(w==='fingerprint')return ico('shield')+'<b>Stopped for your safety</b><span>'+n+' answered with a certificate this board did not vouch for. Someone on the network may be in the middle. Remove it below and pair it again.</span>';
  if(w==='closed')return ico('cpu')+'<b>HID-Fi is not plugged into '+n+'</b><span>Plug the board\u2019s USB port into it.</span>';
  if(w==='unreachable'||w==='network')return onBoardAp()
    ?ico('wifi')+'<b>This phone cannot reach '+n+'</b><span>It is on the board\u2019s own WiFi. Join the same WiFi as the computer, or turn on Internet sharing in Settings.</span>'
    :ico('wifi')+'<b>Cannot reach '+n+(SCR.ip?' at '+esc(SCR.ip):'')+'</b><span>A firewall on the computer may be blocking HID-Fi Companion. Trying again...</span>';
  return '<span>Reconnecting to '+n+'...</span>';
}
function scrPaint(){
  const m=$('scrMsg');if(!m)return;
  if(WATCH.on)watchPaint();
  const html=scrMsgHtml();
  if(m.innerHTML!==html)m.innerHTML=html;
  const live=SCR.state==='live'||SCR.state==='reconnecting';
  scrStage.classList.toggle('live',SCR.state==='live');
  scrFrame.classList.toggle('live',SCR.state==='live');
  const z=SCR.z.s>1.01?' \u00b7 '+Math.round(SCR.z.s*100)+'%':'';
  // With several displays, which one: the name says it, in every view.
  const dn=SCR.displays.length>1?scrDispName(SCR.disp):'';
  // The title bar always says whose screen this is (or that none is shown), so
  // the frame never changes height when a picture arrives.
  const badge=live?'<span class="dot '+(SCR.state==='live'?'ok':'warn')+'"></span><b>'+esc(SCR.name)+'</b>'+
    (dn?' \u00b7 '+esc(dn):'')+
    (SCR.state==='reconnecting'?' reconnecting':(SCR.fps?' \u00b7 '+SCR.fps+' fps':''))+z
    :'<span class="dot"></span><b>'+esc(SCR.name||'Screen')+'</b>';
  $('scrDisp').hidden=!(live&&SCR.displays.length>1);
  $('scrWall').hidden=!(live&&SCR.displays.length>1);
  const b=$('scrBadge');if(b.innerHTML!==badge)b.innerHTML=badge;
  $('scrFName').textContent=SCR.name||'Screen';
  const fs=!live?'':SCR.state==='reconnecting'?'reconnecting':
    [dn,SCR.fps?SCR.fps+' fps':'',z.slice(3)].filter(Boolean).join(' \u00b7 ');
  const st=$('scrFStat');if(st.textContent!==fs)st.textContent=fs;
  $('scrFDot').className='dot '+(SCR.state==='live'?'ok':live?'warn':'');
}
// ---- zoom and pan: pinch, wheel, double tap, the buttons ----
function scrClamp(){
  const W=scrStage.clientWidth,H=scrStage.clientHeight,z=SCR.z;
  z.s=Math.min(6,Math.max(1,z.s));
  z.x=Math.min(0,Math.max(W*(1-z.s),z.x));
  z.y=Math.min(0,Math.max(H*(1-z.s),z.y));
}
function scrApplyZoom(){
  scrClamp();
  const z=SCR.z;
  scrVideo.style.transform=z.s===1?'':'translate('+z.x.toFixed(1)+'px,'+z.y.toFixed(1)+'px) scale('+z.s.toFixed(3)+')';
  scrPaint();
}
function scrZoomAt(f,px,py){
  const z=SCR.z,s2=Math.min(6,Math.max(1,z.s*f)),k=s2/z.s;
  z.x=px-(px-z.x)*k;z.y=py-(py-z.y)*k;z.s=s2;
  scrApplyZoom();
}
function scrFit(){SCR.z={s:1,x:0,y:0};scrApplyZoom();}
(function(){
  const pts=new Map();let pinch=null,pan=null,tap=null,lastTap=0;
  const local=e=>{const r=scrStage.getBoundingClientRect(),Z=pgZoom();return {x:(e.clientX-r.left)/Z,y:(e.clientY-r.top)/Z};};
  scrStage.addEventListener('pointerdown',e=>{
    // Buttons and links inside the picture (its tools, a message's link) keep
    // their own taps; capturing the pointer here would swallow them.
    if(e.target.closest('button,a'))return;
    try{scrStage.setPointerCapture(e.pointerId);}catch(x){}
    const p=local(e);pts.set(e.pointerId,p);
    if(pts.size===2){
      const [a,b]=[...pts.values()];
      pinch={d:Math.hypot(a.x-b.x,a.y-b.y)||1,mx:(a.x+b.x)/2,my:(a.y+b.y)/2};pan=null;tap=null;
    }else if(pts.size===1){pan={x:p.x,y:p.y};tap={x:p.x,y:p.y,t:Date.now()};}
  });
  scrStage.addEventListener('pointermove',e=>{
    if(!pts.has(e.pointerId))return;
    const p=local(e);pts.set(e.pointerId,p);
    if(pinch&&pts.size>=2){
      const [a,b]=[...pts.values()];
      const d=Math.hypot(a.x-b.x,a.y-b.y)||1,mx=(a.x+b.x)/2,my=(a.y+b.y)/2;
      SCR.z.x+=mx-pinch.mx;SCR.z.y+=my-pinch.my;   // two fingers also pan
      scrZoomAt(d/pinch.d,mx,my);
      pinch={d:d,mx:mx,my:my};
    }else if(pan&&SCR.z.s>1){
      SCR.z.x+=p.x-pan.x;SCR.z.y+=p.y-pan.y;pan={x:p.x,y:p.y};scrApplyZoom();
    }
    if(tap&&Math.hypot(p.x-tap.x,p.y-tap.y)>10)tap=null;
  });
  const up=e=>{
    if(!pts.has(e.pointerId))return;
    pts.delete(e.pointerId);
    if(pts.size<2)pinch=null;
    if(pts.size===0){
      pan=null;
      if(tap&&Date.now()-tap.t<300){
        if(Date.now()-lastTap<320){lastTap=0;SCR.z.s>1.01?scrFit():scrZoomAt(2.5,tap.x,tap.y);}
        else lastTap=Date.now();
      }
      tap=null;
    }
  };
  scrStage.addEventListener('pointerup',up);
  scrStage.addEventListener('pointercancel',up);
  // A double tap here zooms the picture (above), never the page under it - the
  // same stale-map case as the pad. Its buttons and links keep their own taps.
  scrStage.addEventListener('touchend',e=>{
    if(e.cancelable&&!e.target.closest('button,a'))e.preventDefault();
  },{passive:false});
  scrStage.addEventListener('dblclick',e=>e.preventDefault());
  // Ctrl+wheel zooms - which is also what a laptop trackpad's pinch sends. A
  // plain wheel pans a zoomed picture and otherwise scrolls the page, so the
  // Computers card below stays reachable with a mouse.
  scrStage.addEventListener('wheel',e=>{
    if(e.ctrlKey){
      e.preventDefault();const p=local(e);
      scrZoomAt(Math.exp(-Math.max(-60,Math.min(60,e.deltaY))*0.01),p.x,p.y);
    }else if(SCR.z.s>1.01){
      e.preventDefault();SCR.z.x-=e.deltaX;SCR.z.y-=e.deltaY;scrApplyZoom();
    }
  },{passive:false});
  if(window.ResizeObserver)new ResizeObserver(()=>{scrApplyZoom();if(SCR.float)flPlace();}).observe(scrStage);
})();
$('scrIn').onclick=()=>scrZoomAt(1.5,scrStage.clientWidth/2,scrStage.clientHeight/2);
// ---- sound (docs/AUDIO.md) ----
// The computer's sound plays through the picture's own <video> (one stream: the
// browser keeps them in step). One widget per viewer that carries sound: the
// main picture (tab, floating window, watch view, browser full screen - the
// toolbar travels with the frame) and the wall's first tile (the wall shows one
// computer: its sound once, never once per tile).
// Remembered per computer: muted or not, and the volume.
const SND={me:Math.random().toString(36).slice(2),bc:null,fixed:null,all:[]};
function sndHtml(){
  return '<div class="snd" hidden><button class="iconbtn sndbtn" data-snd="btn" aria-label="Sound" aria-pressed="false">'+ico('volx','ic-sm')+'</button>'+
    '<input class="sndvol" data-snd="vol" type="range" min="0" max="100" step="1" value="100" aria-label="Volume">'+
    '<span class="sndmic" data-snd="mic" title="This computer\'s microphone is shared" hidden>'+ico('mic','ic-sm')+'</span>'+
    '<button class="sndtap" data-snd="tap" hidden>Tap for sound</button></div>';
}
function sndPrefs(id){try{return JSON.parse(localStorage.getItem('snd:'+id)||'{}')||{};}catch(e){return {};}}
function sndSave(id,p){try{localStorage.setItem('snd:'+id,JSON.stringify(p));}catch(e){}}
// iPhone and iPad Safari: a page may mute, but the volume is the phone's buttons.
function sndVolFixed(){
  if(SND.fixed===null){try{const a=document.createElement('audio');a.volume=0.5;SND.fixed=Math.abs(a.volume-0.5)>0.01;}catch(e){SND.fixed=true;}}
  return SND.fixed;
}
// iPhone and iPad: the sound plays through an <audio> of its own, and the picture's
// <video> stays muted and is never played again. Unmuting the picture's element on
// iOS froze the picture (owner, 2026-11-26, board 09F7C8); WebRTC keeps sound and
// picture in step itself, whichever element plays them.
function sndSeparate(){
  return /iPhone|iPad|iPod/.test(navigator.userAgent)||(navigator.platform==='MacIntel'&&navigator.maxTouchPoints>1);
}
// A live picture never stays paused: a browser may pause it (iOS on a refused sound,
// on leaving its own player, on a call); this plays it on, muted if it must.
function keepPlaying(v){
  v.addEventListener('pause',()=>setTimeout(()=>{
    if(!v.srcObject||!v.paused||document.hidden)return;
    const p=v.play();if(p&&p.catch)p.catch(()=>{v.muted=true;try{v.play().catch(()=>{});}catch(e){}});
  },0));
}
function sndMake(el,video,pcId){
  // seq: each attempt to play, and each claim from another window, moves it on -
  // a play that finishes after it has been overtaken changes nothing (seen: the
  // play finished after another window's claim and undid "playing elsewhere").
  // out: the element the sound plays through - the picture's own, or on iOS an <audio>.
  let out=video;
  if(sndSeparate()){out=document.createElement('audio');out.muted=true;out.setAttribute('playsinline','');out.hidden=true;el.appendChild(out);}
  keepPlaying(video);
  const w={el,video,out,pcId,comp:null,track:false,blocked:false,elsewhere:false,warned:false,seq:0};
  const q=k=>el.querySelector('[data-snd='+k+']');
  q('btn').onclick=()=>sndToggle(w);
  q('tap').onclick=()=>sndUnmute(w,true);
  q('vol').oninput=()=>{
    const v=(+q('vol').value)/100;
    try{out.volume=v;}catch(e){}
    const id=pcId(),p=sndPrefs(id);p.vol=v;sndSave(id,p);
    if(v>0&&out.muted&&w.track)return sndUnmute(w,true);
    sndPaint(w);
  };
  out.addEventListener('volumechange',()=>sndPaint(w));
  SND.all.push(w);
  return w;
}
// From the viewer: what the computer shares, its sound arriving, the end.
function sndOn(w,s){
  if(!w)return;
  if(s==='audiotrack'){w.track=true;sndStart(w);}
  else if(s.indexOf('audio:')===0){try{w.comp=JSON.parse(s.slice(6));}catch(e){}if(w.track)sndHere(w);}
  else if(s.indexOf('ended')===0||s.indexOf('refused')===0){w.track=false;w.blocked=false;w.elsewhere=false;}
  sndPaint(w);
}
function sndReset(w){if(!w)return;w.track=false;w.blocked=false;w.elsewhere=false;w.comp=null;sndPaint(w);}
function sndStart(w){
  // iOS: hand the sound to its own element; the picture's stays muted.
  if(w.out!==w.video){
    const st=w.video.srcObject,a=st&&st.getAudioTracks?st.getAudioTracks():[];
    if(a.length&&(!w.out.srcObject||w.out.srcObject.getAudioTracks()[0]!==a[0]))w.out.srcObject=new MediaStream(a);
    w.video.muted=true;
  }
  const p=sndPrefs(w.pcId()),v=w.out;
  try{v.volume=typeof p.vol==='number'?Math.min(1,Math.max(0,p.vol)):1;}catch(e){}
  if(sndHere(w))return;
  if(p.mute===true){v.muted=true;return;}
  // Browsers refuse to start sound before the person has touched the page:
  // say "Tap for sound" rather than fail quietly.
  const ua=navigator.userActivation;
  if(ua&&!ua.hasBeenActive){w.blocked=true;return;}
  sndUnmute(w,false);
}
// D-38: this dashboard is on the computer it shows. Its sound played here is captured again - an echo with no
// end - so it starts muted, says why once, and a tap on the speaker still turns it on (the person's choice).
function sndHere(w){
  if(!(w.comp&&w.comp.here)||w.hereOk)return false;
  if(w.out)w.out.muted=true;
  if(!w.hereTold){w.hereTold=true;toast('Sound starts muted: this dashboard is on the computer itself, so its sound would echo. Tap the speaker to hear it anyway.','ok');}
  return true;
}
function sndUnmute(w,byTap){
  if(byTap)w.hereOk=true;
  if(w.out!==w.video&&!w.out.srcObject)sndStart(w);
  const v=w.out,seq=++w.seq;
  v.muted=false;
  const done=()=>{
    if(w.seq!==seq)return;
    w.blocked=false;w.elsewhere=false;
    if(byTap){const id=w.pcId(),p=sndPrefs(id);p.mute=false;sndSave(id,p);}
    sndClaim(w);sndEcho(w);sndPaint(w);
  };
  let pr=null;try{pr=v.play();}catch(e){}
  if(pr&&pr.then)pr.then(done,()=>{if(w.seq!==seq)return;v.muted=true;w.blocked=true;try{v.play().catch(()=>{});}catch(e){}sndPaint(w);});
  else done();
}
function sndToggle(w){
  if(!w.track||sndWhy(w)){toast(sndWhy(w)||'No sound from this computer','warn');return;}
  if(w.blocked||w.elsewhere||w.out.muted)return sndUnmute(w,true);
  w.out.muted=true;
  const id=w.pcId(),p=sndPrefs(id);p.mute=true;sndSave(id,p);
  sndPaint(w);
}
function sndWhy(w){
  const c=w.comp;if(!c)return '';
  if(c.system==='unavailable')return 'No sound: '+((c.why&&c.why.system)||'this computer cannot share it');
  if(c.system==='off'&&c.mic!=='on')return 'Sound is switched off in HID-Fi Companion on this computer';
  return '';
}
// The microphone carries the room: a phone playing it near the computer echoes.
function sndEcho(w){
  if(w.warned||!w.comp||w.comp.mic!=='on'||w.out.muted)return;
  w.warned=true;
  toast('This computer\'s microphone is shared: keep this device away from it, or the sound echoes','warn');
}
// One computer, one place playing it: a window that starts the sound tells the
// others, and they step aside (two copies a moment apart sound like an echo).
function sndClaim(w){
  try{SND.bc&&SND.bc.postMessage({pc:w.pcId(),from:SND.me});}catch(e){}
  SND.all.forEach(x=>{if(x!==w&&x.pcId()===w.pcId()&&x.track&&!x.out.muted){x.seq++;x.out.muted=true;x.elsewhere=true;sndPaint(x);}});
}
function sndYield(m){
  if(!m||m.from===SND.me)return;
  SND.all.forEach(x=>{if(x.pcId()===m.pc&&x.track&&!x.out.muted){x.seq++;x.out.muted=true;x.elsewhere=true;sndPaint(x);}});
}
function sndPaint(w){
  if(!w)return;
  const el=w.el,v=w.out,c=w.comp,q=k=>el.querySelector('[data-snd='+k+']');
  // An app from before sound says nothing about it: no control at all.
  el.hidden=!c;
  if(!c)return;
  // Nothing to hear: no track yet, or the computer shares neither its sound nor its microphone now.
  const off=!w.track||!!sndWhy(w),muted=off||v.muted;
  q('btn').querySelector('use').setAttribute('href',muted?'#i-volx':'#i-vol');
  q('btn').setAttribute('aria-label',off?(sndWhy(w)||'No sound from this computer'):muted?'Unmute':'Mute');
  q('btn').setAttribute('aria-pressed',String(!muted));
  const hereMuted=!off&&muted&&w.comp.here&&!w.hereOk;
  if(hereMuted)q('btn').setAttribute('aria-label','Muted: this dashboard is on the computer itself, so its sound would echo. Unmute anyway');
  q('btn').title=off?(sndWhy(w)||'No sound from this computer'):hereMuted?'Muted here to avoid an echo - click to hear it anyway':'';
  q('btn').classList.toggle('dim',off);
  q('vol').hidden=off||sndVolFixed();
  q('vol').value=String(Math.round(v.volume*100));
  q('tap').hidden=!(w.track&&(w.blocked||w.elsewhere));
  // Short enough for a phone's toolbar; the whole reason in its label.
  q('tap').textContent=w.elsewhere?'Play here':'Tap for sound';
  q('tap').title=w.elsewhere?'This computer\'s sound is playing in another window':'';
  q('tap').setAttribute('aria-label',w.elsewhere?'Playing in another window: play the sound here':'Tap for sound');
  q('mic').hidden=!(c.mic==='on');
}
SND.main=sndMake($('scrSnd'),scrVideo,()=>SCR.sel||'');
// Listening from the start: a claim sent while this page's own sound was still
// starting must not be missed (two windows opened together - seen in testing).
try{SND.bc=new BroadcastChannel('hidfi-sound');SND.bc.onmessage=e=>sndYield(e.data);}catch(e){SND.bc=null;}

$('scrOut').onclick=()=>scrZoomAt(1/1.5,scrStage.clientWidth/2,scrStage.clientHeight/2);
$('scrFit').onclick=scrFit;
// ---- the floating window ----
// The picture itself moves into it, so nothing restarts: the same video element,
// the same zoom. It is kept inside the visible area on every resize and turn,
// clear of the phone's tab bar, and remembers where it was put on this device.
// Very large displays zoom the whole page (:root zoom), while innerWidth and
// pointer positions stay in screen pixels. Everything placed by hand converts.
function pgZoom(){return parseFloat(getComputedStyle(document.documentElement).zoom)||1;}
function flSaved(){try{return JSON.parse(localStorage.getItem('scrfloat')||'null');}catch(e){return null;}}
function flSave(){
  const el=$('scrFloat');
  try{localStorage.setItem('scrfloat',JSON.stringify({x:el.offsetLeft,y:el.offsetTop,w:el.offsetWidth}));}catch(e){}
}
function flPlace(x,y,w){
  const el=$('scrFloat'),s=flSaved()||{};
  if(SCR.min)return flTuck();       // minimised: stays tucked, whatever resized
  const Z=pgZoom(),W=innerWidth/Z,H=innerHeight/Z;
  const tab=W<=767?60:0;
  // As wide as asked, but never taller than the room there is (a phone on its side).
  const maxW=Math.max(160,Math.min(W-16,(H-tab-16-36-34)*1.6));   // its title bar and toolbar
  w=Math.round(Math.min(Math.max(w||s.w||Math.min(360,W-24),160),maxW));
  if(!SCR.min)el.style.width=w+'px';
  const h=el.offsetHeight||Math.round(w*10/16)+36+34;
  const fx=x!==undefined?x:(s.x!==undefined?s.x:W-w-12),fy=y!==undefined?y:(s.y!==undefined?s.y:H-tab-h-12);
  el.style.left=Math.round(Math.min(Math.max(8,fx),Math.max(8,W-el.offsetWidth-8)))+'px';
  el.style.top=Math.round(Math.min(Math.max(8,fy),Math.max(8,H-tab-h-8)))+'px';
  flRoom();
}
// Scroll room on the side the window sits, the height of the window.
function flRoom(){
  const el=$('scrFloat'),r=document.documentElement.style;
  const h=SCR.float?el.offsetHeight+16:0;
  // Where it was just put, not offsetTop: with Reduce Motion every change is a (0.01 ms) transition, offsetTop still
  // reads the old place, and the room went to the wrong end - the last control stayed under the window.
  const top=parseFloat(el.style.top),low=(isNaN(top)?el.offsetTop:top)+el.offsetHeight/2>innerHeight/pgZoom()/2;
  r.setProperty('--flpad',(low?h:0)+'px');r.setProperty('--flpadtop',(low?0:h)+'px');
}
function scrFloat(on){
  on=!!on;if(on===SCR.float)return;
  SCR.float=on;
  const el=$('scrFloat');
  if(on){$('scrFBody').appendChild(scrFrame);el.classList.add('on');flPlace();}
  else{$('scrStageSlot').insertBefore(scrFrame,$('scrHole'));el.classList.remove('on','min');SCR.min=false;}
  $('scrHole').style.display=on?'flex':'none';
  $('scrFMin').innerHTML=ico('min','ic-sm');
  flRoom();
  scrApplyZoom();scrSync();
}
function scrMinimise(){
  SCR.min=!SCR.min;
  const el=$('scrFloat');el.classList.toggle('min',SCR.min);
  $('scrFMin').innerHTML=ico(SCR.min?'max':'min','ic-sm');
  $('scrFMin').setAttribute('aria-label',SCR.min?'Show the screen':'Minimise the screen');
  if(!SCR.min){el.classList.remove('tiny');flPlace();}
  else{SCR.side=el.offsetLeft+el.offsetWidth/2>innerWidth/pgZoom()/2;flTuck();}
}
// The pill tucks in along the bottom edge, on the side the window was, so it
// never sits in the middle of the page (the saved spot is for restoring). On a
// screen under 400px tall the bottom is all controls, so it shrinks to the
// restore button and sits over the top bar's logo tile, which is not a control.
function flTuck(){
  const el=$('scrFloat'),Z=pgZoom(),W=innerWidth/Z,H=innerHeight/Z,tab=W<=767?60:0;
  const tiny=H<400;
  el.classList.toggle('tiny',tiny);
  if(tiny){el.style.top='6px';el.style.left='6px';}
  else{
    el.style.top=Math.max(8,H-tab-el.offsetHeight-8)+'px';
    el.style.left=(SCR.side?Math.max(8,W-el.offsetWidth-8):8)+'px';
  }
  flRoom();
}
(function(){
  const head=$('scrFHead'),grip=$('scrFSize'),el=$('scrFloat');
  let d=null,r=null;
  head.addEventListener('pointerdown',e=>{
    if(e.target.closest('button'))return;
    try{head.setPointerCapture(e.pointerId);}catch(x){}
    const Z=pgZoom();d={dx:e.clientX/Z-el.offsetLeft,dy:e.clientY/Z-el.offsetTop};head.classList.add('drag');
  });
  head.addEventListener('pointermove',e=>{if(d){const Z=pgZoom();flPlace(e.clientX/Z-d.dx,e.clientY/Z-d.dy,el.offsetWidth);}});
  const end=()=>{if(d){d=null;head.classList.remove('drag');flSave();}};
  head.addEventListener('pointerup',end);head.addEventListener('pointercancel',end);
  grip.addEventListener('pointerdown',e=>{
    try{grip.setPointerCapture(e.pointerId);}catch(x){}
    r={x:e.clientX/pgZoom(),w:el.offsetWidth};e.stopPropagation();
  });
  grip.addEventListener('pointermove',e=>{if(r)flPlace(el.offsetLeft,el.offsetTop,r.w+e.clientX/pgZoom()-r.x);});
  const rend=()=>{if(r){r=null;flSave();}};
  grip.addEventListener('pointerup',rend);grip.addEventListener('pointercancel',rend);
  addEventListener('resize',()=>{if(SCR.float)flPlace();});
})();
$('scrPop').onclick=()=>{scrFloat(true);buzz(8);};
$('scrDisp').onclick=()=>{scrDispPick();if(WATCH.on)watchWake();};
$('scrWall').onclick=()=>{location.hash='wall';};
$('scrHoleDock').onclick=()=>scrFloat(false);
$('scrFDock').onclick=()=>{scrFloat(false);go('screen');};
$('scrFClose').onclick=()=>{scrFloat(false);scrSync();};
$('scrFMin').onclick=scrMinimise;
$('scrList').addEventListener('click',e=>{
  const b=e.target.closest('button');if(!b)return;
  if(b.id==='scrToSetup'||b.id==='scrToNet')return go('setup');
  if(b.dataset.scros){SCR.guideOs=b.dataset.scros;return scrRenderList();}
  if(b.dataset.scrcopy)return copyText(SCR_INSTALL[b.dataset.scrcopy].cmd);
  if(b.dataset.scrpair)return scrPair(b.dataset.scrpair);
  if(b.dataset.scrok)return scrConfirm(b.dataset.scrok);
  if(b.dataset.scrno)return scrForget(b.dataset.scrno,true);
  if(b.dataset.scrwatch)return scrChoose(b.dataset.scrwatch);
  if(b.dataset.scrdel)return scrForget(b.dataset.scrdel,false);
});
$('scrList').addEventListener('keydown',e=>{
  const i=e.target.dataset&&e.target.dataset.scrcode;
  if(i&&e.key==='Enter'){e.preventDefault();scrConfirm(i);}
});
// The trackpad lives in this tab while it is open, and goes home afterwards.
function scrView(id){
  const slot=$('scrPadSlot');
  if(!FS.on){
    if(id==='screen'&&padwrap.parentNode!==slot){slot.appendChild(padwrap);if(DECK.on&&$('kbd2'))buildKbdIn('kbd2');}
    else if(id!=='screen'&&padwrap.parentNode===slot){
      PADHOME.parent.insertBefore(padwrap,PADHOME.next);if(DECK.on&&$('kbd2'))buildKbdIn('kbd2');
    }
  }
  if(id==='screen')scrList();
  scrSync();
}
addEventListener('pagehide',()=>scrStop('idle'));

// ---- all monitors at once (#wall) ----
// Each tile is its own viewer (the computer serves four at once): the first
// learns the monitors, the rest take the next ones. Pop a tile out into its
// own window to drag it to another screen; full screen a tile, or the wall.
function wallEnter(){
  WALL.on=true;document.documentElement.classList.add('wall');
  if(SCR.float)scrFloat(false);
  try{WALL.want=+localStorage.getItem('walln')||0;}catch(e){WALL.want=0;}
  scrSync();wallFit();
}
function wallLeave(){
  WALL.on=false;document.documentElement.classList.remove('wall');
  SND.all=SND.all.filter(w=>w===SND.main);
  WALL.tiles.splice(0).forEach(wallStop);
  $('wallGrid').innerHTML='';
  if(document.fullscreenElement||document.webkitFullscreenElement){
    try{(document.exitFullscreen||document.webkitExitFullscreen).call(document);}catch(e){}
  }
  scrSync();
}
function wallName(id){const d=WALL.list.find(x=>x.id===id);return d?d.name:(WALL.list.length?'Main display':'Connecting...');}
// As many tiles as wanted (or as there are monitors), each on a monitor of its own.
function wallFit(){
  if(!WALL.on)return;
  const pc=scrPc();
  $('wallName').textContent=pc?pc.name:'All monitors';
  if(!pc){$('wallGrid').innerHTML='<div class="wtile"><div class="wtpic"><div class="wtmsg">'+
    (SCR.loaded?'No computer is paired yet: set it up on the Screen tab.':'Asking the board...')+'</div></div></div>';return;}
  const m=Math.max(1,WALL.list.length), n=WALL.list.length?Math.min(4,m,WALL.want||m):1;
  while(WALL.tiles.length>n)wallStop(WALL.tiles.pop());
  const used=WALL.tiles.map(x=>x.disp);
  while(WALL.tiles.length<n){
    const free=WALL.list.find(d=>used.indexOf(d.id)<0);
    const tile={disp:free?free.id:null,h:null,fps:0,state:'',msg:'',retryT:0,el:null};
    used.push(tile.disp);WALL.tiles.push(tile);
  }
  const g=$('wallGrid');g.dataset.n=String(WALL.tiles.length);
  // Anything that is not a tile (the "Asking the board..." placeholder) goes.
  [...g.children].forEach(c=>{if(!WALL.tiles.some(x=>x.el===c))c.remove();});
  WALL.tiles.forEach((tl,i)=>{
    if(!tl.el){
      tl.el=document.createElement('div');tl.el.className='wtile';
      tl.el.innerHTML='<div class="wtbar"><span class="dot"></span><b></b><i></i>'+
        '<button class="iconbtn" data-wnext aria-label="Show the next monitor here">'+ico('displays','ic-sm')+'</button>'+
        '<button class="iconbtn" data-wpop aria-label="Open this monitor in its own window">'+ico('newwin','ic-sm')+'</button>'+
        '<button class="iconbtn" data-wfs aria-label="This monitor full screen">'+ico('max','ic-sm')+'</button>'+
        (i===0?sndHtml():'')+'</div>'+
        '<div class="wtpic"><video autoplay muted playsinline></video><div class="wtmsg"></div></div>';
      tl.el.querySelector('[data-wnext]').onclick=()=>wallNext(tl);
      tl.el.querySelector('[data-wpop]').onclick=()=>wallPop([tl]);
      tl.el.querySelector('[data-wfs]').onclick=()=>wallFull(tl.el,tl.el.querySelector('video'));
      if(i===0)tl.snd=sndMake(tl.el.querySelector('.snd'),tl.el.querySelector('video'),()=>SCR.sel||'');
    }
    if(g.children[i]!==tl.el)g.insertBefore(tl.el,g.children[i]||null);
    if(!tl.h&&!tl.retryT)wallStart(tl);
    wallPaint(tl);
  });
  const k=Math.min(4,Math.max(1,WALL.list.length));
  $('wallLayout').innerHTML=WALL.list.length>1?Array.from({length:k},(_,i)=>i+1).map(v=>
    '<button data-walln="'+v+'" class="'+(v===WALL.tiles.length?'on':'')+'" aria-label="Show '+v+'">'+v+'</button>').join(''):'';
}
function wallPaint(tl){
  if(!tl.el)return;
  tl.el.querySelector('b').textContent=wallName(tl.disp);
  tl.el.querySelector('i').textContent=tl.state==='live'&&tl.fps?tl.fps+' fps':'';
  tl.el.querySelector('.dot').className='dot '+(tl.state==='live'?'ok':tl.state==='reconnecting'?'warn':'');
  tl.el.querySelector('.wtmsg').textContent=tl.state==='live'?'':tl.msg||'Connecting...';
  tl.el.querySelector('[data-wnext]').hidden=WALL.list.length<2;
}
function wallStart(tl){
  const pc=scrPc();if(!pc||!WALL.on)return;
  tl.state='ticket';tl.msg='';wallPaint(tl);
  send({cmd:'screen_ticket',id:pc.id},r=>{
    if(!WALL.on||WALL.tiles.indexOf(tl)<0)return;
    if(!r||r.status!=='ok'){tl.msg=r&&r.reply==='pc_offline'?pc.name+' is not running HID-Fi Companion':'Trying again...';return wallRetry(tl);}
    tl.state='connecting';
    if(tl.snd)sndReset(tl.snd);
    tl.h=watchScreen(r,tl.el.querySelector('video'),s=>wallOn(tl,s),{audio:!!tl.snd});
  });
}
function wallOn(tl,s){
  if(s.indexOf('audio')===0)return sndOn(tl.snd,s);
  if(s.indexOf('ended')===0||s.indexOf('refused')===0)sndOn(tl.snd,s);
  if(s==='live'){tl.state='live';tl.msg='';}
  else if(s==='reconnect')tl.state='reconnecting';
  else if(s.indexOf('stats:')===0)tl.fps=parseInt(s.slice(6),10)||0;
  else if(s.indexOf('displays:')===0){
    let m;try{m=JSON.parse(s.slice(9));}catch(e){return;}
    const first=!WALL.list.length;WALL.list=m.displays||[];
    if(tl.disp===null)tl.disp=m.display;
    else if(tl.disp!==m.display&&WALL.list.some(d=>d.id===tl.disp)&&tl.h)tl.h.display(tl.disp);
    else if(!WALL.list.some(d=>d.id===tl.disp))tl.disp=m.display;
    if(first||WALL.tiles.length!==Math.min(4,WALL.want||WALL.list.length,WALL.list.length))return wallFit();
  }
  else if(s.indexOf('display:')===0){let m;try{m=JSON.parse(s.slice(8));}catch(e){return;}tl.disp=m.id;}
  else if(s!=='connecting'){
    tl.h=null;tl.state='ended';
    const why=s.slice(s.indexOf(':')+1);tl.why=s;
    tl.msg=why==='busy'?'Six screens already watch this computer':why==='permission'?(scrPc()||{}).name+
      ' is not allowed to record its screen yet':'Reconnecting...';
    wallRetry(tl,why==='busy'?6000:2000);
  }
  wallPaint(tl);
}
function wallRetry(tl,ms){
  if(tl.retryT)return;
  tl.retryT=setTimeout(()=>{tl.retryT=0;if(WALL.on&&WALL.tiles.indexOf(tl)>=0&&!tl.h)wallStart(tl);},ms||2000);
  wallPaint(tl);
}
function wallStop(tl){
  if(tl.retryT){clearTimeout(tl.retryT);tl.retryT=0;}
  const h=tl.h;tl.h=null;if(h)h.stop();
  if(tl.el)tl.el.remove();
}
function wallNext(tl){
  if(WALL.list.length<2||!tl.h)return;
  const i=WALL.list.findIndex(d=>d.id===tl.disp);
  tl.disp=WALL.list[(i+1)%WALL.list.length].id;
  tl.h.display(tl.disp);wallPaint(tl);
}
// Pop out: each monitor in a window of its own, to drag anywhere and full
// screen there. Its place on the wall is given up (four viewers at most).
function wallPop(tiles){
  let blocked=0;
  tiles.forEach(tl=>{
    const d=tl.disp===null?'':tl.disp;
    const w=window.open(location.pathname+'?d='+d+'#watch','hidfi-'+d,'popup,width=960,height=600');
    if(!w){blocked++;return;}
    WALL.tiles.splice(WALL.tiles.indexOf(tl),1);wallStop(tl);
  });
  if(blocked)toast('The browser blocked '+blocked+' window'+(blocked>1?'s':'')+': allow pop-ups for this page, '+
    'or use each monitor\u2019s own pop-out button','warn');
  // The wall keeps what is left; it does not refill the gap (that monitor is
  // in its own window now).
  WALL.want=WALL.tiles.length;
  if(!WALL.tiles.length)location.hash='screen';
  else wallFit();
}
function wallFull(el,video){
  const d=document;
  if(d.fullscreenElement||d.webkitFullscreenElement){try{(d.exitFullscreen||d.webkitExitFullscreen).call(d);}catch(e){}return;}
  if(el.requestFullscreen)el.requestFullscreen().catch(()=>{});
  else if(el.webkitRequestFullscreen)el.webkitRequestFullscreen();
  else if(video&&video.webkitEnterFullscreen)video.webkitEnterFullscreen();   // iPhone: the video alone
}
$('wallLayout').addEventListener('click',e=>{
  const b=e.target.closest('[data-walln]');if(!b)return;
  WALL.want=+b.dataset.walln;try{localStorage.setItem('walln',String(WALL.want));}catch(e){}
  wallFit();
});
$('wallPopAll').onclick=()=>wallPop(WALL.tiles.slice());
$('wallFs').onclick=()=>wallFull($('wallWrap'));
$('wallExit').onclick=()=>{location.hash='screen';};

// ---- watch only ----
function watchEnter(){
  WATCH.on=true;
  document.documentElement.classList.add('watch');
  if(SCR.float)scrFloat(false);
  const w=$('watchWrap');w.insertBefore(scrFrame,w.firstChild);
  const fsOk=!!(document.documentElement.requestFullscreen||document.documentElement.webkitRequestFullscreen);
  $('watchFs').style.display=fsOk?'':'none';
  watchWake();scrApplyZoom();scrList();scrSync();
}
function watchLeave(){
  WATCH.on=false;
  document.documentElement.classList.remove('watch');
  $('watchWrap').classList.remove('idle');
  clearTimeout(WATCH.idleT);
  if(document.fullscreenElement||document.webkitFullscreenElement){
    try{(document.exitFullscreen||document.webkitExitFullscreen).call(document);}catch(e){}
  }
  $('scrStageSlot').insertBefore(scrFrame,$('scrHole'));
  scrApplyZoom();scrSync();
}
function watchPaint(){
  const live=SCR.state==='live'||SCR.state==='reconnecting';
  $('watchName').textContent=SCR.name||(SCR.pcs.length?'Choose a computer':'Screen');
  $('watchDot').className='dot '+(SCR.state==='live'?'ok':live?'warn':'');
  const dn=SCR.displays.length>1?scrDispName(SCR.disp):'';
  $('watchFps').textContent=SCR.state==='reconnecting'?'reconnecting':
    SCR.state==='live'?[dn,SCR.fps?SCR.fps+' fps':''].filter(Boolean).join(' \u00b7 '):'';
  // The bar stays up until there is a picture to look at, and starts to fade
  // the moment there is one.
  if(!live){$('watchWrap').classList.remove('idle');clearTimeout(WATCH.idleT);WATCH.idleT=0;}
  else if(!WATCH.idleT&&!$('watchWrap').classList.contains('idle'))watchWake();
}
// Shown on any touch, click or key; it fades after three seconds of a live
// picture, and so does the mouse pointer on a desktop or TV.
function watchWake(){
  $('watchWrap').classList.remove('idle');
  clearTimeout(WATCH.idleT);
  WATCH.idleT=setTimeout(()=>{WATCH.idleT=0;if(WATCH.on&&SCR.state==='live')$('watchWrap').classList.add('idle');},3000);
}
function watchPick(){
  if(SCR.pcs.length<2)return watchWake();
  sheet('Choose a computer','<div class="list">'+SCR.pcs.map(p=>
    '<div class="item">'+ico('monitor')+'<div class="tx"><b>'+esc(p.name)+'</b><span>'+
    (p.online?'ready':'not running')+'</span></div><button class="btn sm" data-watchpick="'+p.id+'"'+
    (p.online?'':' disabled')+'>Show</button></div>').join('')+'</div>',
    ()=>document.querySelectorAll('[data-watchpick]').forEach(b=>b.onclick=()=>{closeSheet();scrChoose(b.dataset.watchpick);}));
}
function watchFullscreen(){
  const d=document,el=d.documentElement;
  if(d.fullscreenElement||d.webkitFullscreenElement){try{(d.exitFullscreen||d.webkitExitFullscreen).call(d);}catch(e){}}
  else{try{(el.requestFullscreen||el.webkitRequestFullscreen).call(el);}catch(e){}}
}
['fullscreenchange','webkitfullscreenchange'].forEach(ev=>document.addEventListener(ev,()=>{
  const on=!!(document.fullscreenElement||document.webkitFullscreenElement);
  $('watchFs').innerHTML=ico(on?'min':'max');
  $('watchFs').setAttribute('aria-label',on?'Leave full screen':'Full screen');
}));
['pointerdown','pointermove'].forEach(ev=>$('watchWrap').addEventListener(ev,()=>{if(WATCH.on)watchWake();}));
$('watchWho').onclick=watchPick;
$('watchFs').onclick=()=>{watchFullscreen();watchWake();};
$('watchExit').onclick=()=>{location.hash='screen';};
$('scrSolo').onclick=()=>{
  // A new tab or window: put it on a TV, a second monitor, another device.
  const u=location.pathname+'#watch';
  const w=window.open(u,'_blank');
  if(!w)location.hash='watch';
};
$('scrMsg').addEventListener('click',e=>{if(e.target.id==='watchPick2')watchPick();});
document.addEventListener('keydown',e=>{
  if(!WATCH.on||e.target.closest&&e.target.closest('input,textarea,select,.sheet'))return;
  const c=scrStage.clientWidth/2,m=scrStage.clientHeight/2;
  if(e.key==='f'||e.key==='F')watchFullscreen();
  else if(e.key==='+'||e.key==='=')scrZoomAt(1.5,c,m);
  else if(e.key==='-')scrZoomAt(1/1.5,c,m);
  else if(e.key==='0')scrFit();
  // 1-4: the computer's displays, main first.
  else if(/^[1-4]$/.test(e.key)&&SCR.displays[+e.key-1])scrDispShow(SCR.displays[+e.key-1].id);
  else return;
  e.preventDefault();watchWake();
});

// HID-Fi screen viewer - kept identical to companion/web/viewer.js (tests/static checks).
// HID-Fi screen viewer: the browser half of companion/DESIGN.md "Viewer tickets".
// Written to drop into the dashboard (web_ui.h) unchanged: no modules, no
// WebCrypto (the dashboard is plain http, not a secure context), no emoji.
//
// watchScreen(t, video, on) where t = the board's screen_ticket reply
// ({ip, port, fp, tn, vn, ticket}) and `on` gets state changes:
//   'connecting' | 'live' | 'reconnect' | 'ended:<why>' | 'refused:<why>'
//   'stats:<fps>' | 'displays:<json {displays, display}>' | 'display:<json {id, fallback}>'
//   'audio:<json {system, mic, why}>' (what the computer shares) | 'audiotrack' (its sound arrived)
// opts.audio: ask for the computer's sound too (docs/AUDIO.md) - one viewer per
// computer on a page, or it is heard twice. It plays through `video`.
// Returns {stop(), display(id)}: display() switches to another of the
// computer's displays. Keyframes are asked for by WebRTC itself when a picture breaks.
function watchScreen(t, video, on, opts){
  let pc=null, ws=null, done=false, live=false;
  const say=s=>{ if(!done||s.indexOf('ended')===0||s.indexOf('refused')===0) on(s); };
  const finish=s=>{ if(done)return; done=true; say(s);
    try{ws&&ws.readyState===1&&ws.send(JSON.stringify({t:'bye'}));}catch(e){}
    try{ws&&ws.close();}catch(e){} try{pc&&pc.close();}catch(e){} };
  // The answer must carry the certificate the paired app registered with the
  // board. Anything else is someone in the middle: refuse it.
  const fpOf=sdp=>{ const m=/a=fingerprint:sha-256 ([0-9A-Fa-f:]+)/.exec(sdp);
    return m?m[1].replace(/:/g,'').toLowerCase():''; };
  try{ ws=new WebSocket('ws://'+t.ip+':'+t.port+'/'); }
  catch(e){ finish('refused:unreachable'); return {stop(){}}; }
  say('connecting');
  const opened=setTimeout(()=>{ if(!live)finish('refused:unreachable'); },12000);
  ws.onopen=()=>ws.send(JSON.stringify({t:'hello',tn:t.tn,vn:t.vn,ticket:t.ticket}));
  ws.onerror=()=>{ if(!live)finish('refused:unreachable'); };
  ws.onclose=()=>{ clearTimeout(opened); finish(live?'ended:closed':'refused:unreachable'); };
  ws.onmessage=async ev=>{
    let m; try{m=JSON.parse(ev.data);}catch(e){return;}
    if(m.t==='error'){ return finish('refused:'+(m.reason||'error')); }
    if(m.t==='end'){ return finish('ended:'+(m.reason||'')); }
    if(m.t==='stats'){ on('stats:'+(m.fps|0)); return; }
    if(m.t==='displays'){ on('displays:'+JSON.stringify({displays:m.displays||[],display:m.display})); return; }
    if(m.t==='display'){ on('display:'+JSON.stringify({id:m.id,fallback:!!m.fallback})); return; }
    if(m.t==='audio'){ on('audio:'+JSON.stringify({system:m.system,mic:m.mic,why:m.why||{},here:!!m.here})); return; }
    if(m.t==='ready'){
      on('displays:'+JSON.stringify({displays:m.displays||[],display:m.display}));
      if(m.audio) on('audio:'+JSON.stringify({system:m.audio.system,mic:m.audio.mic,why:m.audio.why||{},here:!!m.audio.here}));
      pc=new RTCPeerConnection({iceServers:[]});
      const tr=pc.addTransceiver('video',{direction:'recvonly'});
      // The sound, when asked for and the computer can share it (an app from
      // before sound declines the audio section; the picture is unaffected).
      if(opts&&opts.audio&&m.audio) pc.addTransceiver('audio',{direction:'recvonly'});
      try{ // H.264 first: the PC encodes it in hardware
        const caps=RTCRtpReceiver.getCapabilities&&RTCRtpReceiver.getCapabilities('video');
        if(caps&&tr.setCodecPreferences){
          const h=caps.codecs.filter(c=>/h264/i.test(c.mimeType));
          if(h.length) tr.setCodecPreferences(h.concat(caps.codecs.filter(c=>!/h264/i.test(c.mimeType))));
        }
      }catch(e){}
      // Picture and sound in one stream on the one element: the browser keeps
      // them in step. The sound's jitter buffer is asked to stay as small as the
      // network allows (Chrome: jitterBufferTarget; older: playoutDelayHint).
      const ms=new MediaStream();
      pc.ontrack=e=>{
        ms.addTrack(e.track);
        if(e.track.kind==='audio'){
          try{ if('jitterBufferTarget' in e.receiver) e.receiver.jitterBufferTarget=0;
               else e.receiver.playoutDelayHint=0; }catch(x){}
          on('audiotrack');
        }
        if(video.srcObject!==ms) video.srcObject=ms;
      };
      pc.onconnectionstatechange=()=>{
        const s=pc.connectionState;
        if(s==='connected'){ live=true; clearTimeout(opened); say('live'); }
        else if(s==='disconnected'){ say('reconnect'); }
        else if(s==='failed'){ finish(live?'ended:network':'refused:network'); }
      };
      const offer=await pc.createOffer();
      await pc.setLocalDescription(offer);
      ws.send(JSON.stringify({t:'offer',sdp:pc.localDescription.sdp}));
      return;
    }
    if(m.t==='answer'){
      if(!t.fp||fpOf(m.sdp)!==String(t.fp).toLowerCase()) return finish('refused:fingerprint');
      try{ await pc.setRemoteDescription({type:'answer',sdp:m.sdp}); }
      catch(e){ finish('refused:answer'); }
    }
  };
  return {
    stop(){ finish('ended:stopped'); },
    display(id){ try{ ws&&ws.readyState===1&&ws.send(JSON.stringify({t:'display',id:id})); }catch(e){} }
  };
}

// =====================================================================
//  boot
// =====================================================================
buildNav();buildKbd();kbWatch();bindAll();bindGpButtons();
RAIL.init();$('btnRail').onclick=()=>RAIL.toggle();
document.querySelectorAll('[data-nofill]').forEach(guardAutofill);
DECK.set((()=>{try{return localStorage.getItem('deck')==='1';}catch(e){return false;}})(),true);
bindStick($('stickL'),'l');bindStick($('stickR'),'r');
renderQuick();renderKnobs();renderMacros();renderSC();gpSync();FS.sync();paintOsUi();paintGestureLabels();
// D-36: the voice page sends its words here when the tab that opened it was gone (closed, reloaded): #voice=...
const VOICE_IN=(location.hash.match(/^#voice=(.*)$/)||[])[1];
go(ALLVIEWS.some(v=>v.id===location.hash.replace('#',''))?location.hash.replace('#',''):(VOICE_IN!==undefined?'ai':'pad'));
if(VOICE_IN!==undefined){let t='';try{t=decodeURIComponent(VOICE_IN).slice(0,300).trim();}catch(e){}
  if(t){$('taskAsk').value=t;renderTasks();toast('Heard: '+t,'ok');mineOffer(t,40);}}
if(WATCH.on)watchEnter();
if(WALL.on)wallEnter();
connect();
setInterval(()=>{if(wsUp&&!document.hidden)send({cmd:'status'});},8000);
// iOS Safari ignores user-scalable=no, so pinch has to be refused as it happens.
// All three events matter: blocking only the first still lets a pinch already in
// flight carry on.
['gesturestart','gesturechange','gestureend'].forEach(ev=>
  document.addEventListener(ev,e=>e.preventDefault(),{passive:false}));

// And if the page ends up zoomed anyway, say so and offer the way out, rather
// than leaving someone hunting for a piece of text to pinch back from.
const ZOOM={el:null};
function zoomWatch(){
  const vv=window.visualViewport;
  if(!vv)return;
  const check=()=>{
    const zoomed=vv.scale>1.05;
    if(zoomed&&!ZOOM.el){
      const b=document.createElement('button');
      b.className='zoomout';
      b.textContent='Zoomed in - tap to reset';
      b.onclick=()=>{
        // Rewriting the tag is the only lever a page has over the visual
        // viewport, and Safari only acts on a change, so it goes out and back.
        const m=document.querySelector('meta[name=viewport]');
        const keep=m.content;
        m.content='width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no,viewport-fit=cover';
        setTimeout(()=>{m.content=keep;},60);
        buzz(8);
      };
      document.body.appendChild(b);
      ZOOM.el=b;
    }else if(!zoomed&&ZOOM.el){
      ZOOM.el.remove();ZOOM.el=null;
    }
  };
  vv.addEventListener('resize',check);
  vv.addEventListener('scroll',check);
  check();
}
zoomWatch();
document.addEventListener('visibilitychange',()=>{
  if(!document.hidden&&curView==='ai'&&TALK&&TALK.lost)talkResume();
  if(document.hidden)aswClose(true);   // never leave the PC with Alt stuck down
  // ...nor the left button: Grab / drag (or a drag in progress) is let go when the page is left - a phone locking
  // or switching apps would otherwise leave the computer dragging whatever is clicked (found by the monkey test).
  if(document.hidden&&(dragging||grabLock)){const was=grabLock;if(grabLock)setGrab(false);else endDrag();
    if(was)GRAB_DROPPED=true;}
  // ...nor a key: a modifier latched on the keyboard (Alt, Shift...) is held on the computer until the next key -
  // let go when the page is left (found by the monkey test, seed 4: Alt left down).
  if(document.hidden&&held.size){releaseAllHeld();syncMods();GRAB_DROPPED=true;}
  if(!document.hidden&&GRAB_DROPPED){GRAB_DROPPED=false;toast('Keys and buttons held were let go while you were away','ok');}
  else refresh();
  scrSync();                           // a hidden page watches nothing
});
</script>
</body>
</html>
)rawliteral";

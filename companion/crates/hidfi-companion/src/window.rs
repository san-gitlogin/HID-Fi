//! What the window shows: this computer, what concerns it (banners), and a card
//! per board (docs/COMPANION_WINDOW.md). Pure, so every state is tested for what
//! a person reads and what each button does.
//!
//! Each board's words and buttons come from the tray's own model
//! (`menu::model_one`), so the window and the tray never disagree; what the
//! window adds is structure - a state, a latency, a badge, details.
//!
//! Every button has an *id* (`open:DCB4D90A0BB8`), never a position: the page
//! sends the id, and [`Window::action`] looks it up in the model of the moment.
//! A board that appeared between drawing and clicking can never turn a click
//! into another button's action, and an id that no longer applies does nothing.

use crate::menu::{self, Action, Step};
use crate::service::{short_mac, BoardState, BoardView, Remembered, View};
use crate::updates::center::{BoardUpd, CompUpd, UpdCmd};
use crate::updates::{Job, Offer};
use hidfi_agent::session::Status;
use serde_json::{json, Value};

/// The page (window.html): cards, grid, details, selection. The macOS and
/// Windows window shows it in a web view; on Linux the tray opens it in the
/// browser from this app's loopback server (opener.rs).
pub const PAGE: &str = include_str!("window.html");

pub struct Window {
    /// What `render()` on the page takes.
    pub json: Value,
    actions: Vec<(String, Action)>,
}

impl Window {
    /// The action behind a button's id, if that button is still there.
    pub fn action(&self, id: &str) -> Option<&Action> {
        self.actions.iter().find(|(i, _)| i == id).map(|(_, a)| a)
    }

    /// Every id a button carries now (tests).
    pub fn ids(&self) -> Vec<&str> {
        self.actions.iter().map(|(i, _)| i.as_str()).collect()
    }
}

/// The button's id: what it does, and for which board.
fn id_of(a: &Action) -> String {
    match a {
        Action::OpenDashboard(_) => "open".into(),
        Action::AllowScreenRecording => "allow-screen".into(),
        Action::PairAgain(m) => with("pair", m),
        Action::Forget(m) => with("forget", m),
        Action::OpenNetworkSettings => "net-settings".into(),
        Action::AllowMicrophone => "allow-mic".into(),
        Action::OtherAi(_) => "other-ai".into(),
        Action::Blink { mac, on: true } => format!("blink:{mac}"),
        Action::Blink { mac, on: false } => format!("blink-off:{mac}"),
        Action::FactoryReset(m) => format!("reset:{m}"),
        Action::FactoryClear(m) => format!("reset-clear:{m}"),
        Action::BringHere { mac, force: false } => format!("bring:{mac}"),
        Action::BringHere { mac, force: true } => format!("bring-force:{mac}"),
        Action::Sound {
            system: Some(_), ..
        } => "sound-system".into(),
        Action::Sound { .. } => "sound-mic".into(),
        Action::Update(c) => match c {
            UpdCmd::CheckNow => "check-updates".into(),
            UpdCmd::Update { mac, cable: false } => format!("update:{mac}"),
            UpdCmd::Update { mac, cable: true } => format!("update-cable:{mac}"),
            UpdCmd::Cancel(mac) => format!("cancel:{mac}"),
            UpdCmd::RestartNow(mac) => format!("restart:{mac}"),
            UpdCmd::GetCompanion => "companion-get".into(),
            UpdCmd::OpenInstaller => "companion-install".into(),
        },
    }
}

fn with(what: &str, mac: &Option<String>) -> String {
    match mac {
        Some(m) => format!("{what}:{m}"),
        None => what.into(),
    }
}

/// What a selection of several cards can do together, by kind.
fn bulk_of(a: &Action) -> Option<&'static str> {
    match a {
        Action::OpenDashboard(_) => Some("open"),
        Action::PairAgain(_) => Some("pair"),
        Action::Forget(_) => Some("forget"),
        Action::Update(UpdCmd::Update { .. }) => Some("update"),
        _ => None,
    }
}

/// Actions about this computer, not a board: banners show them, once.
fn about_computer(a: &Action) -> bool {
    matches!(
        a,
        Action::AllowScreenRecording | Action::OpenNetworkSettings | Action::AllowMicrophone
    )
}

/// "DCB4D909F7C8" -> "DC:B4:D9:09:F7:C8".
fn colons(mac: &str) -> String {
    mac.as_bytes()
        .chunks(2)
        .map(|c| String::from_utf8_lossy(c).to_uppercase())
        .collect::<Vec<_>>()
        .join(":")
}

/// "http://192.168.0.104:80/" -> "192.168.0.104".
fn host(url: &str) -> String {
    let h = url
        .split("://")
        .nth(1)
        .unwrap_or(url)
        .split(['/', ':'])
        .next()
        .unwrap_or("");
    h.to_string()
}

fn fw(f: &str) -> String {
    f.trim_start_matches("hid_fi_v").to_string()
}

/// A card's state: a key the page colours by, and the word it shows.
/// A board's WiFi in words: (chip, full sentence, tone). None until the board has answered.
pub fn wifi_words(b: &BoardView) -> Option<(String, String, &'static str)> {
    let w = b.wifi.as_ref()?;
    if !w.joined {
        return Some(if w.own.is_empty() {
            ("No WiFi".into(), "Not on any WiFi network".into(), "warn")
        } else {
            (
                "Own WiFi only".into(),
                format!("Not on a home WiFi - on its own WiFi {}", w.own),
                "warn",
            )
        });
    }
    let whose = match b.net.as_ref() {
        Some(n) if n.here => " - same network as this computer",
        Some(n) if !n.board.is_empty() && !n.here => " - not this computer's network",
        _ => "",
    };
    let name = if w.ssid.is_empty() {
        "a hidden network".to_string()
    } else {
        w.ssid.clone()
    };
    Some((
        name.clone(),
        format!("{name} - {} ({} dBm){whose}", w.signal(), w.rssi),
        if w.rssi < -75 { "warn" } else { "" },
    ))
}

fn state_of(b: &BoardView) -> (&'static str, &'static str) {
    match &b.board {
        BoardState::Looking | BoardState::NotPluggedIn { .. } => ("connecting", "Looking"),
        BoardState::NotOnNetwork => ("offline", "Not on this network"),
        BoardState::Found { .. } => match &b.session {
            Status::Online if b.link.not_answering() => ("offline", "Not answering"),
            // D-14: on the home's other network - say so, it is why screen sharing fails
            Status::Online
                if b.net
                    .as_ref()
                    .is_some_and(|n| !n.here && !n.board.is_empty()) =>
            {
                ("attention", "Other network")
            }
            Status::Online if b.viewers > 0 => ("live", "Live"),
            Status::Online => ("online", "Online"),
            Status::Reconnecting => ("offline", "Reconnecting"),
            Status::Connecting => ("connecting", "Connecting"),
            Status::NeedsPin => ("attention", "Needs a PIN"),
            Status::WaitingForApproval => ("attention", "Tap Pair"),
            Status::ShowCode(_) => ("attention", "Type the code"),
            Status::PairingFailed => ("attention", "Pairing failed"),
            Status::PairingExpired => ("attention", "Not paired"),
            Status::Problem(_) => ("attention", "Problem"),
        },
    }
}

/// The state on its card and in the menu. A board in recovery mode, or being factory reset, says so first of all: which
/// board it is must be clear at a glance among many.
pub(crate) fn state_now(v: &View, b: &BoardView) -> (&'static str, &'static str) {
    let is = |mac: &String| *mac == b.mac;
    if v.factory.iter().any(|r| is(&r.mac) && r.result.is_none()) {
        ("recovery", "Factory reset")
    } else if v.recovery.iter().any(|r| is(&r.mac) && r.info.is_some()) {
        // Only once the board said so: a link that has not answered yet (a board still
        // starting) is not recovery mode - the owner saw two boards labelled so (v4.7).
        ("recovery", "Recovery mode")
    } else {
        state_of(b)
    }
}

/// Order on screen: what needs the person first, then live, online,
/// connecting, offline; not plugged in last.
fn rank(state: &str) -> u8 {
    match state {
        "recovery" | "attention" => 0,
        "live" => 1,
        "online" => 2,
        "connecting" => 3,
        "offline" => 4,
        _ => 5,
    }
}

/// The update badge: (text, tone, progress %).
fn badge(u: &BoardUpd) -> Option<(String, &'static str, Option<u64>)> {
    let pct = |b: u64, t: u64| (b * 100).checked_div(t).map(|p| p.min(100));
    Some(match &u.job {
        Job::Checking => ("Checking for updates".into(), "info", None),
        Job::Downloading { bytes, total, .. } => {
            ("Downloading update".into(), "accent", pct(*bytes, *total))
        }
        Job::Cable { bytes, total, .. } => {
            ("Updating by cable".into(), "accent", pct(*bytes, *total))
        }
        Job::Lost { .. } => ("Board not answering".into(), "warn", None),
        Job::Ready => ("Update ready".into(), "accent", Some(100)),
        Job::Restarting => ("Restarting".into(), "accent", None),
        Job::Verifying => ("Checking new firmware".into(), "accent", None),
        Job::RolledBack => ("Update rolled back".into(), "warn", None),
        Job::Failed { .. } => ("Update did not finish".into(), "warn", None),
        Job::Done { to } => (format!("Updated to {to}"), "ok", None),
        Job::Stopped | Job::Idle => {
            if u.resumable.is_some() {
                ("Update stopped part way".into(), "warn", None)
            } else {
                match &u.offer {
                    Offer::Board { to, security, .. } => (
                        format!(
                            "{}{to}",
                            if *security {
                                "Security update "
                            } else {
                                "Update "
                            }
                        ),
                        if *security { "warn" } else { "info" },
                        None,
                    ),
                    Offer::UpdateCompanionFirst => ("Needs a newer Companion".into(), "warn", None),
                    _ => return None,
                }
            }
        }
    })
}

/// What a card's button says: short, the card already names the board.
fn card_label<'a>(a: &Action, tray: &'a str, upd: Option<&BoardUpd>) -> std::borrow::Cow<'a, str> {
    let to = || match upd.map(|u| &u.offer) {
        Some(Offer::Board { to, .. }) => format!(" to {to}"),
        _ => String::new(),
    };
    match a {
        Action::OpenDashboard(_) => "Open dashboard".into(),
        Action::PairAgain(_) => "Pair again".into(),
        Action::Forget(_) => "Forget pairing".into(),
        Action::BringHere { force: false, .. } => "Bring it to this network".into(),
        Action::BringHere { force: true, .. } => "Move it anyway".into(),
        Action::Update(UpdCmd::Update { cable: false, .. }) => format!("Update{}", to()).into(),
        Action::Update(UpdCmd::Update { cable: true, .. })
            if upd.is_some_and(|u| u.resumable.is_some()) =>
        {
            "Resume update".into()
        }
        Action::Update(UpdCmd::Update { cable: true, .. }) => {
            format!("Update{} by cable", to()).into()
        }
        Action::Update(UpdCmd::Cancel(_)) if upd.is_some_and(|u| u.job == Job::Ready) => {
            "Keep this version".into()
        }
        Action::Update(UpdCmd::Cancel(_)) => "Cancel update".into(),
        Action::Update(UpdCmd::RestartNow(_)) => "Restart now".into(),
        _ => tray.into(),
    }
}

fn mb(bytes: u64) -> String {
    format!("{:.1} MB", bytes as f64 / 1_000_000.0)
}

fn button(id: String, label: &str, a: &Action, first: bool, board: Option<&str>) -> Value {
    let kind = if matches!(a, Action::Forget(_)) {
        "danger"
    } else if first {
        "primary"
    } else {
        ""
    };
    let confirm = match (a, board) {
        (Action::Forget(_), Some(n)) => Some(format!(
            "Forget the pairing with {n}? Its dashboard will not show this screen until you pair again."
        )),
        _ => None,
    };
    json!({"id": id, "label": label.trim_end_matches('\u{2026}').trim_end_matches("..."), "kind": kind,
           "bulk": bulk_of(a), "confirm": confirm})
}

/// A board in recovery mode (docs/RECOVERY_MODE.md): what its card's recovery panel
/// shows. Never a secret - the WiFi password is fetched only when the person asks,
/// and goes to the page alone, not into this model.
fn rec_card(v: &View, mac: &str) -> Value {
    let Some(r) = v.recovery.iter().find(|r| r.mac == mac) else {
        return Value::Null;
    };
    let left = r.closes.map(|c| {
        c.saturating_duration_since(std::time::Instant::now())
            .as_secs()
    });
    json!({
        "left_s": left, "busy": r.busy,
        "note": r.note.as_ref().map(|(good, text)| json!({"good": good, "text": text})),
        "info": r.info.as_ref().map(|i| json!({
            "ssid": i.ssid, "open": i.open, "pin_set": i.pin_set, "stored": i.stored,
            "vault_pin": i.vault_pin, "fate": i.vault_fate(), "erases": i.stored > 0 && !i.vault_pin})),
    })
}

/// Factory reset (docs/FACTORY_RESET.md): which way it would go for this board now,
/// in a sentence a person can check before starting, and the reset that is running
/// or has just finished. Never a secret.
fn factory_card(v: &View, mac: &str, reachable: bool, paired: bool) -> Value {
    let in_recovery = v.recovery.iter().any(|r| r.mac == mac && r.info.is_some());
    let path = if !in_recovery && !reachable {
        "none"
    } else {
        crate::factory::choose(in_recovery, reachable, paired).as_str()
    };
    let how = match path {
        "recovery" => "Recovery mode is open, so the erase goes down this board's USB link.",
        "paired" => "This computer is paired with the board and it is plugged in here, so the erase goes down this USB cable. Nothing else is needed.",
        "request" => "This computer is not paired with the board, so its dashboard will ask you to approve, with the access PIN.",
        _ => "This computer cannot reach the board on the network. Join the board's own WiFi and use Settings, Factory reset in its dashboard, or hold its button for 8 seconds for recovery mode.",
    };
    let job = v.factory.iter().find(|r| r.mac == mac).map(|r| {
        json!({
            "path": r.path.as_str(),
            "steps": r.steps.iter().map(|(l, s)| json!({"label": l, "state": s.as_str()})).collect::<Vec<_>>(),
            "note": r.note, "result": r.result, "left_s": r.left_s,
        })
    });
    json!({"path": path, "how": how, "job": job})
}

/// "Which one is this?" of a HID-Fi: how it stands, and the ids of its two buttons.
fn blink_card(v: &View, mac: &str, add: &mut impl FnMut(String, Action)) -> Value {
    use crate::service::Blinking;
    let button = |on| Action::Blink {
        mac: mac.to_string(),
        on,
    };
    let (on, off) = (button(true), button(false));
    let (state, text) = match v.blinks.get(mac) {
        None => ("", ""),
        Some(Blinking::Asked) => ("asked", ""),
        Some(Blinking::On) => ("on", ""),
        Some(Blinking::No(why)) => ("no", why.as_str()),
    };
    let card = json!({"on": id_of(&on), "off": id_of(&off), "state": state, "text": text});
    add(id_of(&on), on);
    add(id_of(&off), off);
    card
}

/// What the page's Minis depend on. While it stays the same they need not be made, nor sent, again: a home may be large.
/// It holds on to them: an address alone can be given to the next ones, and then a change looks like none.
#[derive(Clone)]
struct MinisKey(
    std::sync::Arc<crate::minis::MinisView>,
    Vec<(String, String, bool)>,
);
impl PartialEq for MinisKey {
    fn eq(&self, o: &MinisKey) -> bool {
        std::sync::Arc::ptr_eq(&self.0, &o.0) && self.1 == o.1
    }
}
fn minis_key(v: &View) -> MinisKey {
    let of = |b: &BoardView| {
        let has = b.wifi.as_ref().is_some_and(|w| w.minis.is_some());
        (b.mac.clone(), crate::service::board_label(b), has)
    };
    MinisKey(v.minis.clone(), v.boards.iter().map(of).collect())
}

/// What the page has been given. It gets only what has changed, and the Minis only when something about them has.
#[derive(Default)]
pub struct Page {
    drawn: Option<String>,
    minis: Option<MinisKey>,
}
impl Page {
    /// A new page, or one that says it has just begun: what it was sent before may have come to nobody. It gets everything again.
    /// (2027-01-01: the first window after installing 6.1 on a slow start had no Minis, and never got them.)
    pub fn forget(&mut self) {
        *self = Page::default();
    }
    /// What to send it now, if anything.
    pub fn next(&mut self, v: &View) -> Option<String> {
        let text = model_without_minis(v).json.to_string();
        let key = minis_key(v);
        if self.minis.as_ref() != Some(&key) {
            (self.drawn, self.minis) = (Some(text), Some(key));
            return Some(model(v).json.to_string());
        }
        if self.drawn.as_ref() == Some(&text) {
            return None;
        }
        self.drawn = Some(text.clone());
        Some(text)
    }
}

pub fn model(v: &View) -> Window {
    let mut w = model_without_minis(v);
    w.json["minis"] = minis_json(v);
    w
}

/// Everything but the Minis: the page keeps those it has.
pub fn model_without_minis(v: &View) -> Window {
    let mut acts: Vec<(String, Action)> = Vec::new();
    let mut add = |id: String, a: Action| {
        if !acts.iter().any(|(i, _)| *i == id) {
            acts.push((id, a));
        }
    };

    // ---- the boards ----
    let mut cards: Vec<(u8, String, Value)> = Vec::new();
    for b in &v.boards {
        // The name people gave it on the board; else its WiFi suffix (owner: "people can't remember MAC").
        let given = b
            .wifi
            .as_ref()
            .map(|w| w.name.trim().to_string())
            .filter(|n| !n.is_empty());
        let name = crate::service::board_label(b);
        // This board alone, as the tray would show it. Screen Recording and
        // problems of the app are the computer's: banners, not every card.
        let one = View {
            board: b.board.clone(),
            session: b.session.clone(),
            boards: vec![b.clone()],
            watching: b.viewers,
            capture_allowed: true,
            problem: None,
            ..v.clone()
        };
        let m = menu::model_one(&one, Some(&b.mac));
        let upd = v.updates.board(&b.mac);
        let mut upd_lines = Vec::new();
        if let Some(u) = upd {
            menu::board_update(u, &mut upd_lines, &mut Vec::new());
        }
        let net = menu::net_hint();
        let mut lines: Vec<String> = m
            .lines
            .into_iter()
            .filter(|l| !upd_lines.contains(l) && Some(l.as_str()) != net)
            .collect();
        let line = if lines.is_empty() {
            String::new()
        } else {
            lines.remove(0)
        };
        let (state, label) = state_now(v, b);
        // The card's buttons: the next steps; the update's own in its panel;
        // forgetting, rarely wanted and not undone, under Details.
        let (mut buttons, mut upd_buttons, mut forget) = (Vec::new(), Vec::new(), None);
        for (tray, a) in m.actions.iter().filter(|(_, a)| !about_computer(a)) {
            let id = match a {
                Action::OpenDashboard(_) => format!("open:{}", b.mac),
                _ => id_of(a),
            };
            let label = card_label(a, tray, upd);
            match a {
                Action::Update(c) => {
                    // Going ahead is the main button; stopping never is.
                    let main = matches!(c, UpdCmd::Update { .. } | UpdCmd::RestartNow(_));
                    upd_buttons.push(button(id.clone(), &label, a, main, Some(&name)))
                }
                Action::Forget(_) => {
                    forget = Some(button(id.clone(), &label, a, false, Some(&name)))
                }
                _ => {
                    let first = buttons.is_empty();
                    buttons.push(button(id.clone(), &label, a, first, Some(&name)))
                }
            }
            add(id, a.clone());
        }
        // Online and nobody watching: the state says it all - unless the board is on
        // the home's other network (D-14), which the line names. Not answering: say
        // so, not what the last heartbeat said.
        let apart = b
            .net
            .as_ref()
            .is_some_and(|n| !n.here && !n.board.is_empty());
        let line = if matches!(b.session, Status::Online) && b.link.not_answering() {
            "It stopped answering: it may have lost WiFi, or be restarting.".to_string()
        } else if matches!(b.session, Status::Online) && b.viewers == 0 && !apart
            || matches!(b.session, Status::ShowCode(_))
        {
            // The code box says it, large, with its own hint.
            String::new()
        } else {
            line
        };
        let update = upd.and_then(|u| update_panel(u, &upd_lines, upd_buttons));
        let (url, firmware) = match &b.board {
            BoardState::Found { url, firmware } => (Some(url.clone()), Some(fw(firmware))),
            _ => (None, None),
        };
        let pairing = match &b.session {
            Status::Online | Status::Reconnecting => "Paired with this computer",
            Status::ShowCode(_) => "Pairing: type the code on the dashboard",
            Status::WaitingForApproval => "Pairing: waiting for Pair on the dashboard",
            Status::NeedsPin => "Not paired: the board needs an access PIN first",
            Status::PairingFailed | Status::PairingExpired => "Not paired",
            _ => "Not paired yet",
        };
        // The board's WiFi, as it says itself: the network, the signal, and whether it is this computer's.
        let wifi = wifi_words(b);
        let mut details = vec![];
        if given.is_some() {
            details.push(json!([
                "Board",
                format!("HID-Fi {}", short_mac(&b.mac)),
                false
            ]));
        }
        details.extend([
            json!(["MAC", colons(&b.mac), true]),
            json!([
                "WiFi",
                wifi.as_ref().map(|w| w.1.clone()).unwrap_or_else(|| {
                    if b.link.not_answering() {
                        "Not known - the board is not answering".to_string()
                    } else {
                        "Checking...".to_string()
                    }
                }),
                false
            ]),
            json!([
                "Address",
                url.as_deref().map(host).unwrap_or_else(|| "-".into()),
                url.is_some()
            ]),
            json!([
                "Firmware",
                firmware.clone().unwrap_or_else(|| "-".into()),
                false
            ]),
        ]);
        if let Some(l) = &v.updates.latest {
            details.push(json!(["Newest release", l, false]));
        }
        if let Some(l) = upd_lines.first() {
            details.push(json!(["Update", l, false]));
        }
        details.push(json!(["Pairing", pairing, false]));
        details.push(json!([
            "Watching",
            match b.viewers {
                0 => "Nobody".to_string(),
                1 => "1 dashboard".to_string(),
                n => format!("{n} dashboards"),
            },
            false
        ]));
        details.push(json!(["Plugged into", "This computer (USB)", false]));
        let code = match &b.session {
            Status::ShowCode(c) if c.len() == 6 => Some(format!("{} {}", &c[..3], &c[3..])),
            Status::ShowCode(c) => Some(c.clone()),
            _ => None,
        };
        let card = json!({
            "mac": b.mac, "name": name, "state": state, "label": label,
            "line": line, "notes": lines, "update_notes": upd_lines,
            "code": code, "url": url, "ip": url.as_deref().map(host), "firmware": firmware,
            "wifi": wifi.map(|(chip, long, tone)| json!({"chip": chip, "text": long, "tone": tone})),
            // Naming it: only as a paired computer (the board checks the pairing proof).
            "rename": json!({
                "name": given.clone().unwrap_or_default(),
                "can": matches!(b.session, Status::Online) && b.wifi.is_some(),
                "why": if !matches!(b.session, Status::Online | Status::Reconnecting) {
                    "Pair this computer with the board to name it from here."
                } else if b.wifi.is_none() { "Waiting for the board to answer..." } else { "" },
                "done": b.renamed.as_ref().map(|r| match r {
                    Ok(n) if n.is_empty() => json!({"ok": true, "text": "Name cleared - it shows as its WiFi name again"}),
                    Ok(n) => json!({"ok": true, "text": format!("Named \u{201c}{n}\u{201d} - every dashboard and phone shows it")}),
                    Err(e) => json!({"ok": false, "text": format!("Not renamed: {e}")}),
                }),
            }),
            "badge": upd.and_then(badge).map(|(t, tone, p)| json!({"text": t, "tone": tone, "progress": p})),
            "update": update, "forget": forget,
            "latency": if url.is_some() { json!({
                "ms": b.link.ms, "last": b.link.last_ms, "spread": b.link.spread_ms, "answer": b.link.answer_ms,
                "last_ok": b.link.last_ok, "failing": b.link.failing}) } else { Value::Null },
            "viewers": b.viewers, "here": true,
            "paired": matches!(b.session, Status::Online | Status::Reconnecting),
            "actions": buttons, "details": details,
            "recovery": rec_card(v, &b.mac),
            "blink": if url.is_some() && matches!(b.session, Status::Online | Status::Reconnecting) { blink_card(v, &b.mac, &mut add) } else { Value::Null },
            "factory": factory_card(v, &b.mac, url.is_some(),
                                    matches!(b.session, Status::Online | Status::Reconnecting)),
        });
        add(
            format!("reset:{}", b.mac),
            Action::FactoryReset(b.mac.clone()),
        );
        add(
            format!("reset-clear:{}", b.mac),
            Action::FactoryClear(b.mac.clone()),
        );
        cards.push((rank(state), b.mac.clone(), card));
    }
    for r in &v.remembered {
        let mut card = remembered_card(r, &mut add);
        if r.usb.is_some() {
            card["blink"] = blink_card(v, &r.mac, &mut add); // in another room, and it answers
        }
        cards.push((5, r.mac.clone(), card));
    }
    cards.sort_by(|a, b| a.0.cmp(&b.0).then_with(|| a.1.cmp(&b.1)));
    let count = |s: &[&str]| {
        cards
            .iter()
            .filter(|c| s.contains(&c.2["state"].as_str().unwrap_or("")))
            .count()
    };
    let summary = json!({
        "total": cards.len(),
        "online": count(&["online", "live"]),
        "attention": count(&["attention"]),
        "recovery": count(&["recovery"]),
        "offline": count(&["offline", "away"]),
        "connecting": count(&["connecting"]),
    });

    // ---- this computer ----
    let mut banners = Vec::new();
    if !v.capture_allowed {
        add("allow-screen".into(), Action::AllowScreenRecording);
        banners.push(json!({"id": "screen", "tone": "warn", "title": "Allow Screen Recording",
            "text": "HID-Fi Companion needs it to show this screen. macOS asks to reopen the app after you allow it.",
            "actions": [{"id": "allow-screen", "label": "Allow Screen Recording", "kind": "primary"}]}));
    }
    // D-33: what this computer sees, said plainly - a board's COM cable is in, its USB port is not.
    // The owner plugged a board in by its COM port and the card said "Not plugged in".
    if v.com_only > 0 {
        let (title, text) = if v.com_only == 1 {
            ("A board is plugged in by its COM port only",
             "That port powers the board and updates it, but this computer cannot use the board through it. \
              Plug in the board's other USB-C port (marked USB) to use it here and share this screen.")
        } else {
            ("Boards are plugged in by their COM ports only",
             "Those ports power the boards and update them, but this computer cannot use a board through them. \
              Plug in each board's other USB-C port (marked USB) to use it here.")
        };
        // macOS holds a board whose USB layout is new until someone allows it: both cables in, the
        // board's own port not there yet - the banner says where to look.
        let text = if cfg!(target_os = "macos") {
            format!("{text} Both are in? Look for \u{201c}Allow accessory to connect?\u{201d} and choose Allow.")
        } else {
            text.to_string()
        };
        banners.push(
            json!({"id": "com-only", "tone": "info", "title": title, "text": text, "actions": []}),
        );
    }
    if let Some(p) = &v.problem {
        banners.push(json!({"id": "problem", "tone": "warn", "title": "Something needs attention", "text": p, "actions": []}));
    }
    if v.boards.iter().any(|b| b.board == BoardState::NotOnNetwork) {
        let mut a = vec![];
        if let Some(h) = menu::net_hint() {
            add("net-settings".into(), Action::OpenNetworkSettings);
            a.push(json!({"id": "net-settings", "label": "Open network settings", "kind": ""}));
            let off = v
                .boards
                .iter()
                .filter(|b| b.board == BoardState::NotOnNetwork)
                .count();
            let (title, text) = if off == 1 {
                ("A board is not on this computer's WiFi".to_string(), format!(
                    "On your phone, join the board's own WiFi {}, open http://192.168.4.1, then Settings, \
                     Home network, and choose this computer's WiFi. {h}.", menu::own_wifi(v)))
            } else {
                (
                    format!("{off} boards are not on this computer's WiFi"),
                    format!("Each card shows the steps, with that board's own WiFi name. {h}."),
                )
            };
            banners.push(json!({"id": "network", "tone": "info", "title": title, "text": text, "actions": a}));
        }
    }
    let mut cl = Vec::new();
    let mut ca = Vec::new();
    menu::companion_update(&v.updates.companion, &mut cl, &mut ca);
    if let Some(title) = cl.first() {
        let tone = match &v.updates.companion {
            CompUpd::Failed { .. } => "warn",
            CompUpd::Ready { .. } => "ok",
            _ => "info",
        };
        let actions: Vec<Value> = ca
            .iter()
            .map(|(l, a)| {
                add(id_of(a), a.clone());
                json!({"id": id_of(a), "label": l.trim_end_matches('\u{2026}'), "kind": "primary"})
            })
            .collect();
        banners.push(json!({"id": "companion", "tone": tone, "title": title,
            "text": match &v.updates.companion {
                CompUpd::Ready { .. } => "It installs in place of this one and restarts - pairings and settings stay.",
                CompUpd::Installing { .. } => "The new version starts and takes over in a few seconds.",
                CompUpd::Available { .. } => "Checked against HID-Fi's signed release before it is opened.",
                _ => "",
            }, "actions": actions}));
    }

    let sound = {
        let mut lines = Vec::new();
        let mut sa = Vec::new();
        menu::sound(&v.sound, &mut lines, &mut sa);
        let mut notes = Vec::new();
        let mut extra = Vec::new();
        for (l, a) in &sa {
            add(id_of(a), a.clone());
            if !matches!(a, Action::Sound { .. }) {
                extra.push(
                    json!({"id": id_of(a), "label": l.trim_end_matches('\u{2026}'), "kind": ""}),
                );
            }
        }
        for l in lines {
            if l.contains("cannot be shared") || l.starts_with("Microphone: shared") {
                notes.push(l);
            }
        }
        v.sound.state.as_ref().map(|_| {
            json!({"system": v.sound.system, "mic": v.sound.mic, "notes": notes, "actions": extra})
        })
    };

    add("other-ai".into(), Action::OtherAi(v.other_ai.is_none()));
    add("check-updates".into(), Action::Update(UpdCmd::CheckNow));
    let empty = if v.boards.is_empty() {
        let (title, text) = match &v.board {
            BoardState::Looking => (
                "Looking for HID-Fi\u{2026}".to_string(),
                "This takes a few seconds.".to_string(),
            ),
            BoardState::NotPluggedIn { elsewhere } => (
                "Plug HID-Fi into this computer".to_string(),
                match elsewhere {
                    0 => "Use the board's USB port (the one that types). The Companion finds it by itself.".to_string(),
                    1 => "Use the board's USB port. One HID-Fi is on the network, plugged into another computer.".to_string(),
                    n => format!("Use the board's USB port. {n} HID-Fi boards are on the network, plugged into other computers."),
                },
            ),
            _ => (String::new(), String::new()),
        };
        let st = |s: Step| match s {
            Step::Done => "done",
            Step::Now => "now",
            Step::Later => "",
        };
        Some(json!({"title": title, "text": text,
            "steps": menu::steps(v).iter().map(|(l, s, d)| json!([l, st(*s), d])).collect::<Vec<_>>()}))
    } else {
        None
    };

    let json = json!({
        "computer": {"name": v.name, "version": crate::handover::VERSION, "watching": v.watching},
        "pocket": pocket_json(v.pocket.as_ref()),
        "banners": banners,
        "sound": sound,
        "other_ai": other_ai(v.other_ai.as_deref()),
        // D-36: one line on the computer's card - is voice ready here.
        "voice": match &v.voice {
            crate::service::VoiceState::Ready => json!({"state": "ready",
                "text": "Voice is ready: speech from the dashboard's microphone is turned into text on this computer"}),
            crate::service::VoiceState::Preparing => json!({"state": "preparing",
                "text": "Voice is getting ready: downloading the speech model once (148 MB)"}),
            crate::service::VoiceState::Unavailable(why) => json!({"state": "unavailable",
                "text": format!("Voice is not available: {why}")}),
        },
        "updates": {"latest": v.updates.latest, "problem": v.updates.problem, "checking": v.updates.checking,
            "answer": check_answer(v)},
        "summary": summary,
        "empty": empty,
        "boards": cards.into_iter().map(|c| c.2).collect::<Vec<_>>(),
    });
    Window {
        json,
        actions: acts,
    }
}

/// Window.html has the words.
fn became(l: crate::minis::line::Last) -> &'static str {
    use crate::minis::line::Last::*;
    match l {
        Done => "done",
        NotUnderstood => "not-understood",
        NotPossible => "not-possible",
        NoYes => "no-yes",
        NeedsOk => "needs-ok",
        Begun => "begun",
        Asks => "asks",
        OnScreen => "on-screen",
        Stopped => "stopped",
        Failed => "failed",
        Busy => "busy",
        Elsewhere => "elsewhere",
        Twin => "twin",
        NoAi => "no-ai",
    }
}

/// The Minis: those on a cable that are not ours yet, then the home's own. Empty: the page shows no such part.
fn minis_json(v: &View) -> Value {
    let m = &v.minis;
    use crate::minis::OnCable;
    use hidfi_mini::home::Seen;
    let ready = m.list["cores"].as_array().is_some_and(|c| !c.is_empty());
    // The version it could have, if that is a newer one than its own
    let newer = |c: &crate::minis::Cable| {
        m.program.filter(|p| {
            c.version
                .as_deref()
                .is_some_and(|v| crate::minis::newer(p, v))
        })
    };
    // Ours, but still with a key from before a HID-Fi was lost (house.h, renew)
    let old = |mac: &str| {
        let l = m.list["nodes"].as_array();
        let of = |n: &&Value| {
            n["old"] == true
                && n["mac"]
                    .as_str()
                    .is_some_and(|x| x.eq_ignore_ascii_case(mac))
        };
        l.and_then(|l| l.iter().find(of))
    };
    let cables: Vec<Value> = m
        .cables
        .iter()
        .filter_map(|c| {
            let (state, title, text) = match &c.is {
                OnCable::New if ready => (
                    "new",
                    "New Mini",
                    String::new(),
                ),
                OnCable::New => (
                    "wait",
                    "New Mini",
                    "Choose a HID-Fi for your Minis first. Then this Mini can be added here."
                        .into(),
                ),
                OnCable::Others if ready && old(&c.mac).is_some() => (
                    "again",
                    "Its new key",
                    "Your home has new keys. This Mini gets its own now, and works as before.".into(),
                ),
                OnCable::Others if ready => (
                    "other",
                    "Mini of another home",
                    "It works with another home now. Added here, it stops working there.".into(),
                ),
                OnCable::Others => (
                    "wait",
                    "Mini of another home",
                    "Choose a HID-Fi for your Minis first. Then this Mini can be added here."
                        .into(),
                ),
                OnCable::Unusable(why) => ("unusable", "Mini that cannot be reached", why.clone()),
                OnCable::Else => ("bare", "A board without a Mini's program", "Is it a new ESP32-C3? Then it can become a Mini. Everything on it is erased.".into()),
                OnCable::Asking | OnCable::Ours(_) => return None,
            };
            Some(
                json!({"mac": c.mac, "state": state, "title": old(&c.mac).filter(|_| state == "again").and_then(|n| n["name"].as_str()).map_or(title.to_string(), |n| format!("{n}: its new key")), "text": text, "busy": c.busy, "making": c.making, "blinking": c.blinking, "version": c.version, "newer": newer(c),
                "was": old(&c.mac).map(|n| json!({"name": n["name"], "room": n["room"]})),
            "note": c.note.as_ref().map(|(good, t)| json!({"good": good, "text": t}))}),
            )
        })
        .collect();
    // A HID-Fi by the name people gave it
    let via = |mac: u64| {
        let mac = format!("{mac:012X}");
        v.boards.iter().find(|b| b.mac == mac).map_or_else(
            || format!("HID-Fi {}", short_mac(&mac)),
            crate::service::board_label,
        )
    };
    let none = Vec::new();
    let nodes: Vec<Value> = m.list["nodes"].as_array().unwrap_or(&none).iter()// One card for each: this one is on the cable, and gets its new key there
        .filter(|n| n["old"] != true || !ready || !m.cables.iter().any(|c| c.is == OnCable::Others && old(&c.mac) == Some(*n)))
        .map(|n| {
        let cable = m.cables.iter().find(|c| matches!(c.is, OnCable::Ours(k) if n["node"] == k));
        let things = n["things"].as_array().unwrap_or(&none);
            let known = n["node"].as_i64().and_then(|k| m.there.get(&(k as i32)));
        json!({"node": n["node"], "mac": n["mac"].as_str().unwrap_or("").to_uppercase(), "name": n["name"], "room": n["room"],
            "mic": things.iter().any(|t| t["kind"] == "mic"),
                // What a HID-Fi hears from it now: "there", "silent", "away", or nothing known
                "old": n["old"] == true,
            "back": m.update.as_ref().is_some_and(|u| u.gave_up.iter().any(|g| n["node"] == *g)),
                "is": known.map(|k| match k.seen { Seen::There => "there", Seen::Silent => "silent", Seen::Away => "away", Seen::Unknown => "" }),
                "minutes": known.map(|k| k.minutes),
                "via": known.and_then(|k| k.via).map(via),
                "last": n["node"].as_i64().and_then(|k| m.last.get(&(k as i32))).map(|(l, at)| json!({"at": at, "how": became(*l)})),
                "listens": known.and_then(|k| k.mic),
                "mutes": things.iter().any(|t| t["kind"] == "mic" && t["set"] == true),
            "things": things.iter().filter(|t| t["kind"] != "mic" && t["kind"] != "sign").map(|t| t["name"].clone()).collect::<Vec<_>>(),
            "making": cable.and_then(|c| c.making), "newer": cable.and_then(newer),
            "blinking": n["node"].as_i64().is_some_and(|k| m.blinking.contains(&(k as i32))) || cable.is_some_and(|c| c.blinking),
            "version": cable.and_then(|c| c.version.clone()).or_else(|| known.and_then(|k| k.version).map(|v| format!("{}.{}.{}", v >> 16, v >> 8 & 255, v & 255))),
            "plugged": cable.is_some(), "busy": cable.is_some_and(|c| c.busy),
            "note": cable.and_then(|c| c.note.as_ref()).map(|(good, t)| json!({"good": good, "text": t}))})
    }).collect();
    // What may need somebody comes first; within that, the home's own order.
    let mut nodes = nodes;
    nodes.sort_by_key(|n| match n["is"].as_str() {
        _ if n["old"] == true || n["back"] == true => 0,
        Some("away") => 0,
        Some("silent") => 1,
        _ => 2,
    });
    // The HID-Fis that could join: offered where Minis are, and first of all when none has joined yet.
    let boards: Vec<Value> = m
        .boards
        .iter()
        .map(|b| {
            let name = v.boards.iter().find(|x| x.mac == b.mac).map_or_else(
                || format!("HID-Fi {}", short_mac(&b.mac)),
                crate::service::board_label,
            );
            json!({"mac": b.mac, "name": name, "busy": b.busy, "ask": b.ask, "forgot": b.forgot,
                "note": b.note.as_ref().map(|(good, t)| json!({"good": good, "text": t}))})
        })
        .collect();
    // The home's own HID-Fis: a Mini works with whichever of them reaches it
    let cores: Vec<String> = m.list["cores"]
        .as_array()
        .unwrap_or(&none)
        .iter()
        .filter_map(|c| u64::from_str_radix(&c["mac"].as_str()?.replace(':', ""), 16).ok())
        .map(via)
        .collect();
    json!({"boards": boards, "ready": ready, "cores": cores,
        // This computer has no home, and a HID-Fi it knows has one: the home can be opened here
        "home": m.home, "elsewhere": if m.home { vec![] } else { v.boards.iter().filter(|b| b.wifi.as_ref().is_some_and(|w| w.minis.is_some())).map(crate::service::board_label).collect::<Vec<_>>() },
        "saved": m.saved.as_ref().map(|(path, code)| json!({"path": path, "code": code})),
        "not_opened": m.not_opened, "replaces": crate::minis::REPLACES,

        "hidden": m.hidden, "old": m.old, "program": m.program, "news": m.news,
        "update": m.update.as_ref().map(|u| json!({"percent": u.percent, "done": u.done, "of": u.of,
            "gave_up": u.gave_up.iter().filter_map(|n| m.list["nodes"].as_array()?.iter().find(|x| x["node"] == *n)?["name"].as_str().map(str::to_string)).collect::<Vec<_>>()})),
        "asks": m.needs_ok(),
        "tasks": if nodes.is_empty() { None } else { m.tasks }, "waiting": m.waiting && !nodes.is_empty(), "damaged": m.damaged, "cables": cables, "nodes": nodes,
        "said": {"no": m.said.no, "good": m.said.good, "text": m.said.text}})
}

/// Where this app's program is, as another app has to start it. An AppImage runs from a folder that is gone afterwards.
pub fn this_program() -> String {
    std::env::var("APPIMAGE")
        .ok()
        .or_else(|| Some(std::env::current_exe().ok()?.to_string_lossy().into_owned()))
        .unwrap_or_default()
}

/// The switch for other AI apps, and while it is on the texts that connect one.
pub fn other_ai(program: Option<&str>) -> Value {
    let Some(program) = program else {
        return json!({"on": false});
    };
    let config = json!({"mcpServers": {"hidfi": {"command": program, "args": ["--mcp"]}}});
    json!({"on": true,
    "text": "Other AI apps can use this computer through HID-Fi. They can read files and open things at once; anything that changes something asks you first.",
    "copies": [
        {"label": "Copy the setup for Cursor or Claude Desktop", "said": "Copied. Paste it into the app's MCP settings, then restart that app",
         "text": serde_json::to_string_pretty(&config).unwrap_or_default()},
        {"label": "Copy the command for Claude Code", "said": "Copied. Paste it into a terminal",
         "text": format!("claude mcp add --scope user hidfi -- {} --mcp", quoted(program))},
    ]})
}

/// For the person's shell: a path with spaces is one word.
fn quoted(p: &str) -> String {
    if cfg!(windows) {
        format!("\"{p}\"")
    } else {
        format!("'{}'", p.replace('\'', "'\\''"))
    }
}

/// What "Check for updates" found - always something, also when there is nothing to update (it used to end in
/// silence, which reads as a button that does not work).
fn check_answer(v: &View) -> Option<Value> {
    if !v.updates.answered {
        return None;
    }
    if let Some(p) = &v.updates.problem {
        return Some(json!({"tone": "warn",
            "text": format!("Could not check for updates: {p}. Check this computer's internet connection, then try again.")}));
    }
    let names = |want: &dyn Fn(&BoardView) -> bool| {
        v.boards
            .iter()
            .filter(|b| want(b))
            .map(crate::service::board_label)
            .collect::<Vec<_>>()
    };
    let list = |n: &[String]| match n {
        [one] => one.clone(),
        [a, b] => format!("{a} and {b}"),
        more => format!("{} boards", more.len()),
    };
    let offer = |b: &BoardView| v.updates.board(&b.mac).map(|u| &u.offer);
    let mut say = Vec::new();
    let mut tone = "ok";
    match &v.updates.companion {
        CompUpd::Available { to, .. } | CompUpd::Downloading { to } | CompUpd::Ready { to, .. } => {
            tone = "info";
            say.push(format!("HID-Fi Companion {to} is available"));
        }
        _ => say.push(format!(
            "HID-Fi Companion {} is up to date",
            crate::handover::VERSION
        )),
    }
    let newer = names(&|b| matches!(offer(b), Some(Offer::Board { .. })));
    if !newer.is_empty() {
        tone = "info";
        let to = v.updates.latest.as_deref().unwrap_or("the new version");
        say.push(format!("{} can update to {to}", list(&newer)));
    }
    let same = names(&|b| matches!(offer(b), Some(Offer::UpToDate)));
    if !same.is_empty() {
        let verb = if same.len() == 1 { "is" } else { "are" };
        say.push(format!("{} {verb} up to date", list(&same)));
    }
    let silent = names(&|b| matches!(offer(b), None | Some(Offer::Unknown)));
    if !silent.is_empty() {
        say.push(format!("{} did not answer", list(&silent)));
    }
    Some(json!({"tone": tone, "text": format!("{}.", say.join(". "))}))
}

/// The update, as a panel in its card: what, how big, what is new, how far,
/// and its buttons. None when there is nothing to say.
fn update_panel(u: &BoardUpd, lines: &[String], actions: Vec<Value>) -> Option<Value> {
    let (title, tone, progress) = badge(u)?;
    let mut sub = None;
    let mut text: Vec<String> = Vec::new();
    match (&u.job, &u.offer, &u.resumable) {
        (
            Job::Idle | Job::Stopped,
            Offer::Board {
                size,
                changes,
                over_air,
                cable_once,
                ..
            },
            None,
        ) => {
            let from = u.firmware.as_deref().map(fw).unwrap_or_default();
            sub = Some(format!(
                "{}{} \u{b7} {}",
                if from.is_empty() {
                    String::new()
                } else {
                    format!("from {from} \u{b7} ")
                },
                mb(*size),
                if *over_air {
                    "over WiFi"
                } else if *cable_once {
                    "by cable, once"
                } else {
                    "by cable"
                }
            ));
            if let Some((_, c)) = changes.first() {
                let first = hidfi_core::ota::plain_summary(c);
                if !first.is_empty() {
                    text.push(first);
                }
            }
            if *cable_once {
                text.push("After this one cable update it updates over WiFi.".into());
            }
        }
        (Job::Downloading { paused: true, .. }, ..) => {
            text.push("Paused while you use the board: it carries on when you stop.".into())
        }
        (Job::Downloading { .. }, ..) => {
            text.push("Typing and the pointer stay as quick as ever meanwhile.".into())
        }
        (Job::Checking, ..) => text.push("The board is reading the signed release.".into()),
        (Job::Ready, ..) => {
            text.push("HID-Fi restarts into it once nobody has used it for 5 seconds.".into())
        }
        (Job::Restarting, ..) => text.push("Keep it plugged in.".into()),
        (Job::Verifying, ..) => text
            .push("The new firmware proves itself (about a minute) - keep it plugged in.".into()),
        (Job::Cable { step, .. }, ..) => text.push(format!("{step} - keep both cables in.")),
        (Job::Done { .. }, ..) => {}
        // What happened; the button under it is the way forward.
        (Job::Failed { why }, ..) => {
            let mut c = why.chars();
            let first = c.next().map(|f| f.to_uppercase().to_string());
            text.push(format!(
                "{}{}. Nothing was changed: it still runs the version it had.",
                first.unwrap_or_default(),
                c.as_str()
            ))
        }
        (Job::RolledBack, ..) => text.extend(lines.first().map(|l| format!("{l}."))),
        (Job::Lost { bytes, total }, ..) => text.push(format!(
            "It stopped answering at {}% of the update. Is it plugged in, and on your WiFi? It still has the version it had.",
            (bytes * 100).checked_div(*total).unwrap_or(0).min(100)
        )),
        _ => text.extend(lines.iter().cloned()),
    }
    Some(
        json!({"title": title, "tone": tone, "progress": progress, "sub": sub, "text": text, "actions": actions}),
    )
}

fn remembered_card(r: &Remembered, add: &mut impl FnMut(String, Action)) -> Value {
    let name = format!("HID-Fi {}", short_mac(&r.mac));
    let a = Action::Forget(Some(r.mac.clone()));
    let id = id_of(&a);
    add(id.clone(), a.clone());
    // What the board says of its own USB, when it could be asked (service::usb_from_status).
    let (label, line) = match r.usb {
        Some(false) => (
            "No data on its USB",
            "On and on the network, but no computer gets data from its USB port. Plugged in by its COM port \
             only? That one powers and updates the board - plug in its other USB-C port (marked USB). If the \
             USB port is plugged in here, the cable may only charge - try another cable, or another port.",
        ),
        Some(true) => (
            "On another computer",
            "Paired with this computer, and in use on another computer's USB now. Plug it in here to share \
             this screen through it.",
        ),
        None => ("Not plugged in", "Paired with this computer. Plug it in here to share this screen through it."),
    };
    json!({
        "mac": r.mac, "name": name, "state": "away", "label": label,
        "line": line,
        "notes": [], "update_notes": [], "code": null, "url": null,
        "ip": r.url.as_deref().map(host), "firmware": null, "badge": null, "latency": null,
        "viewers": 0, "here": false, "paired": true,
        "actions": [button(id, "Forget pairing", &a, false, Some(&name))], "update": null, "forget": null,
        "details": [
            ["MAC", colons(&r.mac), true],
            ["Last address", r.url.as_deref().map(host).unwrap_or_else(|| "-".into()), r.url.is_some()],
            ["Pairing", "Paired with this computer", false],
            ["Plugged into", "Not this computer", false],
        ],
    })
}

pub mod samples;

/// HID-Fi Pocket as the window shows it. Minutes left, rounded up: what a person reads ("10 more minutes").
pub fn pocket_json(p: Option<&crate::service::PocketView>) -> Value {
    use crate::service::PocketView;
    match p {
        None => Value::Null,
        Some(PocketView::Preparing) => json!({"state": "preparing"}),
        Some(PocketView::Failed(why)) => json!({"state": "failed", "why": why}),
        Some(PocketView::Ready {
            url,
            until,
            boards,
            shortcut,
            ai,
        }) => {
            let left = until
                .saturating_duration_since(std::time::Instant::now())
                .as_secs();
            if left == 0 {
                return json!({"state": "ran-out"});
            }
            json!({
                "state": "ready", "url": url,
                "qr": crate::pocket::qr_path(url).map(|(size, d)| json!({"size": size, "d": d})), "minutes": left.div_ceil(60), "boards": boards,
                "shortcut": shortcut.is_ok(), "why": shortcut.as_ref().err(), "ai": ai,
            })
        }
    }
}

#[cfg(test)]
mod tests;

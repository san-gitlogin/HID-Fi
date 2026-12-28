//! The real service with a fake USB bus and a test-pattern screen, for the
//! system test (companion/tests/system.py). Test tool only.
//!
//! args: STORE_DIR BOARD_URL BOARD_MAC [BOARD_URL BOARD_MAC ...] - one or more
//! boards plugged into this pretend computer (a computer can have two).
//! stdin: "unplug" / "plug" (every board), "unplug <MAC>" / "plug <MAC>"
//! (one), "pair", "quit", "other-ai on|off"; updates (with HIDFI_RELEASES set): "check",
//! "update <MAC> air|cable", "cancel <MAC>", "restart <MAC>", "get-companion"
//! stdout: one JSON line per change of what the tray would show.

use hidfi_agent::env::{Browse, UsbList};
use hidfi_agent::real::UreqHttp;
use hidfi_companion::service::{self, Cmd, Env};
use hidfi_companion::store::Store;
use hidfi_companion::updates::center::UpdCmd;
use hidfi_core::discovery::UsbDevice;
use hidfi_stream::pattern::FakeDisplays;
use std::io::BufRead;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::Duration;

/// The boards on this pretend USB: (MAC, plugged in).
struct FakeUsb(Vec<(String, Arc<AtomicBool>)>);
impl UsbList for FakeUsb {
    fn list(&self) -> Vec<UsbDevice> {
        self.0
            .iter()
            .filter(|(_, p)| p.load(Ordering::Relaxed))
            .map(|(mac, _)| UsbDevice {
                vid: 0x303a,
                pid: 0x1001,
                serial: Some(mac.clone()),
                bare: false,
            })
            .collect()
    }
}
struct NoBrowse;
impl Browse for NoBrowse {
    fn boards(&self) -> Vec<String> {
        vec![]
    }
}

struct Stderr;
impl log::Log for Stderr {
    fn enabled(&self, m: &log::Metadata) -> bool {
        m.level() <= log::Level::Debug
    }
    fn log(&self, r: &log::Record) {
        if self.enabled(r.metadata()) {
            eprintln!("{} {}: {}", r.level(), r.target(), r.args());
        }
    }
    fn flush(&self) {}
}

fn main() {
    // The service's log on stderr (a test may keep it).
    let _ = log::set_logger(&Stderr).map(|()| log::set_max_level(log::LevelFilter::Debug));
    let a: Vec<String> = std::env::args().collect();
    let store = Store::open(a[1].clone().into()).unwrap();
    let mut st = store.state();
    // HIDFI_TEST_NAME: what the dashboard calls this pretend computer.
    st.name = std::env::var("HIDFI_TEST_NAME").unwrap_or_else(|_| "System Test PC".into());
    let boards: Vec<(String, Arc<AtomicBool>)> = a[2..]
        .chunks(2)
        .map(|c| {
            (
                c[1].replace(':', "").to_uppercase(),
                Arc::new(AtomicBool::new(true)),
            )
        })
        .collect();
    for c in a[2..].chunks(2) {
        let mac = hidfi_core::discovery::Mac::parse(&c[1].replace(':', "")).expect("a MAC");
        store.remember(&mut st, &mac, &c[0]).unwrap();
    }
    store.save_state(&st).unwrap();
    // HIDFI_DISPLAYS=n pretends to have n displays; stdin "unplug-display <id>" pulls one.
    let fake = FakeDisplays::from_env(1280, 720);
    let env = Env {
        usb: Box::new(FakeUsb(boards.clone())),
        http: Box::new(UreqHttp::new(Duration::from_secs(2))),
        usb_probe: None,
        browse: Box::new(NoBrowse),
        source: {
            let f = fake.clone();
            Arc::new(move |d| f.source(d, false))
        },
        displays: {
            let f = fake.clone();
            Arc::new(move || f.list())
        },
        capture_allowed: Arc::new(|| true),
        // HIDFI_RELEASES: a release server of the test's own (the update system tests).
        updates: std::env::var("HIDFI_RELEASES")
            .ok()
            .map(|_| hidfi_companion::updates::center::UpdatesSetup::real()),
        // HIDFI_SOUND=test: a test sound (a tone, a click at every whole second of
        // the shared clock) as this computer's sound and a 44.1 kHz mono
        // microphone; =real: the real capture; unset: no sound offered.
        sound: match std::env::var("HIDFI_SOUND").as_deref() {
            Ok("real") => Some(Arc::new(hidfi_stream::audio_capture)),
            Ok("test") => Some(Arc::new(|i, sink, _ended| {
                let (rate, ch) = match i {
                    hidfi_stream::audio::Input::System => (48_000, 2),
                    hidfi_stream::audio::Input::Microphone => (44_100, 1),
                };
                Ok(hidfi_stream::audio::test_sound(
                    hidfi_stream::epoch(),
                    rate,
                    ch,
                    480,
                    sink,
                ))
            })),
            _ => None,
        },
        probe: Some(hidfi_companion::health::tcp_probe(Duration::from_secs(2))),
        recovery: None,
        minis: None,
        factory: None,
    };
    let h = service::start(store, env);
    let view = h.view.clone();
    std::thread::spawn(move || {
        let mut last = String::new();
        loop {
            let v = view.lock().unwrap().clone();
            // What the window shows of it, in the window's own words.
            let win = hidfi_companion::window::model(&v).json;
            let line = serde_json::json!({
                "board": format!("{:?}", v.board), "session": format!("{:?}", v.session),
                "boards": v.boards.iter().map(|b| serde_json::json!({
                    "mac": b.mac, "board": format!("{:?}", b.board), "session": format!("{:?}", b.session),
                })).collect::<Vec<_>>(),
                "watching": v.watching, "port": v.port, "problem": v.problem,
                "answer": win["updates"]["answer"]["text"],
                "cards": win["boards"].as_array().map(|b| b.iter().map(|c| serde_json::json!({
                    "mac": c["mac"], "update": c["update"],
                })).collect::<Vec<_>>()),
                "updates": {
                    "latest": v.updates.latest, "problem": v.updates.problem,
                    "companion": format!("{:?}", v.updates.companion),
                    "boards": v.updates.boards.iter().map(|b| serde_json::json!({
                        "mac": b.mac, "firmware": b.firmware, "offer": format!("{:?}", b.offer),
                        "job": format!("{:?}", b.job), "resumable": b.resumable,
                    })).collect::<Vec<_>>(),
                },
            })
            .to_string();
            if line != last {
                println!("{line}");
                last = line;
            }
            std::thread::sleep(Duration::from_millis(50));
        }
    });
    for line in std::io::stdin().lock().lines() {
        let line = line.unwrap_or_default();
        if let Some(id) = line
            .trim()
            .strip_prefix("unplug-display ")
            .and_then(|s| s.parse().ok())
        {
            fake.unplug(id);
            continue;
        }
        let set = |mac: Option<&str>, on: bool| {
            for (m, p) in &boards {
                if mac.is_none_or(|x| x.replace(':', "").eq_ignore_ascii_case(m)) {
                    p.store(on, Ordering::Relaxed);
                }
            }
        };
        if let Some(m) = line.trim().strip_prefix("unplug ") {
            set(Some(m), false);
            continue;
        }
        if let Some(m) = line.trim().strip_prefix("plug ") {
            set(Some(m), true);
            continue;
        }
        let words: Vec<&str> = line.split_whitespace().collect();
        let upd = |c: UpdCmd| {
            let _ = h.tx.send(Cmd::Update(c));
        };
        let mac = |w: &str| w.replace(':', "").to_uppercase();
        match words.as_slice() {
            ["other-ai", how] => {
                let _ = h.tx.send(Cmd::OtherAi(*how == "on"));
                continue;
            }
            ["check"] => {
                upd(UpdCmd::CheckNow);
                continue;
            }
            ["update", m, how] => {
                upd(UpdCmd::Update {
                    mac: mac(m),
                    cable: *how == "cable",
                });
                continue;
            }
            ["cancel", m] => {
                upd(UpdCmd::Cancel(mac(m)));
                continue;
            }
            ["restart", m] => {
                upd(UpdCmd::RestartNow(mac(m)));
                continue;
            }
            ["get-companion"] => {
                upd(UpdCmd::GetCompanion);
                continue;
            }
            _ => {}
        }
        match line.trim() {
            "unplug" => set(None, false),
            "plug" => set(None, true),
            "pair" => {
                let _ = h.tx.send(Cmd::PairAgain(None));
            }
            "quit" | "" => {
                let _ = h.tx.send(Cmd::Quit);
                std::thread::sleep(Duration::from_millis(200));
                return;
            }
            _ => {}
        }
    }
}

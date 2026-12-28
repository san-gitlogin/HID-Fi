//! The real service against the real board: real USB listing, real network,
//! real mDNS - only the screen is a test pattern (so no Screen Recording
//! permission is needed). For companion/tests/hardware.py. Test tool only.
//!
//! args: STORE_DIR        stdout: one JSON line per change; stdin: "quit",
//! "bring <MAC>" / "bring-force <MAC>" (D-14, as the card's button does)
//! HIDFI_ONLY_BOARD=<MAC>: see only that board on USB. The service serves every
//! board plugged in, as the app does; with the owner's board plugged in too, a test
//! would otherwise ask that board to pair (2026-11-05: load_all.py did, once).

use hidfi_agent::env::UsbList;
use hidfi_agent::real::{MdnsBrowse, NusbList, UreqHttp};
use hidfi_companion::service::{self, Cmd, Env};
use hidfi_companion::store::Store;
use hidfi_core::discovery::UsbDevice;
use hidfi_stream::pattern::FakeDisplays;
use std::io::BufRead;
use std::sync::Arc;
use std::time::Duration;

/// The real listing with every other Espressif board left out.
struct OnlyBoard(String);

impl UsbList for OnlyBoard {
    fn list(&self) -> Vec<UsbDevice> {
        let mine = |d: &UsbDevice| {
            d.serial
                .as_deref()
                .is_some_and(|s| s.replace(':', "").eq_ignore_ascii_case(&self.0))
        };
        NusbList
            .list()
            .into_iter()
            .filter(|d| d.vid != 0x303A || mine(d))
            .collect()
    }
    fn recovery_macs(&self) -> Vec<hidfi_core::discovery::Mac> {
        NusbList
            .recovery_macs()
            .into_iter()
            .filter(|m| m.hex().eq_ignore_ascii_case(&self.0))
            .collect()
    }
}

/// This computer's real cables, or none (HIDFI_HW_NO_CABLES=1: a second computer, far from the first one's), and a
/// Downloads folder that is the test's own.
struct Here(std::path::PathBuf);
impl hidfi_companion::minis::Cables for Here {
    fn list(&self) -> Vec<hidfi_companion::minis::Chip> {
        if std::env::var_os("HIDFI_HW_NO_CABLES").is_some() {
            return Vec::new();
        }
        hidfi_companion::minis::RealCables.list()
    }
    fn open(&self, path: &str) -> Result<Box<dyn hidfi_flash::port::Port + Send>, String> {
        hidfi_companion::minis::RealCables.open(path)
    }
    fn downloads(&self) -> Option<std::path::PathBuf> {
        Some(self.0.clone())
    }
    fn program(&self) -> Option<hidfi_companion::minis::Program> {
        hidfi_companion::minis::RealCables.program()
    }
}

/// What the app would write to its log file, on stderr.
struct Say;
impl log::Log for Say {
    fn enabled(&self, m: &log::Metadata) -> bool {
        m.target().starts_with("hidfi")
    }
    fn log(&self, r: &log::Record) {
        if self.enabled(r.metadata()) {
            eprintln!(
                "LOG {:?} {}",
                std::time::SystemTime::now()
                    .duration_since(std::time::UNIX_EPOCH)
                    .map(|t| t.as_millis() % 1_000_000)
                    .unwrap_or(0),
                r.args()
            );
        }
    }
    fn flush(&self) {}
}

fn main() {
    // The AI starts this program again as its hands, as it does with the app itself.
    if std::env::args().nth(1).as_deref() == Some("--hands") {
        hidfi_stream::task::hands();
        return;
    }
    let _ = log::set_logger(&Say).map(|()| log::set_max_level(log::LevelFilter::Debug));
    let a: Vec<String> = std::env::args().collect();
    let store = Store::open(a[1].clone().into()).unwrap();
    let mut st = store.state();
    // HIDFI_KEEP_NAME: run as an existing install (a copy of its folder) without
    // renaming that computer on the board.
    if std::env::var_os("HIDFI_KEEP_NAME").is_none() {
        st.name = "HID-Fi hardware test".into();
    }
    store.save_state(&st).unwrap();
    // HIDFI_DISPLAYS=n pretends to have n displays; stdin "unplug-display <id>" pulls one.
    let fake = FakeDisplays::from_env(1280, 720);
    let env = Env {
        usb: match std::env::var("HIDFI_ONLY_BOARD") {
            Ok(m) => Box::new(OnlyBoard(m.replace(':', ""))),
            Err(_) => Box::new(NusbList),
        },
        http: Box::new(UreqHttp::new(Duration::from_secs(7))),
        usb_probe: Some(std::sync::Arc::new(UreqHttp::new(Duration::from_secs(3)))),
        browse: Box::new(MdnsBrowse::start()),
        source: {
            let f = fake.clone();
            Arc::new(move |d| f.source(d, false))
        },
        displays: {
            let f = fake.clone();
            Arc::new(move || f.list())
        },
        capture_allowed: Arc::new(|| true),
        updates: None,
        sound: None,
        probe: Some(hidfi_companion::health::tcp_probe(Duration::from_secs(2))),
        recovery: None,
        // HIDFI_HW_MINIS=1: the Minis on this computer's real cables; stdin takes the window's own "mini:{...}".
        minis: std::env::var_os("HIDFI_HW_MINIS").map(|_| {
            Box::new(Here(a[1].clone().into())) as Box<dyn hidfi_companion::minis::Cables>
        }),
        // HIDFI_HW_FACTORY=1: the real factory reset (docs/FACTORY_RESET.md) - stdin
        // "factory-reset <MAC>" starts it, as the window's countdown does.
        factory: std::env::var_os("HIDFI_HW_FACTORY").map(|_| {
            (
                Box::new(hidfi_companion::factory::RealNet::default())
                    as Box<dyn hidfi_companion::factory::Net>,
                Box::new(hidfi_companion::recovery::RealPorts)
                    as Box<dyn hidfi_companion::recovery::Ports>,
            )
        }),
    };
    let h = service::start(store, env);
    let view = h.view.clone();
    std::thread::spawn(move || {
        let mut last = String::new();
        loop {
            let v = view.lock().unwrap().clone();
            let line = serde_json::json!({
                "board": format!("{:?}", v.board), "session": format!("{:?}", v.session),
                "watching": v.watching, "port": v.port, "problem": v.problem,
                // D-14: each board's networks, what "bring" did, and the card's words
                "boards": v.boards.iter().map(|b| serde_json::json!({
                    "mac": b.mac, "board": format!("{:?}", b.board), "session": format!("{:?}", b.session),
                    "net": b.net, "bring": b.bring, "last_net": b.last_net,
                    "lines": hidfi_companion::menu::card_lines(&v, &b.mac)})).collect::<Vec<_>>(),
                // D-33: paired boards not on this USB - where they answered and what they say of their USB
                "remembered": v.remembered.iter().map(|r| serde_json::json!({
                    "mac": r.mac, "url": r.url, "usb": r.usb})).collect::<Vec<_>>(),
                "com_only": v.com_only,
                "minis": {"home": v.minis.home, "saved": v.minis.saved, "not_opened": v.minis.not_opened, "list": v.minis.list, "there": v.minis.there.iter().map(|(n, k)| serde_json::json!({"node": n, "seen": format!("{:?}", k.seen), "mic": k.mic})).collect::<Vec<_>>(), "said": v.minis.said.text, "old": v.minis.old, "update": v.minis.update.as_ref().map(|u| serde_json::json!({"percent": u.percent, "done": u.done, "of": u.of, "gave_up": u.gave_up})),
                    "cables": v.minis.cables.iter().map(|c| serde_json::json!({"mac": c.mac, "is": format!("{:?}", c.is), "busy": c.busy, "note": c.note, "making": c.making, "version": c.version})).collect::<Vec<_>>(),
                    "boards": v.minis.boards.iter().map(|b| serde_json::json!({"mac": b.mac, "busy": b.busy, "ask": b.ask, "note": b.note})).collect::<Vec<_>>()},
                "factory": v.factory.iter().map(|r| serde_json::json!({
                    "mac": r.mac, "path": r.path.as_str(), "result": r.result, "note": r.note,
                    "steps": r.steps.iter().map(|(_, s)| s.as_str()).collect::<Vec<_>>()})).collect::<Vec<_>>(),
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
        if let Some(d) = line
            .as_deref()
            .ok()
            .and_then(|l| hidfi_companion::minis::parse_msg(l.trim()))
        {
            if let Some(w) = &h.minis {
                w.act(d, |_| ());
            }
            continue;
        }
        if let Ok(Some(mac)) = line
            .as_deref()
            .map(|l| l.trim().strip_prefix("factory-reset "))
        {
            let _ = h.tx.send(Cmd::FactoryReset(mac.trim().to_string()));
            continue;
        }
        if let Ok(l) = line.as_deref() {
            let l = l.trim();
            if let Some(mac) = l.strip_prefix("bring-force ") {
                let _ = h.tx.send(Cmd::BringHere {
                    mac: mac.trim().to_string(),
                    force: true,
                });
                continue;
            }
            if let Some(mac) = l.strip_prefix("bring ") {
                let _ = h.tx.send(Cmd::BringHere {
                    mac: mac.trim().to_string(),
                    force: false,
                });
                continue;
            }
        }
        if matches!(line.as_deref().map(str::trim), Ok("quit") | Ok("") | Err(_)) {
            let _ = h.tx.send(Cmd::Quit);
            std::thread::sleep(Duration::from_millis(300));
            return;
        }
    }
}

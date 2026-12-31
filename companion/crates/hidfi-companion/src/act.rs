//! What a tray or window action does - the same on every OS.

use hidfi_companion::menu::Action;
use hidfi_companion::opener::{self, Opener};
use hidfi_companion::service::{BoardState, Cmd, Handle};
use std::sync::OnceLock;

pub fn open(target: &str) {
    let r = if cfg!(target_os = "macos") {
        std::process::Command::new("open").arg(target).spawn()
    } else if cfg!(windows) {
        std::process::Command::new("cmd")
            .args(["/C", "start", "", target])
            .spawn()
    } else {
        std::process::Command::new("xdg-open").arg(target).spawn()
    };
    if let Err(e) = r {
        log::warn!("could not open {target}: {e}");
    }
}

/// Puts `text` on the clipboard (the window's copy buttons): the system's own
/// tool, fed on stdin - nothing is parsed by a shell.
#[cfg_attr(target_os = "linux", allow(dead_code))]
pub fn copy(text: &str) {
    use std::io::Write;
    let tool = if cfg!(target_os = "macos") {
        "pbcopy"
    } else {
        "clip"
    };
    let r = std::process::Command::new(tool)
        .stdin(std::process::Stdio::piped())
        .spawn()
        .and_then(|mut c| {
            if let Some(mut s) = c.stdin.take() {
                s.write_all(text.as_bytes())?;
            }
            c.wait().map(|_| ())
        });
    if let Err(e) = r {
        log::warn!("could not copy: {e}");
    }
}

#[cfg_attr(not(target_os = "macos"), allow(dead_code))]
const SCREEN_RECORDING_SETTINGS: &str =
    "x-apple.systempreferences:com.apple.preference.security?Privacy_ScreenCapture";

fn network_settings() {
    if cfg!(target_os = "macos") {
        open("x-apple.systempreferences:com.apple.preference.security?Privacy_LocalNetwork");
    } else if cfg!(windows) {
        open("ms-settings:network-status");
    }
}

/// The dashboard, through this app's own page on 127.0.0.1 (see opener.rs):
/// it tries the board's name and address from the browser, and says what to
/// switch on when the browser is kept off the network.
/// This app's loopback page server, started once (None if it could not start).
pub fn opener() -> Option<&'static Opener> {
    static OPENER: OnceLock<Option<Opener>> = OnceLock::new();
    OPENER
        .get_or_init(|| match Opener::start(Box::new(network_settings)) {
            Ok(o) => Some(o),
            Err(e) => {
                log::warn!("could not start the dashboard opener: {e}");
                None
            }
        })
        .as_ref()
}

/// The MAC whose `.local` name the dashboard opener may try for the board at `url`. D-33 (test
/// plan 4.3): a board known to be on another network than this computer cannot be reached by
/// that name (mDNS stops at a router), so only its address is offered.
fn local_name_for(boards: &[hidfi_companion::service::BoardView], url: &str) -> Option<String> {
    boards
        .iter()
        .find(|b| matches!(&b.board, BoardState::Found { url: f, .. } if f == url))
        .filter(|b| b.net.as_ref().is_none_or(|n| n.here))
        .map(|b| b.mac.clone())
}

fn open_dashboard(handle: &Handle, url: &str) {
    let o = opener();
    let mac = local_name_for(
        &handle.view.lock().unwrap_or_else(|e| e.into_inner()).boards,
        url,
    );
    match o {
        Some(o) => open(&o.page_for(
            opener::candidates(url, mac.as_deref()),
            hidfi_companion::browser::default_browser(),
        )),
        None => open(&format!("{url}/#screen")),
    }
}

pub fn run(handle: &Handle, a: Action) {
    match a {
        Action::OpenDashboard(u) => open_dashboard(handle, &u),
        Action::AllowScreenRecording => {
            #[cfg(target_os = "macos")]
            {
                hidfi_stream::sck::ask();
                open(SCREEN_RECORDING_SETTINGS);
            }
        }
        Action::OpenNetworkSettings => network_settings(),
        Action::PairAgain(mac) => {
            let _ = handle.tx.send(Cmd::PairAgain(mac));
        }
        Action::Forget(mac) => {
            let _ = handle.tx.send(Cmd::Forget(mac));
        }
        Action::Update(c) => {
            let _ = handle.tx.send(Cmd::Update(c));
        }
        Action::Sound { system, mic } => {
            let _ = handle.tx.send(Cmd::Sound { system, mic });
        }
        Action::OtherAi(on) => {
            let _ = handle.tx.send(Cmd::OtherAi(on));
        }
        Action::Blink { mac, on } => {
            let _ = handle.tx.send(Cmd::Blink { mac, on });
        }
        Action::FactoryReset(mac) => {
            let _ = handle.tx.send(Cmd::FactoryReset(mac));
        }
        Action::FactoryClear(mac) => {
            let _ = handle.tx.send(Cmd::FactoryClear(mac));
        }
        Action::BringHere { mac, force } => {
            let _ = handle.tx.send(Cmd::BringHere { mac, force });
        }
        Action::AllowMicrophone => {
            #[cfg(target_os = "macos")]
            open("x-apple.systempreferences:com.apple.preference.security?Privacy_Microphone");
            #[cfg(windows)]
            open("ms-settings:privacy-microphone");
        }
    }
}

#[cfg(test)]
mod local_name_tests {
    use super::local_name_for;
    use hidfi_agent::session::Status;
    use hidfi_companion::service::{BoardState, BoardView};

    fn board(here: Option<bool>) -> BoardView {
        let mut b = BoardView::new(
            "68EE8F4C39EC",
            BoardState::Found {
                url: "http://192.168.1.104".into(),
                firmware: "hid_fi_v4.7.1".into(),
            },
            Status::Online,
        );
        b.net = here.map(|h| {
            serde_json::from_value(serde_json::json!({"board": "ARVISANTU_EXT", "here": h}))
                .unwrap()
        });
        b
    }

    #[test]
    fn the_local_name_is_offered_only_when_it_can_resolve() {
        let u = "http://192.168.1.104";
        assert_eq!(
            local_name_for(&[board(Some(true))], u).as_deref(),
            Some("68EE8F4C39EC")
        );
        assert_eq!(
            local_name_for(&[board(None)], u).as_deref(),
            Some("68EE8F4C39EC"),
            "not known: try it"
        );
        // the owner's hometown: the board behind the extender's router, the Mac on the main one
        assert_eq!(local_name_for(&[board(Some(false))], u), None);
    }
}

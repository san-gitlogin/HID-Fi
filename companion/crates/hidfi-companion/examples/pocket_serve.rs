//! Serves a HID-Fi Pocket setup page as the app does, for a phone test:
//!   cargo run --example pocket_serve -- "<computer>" <ai or -> <MAC>=<label> [<MAC>=<label> ...]
//! Prints the address; serves for 10 minutes. Firmware is read from each board's status when it answers.
use hidfi_companion::pocket::*;
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

fn main() {
    let a: Vec<String> = std::env::args().skip(1).collect();
    let boards = a[2..]
        .iter()
        .map(|x| {
            let (mac, label) = x.split_once('=').unwrap();
            PocketBoard {
                mac: mac.to_uppercase(),
                label: label.into(),
                host: host_of(mac),
                ip: String::new(),
                firmware: String::new(),
            }
        })
        .collect();
    let setup = Setup {
        boards,
        computer: a[0].clone(),
        ai: (a[1] != "-").then(|| a[1].clone()),
    };
    let t0 = Instant::now();
    let shortcut = sign(&shortcut_xml(&setup));
    eprintln!(
        "signed in {:?}: {}",
        t0.elapsed(),
        shortcut
            .as_ref()
            .map(|b| format!("{} bytes", b.len()))
            .unwrap_or_else(|e| e.clone())
    );
    let token = new_token();
    let shared = Arc::new(Mutex::new(Some(Offer {
        token: token.clone(),
        until: Instant::now() + LIFETIME,
        setup,
        shortcut,
    })));
    let port = serve(shared.clone()).unwrap();
    println!("/p/{token}/ on port {port}");
    while shared.lock().unwrap().is_some() {
        std::thread::sleep(Duration::from_secs(1));
    }
}

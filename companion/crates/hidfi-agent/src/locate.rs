//! Finding the board plugged into this computer.
//!
//! The USB side gives the board's MAC (its USB serial number). From the MAC the
//! board's own network name follows: `esp-hid-` + the last three bytes in
//! lowercase hex (`startMdns()` in the firmware). That name, the address that
//! worked last time, and whatever mDNS has seen are all asked for `/api/status`,
//! and the MAC each one reports decides - see `hidfi_core::discovery`.

use crate::env::{Browse, Http, UsbList};
use hidfi_core::discovery::{self, Mac, NetBoard, Selection};
use serde::Deserialize;

#[derive(Deserialize)]
struct StatusReply {
    mac: Option<String>,
    firmware: Option<String>,
    wifi_ip: Option<String>,
}

/// The `.local` name the firmware gives itself.
pub fn mdns_url(mac: &Mac) -> String {
    format!(
        "http://esp-hid-{:02x}{:02x}{:02x}.local",
        mac.0[3], mac.0[4], mac.0[5]
    )
}

/// How many addresses are asked at once when a sweep or the ARP table offers many.
pub const PROBE_AT_ONCE: usize = 32;

/// Asks every address what board it is, [`PROBE_AT_ONCE`] at a time, answers in the order
/// given. A sweep of a busy network (printers, cameras, NAS - anything with port 80) asked
/// one by one, each up to the HTTP timeout, held the whole discovery loop for minutes
/// (simulated 2026-12-16: 300 slow devices, 60 s one by one).
pub fn probe_all(http: &dyn Http, urls: &[String]) -> Vec<(String, Result<NetBoard, String>)> {
    let mut out = Vec::with_capacity(urls.len());
    for chunk in urls.chunks(PROBE_AT_ONCE) {
        let got: Vec<_> = std::thread::scope(|s| {
            let hs: Vec<_> = chunk
                .iter()
                .map(|u| s.spawn(move || (u.clone(), probe_why(http, u))))
                .collect();
            hs.into_iter()
                .map(|h| {
                    h.join()
                        .unwrap_or_else(|_| (String::new(), Err("probe panicked".into())))
                })
                .collect()
        });
        out.extend(got);
    }
    out
}

/// Asks one address what board it is. `None` for anything that is not a
/// HID-Fi board answering sensibly.
pub fn probe(http: &dyn Http, base: &str) -> Option<NetBoard> {
    probe_why(http, base).ok()
}

/// As [`probe`], saying why not: for the log, when a board on USB cannot be
/// reached (a network the computer is not on, a firewall, macOS refusing the
/// app local network access).
pub fn probe_why(http: &dyn Http, base: &str) -> Result<NetBoard, String> {
    let (code, body) = http
        .get(&format!("{base}/api/status"))
        .map_err(|e| format!("{e:?}"))?;
    if code != 200 {
        return Err(format!("HTTP {code}"));
    }
    probe_parse(base, &body).ok_or_else(|| "not a HID-Fi status reply".into())
}

fn probe_parse(base: &str, body: &str) -> Option<NetBoard> {
    let s: StatusReply = serde_json::from_str(body).ok()?;
    let firmware = s.firmware?;
    if !firmware.starts_with("hid_fi_v") {
        return None;
    }
    // Found by its .local name: talk to its address from now on. macOS asks
    // for an IPv6 address too, the board's mDNS answers only IPv4, and every
    // lookup by name then waits 5 s for nothing (measured on a v3.11 board).
    // The name stays the way back if the address changes.
    let url = match s
        .wifi_ip
        .as_deref()
        .and_then(|ip| ip.parse::<std::net::Ipv4Addr>().ok())
    {
        Some(ip) if is_local_name(base) && !ip.is_unspecified() => format!("http://{ip}"),
        _ => base.to_string(),
    };
    Some(NetBoard {
        url,
        mac: Mac::parse(&s.mac?)?,
        firmware,
    })
}

fn is_local_name(base: &str) -> bool {
    let host = base
        .trim_start_matches("http://")
        .split(['/', ':'])
        .next()
        .unwrap_or("");
    host.ends_with(".local")
}

/// Everything worth asking, without duplicates, cheapest guess first.
pub fn candidates(
    usb_macs: &[Mac],
    remembered_url: Option<&str>,
    browsed: &[String],
) -> Vec<String> {
    let mut out: Vec<String> = Vec::new();
    let mut add = |u: String| {
        if !out.contains(&u) {
            out.push(u);
        }
    };
    // Addresses first (instant), the .local name last (a lookup by name can
    // take 5 s on macOS).
    if let Some(u) = remembered_url {
        add(u.to_string());
    }
    for b in browsed {
        add(b.clone());
    }
    for m in usb_macs {
        add(mdns_url(m));
    }
    out
}

pub struct Found {
    pub selection: Selection,
    /// MACs of Espressif devices on this USB, for the tray's diagnostics.
    pub usb: Vec<Mac>,
    /// Addresses tried that did not answer as a board, and why.
    pub misses: Vec<(String, String)>,
}

pub fn find(
    usb: &dyn UsbList,
    http: &dyn Http,
    browse: &dyn Browse,
    remembered: Option<(Mac, &str)>,
) -> Found {
    let devices = usb.list();
    let known: Vec<Mac> = remembered.iter().map(|r| r.0).collect();
    let macs = discovery::usb_macs_knowing(&devices, &known);
    if macs.is_empty() {
        // Nothing of ours on this USB: do not even touch the network.
        return Found {
            selection: Selection::NotPluggedIn { elsewhere: 0 },
            usb: macs,
            misses: Vec::new(),
        };
    }
    let mut seen: Vec<NetBoard> = Vec::new();
    let mut misses = Vec::new();
    for url in candidates(&macs, remembered.map(|r| r.1), &browse.boards()) {
        let b = match probe_why(http, &url) {
            Ok(b) => b,
            Err(why) => {
                misses.push((url, why));
                continue;
            }
        };
        {
            // One board can answer on two addresses (its .local name and an IP).
            // Keep the first, which is the cheaper one to reach next time.
            if !seen.iter().any(|s| s.mac == b.mac) {
                seen.push(b);
            }
        }
    }
    Found {
        selection: discovery::select(&devices, &seen, remembered.map(|r| r.0)),
        usb: macs,
        misses,
    }
}

/// Every HID-Fi plugged into this computer, for an app that serves them all
/// (a computer can have two boards plugged in; each has its own pairing).
#[derive(Debug, Default)]
pub struct FoundAll {
    /// On this USB and answering on the network, by MAC.
    pub here: Vec<NetBoard>,
    /// On this USB but not answering (yet): not on this network, or still
    /// starting. Only MACs that look like a board: any Espressif device.
    pub offline: Vec<Mac>,
    /// Boards seen on the network that are plugged in elsewhere.
    pub elsewhere: usize,
    /// Addresses tried that did not answer as a board, and why.
    pub misses: Vec<(String, String)>,
}

/// Finds every board on this computer's USB. `remembered` are the addresses
/// that worked last time, per board (tried first: no name lookup).
pub fn find_all(
    usb: &dyn UsbList,
    http: &dyn Http,
    browse: &dyn Browse,
    remembered: &[(Mac, String)],
) -> FoundAll {
    find_all_in(usb, http, browse, remembered, &[])
}

/// As [`find_all`], with the subnets each board's heartbeat listed (D-14): a board on
/// this USB that nothing else reached is looked for there, for when it moved to another
/// of its networks and its old address went stale.
pub fn find_all_in(
    usb: &dyn UsbList,
    http: &dyn Http,
    browse: &dyn Browse,
    remembered: &[(Mac, String)],
    subnets: &[(Mac, Vec<String>)],
) -> FoundAll {
    let known: Vec<Mac> = remembered
        .iter()
        .map(|r| r.0)
        .chain(subnets.iter().map(|s| s.0))
        .collect();
    let macs = discovery::usb_macs_knowing(&usb.list(), &known);
    if macs.is_empty() {
        return FoundAll::default();
    }
    let mut seen: Vec<NetBoard> = Vec::new();
    let mut misses = Vec::new();
    let mut tried: Vec<String> = Vec::new();
    let mut ask = |url: &str, seen: &mut Vec<NetBoard>| {
        if tried.iter().any(|t| t == url) {
            return;
        }
        tried.push(url.to_string());
        match probe_why(http, url) {
            Ok(b) if !seen.iter().any(|s| s.mac == b.mac) => seen.push(b),
            Ok(_) => {}
            Err(why) => misses.push((url.to_string(), why)),
        }
    };
    let all_here = |seen: &[NetBoard]| macs.iter().all(|m| seen.iter().any(|b| b.mac == *m));
    // Where each was before, newest first - and no further once it has answered: its old addresses each cost a time-out, and
    // kept a restarted app from its boards for 30 s while phones were sent to the app that had gone (2026-12-24).
    for (m, url) in remembered.iter().filter(|(m, _)| macs.contains(m)) {
        if !seen.iter().any(|b| b.mac == *m) {
            ask(url, &mut seen);
        }
    }
    // Every board of this USB answered: nothing else to look for.
    if !all_here(&seen) {
        for url in candidates(&macs, None, &browse.boards()) {
            ask(&url, &mut seen);
        }
    }
    // D-14: a board on this USB that no address, mDNS or remembered, reached may still
    // be on this computer's own network: ask the OS's ARP table (after a nudge).
    let missing: Vec<Mac> = macs
        .iter()
        .copied()
        .filter(|m| !seen.iter().any(|b| b.mac == *m))
        .collect();
    if !missing.is_empty() {
        for (url, r) in probe_all(http, &browse.neighbours(&missing)) {
            match r {
                Ok(b) if !seen.iter().any(|s| s.mac == b.mac) => seen.push(b),
                Ok(_) => {}
                Err(why) => misses.push((url, why)),
            }
        }
    }
    // Still missing: its saved networks' subnets, swept for port 80 and every answer
    // asked who it is (the MAC decides, as everywhere).
    let missing: Vec<Mac> = macs
        .iter()
        .copied()
        .filter(|m| !seen.iter().any(|b| b.mac == *m))
        .collect();
    // D-34: and, for a new Companion with no saved subnets yet, the /24s next to this
    // computer's own (a home's extender with a subnet of its own) - the MAC still decides.
    let siblings = if missing.is_empty() {
        Vec::new()
    } else {
        browse.siblings()
    };
    let nets: Vec<String> = subnets
        .iter()
        .filter(|(m, _)| missing.contains(m))
        .flat_map(|(_, s)| s.iter().cloned())
        .chain(siblings)
        .fold(Vec::new(), |mut v, s| {
            if !v.contains(&s) {
                v.push(s);
            }
            v
        });
    if !nets.is_empty() {
        for (_, r) in probe_all(http, &browse.sweep(&nets)) {
            if let Ok(b) = r {
                if !seen.iter().any(|s| s.mac == b.mac) {
                    seen.push(b);
                }
            }
        }
    }
    let mut here: Vec<NetBoard> = seen
        .iter()
        .filter(|b| macs.contains(&b.mac))
        .cloned()
        .collect();
    here.sort_by_key(|b| b.mac);
    let offline = macs
        .iter()
        .copied()
        .filter(|m| !here.iter().any(|b| b.mac == *m))
        .collect();
    FoundAll {
        here,
        offline,
        elsewhere: seen.iter().filter(|b| !macs.contains(&b.mac)).count(),
        misses,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::env::NetError;
    use hidfi_core::discovery::UsbDevice;
    use std::collections::HashMap;
    use std::sync::Mutex;
    use std::time::Duration;

    struct FakeUsb(Vec<UsbDevice>);
    impl UsbList for FakeUsb {
        fn list(&self) -> Vec<UsbDevice> {
            self.0.clone()
        }
    }
    struct FakeBrowse(Vec<String>);
    impl Browse for FakeBrowse {
        fn boards(&self) -> Vec<String> {
            self.0.clone()
        }
    }
    #[derive(Default)]
    struct FakeHttp {
        status: HashMap<String, (u16, String)>,
        asked: Mutex<Vec<String>>,
    }
    impl Http for FakeHttp {
        fn get(&self, url: &str) -> Result<(u16, String), NetError> {
            self.asked.lock().unwrap().push(url.to_string());
            self.status
                .get(url)
                .cloned()
                .ok_or(NetError::Unreachable("no".into()))
        }
        fn post_json(&self, _: &str, _: &str) -> Result<(u16, String), NetError> {
            unreachable!()
        }
    }

    const M1: &str = "DCB4D909F7C8";
    fn usb(serial: &str) -> UsbDevice {
        UsbDevice {
            vid: 0x303a,
            pid: 0x1001,
            serial: Some(serial.into()),
            bare: false,
        }
    }
    fn status(mac: &str) -> (u16, String) {
        (
            200,
            format!(r#"{{"status":"ok","firmware":"hid_fi_v3.12","mac":"{mac}"}}"#),
        )
    }

    const M2: &str = "DCB4D9AABBCC";

    /// D-14: mDNS and the remembered address both fail; the ARP table has it.
    struct ArpBrowse(Vec<String>, Mutex<Vec<Vec<Mac>>>);
    impl Browse for ArpBrowse {
        fn boards(&self) -> Vec<String> {
            Vec::new()
        }
        fn neighbours(&self, macs: &[Mac]) -> Vec<String> {
            self.1.lock().unwrap().push(macs.to_vec());
            self.0.clone()
        }
    }

    /// D-14: the board moved to the home's other router; nothing local finds it.
    struct SweepBrowse(Vec<String>, Mutex<Vec<Vec<String>>>);
    impl Browse for SweepBrowse {
        fn boards(&self) -> Vec<String> {
            Vec::new()
        }
        fn sweep(&self, subnets: &[String]) -> Vec<String> {
            self.1.lock().unwrap().push(subnets.to_vec());
            self.0.clone()
        }
    }

    #[test]
    fn a_board_that_moved_to_another_of_its_networks_is_found_in_its_subnets() {
        let mut http = FakeHttp::default();
        http.status.insert(
            "http://192.168.1.3/api/status".into(),
            (200, "<html>router</html>".into()),
        );
        http.status
            .insert("http://192.168.1.11/api/status".into(), status(M1));
        let b = SweepBrowse(
            vec!["http://192.168.1.3".into(), "http://192.168.1.11".into()],
            Mutex::new(vec![]),
        );
        let m = Mac::parse(M1).unwrap();
        let subnets = vec![(
            m,
            vec![
                "192.168.0.0/255.255.255.0".to_string(),
                "192.168.1.0/255.255.255.0".to_string(),
            ],
        )];
        let f = find_all_in(
            &FakeUsb(vec![usb(M1)]),
            &http,
            &b,
            &[(m, "http://192.168.0.184".into())],
            &subnets,
        );
        assert_eq!(f.here.len(), 1);
        assert_eq!(
            f.here[0].url, "http://192.168.1.11",
            "only the address answering as this board"
        );
        assert_eq!(b.1.lock().unwrap().len(), 1);
    }

    /// D-34: a new Companion (no saved subnets) on the home's main router; the board on its
    /// USB is on the extender's own subnet next door.
    struct SiblingBrowse(Vec<String>, Mutex<Vec<Vec<String>>>);
    impl Browse for SiblingBrowse {
        fn boards(&self) -> Vec<String> {
            Vec::new()
        }
        fn siblings(&self) -> Vec<String> {
            vec!["192.168.1.0/255.255.255.0".into()]
        }
        fn sweep(&self, subnets: &[String]) -> Vec<String> {
            self.1.lock().unwrap().push(subnets.to_vec());
            self.0.clone()
        }
    }

    #[test]
    fn a_new_companion_finds_a_board_on_the_subnet_next_door() {
        // seen 2026-12-13: "Not on this computer's WiFi" while the Mac reached the board
        let mut http = FakeHttp::default();
        http.status
            .insert("http://192.168.1.7/api/status".into(), status(M2));
        http.status
            .insert("http://192.168.1.104/api/status".into(), status(M1));
        let b = SiblingBrowse(
            vec!["http://192.168.1.7".into(), "http://192.168.1.104".into()],
            Mutex::new(vec![]),
        );
        let f = find_all_in(&FakeUsb(vec![usb(M1)]), &http, &b, &[], &[]);
        assert_eq!(f.here.len(), 1);
        assert_eq!(
            f.here[0].url, "http://192.168.1.104",
            "only the board on this USB, by its MAC"
        );
        assert_eq!(
            *b.1.lock().unwrap(),
            vec![vec!["192.168.1.0/255.255.255.0".to_string()]]
        );
    }

    #[test]
    fn nothing_next_door_is_looked_in_when_the_board_answered() {
        let mut http = FakeHttp::default();
        http.status
            .insert("http://192.168.0.184/api/status".into(), status(M1));
        let b = SiblingBrowse(vec![], Mutex::new(vec![]));
        let m = Mac::parse(M1).unwrap();
        find_all_in(
            &FakeUsb(vec![usb(M1)]),
            &http,
            &b,
            &[(m, "http://192.168.0.184".into())],
            &[],
        );
        assert!(b.1.lock().unwrap().is_empty());
    }

    /// A busy network: every address is slow to answer, most are not boards, some are other
    /// HID-Fi boards. Simulated with a delay per request.
    struct SlowHttp {
        status: HashMap<String, (u16, String)>,
        delay: Duration,
        asked: Mutex<usize>,
    }
    impl Http for SlowHttp {
        fn get(&self, url: &str) -> Result<(u16, String), NetError> {
            *self.asked.lock().unwrap() += 1;
            std::thread::sleep(self.delay);
            self.status
                .get(url)
                .cloned()
                .ok_or(NetError::Unreachable("timeout".into()))
        }
        fn post_json(&self, _: &str, _: &str) -> Result<(u16, String), NetError> {
            unreachable!()
        }
    }

    #[test]
    fn a_sweep_of_many_busy_subnets_finds_only_this_board_and_does_not_stall() {
        // 20 subnets, 30 devices with port 80 in each: printers (a page), NAS (404), cameras
        // that never answer, two other HID-Fi boards - and this computer's board, last.
        let mut answers = HashMap::new();
        let mut urls = Vec::new();
        for net in 0..20u8 {
            for host in 1..=30u8 {
                let u = format!("http://10.{net}.0.{host}");
                match host % 3 {
                    0 => {
                        answers.insert(
                            format!("{u}/api/status"),
                            (200, "<html>printer</html>".to_string()),
                        );
                    }
                    1 => {
                        answers.insert(format!("{u}/api/status"), (404, String::new()));
                    }
                    _ => {} // never answers
                }
                urls.push(u);
            }
        }
        answers.insert("http://10.3.0.7/api/status".into(), status(M2));
        answers.insert("http://10.9.0.30/api/status".into(), status("DCB4D9001122"));
        answers.insert("http://10.19.0.30/api/status".into(), status(M1));
        let http = SlowHttp {
            status: answers,
            delay: Duration::from_millis(100),
            asked: Mutex::new(0),
        };
        let b = SweepBrowse(urls, Mutex::new(vec![]));
        let m = Mac::parse(M1).unwrap();
        let t = std::time::Instant::now();
        let f = find_all_in(
            &FakeUsb(vec![usb(M1)]),
            &http,
            &b,
            &[],
            &[(
                m,
                (0..20)
                    .map(|n| format!("10.{n}.0.0/255.255.255.0"))
                    .collect(),
            )],
        );
        let took = t.elapsed();
        assert_eq!(f.here.len(), 1, "exactly this computer's board");
        assert_eq!(f.here[0].url, "http://10.19.0.30");
        assert!(
            f.here.iter().all(|h| h.mac == m),
            "another board is never taken for this one"
        );
        // one by one: 600 x 100 ms = 60 s, the whole discovery loop stalled
        assert!(took < Duration::from_secs(6), "the sweep took {took:?}");
        assert!(
            *http.asked.lock().unwrap() >= 600,
            "every candidate was asked"
        );
    }

    #[test]
    fn a_board_found_by_its_old_address_is_never_swept_for() {
        let mut http = FakeHttp::default();
        http.status
            .insert("http://192.168.1.11/api/status".into(), status(M1));
        let b = SweepBrowse(vec![], Mutex::new(vec![]));
        let m = Mac::parse(M1).unwrap();
        let f = find_all_in(
            &FakeUsb(vec![usb(M1)]),
            &http,
            &b,
            &[
                (m, "http://192.168.0.184".into()),
                (m, "http://192.168.1.11".into()),
            ],
            &[(m, vec!["192.168.1.0/255.255.255.0".into()])],
        );
        assert_eq!(
            f.here[0].url, "http://192.168.1.11",
            "its address on the other network, remembered"
        );
        assert!(b.1.lock().unwrap().is_empty());
    }

    #[test]
    fn a_board_mdns_cannot_reach_is_found_through_the_arp_table() {
        // Seen at the owner's home: the remembered address went stale when the board
        // changed network, and mDNS did not reach it.
        let mut http = FakeHttp::default();
        http.status
            .insert("http://192.168.0.184/api/status".into(), status(M1));
        let b = ArpBrowse(vec!["http://192.168.0.184".into()], Mutex::new(vec![]));
        let f = find_all(
            &FakeUsb(vec![usb(M1)]),
            &http,
            &b,
            &[(Mac::parse(M1).unwrap(), "http://192.168.1.11".into())],
        );
        assert_eq!(f.here.len(), 1, "{:?}", f.misses);
        assert_eq!(f.here[0].url, "http://192.168.0.184");
        assert_eq!(
            b.1.lock().unwrap().as_slice(),
            &[vec![Mac::parse(M1).unwrap()]],
            "asked only for the missing board"
        );
    }

    /// Searching the network cost a restarted app 30 s before it told its board where it is.
    #[test]
    fn boards_that_answer_where_they_were_are_not_searched_for() {
        struct Never;
        impl Browse for Never {
            fn boards(&self) -> Vec<String> {
                panic!("nothing is missing: no search")
            }
        }
        let mut http = FakeHttp::default();
        http.status
            .insert("http://10.0.0.2/api/status".into(), status(M1));
        http.status
            .insert("http://10.0.0.3/api/status".into(), status(M2));
        let at = |a: &str, b: &str| {
            [
                (Mac::parse(M1).unwrap(), a.to_string()),
                (Mac::parse(M2).unwrap(), b.to_string()),
            ]
        };
        let two = FakeUsb(vec![usb(M1), usb(M2)]);
        let f = find_all(
            &two,
            &http,
            &Never,
            &at("http://10.0.0.2", "http://10.0.0.3"),
        );
        assert_eq!((f.here.len(), f.offline.len()), (2, 0));
        // Its older addresses are not waited for either.
        let mut long = at("http://10.0.0.2", "http://10.0.0.3").to_vec();
        long.insert(1, (Mac::parse(M1).unwrap(), "http://10.0.0.99".into()));
        long.push((Mac::parse(M2).unwrap(), "http://10.0.0.98".into()));
        http.asked.lock().unwrap().clear();
        assert_eq!(find_all(&two, &http, &Never, &long).here.len(), 2);
        assert_eq!(
            http.asked.lock().unwrap().len(),
            2,
            "one question per board"
        );
        // Another board has the address now, or one of two is not known: the search goes on as before.
        let b = FakeBrowse(vec!["http://10.0.0.3".into()]);
        let f = find_all(&two, &http, &b, &at("http://10.0.0.2", "http://10.0.0.2"));
        assert_eq!(f.here.len(), 2, "found by the search");
    }

    #[test]
    fn an_arp_address_that_answers_as_another_board_is_not_taken() {
        let mut http = FakeHttp::default();
        http.status
            .insert("http://192.168.0.50/api/status".into(), status(M2));
        let b = ArpBrowse(vec!["http://192.168.0.50".into()], Mutex::new(vec![]));
        let f = find_all(&FakeUsb(vec![usb(M1)]), &http, &b, &[]);
        assert!(f.here.is_empty() && f.offline == vec![Mac::parse(M1).unwrap()]);
    }

    #[test]
    fn a_board_already_found_never_triggers_a_sweep() {
        let mut http = FakeHttp::default();
        http.status
            .insert("http://esp-hid-09f7c8.local/api/status".into(), status(M1));
        let b = ArpBrowse(vec![], Mutex::new(vec![]));
        let f = find_all(&FakeUsb(vec![usb(M1)]), &http, &b, &[]);
        assert_eq!(f.here.len(), 1);
        assert!(
            b.1.lock().unwrap().is_empty(),
            "the network is not nudged for a board that answered"
        );
    }

    #[test]
    fn two_boards_on_this_computer_are_both_found() {
        // Seen live: a second board plugged into the Mac was never offered to
        // pair - the app served only the board it already knew.
        let mut http = FakeHttp::default();
        http.status
            .insert("http://esp-hid-09f7c8.local/api/status".into(), status(M1));
        http.status
            .insert("http://esp-hid-aabbcc.local/api/status".into(), status(M2));
        let f = find_all(
            &FakeUsb(vec![usb(M1), usb(M2)]),
            &http,
            &FakeBrowse(vec![]),
            &[],
        );
        let macs: Vec<String> = f.here.iter().map(|b| b.mac.hex()).collect();
        assert_eq!(macs.len(), 2, "{macs:?}");
        assert!(f.offline.is_empty());
    }

    #[test]
    fn a_board_on_this_usb_that_does_not_answer_is_offline_not_forgotten() {
        let mut http = FakeHttp::default();
        http.status
            .insert("http://esp-hid-09f7c8.local/api/status".into(), status(M1));
        let f = find_all(
            &FakeUsb(vec![usb(M1), usb(M2)]),
            &http,
            &FakeBrowse(vec![]),
            &[],
        );
        assert_eq!(f.here.len(), 1);
        assert_eq!(f.offline, vec![Mac::parse(M2).unwrap()]);
    }

    #[test]
    fn a_board_plugged_into_another_computer_is_counted_not_served() {
        let mut http = FakeHttp::default();
        http.status
            .insert("http://esp-hid-09f7c8.local/api/status".into(), status(M1));
        http.status
            .insert("http://192.168.0.50/api/status".into(), status(M2));
        let f = find_all(
            &FakeUsb(vec![usb(M1)]),
            &http,
            &FakeBrowse(vec!["http://192.168.0.50".into()]),
            &[],
        );
        assert_eq!(f.here.len(), 1);
        assert_eq!(f.elsewhere, 1);
    }

    #[test]
    fn nothing_on_this_usb_touches_no_network() {
        let http = FakeHttp::default();
        let f = find_all(
            &FakeUsb(vec![]),
            &http,
            &FakeBrowse(vec!["http://x".into()]),
            &[],
        );
        assert!(f.here.is_empty() && f.offline.is_empty());
        assert!(http.asked.lock().unwrap().is_empty());
    }

    #[test]
    fn found_by_name_it_is_used_by_address() {
        let mut http = FakeHttp::default();
        http.status.insert(
            "http://esp-hid-09f7c8.local/api/status".into(),
            (
                200,
                r#"{"firmware":"hid_fi_v3.11","mac":"DCB4D909F7C8","wifi_ip":"192.168.0.106"}"#
                    .into(),
            ),
        );
        let f = find(&FakeUsb(vec![usb(M1)]), &http, &FakeBrowse(vec![]), None);
        assert!(
            matches!(f.selection, Selection::Board(ref b) if b.url == "http://192.168.0.106"),
            "{:?}",
            f.selection
        );
        // Not on a network yet (empty address): keep the name.
        let mut http = FakeHttp::default();
        http.status.insert(
            "http://esp-hid-09f7c8.local/api/status".into(),
            (
                200,
                r#"{"firmware":"hid_fi_v3.11","mac":"DCB4D909F7C8","wifi_ip":""}"#.into(),
            ),
        );
        let f = find(&FakeUsb(vec![usb(M1)]), &http, &FakeBrowse(vec![]), None);
        assert!(matches!(f.selection, Selection::Board(ref b) if b.url.ends_with(".local")));
    }

    #[test]
    fn the_local_name_comes_from_the_mac() {
        assert_eq!(
            mdns_url(&Mac::parse(M1).unwrap()),
            "http://esp-hid-09f7c8.local"
        );
    }

    #[test]
    fn finds_the_board_by_its_own_name_first() {
        let mut http = FakeHttp::default();
        http.status.insert(
            "http://esp-hid-09f7c8.local/api/status".into(),
            status("DC:B4:D9:09:F7:C8"),
        );
        let f = find(&FakeUsb(vec![usb(M1)]), &http, &FakeBrowse(vec![]), None);
        assert!(
            matches!(f.selection, Selection::Board(ref b) if b.url == "http://esp-hid-09f7c8.local")
        );
    }

    #[test]
    fn nothing_plugged_in_touches_no_network() {
        let http = FakeHttp::default();
        let f = find(
            &FakeUsb(vec![]),
            &http,
            &FakeBrowse(vec!["http://10.0.0.9".into()]),
            None,
        );
        assert_eq!(f.selection, Selection::NotPluggedIn { elsewhere: 0 });
        assert!(http.asked.lock().unwrap().is_empty());
    }

    #[test]
    fn something_else_answering_is_not_a_board() {
        let mut http = FakeHttp::default();
        // A router's status page, an old HID-Fi without a MAC, a 500.
        http.status.insert(
            "http://10.0.0.1/api/status".into(),
            (200, r#"{"mac":"DCB4D909F7C8"}"#.into()),
        );
        http.status.insert(
            "http://10.0.0.2/api/status".into(),
            (
                200,
                r#"{"firmware":"other_v1","mac":"DCB4D909F7C8"}"#.into(),
            ),
        );
        http.status
            .insert("http://10.0.0.3/api/status".into(), (500, String::new()));
        http.status
            .insert("http://10.0.0.4/api/status".into(), (200, "<html>".into()));
        let b = FakeBrowse((1..=4).map(|i| format!("http://10.0.0.{i}")).collect());
        let f = find(&FakeUsb(vec![usb(M1)]), &http, &b, None);
        assert!(
            matches!(f.selection, Selection::NotOnNetwork { .. }),
            "{:?}",
            f.selection
        );
    }

    #[test]
    fn the_remembered_address_is_asked_first_and_dedups() {
        let mut http = FakeHttp::default();
        http.status
            .insert("http://192.168.1.40/api/status".into(), status(M1));
        http.status
            .insert("http://esp-hid-09f7c8.local/api/status".into(), status(M1));
        let m = Mac::parse(M1).unwrap();
        let f = find(
            &FakeUsb(vec![usb(M1)]),
            &http,
            &FakeBrowse(vec!["http://192.168.1.40".into()]),
            Some((m, "http://192.168.1.40")),
        );
        assert!(matches!(f.selection, Selection::Board(ref b) if b.url == "http://192.168.1.40"));
        let asked = http.asked.lock().unwrap();
        assert_eq!(asked[0], "http://192.168.1.40/api/status");
        assert_eq!(
            asked.len(),
            2,
            "the browsed duplicate is not asked twice: {asked:?}"
        );
    }
}

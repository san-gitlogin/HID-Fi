//! Which router this computer is behind (D-33), told to the board with each heartbeat and
//! "bring" so it can name this computer's network.
//!
//! The board named the network by subnet alone, and a subnet repeats from home to home: at
//! the owner's hometown (Mac 192.168.0.248) it said "This computer is on ACT102704289533" -
//! the Bangalore router, 192.168.0.x too - and "bring" set off to move the board there
//! (2026-12-13). The board knows each saved network's router as an id of its gateway's MAC
//! (D-16, hid_fi/net_logic.h `netGwId`: FNV-1a over the six bytes); this computes the same
//! id for this computer's default gateway. 0 when it cannot be told (no default route, the
//! gateway not in the ARP table): the board then names no network rather than guess.
//! The MAC never leaves this computer, only the id.

use crate::neighbours::{arp_text, parse_arp};
use std::net::Ipv4Addr;
use std::sync::Mutex;
use std::time::{Duration, Instant};

/// How long one answer is kept: a computer changes networks rarely, a heartbeat is often.
const KEEP: Duration = Duration::from_secs(30);

/// hid_fi/net_logic.h netGwId, byte for byte: FNV-1a, and never 0 (0 means "not known").
pub fn gw_id(mac: [u8; 6]) -> u32 {
    let mut h: u32 = 2_166_136_261;
    for b in mac {
        h ^= u32::from(b);
        h = h.wrapping_mul(16_777_619);
    }
    if h == 0 {
        1
    } else {
        h
    }
}

/// The default gateway, from what each OS prints:
///   macOS `route -n get default`:            `    gateway: 192.168.0.1`
///   Linux `/proc/net/route` (hex, LE):        `wlan0  00000000  0100A8C0  0003 ...`
///   Windows `route print -4 0.0.0.0`:         `  0.0.0.0  0.0.0.0  192.168.0.1  192.168.0.248  35`
pub fn parse_gateway(text: &str) -> Option<Ipv4Addr> {
    for line in text.lines() {
        let w: Vec<&str> = line.split_whitespace().collect();
        if w.len() >= 2 && w[0] == "gateway:" {
            if let Ok(ip) = w[1].parse() {
                return Some(ip);
            }
        }
        if w.len() >= 3 && w[1] == "00000000" && w[2].len() == 8 {
            if let Ok(v) = u32::from_str_radix(w[2], 16) {
                if v != 0 {
                    return Some(Ipv4Addr::from(v.swap_bytes()));
                }
            }
        }
        if w.len() >= 3 && w[0] == "0.0.0.0" && w[1] == "0.0.0.0" {
            if let Ok(ip) = w[2].parse::<Ipv4Addr>() {
                return Some(ip);
            }
        }
    }
    None
}

/// The router id for a gateway, given the OS's route and ARP text (pure, for tests).
pub fn id_from(route: &str, arp: &str) -> u32 {
    let Some(gw) = parse_gateway(route) else {
        return 0;
    };
    parse_arp(arp)
        .into_iter()
        .find(|(_, ip)| *ip == gw)
        .map_or(0, |(mac, _)| gw_id(mac.0))
}

fn route_text() -> String {
    #[cfg(target_os = "linux")]
    {
        std::fs::read_to_string("/proc/net/route").unwrap_or_default()
    }
    #[cfg(not(target_os = "linux"))]
    {
        let (cmd, args): (&str, &[&str]) = if cfg!(windows) {
            ("route", &["print", "-4", "0.0.0.0"])
        } else {
            ("/sbin/route", &["-n", "get", "default"])
        };
        let mut c = std::process::Command::new(cmd);
        c.args(args);
        #[cfg(windows)]
        {
            use std::os::windows::process::CommandExt;
            c.creation_flags(0x0800_0000); // CREATE_NO_WINDOW
        }
        c.output()
            .map(|o| String::from_utf8_lossy(&o.stdout).into_owned())
            .unwrap_or_default()
    }
}

static LAST: Mutex<Option<(Instant, u32)>> = Mutex::new(None);

/// This computer's router id now (kept for 30 s), 0 when it cannot be told.
pub fn router_id() -> u32 {
    let mut last = LAST.lock().unwrap_or_else(|e| e.into_inner());
    if let Some((at, id)) = *last {
        if at.elapsed() < KEEP {
            return id;
        }
    }
    let id = id_from(&route_text(), &arp_text());
    *last = Some((Instant::now(), id));
    id
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_id_is_the_boards_own() {
        // net_logic.h netGwId over 00:00:00:00:00:00 and a real-looking MAC (values from the
        // firmware's own function, computed in tests/unit/test_net_logic.py's bench too)
        let mut h: u32 = 2_166_136_261;
        for b in [0xdcu8, 0xb4, 0xd9, 0x09, 0xf7, 0xc8] {
            h ^= u32::from(b);
            h = h.wrapping_mul(16_777_619);
        }
        assert_eq!(gw_id([0xdc, 0xb4, 0xd9, 0x09, 0xf7, 0xc8]), h);
        assert_ne!(gw_id([0; 6]), 0, "0 means not known, never an id");
    }

    #[test]
    fn the_gateway_in_each_os_format() {
        let mac = "   route to: default\ndestination: default\n       mask: default\n    gateway: 192.168.0.1\n  interface: en0\n";
        assert_eq!(parse_gateway(mac), Some(Ipv4Addr::new(192, 168, 0, 1)));
        let linux = "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\nwlan0\t0000A8C0\t00000000\t0001\t0\t0\t600\t00FFFFFF\nwlan0\t00000000\t0100A8C0\t0003\t0\t0\t600\t00000000\n";
        assert_eq!(parse_gateway(linux), Some(Ipv4Addr::new(192, 168, 0, 1)));
        let win = "IPv4 Route Table\n===\nActive Routes:\nNetwork Destination        Netmask          Gateway       Interface  Metric\n          0.0.0.0          0.0.0.0      192.168.1.1    192.168.1.23     35\n===\n";
        assert_eq!(parse_gateway(win), Some(Ipv4Addr::new(192, 168, 1, 1)));
        assert_eq!(
            parse_gateway("route: writing to routing socket: not in table\n"),
            None
        );
    }

    #[test]
    fn two_homes_on_one_subnet_have_two_ids() {
        // the hometown and Bangalore: both 192.168.0.1, two routers
        let route = "    gateway: 192.168.0.1\n";
        let home = "? (192.168.0.1) at 34:60:f9:1:2:3 on en0 ifscope [ethernet]\n";
        let away = "? (192.168.0.1) at c4:6e:1f:aa:bb:cc on en0 ifscope [ethernet]\n";
        let (a, b) = (id_from(route, home), id_from(route, away));
        assert!(a != 0 && b != 0 && a != b);
        assert_eq!(
            a,
            gw_id([0x34, 0x60, 0xf9, 0x01, 0x02, 0x03]),
            "macOS drops leading zeros"
        );
    }

    #[test]
    fn unknown_is_zero_never_a_guess() {
        assert_eq!(
            id_from("", "? (192.168.0.1) at 34:60:f9:1:2:3 on en0\n"),
            0,
            "no default route"
        );
        assert_eq!(
            id_from(
                "    gateway: 192.168.0.1\n",
                "? (192.168.0.7) at 34:60:f9:1:2:3 on en0\n"
            ),
            0,
            "the gateway not in the ARP table"
        );
        assert_eq!(
            id_from(
                "    gateway: 192.168.0.1\n",
                "? (192.168.0.1) at (incomplete) on en0\n"
            ),
            0
        );
    }
}

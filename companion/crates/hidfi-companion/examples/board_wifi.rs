//! The board's WiFi as HID-Fi Companion reads it (tests/board/test_board_wifi_hw.py):
//!     board_wifi http://<board> <MAC 12 hex>   ->  one JSON line, or "none"
use std::io::{Read, Write};

fn main() {
    let a: Vec<String> = std::env::args().skip(1).collect();
    let (url, mac) = (a[0].trim_end_matches('/'), &a[1]);
    let host = url.trim_start_matches("http://");
    let mut s = std::net::TcpStream::connect(if host.contains(':') {
        host.to_string()
    } else {
        format!("{host}:80")
    })
    .expect("connect");
    s.set_read_timeout(Some(std::time::Duration::from_secs(6)))
        .ok();
    write!(
        s,
        "GET /api/status HTTP/1.1\r\nHost: {host}\r\nConnection: close\r\n\r\n"
    )
    .unwrap();
    let mut body = String::new();
    s.read_to_string(&mut body).ok();
    let body = body.split_once("\r\n\r\n").map(|(_, b)| b).unwrap_or("");
    match hidfi_companion::service::wifi_of(body, mac) {
        Some(w) => println!(
            "{}",
            serde_json::json!({"joined": w.joined, "ssid": w.ssid, "rssi": w.rssi, "own": w.own, "ip": w.ip, "signal": w.signal()})
        ),
        None => println!("none"),
    }
}

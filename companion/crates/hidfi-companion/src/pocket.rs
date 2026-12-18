//! HID-Fi Pocket: a phone learns this computer's boards from one QR code (owner 2026-12-18: "Its like companion but on
//! a mobile"). The window shows a code; the phone opens a setup page this computer serves on its network for 10
//! minutes, and gets:
//!
//! - iPhone: a Shortcut (signed here by macOS's `shortcuts sign`) - open a board's dashboard, check how it is, and ask
//!   this computer's AI through it when one is set up; and a profile with a Home Screen icon per board (Web Clip).
//! - Android and anything else: each board's dashboard, with the browser's "Add to Home screen".
//!
//! Measured on the owner's iPhone (iOS 18.7), 2026-12-18, and why the Shortcut is built as it is:
//! - a Shortcut signed on the Mac and served over plain HTTP imports (Download, then Downloads, then Add Shortcut);
//!   `shortcuts://import-shortcut?url=` with a LAN address fails ("invalid") - the page says the real steps;
//! - a board that does not answer makes "Get contents of URL" wait 40-75 s and then stop the whole Shortcut, so it
//!   never asks boards in a loop: the list is built in here, the person picks, and only that board is asked;
//! - each action's input is wired to the one before by its UUID - unwired, Open URL fails "No URL Specified".
//!
//! Nothing secret goes to the phone: no PIN, no WiFi password, no pairing key. The dashboard asks for the PIN as it
//! does in Safari. The setup address carries a random code that stops working after 10 minutes.

use std::io::{Read, Write};
use std::net::{TcpListener, TcpStream};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use crate::service::{board_label, BoardState, View};

/// How long a code on the screen works.
pub const LIFETIME: Duration = Duration::from_secs(600);
/// The port the setup page is served on (the screen stream is 47800); the next free one if it is taken.
pub const PORT: u16 = 47803;

/// A board as the phone is told about it - all of it already public on the board's network.
#[derive(Clone, Debug, PartialEq)]
pub struct PocketBoard {
    pub mac: String,
    /// What people call it: its given name, else "HID-Fi 4C39EC".
    pub label: String,
    /// Its name on the network: esp-hid-4c39ec.local (it does not change when its address does).
    pub host: String,
    /// Its address on the home network when found ("" if not): Android before 12 cannot resolve a .local name, so
    /// the app tries this too (the board's MAC in its answer is checked either way).
    pub ip: String,
    pub firmware: String,
}

#[derive(Clone, Debug, PartialEq)]
pub struct Setup {
    pub boards: Vec<PocketBoard>,
    /// This computer's name, as the person sees it.
    pub computer: String,
    /// The AI this computer can ask (D-37), by the name people know it: "Claude", "Antigravity". None: no AI here.
    pub ai: Option<String>,
}

pub fn host_of(mac: &str) -> String {
    format!(
        "esp-hid-{}.local",
        crate::service::short_mac(mac).to_ascii_lowercase()
    )
}

/// The boards plugged into this computer, as the phone will list them.
pub fn boards_of(v: &View) -> Vec<PocketBoard> {
    v.boards
        .iter()
        .map(|b| PocketBoard {
            mac: b.mac.to_ascii_uppercase(),
            label: board_label(b),
            host: host_of(&b.mac),
            ip: match &b.board {
                BoardState::Found { url, .. } => url
                    .trim_start_matches("http://")
                    .split('/')
                    .next()
                    .filter(|h| h.parse::<std::net::Ipv4Addr>().is_ok())
                    .unwrap_or("")
                    .to_string(),
                _ => String::new(),
            },
            firmware: match &b.board {
                BoardState::Found { firmware, .. } => firmware.replace("hid_fi_", ""),
                _ => String::new(),
            },
        })
        .collect()
}

// ---- plists ---------------------------------------------------------------------------------------------------------

/// A property list value, written as XML (`shortcuts sign` and iOS profiles both read it).
#[derive(Clone, Debug)]
pub enum P {
    S(String),
    I(i64),
    B(bool),
    Data(Vec<u8>),
    A(Vec<P>),
    D(Vec<(String, P)>),
}

fn s(v: &str) -> P {
    P::S(v.to_string())
}
fn d(kv: Vec<(&str, P)>) -> P {
    P::D(kv.into_iter().map(|(k, v)| (k.to_string(), v)).collect())
}

pub fn xml_escape(t: &str) -> String {
    let mut o = String::with_capacity(t.len());
    for c in t.chars() {
        match c {
            '&' => o.push_str("&amp;"),
            '<' => o.push_str("&lt;"),
            '>' => o.push_str("&gt;"),
            '"' => o.push_str("&quot;"),
            '\'' => o.push_str("&#39;"),
            // XML 1.0 cannot carry most control characters at all: they are dropped.
            c if (c as u32) < 0x20 && c != '\n' && c != '\t' => {}
            c => o.push(c),
        }
    }
    o
}

pub fn base64(b: &[u8]) -> String {
    const T: &[u8; 64] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    let mut o = String::with_capacity(b.len().div_ceil(3) * 4);
    for ch in b.chunks(3) {
        let n = (ch[0] as u32) << 16
            | (*ch.get(1).unwrap_or(&0) as u32) << 8
            | *ch.get(2).unwrap_or(&0) as u32;
        for i in 0..4 {
            if i <= ch.len() {
                o.push(T[(n >> (18 - 6 * i) & 63) as usize] as char);
            } else {
                o.push('=');
            }
        }
    }
    o
}

fn write_p(p: &P, o: &mut String) {
    match p {
        P::S(t) => {
            o.push_str("<string>");
            o.push_str(&xml_escape(t));
            o.push_str("</string>");
        }
        P::I(n) => o.push_str(&format!("<integer>{n}</integer>")),
        P::B(true) => o.push_str("<true/>"),
        P::B(false) => o.push_str("<false/>"),
        P::Data(b) => {
            o.push_str("<data>");
            o.push_str(&base64(b));
            o.push_str("</data>");
        }
        P::A(v) => {
            o.push_str("<array>");
            v.iter().for_each(|x| write_p(x, o));
            o.push_str("</array>");
        }
        P::D(kv) => {
            o.push_str("<dict>");
            for (k, v) in kv {
                o.push_str("<key>");
                o.push_str(&xml_escape(k));
                o.push_str("</key>");
                write_p(v, o);
            }
            o.push_str("</dict>");
        }
    }
}

pub fn plist_xml(p: &P) -> String {
    let mut o = String::from(
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \
         \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n<plist version=\"1.0\">",
    );
    write_p(p, &mut o);
    o.push_str("</plist>\n");
    o
}

/// A UUID that is the same every time for the same words - so a second setup replaces the first (the same profile,
/// the same Shortcut actions) instead of adding another.
pub fn stable_uuid(words: &str) -> String {
    let h = hidfi_core::sha256_hex(words.as_bytes()).to_uppercase();
    format!(
        "{}-{}-4{}-8{}-{}",
        &h[0..8],
        &h[8..12],
        &h[13..16],
        &h[17..20],
        &h[20..32]
    )
}

// ---- the Shortcut ---------------------------------------------------------------------------------------------------

struct Sc {
    acts: Vec<P>,
    n: usize,
    seed: String,
}

impl Sc {
    fn uuid(&mut self) -> String {
        self.n += 1;
        stable_uuid(&format!("{}|{}", self.seed, self.n))
    }
    fn act(&mut self, id: &str, params: Vec<(&str, P)>) {
        self.acts.push(d(vec![
            (
                "WFWorkflowActionIdentifier",
                s(&format!("is.workflow.actions.{id}")),
            ),
            ("WFWorkflowActionParameters", d(params)),
        ]));
    }
    /// An action whose output a later one uses: returns its UUID.
    fn out(&mut self, id: &str, mut params: Vec<(&str, P)>) -> String {
        let u = self.uuid();
        params.push(("UUID", s(&u)));
        self.act(id, params);
        u
    }
}

fn output(u: &str, name: &str) -> P {
    d(vec![
        ("Type", s("ActionOutput")),
        ("OutputUUID", s(u)),
        ("OutputName", s(name)),
    ])
}
/// An action's input: the output of the action `u`.
fn wired(u: &str, name: &str) -> P {
    d(vec![
        ("Value", output(u, name)),
        ("WFSerializationType", s("WFTextTokenAttachment")),
    ])
}
/// Text with outputs inside it: Some((uuid, name)) is a variable, None ends nothing - parts in order.
fn text(parts: &[Result<&str, (&str, &str)>]) -> P {
    let mut t = String::new();
    let mut att = Vec::new();
    for p in parts {
        match p {
            Ok(x) => t.push_str(x),
            Err((u, name)) => {
                // Shortcuts counts positions in UTF-16 units.
                att.push((
                    format!("{{{}, 1}}", t.encode_utf16().count()),
                    output(u, name),
                ));
                t.push('\u{FFFC}');
            }
        }
    }
    d(vec![
        (
            "Value",
            d(vec![("string", P::S(t)), ("attachmentsByRange", P::D(att))]),
        ),
        ("WFSerializationType", s("WFTextTokenString")),
    ])
}

/// What each menu item says. Short: a phone shows about 30 characters on a line.
pub fn menu_items(st: &Setup) -> Vec<String> {
    let mut v = Vec::new();
    for b in &st.boards {
        v.push(format!("Open {}", b.label));
    }
    for b in &st.boards {
        v.push(format!("How is {}?", b.label));
    }
    if let Some(ai) = &st.ai {
        for b in &st.boards {
            // One board: just "Ask Claude" - the question names the computer; a phone's menu cut
            // "Ask Claude on SANTHOSH'..." (seen on the iPhone, 2026-12-19).
            v.push(if st.boards.len() == 1 {
                format!("Ask {ai}")
            } else {
                format!("Ask {ai} through {}", b.label)
            });
        }
    }
    v
}

/// The Shortcut's icon: a keyboard. Measured on iOS 18.7 (2026-12-18): 59446 shows a keyboard on the blue tile;
/// 59511 (used before) is not a glyph, and iOS fell back to a wand or the Safari icon of its first app action.
pub const GLYPH_KEYBOARD: i64 = 59446;

/// The Shortcut, unsigned (an XML plist); `sign` makes it one a phone will take.
pub fn shortcut_xml(st: &Setup) -> String {
    let mut sc = Sc {
        acts: Vec::new(),
        n: 0,
        seed: format!(
            "{}|{}",
            st.computer,
            st.boards
                .iter()
                .map(|b| b.mac.as_str())
                .collect::<Vec<_>>()
                .join(",")
        ),
    };
    let items = menu_items(st);
    let g = sc.uuid();
    let n = st.boards.len();
    sc.act(
        "choosefrommenu",
        vec![
            ("GroupingIdentifier", s(&g)),
            ("WFControlFlowMode", P::I(0)),
            (
                "WFMenuPrompt",
                P::S(format!(
                    "HID-Fi - {} board{} from {}",
                    n,
                    if n == 1 { "" } else { "s" },
                    st.computer
                )),
            ),
            ("WFMenuItems", P::A(items.iter().map(|i| s(i)).collect())),
        ],
    );
    let case = |sc: &mut Sc, title: &str| {
        sc.act(
            "choosefrommenu",
            vec![
                ("GroupingIdentifier", s(&g)),
                ("WFControlFlowMode", P::I(1)),
                ("WFMenuItemTitle", s(title)),
            ],
        );
    };
    let mut it = items.iter();
    // Open: straight to the dashboard (Safari says so if the board is not reachable - no minute-long wait here).
    for b in &st.boards {
        case(&mut sc, it.next().unwrap());
        let u = sc.out(
            "url",
            vec![("WFURLActionURL", P::S(format!("http://{}/", b.host)))],
        );
        sc.act("openurl", vec![("WFInput", wired(&u, "URL"))]);
    }
    // How is it: only this board is asked, from its public status (what anyone on its network can read).
    for b in &st.boards {
        case(&mut sc, it.next().unwrap());
        let get = sc.out(
            "downloadurl",
            vec![
                ("WFURL", P::S(format!("http://{}/api/status", b.host))),
                ("WFHTTPMethod", s("GET")),
            ],
        );
        let mut field = |k: &str| {
            sc.out(
                "getvalueforkey",
                vec![
                    ("WFInput", wired(&get, "Contents of URL")),
                    ("WFDictionaryKey", s(k)),
                ],
            )
        };
        let (fw_raw, net, ip) = (field("firmware"), field("wifi_ssid"), field("wifi_ip"));
        // "hid_fi_v4.8.1" reads as "v4.8.1", as everywhere else.
        let fw = sc.out(
            "text.replace",
            vec![
                ("WFInput", text(&[Err((&fw_raw, "Dictionary Value"))])),
                ("WFReplaceTextFind", s("hid_fi_")),
                ("WFReplaceTextReplace", s("")),
            ],
        );
        let link = sc.out(
            "url",
            vec![("WFURLActionURL", P::S(format!("http://{}/", b.host)))],
        );
        sc.act(
            "alert",
            vec![
                ("WFAlertActionTitle", P::S(format!("{} answers", b.label))),
                (
                    "WFAlertActionMessage",
                    text(&[
                        Ok("Firmware: "),
                        Err((&fw, "Updated Text")),
                        Ok("\nOn the WiFi: "),
                        Err((&net, "Dictionary Value")),
                        Ok("\nAddress: "),
                        Err((&ip, "Dictionary Value")),
                        Ok("\n\nOpen its dashboard?"),
                    ]),
                ),
                ("WFAlertActionCancelButtonShown", P::B(true)),
            ],
        );
        sc.act("openurl", vec![("WFInput", wired(&link, "URL"))]);
    }
    // Ask the AI: the words go to the dashboard's "You said" card (D-36), which offers the AI, matching tasks and
    // the AI tab - nothing runs until the person taps there, after the PIN.
    if let Some(ai) = &st.ai {
        for b in &st.boards {
            case(&mut sc, it.next().unwrap());
            let asked = sc.out(
                "ask",
                vec![
                    (
                        "WFAskActionPrompt",
                        P::S(format!(
                            "What should {ai} do on {}? Type, or tap the microphone on the keyboard.",
                            st.computer
                        )),
                    ),
                    ("WFInputType", s("Text")),
                ],
            );
            let enc = sc.out(
                "urlencode",
                // A text field takes the variable inside text; wired straight in, it stays empty (measured on the
                // iPhone: the dashboard got "#voice=" with nothing after it).
                vec![("WFInput", text(&[Err((&asked, "Provided Input"))]))],
            );
            let u = sc.out(
                "url",
                vec![(
                    "WFURLActionURL",
                    text(&[
                        Ok(&format!("http://{}/#voice=", b.host)),
                        Err((&enc, "URL Encoded Text")),
                    ]),
                )],
            );
            sc.act("openurl", vec![("WFInput", wired(&u, "URL"))]);
        }
    }
    sc.act(
        "choosefrommenu",
        vec![
            ("GroupingIdentifier", s(&g)),
            ("WFControlFlowMode", P::I(2)),
        ],
    );
    plist_xml(&d(vec![
        ("WFWorkflowActions", P::A(sc.acts)),
        ("WFWorkflowClientVersion", s("2302.0.4")),
        ("WFWorkflowMinimumClientVersion", P::I(900)),
        ("WFWorkflowMinimumClientVersionString", s("900")),
        (
            "WFWorkflowIcon",
            d(vec![
                ("WFWorkflowIconStartColor", P::I(463140863)),
                ("WFWorkflowIconGlyphNumber", P::I(GLYPH_KEYBOARD)),
            ]),
        ),
        ("WFWorkflowImportQuestions", P::A(vec![])),
        ("WFWorkflowInputContentItemClasses", P::A(vec![])),
        ("WFWorkflowTypes", P::A(vec![])),
        ("WFWorkflowOutputContentItemClasses", P::A(vec![])),
        ("WFQuickActionSurfaces", P::A(vec![])),
        ("WFWorkflowHasShortcutInputVariables", P::B(false)),
    ]))
}

/// Signs the Shortcut for anyone, with macOS's own tool. Elsewhere there is no way to sign one (Apple's rule), and
/// iOS refuses an unsigned Shortcut: Err says so, and the page offers the Home Screen icon alone.
pub fn sign(unsigned_xml: &str) -> Result<Vec<u8>, String> {
    #[cfg(target_os = "macos")]
    {
        let dir = std::env::temp_dir().join(format!("hidfi-pocket-{}", std::process::id()));
        std::fs::create_dir_all(&dir).map_err(|e| e.to_string())?;
        let (i, o) = (dir.join("in.shortcut"), dir.join("out.shortcut"));
        std::fs::write(&i, unsigned_xml).map_err(|e| e.to_string())?;
        let r = std::process::Command::new("/usr/bin/shortcuts")
            .args(["sign", "--mode", "anyone", "--input"])
            .arg(&i)
            .arg("--output")
            .arg(&o)
            .output();
        let got = std::fs::read(&o);
        let _ = std::fs::remove_dir_all(&dir);
        let r = r.map_err(|e| format!("macOS's shortcuts tool did not run: {e}"))?;
        match got {
            Ok(b) if b.starts_with(b"AEA1") => Ok(b),
            _ => {
                let why = String::from_utf8_lossy(&r.stderr)
                    .lines()
                    .rfind(|l| !l.contains("Unrecognized attribute"))
                    .unwrap_or("")
                    .trim()
                    .to_string();
                // Apple signs a shared Shortcut through iCloud (measured on a CI Mac, 2026-12-19).
                Err(if why.contains("iCloud") {
                    "This Mac is not signed in to iCloud, which Apple needs to share a Shortcut. Sign in \
                     (System Settings, your name) and make a new code - the Home Screen icons work now."
                        .to_string()
                } else {
                    format!(
                        "macOS did not make the Shortcut ({}) - the Home Screen icons work.",
                        if why.is_empty() {
                            "no reason given"
                        } else {
                            &why
                        }
                    )
                })
            }
        }
    }
    #[cfg(not(target_os = "macos"))]
    {
        let _ = unsigned_xml;
        Err(
            "Only a Mac can sign a Shortcut (Apple's rule) - the Home Screen icon works from here."
                .into(),
        )
    }
}

// ---- the Home Screen profile ----------------------------------------------------------------------------------------

/// An iOS profile with one Home Screen icon per board, opening its dashboard full screen (Web Clip). Stable IDs: the
/// same computer's profile installed again replaces the old one.
pub fn webclip_xml(st: &Setup) -> String {
    let icon = include_bytes!("pocket/icon-180.png");
    let clips: Vec<P> = st
        .boards
        .iter()
        .map(|b| {
            d(vec![
                ("PayloadType", s("com.apple.webClip.managed")),
                ("PayloadVersion", P::I(1)),
                (
                    "PayloadIdentifier",
                    P::S(format!("in.hidfi.pocket.clip.{}", b.mac)),
                ),
                ("PayloadUUID", P::S(stable_uuid(&format!("clip|{}", b.mac)))),
                ("PayloadDisplayName", s(&b.label)),
                ("Label", s(&b.label)),
                ("URL", P::S(format!("http://{}/", b.host))),
                ("FullScreen", P::B(true)),
                ("IsRemovable", P::B(true)),
                ("Precomposed", P::B(true)),
                ("Icon", P::Data(icon.to_vec())),
            ])
        })
        .collect();
    let id = hidfi_core::sha256_hex(st.computer.as_bytes());
    plist_xml(&d(vec![
        ("PayloadType", s("Configuration")),
        ("PayloadVersion", P::I(1)),
        (
            "PayloadIdentifier",
            P::S(format!("in.hidfi.pocket.{}", &id[..16])),
        ),
        ("PayloadUUID", P::S(stable_uuid(&format!("profile|{}", st.computer)))),
        ("PayloadDisplayName", P::S(format!("HID-Fi boards from {}", st.computer))),
        (
            "PayloadDescription",
            s("A Home Screen icon for each HID-Fi board, opening its dashboard full screen. Nothing else: no \
               settings, no passwords. Remove it any time in Settings, General, VPN & Device Management."),
        ),
        ("PayloadOrganization", s("HID-Fi")),
        ("PayloadRemovalDisallowed", P::B(false)),
        ("PayloadContent", P::A(clips)),
    ]))
}

// ---- the QR code ----------------------------------------------------------------------------------------------------

/// The code as SVG path data and its size in modules, quiet zone (4 modules) included: the window draws it with
/// DOM calls, never by parsing markup.
pub fn qr_path(text: &str) -> Option<(i32, String)> {
    let q = qrcodegen::QrCode::encode_text(text, qrcodegen::QrCodeEcc::Medium).ok()?;
    let (n, quiet) = (q.size(), 4);
    let mut path = String::new();
    for y in 0..n {
        for x in 0..n {
            if q.get_module(x, y) {
                path.push_str(&format!("M{},{}h1v1h-1z", x + quiet, y + quiet));
            }
        }
    }
    Some((n + 2 * quiet, path))
}

/// The code as an SVG, dark on light with the quiet zone the standard asks for (4 modules).
pub fn qr_svg(text: &str) -> Option<String> {
    let q = qrcodegen::QrCode::encode_text(text, qrcodegen::QrCodeEcc::Medium).ok()?;
    let (n, quiet) = (q.size(), 4);
    let mut path = String::new();
    for y in 0..n {
        for x in 0..n {
            if q.get_module(x, y) {
                path.push_str(&format!("M{},{}h1v1h-1z", x + quiet, y + quiet));
            }
        }
    }
    let w = n + 2 * quiet;
    Some(format!(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 {w} {w}\" shape-rendering=\"crispEdges\" \
         role=\"img\" aria-label=\"QR code for the phone setup page\"><rect width=\"{w}\" height=\"{w}\" \
         fill=\"#fff\"/><path d=\"{path}\" fill=\"#000\"/></svg>"
    ))
}

// ---- the setup page -------------------------------------------------------------------------------------------------

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Phone {
    /// iPhone or iPad, and its iOS major version when the browser says it (None: an iPad asking for the desktop site).
    Ios(Option<u32>),
    Android,
    Other,
}

/// What phone asks, from its browser's User-Agent (only to choose the steps shown - nothing is refused by it).
pub fn phone_of(ua: &str) -> Phone {
    if ua.contains("Android") {
        return Phone::Android;
    }
    if ua.contains("iPhone") || ua.contains("iPad") || ua.contains("iPod") {
        // "CPU iPhone OS 18_7 like Mac OS X"
        let v = ua
            .split(" OS ")
            .nth(1)
            .and_then(|r| r.split(['_', ' ']).next())
            .and_then(|n| n.parse().ok());
        return Phone::Ios(v);
    }
    // iPadOS asks for the desktop site by default: a Mac that can be touched is an iPad.
    if ua.contains("Macintosh") && ua.contains("Mobile/") {
        return Phone::Ios(None);
    }
    Phone::Other
}

/// Percent-encoding for a URL's query value (RFC 3986 unreserved characters kept).
pub fn pct(t: &str) -> String {
    t.bytes()
        .map(|b| {
            if b.is_ascii_alphanumeric() || b"-._~".contains(&b) {
                (b as char).to_string()
            } else {
                format!("%{b:02X}")
            }
        })
        .collect()
}

/// Where the Android app is got from when it is not on the phone yet.
pub const ANDROID_APP_PAGE: &str = "https://github.com/san-gitlogin/HID-Fi/releases/latest";

/// The Android hand-off: opens the HID-Fi app with the board list (hidfi://add, read by android/.../Boards.parse),
/// or the page to get the app when it is not installed. Names, addresses, the computer - nothing secret.
pub fn android_link(st: &Setup) -> String {
    let mut q = format!("v=1&c={}", pct(&st.computer));
    if let Some(ai) = &st.ai {
        q.push_str(&format!("&ai={}", pct(ai)));
    }
    for b in &st.boards {
        q.push_str(&format!(
            "&b={}",
            pct(&format!("{}|{}|{}|{}", b.mac, b.label, b.host, b.ip))
        ));
    }
    format!(
        "intent://add?{q}#Intent;scheme=hidfi;package=in.hidfi.pocket;S.browser_fallback_url={};end",
        pct(ANDROID_APP_PAGE)
    )
}

pub fn esc(t: &str) -> String {
    xml_escape(t)
}

/// The page the code opens. `signed`: whether this computer could make the Shortcut (Err: why not).
pub fn page_html(st: &Setup, phone: Phone, signed: &Result<(), String>) -> String {
    let mut boards = String::new();
    for b in &st.boards {
        boards.push_str(&format!(
            "<li><div class=\"t\"><b>{}</b><span>{}{}</span></div><a class=\"btn ghost\" href=\"http://{}/\">Open</a></li>",
            esc(&b.label),
            esc(&b.host),
            if b.firmware.is_empty() {
                String::new()
            } else {
                format!(" &middot; {}", esc(&b.firmware))
            },
            esc(&b.host)
        ));
    }
    let n = st.boards.len();
    let body = match phone {
        Phone::Ios(v) => {
            let old = matches!(v, Some(x) if x < 15);
            let shortcut = match (signed, old) {
                (_, true) => "<section><h2>1. The HID-Fi Shortcut</h2><p class=\"bad\">This iPhone's iOS is older \
                    than 15, which cannot add a shared Shortcut. The Home Screen icon below works.</p></section>"
                    .to_string(),
                (Err(why), _) => format!(
                    "<section><h2>1. The HID-Fi Shortcut</h2><p class=\"bad\">Not available from this computer: {}</p>\
                     </section>",
                    esc(why)
                ),
                (Ok(()), _) => format!(
                    "<section><h2>1. The HID-Fi Shortcut</h2><p>Open a board, see how it is{}, from Shortcuts, Siri \
                     or the Home Screen.</p><a class=\"btn\" id=\"getShortcut\" href=\"HID-Fi.shortcut\">Get the \
                     Shortcut</a><ol class=\"steps\"><li>Tap <b>Download</b>.</li><li>Tap the blue arrow at the left \
                     of the address bar, then <b>Downloads</b>, then <b>HID-Fi</b>.</li><li>Tap <b>Add Shortcut</b>.</li><li>The first time it talks to a \
                     board, iOS asks to <b>Allow</b> it to connect - allow it.</li></ol><p class=\"note\">Setting up \
                     again? It may come in as <b>HID-Fi 2</b>. In Shortcuts, touch and hold the old <b>HID-Fi</b>, tap \
                     <b>Delete</b>; then touch and hold the new one and tap <b>Rename</b>.</p></section>",
                    if st.ai.is_some() {
                        format!(", and ask {}", esc(st.ai.as_deref().unwrap_or("")))
                    } else {
                        String::new()
                    }
                ),
            };
            format!(
                "{shortcut}<section><h2>2. An icon on the Home Screen</h2><p>Opens the dashboard full screen, like an \
                 app - one per board.</p><a class=\"btn\" id=\"getIcon\" href=\"HID-Fi.mobileconfig\">Get the \
                 icon{}</a><ol class=\"steps\"><li>Tap <b>Allow</b>, then <b>Close</b>.</li><li>Open <b>Settings</b>: \
                 tap <b>Profile Downloaded</b> near the top.</li><li>Tap <b>Install</b>, enter this iPhone's passcode, \
                 <b>Install</b> again. It says Not Verified because it is made on your computer, not by a \
                 company.</li></ol></section>",
                if n == 1 { "" } else { "s" }
            )
        }
        Phone::Android => format!(
            "<section><h2>The HID-Fi app</h2><p>Your boards with their state, a Home screen widget, and one tap to \
             each dashboard{}.</p><a class=\"btn\" id=\"getApp\" href=\"{}\">Add to the HID-Fi app</a><ol \
             class=\"steps\"><li>Not installed yet? The button opens its download page: install it, come back \
             here and tap the button again.</li><li>The app shows the boards it is adding - tap <b>Add</b>.</li></ol>\
             </section><section><h2>Without the app</h2><p>Open a board below, then in Chrome tap <b>&#8942;</b> and \
             <b>Add to Home screen</b>.</p></section>",
            if st.ai.is_some() {
                format!(", and ask {}", esc(st.ai.as_deref().unwrap_or("")))
            } else {
                String::new()
            },
            esc(&android_link(st))
        ),
        Phone::Other => "<section><h2>On this device</h2><p>Open a board below and add it to your bookmarks or Home \
             screen from the browser's menu.</p></section>"
            .to_string(),
    };
    format!(
        "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" \
         content=\"width=device-width,initial-scale=1\"><meta name=\"color-scheme\" content=\"dark light\">\
         <title>HID-Fi on this phone</title><style>{CSS}</style></head><body><main><header>{MARK}<div><h1>HID-Fi on \
         this phone</h1><p class=\"sub\">From <b>{}</b> <span class=\"nw\">&middot; {} board{}</span></p></div></header>{}<h2 class=\"lst\">Your boards</h2><ul class=\"boards\">{}</ul>\
         <p class=\"note\">No PIN or password is put on this phone. The dashboard asks for the PIN as \
         always. This page works for 10 minutes and only on this network.</p></main></body></html>",
        esc(&st.computer),
        n,
        if n == 1 { "" } else { "s" },
        body,
        boards
    )
}

/// HID-Fi's mark as the dashboard draws it (hid_fi/web_ui.h's i-logo on the accent gradient).
const MARK: &str = "<span class=\"mark\" aria-hidden=\"true\"><svg viewBox=\"0 0 24 24\" width=\"26\" height=\"26\" \
    fill=\"none\" stroke=\"#04121a\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path stroke-width=\"2.2\" \
    d=\"M11.67 21.45A8.9 8.9 0 1 1 21.45 11.67\"/><path fill=\"#04121a\" stroke-width=\"1.5\" \
    d=\"M8.64 8.64 14.96 20.66 15.7 15.7 20.66 14.96Z\"/></svg></span>";

const CSS: &str = ":root{--bg:#07090f;--card:#111722;--fg:#eaf2f7;--fg2:#a9b6c3;--acc:#00d2ff;--line:#223042;--bad:#ff8a8a}\
@media (prefers-color-scheme:light){:root{--bg:#f4f7fa;--card:#ffffff;--fg:#0b1520;--fg2:#4a5866;--acc:#0077b6;--line:#d6dee6;--bad:#b3261e;--on-acc:#ffffff}}\
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--fg);font:16px/1.45 -apple-system,system-ui,sans-serif}\
main{max-width:560px;margin:0 auto;padding:20px 16px 40px}h1{font-size:1.35em;margin:0 0 2px}\
header{display:flex;gap:14px;align-items:center}.mark{flex:0 0 48px;height:48px;border-radius:13px;display:grid;\
place-items:center;background:linear-gradient(135deg,#3a7bd5,#00d2ff)}.sub{margin:0}h2{font-size:1.1em;margin:0 0 6px}\
.sub,.note{color:var(--fg2)}.note{font-size:.9em;margin-top:24px}section{background:var(--card);border:1px solid var(--line);\
border-radius:14px;padding:16px;margin-top:14px}.boards{list-style:none;padding:0;margin:14px 0 0;display:grid;gap:10px}\
.boards li{background:var(--card);border:1px solid var(--line);border-radius:14px;padding:10px 12px;display:flex;align-items:center;gap:10px}\
.boards .t{flex:1;min-width:0;display:grid}.lst{margin-top:22px}\
.boards span{color:var(--fg2);font-size:.9em;overflow-wrap:anywhere}.btn{display:block;text-align:center;margin-top:10px;\
padding:13px;border-radius:12px;background:var(--acc);color:var(--on-acc,#001018);font-weight:600;text-decoration:none;min-height:44px}\
.btn.ghost{background:none;border:1px solid var(--line);color:var(--fg);padding:10px 16px;margin:0;font-weight:500;white-space:nowrap}\
.nw{white-space:nowrap}.steps{padding-left:20px;margin:10px 0 0;color:var(--fg2)}.steps li{margin:4px 0}.bad{color:var(--bad)}";

// ---- serving it -----------------------------------------------------------------------------------------------------

/// What a code on the screen serves, until it runs out.
pub struct Offer {
    pub token: String,
    pub until: Instant,
    pub setup: Setup,
    /// The signed Shortcut, or why there is none.
    pub shortcut: Result<Vec<u8>, String>,
}

pub type Shared = Arc<Mutex<Option<Offer>>>;

pub fn new_token() -> String {
    let mut b = [0u8; 16];
    getrandom::fill(&mut b).expect("the system's random numbers");
    hex::encode(b)
}

/// One request: (status, content type, extra headers, body). Pure, so every case is tested without a socket.
pub fn respond(
    offer: Option<&Offer>,
    now: Instant,
    method: &str,
    path: &str,
    ua: &str,
) -> (u16, &'static str, Vec<(String, String)>, Vec<u8>) {
    let gone = |why: &str| {
        (
            410,
            "text/html; charset=utf-8",
            vec![],
            format!(
                "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" \
                 content=\"width=device-width,initial-scale=1\"><meta name=\"color-scheme\" content=\"dark light\">\
                 <title>HID-Fi</title><style>{CSS}</style></head><body><main><header>{MARK}<div><h1>HID-Fi</h1>\
                 <p class=\"sub\">Adding boards to this phone</p></div></header><section><h2>This code cannot be used\
                 </h2><p>{why}</p></section></main></body></html>"
            )
            .into_bytes(),
        )
    };
    if method != "GET" {
        return (405, "text/plain", vec![], b"GET only".to_vec());
    }
    let mut parts = path.trim_start_matches('/').splitn(3, '/');
    let (Some("p"), Some(tok)) = (parts.next(), parts.next()) else {
        return (404, "text/plain", vec![], b"Not found".to_vec());
    };
    let file = parts.next().unwrap_or("");
    let Some(o) = offer else {
        return gone("This code is no longer shown on the computer. Open HID-Fi Companion there and tap \u{201c}Add to your phone\u{201d} for a new one.");
    };
    // The same time for a right and a wrong code (constant-time compare).
    let ok = tok.len() == o.token.len()
        && tok
            .bytes()
            .zip(o.token.bytes())
            .fold(0u8, |a, (x, y)| a | (x ^ y))
            == 0;
    if !ok {
        return gone("This code is not the one on the computer now. Scan the code shown in HID-Fi Companion again.");
    }
    if now >= o.until {
        return gone("This code ran out (they work for 10 minutes). Tap \u{201c}Add to your phone\u{201d} in HID-Fi Companion for a new one.");
    }
    let no_store = vec![("Cache-Control".to_string(), "no-store".to_string())];
    match file {
        "" => {
            let signed = o.shortcut.as_ref().map(|_| ()).map_err(|e| e.clone());
            (
                200,
                "text/html; charset=utf-8",
                no_store,
                page_html(&o.setup, phone_of(ua), &signed).into_bytes(),
            )
        }
        "HID-Fi.shortcut" => match &o.shortcut {
            Ok(b) => (200, "application/octet-stream", no_store, b.clone()),
            Err(e) => (
                404,
                "text/plain; charset=utf-8",
                no_store,
                e.clone().into_bytes(),
            ),
        },
        "HID-Fi.mobileconfig" => (
            200,
            "application/x-apple-aspen-config",
            no_store,
            webclip_xml(&o.setup).into_bytes(),
        ),
        _ => (404, "text/plain", vec![], b"Not found".to_vec()),
    }
}

fn handle(mut c: TcpStream, shared: &Shared) {
    let _ = c.set_read_timeout(Some(Duration::from_secs(5)));
    let _ = c.set_write_timeout(Some(Duration::from_secs(10)));
    let mut buf = Vec::with_capacity(2048);
    let mut chunk = [0u8; 1024];
    while !buf.windows(4).any(|w| w == b"\r\n\r\n") {
        match c.read(&mut chunk) {
            Ok(0) | Err(_) => return,
            Ok(n) => buf.extend_from_slice(&chunk[..n]),
        }
        if buf.len() > 8192 {
            return; // no request of ours is this big
        }
    }
    let head = String::from_utf8_lossy(&buf);
    let mut lines = head.lines();
    let mut first = lines.next().unwrap_or("").split(' ');
    let (method, path) = (first.next().unwrap_or(""), first.next().unwrap_or(""));
    let ua = lines
        .find_map(|l| {
            l.split_once(':')
                .filter(|(k, _)| k.eq_ignore_ascii_case("user-agent"))
                .map(|(_, v)| v.trim().to_string())
        })
        .unwrap_or_default();
    let (code, ctype, extra, body) = {
        let g = shared.lock().unwrap();
        respond(g.as_ref(), Instant::now(), method, path, &ua)
    };
    log::info!(
        "pocket: {method} {} -> {code}",
        path.split('/').take(2).collect::<Vec<_>>().join("/")
    );
    let reason = match code {
        200 => "OK",
        404 => "Not Found",
        405 => "Method Not Allowed",
        410 => "Gone",
        _ => "Error",
    };
    let mut h = format!(
        "HTTP/1.1 {code} {reason}\r\nContent-Type: {ctype}\r\nContent-Length: {}\r\nConnection: close\r\n\
         X-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\n",
        body.len()
    );
    for (k, v) in extra {
        h.push_str(&format!("{k}: {v}\r\n"));
    }
    h.push_str("\r\n");
    let _ = c.write_all(h.as_bytes());
    let _ = c.write_all(&body);
}

/// Listens while an offer is live and stops once it has run out. Returns the port it took.
pub fn serve(shared: Shared) -> std::io::Result<u16> {
    let l = (PORT..PORT + 10)
        .find_map(|p| TcpListener::bind(("0.0.0.0", p)).ok())
        .ok_or_else(|| std::io::Error::other("no free port for the phone setup page"))?;
    let port = l.local_addr()?.port();
    l.set_nonblocking(true)?;
    std::thread::Builder::new()
        .name("pocket".into())
        .spawn(move || loop {
            let live =
                matches!(shared.lock().unwrap().as_ref(), Some(o) if Instant::now() < o.until);
            if !live {
                *shared.lock().unwrap() = None;
                log::info!("pocket: the code ran out - not listening");
                return;
            }
            match l.accept() {
                Ok((c, _)) => {
                    let _ = c.set_nonblocking(false);
                    let sh = shared.clone();
                    std::thread::spawn(move || handle(c, &sh));
                }
                Err(e) if e.kind() == std::io::ErrorKind::WouldBlock => {
                    std::thread::sleep(Duration::from_millis(100))
                }
                Err(_) => std::thread::sleep(Duration::from_millis(250)),
            }
        })?;
    Ok(port)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn setup(ai: bool, n: usize) -> Setup {
        Setup {
            boards: (0..n)
                .map(|i| PocketBoard {
                    mac: format!("DCB4D90A0B{:02X}", i),
                    label: if i == 0 {
                        "Studio & <Desk>".into()
                    } else {
                        format!("HID-Fi 0A0B{:02X}", i)
                    },
                    host: host_of(&format!("DCB4D90A0B{:02X}", i)),
                    ip: format!("192.168.0.{}", 110 + i),
                    firmware: "v4.8.1".into(),
                })
                .collect(),
            computer: "Santhu\u{2019}s MacBook".into(),
            ai: ai.then(|| "Claude".into()),
        }
    }

    #[test]
    fn the_android_link_carries_each_board_exactly_and_nothing_else() {
        let l = android_link(&setup(true, 2));
        assert!(
            l.starts_with("intent://add?v=1&c=Santhu%E2%80%99s%20MacBook&ai=Claude&b="),
            "{l}"
        );
        // "Studio & <Desk>" survives as one value: & and | are encoded inside it.
        assert!(
            l.contains("&b=DCB4D90A0B00%7CStudio%20%26%20%3CDesk%3E%7Cesp-hid-0a0b00.local%7C192.168.0.110"),
            "{l}"
        );
        assert_eq!(l.matches("&b=").count(), 2);
        assert!(l.ends_with(";S.browser_fallback_url=https%3A%2F%2Fgithub.com%2Fsan-gitlogin%2FHID-Fi%2Freleases%2Flatest;end"));
        assert!(!setup(false, 1).ai.is_some() && !android_link(&setup(false, 1)).contains("&ai="));
        assert_eq!(pct("a-b_c.d~e f/é"), "a-b_c.d~e%20f%2F%C3%A9");
    }

    /// WCAG contrast of two #rrggbb colours.
    fn contrast(a: &str, b: &str) -> f64 {
        let lum = |h: &str| {
            let c = |i: usize| {
                let v = u8::from_str_radix(&h[i..i + 2], 16).unwrap() as f64 / 255.0;
                if v <= 0.03928 {
                    v / 12.92
                } else {
                    ((v + 0.055) / 1.055).powf(2.4)
                }
            };
            0.2126 * c(1) + 0.7152 * c(3) + 0.0722 * c(5)
        };
        let (x, y) = (lum(a), lum(b));
        (x.max(y) + 0.05) / (x.min(y) + 0.05)
    }

    #[test]
    fn the_setup_page_reads_in_dark_and_light() {
        // Found 2026-12-18: in light mode the main button was dark blue with dark text.
        let tok = |scope: &str, name: &str| -> String {
            let s = &CSS[CSS.find(scope).unwrap()..];
            let i = s.find(&format!("--{name}:")).unwrap() + name.len() + 3;
            s[i..i + 7].to_string()
        };
        for scope in [":root{", "prefers-color-scheme:light"] {
            let on = if scope.starts_with(":root") {
                "#001018".to_string()
            } else {
                tok(scope, "on-acc")
            };
            for (fg, bg) in [
                (tok(scope, "fg"), tok(scope, "bg")),
                (tok(scope, "fg"), tok(scope, "card")),
                (tok(scope, "fg2"), tok(scope, "card")),
                (on.clone(), tok(scope, "acc")),
            ] {
                let c = contrast(&fg, &bg);
                assert!(
                    c >= 4.5,
                    "{scope}: {fg} on {bg} is {c:.2}:1 (WCAG AA needs 4.5)"
                );
            }
        }
    }

    #[test]
    fn base64_matches_the_standard_vectors() {
        for (i, o) in [
            ("", ""),
            ("f", "Zg=="),
            ("fo", "Zm8="),
            ("foo", "Zm9v"),
            ("foob", "Zm9vYg=="),
            ("foobar", "Zm9vYmFy"),
        ] {
            assert_eq!(base64(i.as_bytes()), o);
        }
    }

    #[test]
    fn text_in_a_plist_is_escaped_and_control_characters_dropped() {
        assert_eq!(
            xml_escape("a<b>&\"'\u{1}c\n"),
            "a&lt;b&gt;&amp;&quot;&#39;c\n"
        );
        let x = plist_xml(&d(vec![("k", s("<x>"))]));
        assert!(x.contains("<key>k</key><string>&lt;x&gt;</string>"), "{x}");
    }

    #[test]
    fn the_same_words_give_the_same_uuid_and_it_is_well_formed() {
        let u = stable_uuid("clip|DCB4D90A0BB8");
        assert_eq!(u, stable_uuid("clip|DCB4D90A0BB8"));
        assert_ne!(u, stable_uuid("clip|DCB4D90A0BB9"));
        let p: Vec<_> = u.split('-').map(str::len).collect();
        assert_eq!(p, [8, 4, 4, 4, 12], "{u}");
        assert!(u.chars().all(|c| c == '-' || c.is_ascii_hexdigit()));
    }

    #[test]
    fn the_menu_offers_ai_only_when_this_computer_has_one() {
        let m = menu_items(&setup(false, 2));
        assert_eq!(m.len(), 4);
        assert!(!m.iter().any(|i| i.starts_with("Ask")));
        let m = menu_items(&setup(true, 1));
        assert_eq!(
            m,
            [
                "Open Studio & <Desk>",
                "How is Studio & <Desk>?",
                "Ask Claude"
            ]
        );
        let m = menu_items(&setup(true, 2));
        assert!(m.contains(&"Ask Claude through HID-Fi 0A0B01".to_string()));
        let mut uniq = m.clone();
        uniq.sort();
        uniq.dedup();
        assert_eq!(
            uniq.len(),
            m.len(),
            "menu titles are what the cases match on: no two alike"
        );
    }

    #[test]
    fn every_menu_item_has_its_case_and_every_wired_input_names_an_action_before_it() {
        for st in [setup(false, 1), setup(true, 3)] {
            let x = shortcut_xml(&st);
            let items = menu_items(&st);
            for i in &items {
                let want = format!(
                    "<key>WFMenuItemTitle</key><string>{}</string>",
                    xml_escape(i)
                );
                assert_eq!(x.matches(&want).count(), 1, "one case for {i}");
            }
            assert_eq!(
                x.matches("<key>WFControlFlowMode</key><integer>0</integer>")
                    .count(),
                1
            );
            assert_eq!(
                x.matches("<key>WFControlFlowMode</key><integer>2</integer>")
                    .count(),
                1
            );
            // Every OutputUUID refers to a UUID set by an action earlier in the file.
            let mut seen = std::collections::HashSet::new();
            let mut rest = x.as_str();
            while let Some(i) = rest.find("<key>") {
                rest = &rest[i + 5..];
                if let Some(v) = rest.strip_prefix("UUID</key><string>") {
                    seen.insert(v[..36].to_string());
                } else if let Some(v) = rest.strip_prefix("OutputUUID</key><string>") {
                    assert!(
                        seen.contains(&v[..36]),
                        "an input wired to an action that is not before it"
                    );
                }
            }
            assert!(x.contains("http://esp-hid-0a0b00.local/api/status"));
            // Text fields (URL Encode, Replace Text) take a text token: wired straight in they stay empty on iOS.
            for id in ["urlencode", "text.replace"] {
                let mut rest = x.as_str();
                while let Some(i) = rest.find(&format!("is.workflow.actions.{id}</string>")) {
                    rest = &rest[i..];
                    let params = &rest[..rest[1..]
                        .find("WFWorkflowActionIdentifier")
                        .map(|n| n + 1)
                        .unwrap_or(rest.len())];
                    assert!(
                        params.contains("WFTextTokenString"),
                        "{id} input as text: {params}"
                    );
                    rest = &rest[1..];
                }
            }
            assert!(!x.to_lowercase().contains("pin\""), "nothing about a PIN");
        }
    }

    #[test]
    fn the_attachment_positions_count_as_shortcuts_counts() {
        // "\u{2019}" is one UTF-16 unit, an emoji two: positions are UTF-16.
        let p = text(&[Ok("a\u{1F600}b "), Err(("U", "N"))]);
        let mut o = String::new();
        write_p(&p, &mut o);
        assert!(o.contains("<key>{5, 1}</key>"), "{o}");
    }

    #[test]
    fn the_profile_has_an_icon_per_board_full_screen_and_stable_ids() {
        let st = setup(false, 2);
        let x = webclip_xml(&st);
        assert_eq!(x.matches("com.apple.webClip.managed").count(), 2);
        assert_eq!(x.matches("<key>FullScreen</key><true/>").count(), 2);
        assert!(x.contains("<string>http://esp-hid-0a0b01.local/</string>"));
        assert!(x.contains("Studio &amp; &lt;Desk&gt;"), "a name is text");
        assert_eq!(x, webclip_xml(&st), "the same setup, the same profile");
    }

    #[test]
    fn the_phone_is_told_apart_from_its_browser() {
        let ios18 = "Mozilla/5.0 (iPhone; CPU iPhone OS 18_7 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.7 Mobile/15E148 Safari/604.1";
        assert_eq!(phone_of(ios18), Phone::Ios(Some(18)));
        assert_eq!(phone_of("Mozilla/5.0 (iPad; CPU OS 12_5_7 like Mac OS X) AppleWebKit/605.1.15 Mobile/15E148"), Phone::Ios(Some(12)));
        assert_eq!(phone_of("Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 Version/17.0 Mobile/15E148 Safari/604.1"), Phone::Ios(None));
        assert_eq!(phone_of("Mozilla/5.0 (Linux; Android 14; Pixel 8) AppleWebKit/537.36 Chrome/131 Mobile Safari/537.36"), Phone::Android);
        assert_eq!(
            phone_of("Mozilla/5.0 (X11; Linux x86_64) Firefox/133.0"),
            Phone::Other
        );
        assert_eq!(phone_of(""), Phone::Other);
    }

    #[test]
    fn the_page_fits_the_phone_and_says_what_is_missing() {
        let st = setup(true, 1);
        let ok = page_html(&st, Phone::Ios(Some(18)), &Ok(()));
        assert!(
            ok.contains("href=\"HID-Fi.shortcut\"") && ok.contains("href=\"HID-Fi.mobileconfig\"")
        );
        assert!(ok.contains("and ask Claude") && ok.contains("Studio &amp; &lt;Desk&gt;"));
        let old = page_html(&st, Phone::Ios(Some(14)), &Ok(()));
        assert!(old.contains("older than 15") && !old.contains("href=\"HID-Fi.shortcut\""));
        let no = page_html(
            &st,
            Phone::Ios(Some(18)),
            &Err("Only a Mac can sign".into()),
        );
        assert!(no.contains("Only a Mac can sign") && !no.contains("href=\"HID-Fi.shortcut\""));
        let and = page_html(&st, Phone::Android, &Ok(()));
        assert!(and.contains("Add to Home screen") && !and.contains("mobileconfig"));
        assert!(
            and.contains("href=\"intent://add?v=1&amp;c=") && and.contains("Add to the HID-Fi app")
        );
        assert!(and.contains("href=\"http://esp-hid-0a0b00.local/\""));
    }

    fn offer(until: Duration) -> (Offer, Instant) {
        let now = Instant::now();
        (
            Offer {
                token: "ab".repeat(16),
                until: now + until,
                setup: setup(false, 1),
                shortcut: Ok(b"AEA1fake".to_vec()),
            },
            now,
        )
    }

    #[test]
    fn only_the_right_code_in_time_gets_anything() {
        let (o, now) = offer(LIFETIME);
        let tok = "ab".repeat(16);
        let r = |p: &str| respond(Some(&o), now, "GET", p, "iPhone OS 18_7 ");
        assert_eq!(r(&format!("/p/{tok}/")).0, 200);
        assert_eq!(r(&format!("/p/{tok}")).0, 200, "with or without the slash");
        let sc = r(&format!("/p/{tok}/HID-Fi.shortcut"));
        assert_eq!((sc.0, sc.3.as_slice()), (200, b"AEA1fake".as_slice()));
        let mc = r(&format!("/p/{tok}/HID-Fi.mobileconfig"));
        assert_eq!((mc.0, mc.1), (200, "application/x-apple-aspen-config"));
        assert_eq!(
            r(&format!("/p/{}/", "ac".repeat(16))).0,
            410,
            "a wrong code"
        );
        assert_eq!(
            r(&format!("/p/{}/", "ab".repeat(15))).0,
            410,
            "a short code"
        );
        assert_eq!(r("/p//").0, 410);
        assert_eq!(r("/").0, 404);
        assert_eq!(r(&format!("/p/{tok}/../etc/passwd")).0, 404);
        assert_eq!(
            respond(Some(&o), now, "POST", &format!("/p/{tok}/"), "").0,
            405
        );
        assert_eq!(
            respond(Some(&o), now + LIFETIME, "GET", &format!("/p/{tok}/"), "").0,
            410,
            "ran out"
        );
        assert_eq!(
            respond(None, now, "GET", &format!("/p/{tok}/"), "").0,
            410,
            "no code shown"
        );
        let gone = String::from_utf8(
            respond(Some(&o), now + LIFETIME, "GET", &format!("/p/{tok}/"), "").3,
        )
        .unwrap();
        assert!(
            gone.contains("ran out") && gone.contains("Add to your phone"),
            "says what to do"
        );
    }

    #[test]
    fn without_a_signed_shortcut_the_file_is_missing_and_the_page_says_why() {
        let (mut o, now) = offer(LIFETIME);
        o.shortcut = Err("Only a Mac can sign a Shortcut".into());
        let tok = "ab".repeat(16);
        assert_eq!(
            respond(
                Some(&o),
                now,
                "GET",
                &format!("/p/{tok}/HID-Fi.shortcut"),
                ""
            )
            .0,
            404
        );
        let page = String::from_utf8(
            respond(
                Some(&o),
                now,
                "GET",
                &format!("/p/{tok}/"),
                "iPhone OS 18_7 ",
            )
            .3,
        )
        .unwrap();
        assert!(page.contains("Only a Mac can sign"));
    }

    #[test]
    fn the_qr_code_carries_the_address() {
        let svg = qr_svg("http://192.168.0.100:47803/p/abababababababababababababababab/").unwrap();
        assert!(
            svg.starts_with("<svg") && svg.contains("M4,4h1v1h-1z"),
            "a finder pattern corner at the quiet zone"
        );
    }

    #[test]
    fn served_over_a_real_socket_and_gone_when_it_runs_out() {
        let shared: Shared = Arc::new(Mutex::new(Some(offer(Duration::from_secs(2)).0)));
        let port = serve(shared.clone()).unwrap();
        let get = |p: &str| {
            let mut c = TcpStream::connect(("127.0.0.1", port)).unwrap();
            c.write_all(
                format!("GET {p} HTTP/1.1\r\nHost: x\r\nUser-Agent: iPhone OS 18_7 \r\n\r\n")
                    .as_bytes(),
            )
            .unwrap();
            let mut s = String::new();
            let _ = c.read_to_string(&mut s);
            s
        };
        let r = get(&format!("/p/{}/", "ab".repeat(16)));
        assert!(
            r.starts_with("HTTP/1.1 200") && r.contains("Cache-Control: no-store"),
            "{}",
            &r[..80.min(r.len())]
        );
        std::thread::sleep(Duration::from_millis(2600));
        assert!(
            TcpStream::connect(("127.0.0.1", port)).is_err() || shared.lock().unwrap().is_none(),
            "stopped"
        );
    }
}

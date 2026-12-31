//! Every state the window can show, built as the service would - for the
//! page tests (tests/ui/companion) through tests/golden/companion_window_states.tsv,
//! and for `--window-check` in the real engine. Not used by the app itself.

use crate::health::Link;
use crate::service::{BoardState, BoardView, Remembered, SoundView, View};
use crate::updates::center::{BoardUpd, CompUpd, UpdView};
use crate::updates::{Job, Offer};
use hidfi_agent::session::Status;
use hidfi_stream::audio::{Share, State};

fn found(ip: &str) -> BoardState {
    BoardState::Found {
        url: format!("http://{ip}"),
        firmware: "hid_fi_v4.1".into(),
    }
}

fn b(mac: &str, board: BoardState, session: Status, ms: Option<u32>, viewers: usize) -> BoardView {
    let mut v = BoardView::new(mac, board, session);
    v.viewers = viewers;
    if let Some(ms) = ms {
        v.link = Link {
            ms: Some(ms),
            last_ms: Some(ms + 3),
            answer_ms: Some(ms * 2 + 4),
            spread_ms: Some(ms / 4 + 1),
            // Fixed, so the golden file never changes by itself; the page tests set their clock.
            last_ok: Some(LAST_OK),
            failing: 0,
        };
    }
    v
}

pub fn view(boards: Vec<BoardView>) -> View {
    View {
        board: boards
            .first()
            .map_or(BoardState::NotPluggedIn { elsewhere: 0 }, |b| {
                b.board.clone()
            }),
        session: boards
            .first()
            .map_or(Status::Connecting, |b| b.session.clone()),
        watching: boards.iter().map(|b| b.viewers).sum(),
        boards,
        capture_allowed: true,
        capture_refused: false,
        port: Some(47800),
        name: "JONATHAN\u{2019}s MacBook Pro".into(),
        pocket: None,
        problem: None,
        other_ai: None,
        sound: SoundView {
            system: true,
            mic: false,
            state: Some(State {
                system: Share::On,
                mic: Share::Off,
            }),
        },
        updates: UpdView {
            latest: Some("4.1".into()),
            ..UpdView::default()
        },
        remembered: vec![],
        recovery: vec![],
        minis: Default::default(),
        blinks: Default::default(),
        factory: vec![],
        com_only: 0,
        voice: crate::service::VoiceState::Ready,
    }
}

fn offer(to: &str, security: bool, over_air: bool) -> Offer {
    Offer::Board {
        to: to.into(),
        size: 1_802_848,
        changes: vec![(
            to.into(),
            "- The Companion shows each board as a card".into(),
        )],
        security,
        over_air,
        cable_once: !over_air,
    }
}

fn upd(mac: &str, offer: Offer, job: Job) -> BoardUpd {
    BoardUpd {
        mac: mac.into(),
        firmware: Some("hid_fi_v4.1".into()),
        offer,
        job,
        resumable: None,
    }
}

/// When every sample board last answered (Unix ms): 2026-10-29 12:00:00 UTC.
pub const LAST_OK: u64 = 1_793_275_200_000;

/// Every state a person can meet, by name.
/// Address, what it is, being set up, what became of it.
type OnCable<'a> = (
    &'a str,
    crate::minis::OnCable,
    bool,
    Option<(bool, &'a str)>,
);
/// Minis as the page can meet them: `ready`: a HID-Fi belongs to the home.
fn minis(
    ready: bool,
    nodes: serde_json::Value,
    cables: Vec<OnCable<'_>>,
) -> crate::minis::MinisView {
    let cores = if ready {
        serde_json::json!([{"core": 0, "mac": "68ee8f000001"}])
    } else {
        serde_json::json!([])
    };
    crate::minis::MinisView {
        home: ready,
        list: serde_json::json!({"cores": cores, "nodes": nodes}),
        cables: cables
            .into_iter()
            .map(|(mac, is, busy, note)| crate::minis::Cable {
                mac: mac.into(),
                is,
                busy,
                note: note.map(|(g, t)| (g, t.into())),
                ask: false,
                version: None,
                making: None,
                blinking: false,
            })
            .collect(),
        ..Default::default()
    }
}

pub fn all() -> Vec<(&'static str, View)> {
    let (a, bb, c, d) = (
        "DCB4D90A0BB8",
        "DCB4D909F7C8",
        "DCB4D9DA1A2C",
        "DCB4D9113355",
    );
    let mut states: Vec<(&str, View)> = Vec::new();

    let mut v = view(vec![]);
    v.board = BoardState::Looking;
    states.push(("looking", v));
    // A paired board elsewhere, as it says of its own USB (service::usb_from_status).
    for (name, usb) in [
        ("remembered-no-usb-data", Some(false)),
        ("remembered-on-another-computer", Some(true)),
    ] {
        let mut v = view(vec![]);
        v.board = BoardState::NotPluggedIn { elsewhere: 0 };
        v.remembered = vec![Remembered {
            mac: c.into(),
            url: Some("http://192.168.0.116".into()),
            usb,
        }];
        states.push((name, v));
    }
    let mut v = view(vec![]);
    v.board = BoardState::NotPluggedIn { elsewhere: 2 };
    states.push(("not-plugged", v));
    // D-33: a board plugged in here by its COM cable only (the owner's DA1A2C, 2026-12-13)
    let mut v = view(vec![]);
    v.board = BoardState::NotPluggedIn { elsewhere: 0 };
    v.com_only = 1;
    states.push(("com-port-only", v));
    // D-36: voice getting ready (the model downloading once) and not available
    let mut v = view(vec![]);
    v.board = BoardState::NotPluggedIn { elsewhere: 0 };
    v.voice = crate::service::VoiceState::Preparing;
    states.push(("voice-preparing", v));
    let mut v = view(vec![]);
    v.board = BoardState::NotPluggedIn { elsewhere: 0 };
    v.voice = crate::service::VoiceState::Unavailable(
        "the speech model could not be downloaded (offline)".into(),
    );
    states.push(("voice-unavailable", v));

    states.push((
        "one-online",
        view(vec![b(
            a,
            found("192.168.0.104"),
            Status::Online,
            Some(12),
            0,
        )]),
    ));
    states.push((
        "one-live",
        view(vec![b(
            a,
            found("192.168.0.104"),
            Status::Online,
            Some(38),
            2,
        )]),
    ));
    states.push((
        "pairing-code",
        view(vec![b(
            a,
            found("192.168.0.104"),
            Status::ShowCode("042117".into()),
            None,
            0,
        )]),
    ));
    states.push((
        "waiting-for-pair",
        view(vec![b(
            a,
            found("192.168.0.104"),
            Status::WaitingForApproval,
            None,
            0,
        )]),
    ));
    let mut v = view(vec![b(
        a,
        found("192.168.0.104"),
        Status::Online,
        Some(12),
        0,
    )]);
    v.capture_allowed = false;
    states.push(("screen-recording", v));

    // Two boards, as on the owner's Mac: one paired and online, one asking for Pair.
    states.push((
        "two-boards",
        view(vec![
            b(a, found("192.168.0.104"), Status::Online, Some(14), 0),
            b(
                bb,
                found("192.168.0.115"),
                Status::WaitingForApproval,
                None,
                0,
            ),
        ]),
    ));

    // The board's WiFi, as it says itself (owner 2026-12-18: "show which wifi network the board is
    // connected to"): this computer's network with a strong signal; the home's other network with a weak
    // one; on its own WiFi only; a long name; and not answered yet.
    let wifi = |ssid: &str, rssi: i32| crate::service::BoardWifi {
        joined: true,
        ssid: ssid.into(),
        rssi,
        own: "ESP32-HID-4C39EC".into(),
        ip: "192.168.0.114".into(),
        name: String::new(),
        minis: None,
    };
    let net = |board: &str, here: bool| hidfi_core::proto::NetFacts {
        board: board.into(),
        here,
        computer: "ARVISANTU".into(),
        subnets: vec![],
    };
    let mut s1 = b(a, found("192.168.0.114"), Status::Online, Some(12), 0);
    s1.wifi = Some(wifi("ARVISANTU", -48));
    s1.net = Some(net("ARVISANTU", true));
    let mut s2 = b(bb, found("192.168.1.40"), Status::Online, Some(40), 0);
    s2.wifi = Some(wifi("ARVISANTU_EXT", -81));
    s2.net = Some(net("ARVISANTU_EXT", false));
    states.push(("wifi-same-and-other", view(vec![s1, s2])));
    let mut s3 = b(a, found("192.168.4.1"), Status::Online, Some(9), 0);
    s3.wifi = Some(crate::service::BoardWifi {
        joined: false,
        own: "ESP32-HID-4C39EC".into(),
        ..Default::default()
    });
    let mut s4 = b(bb, found("192.168.0.115"), Status::Online, Some(15), 0);
    s4.wifi = Some(wifi(
        "The very long name of a guest network <b>upstairs</b> & more",
        -60,
    ));
    let s5 = b(c, found("192.168.0.130"), Status::Online, Some(15), 0);
    states.push(("wifi-own-long-unknown", view(vec![s3, s4, s5])));

    // A name people recognise (owner: "people can't remember MAC"): named and just renamed; a rename the board
    // refused; one this computer is not paired with (cannot name it from here).
    let mut n1 = b(a, found("192.168.0.114"), Status::Online, Some(12), 0);
    n1.wifi = Some(crate::service::BoardWifi {
        name: "Studio".into(),
        ..wifi("ARVISANTU", -50)
    });
    n1.renamed = Some(Ok("Studio".into()));
    let mut n2 = b(bb, found("192.168.0.115"), Status::Online, Some(14), 0);
    n2.wifi = Some(wifi("ARVISANTU", -58));
    n2.renamed = Some(Err(
        "the board's firmware is too old to be named from here - update it first".into(),
    ));
    let mut n3 = b(
        c,
        found("192.168.0.130"),
        Status::WaitingForApproval,
        None,
        0,
    );
    n3.wifi = Some(wifi("ARVISANTU", -62));
    states.push(("board-names", view(vec![n1, n2, n3])));

    // HID-Fi Pocket: the code for a phone, in each state a person can meet.
    let pk = |p: Option<crate::service::PocketView>| {
        let mut v = view(vec![b(
            a,
            found("192.168.0.114"),
            Status::Online,
            Some(12),
            0,
        )]);
        v.pocket = p;
        v
    };
    let url = "http://192.168.0.100:47803/p/0123456789abcdef0123456789abcdef/".to_string();
    let ready = |shortcut: Result<(), String>, ai: Option<&str>, left: i64| {
        crate::service::PocketView::Ready {
            url: url.clone(),
            until: if left >= 0 {
                std::time::Instant::now() + std::time::Duration::from_secs(left as u64)
            } else {
                std::time::Instant::now() - std::time::Duration::from_secs((-left) as u64)
            },
            boards: 1,
            shortcut,
            ai: ai.map(str::to_string),
        }
    };
    states.push((
        "pocket-preparing",
        pk(Some(crate::service::PocketView::Preparing)),
    ));
    states.push(("pocket-ready", pk(Some(ready(Ok(()), Some("Claude"), 600)))));
    states.push((
        "pocket-ready-no-shortcut",
        pk(Some(ready(Err("Only a Mac can sign a Shortcut (Apple's rule) - the Home Screen icon works from here.".into()), None, 90))),
    ));
    states.push(("pocket-ran-out", pk(Some(ready(Ok(()), None, -5)))));
    states.push((
        "pocket-failed",
        pk(Some(crate::service::PocketView::Failed(
            "No board here is on a WiFi network yet, so a phone could not reach it. Let a board join your WiFi \
             (its dashboard, Setup), then try again."
                .into(),
        ))),
    ));

    // Everything at once: updates, a slow link, one not answering, one not on
    // the network, a paired board elsewhere, and the Companion's own update.
    let mut slow = b(c, found("192.168.0.130"), Status::Online, Some(184), 0);
    slow.link.spread_ms = Some(120);
    let mut silent = b(d, found("192.168.0.140"), Status::Online, Some(22), 0);
    silent.link.failing = 3;
    let mut v = view(vec![
        b(a, found("192.168.0.104"), Status::Online, Some(12), 1),
        b(bb, found("192.168.0.115"), Status::Online, Some(64), 0),
        slow,
        silent,
        b(
            "DCB4D9AA0001",
            BoardState::NotOnNetwork,
            Status::Connecting,
            None,
            0,
        ),
        b(
            "DCB4D9AA0002",
            found("192.168.0.150"),
            Status::PairingExpired,
            None,
            0,
        ),
    ]);
    v.remembered = vec![Remembered {
        mac: "DCB4D9BEEF01".into(),
        url: Some("http://192.168.0.160".into()),
        usb: None,
    }];
    v.updates.boards = vec![
        upd(a, offer("4.2", false, true), Job::Idle),
        upd(
            bb,
            offer("4.2", false, true),
            Job::Downloading {
                bytes: 760_000,
                total: 1_802_848,
                paused: false,
            },
        ),
        upd(c, offer("4.2", true, false), Job::Idle),
    ];
    v.updates.companion = CompUpd::Available {
        to: "4.2.0".into(),
        size: 4_705_358,
    };
    {
        use crate::minis::OnCable::*;
        let one = |m: crate::minis::MinisView| View {
            minis: m.into(),
            ..view(vec![b(
                a,
                found("192.168.0.104"),
                Status::Online,
                Some(12),
                0,
            )])
        };
        let thing = |k: &str, n: &str| serde_json::json!({"kind": k, "name": n});
        let node = |no: i32, mac: &str, name: &str, room: &str, t: Vec<serde_json::Value>| serde_json::json!({"node": no, "mac": mac, "name": name, "room": room, "things": t});
        states.push((
            "mini-new",
            one(minis(
                true,
                serde_json::json!([]),
                vec![("0A0B0C000001", New, false, None)],
            )),
        ));
        // Two new ones that look the same: their lights tell them apart. One is being set up, one was said not to be one.
        let mut m = minis(
            true,
            serde_json::json!([node(
                1,
                "0a0b0c000011",
                "Hall",
                "Upstairs",
                vec![thing("mic", "Microphone"), thing("sign", "Sign")]
            )]),
            vec![
                ("0A0B0C000001", New, false, None),
                ("0A0B0C000002", New, true, None),
                ("0A0B0C000003", New, true, None),
                (
                    "0A0B0C000004",
                    New,
                    false,
                    Some((true, "Cancelled. You can start again at any time.")),
                ),
            ],
        );
        m.cables[1].blinking = true;
        m.cables[0].version = Some("1.0.0".into());
        (m.blinking, m.hidden) = (vec![1], 1);
        states.push(("minis-which-one", one(m)));
        for (name, how) in [
            ("hidfi-blink-asked", crate::service::Blinking::Asked),
            ("hidfi-blinks", crate::service::Blinking::On),
            (
                "hidfi-cannot-blink",
                crate::service::Blinking::No(
                    "Its firmware cannot blink yet. Update this HID-Fi first.".into(),
                ),
            ),
        ] {
            let mut v = one(Default::default());
            v.blinks.insert(a.into(), how);
            states.push((name, v));
        }
        states.push((
            "mini-no-hidfi-yet",
            one(minis(
                false,
                serde_json::json!([]),
                vec![("0A0B0C000001", New, false, None)],
            )),
        ));
        states.push(("minis-many", one(minis(true, serde_json::json!([
            node(1, "0a0b0c000011", "Hall", "Hall", vec![thing("mic", "Microphone"), thing("light", "Hall light")]),
            node(2, "0a0b0c000012", "Living room by the big window", "Living room upstairs", vec![thing("light", "Ceiling light"), thing("light", "Reading light"), thing("switch", "Fan"), thing("number", "Curtain"), thing("number", "Heating"), thing("switch", "Water pump"), thing("switch", "Socket"), thing("number", "Temperature")]),
            node(3, "0a0b0c000013", "Buttons", "", vec![])]), vec![
            ("0A0B0C000001", New, true, None),
            ("0A0B0C000002", Others, false, Some((false, "It did not answer."))),
            ("0A0B0C000003", Unusable("Another program is using this Mini's cable. Close it, then plug the Mini in again.".into()), false, None),
            ("0A0B0C000011", Ours(1), false, Some((true, "Hall belongs to your home now. You can unplug it.")))]))));
        let near = |mac: &str, busy, note: Option<&str>, ask| crate::minis::OnNet {
            mac: mac.into(),
            busy,
            note: note.map(|t| (false, t.into())),
            ask,
            forgot: false,
        };
        let two = |m: crate::minis::MinisView| View {
            minis: m.into(),
            ..view(vec![
                b(a, found("192.168.0.104"), Status::Online, Some(12), 0),
                b(bb, found("192.168.0.115"), Status::Online, Some(15), 0),
            ])
        };
        let mut m = minis(
            false,
            serde_json::json!([]),
            vec![("0A0B0C000001", New, false, None)],
        );
        m.boards = vec![near(a, false, None, false)];
        states.push(("mini-choose-hidfi", one(m.clone())));
        m.boards = vec![
            near(a, false, Some("It belongs to another home."), true),
            near(
                bb,
                false,
                Some("This HID-Fi needs an update before it can work with Minis."),
                false,
            ),
        ];
        states.push(("mini-hidfi-elsewhere", two(m)));
        let mut m = minis(
            true,
            serde_json::json!([node(
                1,
                "0a0b0c000011",
                "Hall",
                "Upstairs",
                vec![thing("mic", "Microphone")]
            )]),
            vec![],
        );
        m.tasks = Some(true);
        m.boards = vec![near(bb, true, None, false)];
        states.push(("minis-second-hidfi", two(m.clone())));
        // One of the home's own HID-Fis was reset; another one could join as well: first things first
        m.waiting = true;
        m.boards = vec![near(bb, false, None, false), near(a, false, None, false)];
        m.boards[1].forgot = true;
        states.push(("minis-hidfi-forgot", two(m)));
        let mut m = minis(
            true,
            serde_json::json!([node(
                1,
                "0a0b0c000011",
                "Hall",
                "Upstairs",
                vec![thing("mic", "Microphone")]
            )]),
            vec![],
        );
        m.tasks = Some(false);
        m.waiting = true;
        states.push(("minis-not-told-yet", one(m)));
        {
            use hidfi_mini::home::Seen;
            let mic =
                || serde_json::json!({"kind": "mic", "name": "Microphone", "set": true, "no": 9});
            let known = |seen, mic, minutes| crate::minis::line::Known {
                seen,
                mic,
                minutes,
                version: Some(0x000100),
                via: (seen == Seen::There).then_some(0xDCB4_D90A_0BB8),
            };
            let mut m = minis(
                true,
                serde_json::json!([
                    node(1, "0a0b0c000011", "Hall", "Upstairs", vec![mic()]),
                    node(
                        2,
                        "0a0b0c000012",
                        "Kitchen",
                        "Kitchen",
                        vec![mic(), thing("light", "Lamp")]
                    ),
                    node(3, "0a0b0c000013", "Garden", "Garden", vec![mic()]),
                    node(4, "0a0b0c000014", "Attic", "", vec![mic()]),
                    node(5, "0a0b0c000015", "Buttons", "Hall", vec![])
                ]),
                vec![],
            );
            m.there = [
                (1, known(Seen::There, Some(true), 0)),
                (2, known(Seen::There, Some(false), 0)),
                (3, known(Seen::Away, Some(true), 200)),
                (4, known(Seen::Silent, None, 0)),
            ]
            .into();
            states.push(("minis-there-or-not", one(m.clone())));
            use crate::minis::line::Last;
            m.tasks = Some(false);
            m.last = [
                (1, (Last::NeedsOk, LAST_OK / 1000)),
                (2, (Last::NotUnderstood, LAST_OK / 1000)),
                (5, (Last::Done, LAST_OK / 1000)),
            ]
            .into();
            states.push(("minis-last-request", one(m.clone())));
            m.tasks = Some(true);
            m.last = [
                (1, (Last::OnScreen, LAST_OK / 1000)),
                (2, (Last::Stopped, LAST_OK / 1000)),
            ]
            .into();
            states.push(("minis-question-on-screen", one(m)));
        }
        let mut m = minis(true, serde_json::json!([node(1, "0a0b0c000011", "Hall", "Upstairs", vec![thing("mic", "Microphone")])]), vec![
            ("0A0B0C000021", Else, false, None), ("0A0B0C000022", Else, true, None), ("0A0B0C000023", Else, false, Some((false, "This is an ESP32-S3, a HID-Fi's chip. A Mini needs an ESP32-C3. Nothing was changed."))), ("0A0B0C000011", Ours(1), false, None)]);
        m.program = Some("0.2");
        m.cables[1].making = Some(42);
        m.cables[3].version = Some("0.1".into());
        states.push(("minis-new-chips", one(m)));
        let mut m = minis(
            true,
            serde_json::json!([
                node(1, "0a0b0c000011", "Hall", "Upstairs", vec![]),
                node(2, "0a0b0c000012", "Kitchen", "Kitchen", vec![]),
                node(3, "0a0b0c000013", "Attic", "", vec![])
            ]),
            vec![],
        );
        (m.program, m.old) = (Some("0.2"), 3);
        m.news = "It hears better in a loud room.";
        states.push(("minis-old", one(m.clone())));
        m.update = Some(crate::minis::Update {
            percent: 40,
            done: 0,
            of: 3,
            gave_up: vec![],
        });
        states.push(("minis-update-coming", one(m.clone())));
        m.update = Some(crate::minis::Update {
            percent: 100,
            done: 1,
            of: 3,
            gave_up: vec![2],
        });
        states.push(("minis-update-one-back", one(m.clone())));
        (m.old, m.update) = (
            0,
            Some(crate::minis::Update {
                percent: 100,
                done: 3,
                of: 3,
                gave_up: vec![],
            }),
        );
        states.push(("minis-update-done", one(m)));
        let mut here = b(a, found("192.168.0.104"), Status::Online, Some(12), 0);
        here.wifi = Some(crate::service::BoardWifi {
            joined: true,
            ssid: "HOME".into(),
            rssi: -50,
            minis: Some(3),
            ..Default::default()
        });
        states.push((
            "minis-home-elsewhere",
            View {
                minis: std::sync::Arc::new(crate::minis::MinisView {
                    not_opened: Some(
                        "This code does not belong to this file. Look at both again.".into(),
                    ),
                    ..Default::default()
                }),
                ..view(vec![here])
            },
        ));
        let mut m = minis(
            true,
            serde_json::json!([node(
                1,
                "0a0b0c000011",
                "Hall",
                "Upstairs",
                vec![thing("mic", "Microphone")]
            )]),
            vec![],
        );
        states.push(("minis-home-here", one(m.clone())));
        m.saved = Some((
            "/Users/me/Downloads/HID-Fi home.hidfi-home".into(),
            "7K2M-X4QR-0ABC-DEFG-HJKM".into(),
        ));
        states.push(("minis-home-saved", one(m)));
        {
            use hidfi_mini::home::Seen;
            let rooms = [
                "Hall", "Kitchen", "Bedroom", "Garden", "Attic", "Office", "Bath",
            ];
            let all: Vec<serde_json::Value> = (1..=47).map(|i| node(i, &format!("0a0b0c0001{i:02x}"), &format!("Mini {i}"), rooms[i as usize % 7], vec![serde_json::json!({"kind": "mic", "name": "Microphone", "set": true, "no": 9}), thing("light", if i == 20 { "Reading lamp" } else { "Light" })])).collect();
            let mut m = minis(true, serde_json::Value::Array(all), vec![]);
            m.there = (1..=47)
                .map(|i| {
                    (
                        i,
                        crate::minis::line::Known {
                            seen: if i == 30 { Seen::Away } else { Seen::There },
                            mic: Some(i != 8),
                            minutes: 7,
                            via: Some(0x68EE_8F00_0001),
                            version: Some(0x000100),
                        },
                    )
                })
                .collect();
            states.push(("minis-47", one(m)));
        }
        {
            let mut late = node(
                1,
                "0a0b0c000011",
                "Hall Mini",
                "Upstairs",
                vec![thing("mic", "Microphone")],
            );
            let mut now = node(
                2,
                "0a0b0c000012",
                "Kitchen Mini",
                "Kitchen",
                vec![thing("light", "Lamp")],
            );
            late["old"] = true.into();
            now["old"] = true.into();
            let m = minis(
                true,
                serde_json::json!([late, now]),
                vec![("0A0B0C000012", crate::minis::OnCable::Others, false, None)],
            );
            states.push(("minis-new-keys", one(m)));
        }
        states.push((
            "minis-damaged",
            one(crate::minis::MinisView {
                damaged: true,
                ..Default::default()
            }),
        ));
    }
    states.push(("mixed", v.clone()));
    // The same, with nothing needing the person (a filter that matches nothing).
    let mut calm = v;
    calm.boards.retain(|b| b.mac != "DCB4D9AA0002");
    states.push(("mixed-no-attention", calm));

    // Updates in every hand: one downloaded and waiting, one cable update that
    // stopped part way, two offered over the air.
    let mut v = view(vec![
        b(a, found("192.168.0.104"), Status::Online, Some(12), 0),
        b(bb, found("192.168.0.115"), Status::Online, Some(15), 0),
        b(c, found("192.168.0.130"), Status::Online, Some(20), 0),
        b(d, found("192.168.0.140"), Status::Online, Some(25), 0),
    ]);
    v.updates.boards = vec![
        upd(a, offer("4.2", false, true), Job::Ready),
        BoardUpd {
            resumable: Some("writing the new firmware (2 of 4)".into()),
            ..upd(bb, offer("4.2", false, false), Job::Stopped)
        },
        upd(c, offer("4.2", false, true), Job::Idle),
        upd(d, offer("4.2", false, true), Job::Idle),
    ];
    states.push(("updating", v));

    // Two pairings that did not complete: pair both again at once.
    states.push((
        "pair-again-two",
        view(vec![
            b(
                a,
                found("192.168.0.104"),
                Status::PairingFailed,
                Some(12),
                0,
            ),
            b(
                bb,
                found("192.168.0.115"),
                Status::PairingExpired,
                Some(14),
                0,
            ),
        ]),
    ));

    let mut v = view(vec![b(
        a,
        found("192.168.0.104"),
        Status::Online,
        Some(12),
        0,
    )]);
    v.updates.checking = true;
    states.push(("checking", v));

    // What "Check for updates" answers: nothing newer; a board to update; no internet.
    let two = || {
        view(vec![
            b(a, found("192.168.0.104"), Status::Online, Some(12), 0),
            b(bb, found("192.168.0.115"), Status::Online, Some(14), 0),
        ])
    };
    let mut v = two();
    v.updates.answered = true;
    v.updates.latest = Some("4.2".into());
    v.updates.boards = vec![
        upd(a, Offer::UpToDate, Job::Idle),
        upd(bb, Offer::UpToDate, Job::Idle),
    ];
    states.push(("checked-up-to-date", v));
    let mut v = two();
    v.updates.answered = true;
    v.updates.latest = Some("4.2".into());
    v.updates.boards = vec![
        upd(a, Offer::UpToDate, Job::Idle),
        upd(
            bb,
            offer("4.2", false, true),
            Job::Failed {
                why: crate::updates::CUT.into(),
            },
        ),
    ];
    states.push(("checked-after-a-cut-update", v));
    let mut v = two();
    v.updates.answered = true;
    v.updates.problem = Some("no answer from the update server".into());
    states.push(("check-failed", v));
    // Unplugged, or off the WiFi, in the middle of an update.
    let mut v = two();
    v.updates.boards = vec![
        upd(a, Offer::UpToDate, Job::Idle),
        upd(
            bb,
            offer("4.2", false, true),
            Job::Lost {
                bytes: 760_000,
                total: 1_802_848,
            },
        ),
    ];
    states.push(("update-lost", v));

    let mut v = view(vec![b(
        a,
        found("192.168.0.104"),
        Status::Online,
        Some(12),
        0,
    )]);
    v.updates.companion = CompUpd::Ready {
        to: "4.2.0".into(),
        path: "/tmp/HID-Fi-Companion-4.2.0-macos.dmg".into(),
    };
    states.push(("companion-ready", v));

    let mut v = view(vec![b(
        a,
        found("192.168.0.104"),
        Status::Online,
        Some(12),
        0,
    )]);
    v.sound.state = Some(State {
        system: Share::Unavailable("System Audio Recording is not allowed".into()),
        mic: Share::Unavailable("Microphone access is not allowed for HID-Fi Companion".into()),
    });
    v.sound.mic = true;
    states.push(("sound-blocked", v));
    let mut v = view(vec![b(
        a,
        found("192.168.0.104"),
        Status::Online,
        Some(12),
        0,
    )]);
    v.other_ai = Some("/Applications/HID-Fi Companion.app/Contents/MacOS/hidfi-companion".into());
    states.push(("other-ai", v));

    // Fifty boards: the grid, the filter, the counts.
    let fifty: Vec<BoardView> = (0..50)
        .map(|i| {
            let s = match i % 7 {
                0 => Status::WaitingForApproval,
                1 => Status::Reconnecting,
                _ => Status::Online,
            };
            b(
                &format!("DCB4D9{i:06X}"),
                found(&format!("10.0.{}.{}", i / 200, i % 200 + 2)),
                s,
                Some(8 + (i as u32 * 7) % 190),
                usize::from(i % 11 == 0),
            )
        })
        .collect();
    states.push(("fifty", view(fifty)));

    // Names and text a page must show as text.
    let mut v = view(vec![b(
        a,
        found("192.168.0.104"),
        Status::Problem("<img src=x onerror=window.__pwned=1> & \"quotes\"".into()),
        Some(12),
        0,
    )]);
    v.name = "<script>window.__pwned=1</script>Mac".into();
    states.push(("markup", v));

    // Recovery mode (docs/RECOVERY_MODE.md): BOOT held 8 s on the board.
    let info = |stored: usize, vault_pin: bool| crate::recovery::Info {
        mac: bb.into(),
        firmware: "hid_fi_v4.3".into(),
        left_s: 287,
        ssid: "ESP32-HID-09F7C8".into(),
        open: false,
        generated: true,
        pin_set: true,
        stored,
        vault_pin,
    };
    let rec = |info: Option<crate::recovery::Info>, busy: bool, note: Option<(bool, String)>| {
        let mut v = view(vec![b(
            bb,
            found("192.168.0.103"),
            Status::Online,
            Some(14),
            0,
        )]);
        v.recovery = vec![crate::recovery::RecView {
            mac: bb.into(),
            closes: info
                .as_ref()
                .map(|_| std::time::Instant::now() + std::time::Duration::from_secs(287)),
            info,
            busy,
            note,
        }];
        v
    };
    states.push(("recovery-open", rec(Some(info(0, true)), false, None)));
    states.push(("recovery-erases", rec(Some(info(2, false)), false, None)));
    states.push(("recovery-asking", rec(None, true, None)));
    // D-22: a board with the AI agent link on (D-20). Its own USB serial is there, as recovery mode's is; the app's
    // real recovery worker asks it, the link answers no_session - and the card must not say "Recovery mode".
    // Made by running the worker, not by hand: a hand-made recovery state is how the bug got past the window tests.
    states.push(("agent-link-on", {
        let mut v = rec(None, false, None);
        v.recovery = agent_link_views(bb);
        v
    }));

    // Two boards, one in recovery mode: which one must be clear at a glance.
    let mut v = rec(Some(info(0, true)), false, None);
    v.boards
        .insert(0, b(a, found("192.168.0.104"), Status::Online, Some(12), 0));
    states.push(("recovery-two-boards", v));

    // Factory reset (docs/FACTORY_RESET.md): which way it would go, and a reset running.
    use crate::factory::{Path, ResetView, StepState::*};
    let one = |status: Status, board: BoardState| view(vec![b(bb, board, status, Some(14), 0)]);
    states.push((
        "factory-paired",
        one(Status::Online, found("192.168.0.103")),
    ));
    states.push((
        "factory-request",
        one(Status::PairingExpired, found("192.168.0.103")),
    ));
    states.push((
        "factory-unreachable",
        one(Status::Connecting, BoardState::NotOnNetwork),
    ));
    let job = |path: Path,
               steps: &[(&'static str, crate::factory::StepState)],
               note: &str,
               result: Option<bool>,
               left: Option<u64>| {
        let mut v = one(
            if path == Path::Paired {
                Status::Online
            } else {
                Status::PairingExpired
            },
            found("192.168.0.103"),
        );
        v.factory = vec![ResetView {
            mac: bb.into(),
            path,
            steps: steps.to_vec(),
            note: note.into(),
            result,
            left_s: left,
        }];
        v
    };
    states.push((
        "factory-running",
        job(
            Path::Paired,
            &[
                ("Asking the board", Done),
                ("Restarting with its USB link", Done),
                ("Erasing over USB", Doing),
                ("Restarting as new", Todo),
            ],
            "",
            None,
            None,
        ),
    ));
    states.push(("factory-waiting", job(Path::Request, &[("Asking the board", Done),
        ("Waiting for approval on your phone", Doing), ("Erasing and restarting as new", Todo)],
        "Open the board's dashboard on your phone: it asks you to approve \"Studio PC\". Nothing changes until you do.",
        None, Some(95))));
    states.push(("factory-done", job(Path::Paired, &[("Asking the board", Done), ("Restarting with its USB link", Done),
        ("Erasing over USB", Done), ("Restarting as new", Done)],
        "Erased. The board restarted as new: join its WiFi ESP32-HID-09F7C8 again to set it up.", Some(true), None)));
    states.push(("factory-failed", job(Path::Paired, &[("Asking the board", Failed), ("Restarting with its USB link", Todo),
        ("Erasing over USB", Todo), ("Restarting as new", Todo)],
        "An update is running on the board. Try again when it has finished. Nothing was changed.", Some(false), None)));

    // D-14: the board and this computer on two networks of one home.
    let apart = |computer: &str, bring: Option<hidfi_agent::session::Bring>| {
        let mut x = b(bb, found("192.168.1.11"), Status::Online, Some(18), 0);
        x.net = Some(hidfi_core::proto::NetFacts {
            board: "ARVISANTU".into(),
            here: false,
            computer: computer.into(),
            subnets: vec![],
        });
        x.bring = bring;
        view(vec![x])
    };
    states.push(("two-networks", apart("ARVISANTU C6", None)));
    states.push(("two-networks-unknown", apart("", None)));
    states.push((
        "two-networks-busy",
        apart("ARVISANTU C6", Some(hidfi_agent::session::Bring::Busy(1))),
    ));
    states.push((
        "two-networks-moving",
        apart(
            "ARVISANTU C6",
            Some(hidfi_agent::session::Bring::Moving("ARVISANTU C6".into())),
        ),
    ));
    let mut last = b(bb, BoardState::NotOnNetwork, Status::Connecting, None, 0);
    last.last_net = Some("ARVISANTU C6".into());
    states.push(("not-reachable-last-on", view(vec![last])));
    states
}

/// One line per state, as tests/golden/companion_window_states.tsv holds them.
/// The version is left out: it changes with every release, the page does not.
pub fn golden() -> String {
    all()
        .into_iter()
        .map(|(name, v)| {
            let mut j = super::model(&v).json;
            j["computer"]["version"] = "TEST".into();
            // Recovery mode's countdown is the clock's; the page only needs a value.
            if let Some(bs) = j["boards"].as_array_mut() {
                for b in bs {
                    if b["recovery"]["left_s"].is_number() {
                        b["recovery"]["left_s"] = 287.into();
                    }
                }
            }
            format!("{name}\t{j}\n")
        })
        .collect()
}

/// What the app's recovery worker leaves in the window's view for a board whose own USB serial is the AI agent
/// link: it asks, the link answers as the firmware does without a session (agent_link.h), and the worker decides.
fn agent_link_views(mac: &str) -> Vec<crate::recovery::RecView> {
    use crate::recovery::{DynPort, Link, Ports, RecError, Worker};
    use hidfi_flash::port::Port;
    use std::sync::{Arc, Mutex};

    #[derive(Default)]
    struct AgentLinkPort {
        out: Vec<u8>,
        asked: Arc<Mutex<bool>>,
    }
    impl Port for AgentLinkPort {
        fn write_all(&mut self, data: &[u8]) -> std::io::Result<()> {
            if data.contains(&b'\n') {
                *self.asked.lock().unwrap_or_else(|e| e.into_inner()) = true;
                self.out.extend_from_slice(
                    b"{\"status\":\"error\",\"reply\":\"no_session\",\"message\":\"Send {\\\"op\\\":\\\"hello\\\"} first\"}\n",
                );
            }
            Ok(())
        }
        fn read(&mut self, buf: &mut [u8], timeout_ms: u32) -> std::io::Result<usize> {
            if self.out.is_empty() {
                std::thread::sleep(std::time::Duration::from_millis(timeout_ms.min(5) as u64));
                return Ok(0);
            }
            let n = buf.len().min(self.out.len());
            buf[..n].copy_from_slice(&self.out[..n]);
            self.out.drain(..n);
            Ok(n)
        }
        fn set_dtr(&mut self, _on: bool) -> std::io::Result<()> {
            Ok(())
        }
        fn set_rts(&mut self, _on: bool) -> std::io::Result<()> {
            Ok(())
        }
        fn set_baud(&mut self, _baud: u32) -> std::io::Result<()> {
            Ok(())
        }
        fn sleep_ms(&mut self, _ms: u32) {}
    }
    struct AgentLinkPorts(Arc<Mutex<bool>>);
    impl Ports for AgentLinkPorts {
        fn find(&self, _m: &hidfi_core::discovery::Mac) -> Option<String> {
            Some("/dev/agent-link".into())
        }
        fn open(&self, _p: &str) -> Result<Link<DynPort>, RecError> {
            Link::new(DynPort(Box::new(AgentLinkPort {
                out: Vec::new(),
                asked: self.0.clone(),
            })))
        }
    }

    let asked = Arc::new(Mutex::new(false));
    let state = Arc::new(Mutex::new(Vec::new()));
    let w = Worker::start(
        Box::new(AgentLinkPorts(asked.clone())),
        state.clone(),
        || {},
    );
    w.present(vec![hidfi_core::discovery::Mac::parse(mac).expect("a MAC")]);
    let end = std::time::Instant::now() + std::time::Duration::from_secs(5);
    while std::time::Instant::now() < end {
        let done = *asked.lock().unwrap_or_else(|e| e.into_inner())
            && state
                .lock()
                .unwrap_or_else(|e| e.into_inner())
                .iter()
                .all(|r| !r.busy);
        if done {
            break;
        }
        std::thread::sleep(std::time::Duration::from_millis(10));
    }
    let v = state.lock().unwrap_or_else(|e| e.into_inner()).clone();
    v
}

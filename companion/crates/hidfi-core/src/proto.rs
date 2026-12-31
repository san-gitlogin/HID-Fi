//! Messages on `POST /api/companion`, the board endpoint the app speaks to.
//! The flow is in `companion/DESIGN.md`; this file is its exact shape.
//!
//! Requests are built only through these types, so a field can never be
//! misspelt on the wire. Replies are parsed leniently in what they may *add*
//! (unknown fields are ignored, so a newer board does not break an older app)
//! and strictly in what they carry: every hex value is length-checked here,
//! before anything uses it.

use serde::{Deserialize, Serialize};

pub const PROTOCOL: u32 = 1;
/// The board refuses longer bodies before copying them.
pub const MAX_BODY: usize = 768;
/// A keyboard layout is longer; only boards that take one (D-56) are sent it, and they allow this much.
pub const MAX_KEYS_BODY: usize = 1100;
pub const MAX_NAME: usize = 32;

fn is_zero(v: &u32) -> bool {
    *v == 0
}

#[derive(Serialize, Debug, Clone, PartialEq, Eq)]
#[serde(tag = "op", rename_all = "snake_case")]
pub enum Request {
    Hello {
        v: u32,
        id: String,
        name: String,
        a_pub: String,
        commit: String,
    },
    State {
        id: String,
    },
    Reveal {
        id: String,
        n_a: String,
    },
    Chal {
        id: String,
    },
    Beat {
        id: String,
        port: u16,
        fp: String,
        tn: String,
        chal: String,
        mac: String,
        /// This computer's own address on the way to the board (D-10, docs/DECISIONS.md).
        /// The board compares it with where the request came from: different means a
        /// router in between, so the computer is on another network and does not anchor
        /// the board's. Empty when unknown. Not secret, so outside the MAC.
        via: String,
        /// D-33: this computer's router, an id of its gateway's MAC (hidfi_agent::router). The
        /// board names this computer's network only by subnet AND router. 0 (unknown) is left
        /// out, as Companions before it sent nothing. Not secret, so outside the MAC.
        #[serde(skip_serializing_if = "is_zero")]
        rt: u32,
        /// D-36: this computer's voice page is serving (its HTTPS started). Left out when not, so the
        /// board reads an older Companion - which has no voice page - the same as "no": the dashboard
        /// then says to update the Companion instead of opening a page that cannot connect (seen on
        /// the owner's iPhone, 2026-12-17). Not secret, so outside the MAC.
        #[serde(skip_serializing_if = "std::ops::Not::not")]
        voice: bool,
    },
    /// An update action for the board this computer is paired with
    /// (hid_fi/ota.h, compOta): check, from (relay), install, cancel, apply,
    /// download_mode. `url` is empty except for `from`.
    Ota {
        id: String,
        act: String,
        url: String,
        chal: String,
        mac: String,
    },
    /// A factory reset asked by this paired computer (docs/FACTORY_RESET.md): the
    /// board restarts with its USB link open and answers with a one-use token the
    /// erase must be signed over, down that cable.
    Reset {
        id: String,
        chal: String,
        mac: String,
    },
    /// A factory reset asked by a computer that is not paired; the owner approves
    /// on the dashboard, behind the PIN.
    ResetRequest {
        name: String,
    },
    /// How that request stands: pending, declined, approved or unknown.
    ResetRequestStatus {
        request: String,
    },
    /// D-14 (docs/DECISIONS.md): move the board to the saved network this computer's
    /// address is on. Proven like an update; `force` moves it even while someone is
    /// using it right on its network (the board asks first otherwise: `busy`).
    /// A name people recognise for the board (compName): `name_hex` is the name's UTF-8 as hex.
    Name {
        id: String,
        name_hex: String,
        chal: String,
        mac: String,
    },
    /// "Which one is this?": its light blinks for 10 s (companion.h compBlink).
    Blink {
        id: String,
        on: bool,
        chal: String,
        mac: String,
    },
    /// This board becomes the HID-Fi of this computer's home of Minis (companion.h compHome): one message of the
    /// cable's talk, sealed for this challenge alone (hidfi_mini::home::Tunnel).
    Home {
        id: String,
        chal: String,
        #[serde(rename = "box")]
        sealed: String,
    },
    /// D-56: this computer's keyboard layout, for the board on its own USB (companion.h compKeys). `map` is
    /// hidfi_keys' table, `name_hex` the layout's name as hex.
    Keys {
        id: String,
        map: String,
        name_hex: String,
        chal: String,
        mac: String,
    },
    Bring {
        id: String,
        via: String,
        /// D-33: this computer's router, an id of its gateway's MAC (hidfi_agent::router). The
        /// board names this computer's network only by subnet AND router. 0 (unknown) is left
        /// out, as Companions before it sent nothing. Not secret, so outside the MAC.
        #[serde(skip_serializing_if = "is_zero")]
        rt: u32,
        force: bool,
        chal: String,
        mac: String,
    },
}

/// D-14: where the board is against where this computer is, from each heartbeat's
/// answer. `computer` is the board's own saved network holding this computer's
/// address, "" when it has none there (never a guess).
#[derive(Debug, Clone, Default, PartialEq, Eq, Deserialize, Serialize)]
pub struct NetFacts {
    #[serde(default)]
    pub board: String,
    #[serde(default)]
    pub here: bool,
    #[serde(default)]
    pub computer: String,
    /// Each saved network's subnet as "a.b.c.d/m.m.m.m": where to look for the board if
    /// it moves to another of them and its old address goes stale.
    #[serde(default)]
    pub subnets: Vec<String>,
}

impl Request {
    pub fn to_body(&self) -> String {
        let s = serde_json::to_string(self).expect("plain structs always serialise");
        let most = match self {
            Request::Keys { .. } => MAX_KEYS_BODY,
            _ => MAX_BODY,
        };
        debug_assert!(
            s.len() <= most,
            "request over the board's limit: {}",
            s.len()
        );
        s
    }
}

/// A computer name the board can store and the dashboard can show: printable,
/// at most 32 bytes, cut on a character boundary. Never empty.
pub fn clean_name(raw: &str) -> String {
    let mut out = String::new();
    for c in raw.chars() {
        let c = if c.is_control() { ' ' } else { c };
        if out.len() + c.len_utf8() > MAX_NAME {
            break;
        }
        out.push(c);
    }
    let t = out.trim();
    if t.is_empty() {
        "Computer".to_string()
    } else {
        t.to_string()
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum PairState {
    /// The board has never heard of this id, or it expired.
    None,
    /// Waiting for someone to tap Pair on the dashboard.
    Pending,
    /// The board has chosen its key; the app should reveal and show the code.
    Confirm,
    /// The code is on both screens; waiting for it to be typed on the phone.
    CodeShown,
    Paired,
    /// Too many wrong codes, or the user declined. Start again.
    Aborted,
}

#[derive(Debug, Clone, Deserialize)]
pub struct RawReply {
    pub status: String,
    #[serde(default)]
    pub reply: Option<String>,
    #[serde(default)]
    pub message: Option<String>,
    #[serde(default)]
    pub state: Option<PairState>,
    #[serde(default)]
    pub b_pub: Option<String>,
    #[serde(default)]
    pub n_b: Option<String>,
    #[serde(default)]
    pub chal: Option<String>,
    #[serde(default)]
    pub retry_ms: Option<u64>,
    /// An update request's answer (op "ota"): what was done, if anything.
    #[serde(default)]
    pub done: Option<String>,
    /// A heartbeat's answer, from boards with D-14.
    #[serde(default)]
    pub net: Option<NetFacts>,
    /// The board's name after a Name request.
    #[serde(default)]
    pub name: Option<String>,
    /// A bring's answer: the network, and whether it waited for someone using it.
    #[serde(default)]
    pub ssid: Option<String>,
    #[serde(default)]
    pub busy: Option<bool>,
    #[serde(default)]
    pub using: Option<u32>,
    #[serde(default)]
    pub here: Option<bool>,
    /// D-56: which layout the board has from this computer (0: none), in every heartbeat's answer. Absent: an older board.
    #[serde(default)]
    pub keys: Option<u32>,
}

/// Why the board said no, in words the tray can show.
#[derive(Debug, Clone, PartialEq, Eq, thiserror::Error)]
pub enum Refusal {
    #[error("set an access PIN on the board first (dashboard, Settings)")]
    PinRequired,
    #[error("the board already has the most computers it can pair; remove one in the dashboard")]
    Full,
    #[error("the board asked us to slow down")]
    RateLimited { retry_ms: u64 },
    #[error("the board no longer knows this computer; pair again")]
    UnknownPc,
    #[error("the board rejected our proof")]
    BadProof,
    #[error("the challenge expired")]
    StaleChallenge,
    #[error("this board's firmware does not support the companion app; update it")]
    Unsupported,
    #[error("the board refused: {0}")]
    Other(String),
}

#[derive(Debug, thiserror::Error)]
pub enum ReplyError {
    #[error(transparent)]
    Refused(#[from] Refusal),
    #[error("the board sent something we could not read")]
    Malformed,
}

fn hex_n<const N: usize>(s: &Option<String>) -> Result<[u8; N], ReplyError> {
    let s = s.as_deref().ok_or(ReplyError::Malformed)?;
    if s.len() != N * 2 {
        return Err(ReplyError::Malformed);
    }
    let mut out = [0u8; N];
    hex::decode_to_slice(s, &mut out).map_err(|_| ReplyError::Malformed)?;
    Ok(out)
}

impl RawReply {
    /// As [`RawReply::parse`], knowing the HTTP status: a 404 without a `reply`
    /// is firmware older than the companion endpoint (its catch-all 404).
    pub fn parse_http(code: u16, body: &str) -> Result<RawReply, ReplyError> {
        let r = Self::parse(body);
        if code == 404 {
            if let Err(ReplyError::Refused(Refusal::Other(_))) | Err(ReplyError::Malformed) = r {
                return Err(ReplyError::Refused(Refusal::Unsupported));
            }
        }
        r
    }

    pub fn parse(body: &str) -> Result<RawReply, ReplyError> {
        let r: RawReply = serde_json::from_str(body).map_err(|_| ReplyError::Malformed)?;
        if r.status == "ok" {
            return Ok(r);
        }
        Err(ReplyError::Refused(match r.reply.as_deref() {
            Some("pin_required") => Refusal::PinRequired,
            Some("full") => Refusal::Full,
            Some("rate_limited") => Refusal::RateLimited {
                retry_ms: r.retry_ms.unwrap_or(5000).min(60_000),
            },
            Some("unknown_pc") => Refusal::UnknownPc,
            Some("bad_mac") => Refusal::BadProof,
            Some("stale_chal") => Refusal::StaleChallenge,
            _ => Refusal::Other(
                r.reply
                    .or(r.message)
                    .unwrap_or_default()
                    .chars()
                    .take(80)
                    .collect(),
            ),
        }))
    }

    pub fn pair_state(&self) -> Result<PairState, ReplyError> {
        self.state.ok_or(ReplyError::Malformed)
    }

    /// `b_pub` and `nB`, only meaningful in [`PairState::Confirm`].
    pub fn board_key(&self) -> Result<([u8; 32], [u8; 16]), ReplyError> {
        Ok((hex_n::<32>(&self.b_pub)?, hex_n::<16>(&self.n_b)?))
    }

    pub fn challenge(&self) -> Result<[u8; 16], ReplyError> {
        hex_n::<16>(&self.chal)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn requests_are_tagged_by_op() {
        let r = Request::Chal { id: "ab".into() };
        assert_eq!(r.to_body(), r#"{"op":"chal","id":"ab"}"#);
    }

    #[test]
    fn a_heartbeat_says_voice_only_when_the_voice_page_serves() {
        let beat = |voice| Request::Beat {
            id: "a".into(),
            port: 47800,
            fp: "f".into(),
            tn: "t".into(),
            chal: "c".into(),
            mac: "m".into(),
            via: String::new(),
            rt: 0,
            voice,
        };
        assert!(beat(true).to_body().contains(r#""voice":true"#));
        assert!(
            !beat(false).to_body().contains("voice"),
            "reads like a Companion from before voice"
        );
    }

    #[test]
    fn the_largest_request_fits() {
        let r = Request::Beat {
            id: "a".repeat(32),
            port: 65535,
            fp: "f".repeat(64),
            tn: "1".repeat(32),
            chal: "c".repeat(32),
            mac: "d".repeat(64),
            via: "255.255.255.255".into(),
            rt: u32::MAX,
            voice: true,
        };
        assert!(r.to_body().len() <= MAX_BODY);
        let k = Request::Keys {
            id: "a".repeat(32),
            map: "0".repeat(564),
            name_hex: "c3a9".repeat(20), // 40 bytes
            chal: "c".repeat(32),
            mac: "d".repeat(64),
        };
        assert!(k.to_body().len() <= MAX_KEYS_BODY);
        let h = Request::Hello {
            v: 1,
            id: "a".repeat(32),
            name: "\u{1F600}".repeat(8), // 32 bytes
            a_pub: "b".repeat(64),
            commit: "c".repeat(64),
        };
        assert!(h.to_body().len() <= MAX_BODY);
    }

    #[test]
    fn names_are_bounded_and_printable() {
        assert_eq!(clean_name("  Jordan's MacBook\n"), "Jordan's MacBook");
        assert_eq!(clean_name(""), "Computer");
        assert_eq!(clean_name("\u{7}\u{8}"), "Computer");
        let long = "é".repeat(40);
        let c = clean_name(&long);
        assert!(c.len() <= MAX_NAME && c.chars().all(|ch| ch == 'é'));
        assert_eq!(clean_name("a\tb"), "a b");
    }

    #[test]
    fn refusals_are_named() {
        let e = RawReply::parse(r#"{"status":"error","reply":"pin_required"}"#).unwrap_err();
        assert!(matches!(e, ReplyError::Refused(Refusal::PinRequired)));
        let e = RawReply::parse(r#"{"status":"error","reply":"rate_limited","retry_ms":999999}"#)
            .unwrap_err();
        assert!(matches!(
            e,
            ReplyError::Refused(Refusal::RateLimited { retry_ms: 60_000 })
        ));
        let e = RawReply::parse(r#"{"status":"error","message":"Not found."}"#).unwrap_err();
        assert!(matches!(e, ReplyError::Refused(Refusal::Other(m)) if m == "Not found."));
    }

    #[test]
    fn hex_is_length_checked() {
        let ok = format!(
            r#"{{"status":"ok","state":"confirm","b_pub":"{}","n_b":"{}"}}"#,
            "ab".repeat(32),
            "cd".repeat(16)
        );
        let r = RawReply::parse(&ok).unwrap();
        assert_eq!(r.pair_state().unwrap(), PairState::Confirm);
        assert!(r.board_key().is_ok());
        for bad in [
            format!(
                r#"{{"status":"ok","b_pub":"{}","n_b":"{}"}}"#,
                "ab".repeat(31),
                "cd".repeat(16)
            ),
            format!(
                r#"{{"status":"ok","b_pub":"{}","n_b":"{}"}}"#,
                "zz".repeat(32),
                "cd".repeat(16)
            ),
            format!(r#"{{"status":"ok","b_pub":"{}"}}"#, "ab".repeat(32)),
        ] {
            assert!(RawReply::parse(&bad).unwrap().board_key().is_err(), "{bad}");
        }
    }

    #[test]
    fn garbage_is_malformed_not_a_panic() {
        for b in ["", "null", "[]", "{", r#"{"status":1}"#, "<html>"] {
            assert!(
                matches!(RawReply::parse(b), Err(ReplyError::Malformed)),
                "{b}"
            );
        }
        // An unknown state from a newer board is malformed for this app, not a crash.
        assert!(RawReply::parse(r#"{"status":"ok","state":"later"}"#).is_err());
    }

    #[test]
    fn old_firmware_is_named() {
        let body =
            r#"{"status":"error","message":"Not found. Dashboard at / or API at /api/command"}"#;
        assert!(matches!(
            RawReply::parse_http(404, body),
            Err(ReplyError::Refused(Refusal::Unsupported))
        ));
        assert!(matches!(
            RawReply::parse_http(404, "<html>"),
            Err(ReplyError::Refused(Refusal::Unsupported))
        ));
        // A 404 that names itself (unknown_pc) keeps its meaning.
        let r = r#"{"status":"error","reply":"unknown_pc"}"#;
        assert!(matches!(
            RawReply::parse_http(404, r),
            Err(ReplyError::Refused(Refusal::UnknownPc))
        ));
    }

    #[test]
    fn unknown_fields_are_ignored() {
        assert!(RawReply::parse(r#"{"status":"ok","state":"paired","new":1}"#).is_ok());
    }
}

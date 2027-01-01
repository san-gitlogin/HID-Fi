//! What the computer knows of a home and what it does with it: [`House`] (the book), [`Adopt`] (a board on a cable becomes
//! part of it), [`Line`] (the talk with a HID-Fi of this home). No cable, no file, no clock in here: whoever uses it brings
//! the bytes and the time (milliseconds, any start, may wrap).
use std::ffi::{c_char, c_int, c_void, CStr, CString};
use std::marker::PhantomData;
use std::ptr::NonNull;
use zeroize::Zeroizing;

/// 20 ms of sound, 16 kHz.
pub const SAMPLES: usize = 320;
const P_LINE: usize = 512;
const MESSAGE: usize = 2048;

#[rustfmt::skip]
mod ffi {
    use super::*;
    extern "C" {
        pub fn hmc_house() -> *mut c_void;
        pub fn hmc_house_free(h: *mut c_void);
        pub fn hmc_house_fresh(h: *mut c_void);
        pub fn hmc_house_renew(h: *mut c_void);
        pub fn hmc_house_plain(h: *mut c_void, out: *mut u8, room: usize) -> usize;
        pub fn hmc_house_read(h: *mut c_void, input: *const u8, n: usize) -> bool;
        pub fn hmc_house_list(h: *mut c_void, o: *mut u8, room: usize) -> usize;
        pub fn hmc_house_names(h: *mut c_void, o: *mut u8, room: usize) -> usize;
        pub fn hmc_house_acts(h: *mut c_void, at: *const c_char, said: *const c_char, o: *mut u8, room: usize) -> usize;
        pub fn hmc_house_rename(h: *mut c_void, n: c_int, name: *const c_char, room: *const c_char) -> *const c_char;
        pub fn hmc_house_thing(h: *mut c_void, n: c_int, no: c_int, name: *const c_char, room: *const c_char) -> *const c_char;
        pub fn hmc_house_shortcut(h: *mut c_void, n: c_int, no: c_int, core: c_int, keys: *const c_char) -> *const c_char;
        pub fn hmc_house_remove(h: *mut c_void, n: c_int) -> *const c_char;
        pub fn hmc_adopt(h: *mut c_void, what: c_int, name: *const c_char, room: *const c_char, core: c_int, yes: bool, now: u32) -> *mut c_void;
        pub fn hmc_adopt_free(a: *mut c_void);
        pub fn hmc_adopt_out(a: *mut c_void, now: u32, line: *mut u8, room: usize) -> usize;
        pub fn hmc_adopt_in(a: *mut c_void, m: *const u8, n: c_int, now: u32);
        pub fn hmc_adopt_state(a: *mut c_void, must_save: *mut bool, ask: *mut bool, node: *mut c_int, belongs: *mut bool, mine: *mut bool, place: *mut u16, mac: *mut u8, why: *mut c_char, room: usize) -> c_int;
        pub fn hmc_adopt_plain(a: *mut c_void, out: *mut u8, room: usize) -> usize;
        pub fn hmc_adopt_saved(a: *mut c_void);
        pub fn hmc_tunnel_to(key: *const u8, chal: *const u8, line: *const u8, len: usize, own: *mut u8, out: *mut u8, room: usize) -> usize;
        pub fn hmc_tunnel_from(key: *const u8, chal: *const u8, own: *const u8, input: *const u8, n: usize, line: *mut u8, room: usize) -> i32;
        pub fn hmc_test_tunnel_board(key: *const u8, chal: *const u8, input: *const u8, n: usize, line: *mut u8, room: usize) -> i32;
        pub fn hmc_test_tunnel_answer(key: *const u8, chal: *const u8, own: *const u8, line: *const u8, len: usize, out: *mut u8, room: usize) -> usize;
        pub fn hmc_lines() -> *mut c_void;
        pub fn hmc_lines_free(l: *mut c_void);
        pub fn hmc_lines_take(l: *mut c_void, c: u8, out: *mut u8) -> c_int;
        pub fn hmc_line(h: *mut c_void, me: c_int, listens: bool, now: u32) -> *mut c_void;
        pub fn hmc_line_free(l: *mut c_void);
        pub fn hmc_line_in(l: *mut c_void, m: *const u8, n: usize, now: u32);
        pub fn hmc_line_out(l: *mut c_void, now: u32, out: *mut u8, room: usize) -> usize;
        pub fn hmc_line_event(l: *mut c_void, out: *mut u8, room: usize) -> usize;
        pub fn hmc_line_sound(l: *mut c_void, node: *mut c_int, call: *mut u32, place: *mut u16, missing: *mut bool, pcm: *mut i16) -> bool;
        pub fn hmc_line_state(l: *mut c_void, now: u32, friends: *mut bool, same: *mut bool, kept: *mut bool, changed: *mut bool, dead: *mut bool);
        pub fn hmc_line_touched(l: *mut c_void, now: u32);
        pub fn hmc_line_there(l: *mut c_void, node: c_int, now: u32, is: *mut u8, mic: *mut u8, ago: *mut u16, version: *mut u32);
        pub fn hmc_line_give(l: *mut c_void, sheet: *const u8, ns: usize, app: *const u8, na: usize) -> bool;
        pub fn hmc_line_model(l: *mut c_void, sheet: *const u8, ns: usize, b: *const u8, nb: usize) -> bool;
        pub fn hmc_line_modelling(l: *mut c_void, got: *mut u32, all: *mut u32) -> c_int;
        pub fn hmc_line_give_end(l: *mut c_void);
        pub fn hmc_line_giving(l: *mut c_void, got: *mut u32, all: *mut u32) -> c_int;
        pub fn hmc_line_giving_node(l: *mut c_void, node: c_int, version: *mut u32, gave_up: *mut bool) -> c_int;
        pub fn hmc_line_order(l: *mut c_void, to: c_int, no: c_int, v: i32, sure: u8, node: c_int, k: c_int, n: c_int, now: u32) -> c_int;
        pub fn hmc_line_say(l: *mut c_void, what: c_int, node: c_int, x: u8, now: u32);
        pub fn hmc_test_mini(no: u8) -> *mut c_void;
        pub fn hmc_test_mini_free(m: *mut c_void);
        pub fn hmc_test_mini_line(m: *mut c_void, line: *const u8, n: usize, out: *mut u8, room: usize) -> usize;
    }
}

/// A person's words for C. What has a zero in it is no name.
fn c(s: &str) -> Option<CString> {
    CString::new(s).ok()
}
fn said(p: *const c_char) -> Result<(), String> {
    if p.is_null() {
        return Ok(());
    }
    // Only ever a fixed text of house.h.
    Err(unsafe { CStr::from_ptr(p) }.to_string_lossy().into_owned())
}
fn grown(mut f: impl FnMut(*mut u8, usize) -> usize) -> String {
    let mut v = vec![0u8; 4096];
    loop {
        let n = f(v.as_mut_ptr(), v.len());
        if n <= v.len() {
            v.truncate(n);
            return String::from_utf8_lossy(&v).into_owned();
        }
        v.resize(n, 0);
    }
}
const NO_NAME: &str = "that is no name";

/// The home: its book, its keys, its HID-Fis and Minis.
pub struct House(NonNull<c_void>);
// One owner at a time, and nothing in it knows a thread.
unsafe impl Send for House {}

impl Drop for House {
    fn drop(&mut self) {
        unsafe { ffi::hmc_house_free(self.0.as_ptr()) }
    }
}
impl House {
    /// A new home with keys of its own.
    pub fn fresh() -> House {
        let h = House(NonNull::new(unsafe { ffi::hmc_house() }).expect("memory"));
        unsafe { ffi::hmc_house_fresh(h.0.as_ptr()) };
        h
    }
    /// A HID-Fi was lost: new keys, the same names. The HID-Fis join again, and each Mini over its cable.
    pub fn renew(&mut self) {
        unsafe { ffi::hmc_house_renew(self.0.as_ptr()) };
    }
    /// From what [`House::plain`] gave. `None`: that is no home, or it is damaged.
    pub fn read(plain: &[u8]) -> Option<House> {
        let h = House(NonNull::new(unsafe { ffi::hmc_house() })?);
        unsafe { ffi::hmc_house_read(h.0.as_ptr(), plain.as_ptr(), plain.len()) }.then_some(h)
    }
    /// Everything, with the keys, in the clear: only to be sealed at once. Wiped when dropped.
    pub fn plain(&mut self) -> Zeroizing<Vec<u8>> {
        let mut v = Zeroizing::new(vec![0u8; 80 * 1024]);
        let n = unsafe { ffi::hmc_house_plain(self.0.as_ptr(), v.as_mut_ptr(), v.len()) };
        v.truncate(n);
        v
    }
    fn p(&self) -> *mut c_void {
        self.0.as_ptr()
    }
    /// What there is, as JSON; never a key.
    pub fn list(&mut self) -> serde_json::Value {
        serde_json::from_str(&grown(|o, n| unsafe {
            ffi::hmc_house_list(self.p(), o, n)
        }))
        .unwrap_or_default()
    }
    /// What people here call their things and rooms, for the speech engine to listen for.
    pub fn names(&mut self) -> Vec<String> {
        grown(|o, n| unsafe { ffi::hmc_house_names(self.p(), o, n) })
            .lines()
            .map(str::to_string)
            .collect()
    }
    /// What a sentence means here. `at`: the room of the Mini that heard it.
    pub fn acts(&mut self, at: &str, words: &str) -> serde_json::Value {
        let (Some(at), Some(words)) = (c(at), c(words)) else {
            return serde_json::json!([]);
        };
        let s = grown(|o, n| unsafe {
            ffi::hmc_house_acts(self.p(), at.as_ptr(), words.as_ptr(), o, n)
        });
        serde_json::from_str(&s).unwrap_or_default()
    }
    pub fn rename(&mut self, node: i32, name: &str, room: &str) -> Result<(), String> {
        let (name, room) = (c(name).ok_or(NO_NAME)?, c(room).ok_or(NO_NAME)?);
        said(unsafe { ffi::hmc_house_rename(self.p(), node, name.as_ptr(), room.as_ptr()) })
    }
    pub fn thing(&mut self, node: i32, no: i32, name: &str, room: &str) -> Result<(), String> {
        let (name, room) = (c(name).ok_or(NO_NAME)?, c(room).ok_or(NO_NAME)?);
        said(unsafe { ffi::hmc_house_thing(self.p(), node, no, name.as_ptr(), room.as_ptr()) })
    }
    /// `keys` empty: the button presses nothing any more.
    pub fn shortcut(&mut self, node: i32, no: i32, core: i32, keys: &str) -> Result<(), String> {
        let keys = c(keys).ok_or("that is no shortcut")?;
        said(unsafe { ffi::hmc_house_shortcut(self.p(), node, no, core, keys.as_ptr()) })
    }
    pub fn remove(&mut self, node: i32) -> Result<(), String> {
        said(unsafe { ffi::hmc_house_remove(self.p(), node) })
    }
}

/// What a board on a cable shall become.
pub enum Become<'a> {
    /// Nothing: only who it is.
    Look,
    Mini {
        name: &'a str,
        room: &'a str,
    },
    Core {
        number: i32,
    },
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum State {
    Working,
    Good,
    Bad,
}
#[derive(Clone, Debug)]
pub struct Status {
    pub state: State,
    /// Save the house, then call [`Adopt::saved`]: before that nothing goes on.
    pub must_save: bool,
    /// It belongs to another home: a person has to say yes, then once more with `yes`.
    pub ask: bool,
    pub node: i32,
    /// It belongs to some home; to this one.
    pub belongs: bool,
    pub mine: bool,
    /// 48 + number: it is a HID-Fi, not a Mini.
    pub place: u16,
    pub mac: [u8; 6],
    pub why: String,
}

/// One board on one cable is made part of the home.
pub struct Adopt<'h> {
    a: NonNull<c_void>,
    lines: Lines,
    _house: PhantomData<&'h mut House>,
}
impl Drop for Adopt<'_> {
    fn drop(&mut self) {
        unsafe { ffi::hmc_adopt_free(self.a.as_ptr()) }
    }
}
impl<'h> Adopt<'h> {
    pub fn new(house: &'h mut House, to: Become, yes: bool, now: u32) -> Adopt<'h> {
        let (what, name, room, core) = match to {
            Become::Look => (0, "", "", 0),
            Become::Mini { name, room } => (1, name, room, 0),
            Become::Core { number } => (2, "", "", number),
        };
        // A name with a zero in it becomes an empty one, which is refused with a word.
        let (name, room) = (c(name).unwrap_or_default(), c(room).unwrap_or_default());
        let a = unsafe {
            ffi::hmc_adopt(
                house.p(),
                what,
                name.as_ptr(),
                room.as_ptr(),
                core,
                yes,
                now,
            )
        };
        Adopt {
            a: NonNull::new(a).expect("memory"),
            lines: Lines::new(),
            _house: PhantomData,
        }
    }
    /// Bytes for the cable, now and then.
    pub fn out(&mut self, now: u32) -> Option<Vec<u8>> {
        let mut l = vec![0u8; P_LINE];
        let n = unsafe { ffi::hmc_adopt_out(self.a.as_ptr(), now, l.as_mut_ptr(), l.len()) };
        l.truncate(n);
        (n > 0).then_some(l)
    }
    /// Whatever comes from the cable, also what is not meant for us.
    pub fn input(&mut self, bytes: &[u8], now: u32) {
        for b in bytes {
            if let Some(m) = self.lines.take(*b) {
                unsafe { ffi::hmc_adopt_in(self.a.as_ptr(), m.as_ptr(), m.len() as c_int, now) }
            }
        }
    }
    pub fn status(&self) -> Status {
        let (mut must_save, mut ask, mut node, mut belongs, mut mine, mut place) =
            (false, false, 0, false, false, 0u16);
        let (mut mac, mut why) = ([0u8; 6], [0 as c_char; 160]);
        #[rustfmt::skip]
        let s = unsafe {
            ffi::hmc_adopt_state(self.a.as_ptr(), &mut must_save, &mut ask, &mut node, &mut belongs, &mut mine, &mut place, mac.as_mut_ptr(), why.as_mut_ptr(), why.len())
        };
        let why = unsafe { CStr::from_ptr(why.as_ptr()) }
            .to_string_lossy()
            .into_owned();
        let state = match s {
            0 => State::Working,
            1 => State::Good,
            _ => State::Bad,
        };
        Status {
            state,
            must_save,
            ask,
            node,
            belongs,
            mine,
            place,
            mac,
            why,
        }
    }
    /// The house as it is now, to be saved when [`Status::must_save`] says so. As [`House::plain`].
    pub fn plain(&mut self) -> Zeroizing<Vec<u8>> {
        let mut v = Zeroizing::new(vec![0u8; 80 * 1024]);
        let n = unsafe { ffi::hmc_adopt_plain(self.a.as_ptr(), v.as_mut_ptr(), v.len()) };
        v.truncate(n);
        v
    }
    pub fn saved(&mut self) {
        unsafe { ffi::hmc_adopt_saved(self.a.as_ptr()) }
    }
}

/// Finds our messages in whatever comes over a cable.
pub struct Lines(NonNull<c_void>);
unsafe impl Send for Lines {}
impl Drop for Lines {
    fn drop(&mut self) {
        unsafe { ffi::hmc_lines_free(self.0.as_ptr()) }
    }
}
impl Default for Lines {
    fn default() -> Self {
        Self::new()
    }
}
impl Lines {
    pub fn new() -> Lines {
        Lines(NonNull::new(unsafe { ffi::hmc_lines() }).expect("memory"))
    }
    pub fn take(&mut self, b: u8) -> Option<Vec<u8>> {
        let mut m = [0u8; 256];
        let n = unsafe { ffi::hmc_lines_take(self.0.as_ptr(), b, m.as_mut_ptr()) };
        (n > 0).then(|| m[..n as usize].to_vec())
    }
}

/// 20 ms a Mini heard. `pcm` is silence where a piece is missing.
pub struct Sound {
    pub node: i32,
    pub call: u32,
    pub place: u16,
    pub missing: bool,
    pub pcm: [i16; SAMPLES],
}
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Seen {
    #[default]
    Unknown,
    There,
    Silent,
    Away,
}
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct There {
    pub seen: Seen,
    /// Its microphone is on; muted; `None`: not known.
    pub mic: Option<bool>,
    /// Seconds since it was heard.
    pub ago: Option<u16>,
    /// Its program's, 8 bits each: 0x000102 is 0.1.2.
    pub version: Option<u32>,
}
/// How far a new program has come (courier.h, update.h).
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Giving {
    /// Bytes at the HID-Fi, of all.
    pub got: u32,
    pub all: u32,
    /// All of it is there and right: it goes out to the Minis now.
    pub there: bool,
    pub damaged: bool,
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct GivenTo {
    pub version: u32,
    /// It tried the new one three times and went back to its old one.
    pub gave_up: bool,
    /// 0 nothing to do, 1 loading, 2 loaded, 3 trying it.
    pub phase: u8,
}
#[derive(Clone, Copy, Debug, Default)]
pub struct LineState {
    pub friends: bool,
    /// Both have the same book; the HID-Fi has also written it down.
    pub same: bool,
    pub kept: bool,
    /// Something new came from there: save the house.
    pub changed: bool,
    pub dead: bool,
}
/// The talk with one HID-Fi. It needs its house for every step, so the house is lent to it each time; `House` never moves
/// in memory, and a line must be dropped before it: [`Home`] keeps both.
struct Line(NonNull<c_void>);
unsafe impl Send for Line {}
impl Drop for Line {
    fn drop(&mut self) {
        unsafe { ffi::hmc_line_free(self.0.as_ptr()) }
    }
}

/// A house and its lines, together, so that no line outlives its house.
pub struct Home {
    lines: Vec<Option<Line>>, // dropped first
    house: House,
}
impl Home {
    pub fn new(house: House) -> Home {
        Home {
            lines: Vec::new(),
            house,
        }
    }
    pub fn house(&mut self) -> &mut House {
        &mut self.house
    }
    /// `me`: this computer's number in the home, 8 to 15. -> the line's number here
    pub fn open(&mut self, me: i32, listens: bool, now: u32) -> usize {
        assert!((8..=15).contains(&me), "a computer is number 8 to 15");
        let l = unsafe { ffi::hmc_line(self.house.p(), me, listens, now) };
        let l = Some(Line(NonNull::new(l).expect("memory")));
        match self.lines.iter().position(|x| x.is_none()) {
            Some(i) => {
                self.lines[i] = l;
                i
            }
            None => {
                self.lines.push(l);
                self.lines.len() - 1
            }
        }
    }
    pub fn close(&mut self, line: usize) {
        if let Some(l) = self.lines.get_mut(line) {
            *l = None;
        }
    }
    fn l(&self, line: usize) -> Option<*mut c_void> {
        self.lines.get(line)?.as_ref().map(|l| l.0.as_ptr())
    }
    pub fn input(&mut self, line: usize, msg: &[u8], now: u32) {
        if let Some(l) = self.l(line) {
            unsafe { ffi::hmc_line_in(l, msg.as_ptr(), msg.len(), now) }
        }
    }
    pub fn out(&mut self, line: usize, now: u32) -> Option<Vec<u8>> {
        let mut m = vec![0u8; MESSAGE];
        let n = unsafe { ffi::hmc_line_out(self.l(line)?, now, m.as_mut_ptr(), m.len()) };
        m.truncate(n);
        (n > 0).then_some(m)
    }
    pub fn event(&mut self, line: usize) -> Option<serde_json::Value> {
        let mut m = vec![0u8; 512];
        let n = unsafe { ffi::hmc_line_event(self.l(line)?, m.as_mut_ptr(), m.len()) };
        serde_json::from_slice(m.get(..n)?).ok()
    }
    pub fn sound(&mut self, line: usize) -> Option<Sound> {
        let mut s = Sound {
            node: 0,
            call: 0,
            place: 0,
            missing: false,
            pcm: [0; SAMPLES],
        };
        #[rustfmt::skip]
        let some = unsafe { ffi::hmc_line_sound(self.l(line)?, &mut s.node, &mut s.call, &mut s.place, &mut s.missing, s.pcm.as_mut_ptr()) };
        some.then_some(s)
    }
    pub fn state(&mut self, line: usize, now: u32) -> LineState {
        let mut s = LineState {
            dead: true,
            ..Default::default()
        };
        if let Some(l) = self.l(line) {
            unsafe {
                ffi::hmc_line_state(
                    l,
                    now,
                    &mut s.friends,
                    &mut s.same,
                    &mut s.kept,
                    &mut s.changed,
                    &mut s.dead,
                )
            }
        }
        s
    }
    /// Brings a new program for the Minis to that HID-Fi. `sheet`: signed by the maker. False: the two do not belong together.
    pub fn give(&mut self, line: usize, sheet: &'static [u8], app: &'static [u8]) -> bool {
        self.l(line).is_some_and(|l| unsafe {
            ffi::hmc_line_give(l, sheet.as_ptr(), sheet.len(), app.as_ptr(), app.len())
        })
    }
    /// Offers that HID-Fi the speech model for its own ear; it takes it only when it has none. False: sheet and model do not belong together.
    pub fn give_model(&mut self, line: usize, sheet: &'static [u8], model: &'static [u8]) -> bool {
        self.l(line).is_some_and(|l| unsafe {
            ffi::hmc_line_model(l, sheet.as_ptr(), sheet.len(), model.as_ptr(), model.len())
        })
    }
    pub fn giving_model(&mut self, line: usize) -> Giving {
        let (mut got, mut all) = (0, 0);
        let state = self.l(line).map_or(0, |l| unsafe {
            ffi::hmc_line_modelling(l, &mut got, &mut all)
        });
        Giving {
            got,
            all,
            there: state == 2,
            damaged: state == 3,
        }
    }
    pub fn give_no_more(&mut self, line: usize) {
        if let Some(l) = self.l(line) {
            unsafe { ffi::hmc_line_give_end(l) }
        }
    }
    pub fn giving(&mut self, line: usize) -> Giving {
        let (mut got, mut all) = (0, 0);
        let state = self.l(line).map_or(0, |l| unsafe {
            ffi::hmc_line_giving(l, &mut got, &mut all)
        });
        Giving {
            got,
            all,
            there: state == 2,
            damaged: state == 3,
        }
    }
    pub fn given_to(&mut self, line: usize, node: i32) -> Option<GivenTo> {
        let (mut version, mut gave_up) = (0, false);
        let phase =
            unsafe { ffi::hmc_line_giving_node(self.l(line)?, node, &mut version, &mut gave_up) };
        Some(GivenTo {
            version,
            gave_up,
            phase: u8::try_from(phase).ok()?,
        })
    }
    /// What that HID-Fi hears from a Mini. Old news is `Unknown`.
    pub fn there(&mut self, line: usize, node: i32, now: u32) -> There {
        let (mut is, mut mic, mut ago, mut version) = (0u8, 0u8, u16::MAX, 0u32);
        if let Some(l) = self.l(line) {
            unsafe { ffi::hmc_line_there(l, node, now, &mut is, &mut mic, &mut ago, &mut version) }
        }
        There {
            seen: [Seen::Unknown, Seen::There, Seen::Silent, Seen::Away][is.min(3) as usize],
            mic: match mic {
                1 => Some(false),
                2 => Some(true),
                _ => None,
            },
            ago: (ago != u16::MAX).then_some(ago),
            version: (version != 0).then_some(version),
        }
    }
    /// The book was changed here: every HID-Fi is told at once.
    pub fn touched(&mut self, now: u32) {
        for l in self.lines.iter().flatten() {
            unsafe { ffi::hmc_line_touched(l.0.as_ptr(), now) }
        }
    }
    /// An order to a thing; `spoken`: (Mini that was spoken to, which order of that sentence, of how many).
    #[rustfmt::skip]
    #[allow(clippy::too_many_arguments)]
    pub fn order(&mut self, line: usize, to: i32, thing: i32, value: i32, sure: u8, spoken: Option<(i32, i32, i32)>, now: u32) -> Option<usize> {
        let (node, k, n) = spoken.unwrap_or((0, 0, 0));
        let r = unsafe { ffi::hmc_line_order(self.l(line)?, to, thing, value, sure, node, k, n, now) };
        usize::try_from(r).ok()
    }
    /// Still at it; heard enough; finished (0 all ordered, 1 not understood, 2 that was no call).
    pub fn alive(&mut self, line: usize, node: i32, now: u32) {
        self.say(line, 0, node, 0, now)
    }
    pub fn enough(&mut self, line: usize, node: i32, now: u32) {
        self.say(line, 1, node, 0, now)
    }
    pub fn finish(&mut self, line: usize, node: i32, what: u8, now: u32) {
        self.say(line, 2, node, what, now)
    }
    fn say(&mut self, line: usize, what: c_int, node: i32, x: u8, now: u32) {
        if let Some(l) = self.l(line) {
            unsafe { ffi::hmc_line_say(l, what, node, x, now) }
        }
    }
}

/// A Mini as it is on a chip, for tests.
#[doc(hidden)]
pub struct TestMini(NonNull<c_void>);
unsafe impl Send for TestMini {}
impl Drop for TestMini {
    fn drop(&mut self) {
        unsafe { ffi::hmc_test_mini_free(self.0.as_ptr()) }
    }
}
impl TestMini {
    pub fn new(no: u8) -> TestMini {
        TestMini(NonNull::new(unsafe { ffi::hmc_test_mini(no) }).expect("memory"))
    }
    pub fn line(&mut self, l: &[u8]) -> Option<Vec<u8>> {
        let mut o = vec![0u8; P_LINE];
        let n = unsafe {
            ffi::hmc_test_mini_line(
                self.0.as_ptr(),
                l.as_ptr(),
                l.len(),
                o.as_mut_ptr(),
                o.len(),
            )
        };
        o.truncate(n);
        (n > 0).then_some(o)
    }
}

/// One message of the cable's talk, sent to a paired HID-Fi over WiFi (tunnel.h). Good for one challenge and one answer.
pub struct Tunnel<'k> {
    key: &'k [u8; 32],
    chal: [u8; 16],
    own: [u8; 16],
}
impl<'k> Tunnel<'k> {
    /// `line`: what would have gone over the cable; empty: only ask for the answer. `None`: that is no such line.
    pub fn to_board(
        key: &'k [u8; 32],
        chal: [u8; 16],
        line: &[u8],
    ) -> Option<(Tunnel<'k>, Vec<u8>)> {
        let (mut own, mut out) = ([0u8; 16], vec![0u8; 256]);
        let n = unsafe {
            ffi::hmc_tunnel_to(
                key.as_ptr(),
                chal.as_ptr(),
                line.as_ptr(),
                line.len(),
                own.as_mut_ptr(),
                out.as_mut_ptr(),
                out.len(),
            )
        };
        out.truncate(n);
        (n > 0).then_some((Tunnel { key, chal, own }, out))
    }
    /// The board's answer as a line; empty: none yet. `None`: not from that board, or not for this question.
    pub fn answer(self, sealed: &[u8]) -> Option<Vec<u8>> {
        let mut line = vec![0u8; 512];
        let n = unsafe {
            ffi::hmc_tunnel_from(
                self.key.as_ptr(),
                self.chal.as_ptr(),
                self.own.as_ptr(),
                sealed.as_ptr(),
                sealed.len(),
                line.as_mut_ptr(),
                line.len(),
            )
        };
        line.truncate(usize::try_from(n).ok()?);
        Some(line)
    }
}
/// The board's half, for tests: what came out of the box, as a line; and an answer to that box.
pub fn test_board_opens(key: &[u8; 32], chal: &[u8; 16], sealed: &[u8]) -> Option<Vec<u8>> {
    let mut line = vec![0u8; 512];
    let n = unsafe {
        ffi::hmc_test_tunnel_board(
            key.as_ptr(),
            chal.as_ptr(),
            sealed.as_ptr(),
            sealed.len(),
            line.as_mut_ptr(),
            line.len(),
        )
    };
    line.truncate(usize::try_from(n).ok()?);
    Some(line)
}
pub fn test_board_answers(key: &[u8; 32], chal: &[u8; 16], sealed: &[u8], line: &[u8]) -> Vec<u8> {
    let mut out = vec![0u8; 256];
    let n = unsafe {
        ffi::hmc_test_tunnel_answer(
            key.as_ptr(),
            chal.as_ptr(),
            sealed.as_ptr(),
            line.as_ptr(),
            line.len(),
            out.as_mut_ptr(),
            out.len(),
        )
    };
    out.truncate(n);
    out
}

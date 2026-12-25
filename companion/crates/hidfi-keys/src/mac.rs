//! macOS: Text Input Sources and UCKeyTranslate. Asked on the main thread only - newer systems stop a program that asks
//! from another one. Reading needs no permission.

use crate::{short, Cell, Layout, Reading, ALTGR, CHARS, SHIFT, USAGES};
use core_foundation::base::{CFType, TCFType};
use core_foundation::data::{CFData, CFDataRef};
use core_foundation::dictionary::CFDictionary;
use core_foundation::number::CFNumber;
use core_foundation::string::{CFString, CFStringRef};
use core_foundation_sys::base::CFTypeRef;
use core_foundation_sys::preferences::{
    kCFPreferencesAnyUser, kCFPreferencesCurrentHost, CFPreferencesCopyValue,
};
use std::ffi::c_void;
use std::hash::{DefaultHasher, Hash, Hasher};

type Source = *const c_void;
#[link(name = "Carbon", kind = "framework")]
extern "C" {
    static kTISPropertyInputSourceID: CFStringRef;
    static kTISPropertyLocalizedName: CFStringRef;
    static kTISPropertyUnicodeKeyLayoutData: CFStringRef;
    static kTISPropertyInputSourceType: CFStringRef;
    static kTISPropertyInputSourceIsASCIICapable: CFStringRef;
    static kTISTypeKeyboardLayout: CFStringRef;
    fn TISCopyCurrentKeyboardLayoutInputSource() -> Source;
    fn TISCopyCurrentKeyboardInputSource() -> Source;
    fn TISGetInputSourceProperty(s: Source, key: CFStringRef) -> CFTypeRef;
    fn UCKeyTranslate(
        layout: *const c_void,
        key: u16,
        action: u16,
        mods: u32,
        kbd: u32,
        options: u32,
        dead: *mut u32,
        max: usize,
        len: *mut usize,
        out: *mut u16,
    ) -> i32;
}

/// The Mac's own key number for a USB usage, on a keyboard it takes for an American one.
const CODES: [(u8, u16); 48] = [
    (0x35, 50),
    (0x1e, 18),
    (0x1f, 19),
    (0x20, 20),
    (0x21, 21),
    (0x22, 23),
    (0x23, 22),
    (0x24, 26),
    (0x25, 28),
    (0x26, 25),
    (0x27, 29),
    (0x2d, 27),
    (0x2e, 24),
    (0x14, 12),
    (0x1a, 13),
    (0x08, 14),
    (0x15, 15),
    (0x17, 17),
    (0x1c, 16),
    (0x18, 32),
    (0x0c, 34),
    (0x12, 31),
    (0x13, 35),
    (0x2f, 33),
    (0x30, 30),
    (0x31, 42),
    (0x04, 0),
    (0x16, 1),
    (0x07, 2),
    (0x09, 3),
    (0x0a, 5),
    (0x0b, 4),
    (0x0d, 38),
    (0x0e, 40),
    (0x0f, 37),
    (0x33, 41),
    (0x34, 39),
    (0x1d, 6),
    (0x1b, 7),
    (0x06, 8),
    (0x19, 9),
    (0x05, 11),
    (0x11, 45),
    (0x10, 46),
    (0x36, 43),
    (0x37, 47),
    (0x38, 44),
    (0x64, 10),
];
const ANSI: u32 = 40;
const ISO: u32 = 41;
const CMD: u32 = 1;
const SH: u32 = 2;
const CAPS_ON: u32 = 4;
const OPT: u32 = 8;

fn string(s: Source, key: CFStringRef) -> String {
    // SAFETY: a "Get" property: not ours to release, valid while the source is.
    unsafe {
        let v = TISGetInputSourceProperty(s, key);
        if v.is_null() {
            return String::new();
        }
        CFString::wrap_under_get_rule(v as CFStringRef).to_string()
    }
}

/// The two sources that matter: the layout (its keys) and what the person picked (a layout, or a typing helper over one).
struct Now {
    layout: CFType,
    picked: CFType,
}
fn now() -> Option<Now> {
    // SAFETY: both follow the Copy rule; the wrappers release them.
    unsafe {
        let (l, p) = (
            TISCopyCurrentKeyboardLayoutInputSource(),
            TISCopyCurrentKeyboardInputSource(),
        );
        if l.is_null() || p.is_null() {
            return None;
        }
        Some(Now {
            layout: CFType::wrap_under_create_rule(l),
            picked: CFType::wrap_under_create_rule(p),
        })
    }
}

pub fn stamp() -> Option<u64> {
    let n = now()?;
    let mut h = DefaultHasher::new();
    // SAFETY: reading constants of the framework.
    unsafe {
        string(n.layout.as_CFTypeRef(), kTISPropertyInputSourceID).hash(&mut h);
        string(n.picked.as_CFTypeRef(), kTISPropertyInputSourceID).hash(&mut h);
    }
    board_type().hash(&mut h);
    Some(h.finish())
}

/// What the Mac takes the board's keyboard for: its assistant asks on first use and keeps the answer. American unless it
/// says otherwise; on a European one two keys (left of 1, beside Shift) are swapped inside macOS.
fn board_type() -> u32 {
    // SAFETY: the Copy rule; every type is checked before use.
    let found = unsafe {
        let v = CFPreferencesCopyValue(
            CFString::from_static_string("keyboardtype").as_concrete_TypeRef(),
            CFString::from_static_string("com.apple.keyboardtype").as_concrete_TypeRef(),
            kCFPreferencesAnyUser,
            kCFPreferencesCurrentHost,
        );
        if v.is_null() {
            return ANSI;
        }
        CFType::wrap_under_create_rule(v).downcast_into::<CFDictionary>()
    };
    let Some(d) = found else { return ANSI };
    let (keys, values) = d.get_keys_and_values();
    for (k, v) in keys.into_iter().zip(values) {
        // SAFETY: borrowed from the dictionary, which lives here.
        let (k, v) = unsafe {
            (
                CFType::wrap_under_get_rule(k),
                CFType::wrap_under_get_rule(v),
            )
        };
        let (Some(k), Some(v)) = (k.downcast::<CFString>(), v.downcast::<CFNumber>()) else {
            continue;
        };
        // "product-vendor-country": the board is 0x303A (Espressif)
        if k.to_string().split('-').nth(1) == Some("12346") && v.to_i32() == Some(ISO as i32) {
            return ISO;
        }
    }
    ANSI
}

fn one(units: &[u16]) -> Option<char> {
    let mut it = char::decode_utf16(units.iter().copied());
    match (it.next(), it.next()) {
        (Some(Ok(c)), None) => Some(c),
        _ => None,
    }
}

/// `l`: a keyboard layout source, alive for the call.
fn reading(l: Source) -> Option<Reading> {
    // SAFETY: the data belongs to the source, which the caller keeps; UCKeyTranslate reads it and writes only into our buffers.
    let data = unsafe {
        let d = TISGetInputSourceProperty(l, kTISPropertyUnicodeKeyLayoutData);
        if d.is_null() {
            return None;
        }
        CFData::wrap_under_get_rule(d as CFDataRef)
    };
    let kbd = board_type();
    let key = |code: u16, mods: u32| -> Cell {
        let (mut dead, mut len, mut out) = (0u32, 0usize, [0u16; 8]);
        // SAFETY: as above.
        let mut go = |code: u16, mods: u32| unsafe {
            len = 0;
            UCKeyTranslate(
                data.as_ptr().cast(),
                code,
                0,
                mods,
                kbd,
                0,
                &mut dead,
                out.len(),
                &mut len,
                out.as_mut_ptr(),
            );
            (dead != 0, one(&out[..len.min(8)]))
        };
        match go(code, mods) {
            (true, _) => match go(49, 0) {
                (_, Some(c)) => Cell::Accent(c),
                _ => Cell::Nothing,
            },
            (false, Some(c)) => Cell::Char(c),
            _ => Cell::Nothing,
        }
    };
    let code_of = |u: u8| {
        CODES
            .iter()
            .find(|(x, _)| *x == u)
            .map(|(_, c)| match (kbd, *c) {
                (ISO, 50) => 10,
                (ISO, 10) => 50,
                (_, c) => c,
            })
    };
    let mut r = Reading::default();
    let mut shifted_cut = Vec::new();
    for u in USAGES {
        let Some(code) = code_of(u) else { continue };
        let (plain, up) = (key(code, 0), key(code, SH));
        for (m, c) in [
            (0, plain),
            (SHIFT, up),
            (ALTGR, key(code, OPT)),
            (SHIFT | ALTGR, key(code, OPT | SH)),
        ] {
            r.cells.push(((u, m), c));
        }
        if plain != up && key(code, CAPS_ON) == up {
            r.caps.insert(u);
        }
        // Shortcuts are looked up with Cmd held: Russian and Tamil layouts turn to Latin letters then.
        if let Cell::Char(c) = key(code, CMD) {
            r.cuts.entry(c.to_ascii_lowercase()).or_insert((u, 0));
        }
        for c in [plain, up] {
            match c {
                Cell::Char(d) if d.is_ascii_digit() => shifted_cut.push((d, u, 0)), // French digits: the key, no Shift
                _ => {}
            }
        }
        if let Cell::Char(c) = key(code, CMD | SH) {
            shifted_cut.push((c, u, SHIFT));
        }
    }
    for (c, u, f) in shifted_cut {
        r.cuts.entry(c).or_insert((u, f)); // a key without Shift was found first, if there is one
    }
    r.cuts.retain(|c, _| CHARS.contains(c));
    for c in 'a'..='z' {
        if let Some(k) = r.cuts.get(&c).copied() {
            r.cuts.insert(c.to_ascii_uppercase(), k);
        }
    }
    Some(r)
}

/// Every layout macOS has, by its id: for tests.
pub fn all() -> Vec<(String, String)> {
    #[link(name = "Carbon", kind = "framework")]
    extern "C" {
        fn TISCreateInputSourceList(
            filter: *const c_void,
            all: u8,
        ) -> core_foundation_sys::array::CFArrayRef;
    }
    // SAFETY: the Create rule for the list; its members live as long as it does.
    unsafe {
        let list = TISCreateInputSourceList(std::ptr::null(), 1);
        if list.is_null() {
            return Vec::new();
        }
        let list = core_foundation::array::CFArray::<*const c_void>::wrap_under_create_rule(list);
        let sources: Vec<Source> = list.get_all_values();
        sources
            .into_iter()
            .filter(|s| {
                string(*s, kTISPropertyInputSourceType)
                    == CFString::wrap_under_get_rule(kTISTypeKeyboardLayout)
            })
            .filter_map(|s| Some((string(s, kTISPropertyInputSourceID), reading(s)?.table())))
            .collect()
    }
}

pub fn read() -> Option<Layout> {
    let n = now()?;
    let mut r = reading(n.layout.as_CFTypeRef())?;
    // SAFETY: constants; comparing two CFStrings.
    let (mut name, helper) = unsafe {
        let p = n.picked.as_CFTypeRef();
        let kind = string(p, kTISPropertyInputSourceType);
        let latin = TISGetInputSourceProperty(p, kTISPropertyInputSourceIsASCIICapable);
        let latin = !latin.is_null() && latin == core_foundation_sys::number::kCFBooleanTrue.cast();
        let layout = kind == CFString::wrap_under_get_rule(kTISTypeKeyboardLayout);
        (string(p, kTISPropertyLocalizedName), !layout && !latin)
    };
    if name.is_empty() {
        name = "Mac".into();
    }
    r.helper = helper;
    Some(Layout {
        name: short(&name),
        table: r.table(),
    })
}

#[link(name = "System", kind = "dylib")]
extern "C" {
    static _dispatch_main_q: c_void;
    fn dispatch_async_f(
        queue: *const c_void,
        context: *mut c_void,
        work: extern "C" fn(*mut c_void),
    );
}

/// A thread that sleeps, and hands the asking to the main thread's queue.
pub fn on_main_every_half_second(ask: impl Fn() + Send + 'static) {
    type Ask = Box<dyn Fn() + Send>;
    extern "C" fn go(ctx: *mut c_void) {
        // SAFETY: the box below, never freed: this runs for as long as the program.
        let f = unsafe { &*(ctx as *const Ask) };
        let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(f));
    }
    let ctx = Box::into_raw(Box::new(Box::new(ask) as Ask)) as usize;
    let _ = std::thread::Builder::new()
        .name("layout".into())
        .spawn(move || loop {
            // SAFETY: the main queue is a static of the system; ctx lives for ever.
            unsafe { dispatch_async_f(&raw const _dispatch_main_q, ctx as *mut c_void, go) };
            std::thread::sleep(std::time::Duration::from_millis(500));
        });
}

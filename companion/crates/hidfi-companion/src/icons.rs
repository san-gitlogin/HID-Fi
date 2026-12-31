//! The app in the menu bar and the taskbar, and the devices in its list (assets/, all made by package/make-tray-icons.py): HID-Fi's
//! logo with a light whose shape says how things are. macOS: logo and light apart, the logo in the menu bar's own colour; elsewhere on
//! its cyan tile.

use hidfi_companion::menu::{Glance, How, Icon, Thing};

/// RGBA pixels, width, height.
pub type Pixels = (Vec<u8>, u32, u32);

fn pixels(bytes: &[u8]) -> Pixels {
    let dec = png::Decoder::new(std::io::Cursor::new(bytes));
    let mut r = dec.read_info().expect("bundled icon");
    let mut buf = vec![0; r.output_buffer_size().expect("icon size")];
    let info = r.next_frame(&mut buf).expect("bundled icon");
    buf.truncate(info.buffer_size());
    (buf, info.width, info.height)
}

/// The app's icon on its tile.
pub fn rgba(kind: Icon) -> Pixels {
    pixels(match kind {
        Icon::Idle => include_bytes!("../assets/color-idle-64.png"),
        Icon::Ready => include_bytes!("../assets/color-ready-64.png"),
        Icon::Live => include_bytes!("../assets/color-live-64.png"),
        Icon::Busy => include_bytes!("../assets/color-busy-64.png"),
        Icon::Attention => include_bytes!("../assets/color-attention-64.png"),
        Icon::Problem => include_bytes!("../assets/color-problem-64.png"),
    })
}

/// macOS: the logo (its shape only) and its light, as PNG.
#[cfg(target_os = "macos")]
pub fn mac(kind: Icon) -> (&'static [u8], &'static [u8]) {
    let light: &[u8] = match kind {
        Icon::Idle => include_bytes!("../assets/mac-idle-light-44.png"),
        Icon::Ready => include_bytes!("../assets/mac-ready-light-44.png"),
        Icon::Live => include_bytes!("../assets/mac-live-light-44.png"),
        Icon::Busy => include_bytes!("../assets/mac-busy-light-44.png"),
        Icon::Attention => include_bytes!("../assets/mac-attention-light-44.png"),
        Icon::Problem => include_bytes!("../assets/mac-problem-light-44.png"),
    };
    (include_bytes!("../assets/mac-logo-44.png"), light)
}

/// macOS: the same for a line of the menu's summary.
#[cfg(target_os = "macos")]
pub fn mac_device(g: &Glance) -> (&'static [u8], &'static [u8]) {
    macro_rules! png {
        ($n:literal) => {
            include_bytes!(concat!("../assets/mac-menu-", $n, ".png"))
        };
    }
    let body: &[u8] = match g.thing {
        Thing::Core => png!("core"),
        Thing::Mini => png!("mini"),
    };
    let light: &[u8] = match (g.thing, g.how) {
        (Thing::Core, How::Ok) => png!("core-ok"),
        (Thing::Core, How::Near) => png!("core-near"),
        (Thing::Core, How::Live) => png!("core-live"),
        (Thing::Core, How::Busy) => png!("core-busy"),
        (Thing::Core, How::Warn) => png!("core-warn"),
        (Thing::Core, How::Bad) => png!("core-bad"),
        (Thing::Core, How::None) => png!("core-none"),
        (Thing::Mini, How::Ok) => png!("mini-ok"),
        (Thing::Mini, How::Near) => png!("mini-near"),
        (Thing::Mini, How::Live) => png!("mini-live"),
        (Thing::Mini, How::Busy) => png!("mini-busy"),
        (Thing::Mini, How::Warn) => png!("mini-warn"),
        (Thing::Mini, How::Bad) => png!("mini-bad"),
        (Thing::Mini, How::None) => png!("mini-none"),
    };
    (body, light)
}

/// Windows and Linux: a line of the menu's summary, what it is and how it is, as PNG.
pub fn device(g: &Glance) -> &'static [u8] {
    macro_rules! png {
        ($n:literal) => {
            include_bytes!(concat!("../assets/menu-", $n, "-36.png"))
        };
    }
    match (g.thing, g.how) {
        (Thing::Core, How::Ok) => png!("core-ok"),
        (Thing::Core, How::Near) => png!("core-near"),
        (Thing::Core, How::Live) => png!("core-live"),
        (Thing::Core, How::Busy) => png!("core-busy"),
        (Thing::Core, How::Warn) => png!("core-warn"),
        (Thing::Core, How::Bad) => png!("core-bad"),
        (Thing::Core, How::None) => png!("core-none"),
        (Thing::Mini, How::Ok) => png!("mini-ok"),
        (Thing::Mini, How::Near) => png!("mini-near"),
        (Thing::Mini, How::Live) => png!("mini-live"),
        (Thing::Mini, How::Busy) => png!("mini-busy"),
        (Thing::Mini, How::Warn) => png!("mini-warn"),
        (Thing::Mini, How::Bad) => png!("mini-bad"),
        (Thing::Mini, How::None) => png!("mini-none"),
    }
}

/// The same as pixels, for the menus of macOS and Windows.
#[cfg(any(target_os = "macos", windows))]
pub fn device_rgba(g: &Glance) -> Pixels {
    pixels(device(g))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_icon_decodes_to_rgba() {
        for k in [
            Icon::Idle,
            Icon::Busy,
            Icon::Ready,
            Icon::Live,
            Icon::Attention,
            Icon::Problem,
        ] {
            let (px, w, h) = rgba(k);
            assert_eq!(px.len(), (w * h * 4) as usize);
            assert!(w >= 22 && w == h);
        }
        for thing in [Thing::Core, Thing::Mini] {
            for how in [
                How::Ok,
                How::Near,
                How::Live,
                How::Busy,
                How::Warn,
                How::Bad,
                How::None,
            ] {
                let text = String::new();
                let (px, w, h) = pixels(device(&Glance { thing, how, text }));
                assert_eq!((px.len(), w, h), (36 * 36 * 4, 36, 36));
            }
        }
    }

    /// The Windows app icon (build.rs puts it in the .exe as icon 1): every size
    /// Windows asks for, each a real image of that size - Windows picks the closest,
    /// and a missing small size is drawn blurry in the title bar and taskbar.
    #[test]
    fn the_windows_app_icon_has_every_size() {
        let ico: &[u8] = include_bytes!("../assets/app.ico");
        let u16_at = |o: usize| u16::from_le_bytes([ico[o], ico[o + 1]]) as usize;
        let u32_at = |o: usize| u32::from_le_bytes(ico[o..o + 4].try_into().unwrap()) as usize;
        assert_eq!((u16_at(0), u16_at(2)), (0, 1), "an .ico file");
        let mut sizes = Vec::new();
        for i in 0..u16_at(4) {
            let d = 6 + 16 * i;
            let side = if ico[d] == 0 { 256 } else { ico[d] as u32 };
            let (len, at) = (u32_at(d + 8), u32_at(d + 12));
            let dec = png::Decoder::new(std::io::Cursor::new(&ico[at..at + len]));
            let info = dec.read_info().expect("each size is a PNG").info().clone();
            assert_eq!(
                (info.width, info.height),
                (side, side),
                "the image is the size it claims"
            );
            sizes.push(side);
        }
        sizes.sort();
        assert_eq!(sizes, [16, 20, 24, 32, 40, 48, 64, 256]);
    }
}

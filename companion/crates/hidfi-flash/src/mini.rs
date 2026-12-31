//! The program of a HID-Fi Mini onto an ESP32-C3, over the chip's own USB. Its ROM loader is enough: no stub, and a broken
//! write is never the end of a chip, because that loader cannot be overwritten.
//!
//! Nothing is written before the chip has said that it is a C3 and the one that was meant. Keys and settings (`nvs`) are only
//! erased when it is made a Mini; an update leaves them, so the Mini stays in its home.

use crate::flasher::{FlashError, Flasher, SECTOR};
use crate::image;
use crate::port::Port;
use crate::proto::SafeWrite;

pub const CHIP: u32 = 5;
const FLASH: u32 = 4 * 1024 * 1024;
const NVS: (u32, usize) = (0x9000, 0x5000);

/// The Mini's program as it is built (mini/build.sh), each part at its place.
#[derive(Clone, Copy)]
pub struct Parts<'a> {
    pub boot: &'a [u8],
    pub table: &'a [u8],
    pub choice: &'a [u8],
    pub app: &'a [u8],
    /// What it needs to know "Hi ESP".
    pub ear: &'a [u8],
}
impl<'a> Parts<'a> {
    /// In the order they are written: whatever is cut off, the bootloader comes last.
    fn list(&self) -> [(u32, &'a [u8]); 5] {
        [
            (0x29_0000, self.ear),
            (0x1_0000, self.app),
            (0xE000, self.choice),
            (0x8000, self.table),
            (0, self.boot),
        ]
    }
    pub fn size(&self) -> usize {
        self.list().iter().map(|p| p.1.len()).sum()
    }
    /// Is this a Mini's program at all, whole, and does each part fit where it goes?
    pub fn check(&self) -> Result<(), String> {
        for (what, i) in [("start program", self.boot), ("program", self.app)] {
            if image::identify(i).map(|m| m.chip_id as u32) != Some(CHIP)
                || !image::image_is_valid(i)
            {
                return Err(format!("the Mini's {what} is damaged or for another chip"));
            }
        }
        let t = image::parse_table(self.table).ok_or("the Mini's table is damaged")?;
        for (at, bytes) in [
            (0x29_0000, self.ear),
            (0x1_0000, self.app),
            (0xE000, self.choice),
        ] {
            let fits = t
                .iter()
                .any(|p| p.offset == at && bytes.len() <= p.size as usize && !bytes.is_empty());
            if !fits {
                return Err(format!(
                    "a part of the Mini's program does not fit at {at:#x}"
                ));
            }
        }
        if self.boot.len() > 0x8000 {
            return Err("the Mini's start program is too long".into());
        }
        Ok(())
    }
}

/// `mac`: the chip that was meant. `keep`: an update, its home and settings stay. `told`: bytes written of all; false stops it.
pub fn write<P: Port>(
    f: &mut Flasher<P>,
    mac: [u8; 6],
    parts: Parts,
    keep: bool,
    told: &mut dyn FnMut(usize, usize) -> bool,
) -> Result<(), FlashError> {
    parts.check().map_err(FlashError::Check)?;
    f.enter_bootloader_usb()?;
    let r = go(f, mac, parts, keep, told);
    // Whatever happened, it is not left waiting in the loader: untouched, it goes on with what it was doing.
    let up = f.hard_reset();
    r.and(up)
}
/// "Which one is this?": the light of an ESP32-C3 board blinks, twice a second, for 8 s or until `on` says no. It works with any
/// program on it, or none: the chip's own loader does it, nothing is written, and the board starts again afterwards.
pub fn blink<P: Port>(
    f: &mut Flasher<P>,
    mac: [u8; 6],
    on: &mut dyn FnMut() -> bool,
) -> Result<(), FlashError> {
    f.enter_bootloader_usb()?;
    let r = (|| {
        the_one(f, mac)?;
        f.safe_write(SafeWrite::C3LightOff)?;
        f.safe_write(SafeWrite::C3LightIs)?;
        for i in 0..32 {
            if !on() {
                break;
            }
            f.safe_write(if i % 2 == 0 {
                SafeWrite::C3LightOn
            } else {
                SafeWrite::C3LightOff
            })?;
            f.port.sleep_ms(250);
        }
        f.safe_write(SafeWrite::C3LightOff)
    })();
    let up = f.hard_reset();
    r.and(up)
}
/// It is a C3, the one that was meant, and it stays awake.
fn the_one<P: Port>(f: &mut Flasher<P>, mac: [u8; 6]) -> Result<(), FlashError> {
    f.sync()?;
    let chip = f.chip_id()?;
    if chip != CHIP {
        return Err(FlashError::WrongChip(chip));
    }
    if f.mac_c3()? != mac {
        return Err(FlashError::Check(
            "another board is on this cable now".into(),
        ));
    }
    // Reached over USB the chip's watchdogs run on, and would restart it in the middle.
    for w in SafeWrite::QUIET_C3 {
        f.safe_write(*w)?;
    }
    Ok(())
}
fn go<P: Port>(
    f: &mut Flasher<P>,
    mac: [u8; 6],
    parts: Parts,
    keep: bool,
    told: &mut dyn FnMut(usize, usize) -> bool,
) -> Result<(), FlashError> {
    the_one(f, mac)?;
    f.attach_flash(FLASH)?;
    let empty = vec![0xFF; NVS.1];
    let mut all: Vec<(u32, &[u8])> = Vec::new();
    if !keep {
        all.push((NVS.0, &empty));
    }
    all.extend(parts.list());
    let total: usize = all
        .iter()
        .map(|p| p.1.len().next_multiple_of(SECTOR as usize))
        .sum();
    let mut done = 0;
    for (at, bytes) in all {
        f.write(at, bytes, &mut |n| told(done + n, total))?;
        done += bytes.len().next_multiple_of(SECTOR as usize);
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::proto::{EFUSE_RANGE_C3, FORBIDDEN};
    use crate::sim::{Sim, FLASH as SIM_FLASH};

    const MAC: [u8; 6] = [0x58, 0x8C, 0x81, 1, 2, 3];
    fn image(len: usize, fill: u8, chip: u8) -> Vec<u8> {
        use sha2::{Digest, Sha256};
        let mut v = vec![0u8; 24];
        (v[0], v[1], v[12], v[23]) = (0xE9, 1, chip, 1);
        v.extend([0, 0, 0, 0]);
        v.extend((len as u32).to_le_bytes());
        v.extend(vec![fill; len]);
        while v.len() % 16 != 15 {
            v.push(0);
        }
        v.push(0);
        let h = Sha256::digest(&v);
        v.extend(h);
        v
    }
    fn table() -> Vec<u8> {
        let mut v = vec![];
        for (kind, sub, at, size, name) in [
            (1u8, 2u8, 0x9000u32, 0x5000u32, "nvs"),
            (1, 0, 0xE000, 0x2000, "otadata"),
            (0, 16, 0x1_0000, 0x14_0000, "app0"),
            (0, 17, 0x15_0000, 0x14_0000, "app1"),
            (1, 130, 0x29_0000, 0x16_0000, "spiffs"),
        ] {
            v.extend([0xAA, 0x50, kind, sub]);
            v.extend(at.to_le_bytes());
            v.extend(size.to_le_bytes());
            let mut n = [0u8; 16];
            n[..name.len()].copy_from_slice(name.as_bytes());
            v.extend(n);
            v.extend([0; 4]);
        }
        v.resize(0xC00, 0xFF);
        v
    }
    struct Files([Vec<u8>; 5]);
    impl Files {
        fn new(fill: u8) -> Files {
            Files([
                image(9000, fill, 5),
                table(),
                vec![fill; 0x2000],
                image(50_000, fill, 5),
                vec![fill ^ 1; 30_000],
            ])
        }
        fn parts(&self) -> Parts<'_> {
            Parts {
                boot: &self.0[0],
                table: &self.0[1],
                choice: &self.0[2],
                app: &self.0[3],
                ear: &self.0[4],
            }
        }
    }
    fn chip() -> Sim {
        let mut s = Sim::new(vec![0xAB; SIM_FLASH], MAC);
        s.jtag = true;
        s.faults.chip_id = Some(5);
        s
    }
    fn holds(s: &Sim, f: &Files) -> bool {
        f.parts()
            .list()
            .iter()
            .all(|(at, b)| &s.flash[*at as usize..*at as usize + b.len()] == *b)
    }

    #[test]
    fn a_new_chip_becomes_a_mini_and_forgets_what_it_was() {
        let (files, mut f) = (Files::new(7), Flasher::new(chip()));
        let mut last = (0, 0);
        write(&mut f, MAC, files.parts(), false, &mut |a, b| {
            assert!(a >= last.0 && a <= b, "{a} of {b}");
            last = (a, b);
            true
        })
        .unwrap();
        assert_eq!(last.0, last.1, "told to the end");
        let s = &f.port;
        assert!(holds(s, &files) && s.flash[0x9000..0xE000].iter().all(|b| *b == 0xFF));
        assert!(
            s.flash[0x15_0000..0x29_0000].iter().all(|b| *b == 0xAB),
            "nothing else is touched"
        );
        assert!(!s.waits_in_loader(), "and it was started");
        assert!(FORBIDDEN.iter().all(|(op, _)| !s.seen.contains(op)));
        assert!(s.reg_writes.iter().all(|w| !EFUSE_RANGE_C3.contains(&w.0)));
    }

    #[test]
    fn a_light_blinks_and_nothing_is_written() {
        for stop_after in [usize::MAX, 5, 0] {
            let mut f = Flasher::new(chip());
            let mut n = 0;
            blink(&mut f, MAC, &mut || {
                n += 1;
                n <= stop_after
            })
            .unwrap();
            let s = &f.port;
            let of = |w: SafeWrite| s.reg_writes.iter().filter(|x| x.0 == w.target().0).count();
            assert_eq!(of(SafeWrite::C3LightOn), stop_after.min(32).div_ceil(2));
            let last = s
                .reg_writes
                .iter()
                .rfind(|w| (0x6000_4000..0x6000_5000).contains(&w.0));
            assert_eq!(
                last.unwrap().0,
                SafeWrite::C3LightOff.target().0,
                "dark at the end"
            );
            assert_eq!(s.written_total(), 0);
            assert!(
                s.flash.iter().all(|b| *b == 0xAB) && !s.waits_in_loader(),
                "and it goes on"
            );
        }
        for (id, mac) in [(9, MAC), (5, [1; 6])] {
            let mut s = chip();
            s.faults.chip_id = Some(id);
            let mut f = Flasher::new(s);
            assert!(blink(&mut f, mac, &mut || true).is_err());
            assert!(!f
                .port
                .reg_writes
                .iter()
                .any(|w| (0x6000_4000..0x6000_5000).contains(&w.0)));
            assert!(!f.port.waits_in_loader(), "another board goes on too");
        }
    }

    #[test]
    fn an_update_leaves_its_home() {
        let (files, mut f) = (Files::new(9), Flasher::new(chip()));
        write(&mut f, MAC, files.parts(), true, &mut |_, _| true).unwrap();
        assert!(holds(&f.port, &files) && f.port.flash[0x9000..0xE000].iter().all(|b| *b == 0xAB));
    }

    #[test]
    fn another_chip_or_another_board_is_not_touched_and_goes_on() {
        let files = Files::new(1);
        for (chip_id, mac, want) in [
            (9, MAC, FlashError::WrongChip(9)),
            (13, MAC, FlashError::WrongChip(13)),
            (
                5,
                [1; 6],
                FlashError::Check("another board is on this cable now".into()),
            ),
        ] {
            let mut s = chip();
            s.faults.chip_id = Some(chip_id);
            let mut f = Flasher::new(s);
            assert_eq!(
                write(&mut f, mac, files.parts(), false, &mut |_, _| true),
                Err(want)
            );
            assert_eq!(f.port.written_total(), 0);
            assert!(f.port.flash.iter().all(|b| *b == 0xAB) && !f.port.waits_in_loader());
        }
    }

    #[test]
    fn cut_off_anywhere_the_next_try_works() {
        let files = Files::new(3);
        for cut in [1, 5000, 0x5000, 40_000, 90_000, 105_000] {
            let mut s = chip();
            s.faults.power_cut_after_bytes = Some(cut);
            let mut f = Flasher::new(s);
            assert!(
                write(&mut f, MAC, files.parts(), false, &mut |_, _| true).is_err(),
                "{cut}"
            );
            let mut s = f.port;
            s.reconnect();
            let mut f = Flasher::new(s);
            write(&mut f, MAC, files.parts(), false, &mut |_, _| true).unwrap();
            assert!(holds(&f.port, &files), "{cut}");
        }
    }

    #[test]
    fn a_wrong_bit_is_found_and_a_no_stops_it() {
        let files = Files::new(3);
        let mut s = chip();
        s.faults.flip_bit_in_block = Some(30);
        assert!(matches!(
            write(
                &mut Flasher::new(s),
                MAC,
                files.parts(),
                false,
                &mut |_, _| true
            ),
            Err(FlashError::Check(_)) | Err(FlashError::Refused(..))
        ));
        assert_eq!(
            write(
                &mut Flasher::new(chip()),
                MAC,
                files.parts(),
                false,
                &mut |n, _| n < 40_000
            ),
            Err(FlashError::Cancelled)
        );
    }

    #[test]
    fn a_damaged_or_foreign_program_is_never_sent() {
        let good = Files::new(3);
        let bad = |change: &dyn Fn(&mut Files)| {
            let mut b = Files::new(3);
            change(&mut b);
            let mut f = Flasher::new(chip());
            assert!(matches!(
                write(&mut f, MAC, b.parts(), false, &mut |_, _| true),
                Err(FlashError::Check(_))
            ));
            assert!(f.port.seen.is_empty(), "the chip was not even asked");
        };
        good.parts().check().unwrap();
        bad(&|b| b.0[3][30_000] ^= 1);
        bad(&|b| b.0[3] = image(50_000, 3, 9));
        bad(&|b| b.0[0] = image(50_000, 3, 5));
        bad(&|b| b.0[1][0] = 0);
        bad(&|b| b.0[3] = image(0x14_0000, 3, 5));
        bad(&|b| b.0[4].clear());
    }
}

//! One picture of the screen for the AI (docs/AI_NEXT.md, D-44): taken when asked, made small, never kept on disk.

use crate::frame::Frame;
use crate::pipeline::Source;
use std::time::{Duration, Instant};

/// The long side of the picture: enough to read a page's text, and about 1,500 tokens.
const LONG: usize = 1366;

/// A capture's first picture can take a moment.
const PATIENCE: Duration = Duration::from_millis(if cfg!(test) { 2000 } else { 5000 });

pub struct Picture {
    pub jpeg: Vec<u8>,
    pub width: usize,
    pub height: usize,
}

type Open = Box<dyn Fn(Option<u32>) -> Result<Box<dyn Source>, String> + Send + Sync>;
static INSTEAD: std::sync::OnceLock<Open> = std::sync::OnceLock::new();

/// Another screen than the real one (tests, the serve example).
pub fn from(open: Open) {
    let _ = INSTEAD.set(open);
}

/// The ids of this computer's screens. The system once took over 20 s to say so to a new process (2026-12-23): after 3 s
/// it is one screen, the main one.
pub fn screens() -> Vec<u32> {
    if INSTEAD.get().is_some() {
        return vec![1];
    }
    within(Duration::from_secs(3), || {
        crate::display::list().iter().map(|d| d.id).collect()
    })
    .unwrap_or_default()
}

/// What `f` says, if it says it in time; it is not waited for longer.
fn within<T: Send + 'static>(t: Duration, f: impl FnOnce() -> T + Send + 'static) -> Option<T> {
    let (tx, rx) = std::sync::mpsc::channel();
    std::thread::spawn(move || {
        let _ = tx.send(f());
    });
    rx.recv_timeout(t).ok()
}

pub fn picture(display: Option<u32>) -> Result<Picture, String> {
    take(match INSTEAD.get() {
        Some(open) => open(display)?,
        None => crate::screen(display, 10)?,
    })
}

fn take(mut s: Box<dyn Source>) -> Result<Picture, String> {
    let until = Instant::now() + PATIENCE;
    let mut got = None;
    while got.is_none() {
        s.grab(true, &mut |f| got = small(f))?;
        if got.is_none() {
            if Instant::now() > until {
                return Err("no picture came from the screen".into());
            }
            std::thread::sleep(Duration::from_millis(30));
        }
    }
    let (rgb, w, h) = got.ok_or("no picture")?;
    let mut jpeg = Vec::new();
    jpeg_encoder::Encoder::new(&mut jpeg, 70)
        .encode(&rgb, w as u16, h as u16, jpeg_encoder::ColorType::Rgb)
        .map_err(|e| e.to_string())?;
    Ok(Picture {
        jpeg,
        width: w,
        height: h,
    })
}

/// RGB, each pixel the average of those it stands for: thin letters stay readable. Never made larger, so each stands for
/// at least one.
fn small(f: &Frame) -> Option<(Vec<u8>, usize, usize)> {
    if !f.is_valid() {
        return None;
    }
    let (sw, sh) = (f.width as usize, f.height as usize);
    let long = sw.max(sh);
    let (w, h) = if long <= LONG {
        (sw, sh)
    } else {
        ((sw * LONG / long).max(1), (sh * LONG / long).max(1))
    };
    let mut out = Vec::with_capacity(w * h * 3);
    for y in 0..h {
        let (y0, y1) = (y * sh / h, (y + 1) * sh / h);
        for x in 0..w {
            let (x0, x1) = (x * sw / w, (x + 1) * sw / w);
            let mut sum = [0u32; 3];
            for sy in y0..y1 {
                let row = &f.bgra[sy * f.stride + x0 * 4..sy * f.stride + x1 * 4];
                for p in row.as_chunks::<4>().0 {
                    sum[0] += p[2] as u32;
                    sum[1] += p[1] as u32;
                    sum[2] += p[0] as u32;
                }
            }
            let n = ((y1 - y0) * (x1 - x0)) as u32;
            out.extend(sum.map(|s| (s / n) as u8));
        }
    }
    Some((out, w, h))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_big_screen_is_made_small_with_its_colours_and_shape() {
        // Left half red, right half blue, with rows padded as real captures are.
        let (w, h, stride) = (3000usize, 2000usize, 3000 * 4 + 64);
        let mut b = vec![0u8; stride * h];
        for y in 0..h {
            for x in 0..w {
                let p = &mut b[y * stride + x * 4..][..4];
                p.copy_from_slice(if x < w / 2 {
                    &[0, 0, 255, 255]
                } else {
                    &[255, 0, 0, 255]
                });
            }
        }
        let f = Frame {
            width: w as u32,
            height: h as u32,
            stride,
            bgra: &b,
        };
        let (rgb, sw, sh) = small(&f).unwrap();
        assert_eq!((sw, sh, rgb.len()), (1366, 910, 1366 * 910 * 3));
        assert_eq!(rgb[..3], [255, 0, 0]);
        assert_eq!(rgb[rgb.len() - 3..], [0, 0, 255]);
    }

    #[test]
    fn every_pixel_is_the_average_of_its_own() {
        let (w, h) = (2732usize, 1366usize);
        let v = |x: usize, y: usize, c: usize| ((x * 7 + y * 13 + c * 31) % 251) as u32;
        let mut b = vec![255u8; w * h * 4];
        for y in 0..h {
            for x in 0..w {
                for c in 0..3 {
                    b[(y * w + x) * 4 + c] = v(x, y, c) as u8;
                }
            }
        }
        let f = Frame {
            width: w as u32,
            height: h as u32,
            stride: w * 4,
            bgra: &b,
        };
        let (rgb, sw, sh) = small(&f).unwrap();
        assert_eq!((sw, sh), (1366, 683));
        for y in 0..sh {
            for x in 0..sw {
                for c in 0..3 {
                    let four = v(2 * x, 2 * y, c)
                        + v(2 * x + 1, 2 * y, c)
                        + v(2 * x, 2 * y + 1, c)
                        + v(2 * x + 1, 2 * y + 1, c);
                    assert_eq!(
                        rgb[(y * sw + x) * 3 + 2 - c] as u32,
                        four / 4,
                        "{x},{y},{c}"
                    );
                }
            }
        }
    }

    /// Gives its picture at the nth asking.
    struct Slow(u32);
    impl Source for Slow {
        fn size(&self) -> (u32, u32) {
            (2, 1)
        }
        fn grab(&mut self, _: bool, f: &mut dyn FnMut(&Frame)) -> Result<bool, String> {
            self.0 = self.0.saturating_sub(1);
            if self.0 > 0 {
                return Ok(false);
            }
            let b = [1u8, 2, 3, 255, 4, 5, 6, 255];
            f(&Frame {
                width: 2,
                height: 1,
                stride: 8,
                bgra: &b,
            });
            Ok(true)
        }
    }

    #[test]
    fn a_screen_that_takes_a_moment_is_waited_for_and_one_that_never_answers_is_not() {
        let p = take(Box::new(Slow(5))).unwrap();
        assert_eq!((p.width, p.height, &p.jpeg[..2]), (2, 1, &[0xff, 0xd8][..]));
        let t = Instant::now();
        assert!(take(Box::new(Slow(u32::MAX))).is_err());
        assert!(t.elapsed() >= PATIENCE && t.elapsed() < PATIENCE * 10);
    }

    #[test]
    fn a_system_that_does_not_answer_is_not_waited_for() {
        let t = Instant::now();
        let slow = within(Duration::from_millis(50), || {
            std::thread::sleep(Duration::from_secs(5))
        });
        assert!(slow.is_none() && t.elapsed() < Duration::from_secs(3));
        assert_eq!(within(Duration::from_secs(5), || 7), Some(7));
    }

    #[test]
    fn a_small_one_is_left_as_it_is_and_a_broken_one_refused() {
        let b = [1u8, 2, 3, 255, 4, 5, 6, 255];
        let f = |bgra, width| Frame {
            width,
            height: 1,
            stride: 8,
            bgra,
        };
        assert_eq!(small(&f(&b, 2)).unwrap(), (vec![3, 2, 1, 6, 5, 4], 2, 1));
        assert!(small(&f(&b, 3)).is_none());
    }
}

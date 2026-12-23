//! One picture of the screen for the AI (docs/AI_NEXT.md, D-44): taken when asked, made small, never kept on disk.

use crate::frame::Frame;
use crate::pipeline::Source;
use std::time::{Duration, Instant};

/// The long side of the picture: enough to read a page's text, and about 1,500 tokens.
const LONG: usize = 1366;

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

pub fn picture(display: Option<u32>) -> Result<Picture, String> {
    let mut s = match INSTEAD.get() {
        Some(open) => open(display)?,
        None => crate::screen(display, 10)?,
    };
    let until = Instant::now() + Duration::from_secs(5);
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

/// RGB, each pixel the average of those it stands for: thin letters stay readable.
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
        let (y0, y1) = (y * sh / h, ((y + 1) * sh / h).max(y * sh / h + 1));
        for x in 0..w {
            let (x0, x1) = (x * sw / w, ((x + 1) * sw / w).max(x * sw / w + 1));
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

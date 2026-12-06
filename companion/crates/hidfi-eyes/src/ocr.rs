//! Rung 3: the words in the front window, read by the OS's own text recognition (Apple Vision),
//! for apps whose accessibility says little. Text and boxes, never a picture sent to a model.
//! Port of tools/agent/ocr.py (measured: a System Settings window as 51 lines, ~168 tokens -
//! 11.6x less than its screenshot). Needs the Screen Recording permission.

use crate::mac;
use objc2::encode::{Encoding, RefEncode};
use objc2::rc::{Allocated, Retained};
use objc2::runtime::AnyObject;
use objc2::{class, msg_send};
use objc2_foundation::{NSArray, NSDictionary, NSRect, NSString};

#[repr(C)]
#[derive(Clone, Copy)]
struct CGRect {
    x: f64,
    y: f64,
    w: f64,
    h: f64,
}

/// An opaque CGImage, so objc2 can check the pointer Vision expects (`^{CGImage=}`).
#[repr(C)]
struct CGImage {
    _private: [u8; 0],
}
unsafe impl RefEncode for CGImage {
    const ENCODING_REF: Encoding = Encoding::Pointer(&Encoding::Struct("CGImage", &[]));
}

#[link(name = "CoreGraphics", kind = "framework")]
extern "C" {
    static CGRectNull: CGRect;
    fn CGWindowListCreateImage(bounds: CGRect, list: u32, window: u32, image: u32) -> *mut CGImage;
    fn CGImageRelease(img: *mut CGImage);
}

#[link(name = "Vision", kind = "framework")]
extern "C" {}

const INCLUDING_WINDOW: u32 = 1 << 3;
const BOUNDS_IGNORE_FRAMING: u32 = 1 << 0;

/// One recognised line: its text, its centre in screen points, the recogniser's confidence.
#[derive(Debug, Clone)]
pub struct Line {
    pub text: String,
    pub centre: (f64, f64),
    pub confidence: f32,
}

/// The front window's text lines, top to bottom.
pub fn lines(min_confidence: f32) -> Vec<Line> {
    let Some(pid) = mac::front_pid() else {
        return vec![];
    };
    let Some(win) = mac::windows_on_screen()
        .into_iter()
        .find(|w| w.pid == pid && w.layer == 0)
    else {
        return vec![];
    };
    let (bx, by, bw, bh) = win.bounds;
    let img = unsafe {
        CGWindowListCreateImage(
            CGRectNull,
            INCLUDING_WINDOW,
            win.number,
            BOUNDS_IGNORE_FRAMING,
        )
    };
    if img.is_null() {
        return vec![];
    }
    let mut out = vec![];
    unsafe {
        let req: Retained<AnyObject> = msg_send![class!(VNRecognizeTextRequest), new];
        let _: () = msg_send![&*req, setRecognitionLevel: 0isize]; // accurate
        let _: () = msg_send![&*req, setUsesLanguageCorrection: false]; // UI labels are not prose
        let opts = NSDictionary::<NSString, AnyObject>::new();
        let handler: Allocated<AnyObject> = msg_send![class!(VNImageRequestHandler), alloc];
        let handler: Retained<AnyObject> =
            msg_send![handler, initWithCGImage: img, options: &*opts];
        let reqs = NSArray::from_retained_slice(std::slice::from_ref(&req));
        let mut err: *mut AnyObject = std::ptr::null_mut();
        let ok: bool = msg_send![&*handler, performRequests: &*reqs, error: &mut err];
        if ok {
            let results: Option<Retained<NSArray<AnyObject>>> = msg_send![&*req, results];
            for obs in results.iter().flat_map(|r| r.iter()) {
                let cands: Retained<NSArray<AnyObject>> = msg_send![&*obs, topCandidates: 1usize];
                let Some(c) = cands.iter().next() else {
                    continue;
                };
                let conf: f32 = msg_send![&*c, confidence];
                if conf < min_confidence {
                    continue;
                }
                let s: Retained<NSString> = msg_send![&*c, string];
                let bb: NSRect = msg_send![&*obs, boundingBox]; // normalised, origin bottom-left
                let cx = bx + (bb.origin.x + bb.size.width / 2.0) * bw;
                let cy = by + (1.0 - (bb.origin.y + bb.size.height / 2.0)) * bh;
                out.push(Line {
                    text: s.to_string(),
                    centre: (cx, cy),
                    confidence: conf,
                });
            }
        }
        CGImageRelease(img);
    }
    out.sort_by(|a, b| {
        ((a.centre.1 / 8.0).round(), a.centre.0)
            .partial_cmp(&((b.centre.1 / 8.0).round(), b.centre.0))
            .unwrap()
    });
    out
}

/// The best match for `text`: an exact line first, then the shortest line containing it.
pub fn find<'a>(text: &str, found: &'a [Line]) -> Option<&'a Line> {
    let t = text.trim().to_lowercase();
    found
        .iter()
        .find(|l| l.text.trim().to_lowercase() == t)
        .or_else(|| {
            found
                .iter()
                .filter(|l| l.text.to_lowercase().contains(&t))
                .min_by_key(|l| l.text.len())
        })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn l(t: &str) -> Line {
        Line {
            text: t.into(),
            centre: (0.0, 0.0),
            confidence: 1.0,
        }
    }

    #[test]
    fn exact_beats_contains_and_shorter_contains_wins() {
        let v = vec![l("Save As…"), l("Save"), l("Autosave settings")];
        assert_eq!(find("save", &v).unwrap().text, "Save");
        assert_eq!(find("settings", &v).unwrap().text, "Autosave settings");
        assert!(find("print", &v).is_none());
    }
}

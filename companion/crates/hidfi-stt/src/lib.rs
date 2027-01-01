//! Speech to text on this computer: for the phone's voice page (D-36) and for the Minis.
//!
//! TinyASR (Apache 2.0) does the work: plain Rust, no C++, no GPU, and its model is part of this program. So nothing is
//! fetched, nothing leaves the computer, and it is ready in a tenth of a second (D-90).
//!
//! This is the only place that knows the engine. A newer one, or a newer model, is taken with `tools/speech.py update`;
//! `companion/speech.json` says which one is here (docs/SPEECH.md).

use std::panic::{catch_unwind, AssertUnwindSafe};
use tinyasr::{Files, Models, Transcription, Vad, VadState};

/// It listens at 16 kHz, mono.
pub const RATE: u32 = tinyasr::SAMPLE_RATE;

/// Whose work the speech engine is: `hidfi-companion --licenses`.
pub const LICENCES: &str = concat!(
    "HID-Fi Companion understands speech with TinyASR and its models, https://github.com/dkaraush/tinyasr, used unchanged.\n",
    "The models were trained mainly on YODAS v3 (ESPnet, CC BY 3.0), https://huggingface.co/datasets/espnet/yodas3.\n",
    "It finds where somebody speaks with Silero VAD, MIT License, Copyright (c) 2020-present Silero Team:\n",
    "Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the ",
    "\"Software\"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, ",
    "distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to ",
    "the following conditions: The above copyright notice and this permission notice shall be included in all copies or substantial portions of ",
    "the Software. THE SOFTWARE IS PROVIDED \"AS IS\", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE ",
    "WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE ",
    "LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN ",
    "CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.\n\nTinyASR:\n",
    include_str!("../../../vendor/tinyasr/LICENSE")
);

const SPEECH: &[u8] = include_bytes!("../models/en.tzf");
const FINDER: &[u8] = include_bytes!("../models/vad.onnx");
/// The model knows more languages than this one (docs/SPEECH.md).
const LANGUAGE: &str = "en";
/// How much a name that was handed over counts. Measured (docs/SPEECH.md): under 1.5 "Hi ESP" is missed more often, from 3
/// on names appear that nobody said.
const NAMES: f32 = 2.0;
/// The engine takes this many names; the first ones count.
pub const MOST_NAMES: usize = 64;
/// A longer recording is cut here: nobody asks a computer for something for two minutes.
const LONGEST: usize = RATE as usize * 120;

#[derive(Debug)]
pub enum SttError {
    Model(String),
    Audio(String),
    Run(String),
}

impl std::fmt::Display for SttError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            SttError::Model(m) => write!(f, "speech model: {m}"),
            SttError::Audio(m) => write!(f, "recording: {m}"),
            SttError::Run(m) => write!(f, "recognition: {m}"),
        }
    }
}

/// A word with its marks ("light."), and when it was said, in seconds from the beginning of the recording.
#[derive(Clone, Debug, PartialEq)]
pub struct Word {
    pub text: String,
    pub from: f32,
    pub to: f32,
}

/// The engine with its model: about 57 MB while it is loaded. Several may ask it at the same time.
pub struct Stt(Models);

impl Stt {
    pub fn load() -> Result<Stt, SttError> {
        let f = Files {
            asr: SPEECH,
            vad: FINDER,
        };
        let mut m = safely(|| Models::load(f))?.map_err(|e| SttError::Model(e.into()))?;
        // Half the cores, at most 4: the screen stream and the computer's own work keep the rest. More are not faster.
        m.set_threads(
            std::thread::available_parallelism().map_or(2, |n| (n.get() / 2).clamp(1, 4)),
        );
        Ok(Stt(m))
    }

    /// 16 kHz mono samples (-1..1) to text. Empty when nothing was said.
    pub fn transcribe(&self, pcm: &[f32]) -> Result<String, SttError> {
        let all: Vec<String> = self.hear(pcm, &[])?.into_iter().map(|w| w.text).collect();
        Ok(all.join(" "))
    }

    /// The same, listening for these names and phrases in particular: what only this home or this computer has.
    pub fn hear(&self, pcm: &[f32], names: &[String]) -> Result<Vec<Word>, SttError> {
        if pcm.len() < RATE as usize / 4 {
            return Ok(vec![]); // under 0.25 s: a tap, not words
        }
        let x = clean(pcm);
        let names: Vec<&str> = names.iter().take(MOST_NAMES).map(String::as_str).collect();
        let all = safely(|| {
            let mut t = Transcription::new(&self.0, LANGUAGE, tinyasr::DEFAULT_BEAM)?;
            t.set_context_phrases(&names, NAMES);
            t.push(&x);
            t.finish();
            let mut all: Vec<Word> = vec![];
            for w in t.by_ref().flatten() {
                match all.last_mut() {
                    Some(l) if w.join => {
                        l.text += &w.text;
                        l.to = w.end;
                    }
                    _ => all.push(Word {
                        text: w.text,
                        from: w.start,
                        to: w.end,
                    }),
                }
            }
            Ok::<_, String>(all)
        })?
        .map_err(SttError::Run)?;
        Ok(said(all))
    }
}

/// A fault in the engine is an error of this one sentence, never the end of the app.
fn safely<T>(f: impl FnOnce() -> T) -> Result<T, SttError> {
    catch_unwind(AssertUnwindSafe(f)).map_err(|_| SttError::Run("the speech engine failed".into()))
}

/// Only sound: a number that is none would stay in the engine's memory of this recording.
fn clean(pcm: &[f32]) -> Vec<f32> {
    pcm.iter()
        .take(LONGEST)
        .map(|v| {
            if v.is_finite() {
                v.clamp(-1.0, 1.0)
            } else {
                0.0
            }
        })
        .collect()
}

/// What was said, or nothing: a sound of thinking is no request. "..." means that the person may go on; here they are done.
fn said(mut all: Vec<Word>) -> Vec<Word> {
    if let Some(l) = all.last_mut() {
        let t = l.text.trim_end_matches("...").trim_end_matches('…').len();
        l.text.truncate(t);
    }
    all.retain(|w| w.text.chars().any(char::is_alphanumeric) || w.text == "%");
    // What a computer has is a disk, in every accent; tasks are found by this word.
    for w in &mut all {
        for (a, b) in [("disc", "disk"), ("Disc", "Disk")] {
            let rest = w.text.strip_prefix(a).unwrap_or("-");
            if rest
                .trim_start_matches('s')
                .chars()
                .all(|c| ".,!?;:".contains(c))
            {
                w.text = format!("{b}{rest}");
            }
        }
    }
    let thinks = |w: &Word| {
        let k = w.text.to_lowercase();
        let k = k.trim_matches(|c: char| !c.is_alphanumeric());
        matches!(k, "uh" | "um" | "hmm" | "mm" | "mhm")
    };
    if all.iter().all(thinks) {
        all.clear();
    }
    all
}

/// Where somebody speaks (Silero VAD): by loudness alone a sentence in a real room never ends, a soft voice is only 5 to 12 dB
/// above it (the Mini project's E20).
pub struct Finder(Vad);

impl Finder {
    pub fn new() -> Result<Finder, SttError> {
        safely(|| Vad::from_onnx(FINDER))?
            .map(Finder)
            .map_err(|e| SttError::Model(e.into()))
    }
    /// From and to, in seconds.
    pub fn spoken(&self, pcm: &[f32]) -> Result<Vec<(f32, f32)>, SttError> {
        /// Samples it looks at together (32 ms).
        const LOOK: usize = 512;
        /// It begins above ON and ends below OFF: a voice does not end at every soft letter.
        const ON: f32 = 0.5;
        const OFF: f32 = 0.35;
        /// A shorter silence is part of the speech, a shorter sound is none.
        const SILENCE: f32 = 0.1;
        const SOUND: f32 = 0.06;
        let mut x = clean(pcm);
        x.resize(x.len().next_multiple_of(LOOK), 0.0);
        let p: Vec<f32> = safely(|| {
            let mut s = VadState::new();
            x.as_chunks::<LOOK>()
                .0
                .iter()
                .map(|c| self.0.chunk(&mut s, c))
                .collect()
        })?;
        let at = |i: usize| (i * LOOK).min(pcm.len()) as f32 / RATE as f32;
        let (mut out, mut from): (Vec<(f32, f32)>, Option<usize>) = (vec![], None);
        for i in 0..=p.len() {
            let v = p.get(i).copied().unwrap_or(0.0);
            match from {
                None if v >= ON => from = Some(i),
                Some(a) if v < OFF => {
                    from = None;
                    match out.last_mut() {
                        Some(l) if at(a) - l.1 < SILENCE => l.1 = at(i),
                        _ => out.push((at(a), at(i))),
                    }
                }
                _ => {}
            }
        }
        out.retain(|s| s.1 - s.0 >= SOUND);
        Ok(out)
    }
}

/// A WAV file (PCM 8/16/32-bit or float32, any rate, any channels) as 16 kHz mono samples.
pub fn wav_to_pcm(bytes: &[u8]) -> Result<Vec<f32>, SttError> {
    let bad = |m: &str| SttError::Audio(m.to_string());
    if bytes.len() < 12 || &bytes[0..4] != b"RIFF" || &bytes[8..12] != b"WAVE" {
        return Err(bad("not a WAV file"));
    }
    let (mut fmt, mut data) = (None, None);
    let mut i = 12;
    while i + 8 <= bytes.len() {
        let id = &bytes[i..i + 4];
        let len = u32::from_le_bytes(bytes[i + 4..i + 8].try_into().unwrap()) as usize;
        let body = &bytes[i + 8..(i + 8 + len).min(bytes.len())];
        match id {
            b"fmt " => fmt = Some(body),
            b"data" => data = Some(body),
            _ => {}
        }
        i += 8 + len + (len & 1);
    }
    let fmt = fmt
        .filter(|f| f.len() >= 16)
        .ok_or_else(|| bad("no format chunk"))?;
    let data = data.ok_or_else(|| bad("no audio data"))?;
    let tag = u16::from_le_bytes([fmt[0], fmt[1]]);
    let ch = u16::from_le_bytes([fmt[2], fmt[3]]).max(1) as usize;
    let rate = u32::from_le_bytes(fmt[4..8].try_into().unwrap());
    let bits = u16::from_le_bytes([fmt[14], fmt[15]]);
    if !(4000..=192_000).contains(&rate) {
        return Err(bad("unusual sample rate"));
    }
    let bps = (bits as usize).div_ceil(8);
    let frame = bps * ch;
    if frame == 0 {
        return Err(bad("no sample size"));
    }
    let sample = |b: &[u8]| -> f32 {
        match (tag, bits) {
            (3, 32) => f32::from_le_bytes(b.try_into().unwrap()),
            (_, 8) => (b[0] as f32 - 128.0) / 128.0,
            (_, 16) => i16::from_le_bytes([b[0], b[1]]) as f32 / 32768.0,
            (_, 24) => (i32::from_le_bytes([0, b[0], b[1], b[2]]) >> 8) as f32 / 8_388_608.0,
            (_, 32) => i32::from_le_bytes(b.try_into().unwrap()) as f32 / 2_147_483_648.0,
            _ => 0.0,
        }
    };
    let mono: Vec<f32> = data
        .chunks_exact(frame)
        .map(|f| f.chunks_exact(bps).map(sample).sum::<f32>() / ch as f32)
        .collect();
    Ok(resample(&mono, rate, RATE))
}

/// Linear resampling - enough for speech going into a 16 kHz model.
pub fn resample(x: &[f32], from: u32, to: u32) -> Vec<f32> {
    if from == to || x.is_empty() {
        return x.to_vec();
    }
    let n = (x.len() as u64 * to as u64 / from as u64) as usize;
    (0..n)
        .map(|i| {
            let p = i as f64 * from as f64 / to as f64;
            let a = p.floor() as usize;
            let f = (p - a as f64) as f32;
            let s0 = x[a.min(x.len() - 1)];
            let s1 = x[(a + 1).min(x.len() - 1)];
            s0 + (s1 - s0) * f
        })
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    fn wav(rate: u32, ch: u16, samples: &[i16]) -> Vec<u8> {
        let data: Vec<u8> = samples.iter().flat_map(|s| s.to_le_bytes()).collect();
        let mut v = b"RIFF".to_vec();
        v.extend((36 + data.len() as u32).to_le_bytes());
        v.extend(b"WAVEfmt ");
        v.extend(16u32.to_le_bytes());
        v.extend(1u16.to_le_bytes());
        v.extend(ch.to_le_bytes());
        v.extend(rate.to_le_bytes());
        v.extend((rate * ch as u32 * 2).to_le_bytes());
        v.extend((ch * 2).to_le_bytes());
        v.extend(16u16.to_le_bytes());
        v.extend(b"data");
        v.extend((data.len() as u32).to_le_bytes());
        v.extend(data);
        v
    }

    #[test]
    fn a_phone_recording_becomes_16_khz_mono() {
        // 48 kHz stereo, one second: a phone's usual format
        let s: Vec<i16> = (0..48_000 * 2)
            .map(|i| if i % 2 == 0 { 16384 } else { -16384 })
            .collect();
        let pcm = wav_to_pcm(&wav(48_000, 2, &s)).unwrap();
        assert_eq!(pcm.len(), 16_000);
        assert!(
            pcm.iter().all(|x| x.abs() < 1e-6),
            "left and right averaged"
        );
        let m = wav_to_pcm(&wav(16_000, 1, &[16384; 16_000])).unwrap();
        assert_eq!(m.len(), 16_000);
        assert!((m[0] - 0.5).abs() < 1e-6);
    }

    #[test]
    fn not_a_wav_is_said_so() {
        assert!(matches!(wav_to_pcm(b"hello"), Err(SttError::Audio(_))));
        assert!(matches!(wav_to_pcm(&[0u8; 64]), Err(SttError::Audio(_))));
    }

    #[test]
    fn a_sound_of_thinking_is_no_request() {
        let words = |t: &str| {
            let w = t.split(' ').map(|t| Word {
                text: t.into(),
                from: 0.0,
                to: 0.0,
            });
            let l: Vec<String> = said(w.collect()).into_iter().map(|w| w.text).collect();
            l.join(" ")
        };
        for t in ["", " ", "...", "Uh...", "um", "Hmm.", "?", "Um, uh."] {
            assert_eq!(words(t), "", "{t}");
        }
        for (t, w) in [
            ("Show me my IP address.", "Show me my IP address."),
            ("Open Safari...", "Open Safari"),
            ("Um, open it ...", "Um, open it"),
            ("Space on my disc?", "Space on my disk?"),
            ("Discs", "Disks"),
            ("Discover my discount.", "Discover my discount."),
            ("Thank you.", "Thank you."),
            ("Set it to 50%.", "Set it to 50%."),
        ] {
            assert_eq!(words(t), w);
        }
    }

    /// One engine for all of these: loading it in a debug build takes a moment.
    #[test]
    fn it_answers_to_every_kind_of_sound_and_never_falls() {
        let s = Stt::load().expect("the model in this program loads");
        let f = Finder::new().unwrap();
        let n = RATE as usize;
        let mut r = 1u32;
        let mut noise = |loud: f32| {
            r ^= r << 13;
            r ^= r >> 17;
            r ^= r << 5;
            (r as f32 / u32::MAX as f32 * 2.0 - 1.0) * loud
        };
        let none: Vec<(&str, Vec<f32>)> = vec![
            ("nothing", vec![]),
            ("a tap", vec![0.5; 900]),
            ("silence", vec![0.0; n * 3]),
            ("numbers that are none", vec![f32::NAN; n]),
            ("without end", vec![f32::INFINITY; n]),
            ("a microphone that is stuck", vec![1.0; n * 2]),
            ("a soft hiss", (0..n * 3).map(|_| noise(0.01)).collect()),
            ("a loud hiss", (0..n * 3).map(|_| noise(0.6)).collect()),
            (
                "the hum of the mains",
                (0..n * 3)
                    .map(|i| (i as f32 * 0.0196).sin() * 0.3)
                    .collect(),
            ),
        ];
        for (what, x) in none {
            assert_eq!(s.transcribe(&x).unwrap(), "", "{what}");
            let names = ["Hi ESP".to_string(), "kitchen light".into()];
            assert_eq!(s.hear(&x, &names).unwrap(), vec![], "{what}, with names");
            assert_eq!(f.spoken(&x).unwrap(), vec![], "{what}");
        }
    }

    /// Names come from people: every letter there is, far too many, far too long.
    #[test]
    fn no_name_brings_it_down() {
        let s = Stt::load().unwrap();
        let x = vec![0.0; RATE as usize];
        let long = "a very long name ".repeat(400);
        let odd = [
            "",
            " ",
            "\0",
            "😀🏠",
            "சமையலறை விளக்கு",
            "İstanbul",
            "a",
            "50%",
            "---",
            &long,
        ];
        let many: Vec<String> = odd
            .iter()
            .map(|s| s.to_string())
            .chain((0..3000).map(|i| format!("lamp number {i}")))
            .collect();
        assert_eq!(s.hear(&x, &many).unwrap(), vec![]);
    }
}

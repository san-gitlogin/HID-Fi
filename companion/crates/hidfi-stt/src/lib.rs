//! Speech to text on this computer, for voice on the dashboard (D-36).
//!
//! The owner: "a home grown app that has that feature work fast ... no depending on anything else to
//! transcribe". whisper.cpp (MIT) through whisper-rs, built into the Companion; the model file lives
//! on this computer. Nothing leaves it. On a Mac it runs on the GPU (Metal).
//!
//! Whisper makes up words on silence ("thank you", "you") - the owner measured it (2026-10): drop
//! text that is only filler, and segments the model itself thinks are not speech.

use std::path::Path;
use whisper_rs::{
    FullParams, SamplingStrategy, WhisperContext, WhisperContextParameters, WhisperVadContext,
    WhisperVadContextParams, WhisperVadParams,
};

/// Whisper listens at 16 kHz, mono.
pub const RATE: u32 = 16_000;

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

/// The words of computer tasks, given to the model as context (never shown, never returned).
pub const VOCABULARY: &str = "Commands for my computer: open Safari, open Terminal, Wi-Fi, IP address, disk space, \
DNS servers, port 8080, lock the computer, put the computer to sleep, empty the trash, take a screenshot, \
check for updates, battery, volume, mute.";

/// ggml's Metal device is taken down by a C++ destructor at exit, and that aborts the whole program while a model is still
/// loaded (`GGML_ASSERT([rsets->data count] == 0)`): "HID-Fi Companion quit unexpectedly" at every quit after voice was used
/// (found 2026-12-23 in v4.9). The model lives as long as the app, in threads nobody joins, so it cannot be freed first.
/// What is registered last runs first: this, right after a load, ends the program before ggml's turn. The exit code is 0.
#[cfg(target_os = "macos")]
fn end_before_ggml_does() {
    extern "C" {
        fn atexit(f: extern "C" fn()) -> i32;
        fn _exit(code: i32) -> !;
    }
    extern "C" fn end() {
        use std::io::Write;
        let _ = std::io::stdout().flush();
        // SAFETY: ends the process at once; nothing of ours is owed after this point.
        unsafe { _exit(0) }
    }
    static ONCE: std::sync::Once = std::sync::Once::new();
    ONCE.call_once(|| {
        // SAFETY: a plain function that lives as long as the program.
        unsafe { atexit(end) };
    });
}

#[cfg(not(target_os = "macos"))]
fn end_before_ggml_does() {}

/// The engine prints what it does, and a debug build of it prints every word that it hears (found by bench/s3/app.py of the Mini
/// project, 2026-12-29). What a person said is in no log and on no screen: nothing it prints goes anywhere.
fn silent() {
    static ONCE: std::sync::Once = std::sync::Once::new();
    ONCE.call_once(whisper_rs::install_logging_hooks);
}

pub struct Stt {
    ctx: WhisperContext,
}

impl Stt {
    /// Loads a ggml model file (ggml-base.en.bin ...). Seconds, once; then every recognition is quick.
    pub fn load(model: &Path) -> Result<Stt, SttError> {
        silent();
        let p = model
            .to_str()
            .ok_or_else(|| SttError::Model("path is not text".into()))?;
        let ctx = WhisperContext::new_with_params(p, WhisperContextParameters::default())
            .map_err(|e| SttError::Model(format!("{e:?}")))?;
        end_before_ggml_does();
        Ok(Stt { ctx })
    }

    /// 16 kHz mono samples (-1..1) to text. Empty when nothing was said.
    pub fn transcribe(&self, pcm: &[f32]) -> Result<String, SttError> {
        // What people ask a computer for, as a hint to the model (whisper's initial prompt): measured on 80 commands
        // in four accents (docs/TEST_PLAN_VOICE.md, U9) - "Wi-Fi" stopped being "wife", "open" stopped being "hope".
        self.run(pcm, VOCABULARY, SamplingStrategy::Greedy { best_of: 1 })
    }

    /// The same with a hint of the caller's (empty: none), looking harder: for a Mini, where "Hi ESP" has to be told from
    /// what only sounds like it (the Mini project's E14).
    pub fn hear(&self, pcm: &[f32], hint: &str) -> Result<String, SttError> {
        self.run(
            pcm,
            hint,
            SamplingStrategy::BeamSearch {
                beam_size: 5,
                patience: -1.0,
            },
        )
    }

    fn run(&self, pcm: &[f32], hint: &str, how: SamplingStrategy) -> Result<String, SttError> {
        if pcm.len() < (RATE as usize) / 4 {
            return Ok(String::new()); // under 0.25 s: a tap, not words
        }
        let mut st = self
            .ctx
            .create_state()
            .map_err(|e| SttError::Run(format!("{e:?}")))?;
        let mut p = FullParams::new(how);
        p.set_language(Some("en"));
        p.set_no_context(true); // condition_on_previous_text=False: no carried-over hallucination
        p.set_single_segment(false);
        p.set_print_progress(false);
        p.set_print_realtime(false);
        p.set_print_timestamps(false);
        p.set_print_special(false);
        p.set_suppress_blank(true);
        p.set_no_speech_thold(0.6);
        if !hint.is_empty() {
            p.set_initial_prompt(hint);
        }
        // Half the cores, at most 4: the screen stream and the computer's own work keep the rest (the voice
        // flow map, U6). Measured on the M3 Pro: base.en stays ~130 ms per command.
        p.set_n_threads(
            std::thread::available_parallelism().map_or(2, |n| (n.get() / 2).clamp(1, 4)) as i32,
        );
        st.full(p, pcm)
            .map_err(|e| SttError::Run(format!("{e:?}")))?;
        let mut words = Vec::new();
        for seg in st.as_iter() {
            let t = seg
                .to_str_lossy()
                .map_err(|e| SttError::Run(format!("{e:?}")))?;
            let t = t.trim();
            if !t.is_empty() && !is_filler(t) {
                words.push(t.to_string());
            }
        }
        Ok(words
            .join(" ")
            .split_whitespace()
            .collect::<Vec<_>>()
            .join(" "))
    }
}

/// Where somebody speaks (Silero VAD): by loudness alone a sentence in a real room never ends, a soft voice is only 5 to 12 dB
/// above it (the Mini project's E20). Small and quick: its model is part of the program.
pub struct Vad(WhisperVadContext);
const VAD_MODEL: &[u8] = include_bytes!("../models/ggml-silero-v5.1.2.bin");

impl Vad {
    /// `dir`: where the model is put for the engine, which only reads files.
    pub fn new(dir: &Path) -> Result<Vad, SttError> {
        silent();
        let p = dir.join("speech-finder-5.1.2.bin");
        let bad = |e: &dyn std::fmt::Display| SttError::Model(e.to_string());
        if std::fs::read(&p).ok().as_deref() != Some(VAD_MODEL) {
            let tmp = p.with_extension("tmp");
            std::fs::write(&tmp, VAD_MODEL).map_err(|e| bad(&e))?;
            std::fs::rename(&tmp, &p).map_err(|e| bad(&e))?;
        }
        let path = p
            .to_str()
            .ok_or_else(|| SttError::Model("path is not text".into()))?;
        let mut c = WhisperVadContextParams::new();
        c.set_n_threads(1);
        c.set_use_gpu(false);
        WhisperVadContext::new(path, c)
            .map(Vad)
            .map_err(|e| SttError::Model(format!("{e:?}")))
    }
    /// From and to, in seconds.
    pub fn spoken(&mut self, pcm: &[f32]) -> Result<Vec<(f32, f32)>, SttError> {
        if pcm.len() < RATE as usize / 10 {
            return Ok(Vec::new());
        }
        let mut p = WhisperVadParams::new();
        p.set_min_silence_duration(100);
        p.set_speech_pad(0);
        p.set_min_speech_duration(60);
        let s = self
            .0
            .segments_from_samples(p, pcm)
            .map_err(|e| SttError::Run(format!("{e:?}")))?;
        Ok((0..s.num_segments())
            .filter_map(|i| {
                Some((
                    s.get_segment_start_timestamp(i)? / 100.0,
                    s.get_segment_end_timestamp(i)? / 100.0,
                ))
            })
            .collect())
    }
}

/// What Whisper says on silence or noise - never what a person asked for.
pub fn is_filler(t: &str) -> bool {
    let k: String = t
        .chars()
        .filter(|c| c.is_alphanumeric() || c.is_whitespace())
        .collect::<String>()
        .to_lowercase();
    let k = k.trim();
    k.is_empty()
        || t.starts_with('[') && t.ends_with(']')
        || t.starts_with('(') && t.ends_with(')')
        || matches!(
            k,
            "you"
                | "thank you"
                | "thanks"
                | "thank you so much"
                | "thanks for watching"
                | "thank you for watching"
                | "bye"
                | "okay"
                | "uh"
                | "um"
                | "hmm"
        )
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
    fn whispers_silence_words_are_dropped() {
        for t in [
            "Thank you.",
            "you",
            "[BLANK_AUDIO]",
            "(silence)",
            " Thanks for watching! ",
        ] {
            assert!(is_filler(t), "{t}");
        }
        for t in [
            "show me my IP address",
            "lock the screen",
            "thank you for the tea, open notes",
        ] {
            assert!(!is_filler(t), "{t}");
        }
    }
}

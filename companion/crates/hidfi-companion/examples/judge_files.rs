//! The Judge with the real engine, on sound from files as a Mini would send it (bench only). `judge_files <file.wav>...`: 16 kHz, the
//! word noticed at the second given in the name: "x@1.25.wav". NAMES: what this home and computer have, a line each. Prints JSON.
use hidfi_mini::judge::*;
use hidfi_stt::{wav_to_pcm, Finder, Stt};
use std::time::Instant;

struct Real(Stt, Finder, f32, f32);
impl Engine for Real {
    fn spoken(&mut self, x: &[f32]) -> Vec<(f32, f32)> {
        let t = Instant::now();
        let r = self.1.spoken(x).unwrap_or_default();
        self.3 = self.3.max(t.elapsed().as_secs_f32());
        r
    }
    fn write(&mut self, x: &[f32], names: &[String]) -> Vec<Word> {
        let t = Instant::now();
        let r = self.0.hear(x, names).unwrap_or_default();
        self.2 = self.2.max(t.elapsed().as_secs_f32());
        if std::env::var_os("SAY_ALL").is_some() {
            let t: Vec<&str> = r.iter().map(|w| w.text.as_str()).collect();
            let (s, t) = (x.len() as f32 / 16e3, t.join(" "));
            eprintln!("   {s:.1} s, {} names: {t}", names.len());
        }
        let word = |w: hidfi_stt::Word| Word {
            text: w.text,
            from: w.from,
            to: w.to,
        };
        r.into_iter().map(word).collect()
    }
}
struct Home;
impl Sense for Home {
    fn names(&mut self) -> Vec<String> {
        let n = std::env::var("NAMES").unwrap_or_default();
        n.lines().map(str::to_string).collect()
    }
    fn ready(&mut self, t: &str) -> f32 {
        over(t, true)
    }
    fn asks(&mut self, _: &str) -> Option<String> {
        None
    }
}
fn main() {
    let a: Vec<String> = std::env::args().skip(1).collect();
    let mut e = Real(
        Stt::load().expect("the model"),
        Finder::new().expect("the finder"),
        0.0,
        0.0,
    );
    for f in &a {
        let mut x = wav_to_pcm(&std::fs::read(f).expect("the file")).expect("sound");
        let at: f32 = f
            .rsplit_once('@')
            .and_then(|p| p.1.trim_end_matches(".wav").parse().ok())
            .expect("@seconds.wav");
        x.resize(x.len() + 16_000 * 8, 0.0);
        let mut j = Judge::new((at / 0.02) as u16);
        for (i, c) in x.chunks(320).filter(|c| c.len() == 320).enumerate() {
            let pcm: Vec<i16> = c.iter().map(|v| (v * 32767.0) as i16).collect();
            j.sound(i as u16, Some(&pcm));
            let t = i as f32 * 0.02 - at;
            if t < 0.0 {
                continue;
            }
            if let Some(o) = j.step(t, false, 0, &mut e, &mut Home) {
                let (ok, text) = match o {
                    Out::Done { text, .. } => (true, text),
                    _ => (false, String::new()),
                };
                println!(
                    "{}",
                    serde_json::json!({"file": f, "call": ok, "text": text, "at": t + at})
                );
                break;
            }
        }
    }
    println!(
        "{}",
        serde_json::json!({"write_most_s": e.2, "find_most_s": e.3})
    );
}

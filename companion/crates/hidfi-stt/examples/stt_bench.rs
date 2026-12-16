//! cargo run --release -p hidfi-stt --example stt_bench -- <model.bin> <a.wav> [b.wav ...]
//! Loads a model once, then transcribes each file: the text and how long it took.
use std::time::Instant;

fn main() {
    let a: Vec<String> = std::env::args().skip(1).collect();
    let t = Instant::now();
    let s = hidfi_stt::Stt::load(std::path::Path::new(&a[0])).expect("model");
    println!("load {:.2}s", t.elapsed().as_secs_f32());
    for f in &a[1..] {
        let pcm = hidfi_stt::wav_to_pcm(&std::fs::read(f).expect("read")).expect("wav");
        let t = Instant::now();
        let text = s.transcribe(&pcm).expect("run");
        println!(
            "{:.0} ms  {:.1}s audio  {f}: {text:?}",
            t.elapsed().as_secs_f32() * 1000.0,
            pcm.len() as f32 / 16000.0
        );
    }
}

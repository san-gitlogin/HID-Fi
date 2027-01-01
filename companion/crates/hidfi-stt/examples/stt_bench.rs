//! cargo run --release -p hidfi-stt --example stt_bench -- [--names <file with a name on each line>] <a.wav> [b.wav ...]
//! The text of every file and how long it took.
use std::time::Instant;

fn main() {
    let mut a: Vec<String> = std::env::args().skip(1).collect();
    let mut names = vec![];
    if a.first().is_some_and(|x| x == "--names") {
        let t = std::fs::read_to_string(&a[1]).expect("the names");
        names = t.lines().map(str::to_string).collect();
        a.drain(..2);
    }
    let t = Instant::now();
    let s = hidfi_stt::Stt::load().expect("model");
    println!("load {:.2}s", t.elapsed().as_secs_f32());
    for f in &a {
        let pcm = hidfi_stt::wav_to_pcm(&std::fs::read(f).expect("read")).expect("wav");
        let t = Instant::now();
        let all = s.hear(&pcm, &names).expect("run");
        let text = all
            .iter()
            .map(|w| w.text.as_str())
            .collect::<Vec<_>>()
            .join(" ");
        println!(
            "{:.0} ms  {:.1}s audio  {f}: {text:?}",
            t.elapsed().as_secs_f32() * 1000.0,
            pcm.len() as f32 / 16000.0
        );
    }
}

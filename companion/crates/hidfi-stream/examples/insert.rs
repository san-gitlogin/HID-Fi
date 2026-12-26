//! `insert <pid> < text`: puts it into the window in front, as the Companion does for a phone (D-57) - only when that window
//! belongs to process <pid>, so a test can never type into somebody's own window. For companion/tests/insert_real.py.
//! Prints: typed, of, why not all ("" when all went out). `insert` alone: the pid in front.
//! `insert <pid> lines`: each line of stdin is a JSON string, put in the same way; one line of JSON back with the time it took.
use std::io::{BufRead, Read, Write};
use std::time::Instant;

fn main() {
    let pid_in_front = || hidfi_stream::front::front().map_or(0, |f| f.pid);
    let a: Vec<String> = std::env::args().collect();
    let Some(only) = a.get(1).and_then(|a| a.parse::<u32>().ok()) else {
        println!("{}", pid_in_front());
        return;
    };
    let put = |t: &str| {
        let front = pid_in_front();
        if only == 0 || front != only {
            return (0, 0, format!("not_ours:{front}"));
        }
        let d = hidfi_stream::insert::insert(t, &Default::default(), |_| {});
        (d.typed, d.of, d.why.map_or("", |w| w.word()).to_string())
    };
    if a.get(2).is_some_and(|x| x == "lines") {
        for line in std::io::stdin().lock().lines() {
            let t: String = serde_json::from_str(&line.expect("a line")).expect("a JSON string");
            let at = Instant::now();
            let (typed, of, why) = put(&t);
            let ms = at.elapsed().as_secs_f64() * 1000.0;
            println!(
                "{}",
                serde_json::json!({"typed": typed, "of": of, "why": why, "ms": ms})
            );
            let _ = std::io::stdout().flush();
        }
        return;
    }
    let mut t = String::new();
    std::io::stdin().read_to_string(&mut t).expect("UTF-8");
    let (typed, of, why) = put(&t);
    println!("{typed} {of} {why}");
}

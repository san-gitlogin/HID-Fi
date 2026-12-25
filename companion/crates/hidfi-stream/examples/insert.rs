//! `insert <pid> < text`: puts it into the window in front, as the Companion does for a phone (D-57) - only when that window
//! belongs to process <pid>, so a test can never type into somebody's own window. For companion/tests/insert_real.py.
//! Prints: typed, of, why not all ("" when all went out). `insert` alone: the pid in front.
use std::io::Read;

fn main() {
    let front = hidfi_stream::front::front().map_or(0, |f| f.pid);
    let Some(only) = std::env::args().nth(1).and_then(|a| a.parse::<u32>().ok()) else {
        println!("{front}");
        return;
    };
    let mut t = String::new();
    std::io::stdin().read_to_string(&mut t).expect("UTF-8");
    if only == 0 || front != only {
        println!("0 0 not_ours:{front}");
        return;
    }
    let d = hidfi_stream::insert::insert(&t, &Default::default(), |_| {});
    println!("{} {} {}", d.typed, d.of, d.why.map_or("", |w| w.word()));
}

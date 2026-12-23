//! For companion/tests/shell_reader.py: reads a JSON list of shell texts on stdin, prints for each its kind and the names of
//! the commands the policy saw in it (null: not read, so the person is asked).
use hidfi_core::policy::{commands_in, shell};
use std::io::Read;

fn main() {
    let mut s = String::new();
    std::io::stdin().read_to_string(&mut s).expect("stdin");
    let all: Vec<String> = serde_json::from_str(&s).expect("a JSON list of texts");
    let out: Vec<_> = all
        .iter()
        .map(|t| serde_json::json!({"t": t, "kind": shell(t).kind, "names": commands_in(t)}))
        .collect();
    println!("{}", serde_json::to_string(&out).expect("json"));
}

//! For companion/tests/windows/policy_parser.ps1: reads a JSON list of PowerShell texts on stdin, prints for each what the
//! policy made of it - {"t": text, "kind": .., "seen": what it saw, or null when it could not be read}.
use hidfi_core::policy::powershell::{judge, seen};
use std::io::Read;

fn main() {
    let mut s = String::new();
    std::io::stdin().read_to_string(&mut s).expect("stdin");
    let all: Vec<String> = serde_json::from_str(&s).expect("a JSON list of texts");
    let out: Vec<_> = all
        .iter()
        .map(|t| serde_json::json!({"t": t, "kind": judge(t).kind, "seen": seen(t)}))
        .collect();
    println!("{}", serde_json::to_string(&out).expect("json"));
}

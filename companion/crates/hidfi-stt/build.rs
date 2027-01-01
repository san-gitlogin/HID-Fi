//! The speech model goes into the program. It is not in git (38 MB for every new one): `tools/speech.py fetch` brings it, and here
//! it is checked that it is exactly the one `companion/speech.json` names.
use sha2::{Digest, Sha256};
use std::path::Path;

fn main() {
    let here = Path::new(env!("CARGO_MANIFEST_DIR"));
    let pin = here.join("../../speech.json");
    println!("cargo:rerun-if-changed={}", pin.display());
    let p: serde_json::Value =
        serde_json::from_slice(&std::fs::read(&pin).expect("companion/speech.json")).expect("JSON");
    for (name, m) in p["models"].as_object().expect("models") {
        let f = here.join("models").join(name);
        println!("cargo:rerun-if-changed={}", f.display());
        let b = std::fs::read(&f).unwrap_or_default();
        let sha: String = Sha256::digest(&b)
            .iter()
            .map(|b| format!("{b:02x}"))
            .collect();
        if m["sha256"] != sha.as_str() {
            let what = if b.is_empty() {
                "is missing"
            } else {
                "is not the one companion/speech.json names"
            };
            panic!("\n\n  The speech model {name} {what}. Bring it, once:\n\n      python3 tools/speech.py fetch\n");
        }
    }
}

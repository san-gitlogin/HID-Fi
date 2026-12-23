//! Ends in the way named while the speech model is still loaded, as the app does when it is quit: must be exit code 0, never
//! a crash. args: MODEL return|exit|both-threads. Run by tests/quit.rs.
fn main() {
    let a: Vec<String> = std::env::args().collect();
    let m = hidfi_stt::Stt::load(std::path::Path::new(&a[1])).expect("the model loads");
    let m = std::sync::Arc::new(m);
    match a[2].as_str() {
        // The app's service holds it in a thread that is never joined.
        "return" => {
            std::mem::forget(m);
        }
        "exit" => {
            std::mem::forget(m);
            std::process::exit(0);
        }
        _ => {
            let n = m.clone();
            std::thread::spawn(move || loop {
                let _ = n.transcribe(&vec![0.0f32; 16_000 * 3]);
            });
            std::thread::sleep(std::time::Duration::from_millis(300));
            std::process::exit(0);
        }
    }
}

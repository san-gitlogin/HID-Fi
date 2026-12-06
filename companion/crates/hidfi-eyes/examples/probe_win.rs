//! Metrics only: what the Windows eyes read from the front window (compare with R1's PowerShell
//! survey). Built on a Mac with companion/tests/windows/build.sh's toolchain; run in the VM's
//! desktop session.
fn main() {
    #[cfg(windows)]
    {
        use hidfi_eyes::win;
        let t = std::time::Instant::now();
        let f = win::front();
        println!(
            "front: pid {:?}, title {} chars ({:.1} ms)",
            f.as_ref().map(|x| x.1),
            f.as_ref().map(|x| x.2.chars().count()).unwrap_or(0),
            t.elapsed().as_secs_f64() * 1000.0
        );
        println!("cursor: {:?}", win::cursor());
        let u = win::Uia::new().expect("UI Automation");
        if let Some((h, _, _)) = f {
            let t = std::time::Instant::now();
            match u.controls(h, 400) {
                Ok(c) => {
                    let labelled = c.iter().filter(|x| !x.name.is_empty()).count();
                    println!(
                        "controls: {} ({} labelled) in {:.1} ms",
                        c.len(),
                        labelled,
                        t.elapsed().as_secs_f64() * 1000.0
                    );
                }
                Err(e) => println!("controls: error {e}"),
            }
            let t = std::time::Instant::now();
            match u.text(h) {
                Ok(s) => println!(
                    "text pattern: {} chars in {:.1} ms",
                    s.chars().count(),
                    t.elapsed().as_secs_f64() * 1000.0
                ),
                Err(_) => println!("text pattern: none in this window"),
            }
        }
    }
}

//! Metrics only, never screen text: what the Rust eyes read from the front app, to compare with
//! the Python prototype (tools/agent). `cargo run -p hidfi-eyes --example probe`.
fn main() {
    #[cfg(target_os = "macos")]
    {
        use hidfi_eyes::mac;
        let t0 = std::time::Instant::now();
        let pid = mac::front_pid();
        let front_ms = t0.elapsed().as_secs_f64() * 1000.0;
        println!(
            "trusted: {}  front pid: {:?} ({front_ms:.1} ms)",
            mac::trusted(),
            pid
        );
        for w in mac::windows_on_screen()
            .iter()
            .filter(|w| w.layer == 0)
            .take(6)
        {
            println!("  window of {} (pid {})", w.owner, w.pid);
        }
        let t3 = std::time::Instant::now();
        let ocr = hidfi_eyes::ocr::lines(0.4);
        let chars: usize = ocr.iter().map(|l| l.text.chars().count()).sum();
        println!(
            "text lines (Vision): {} ({chars} chars) in {:.0} ms",
            ocr.len(),
            t3.elapsed().as_secs_f64() * 1000.0
        );
        if let Some(pid) = pid {
            let app = mac::Element::app(pid);
            if let Some(win) = app.focused_window() {
                let t1 = std::time::Instant::now();
                let ctl = mac::controls(&win, 400);
                let labelled = ctl.iter().filter(|(_, l)| !l.is_empty()).count();
                println!(
                    "controls: {} ({labelled} labelled) in {:.1} ms",
                    ctl.len(),
                    t1.elapsed().as_secs_f64() * 1000.0
                );
                for a in win.find_all("AXTextArea", 12).iter().take(2) {
                    let t2 = std::time::Instant::now();
                    let n = a.text().chars().count();
                    println!(
                        "text area: {n} chars in {:.1} ms",
                        t2.elapsed().as_secs_f64() * 1000.0
                    );
                }
            }
        }
    }
}

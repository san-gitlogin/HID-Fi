//! `watch <seconds>`: prints each layout as the Companion hears of it, on a real main-thread event loop.
fn main() {
    hidfi_keys::watch(|l| println!("{}\t{}", l.name, &l.table[..24]));
    let s: f64 = std::env::args()
        .nth(1)
        .and_then(|a| a.parse().ok())
        .unwrap_or(5.0);
    #[cfg(target_os = "macos")]
    core_foundation::runloop::CFRunLoop::run_in_mode(
        unsafe { core_foundation::runloop::kCFRunLoopDefaultMode },
        std::time::Duration::from_secs_f64(s),
        false,
    );
    #[cfg(not(target_os = "macos"))]
    std::thread::sleep(std::time::Duration::from_secs_f64(s));
}

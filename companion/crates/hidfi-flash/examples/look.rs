//! Opens a serial port as the Companion does, says how many bytes came in a second, and lets it go: does the chip restart?
//! look <port>. A chip that restarts says "ESP-ROM" first.
use hidfi_flash::port::Port;
fn main() {
    let path = std::env::args().nth(1).expect("a port");
    let mut p = hidfi_flash::serial::Serial::open(&path, 115_200).expect("open");
    let (mut all, mut b) = (Vec::new(), [0u8; 512]);
    let t = std::time::Instant::now();
    while t.elapsed().as_millis() < 1500 {
        let n = p.read(&mut b, 50).unwrap_or(0);
        all.extend(&b[..n]);
    }
    let text = String::from_utf8_lossy(&all);
    println!(
        "{} bytes, restarted: {}",
        all.len(),
        text.contains("ESP-ROM") || text.contains("rst:0x")
    );
}

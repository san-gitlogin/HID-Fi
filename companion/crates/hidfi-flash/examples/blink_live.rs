//! `blink_live PORT MAC`: the light of a real ESP32-C3 (mini.rs `blink`), and what its pin really does meanwhile.
use hidfi_flash::{flasher::Flasher, mini, proto::SafeWrite, serial::Serial};

fn main() {
    let a: Vec<String> = std::env::args().skip(1).collect();
    let mac: Vec<u8> = a[1]
        .split(':')
        .map(|x| u8::from_str_radix(x, 16).unwrap())
        .collect();
    let mac: [u8; 6] = mac.try_into().unwrap();
    let mut f = Flasher::new(Serial::open(&a[0], 115_200).unwrap());
    f.enter_bootloader_usb().unwrap();
    f.sync().unwrap();
    println!("chip {} (5 is an ESP32-C3)", f.chip_id().unwrap());
    assert_eq!(f.mac_c3().unwrap(), mac);
    // GPIO_IN: the level that is really there
    let level = |f: &mut Flasher<Serial>| f.read_reg(0x6000_403C).unwrap() >> 8 & 1;
    for (what, w) in [
        ("off", SafeWrite::C3LightOff),
        ("output", SafeWrite::C3LightIs),
        ("on", SafeWrite::C3LightOn),
        ("off", SafeWrite::C3LightOff),
    ] {
        f.safe_write(w).unwrap();
        println!("{what}: pin 8 is {}", level(&mut f));
    }
    f.hard_reset().unwrap();
    std::thread::sleep(std::time::Duration::from_secs(2));
    drop(f);
    let t = std::time::Instant::now();
    let mut f = Flasher::new(Serial::open(&a[0], 115_200).unwrap());
    println!(
        "blink: {:?} after {} ms",
        mini::blink(&mut f, mac, &mut || true),
        t.elapsed().as_millis()
    );
}

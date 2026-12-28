//! What this computer's USB holds and what the Companion makes of it. No board is opened or asked.
use hidfi_agent::env::UsbList;

fn main() {
    let usb = hidfi_agent::real::NusbList;
    let all = usb.list();
    for d in all.iter().filter(|d| d.vid == 0x303a) {
        let what = if d.bare { "only a chip" } else { "a HID-Fi" };
        println!("{} {what}", d.serial.as_deref().unwrap_or("-"));
    }
    let hex = |v: Vec<hidfi_core::discovery::Mac>| v.iter().map(|m| m.hex()).collect::<Vec<_>>();
    println!("boards: {:?}", hex(hidfi_core::discovery::usb_macs(&all)));
    println!("asked as recovery links: {:?}", hex(usb.recovery_macs()));
}

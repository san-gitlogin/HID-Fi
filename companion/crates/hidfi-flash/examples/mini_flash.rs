//! Makes the C3 at a port a Mini (bench and tools/mini_flash.sh): `mini_flash <port> <folder of mini/build.sh> <models.bin> [keep]`.
use hidfi_flash::flasher::Flasher;
use hidfi_flash::{mini, serial::Serial};
fn main() -> Result<(), Box<dyn std::error::Error>> {
    let a: Vec<String> = std::env::args().skip(1).collect();
    let info = serialport::available_ports()?
        .into_iter()
        .find(|p| p.port_name == a[0])
        .ok_or("no such port")?;
    let serialport::SerialPortType::UsbPort(u) = info.port_type else {
        return Err("not a USB port".into());
    };
    let hex = u.serial_number.unwrap_or_default().replace(':', "");
    let mut mac = [0u8; 6];
    for (i, m) in mac.iter_mut().enumerate() {
        *m = u8::from_str_radix(
            hex.get(2 * i..2 * i + 2)
                .ok_or("this port does not say which chip it is")?,
            16,
        )?;
    }
    let f = |n: &str| std::fs::read(format!("{}/{n}", a[1]));
    let (boot, table, choice, app, ear) = (
        f("mini.ino.bootloader.bin")?,
        f("mini.ino.partitions.bin")?,
        f("boot_app0.bin")?,
        f("mini.ino.bin")?,
        std::fs::read(&a[2])?,
    );
    let p = mini::Parts {
        boot: &boot,
        table: &table,
        choice: &choice,
        app: &app,
        ear: &ear,
    };
    let (t, mut last) = (std::time::Instant::now(), 0);
    let r = mini::write(
        &mut Flasher::new(Serial::open(&a[0], 115_200)?),
        mac,
        p,
        a.get(3).is_some(),
        &mut |n, all| {
            if n * 10 / all != last {
                last = n * 10 / all;
                println!("{} %", last * 10);
            }
            true
        },
    );
    println!(
        "{r:?} after {:.1} s, {} bytes",
        t.elapsed().as_secs_f32(),
        p.size()
    );
    r.map_err(Into::into)
}

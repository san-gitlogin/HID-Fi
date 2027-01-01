//! The real serial port, and which ports can be a HID-Fi board's loader.

use std::io::{self, Read, Write};
use std::time::Duration;

use crate::port::Port;

/// The COM port's chip on the boards HID-Fi supports (WCH CH343) - the same rule
/// as tools/flash_ports.py: never guess at another kind of device.
pub const CH343: (u16, u16) = (0x1A86, 0x55D3);
/// The ESP32-S3's ROM loader on its own USB, in USB-OTG mode: VID 0x303A, PID =
/// the chip id (9). HID-Fi's firmware runs the native port as USB-OTG (TinyUSB),
/// so a restart into "force download" comes back this way - seen on DA1A2C,
/// serial number "b8:1f:3f:da:1a:2c" (the MAC). esptool: `uses_usb_otg`.
///
/// Not 0x303A:0x1001: that PID is also what a *running* HID-Fi reports (09F7C8
/// does), and the ROM's USB-Serial-JTAG mode needs its watchdogs disabled by
/// register writes this crate does not make - so it is refused, never guessed.
pub const ROM_OTG: (u16, u16) = (0x303A, 0x0009);

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Kind {
    /// A COM port: which board it belongs to is only known after reading the
    /// MAC from its ROM (which resets the board) - done only for an update the
    /// person asked for.
    Com,
    /// The native port in the ROM loader: the MAC is its serial number.
    Loader { mac: String },
}

#[derive(Debug, Clone)]
pub struct Candidate {
    pub path: String,
    pub kind: Kind,
    /// The USB serial number of the port's own chip (the CH343's is unique and
    /// stable): how a COM port is recognised again later, whatever its path.
    pub usb_serial: Option<String>,
}

pub fn candidates() -> Vec<Candidate> {
    let Ok(ports) = serialport::available_ports() else {
        return Vec::new();
    };
    let mut out = Vec::new();
    for p in ports {
        if let serialport::SerialPortType::UsbPort(u) = &p.port_type {
            if (u.vid, u.pid) == CH343 {
                out.push(Candidate {
                    path: p.port_name.clone(),
                    kind: Kind::Com,
                    usb_serial: u.serial_number.clone(),
                });
            } else if (u.vid, u.pid) == ROM_OTG {
                let mac = u.serial_number.clone().unwrap_or_default().to_uppercase();
                out.push(Candidate {
                    path: p.port_name.clone(),
                    kind: Kind::Loader { mac },
                    usb_serial: u.serial_number.clone(),
                });
            }
        }
    }
    // macOS lists every port twice (tty.* and cu.*); the cu.* one does not wait for carrier.
    out.retain(|c| !c.path.contains("/tty."));
    out
}

pub struct Serial {
    /// Always there until it is dropped.
    port: Option<Box<dyn serialport::SerialPort>>,
    /// How long the other side has for taking what was written. `None`: as long as it needs.
    patience: Option<Duration>,
}

impl Serial {
    /// Opens without restarting the chip. The system raises both lines when a port is opened, which does nothing; RTS alone is the
    /// chip's reset. So RTS is let go first, then DTR. The other way round (until 2026-12-30) every look at a chip on its own USB restarted it:
    /// a Mini at every start of this app, and an ESP32 that another program was just writing, 5 times in 8.
    pub fn open(path: &str, baud: u32) -> io::Result<Serial> {
        let mut port = serialport::new(path, baud)
            .timeout(Duration::from_millis(50))
            .open()
            .map_err(io::Error::other)?;
        let _ = port.write_request_to_send(false);
        let _ = port.write_data_terminal_ready(false);
        Ok(Serial {
            port: Some(port),
            patience: None,
        })
    }
    fn port(&mut self) -> &mut Box<dyn serialport::SerialPort> {
        self.port.as_mut().expect("open until it is dropped")
    }
    /// For a board that may stop reading at any moment (a Mini, whose program can crash): nobody waits for it without an end. The system's own
    /// waiting has none, and a program that waits like that cannot even be ended: the app hung for 14 minutes until the board was taken off the bus
    /// (2026-12-29).
    pub fn impatient(mut self) -> Serial {
        self.patience = Some(Duration::from_secs(1));
        self
    }
}

impl Drop for Serial {
    fn drop(&mut self) {
        let Some(port) = self.port.take() else { return };
        if self.patience.is_some() {
            let _ = port.clear(serialport::ClearBuffer::Output);
            let_go(port);
        }
    }
}

/// Closed beside everything else, and waited for only a moment. What is already on its way to the chip cannot be taken back, and macOS closes
/// a port only when the chip has taken it: an empty ESP32-C3 never does. Whoever had asked it waited for ever (2027-01-01).
fn let_go<T: Send + 'static>(port: T) {
    let (tx, rx) = std::sync::mpsc::channel();
    let closing = std::thread::Builder::new()
        .name("a cable closes".into())
        .spawn(move || {
            drop(port);
            let _ = tx.send(());
        });
    if closing.is_ok() {
        let _ = rx.recv_timeout(Duration::from_millis(500));
    }
}

impl Port for Serial {
    fn write_all(&mut self, data: &[u8]) -> io::Result<()> {
        let Some(patience) = self.patience else {
            self.port().write_all(data)?;
            return self.port().flush();
        };
        // Never more at a time than there is room for: the system's own write waits for room without an end
        let room = |port: &dyn serialport::SerialPort, most: u32| {
            let end = std::time::Instant::now() + patience;
            while port.bytes_to_write().map_err(io::Error::other)? > most {
                if std::time::Instant::now() > end {
                    return Err(io::Error::from(io::ErrorKind::TimedOut));
                }
                std::thread::sleep(Duration::from_millis(1));
            }
            Ok(())
        };
        let port = self.port();
        let mut r = Ok(());
        for piece in data.chunks(256) {
            r = room(&**port, 256).and_then(|()| port.write_all(piece));
            if r.is_err() {
                break;
            }
        }
        let r = r.and_then(|()| room(&**port, 0));
        if r.is_err() {
            // What it did not take must not wait for it either, not when the port is closed and not when this program ends
            let _ = port.clear(serialport::ClearBuffer::Output);
        }
        r
    }

    fn read(&mut self, buf: &mut [u8], timeout_ms: u32) -> io::Result<usize> {
        self.port()
            .set_timeout(Duration::from_millis(timeout_ms.max(1) as u64))
            .map_err(io::Error::other)?;
        match self.port().read(buf) {
            Ok(n) => Ok(n),
            Err(e) if e.kind() == io::ErrorKind::TimedOut => Ok(0),
            Err(e) => Err(e),
        }
    }

    fn set_dtr(&mut self, on: bool) -> io::Result<()> {
        self.port()
            .write_data_terminal_ready(on)
            .map_err(io::Error::other)
    }

    fn set_rts(&mut self, on: bool) -> io::Result<()> {
        self.port()
            .write_request_to_send(on)
            .map_err(io::Error::other)
    }

    fn set_baud(&mut self, baud: u32) -> io::Result<()> {
        self.port().set_baud_rate(baud).map_err(io::Error::other)
    }

    fn sleep_ms(&mut self, ms: u32) {
        std::thread::sleep(Duration::from_millis(ms as u64));
    }
}

#[cfg(all(test, unix))]
mod impatient_tests {
    use super::*;
    use std::time::Instant;

    /// macOS: closing waits until the chip has taken what is on its way.
    #[test]
    fn a_port_that_does_not_close_holds_nobody_up() {
        struct Stuck;
        impl Drop for Stuck {
            fn drop(&mut self) {
                std::thread::sleep(Duration::from_secs(20));
            }
        }
        let t = Instant::now();
        let_go(Stuck);
        assert!(t.elapsed() < Duration::from_secs(5), "{:?}", t.elapsed());
    }

    /// A board that takes nothing any more: the other end of a pair that nobody reads.
    #[test]
    fn a_board_that_stopped_reading_holds_nobody_up() {
        let (silent, ours) = serialport::TTYPort::pair().unwrap();
        let mut p = Serial {
            port: Some(Box::new(ours)),
            patience: None,
        }
        .impatient();
        let t = Instant::now();
        let mut failed = false;
        for _ in 0..3 {
            failed |= p.write_all(&[b'x'; 60_000]).is_err();
        }
        assert!(failed, "it says that nobody takes it");
        drop(p);
        assert!(t.elapsed() < Duration::from_secs(8), "{:?}", t.elapsed());
        drop(silent);
    }

    #[test]
    fn a_board_that_reads_gets_everything() {
        let (mut there, ours) = serialport::TTYPort::pair().unwrap();
        let reader = std::thread::spawn(move || {
            let (mut got, mut b) = (Vec::<u8>::new(), [0u8; 1000]);
            let end = Instant::now() + Duration::from_secs(5);
            while got.len() < 20_000 && Instant::now() < end {
                if let Ok(n) = there.read(&mut b) {
                    got.extend(&b[..n]);
                }
            }
            // Open until everything is written: on Linux the side that is still looking whether all of it has left finds an error
            // otherwise (1 of 200 on a busy machine, 2026-12-30)
            (got, there)
        });
        let mut p = Serial {
            port: Some(Box::new(ours)),
            patience: None,
        }
        .impatient();
        for k in 0..20u8 {
            p.write_all(&[k + 1; 1000]).unwrap();
        }
        let (got, _there) = reader.join().unwrap();
        assert_eq!(got.len(), 20_000);
        assert!(got
            .chunks(1000)
            .zip(1..)
            .all(|(c, k)| c.iter().all(|b| *b == k)));
    }
}

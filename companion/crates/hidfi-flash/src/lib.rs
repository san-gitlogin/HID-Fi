//! HID-Fi: updating a board over the cable (docs/OTA.md, "Over the cable").
//!
//! - [`proto`]: the serial loader protocol, closed: nothing here can write a
//!   register (eFuses), erase a whole chip or erase outside a checked write.
//! - [`flasher`]: the client - every write read back by MD5.
//! - [`update`]: the two update paths, the journal, cancel and resume.
//! - [`mini`]: a HID-Fi Mini's program onto an ESP32-C3.
//! - [`sim`]: a simulated ESP32-S3 the fault sweep (tests) runs everything against.

pub mod flasher;
pub mod image;
pub mod mini;
pub mod port;
pub mod proto;
#[cfg(feature = "serial")]
pub mod serial;
pub mod sim;
pub mod slip;
pub mod stub;
pub mod update;

#[cfg(test)]
mod sweep;

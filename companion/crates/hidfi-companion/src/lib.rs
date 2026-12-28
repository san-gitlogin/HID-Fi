//! HID-Fi Companion: the app's service and storage, used by the binary and by
//! the system tests.

pub mod browser;
pub mod factory;
pub mod handover;
pub mod health;
pub mod menu;
pub mod minis;
pub mod opener;
#[cfg(any(target_os = "macos", windows))]
pub mod panel;
#[cfg(target_os = "macos")]
pub mod permissions;
pub mod pocket;
pub mod recovery;
pub mod service;
pub mod soundcheck;
pub mod store;
pub mod updates;
pub mod voice;
pub mod window;

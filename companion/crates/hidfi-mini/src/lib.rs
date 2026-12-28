//! The Minis of a home. The rules (who may say what, what is believed, how a book heals) are the C++ headers the board and
//! the Minis run (`hid_fi/src/mini`); this crate brings them into the app: one truth, not two (requirement C5).

pub mod carry;
mod crypto;
pub mod home;
pub mod judge;

pub const KEY: usize = 48;
pub const HEAD: usize = 20;
pub const TAG: usize = 12;

mod ffi {
    extern "C" {
        pub fn hmc_key(master: *const u8, kind: u8, core: u8, start: u64, out: *mut u8) -> bool;
        #[allow(clippy::too_many_arguments)]
        pub fn hmc_seal(
            key: *const u8,
            kind: u8,
            core: u8,
            node: u16,
            start: u64,
            num: u32,
            body: *const u8,
            n: usize,
            out: *mut u8,
            room: usize,
        ) -> usize;
        pub fn hmc_unseal(
            key: *const u8,
            input: *const u8,
            n: usize,
            body: *mut u8,
            room: usize,
        ) -> i32;
        pub fn hmc_test_book(
            key: *const u8,
            sum: *mut u64,
            page: *mut u8,
            room: usize,
            n: *mut usize,
        ) -> bool;
    }
}

/// What everybody may read of a message and nobody may change.
#[derive(Clone, Copy, Debug)]
pub struct Head {
    pub kind: u8,
    pub core: u8,
    pub node: u16,
    pub start: u64,
    pub num: u32,
}

/// The key for one kind of message, from the 32 bytes a Mini or a home has.
pub fn key_for(master: &[u8; 32], kind: u8, core: u8, start: u64) -> [u8; KEY] {
    let mut k = [0u8; KEY];
    let ok = unsafe { ffi::hmc_key(master.as_ptr(), kind, core, start, k.as_mut_ptr()) };
    assert!(ok, "a key can always be derived");
    k
}

pub fn seal(key: &[u8; KEY], h: Head, body: &[u8]) -> Option<Vec<u8>> {
    let mut out = vec![0u8; HEAD + body.len() + TAG];
    let n = unsafe {
        ffi::hmc_seal(
            key.as_ptr(),
            h.kind,
            h.core,
            h.node,
            h.start,
            h.num,
            body.as_ptr(),
            body.len(),
            out.as_mut_ptr(),
            out.len(),
        )
    };
    (n == out.len()).then_some(out)
}

/// The body, if every byte of it is as it was sealed.
pub fn unseal(key: &[u8; KEY], msg: &[u8]) -> Option<Vec<u8>> {
    let mut body = vec![0u8; msg.len().checked_sub(HEAD + TAG)?];
    let n = unsafe {
        ffi::hmc_unseal(
            key.as_ptr(),
            msg.as_ptr(),
            msg.len(),
            body.as_mut_ptr(),
            body.len(),
        )
    };
    if n < 0 {
        return None;
    }
    body.truncate(n as usize);
    Some(body)
}

#[doc(hidden)]
pub fn test_book(key: &[u8; 32]) -> Option<(u64, Vec<u8>)> {
    let (mut sum, mut page, mut n) = (0u64, vec![0u8; 8192], 0usize);
    let ok = unsafe {
        ffi::hmc_test_book(
            key.as_ptr(),
            &mut sum,
            page.as_mut_ptr(),
            page.len(),
            &mut n,
        )
    };
    page.truncate(n);
    ok.then_some((sum, page))
}

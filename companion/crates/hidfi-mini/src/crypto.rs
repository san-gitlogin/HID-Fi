//! The three primitives the rules ask for (`HM_OWN_CRYPTO` in seal.h), from RustCrypto. The caller is our own C++: the
//! lengths are its own, and an empty input is allowed with any pointer.
use aes::cipher::{KeyIvInit, StreamCipher};
use hmac::{Hmac, Mac};
use sha2::{Digest, Sha256};

unsafe fn bytes<'a>(p: *const u8, n: usize) -> &'a [u8] {
    if n == 0 {
        &[]
    } else {
        std::slice::from_raw_parts(p, n)
    }
}

/// # Safety
/// `input` points at `n` bytes, `out` at 32.
#[no_mangle]
pub unsafe extern "C" fn hm_sha256(input: *const u8, n: usize, out: *mut u8) {
    let h = Sha256::digest(bytes(input, n));
    std::ptr::copy_nonoverlapping(h.as_ptr(), out, 32);
}

/// # Safety
/// `key` points at 32 bytes, `input` at `n`, `out` at 32.
#[no_mangle]
pub unsafe extern "C" fn hm_hmac(key: *const u8, input: *const u8, n: usize, out: *mut u8) {
    let mut m =
        <Hmac<Sha256> as Mac>::new_from_slice(bytes(key, 32)).expect("any key length is fine");
    m.update(bytes(input, n));
    let t = m.finalize().into_bytes();
    std::ptr::copy_nonoverlapping(t.as_ptr(), out, 32);
}

/// # Safety
/// `key` and `iv` point at 16 bytes, `input` and `out` at `n`; they may be the same place.
#[no_mangle]
pub unsafe extern "C" fn hm_aes_ctr(
    key: *const u8,
    iv: *const u8,
    input: *const u8,
    out: *mut u8,
    n: usize,
) {
    if n == 0 {
        return;
    }
    std::ptr::copy(input, out, n);
    let mut c = ctr::Ctr128BE::<aes::Aes128>::new(bytes(key, 16).into(), bytes(iv, 16).into());
    c.apply_keystream(std::slice::from_raw_parts_mut(out, n));
}

/// Random bytes for keys and questions, from the system. Without them nothing here may go on.
///
/// # Safety
/// `out` points at `n` bytes.
#[no_mangle]
pub unsafe extern "C" fn hm_random(out: *mut u8, n: usize) {
    getrandom::fill(std::slice::from_raw_parts_mut(out, n)).expect("the system gives random bytes");
}

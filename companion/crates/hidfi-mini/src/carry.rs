//! A home on another computer: its file, sealed with a code that is shown once. The code is 100 random bits, so nobody guesses it
//! and no slow key derivation is needed; it is never in the file, and whoever finds one without the other has nothing.
//!   "HIDFI-HOME1" | salt 16 | encrypted | tag 32        keys: HMAC-SHA256(code, salt | 1 or 2)
use aes::cipher::{KeyIvInit, StreamCipher};
use hmac::{Hmac, Mac};
use sha2::Sha256;
use zeroize::Zeroizing;

const HEAD: &[u8] = b"HIDFI-HOME1";
/// Without I, L, O and U: nothing in it can be read as something else.
const LETTERS: &[u8; 32] = b"0123456789ABCDEFGHJKMNPQRSTVWXYZ";
const LONG: usize = 20;

#[derive(Debug, PartialEq, Eq, Clone, Copy)]
pub enum Wrong {
    /// That is no such file, or it is cut off.
    File,
    /// Not a whole code.
    Code,
    /// The two do not belong together, or the file was changed.
    NoMatch,
}
fn mac(key: &[u8], parts: &[&[u8]]) -> Zeroizing<[u8; 32]> {
    let mut m = <Hmac<Sha256> as Mac>::new_from_slice(key).expect("any key length is fine");
    parts.iter().for_each(|p| m.update(p));
    Zeroizing::new(m.finalize().into_bytes().into())
}
fn crypt(key: &[u8; 32], b: &mut [u8]) {
    // A key of its own for each file, so the counter may begin at 0
    ctr::Ctr128BE::<aes::Aes128>::new(key[..16].into(), &[0u8; 16].into()).apply_keystream(b);
}
/// What a person typed: small letters, gaps and dashes do not matter, and O is 0, I and L are 1.
fn code(typed: &str) -> Option<Zeroizing<Vec<u8>>> {
    let c: Vec<u8> = typed
        .bytes()
        .filter(|b| !b.is_ascii_whitespace() && *b != b'-')
        .map(|b| match b.to_ascii_uppercase() {
            b'O' => b'0',
            b'I' | b'L' => b'1',
            b => b,
        })
        .collect();
    (c.len() == LONG && c.iter().all(|b| LETTERS.contains(b))).then(|| Zeroizing::new(c))
}
/// -> the file, and the code to show: five groups of four.
pub fn seal(plain: &[u8]) -> (Vec<u8>, String) {
    let (mut salt, mut r) = ([0u8; 16], Zeroizing::new([0u8; LONG]));
    getrandom::fill(&mut salt).expect("the system gives random bytes");
    getrandom::fill(&mut *r).expect("the system gives random bytes");
    let c: Vec<u8> = r.iter().map(|b| LETTERS[(b & 31) as usize]).collect();
    let mut f = [HEAD, &salt, plain].concat();
    let (enc, sign) = (mac(&c, &[&salt, &[1]]), mac(&c, &[&salt, &[2]]));
    crypt(&enc, &mut f[HEAD.len() + 16..]);
    let tag = mac(&*sign, &[&f]);
    f.extend(&*tag);
    let shown = c
        .chunks(4)
        .map(|g| String::from_utf8_lossy(g).into_owned())
        .collect::<Vec<_>>()
        .join("-");
    (f, shown)
}
pub fn open(file: &[u8], typed: &str) -> Result<Zeroizing<Vec<u8>>, Wrong> {
    let at = HEAD.len() + 16;
    if !file.starts_with(HEAD) || file.len() < at + 32 {
        return Err(Wrong::File);
    }
    let c = code(typed).ok_or(Wrong::Code)?;
    let (body, tag) = file.split_at(file.len() - 32);
    let salt = &body[HEAD.len()..at];
    let (enc, sign) = (mac(&c, &[salt, &[1]]), mac(&c, &[salt, &[2]]));
    let good = mac(&*sign, &[body])
        .iter()
        .zip(tag)
        .fold(0u8, |d, (a, b)| d | (a ^ b))
        == 0;
    if !good {
        return Err(Wrong::NoMatch);
    }
    let mut plain = Zeroizing::new(body[at..].to_vec());
    crypt(&enc, &mut plain);
    Ok(plain)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn there_and_back_however_the_code_is_typed() {
        let home = b"a home with its key".repeat(50);
        let (f, code) = seal(&home);
        assert_eq!((code.len(), code.matches('-').count()), (24, 4));
        for typed in [
            code.clone(),
            code.to_lowercase(),
            code.replace('-', " "),
            code.replace('-', ""),
            format!("  {code}\n"),
            code.replace('0', "O").replace('1', "l"),
        ] {
            assert_eq!(**open(&f, &typed).as_ref().unwrap(), home, "{typed}");
        }
        assert!(
            !f.windows(9).any(|w| home.windows(9).any(|h| h == w)),
            "nothing of it can be read"
        );
        let (g, other) = seal(&home);
        assert!(f != g && code != other, "never the same twice");
        assert_eq!(open(&f, &other), Err(Wrong::NoMatch));
    }

    #[test]
    fn what_is_wrong_is_told_apart_and_nothing_of_it_is_taken() {
        let (f, code) = seal(b"home");
        for i in 0..f.len() {
            let mut b = f.clone();
            b[i] ^= 1;
            assert_eq!(
                open(&b, &code).unwrap_err(),
                if i < HEAD.len() {
                    Wrong::File
                } else {
                    Wrong::NoMatch
                }
            );
            assert!(open(&f[..i], &code).is_err());
        }
        for c in [
            "",
            "1234",
            &code[..20],
            &format!("{code}7"),
            "UUUU-UUUU-UUUU-UUUU-UUUU",
        ] {
            assert_eq!(open(&f, c), Err(Wrong::Code), "{c}");
        }
        assert_eq!(open(b"", &code), Err(Wrong::File));
    }
}

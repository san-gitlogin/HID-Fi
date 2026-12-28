//! The app and the board must produce the same bytes: vectors made with OpenSSL (link/vectors.cpp of the Mini project).
use hidfi_mini::*;

fn vectors(name: &str) -> Vec<Vec<u8>> {
    include_str!("vectors.txt")
        .lines()
        .filter_map(|l| l.strip_prefix(name)?.strip_prefix(' '))
        .map(|h| hex::decode(h).unwrap())
        .collect()
}
fn master() -> [u8; 32] {
    std::array::from_fn(|i| (i * 7 + 1) as u8)
}
const KINDS: [u8; 4] = [1, 2, 5, 11]; // an order, its answer, sound, between Cores
const START: u64 = 0x1122334455667788;

#[test]
fn keys_and_seals_are_the_boards() {
    let body: Vec<u8> = (0..200u8).collect();
    let (keys, sealed) = (vectors("key"), vectors("sealed"));
    assert_eq!((keys.len(), sealed.len()), (4, 4));
    for (i, kind) in KINDS.into_iter().enumerate() {
        let k = key_for(&master(), kind, 3, START);
        assert_eq!(k.to_vec(), keys[i], "key of kind {kind}");
        let h = Head {
            kind,
            core: 3,
            node: 17,
            start: START,
            num: 99,
        };
        assert_eq!(
            seal(&k, h, &body).unwrap(),
            sealed[i],
            "seal of kind {kind}"
        );
        assert_eq!(unseal(&k, &sealed[i]).unwrap(), body);
    }
}

#[test]
fn one_bit_anywhere_and_it_is_nothing() {
    let k = key_for(&master(), 1, 3, START);
    let good = &vectors("sealed")[0];
    for bit in 0..good.len() * 8 {
        let mut m = good.clone();
        m[bit / 8] ^= 1 << (bit % 8);
        assert!(unseal(&k, &m).is_none(), "bit {bit}");
    }
    for n in 0..good.len() {
        assert!(unseal(&k, &good[..n]).is_none(), "cut to {n} bytes");
    }
    assert!(
        unseal(&key_for(&master(), 2, 3, START), good).is_none(),
        "another key"
    );
}

#[test]
fn the_book_is_the_same_book() {
    let (sum, page) = test_book(&master()).expect("a book");
    assert_ne!(sum, 0);
    assert_eq!(sum.to_le_bytes().to_vec(), vectors("sum")[0]);
    assert_eq!(page, vectors("pack")[0]);
}

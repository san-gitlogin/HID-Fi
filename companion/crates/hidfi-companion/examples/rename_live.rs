//! Names a real board through the Companion's own signed channel, with this computer's pairing (read only):
//!   cargo run --example rename_live -- <MAC 12 hex> http://<board> "<name>"
//! Prints the board's answer. For the release's hardware check (tests/board/test_board_name_hw.py).
use hidfi_agent::session::{Identity, Session};
use hidfi_companion::store::Store;
use hidfi_core::discovery::Mac;

fn main() {
    let a: Vec<String> = std::env::args().skip(1).collect();
    let mac = Mac::parse(&a[0]).expect("a MAC");
    let store = Store::open(Store::default_dir()).expect("the Companion's store");
    let st = store.state();
    let mut id = [0u8; 16];
    hex::decode_to_slice(&st.id, &mut id).expect("the computer's id");
    let key = store.key_for(&mac);
    if key.is_none() {
        println!("NOT PAIRED");
        return;
    }
    let mut s = Session::new(
        Identity {
            id,
            name: st.name.clone(),
            key,
        },
        a[1].clone(),
    );
    let http = hidfi_agent::real::UreqHttp::new(std::time::Duration::from_secs(5));
    match s.rename(&http, &a[2]) {
        Ok(n) => println!("OK {n}"),
        Err(e) => println!("ERR {e}"),
    }
}

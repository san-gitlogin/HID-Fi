//! `blink_hidfi URL MAC on|off`: "Which one is this?" to a real HID-Fi this computer is paired with, as the window asks it.
use hidfi_agent::real::UreqHttp;
use hidfi_companion::store::Store;
use hidfi_core::discovery::Mac;

fn main() {
    let a: Vec<String> = std::env::args().skip(1).collect();
    let store = Store::open(Store::default_dir()).expect("the app's folder");
    let key = store
        .key_for(&Mac::parse(&a[1]).expect("a MAC"))
        .expect("paired");
    let http = UreqHttp::new(std::time::Duration::from_secs(5));
    let r = hidfi_agent::session::blink(&http, &a[0], &store.state().id, &key, a[2] == "on");
    println!("{r:?}");
}

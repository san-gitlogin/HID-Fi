//! What this computer's layout looks like to the board: `cargo run -p hidfi-keys --example layout`.
//! `all`: every layout the system has. `watch` prints each change (macOS: needs an event loop, so there it reads once a second itself).
fn main() {
    if std::env::args().nth(1).as_deref() == Some("all") {
        for (id, table) in hidfi_keys::all() {
            println!("{id}\t{table}");
        }
        return;
    }
    let mut last = None;
    loop {
        let l = hidfi_keys::read();
        if l != last {
            match &l {
                Some(l) => println!("{}\t{}", l.name, l.table),
                None => println!("not told"),
            }
            last = l;
        }
        if std::env::args().nth(1).as_deref() != Some("watch") {
            return;
        }
        std::thread::sleep(std::time::Duration::from_millis(500));
    }
}

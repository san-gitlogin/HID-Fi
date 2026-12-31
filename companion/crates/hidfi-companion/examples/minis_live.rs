//! The worker of minis.rs against the real cables of this computer, with a home in a folder of its own (bench only: never
//! the app's folder). `minis_live <folder> [setup <mac> <name> <room> [yes]] [remove <node>]`; prints the view, no key.
use hidfi_companion::minis::*;
use hidfi_companion::store::Store;
use std::sync::{mpsc, Arc, Mutex};
use std::time::Duration;

fn main() {
    let a: Vec<String> = std::env::args().skip(1).collect();
    if a.get(1).map(String::as_str) == Some("new") {
        // A home with a HID-Fi that exists only here: the Minis need one before they can be set up.
        use hidfi_mini::home::*;
        let (mut h, mut core, mut now) = (House::fresh(), TestMini::new(200), 0);
        let mut t = Adopt::new(&mut h, Become::Core { number: 3 }, false, 0);
        while t.status().state == State::Working {
            if let Some(r) = t.out(now).and_then(|l| core.line(&l)) {
                t.input(&r, now);
            }
            now += 10;
        }
        drop(t);
        Store::open(a[0].clone().into())
            .unwrap()
            .save_home(&h.plain())
            .unwrap();
        return println!("a new home");
    }
    let view = Arc::new(Mutex::new(Arc::new(MinisView::default())));
    let store = Store::open(a[0].clone().into()).expect("the folder");
    let w = Worker::start(
        store,
        Box::new(RealCables),
        Box::new(NoBoards),
        None,
        view.clone(),
        || (),
    );
    std::thread::sleep(Duration::from_millis(5000));
    let act = |d: Do| {
        let (tx, rx) = mpsc::channel();
        let t = std::time::Instant::now();
        w.act(d, move |r| {
            let _ = tx.send(r);
        });
        println!("{:?} after {} ms", rx.recv(), t.elapsed().as_millis());
    };
    match a.get(1).map(String::as_str) {
        Some("setup") => act(Do::SetUp {
            mac: a[2].clone(),
            name: a[3].clone(),
            room: a[4].clone(),
            yes: a.get(5).is_some(),
        }),
        Some("remove") => act(Do::Remove {
            node: a[2].parse().expect("a number"),
        }),
        _ => {}
    }
    let v = view.lock().unwrap().clone();
    println!("home {} damaged {}", v.home, v.damaged);
    for c in &v.cables {
        println!("cable {} {:?} {:?}", c.mac, c.is, c.note);
    }
    println!("{}", v.list);
    w.quit();
}

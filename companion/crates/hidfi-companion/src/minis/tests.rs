//! The worker against Minis as they are on a chip (hidfi-mini TestMini), cables that are plugged, pulled, busy, or belong to
//! somebody else's board.
use super::*;
use hidfi_mini::home::TestMini;
use std::io;
use std::sync::atomic::{AtomicUsize, Ordering};

type Board = Arc<Mutex<Option<TestMini>>>; // None: a board that is no Mini
#[derive(Default)]
struct Desk {
    on: Vec<(Chip, Board)>,
    busy: Vec<String>,
    /// Bytes ever written to a board, and how often its port was opened.
    written: BTreeMap<String, usize>,
    opened: BTreeMap<String, usize>,
    /// The cable is pulled after so many answers.
    pull_after: Option<usize>,
    /// Chips without a program: on the bus, and they take nothing.
    empty: Vec<String>,
    /// Of those, the ones that say so, as an ESP32-C3's own loader does.
    says_so: Vec<String>,
}
#[derive(Clone, Default)]
struct Fake(
    Arc<Mutex<Desk>>,
    FakeNet,
    Arc<Mutex<Option<Program>>>,
    Arc<Mutex<BTreeMap<String, NewChip>>>,
    Arc<Mutex<Option<std::path::PathBuf>>>,
);
struct FakePort {
    desk: Fake,
    mac: String,
    board: Board,
    out: Vec<u8>,
    line: Vec<u8>,
}
impl Port for FakePort {
    fn write_all(&mut self, d: &[u8]) -> io::Result<()> {
        let mut k = self.desk.0.lock().unwrap();
        *k.written.entry(self.mac.clone()).or_default() += d.len();
        if !k.on.iter().any(|c| c.0.mac == self.mac) {
            return Err(io::Error::other("gone"));
        }
        if k.empty.contains(&self.mac) {
            return Err(io::ErrorKind::TimedOut.into());
        }
        for b in d {
            self.line.push(*b);
            if *b == b'\n' {
                if self.line == b"?\n" && self.board.lock().unwrap().is_some() {
                    self.out
                        .extend(b"\n{\"hidfi_mini\":\"0.9\",\"mac\":\"x\"}\n");
                }
                if let Some(m) = self.board.lock().unwrap().as_mut() {
                    if let Some(a) = m.line(&self.line) {
                        self.out.extend(b"{\"hello\":1}\r\n");
                        self.out.extend(a);
                        if let Some(n) = k.pull_after.as_mut() {
                            *n = n.saturating_sub(1);
                            if *n == 0 {
                                k.on.retain(|c| c.0.mac != self.mac);
                                k.pull_after = None;
                            }
                        }
                    }
                }
                self.line.clear();
            }
        }
        Ok(())
    }
    fn read(&mut self, buf: &mut [u8], ms: u32) -> io::Result<usize> {
        if !self
            .desk
            .0
            .lock()
            .unwrap()
            .on
            .iter()
            .any(|c| c.0.mac == self.mac)
        {
            return Err(io::Error::other("gone"));
        }
        if self.out.is_empty() && self.desk.0.lock().unwrap().says_so.contains(&self.mac) {
            self.out
                .extend(b"ader: 0xffffffff\r\ninvalid header: 0xffffffff\r\n");
        }
        if self.out.is_empty() {
            std::thread::sleep(Duration::from_millis(ms.min(5) as u64));
            return Ok(0);
        }
        let n = self.out.len().min(buf.len()).min(37); // in pieces, as from a cable
        buf[..n].copy_from_slice(&self.out[..n]);
        self.out.drain(..n);
        Ok(n)
    }
    fn set_dtr(&mut self, _: bool) -> io::Result<()> {
        Ok(())
    }
    fn set_rts(&mut self, _: bool) -> io::Result<()> {
        Ok(())
    }
    fn set_baud(&mut self, _: u32) -> io::Result<()> {
        Ok(())
    }
    fn sleep_ms(&mut self, _: u32) {}
}
/// HID-Fis on the network, each with companion.h's op "home" around the same rules as on the chip.
#[derive(Default)]
struct Net {
    boards: Vec<(String, TestMini)>,
    chal: u8,
    live: Vec<[u8; 16]>,
    answer: Vec<u8>,
    /// What goes wrong: "old", "liar" (answers with another key), "busy" (twice too many questions), "slow" (one empty answer), "same" (one challenge for ever).
    bad: &'static str,
    count: usize,
    takes_line: bool,
    /// Those that say they belong to no home.
    homeless: Vec<String>,
    /// Its address now, and those the lines went to.
    at: u8,
    went: Vec<String>,
    lines: usize,
    pipe: Option<Pipe>,
    /// Everything that was on the air, in both directions.
    air: Vec<Vec<u8>>,
    /// The same, opened: only the board can.
    plain: Vec<Vec<u8>>,
}
#[derive(Clone, Default)]
struct FakeNet(Arc<Mutex<Net>>);
const PAIRED: [u8; 32] = [7; 32];
/// What goes there, what comes back, and whether the line is cut.
type Both = (
    std::collections::VecDeque<Vec<u8>>,
    std::collections::VecDeque<Vec<u8>>,
    bool,
);
/// The other end of a line: another holder of the same home, by the same rules.
#[derive(Clone, Default)]
struct Pipe(Arc<Mutex<Both>>);
impl line::Wire for Pipe {
    fn send(&mut self, m: &[u8]) -> io::Result<()> {
        let mut p = self.0.lock().unwrap();
        if p.2 {
            return Err(io::ErrorKind::BrokenPipe.into());
        }
        p.0.push_back(m.to_vec());
        Ok(())
    }
    fn recv(&mut self) -> io::Result<Option<Vec<u8>>> {
        let mut p = self.0.lock().unwrap();
        if p.2 {
            return Err(io::ErrorKind::BrokenPipe.into());
        }
        Ok(p.1.pop_front())
    }
}
impl Boards for FakeNet {
    fn line(&self, base: &str) -> io::Result<Box<dyn line::Wire>> {
        let mut n = self.0.lock().unwrap();
        n.went.push(base.into());
        n.lines += 1;
        n.pipe = n.takes_line.then(Pipe::default);
        n.pipe
            .clone()
            .map(|p| Box::new(p) as Box<dyn line::Wire>)
            .ok_or(io::ErrorKind::ConnectionRefused.into())
    }
    fn list(&self) -> Vec<super::Board> {
        let n = self.0.lock().unwrap();
        n.boards
            .iter()
            .map(|b| super::Board {
                mac: b.0.clone(),
                base: format!("{}@{}", b.0, n.at),
                here: n.at != 9,
                homeless: n.homeless.contains(&b.0),
            })
            .collect()
    }
    fn wait(&self, d: Duration) {
        std::thread::sleep(d.min(Duration::from_millis(2)));
    }
    fn post(&self, base: &str, r: &hidfi_core::proto::Request) -> Result<Value, String> {
        use hidfi_core::proto::Request;
        use hidfi_mini::home::{test_board_answers, test_board_opens};
        let base = base.split('@').next().unwrap();
        let mut n = self.0.lock().unwrap();
        n.count += 1;
        if n.bad == "gone" {
            return Err("connection refused".into());
        }
        if n.bad == "busy" && n.count % 3 == 2 {
            return Err("rate_limited".into());
        }
        let fresh = |n: &mut Net| {
            if n.bad != "same" {
                n.chal += 1;
            }
            let c = [n.chal; 16];
            n.live.push(c);
            hex::encode(c)
        };
        match r {
            Request::Chal { .. } => Ok(serde_json::json!({"status": "ok", "chal": fresh(&mut n)})),
            Request::Home { .. } if n.bad == "old" => Err("bad_request".into()),
            Request::Home { chal, sealed, .. } => {
                let (mut c, b) = ([0u8; 16], hex::decode(sealed).unwrap());
                hex::decode_to_slice(chal, &mut c).unwrap();
                let i = n.live.iter().position(|x| *x == c).ok_or("stale_chal")?;
                n.live.remove(i);
                n.air.push(b.clone());
                let line = test_board_opens(&PAIRED, &c, &b).ok_or("bad_mac")?;
                let text = String::from_utf8_lossy(&line);
                n.plain.extend(
                    text.trim()
                        .strip_prefix("HFM ")
                        .and_then(|h| hex::decode(h).ok()),
                );
                let mut out = vec![];
                if line.is_empty() {
                    out = std::mem::take(&mut n.answer);
                } else {
                    let m = &mut n.boards.iter_mut().find(|m| m.0 == base).ok_or("gone")?.1;
                    let a = m.line(&line).unwrap_or_default();
                    n.answer = a;
                }
                let key = if n.bad == "liar" { [8; 32] } else { PAIRED };
                let sealed = test_board_answers(&key, &c, &b, &out);
                n.air.push(sealed.clone());
                Ok(
                    serde_json::json!({"status": "ok", "box": hex::encode(sealed), "chal": fresh(&mut n)}),
                )
            }
            _ => Err("bad_request".into()),
        }
    }
}
/// A new C3 on the cable: the flasher's simulated chip. When it has the program, it is a Mini.
type NewChip = Arc<Mutex<hidfi_flash::sim::Sim>>;
struct ChipPort(NewChip);
impl Port for ChipPort {
    fn write_all(&mut self, d: &[u8]) -> io::Result<()> {
        self.0.lock().unwrap().write_all(d)
    }
    fn read(&mut self, b: &mut [u8], t: u32) -> io::Result<usize> {
        std::thread::sleep(Duration::from_micros(20));
        self.0.lock().unwrap().read(b, t)
    }
    fn set_dtr(&mut self, on: bool) -> io::Result<()> {
        self.0.lock().unwrap().set_dtr(on)
    }
    fn set_rts(&mut self, on: bool) -> io::Result<()> {
        self.0.lock().unwrap().set_rts(on)
    }
    fn set_baud(&mut self, _: u32) -> io::Result<()> {
        Ok(())
    }
    fn sleep_ms(&mut self, _: u32) {}
}
impl Cables for Fake {
    fn downloads(&self) -> Option<std::path::PathBuf> {
        self.4.lock().unwrap().clone()
    }
    fn program(&self) -> Option<Program> {
        *self.2.lock().unwrap()
    }
    fn list(&self) -> Vec<Chip> {
        self.0
            .lock()
            .unwrap()
            .on
            .iter()
            .map(|c| c.0.clone())
            .collect()
    }
    fn open(&self, path: &str) -> Result<Box<dyn Port + Send>, String> {
        let mut k = self.0.lock().unwrap();
        let (c, b) =
            k.on.iter()
                .find(|c| c.0.path == path)
                .cloned()
                .ok_or("gone")?;
        if k.busy.contains(&c.mac) {
            return Err("Another program is using this Mini's cable.".into());
        }
        *k.opened.entry(c.mac.clone()).or_default() += 1;
        if let Some(chip) = self.3.lock().unwrap().get(&c.mac) {
            let is_mini = {
                let s = chip.lock().unwrap();
                !s.waits_in_loader()
                    && self
                        .2
                        .lock()
                        .unwrap()
                        .is_some_and(|p| s.flash[0x1_0000..].starts_with(p.parts.app))
            };
            if !is_mini {
                return Ok(Box::new(ChipPort(chip.clone())));
            }
        }
        Ok(Box::new(FakePort {
            desk: self.clone(),
            mac: c.mac,
            board: b,
            out: vec![],
            line: vec![],
        }))
    }
}
fn mini(no: u8) -> Board {
    Arc::new(Mutex::new(Some(TestMini::new(no))))
}
/// TestMini's own address: no, no+1, ...
fn mac(no: u8) -> String {
    (0..6).map(|i| format!("{:02X}", no + i)).collect()
}
impl Fake {
    fn net(&self) -> FakeNet {
        self.1.clone()
    }
    /// A HID-Fi on the network, paired with the computer whose folder this is.
    fn hidfi(&self, d: &std::path::Path, no: u8) {
        std::fs::write(
            d.join(format!("pairing-{}.key", mac(no))),
            hex::encode(PAIRED),
        )
        .unwrap();
        self.1
             .0
            .lock()
            .unwrap()
            .boards
            .push((mac(no), TestMini::new(no)));
    }
    fn plug(&self, no: u8, b: &Board) {
        self.0.lock().unwrap().on.push((
            Chip {
                mac: mac(no),
                path: format!("/dev/x{no}"),
            },
            b.clone(),
        ));
    }
    fn pull(&self, no: u8) {
        self.0.lock().unwrap().on.retain(|c| c.0.mac != mac(no));
    }
}
struct App {
    w: Worker,
    v: Arc<Mutex<Arc<MinisView>>>,
    changes: Arc<AtomicUsize>,
}
impl App {
    fn on(dir: &std::path::Path, f: &Fake) -> App {
        let v = Arc::new(Mutex::new(Arc::new(MinisView::default())));
        let changes = Arc::new(AtomicUsize::new(0));
        let c = changes.clone();
        let store = Store::open(dir.to_path_buf()).unwrap();
        let w = Worker::start(
            store,
            Box::new(f.clone()),
            Box::new(f.net()),
            None,
            v.clone(),
            move || {
                c.fetch_add(1, Ordering::Relaxed);
            },
        );
        App { w, v, changes }
    }
    fn view(&self) -> Arc<MinisView> {
        self.v.lock().unwrap().clone()
    }
    fn until(&self, what: &str, f: impl Fn(&MinisView) -> bool) -> Arc<MinisView> {
        let end = Instant::now() + Duration::from_secs(12);
        while Instant::now() < end {
            let v = self.view();
            if f(&v) {
                return v;
            }
            std::thread::sleep(Duration::from_millis(5));
        }
        panic!("never: {what}: {:?}", self.view());
    }
    fn act(&self, d: Do) -> Result<(), String> {
        let (tx, rx) = channel();
        self.w.act(d, move |r| tx.send(r).unwrap());
        rx.recv_timeout(Duration::from_secs(25)).expect("an answer")
    }
    fn set_up(&self, no: u8, name: &str, yes: bool) -> Result<(), String> {
        self.act(Do::SetUp {
            mac: mac(no),
            name: name.into(),
            room: "Hall".into(),
            yes,
        })
    }
}
fn is(v: &MinisView, no: u8) -> Option<OnCable> {
    v.cables
        .iter()
        .find(|c| c.mac == mac(no))
        .map(|c| c.is.clone())
}
/// A folder of its own, gone with the test.
struct Folder(std::path::PathBuf);
impl Folder {
    fn path(&self) -> &std::path::Path {
        &self.0
    }
}
impl Drop for Folder {
    fn drop(&mut self) {
        let _ = std::fs::remove_dir_all(&self.0);
    }
}
fn dir() -> Folder {
    static N: AtomicUsize = AtomicUsize::new(0);
    let n = N.fetch_add(1, Ordering::Relaxed);
    let p = std::env::temp_dir().join(format!("hidfi-minis-{}-{n}", std::process::id()));
    std::fs::create_dir_all(&p).unwrap();
    Folder(p)
}
/// A home with a HID-Fi in it, as if it had been made part of it before.
fn with_home(d: &std::path::Path) {
    let mut h = House::fresh();
    let mut core = TestMini::new(200);
    let mut a = Adopt::new(&mut h, Become::Core { number: 3 }, false, 0);
    let mut now = 0;
    while a.status().state == State::Working {
        if let Some(l) = a.out(now) {
            if let Some(r) = core.line(&l) {
                a.input(&r, now)
            }
        }
        now += 10;
    }
    assert_eq!(a.status().state, State::Good);
    drop(a);
    Store::open(d.to_path_buf())
        .unwrap()
        .save_home(&h.plain())
        .unwrap();
}

#[test]
fn a_mini_is_noticed_set_up_and_known_again() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    let app = App::on(d.path(), &f);
    let m = mini(1);
    f.plug(1, &m);
    app.until("noticed as new", |v| is(v, 1) == Some(OnCable::New));
    assert_eq!(app.set_up(1, "  Hall Mini ", false), Ok(()));
    let v = app.view();
    assert_eq!(is(&v, 1), Some(OnCable::Ours(1)));
    assert_eq!(v.list["nodes"][0]["name"], "Hall Mini");
    f.pull(1);
    app.until("gone from the cable, still in the home", |v| {
        v.cables.is_empty() && v.list["nodes"].as_array().unwrap().len() == 1
    });
    f.plug(1, &m);
    app.until("known again", |v| is(v, 1) == Some(OnCable::Ours(1)));
    app.w.quit();
    // The app started again: the same home
    let again = App::on(d.path(), &f);
    again.until("the home is there again", |v| {
        v.home && is(v, 1) == Some(OnCable::Ours(1))
    });
}

#[test]
fn five_at_once_are_never_mixed_up() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    let app = App::on(d.path(), &f);
    let ms: Vec<Board> = (0..5).map(|i| mini(10 + i * 10)).collect();
    for (i, m) in ms.iter().enumerate() {
        f.plug(10 + i as u8 * 10, m);
    }
    app.until("all five new", |v| {
        v.cables.iter().filter(|c| c.is == OnCable::New).count() == 5
    });
    for i in (0..5u8).rev() {
        assert_eq!(app.set_up(10 + i * 10, &format!("Mini {i}"), false), Ok(()));
    }
    let v = app.view();
    for i in 0..5u8 {
        let Some(OnCable::Ours(n)) = is(&v, 10 + i * 10) else {
            panic!("{i} is not ours")
        };
        let node = v.list["nodes"]
            .as_array()
            .unwrap()
            .iter()
            .find(|x| x["node"] == n)
            .unwrap();
        assert_eq!(node["name"], format!("Mini {i}"));
        assert_eq!(node["mac"], mac(10 + i * 10).to_lowercase());
    }
}

/// While somebody writes a HID-Fi over its COM cable, its other port shows a bare chip for that time. Opening that port restarted the chip in the
/// middle of it, 5 times in 8 (2026-12-30).
#[test]
fn a_hidfi_that_is_being_written_is_never_asked_whether_it_is_a_mini() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    f.hidfi(d.path(), 20);
    f.plug(20, &Arc::new(Mutex::new(None)));
    f.plug(30, &mini(30));
    let app = App::on(d.path(), &f);
    app.until("the Mini beside it is noticed as always", |v| {
        is(v, 30) == Some(OnCable::New)
    });
    std::thread::sleep(TURN * 4);
    let k = f.0.lock().unwrap();
    assert!(!k.opened.contains_key(&mac(20)), "its port is not touched");
    drop(k);
    assert_eq!(is(&app.view(), 20), None, "nor offered to become a Mini");
}

#[test]
fn somebody_elses_board_is_asked_once_and_left_alone() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    f.plug(7, &Arc::new(Mutex::new(None)));
    let app = App::on(d.path(), &f);
    std::thread::sleep(LOOK + TURN * 4);
    let k = f.0.lock().unwrap();
    assert_eq!(k.opened[&mac(7)], 1, "opened once");
    assert!(k.written[&mac(7)] < 1500, "only the question");
    drop(k);
    assert!(app.view().cables.is_empty(), "and not shown");
}

#[test]
fn another_homes_mini_asks_and_only_a_yes_takes_it() {
    let (a, b, f) = (dir(), dir(), Fake::default());
    with_home(a.path());
    with_home(b.path());
    let m = mini(1);
    f.plug(1, &m);
    let first = App::on(a.path(), &f);
    first.until("new", |v| is(v, 1) == Some(OnCable::New));
    first.set_up(1, "Mini", false).unwrap();
    first.w.quit();
    std::thread::sleep(Duration::from_millis(50));
    let app = App::on(b.path(), &f);
    app.until("another home's", |v| is(v, 1) == Some(OnCable::Others));
    assert_eq!(
        app.set_up(1, "Mini", false),
        Err("It belongs to another home.".into())
    );
    assert!(app.view().cables[0].ask && app.view().list["nodes"].as_array().unwrap().is_empty());
    assert_eq!(app.set_up(1, "Mini", true), Ok(()));
    assert!(!app.view().cables[0].ask);
}

#[test]
fn pulled_out_in_the_middle_it_is_said_and_works_the_next_time() {
    for after in 1..7 {
        let (d, f) = (dir(), Fake::default());
        with_home(d.path());
        let app = App::on(d.path(), &f);
        let m = mini(1);
        f.plug(1, &m);
        app.until("new", |v| is(v, 1) == Some(OnCable::New));
        f.0.lock().unwrap().pull_after = Some(after);
        let r = app.set_up(1, "Mini", false);
        if r.is_err() {
            assert_eq!(r, Err("The Mini was unplugged.".into()), "after {after}");
        }
        app.until("gone", |v| v.cables.is_empty());
        f.plug(1, &m);
        app.until("there again", |v| is(v, 1).is_some());
        assert_eq!(
            app.set_up(1, "Mini", false),
            Ok(()),
            "after {after}: the next time, without a yes: it is ours"
        );
        assert_eq!(
            app.view().list["nodes"].as_array().unwrap().len(),
            1,
            "one Mini, not two"
        );
    }
}

#[test]
fn a_cable_in_use_by_another_program_is_said() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    f.0.lock().unwrap().busy.push(mac(1));
    f.plug(1, &mini(1));
    let app = App::on(d.path(), &f);
    let v = app.until("said", |v| !v.cables.is_empty());
    assert!(matches!(&v.cables[0].is, OnCable::Unusable(w) if w.contains("Another program")));
    assert!(app.set_up(1, "Mini", false).is_err());
}

#[test]
fn names_shortcuts_removal_and_what_is_wrong() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    let app = App::on(d.path(), &f);
    f.plug(1, &mini(1));
    app.until("new", |v| is(v, 1) == Some(OnCable::New));
    app.set_up(1, "Mini", false).unwrap();
    app.act(Do::Rename {
        node: 1,
        name: "Tor".into(),
        room: "Garten".into(),
    })
    .unwrap();
    app.act(Do::Shortcut {
        node: 1,
        button: 2,
        core: 3,
        keys: "CTRL+M".into(),
    })
    .unwrap();
    assert!(app
        .act(Do::Rename {
            node: 1,
            name: " ".into(),
            room: String::new()
        })
        .is_err());
    assert!(app
        .act(Do::Shortcut {
            node: 1,
            button: 1,
            core: 3,
            keys: "CTRL+M".into()
        })
        .is_err());
    assert_eq!(
        app.act(Do::Rename {
            node: 9,
            name: "x".into(),
            room: String::new()
        }),
        Err("no such Mini".into())
    );
    let v = app.view();
    assert_eq!(
        (
            &v.list["nodes"][0]["name"],
            &v.list["nodes"][0]["things"][2]["keys"]
        ),
        (&"Tor".into(), &"CTRL+M".into())
    );
    app.act(Do::Remove { node: 1 }).unwrap();
    assert!(app.view().list["nodes"].as_array().unwrap().is_empty());
    assert_eq!(
        is(&app.view(), 1),
        Some(OnCable::Others),
        "it still has the old key: not ours any more"
    );
    // Neither the file nor the copy from before the change holds it any more
    for n in ["home.key", "home.before.key"] {
        let h = House::read(&std::fs::read(d.path().join(n)).unwrap())
            .unwrap()
            .list();
        assert!(h["nodes"].as_array().unwrap().is_empty(), "{n}");
    }
}

#[test]
fn a_damaged_file_takes_the_copy_and_two_damaged_ones_begin_nothing_new() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    let app = App::on(d.path(), &f);
    f.plug(1, &mini(1));
    app.until("new", |v| is(v, 1) == Some(OnCable::New));
    app.set_up(1, "Mini", false).unwrap();
    app.w.quit();
    std::thread::sleep(Duration::from_millis(50));
    let file = d.path().join("home.key");
    std::fs::write(&file, b"half a fi").unwrap();
    let app = App::on(d.path(), &f);
    app.until("the copy from before is taken", |v| v.home && !v.damaged);
    app.w.quit();
    std::thread::sleep(Duration::from_millis(50));
    std::fs::write(&file, b"x").unwrap();
    std::fs::write(d.path().join("home.before.key"), b"y").unwrap();
    let app = App::on(d.path(), &f);
    app.until("said to be damaged", |v| v.damaged && !v.home);
    assert!(app.act(Do::Remove { node: 1 }).is_err());
    assert_eq!(
        std::fs::read(&file).unwrap(),
        b"x",
        "nothing was written over it"
    );
}

#[test]
fn nothing_happens_nothing_is_drawn() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    f.plug(1, &mini(1));
    let app = App::on(d.path(), &f);
    app.until("new", |v| is(v, 1) == Some(OnCable::New));
    std::thread::sleep(TURN);
    let n = app.changes.load(Ordering::Relaxed);
    std::thread::sleep(TURN * 4);
    assert_eq!(app.changes.load(Ordering::Relaxed), n);
    let opened = f.0.lock().unwrap().opened[&mac(1)];
    assert_eq!(
        opened, 2,
        "who it is, and its version; then the port is left alone"
    );
}

#[test]
fn only_well_formed_messages_from_the_page_count() {
    let ok = r#"mini:{"op":"setup","mac":"0a0b0c000001","name":"Hall","room":"","yes":false}"#;
    assert_eq!(
        parse_msg(ok),
        Some(Do::SetUp {
            mac: "0A0B0C000001".into(),
            name: "Hall".into(),
            room: "".into(),
            yes: false
        })
    );
    assert_eq!(
        parse_msg(r#"mini:{"op":"remove","node":3}"#),
        Some(Do::Remove { node: 3 })
    );
    let long = format!(
        r#"mini:{{"op":"rename","node":1,"name":"{}","room":""}}"#,
        "x".repeat(200)
    );
    for bad in [
        "mini:",
        "mini:{}",
        "mini:[1]",
        r#"{"op":"remove","node":3}"#,
        r#"mini:{"op":"remove","node":"3"}"#,
        r#"mini:{"op":"remove","node":99999999999}"#,
        r#"mini:{"op":"setup","mac":"../../etc/pas","name":"a","room":""}"#,
        r#"mini:{"op":"rename","node":1,"name":"a\nb","room":""}"#,
        long.as_str(),
    ] {
        assert_eq!(parse_msg(bad), None, "{bad}");
    }
}

#[test]
fn what_became_of_it_is_told_once_with_a_number() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    let app = App::on(d.path(), &f);
    assert!(app.act(Do::Remove { node: 9 }).is_err());
    let s = app.view().said.clone();
    assert_eq!((s.no, s.good, s.text.as_str()), (1, false, "No such Mini."));
    assert!(app
        .act(Do::Rename {
            node: 9,
            name: "x".into(),
            room: "".into()
        })
        .is_err());
    assert_eq!(app.view().said.no, 2);
}

fn join(app: &App, no: u8, yes: bool) -> Result<(), String> {
    app.until("the HID-Fi is offered", |v| {
        v.boards.iter().any(|b| b.mac == mac(no))
    });
    app.act(Do::Join { mac: mac(no), yes })
}
fn cores(v: &MinisView) -> Vec<(i64, String)> {
    v.list["cores"]
        .as_array()
        .into_iter()
        .flatten()
        .map(|c| {
            (
                c["core"].as_i64().unwrap(),
                c["mac"].as_str().unwrap().to_uppercase(),
            )
        })
        .collect()
}

#[test]
fn a_hidfi_begins_the_home_and_then_a_mini_can_join() {
    let (d, f) = (dir(), Fake::default());
    f.hidfi(d.path(), 100);
    let app = App::on(d.path(), &f);
    f.plug(1, &mini(1));
    app.until("a new Mini", |v| is(v, 1) == Some(OnCable::New));
    assert!(app
        .set_up(1, "Hall", false)
        .unwrap_err()
        .contains("no HID-Fi yet"));
    assert_eq!(join(&app, 100, false), Ok(()));
    let v = app.view();
    assert_eq!(
        (cores(&v), v.boards.len()),
        (vec![(0, mac(100))], 0),
        "in the home, and not offered any more"
    );
    assert_eq!(app.set_up(1, "Hall", false), Ok(()));
    // A second one gets the next number, and both are there after a new start
    f.hidfi(d.path(), 120);
    assert_eq!(join(&app, 120, false), Ok(()));
    app.w.quit();
    std::thread::sleep(Duration::from_millis(50));
    let app = App::on(d.path(), &f);
    app.until("the same home", |v| {
        cores(v) == vec![(0, mac(100)), (1, mac(120))] && v.boards.is_empty()
    });
}

#[test]
fn a_hidfi_of_another_home_needs_a_yes_and_one_of_ours_keeps_its_number() {
    let (a, b, f) = (dir(), dir(), Fake::default());
    f.hidfi(a.path(), 100);
    f.hidfi(b.path(), 100);
    f.1 .0.lock().unwrap().boards.pop();
    let first = App::on(a.path(), &f);
    join(&first, 100, false).unwrap();
    // Its book from before that: the HID-Fi says itself that it is ours, and which number
    first.w.quit();
    std::thread::sleep(Duration::from_millis(50));
    std::fs::copy(a.path().join("home.before.key"), a.path().join("home.key")).unwrap();
    let first = App::on(a.path(), &f);
    assert_eq!(join(&first, 100, false), Ok(()));
    assert_eq!(cores(&first.view()), vec![(0, mac(100))]);
    first.w.quit();
    std::thread::sleep(Duration::from_millis(50));
    let app = App::on(b.path(), &f);
    assert_eq!(
        join(&app, 100, false),
        Err("It belongs to another home.".into())
    );
    assert!(app.view().boards[0].ask && cores(&app.view()).is_empty());
    assert_eq!(join(&app, 100, true), Ok(()));
}

/// Found on 2026-12-31: a HID-Fi that was reset was still counted as part of the home, and nothing led back into it.
#[test]
fn a_hidfi_that_forgot_the_home_is_offered_again_and_gets_its_old_number() {
    let (d, f) = (dir(), Fake::default());
    f.hidfi(d.path(), 100);
    f.hidfi(d.path(), 120);
    let app = App::on(d.path(), &f);
    join(&app, 100, false).unwrap();
    join(&app, 120, false).unwrap();
    f.plug(1, &mini(1));
    app.until("a new Mini", |v| is(v, 1) == Some(OnCable::New));
    app.set_up(1, "Hall", false).unwrap();
    // The numbers belong to their HID-Fis; in which order they stand means nothing
    let book = || {
        let v = app.view();
        let mut c = cores(&v);
        c.sort();
        (c, v.list["nodes"].clone())
    };
    let before = book();
    let reset = |no: u8| {
        let mut n = f.1 .0.lock().unwrap();
        n.homeless = vec![mac(no)];
        n.boards.iter_mut().find(|b| b.0 == mac(no)).unwrap().1 = TestMini::new(no);
    };
    // The second one: not the first free number, but its own
    for no in [120, 100] {
        reset(no);
        app.until("it is offered, as one that forgot", |v| {
            v.boards.len() == 1 && v.boards[0].mac == mac(no) && v.boards[0].forgot
        });
        assert_eq!(cores(&app.view()).len(), 2, "it stays in the book");
        assert_eq!(
            app.act(Do::Join {
                mac: mac(no),
                yes: false
            }),
            Ok(())
        );
        // What it said before it joined is still told for a while: that is no reason to offer it again
        assert!(app.view().boards.is_empty());
        f.1 .0.lock().unwrap().homeless.clear();
        std::thread::sleep(FORGOT * 2);
        assert!(app.view().boards.is_empty());
        assert_eq!(book(), before, "everything is as it was");
    }
}

#[test]
fn a_hidfi_that_says_it_for_a_moment_only_is_not_offered() {
    let (d, f) = (dir(), Fake::default());
    f.hidfi(d.path(), 100);
    let app = App::on(d.path(), &f);
    join(&app, 100, false).unwrap();
    for _ in 0..6 {
        f.1 .0.lock().unwrap().homeless = vec![mac(100)];
        std::thread::sleep(FORGOT / 5);
        assert!(app.view().boards.is_empty());
        f.1 .0.lock().unwrap().homeless.clear();
        std::thread::sleep(FORGOT / 3);
    }
}

#[test]
fn what_goes_wrong_over_the_network_is_said_and_changes_nothing() {
    for (bad, says) in [
        ("old", "needs an update"),
        ("liar", "did not come from your HID-Fi"),
        ("gone", "does not answer"),
    ] {
        let (d, f) = (dir(), Fake::default());
        f.hidfi(d.path(), 100);
        let app = App::on(d.path(), &f);
        app.until("offered", |v| v.boards.len() == 1);
        f.1 .0.lock().unwrap().bad = bad;
        let r = app.act(Do::Join {
            mac: mac(100),
            yes: false,
        });
        let e = r.unwrap_err();
        assert!(e.contains(says), "{bad}: {e}");
        assert!(cores(&app.view()).is_empty());
        assert_eq!(app.view().boards[0].note, Some((false, e)));
        // And the next time it works
        f.1 .0.lock().unwrap().bad = "";
        assert_eq!(
            app.act(Do::Join {
                mac: mac(100),
                yes: false
            }),
            Ok(()),
            "{bad}"
        );
    }
}

#[test]
fn a_busy_board_is_asked_again() {
    let (d, f) = (dir(), Fake::default());
    f.hidfi(d.path(), 100);
    f.1 .0.lock().unwrap().bad = "busy";
    let app = App::on(d.path(), &f);
    assert_eq!(join(&app, 100, false), Ok(()));
}

#[test]
fn the_homes_key_is_never_on_the_air() {
    let (d, f) = (dir(), Fake::default());
    f.hidfi(d.path(), 100);
    f.1 .0.lock().unwrap().bad = "same";
    let app = App::on(d.path(), &f);
    join(&app, 100, false).unwrap();
    app.w.quit();
    let file = std::fs::read(d.path().join("home.key")).unwrap();
    let n = f.1 .0.lock().unwrap();
    assert!(n.air.len() >= 6);
    let sixteen: std::collections::HashSet<&[u8]> = file
        .windows(8)
        .filter(|w| w.iter().filter(|b| **b == 0).count() < 3)
        .collect();
    let shows = |m: &Vec<u8>| m.windows(8).any(|w| sixteen.contains(w));
    assert!(
        n.plain.iter().any(shows),
        "opened by the board, the key is there: this test can see it"
    );
    assert!(
        !n.air.iter().any(shows),
        "a piece of the home's file was on the air"
    );
}

/// What the HID-Fi at the other end knows, after both have talked until `f` or 8 s.
fn other_end(
    f: &Fake,
    there: &mut Home,
    change: impl FnOnce(&mut House),
    what: impl Fn(&Value) -> bool,
) -> Value {
    let end = Instant::now() + Duration::from_secs(8);
    let pipe = loop {
        if let Some(p) = f.1 .0.lock().unwrap().pipe.clone() {
            break p;
        }
        assert!(Instant::now() < end, "no line was opened");
        std::thread::sleep(Duration::from_millis(5));
    };
    let t = Instant::now();
    let ms = |t: Instant| t.elapsed().as_millis() as u32;
    let l = there.open(9, false, ms(t));
    change(there.house());
    there.touched(ms(t));
    while Instant::now() < end {
        while let Some(m) = pipe.0.lock().unwrap().0.pop_front() {
            there.input(l, &m, ms(t));
        }
        while let Some(m) = there.out(l, ms(t)) {
            pipe.0.lock().unwrap().1.push_back(m);
        }
        if what(&there.house().list()) && there.state(l, ms(t)).same {
            break;
        }
        std::thread::sleep(Duration::from_millis(5));
    }
    there.house().list()
}

#[test]
fn the_hidfi_learns_each_change_and_a_name_given_there_comes_back() {
    let (d, f) = (dir(), Fake::default());
    f.hidfi(d.path(), 100);
    f.1 .0.lock().unwrap().takes_line = true;
    let app = App::on(d.path(), &f);
    join(&app, 100, false).unwrap();
    let mut there =
        Home::new(House::read(&std::fs::read(d.path().join("home.key")).unwrap()).unwrap());
    f.plug(1, &mini(1));
    app.until("new", |v| is(v, 1) == Some(OnCable::New));
    app.set_up(1, "Hall", false).unwrap();
    let l = other_end(&f, &mut there, |_| (), |l| l["nodes"][0]["name"] == "Hall");
    assert_eq!(l["nodes"][0]["name"], "Hall");
    // Renamed on the dashboard: here too, and on the disk
    other_end(
        &f,
        &mut there,
        |h| h.rename(1, "Entrance", "Below").unwrap(),
        |_| true,
    );
    app.until("the name from the dashboard", |v| {
        v.list["nodes"][0]["name"] == "Entrance"
    });
    std::thread::sleep(Duration::from_millis(200));
    assert_eq!(
        House::read(&std::fs::read(d.path().join("home.key")).unwrap())
            .unwrap()
            .list()["nodes"][0]["name"],
        "Entrance"
    );
}

#[test]
fn a_broken_line_is_opened_again_and_not_at_once() {
    let (d, f) = (dir(), Fake::default());
    f.hidfi(d.path(), 100);
    let app = App::on(d.path(), &f);
    join(&app, 100, false).unwrap();
    std::thread::sleep(Duration::from_millis(2500));
    let n = f.1 .0.lock().unwrap().lines;
    assert!(
        (1..=2).contains(&n),
        "tried {n} times in 2.5 s: a HID-Fi that is off is not hammered"
    );
    f.1 .0.lock().unwrap().takes_line = true;
    let end = Instant::now() + Duration::from_secs(8);
    while f.1 .0.lock().unwrap().pipe.is_none() {
        assert!(Instant::now() < end, "never opened again");
        std::thread::sleep(Duration::from_millis(20));
    }
    assert!(!app.view().damaged && app.view().home);
}

#[test]
fn a_line_over_tcp_carries_whole_messages_and_refuses_nonsense() {
    use line::Wire;
    use std::io::{Read, Write};
    let Ok(door) = std::net::TcpListener::bind("127.0.0.1:8786") else {
        eprintln!("port 8786 is in use on this computer: not tested");
        return;
    };
    let mut a = line::Tcp::to("http://127.0.0.1:8080/").unwrap();
    let (mut b, _) = door.accept().unwrap();
    // D-65: 64 small packets at once stopped a HID-Fi's WiFi for up to 80 s. What there is to say goes out together
    b.set_nonblocking(true).unwrap();
    for _ in 0..200 {
        a.send(&[7; 58]).unwrap();
    }
    std::thread::sleep(Duration::from_millis(50));
    let mut many = vec![0; 60_000];
    assert!(b.read(&mut many).is_err(), "nothing leaves by itself");
    a.flush().unwrap();
    std::thread::sleep(Duration::from_millis(50));
    assert_eq!(b.read(&mut many).unwrap(), 200 * 60, "all of it in one go");
    b.set_nonblocking(false).unwrap();
    a.send(&[1, 2, 3]).unwrap();
    a.flush().unwrap();
    let mut got = [0u8; 5];
    b.read_exact(&mut got).unwrap();
    assert_eq!(got, [3, 0, 1, 2, 3]);
    assert!(
        a.recv().unwrap().is_none(),
        "nothing there: it does not wait"
    );
    let next = |a: &mut line::Tcp| {
        let end = Instant::now() + Duration::from_secs(3);
        loop {
            match a.recv() {
                Ok(None) if Instant::now() < end => std::thread::sleep(Duration::from_millis(2)),
                r => return r,
            }
        }
    };
    b.write_all(&[2, 0, 7]).unwrap(); // in two pieces, the next one with it
    b.write_all(&[8, 1, 0, 9]).unwrap();
    assert_eq!(next(&mut a).unwrap(), Some(vec![7, 8]));
    assert_eq!(next(&mut a).unwrap(), Some(vec![9]));
    b.write_all(&[0xFF, 0xFF]).unwrap();
    assert!(next(&mut a).is_err(), "no message is that long");
}

#[cfg(unix)]
mod talks;

// ---- what is said at a Mini (ear.rs) ----
struct Says(&'static str);
impl hidfi_mini::judge::Engine for Says {
    fn spoken(&mut self, x: &[f32]) -> Vec<(f32, f32)> {
        vec![(0.0, (x.len() as f32 / 16_000.0 - 3.5).max(0.1))]
    }
    fn write(&mut self, _: &[f32], _: &[String]) -> Vec<hidfi_mini::judge::Word> {
        hidfi_mini::judge::Word::all(self.0)
    }
}
fn light(orders: &[ear::Order]) -> Vec<(i32, i32)> {
    orders.iter().map(|o| (o.node, o.value)).collect()
}
/// A home with the Mini "Hall Mini" in the Hall, and one call of 6 s of sound.
fn said(words: &'static str) -> ear::Heard {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    let app = App::on(d.path(), &f);
    f.plug(1, &mini(1));
    app.until("new", |v| is(v, 1) == Some(OnCable::New));
    app.set_up(1, "Hall Mini", false).unwrap();
    app.w.quit();
    let e = ear::Ear::start(Box::new(move || Some(Box::new(Says(words)))));
    let at = (0, 1, 77);
    e.tx.send(ear::In::Home(zeroize::Zeroizing::new(
        std::fs::read(d.path().join("home.key")).unwrap(),
    )))
    .unwrap();
    e.tx.send(ear::In::Open { at, word: 50 }).unwrap();
    for place in 0..300 {
        e.tx.send(ear::In::Sound {
            at,
            place,
            pcm: (place % 9 != 0).then(|| vec![100; 320]),
        })
        .unwrap();
    }
    // A piece of a call nobody opened changes nothing
    e.tx.send(ear::In::Sound {
        at: (0, 1, 78),
        place: 9,
        pcm: None,
    })
    .unwrap();
    e.rx.recv_timeout(Duration::from_secs(12)).expect("it ends")
}

#[test]
fn a_sentence_at_a_mini_becomes_its_orders() {
    match said("Hi ESP, turn on the light.") {
        ear::Heard::Orders((0, 1, 77), o) => assert_eq!(light(&o), vec![(1, 100)]),
        o => panic!("{o:?}"),
    }
    match said("Hi ESP, turn on the light if it rains.") {
        ear::Heard::Orders(_, o) => assert!(o.is_empty(), "not a plain order: nothing is done"),
        o => panic!("{o:?}"),
    }
    assert_eq!(
        said("High season is over."),
        ear::Heard::Nothing((0, 1, 77))
    );
}

#[test]
fn half_a_sentence_is_never_done() {
    let set = serde_json::json!({"is": "set", "node": 1, "thing": 2, "value": 3});
    let one = ear::Order {
        node: 1,
        thing: 2,
        value: 3,
        yes: false,
    };
    assert_eq!(
        ear::orders(&[set.clone(), set.clone()], false),
        vec![one, one]
    );
    for other in [
        "confirm", "never", "unknown", "which", "later", "range", "read",
    ] {
        assert!(
            ear::orders(
                &[
                    set.clone(),
                    serde_json::json!({"is": other, "node": 1, "thing": 2, "value": 3})
                ],
                false
            )
            .is_empty(),
            "{other}"
        );
    }
    assert!(
        ear::orders(&[serde_json::json!({"is": "set", "node": 1})], false).is_empty(),
        "incomplete"
    );
    assert!(ear::orders(&[], false).is_empty());
}

#[test]
fn without_a_speech_model_a_call_is_let_go_at_once() {
    let e = ear::Ear::start(Box::new(|| None));
    e.tx.send(ear::In::Open {
        at: (0, 1, 7),
        word: 50,
    })
    .unwrap();
    assert_eq!(
        e.rx.recv_timeout(Duration::from_secs(2)),
        Ok(ear::Heard::Nothing((0, 1, 7)))
    );
}

/// Two Minis in one room (D-80). Each voice is a tone that gets louder and softer; the high one is written down as `.1`, the low one as `.0`.
struct Tones(&'static str, &'static str);
impl hidfi_mini::judge::Engine for Tones {
    fn spoken(&mut self, x: &[f32]) -> Vec<(f32, f32)> {
        let end = x.iter().rposition(|v| v.abs() > 0.05).unwrap_or(0);
        vec![(0.2, end as f32 / 16e3)]
    }
    fn write(&mut self, x: &[f32], _: &[String]) -> Vec<hidfi_mini::judge::Word> {
        let turns = x
            .windows(2)
            .filter(|w| w[0].signum() != w[1].signum())
            .count();
        let high = turns as f32 / (x.len() as f32 / 16e3) > 900.0;
        let t = format!("Hi ESP, {}", if high { self.1 } else { self.0 });
        hidfi_mini::judge::Word::all(&t)
    }
}
/// How loud a syllable is, 0 to 1: by chance, the same each time (splitmix64).
fn syllable(n: usize) -> f32 {
    let mut z = (n as u64 + 1).wrapping_mul(0x9E37_79B9_7F4A_7C15);
    z = (z ^ (z >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
    z = (z ^ (z >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
    ((z ^ (z >> 31)) >> 40) as f32 / (1u64 << 24) as f32
}
/// What becomes of two calls, `apart` pieces of 20 ms one after the other, with the same rhythm or another.
fn two_minis(low: &'static str, high: &'static str, same: bool, apart: u16) -> Vec<ear::Heard> {
    let e = ear::Ear::start(Box::new(move || Some(Box::new(Tones(low, high)))));
    let (a, b) = ((0, 1, 7), (0, 2, 9));
    let sound = |at, tone: f32, step: usize| {
        for place in 0..260u16 {
            let i = place as usize;
            let loud = if (50..180).contains(&i) {
                600.0 + 6000.0 * syllable(i / 4 + 1000 * step)
            } else {
                2.0
            };
            let of = |k| ((i * 320 + k) as f32 * tone * std::f32::consts::TAU / 16e3).sin();
            let pcm = Some((0..320).map(|k| (loud * of(k)) as i16).collect());
            e.tx.send(ear::In::Sound { at, place, pcm }).unwrap();
        }
    };
    e.tx.send(ear::In::Open { at: a, word: 70 }).unwrap();
    std::thread::sleep(Duration::from_millis(20 * apart as u64));
    e.tx.send(ear::In::Open { at: b, word: 70 }).unwrap();
    sound(a, 200.0, 1);
    sound(b, 1000.0, if same { 1 } else { 3 });
    let mut out: Vec<_> = (0..2)
        .map(|_| {
            e.rx.recv_timeout(Duration::from_secs(20))
                .expect("both end")
        })
        .collect();
    out.sort_by_key(|h| format!("{h:?}"));
    out
}
#[test]
fn one_voice_at_two_minis_is_one_request_and_two_voices_are_two() {
    use ear::Heard::*;
    let n = |h: &[ear::Heard]| {
        let tasks = h.iter().filter(|x| matches!(x, Task(..))).count();
        (tasks, h.iter().filter(|x| matches!(x, Twin(..))).count())
    };
    let r = two_minis("open Chrome", "open Chrome", true, 0);
    assert_eq!(n(&r), (1, 1), "{r:?}");
    let r = two_minis("open Chrome", "open crumb", true, 2);
    assert_eq!(n(&r), (1, 1), "misheard at one of them: {r:?}");
    let r = two_minis("open Chrome", "how late is it", false, 0);
    assert_eq!(n(&r), (2, 0), "two people at once: {r:?}");
    // The one Mini did not understand it: then the other one does it
    let r = two_minis("", "open Chrome", true, 0);
    assert_eq!(n(&r), (1, 0), "{r:?}");
    // Two people a moment after one another
    let r = two_minis("open Chrome", "how late is it", false, 35);
    assert_eq!(n(&r), (2, 0), "{r:?}");
}
#[test]
fn the_programs_of_this_computer_are_named_as_people_say_them() {
    let d = dir();
    for n in [
        "Visual Studio Code.app",
        "zoom.us.app",
        "Notes.app",
        "A Very Long Name Here.app",
        "readme.txt",
        "VLC.app",
    ] {
        std::fs::create_dir(d.path().join(n)).unwrap();
    }
    assert_eq!(
        ear::programs(d.path()),
        ["Notes", "VLC", "Visual Studio Code"]
    );
    assert!(ear::programs(&d.path().join("none")).is_empty());
}
#[test]
fn a_lamp_that_is_not_there_is_no_work_for_the_computer() {
    let at = (0, 1, 7);
    let no = [serde_json::json!({"is": "unknown"})];
    for t in [
        "turn on the kitchen light",
        "Please switch off the fan.",
        "close the curtains",
    ] {
        assert_eq!(
            ear::meant(at, t, &no, None),
            ear::Heard::Orders(at, vec![]),
            "{t}"
        );
    }
    for t in [
        "open Chrome",
        "turn on the light app",
        "close this window",
        "play some music",
        "open the lamp page",
    ] {
        assert!(
            matches!(ear::meant(at, t, &no, None), ear::Heard::Task(..)),
            "{t}"
        );
    }
}

#[test]
fn what_is_the_homes_and_what_is_the_computers() {
    let at = (0, 1, 7);
    let is = |k: &str| serde_json::json!({"is": k, "node": 1, "thing": 2, "value": 3});
    let task = |t: &str, a: &[Value]| matches!(ear::meant(at, t, a, None), ear::Heard::Task(..));
    assert!(task("open the calculator", &[is("unknown")]) && task("how much space is left", &[]));
    for k in ["confirm", "never", "which", "later", "range", "read"] {
        assert_eq!(
            ear::meant(at, "open the front door", &[is(k)], None),
            ear::Heard::Orders(at, vec![]),
            "{k}: the home's, and not done"
        );
        assert!(
            !task(
                "open the front door and the calculator",
                &[is(k), is("unknown")]
            ),
            "half of it is the home's"
        );
    }
    assert!(
        !task("", &[]) && ear::short("calculator") && !ear::short("open it"),
        "one word is no request: only an answer, when something is asked (talks.rs)"
    );
    for t in ["Stop.", "stop it!", "Cancel that", "Never mind."] {
        assert_eq!(
            ear::meant(at, t, &[is("unknown")], None),
            ear::Heard::Stop(at),
            "{t}"
        );
    }
    assert!(
        task("stop the music", &[is("unknown")]),
        "that is a request"
    );
}

struct Deaf;
impl line::Tasks for Deaf {
    fn begin(&self, _: &str, _: &str) -> Option<u32> {
        None
    }
    fn how(&self, _: &str, _: u32) -> hidfi_stream::task::How {
        hidfi_stream::task::How::Over
    }
    fn stop(&self, _: &str) -> bool {
        false
    }
}
#[test]
fn tasks_for_the_computer_are_off_until_a_person_allows_them() {
    assert_eq!(
        parse_msg(r#"mini:{"op":"tasks","on":true}"#),
        Some(Do::Tasks { on: true })
    );
    assert_eq!(parse_msg(r#"mini:{"op":"tasks","on":"yes"}"#), None);
    let d = dir();
    with_home(d.path());
    let start = |ready: bool| {
        let v = Arc::new(Mutex::new(Arc::new(MinisView::default())));
        let e = Engines {
            ready: Box::new(move || ready),
            make: Box::new(|| None),
            tasks: Arc::new(Deaf),
        };
        let f = Fake::default();
        let w = Worker::start(
            Store::open(d.path().to_path_buf()).unwrap(),
            Box::new(f.clone()),
            Box::new(f.net()),
            Some(e),
            v.clone(),
            || (),
        );
        App {
            w,
            v,
            changes: Default::default(),
        }
    };
    let app = start(false);
    app.until("the home", |v| v.home);
    assert_eq!(app.view().tasks, None, "no speech model: nothing to switch");
    assert!(app.act(Do::Tasks { on: true }).is_err());
    app.w.quit();
    let app = start(true);
    app.until("off at first", |v| v.tasks == Some(false));
    app.act(Do::Tasks { on: true }).unwrap();
    assert_eq!(app.view().tasks, Some(true));
    app.w.quit();
    let app = start(true);
    app.until("still on after a new start", |v| v.tasks == Some(true));
    app.act(Do::Tasks { on: false }).unwrap();
    app.act(Do::Tasks { on: false }).unwrap();
    app.w.quit();
    start(true).until("and off again", |v| v.tasks == Some(false));
}

/// A speech model that hears `0` and then silence for as long as the sound goes on.
struct Short(&'static str);
impl hidfi_mini::judge::Engine for Short {
    fn spoken(&mut self, _: &[f32]) -> Vec<(f32, f32)> {
        vec![(0.0, 1.6)]
    }
    fn write(&mut self, _: &[f32], _: &[String]) -> Vec<hidfi_mini::judge::Word> {
        hidfi_mini::judge::Word::all(self.0)
    }
}
#[test]
fn a_one_word_answer_is_quick_and_only_when_something_is_asked() {
    // -> after how many seconds of sound it was over
    let over = |asks: bool| {
        let e = ear::Ear::start(Box::new(|| Some(Box::new(Short("Hi ESP, documents.")))));
        let at = (0, 1, 7);
        e.tx.send(ear::In::Asks(asks)).unwrap();
        e.tx.send(ear::In::Open { at, word: 50 }).unwrap();
        for place in 0..400u16 {
            e.tx.send(ear::In::Sound {
                at,
                place,
                pcm: Some(vec![100; 320]),
            })
            .unwrap();
            std::thread::sleep(Duration::from_millis(4));
            if e.rx.try_recv().is_ok() {
                return place as f32 * 0.02;
            }
        }
        9.0
    };
    let (quick, slow) = (over(true), over(false));
    assert!(quick < 3.4, "{quick} s");
    assert!(
        slow > 4.2,
        "nothing asks: it may be the beginning of a sentence: {slow} s"
    );
}
#[test]
fn stop_is_quick_and_half_an_order_has_time() {
    let (set, no) = (
        serde_json::json!({"is": "set"}),
        serde_json::json!({"is": "unknown"}),
    );
    for (t, a, want) in [
        ("Stop.", &no, 0.8),
        ("turn on the light", &set, 0.8),
        ("set the bedroom", &no, 3.0),
        ("turn on", &no, 3.0),
        ("open the", &no, 3.0),
        ("open", &no, 3.0),
        ("open the calculator", &no, 1.5),
        ("how much space is left on", &no, 1.5),
        ("set it to twenty", &set, 1.4),
    ] {
        assert_eq!(ear::patience(t, std::slice::from_ref(a)), want, "{t}");
    }
}

#[test]
fn a_microphone_is_switched_only_where_there_is_one_and_somebody_to_tell_it() {
    assert_eq!(
        parse_msg(r#"mini:{"op":"mic","node":2,"on":false}"#),
        Some(Do::Mic { node: 2, on: false })
    );
    assert_eq!(parse_msg(r#"mini:{"op":"mic","node":2}"#), None);
    let (d, f) = (dir(), Fake::default());
    let app = App::on(d.path(), &f);
    assert!(app
        .act(Do::Mic { node: 1, on: true })
        .unwrap_err()
        .contains("no home"));
    app.w.quit();
    with_home(d.path());
    let app = App::on(d.path(), &f);
    f.plug(1, &mini(1));
    app.until("new", |v| is(v, 1) == Some(OnCable::New));
    app.set_up(1, "Hall", false).unwrap();
    assert!(app
        .act(Do::Mic { node: 9, on: false })
        .unwrap_err()
        .contains("no microphone"));
    let e = app.act(Do::Mic { node: 1, on: false }).unwrap_err();
    assert!(
        e.contains("no microphone that can be switched") || e.contains("No HID-Fi"),
        "{e}"
    );
}

/// The program's files as mini/build.sh makes them, small.
fn program() -> Program {
    fn image(len: usize) -> Vec<u8> {
        use sha2::{Digest, Sha256};
        let mut v = vec![0u8; 24];
        (v[0], v[1], v[12], v[23]) = (0xE9, 1, 5, 1);
        v.extend([0, 0, 0, 0]);
        v.extend((len as u32).to_le_bytes());
        v.extend(vec![7; len]);
        while v.len() % 16 != 15 {
            v.push(0);
        }
        v.push(0);
        let h = Sha256::digest(&v);
        v.extend(h);
        v
    }
    let mut table = vec![];
    for (kind, sub, at, size) in [
        (1u8, 2u8, 0x9000u32, 0x5000u32),
        (1, 0, 0xE000, 0x2000),
        (0, 16, 0x1_0000, 0x14_0000),
        (0, 17, 0x15_0000, 0x14_0000),
        (1, 130, 0x29_0000, 0x16_0000),
    ] {
        table.extend([0xAA, 0x50, kind, sub]);
        table.extend(at.to_le_bytes());
        table.extend(size.to_le_bytes());
        table.extend([b'x'; 16]);
        table.extend([0; 4]);
    }
    table.resize(0xC00, 0xFF);
    let keep = |v: Vec<u8>| -> &'static [u8] { Box::leak(v.into_boxed_slice()) };
    Program {
        version: "1.0",
        sheet: None,
        news: "",
        model: None,
        parts: hidfi_flash::mini::Parts {
            boot: keep(image(3000)),
            table: keep(table),
            choice: keep(vec![1; 0x2000]),
            app: keep(image(30_000)),
            ear: keep(vec![9; 9000]),
        },
    }
}
impl Fake {
    fn new_chip(&self, no: u8, chip_id: u32) -> NewChip {
        let mut s = hidfi_flash::sim::Sim::new(
            vec![0; hidfi_flash::sim::FLASH],
            std::array::from_fn(|i| no + i as u8),
        );
        s.jtag = true;
        s.faults.chip_id = Some(chip_id);
        let s = Arc::new(Mutex::new(s));
        self.3.lock().unwrap().insert(mac(no), s.clone());
        self.plug(no, &mini(no));
        s
    }
}
fn cable(v: &MinisView, no: u8) -> Option<Cable> {
    v.cables.iter().find(|c| c.mac == mac(no)).cloned()
}

#[test]
fn two_new_chips_become_minis_at_once_and_a_wrong_one_is_left_as_it_is() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    *f.2.lock().unwrap() = Some(program());
    f.new_chip(10, 5);
    f.new_chip(30, 5);
    let s3 = f.new_chip(50, 9);
    let app = App::on(d.path(), &f);
    app.until("all three offered", |v| {
        v.cables.iter().filter(|c| c.is == OnCable::Else).count() == 3
    });
    for no in [10, 30, 50] {
        app.act(Do::Make {
            mac: mac(no),
            keep: false,
        })
        .unwrap();
    }
    assert!(
        app.act(Do::Make {
            mac: mac(10),
            keep: false
        })
        .is_err()
            || cable(&app.view(), 10).unwrap().is == OnCable::New,
        "not twice at once"
    );
    let v = app.until("two are Minis now", |v| {
        is(v, 10) == Some(OnCable::New) && is(v, 30) == Some(OnCable::New)
    });
    assert_eq!(
        cable(&v, 10).unwrap().version.as_deref(),
        Some("0.9"),
        "it says its version itself"
    );
    let v = app.until("the third says why not", |v| {
        cable(v, 50).is_some_and(|c| c.note.is_some())
    });
    let c = cable(&v, 50).unwrap();
    assert!(c.note.unwrap().1.contains("ESP32-S3") && !c.busy && c.making.is_none());
    assert_eq!(s3.lock().unwrap().written_total(), 0);
    app.set_up(10, "Hall", false).unwrap();
    f.new_chip(90, 5);
    app.until("offered", |v| is(v, 90) == Some(OnCable::Else));
    app.act(Do::Make {
        mac: mac(90),
        keep: false,
    })
    .unwrap();
    assert!(
        app.set_up(90, "Too early", false).is_err(),
        "while its program is being written"
    );
}

#[test]
fn a_new_chip_that_is_pulled_out_says_so_and_works_the_next_time() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    *f.2.lock().unwrap() = Some(program());
    let chip = f.new_chip(10, 5);
    chip.lock().unwrap().faults.power_cut_after_bytes = Some(20_000);
    let app = App::on(d.path(), &f);
    app.until("offered", |v| is(v, 10) == Some(OnCable::Else));
    app.act(Do::Make {
        mac: mac(10),
        keep: false,
    })
    .unwrap();
    app.until("said", |v| {
        cable(v, 10).is_some_and(|c| c.note.is_some() && !c.busy)
    });
    chip.lock().unwrap().reconnect();
    app.act(Do::Make {
        mac: mac(10),
        keep: false,
    })
    .unwrap();
    app.until("a Mini", |v| is(v, 10) == Some(OnCable::New));
}

#[test]
fn a_board_is_offered_only_with_the_program_and_never_again_after_a_no() {
    let (d, f) = (dir(), Fake::default());
    f.new_chip(10, 5);
    let app = App::on(d.path(), &f);
    std::thread::sleep(LOOK + TURN * 2);
    assert!(
        app.view().cables.is_empty(),
        "this app has no program: nothing to offer"
    );
    assert!(app
        .act(Do::Make {
            mac: mac(10),
            keep: false
        })
        .is_err());
    *f.2.lock().unwrap() = Some(program());
    app.until("offered", |v| is(v, 10) == Some(OnCable::Else));
    app.act(Do::NotThis { mac: mac(10) }).unwrap();
    app.until("gone", |v| v.cables.is_empty());
    app.w.quit();
    let app = App::on(d.path(), &f);
    std::thread::sleep(LOOK + TURN * 2);
    assert!(app.view().cables.is_empty(), "also after a new start");
}

#[test]
fn versions_are_compared_as_numbers() {
    for (new, has, want) in [
        ("0.10", "0.9", true),
        ("1.0", "0.9.9", true),
        ("0.1", "0.1", false),
        ("0.1", "0.2", false),
        ("0.1.1", "0.1", true),
        ("x", "0.1", false),
        ("0.2", "", false),
    ] {
        assert_eq!(newer(new, has), want, "{new} {has}");
    }
}

#[test]
fn what_wants_a_yes_is_done_only_with_one() {
    let at = (0, 1, 7);
    let act = |k: &str| serde_json::json!({"is": k, "node": 1, "thing": 6, "value": 1});
    let pump = ear::Order {
        node: 1,
        thing: 6,
        value: 1,
        yes: true,
    };
    let meant = |a: &[Value], y| ear::meant(at, "turn on the water pump", a, y);
    assert_eq!(
        meant(&[act("confirm")], Some(true)),
        ear::Heard::Orders(at, vec![pump])
    );
    assert_eq!(
        meant(&[act("confirm")], Some(false)),
        ear::Heard::Refused(at)
    );
    assert_eq!(
        meant(&[act("confirm")], None),
        ear::Heard::Orders(at, vec![]),
        "nobody asked: nothing is done"
    );
    assert_eq!(
        meant(&[act("set"), act("confirm")], Some(true)),
        ear::Heard::Orders(at, vec![ear::Order { yes: false, ..pump }, pump]),
        "only what was asked about counts as asked"
    );
    assert_eq!(
        meant(&[act("never")], Some(true)),
        ear::Heard::Orders(at, vec![]),
        "a yes opens no door"
    );
}

#[test]
fn a_version_is_the_number_the_minis_say() {
    let p = |version| Program {
        version,
        ..program()
    };
    assert_eq!(
        (
            p("0.1.0").number(),
            p("0.1").number(),
            p("1.2.3").number(),
            p("x").number()
        ),
        (0x100, 0x100, 0x1_0203, 0)
    );
}

#[test]
fn an_update_for_all_needs_a_signed_program_and_a_hidfi_in_reach() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    let app = App::on(d.path(), &f);
    assert!(
        app.act(Do::UpdateAll { on: true })
            .unwrap_err()
            .contains("no program"),
        "this app has none"
    );
    *f.2.lock().unwrap() = Some(program());
    assert!(
        app.act(Do::UpdateAll { on: true })
            .unwrap_err()
            .contains("no program"),
        "not signed: only over the cable"
    );
    *f.2.lock().unwrap() = Some(Program {
        sheet: Some(&[0; 112]),
        ..program()
    });
    assert!(app
        .act(Do::UpdateAll { on: true })
        .unwrap_err()
        .contains("No HID-Fi"));
    assert_eq!(app.view().update, None);
}

#[test]
fn a_home_is_saved_and_opened_on_another_computer() {
    let (a, b, f) = (dir(), dir(), Fake::default());
    with_home(a.path());
    let one = App::on(a.path(), &f);
    f.plug(1, &mini(1));
    one.until("new", |v| is(v, 1) == Some(OnCable::New));
    one.set_up(1, "Hall", false).unwrap();
    *f.4.lock().unwrap() = Some(a.path().to_path_buf());
    one.act(Do::SaveHome).unwrap();
    let (path, code) = one.view().saved.clone().unwrap();
    one.act(Do::SaveHome).unwrap();
    assert_ne!(
        one.view().saved.clone().unwrap().0,
        path,
        "never over an older one"
    );
    one.act(Do::HideCode).unwrap();
    assert_eq!(one.view().saved, None);
    let file = std::fs::read(&path).unwrap();
    let open = |app: &App, code: &str, replace| {
        app.act(Do::OpenHome {
            file: file.clone(),
            code: code.into(),
            replace,
        })
    };
    let two = App::on(b.path(), &f);
    assert!(two.act(Do::SaveHome).is_err(), "there is none yet");
    assert!(open(&two, "0000-0000-0000-0000-0000", false)
        .unwrap_err()
        .contains("does not belong"));
    assert!(two.view().not_opened.is_some() && !two.view().home);
    open(&two, &code.to_lowercase(), false).unwrap();
    let v = two.until("the same home, and its Mini", |v| {
        v.home && is(v, 1) == Some(OnCable::Ours(1))
    });
    assert_eq!(
        (&v.list["nodes"][0]["name"], &v.not_opened),
        (&"Hall".into(), &None)
    );
    let me = |d: &Folder| Store::open(d.path().to_path_buf()).unwrap().mini_me();
    assert_eq!(me(&a), 8);
    assert!((9..=15).contains(&me(&b)), "a number of its own");
    // It has one now: the next one only with a yes
    assert_eq!(open(&two, &code, false), Err(REPLACES.into()));
    open(&two, &code, true).unwrap();
    two.w.quit();
    App::on(b.path(), &f).until("also after a new start", |v| v.home);
    for _ in 0..200 {
        let n = line::another(9);
        assert!((9..=15).contains(&n) && n != 9);
    }
}

#[test]
fn only_a_home_may_be_a_long_message() {
    use base64::Engine as _;
    let file = base64::engine::general_purpose::STANDARD.encode(vec![7u8; 60_000]);
    let m = format!(r#"mini:{{"op":"open_home","file":"{file}","code":"x","replace":false}}"#);
    assert!(matches!(parse_msg(&m), Some(Do::OpenHome { file, .. }) if file.len() == 60_000));
    assert_eq!(parse_msg(&m.replace("open_home", "save_home")), None);
}

#[test]
fn a_hidfi_at_another_address_has_its_line_at_once() {
    let (d, f) = (dir(), Fake::default());
    f.hidfi(d.path(), 100);
    f.1 .0.lock().unwrap().takes_line = true;
    let app = App::on(d.path(), &f);
    join(&app, 100, false).unwrap();
    let wait = |n: usize| {
        let end = Instant::now() + Duration::from_secs(3);
        while f.1 .0.lock().unwrap().went.len() < n {
            assert!(Instant::now() < end, "no line number {n}");
            std::thread::sleep(Duration::from_millis(10));
        }
    };
    wait(1);
    f.1 .0.lock().unwrap().at = 7;
    wait(2);
    std::thread::sleep(Duration::from_millis(600));
    let went = f.1 .0.lock().unwrap().went.clone();
    assert_eq!(went.len(), 2, "one line, and one after the move: {went:?}");
    assert!(went[0].ends_with("@0") && went[1].ends_with("@7"));
}

#[test]
fn a_request_for_another_computer_is_passed_on_and_a_busy_one_keeps_it() {
    assert_eq!(
        [
            line::taken(true, true),
            line::taken(false, true),
            line::taken(false, false)
        ],
        [0, 1, 3]
    );
}

#[test]
fn a_lost_hidfi_new_keys_and_the_same_names() {
    assert_eq!(
        parse_msg(r#"mini:{"op":"renew_home"}"#),
        None,
        "only after a yes"
    );
    let go = parse_msg(r#"mini:{"op":"renew_home","yes":true}"#).unwrap();
    let (d, f) = (dir(), Fake::default());
    f.hidfi(d.path(), 100);
    let app = App::on(d.path(), &f);
    assert!(app.act(Do::RenewHome).is_err(), "there is none yet");
    join(&app, 100, false).unwrap();
    f.plug(1, &mini(1));
    app.until("new", |v| is(v, 1) == Some(OnCable::New));
    app.set_up(1, "Hall", false).unwrap();
    let key = |f: &str| std::fs::read(d.path().join(f)).unwrap()[..40].to_vec();
    let before = key("home.key");
    app.act(go).unwrap();
    assert_ne!(key("home.key"), before);
    assert_eq!(
        key("home.before.key"),
        key("home.key"),
        "the lost key is in no copy"
    );
    let v = app.until("this Mini has an old key", |v| {
        is(v, 1) == Some(OnCable::Others)
    });
    let n = &v.list["nodes"][0];
    assert_eq!((&n["name"], &n["old"]), (&"Hall".into(), &true.into()));
    assert!(cores(&v).is_empty(), "no HID-Fi is trusted any more");
    // The one that is still here joins again, and the Mini gets its new key
    assert!(join(&app, 100, false).is_err(), "it asks first");
    join(&app, 100, true).unwrap();
    app.set_up(1, "Hall", true).unwrap();
    let v = app.until("ours again", |v| is(v, 1) == Some(OnCable::Ours(1)));
    assert!(v.list["nodes"][0].get("old").is_none());
}

#[test]
fn an_empty_chip_from_the_shop_can_become_a_mini_and_holds_nobody_up() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    f.0.lock().unwrap().empty.push(mac(2));
    *f.2.lock().unwrap() = Some(program());
    let app = App::on(d.path(), &f);
    f.plug(2, &Default::default());
    f.plug(1, &mini(1));
    app.until("the other one is asked all the same", |v| {
        is(v, 1) == Some(OnCable::New)
    });
    app.until(
        "no Mini that was unplugged: a board without a program",
        |v| is(v, 2) == Some(OnCable::Else),
    );
    app.set_up(1, "Hall", false).unwrap();
    f.pull(2);
    app.until("really gone", |v| is(v, 2).is_none());
}

/// It says "invalid header" for ever. One byte sent to it, and macOS did not close its cable any more (2027-01-01).
#[test]
fn an_empty_chip_that_says_so_is_offered_and_never_written_to() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    f.0.lock().unwrap().empty.push(mac(2));
    f.0.lock().unwrap().says_so.push(mac(2));
    *f.2.lock().unwrap() = Some(program());
    let app = App::on(d.path(), &f);
    f.plug(2, &Default::default());
    app.until("a board without a program", |v| {
        is(v, 2) == Some(OnCable::Else)
    });
    assert_eq!(f.0.lock().unwrap().written.get(&mac(2)), None);
}

#[test]
fn ten_on_a_hub_are_asked_together() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    // Boards that never say a word: asked one after the other, the Mini behind them would be known after 35 s
    for i in 0..10 {
        f.plug(100 + i * 10, &Arc::new(Mutex::new(None)));
    }
    f.plug(1, &mini(1));
    let t = Instant::now();
    let app = App::on(d.path(), &f);
    app.until("the Mini among them", |v| is(v, 1) == Some(OnCable::New));
    assert!(t.elapsed() < Duration::from_secs(3), "{:?}", t.elapsed());
    std::thread::sleep(LOOK + TURN);
    assert_eq!(f.0.lock().unwrap().opened.len(), 11);
    assert_eq!(app.view().cables.len(), 1, "the others are not shown");
}

#[test]
fn setting_up_can_be_cancelled_and_begun_again() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    let (m, spare) = (mini(1), mini(1));
    f.plug(1, &m);
    let app = App::on(d.path(), &f);
    app.until("new", |v| is(v, 1) == Some(OnCable::New));
    // It says nothing any more: without Cancel a person waits 12 s for that
    let was = m.lock().unwrap().take();
    let (tx, rx) = channel();
    let up = Do::SetUp {
        mac: mac(1),
        name: "Lamp".into(),
        room: "Hall".into(),
        yes: false,
    };
    app.w.act(up, move |r| tx.send(r).unwrap());
    app.until("being set up", |v| cable(v, 1).is_some_and(|c| c.busy));
    app.w.act(Do::Stop { mac: mac(9) }, |_| ()); // another one: nothing to do with it
    std::thread::sleep(Duration::from_millis(200));
    assert!(cable(&app.view(), 1).unwrap().busy);
    let t = Instant::now();
    app.w.act(Do::Stop { mac: mac(1) }, |_| ());
    assert_eq!(
        rx.recv_timeout(Duration::from_secs(2)).unwrap(),
        Err(STOPPED.into())
    );
    assert!(
        t.elapsed() < Duration::from_millis(500),
        "{:?}",
        t.elapsed()
    );
    let v = app.view();
    assert!(!cable(&v, 1).unwrap().busy && v.list["nodes"].as_array().unwrap().is_empty());
    *m.lock().unwrap() = was;
    f.pull(1);
    f.plug(1, &spare);
    drop(m);
    app.until("new again", |v| is(v, 1) == Some(OnCable::New));
    std::thread::sleep(LOOK + TURN);
    assert_eq!(
        app.set_up(1, "Lamp", false),
        Ok(()),
        "an old Cancel is not remembered"
    );
}

#[test]
fn a_program_that_is_being_written_can_be_cancelled() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    *f.2.lock().unwrap() = Some(program());
    f.new_chip(10, 5);
    let app = App::on(d.path(), &f);
    app.until("offered", |v| is(v, 10) == Some(OnCable::Else));
    let make = || Do::Make {
        mac: mac(10),
        keep: false,
    };
    app.act(make()).unwrap();
    app.act(Do::Stop { mac: mac(10) }).unwrap();
    let v = app.view();
    if is(&v, 10) == Some(OnCable::Else) {
        let c = cable(&v, 10).unwrap();
        assert!(!c.busy && c.making.is_none() && c.note.is_some());
        std::thread::sleep(Duration::from_millis(300));
        app.act(make()).unwrap();
    }
    app.until("a Mini after all", |v| is(v, 10) == Some(OnCable::New));
}

#[test]
fn which_one_is_this() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    *f.2.lock().unwrap() = Some(program());
    let (c3, s3) = (f.new_chip(10, 5), f.new_chip(50, 9));
    let app = App::on(d.path(), &f);
    app.until("both offered", |v| {
        v.cables.iter().filter(|c| c.is == OnCable::Else).count() == 2
    });
    let blink = |no, on| app.act(Do::Blink { mac: mac(no), on });
    blink(10, true).unwrap();
    app.until("it has blinked", |v| {
        cable(v, 10).is_some_and(|c| !c.blinking && !c.busy)
    });
    let on = hidfi_flash::proto::SafeWrite::C3LightOn.target().0;
    assert!(
        c3.lock()
            .unwrap()
            .reg_writes
            .iter()
            .filter(|w| w.0 == on)
            .count()
            >= 5
    );
    assert_eq!(
        c3.lock().unwrap().written_total(),
        0,
        "nothing on it was touched"
    );
    assert_eq!(cable(&app.view(), 10).unwrap().note, None);
    blink(50, true).unwrap();
    let v = app.until("the other chip says why not", |v| {
        cable(v, 50).is_some_and(|c| c.note.is_some())
    });
    assert!(cable(&v, 50).unwrap().note.unwrap().1.contains("ESP32-S3"));
    assert!(!s3.lock().unwrap().reg_writes.iter().any(|w| w.0 == on));
    // One that is nowhere: said, not silent
    let no = app.view().said.no;
    assert!(blink(77, true).unwrap_err().contains("cannot be reached"));
    app.until("said", |v| v.said.no == no + 1);
    assert_eq!(
        blink(77, false),
        Ok(()),
        "to stop what does not blink is no mistake"
    );
}

#[test]
fn a_board_that_was_hidden_can_be_shown_again() {
    let (d, f) = (dir(), Fake::default());
    *f.2.lock().unwrap() = Some(program());
    f.new_chip(10, 5);
    let app = App::on(d.path(), &f);
    app.until("offered", |v| is(v, 10) == Some(OnCable::Else));
    app.act(Do::NotThis { mac: mac(10) }).unwrap();
    app.until("hidden, and counted", |v| {
        v.cables.is_empty() && v.hidden == 1
    });
    app.act(Do::ShowHidden).unwrap();
    app.until("back", |v| {
        is(v, 10) == Some(OnCable::Else) && v.hidden == 0
    });
}

#[test]
fn the_page_may_ask_for_blink_cancel_and_the_hidden_ones() {
    let mac = "0A0B0C000001".to_string();
    for (j, d) in [
        (
            r#"{"op":"blink","mac":"0a0b0c000001","on":true}"#,
            Some(Do::Blink {
                mac: mac.clone(),
                on: true,
            }),
        ),
        (r#"{"op":"blink","mac":"0a0b0c000001"}"#, None),
        (r#"{"op":"blink","mac":"0a0b","on":true}"#, None),
        (
            r#"{"op":"stop","mac":"0A0B0C000001"}"#,
            Some(Do::Stop { mac }),
        ),
        (r#"{"op":"show_hidden"}"#, Some(Do::ShowHidden)),
    ] {
        assert_eq!(parse_msg(&format!("mini:{j}")), d, "{j}");
    }
}

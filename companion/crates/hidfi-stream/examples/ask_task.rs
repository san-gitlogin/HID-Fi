//! One request through the live session (src/task.rs) with the person's real Claude Code. Test tool only:
//!   cargo run -p hidfi-stream --example ask_task -- "how much free disk space do I have" ["and then?" ...]
//! ASK_KEEP=1: then has it remembered, and prints how long each try took.
//! Prints every event as JSON. Says no to everything that needs the person; ASK_YES=1: yes, to ordinary changes only.
use hidfi_stream::task::{hands, Event, Start, Task, Tell};
use std::sync::{mpsc::channel, Arc, Mutex};

struct Stderr;
impl log::Log for Stderr {
    fn enabled(&self, m: &log::Metadata) -> bool {
        m.level() <= log::Level::Info && m.target().starts_with("hidfi_stream")
    }
    fn log(&self, r: &log::Record) {
        if self.enabled(r.metadata()) {
            println!("      LOG {}", r.args());
        }
    }
    fn flush(&self) {}
}

fn main() {
    let _ = log::set_logger(&Stderr).map(|()| log::set_max_level(log::LevelFilter::Info));
    let a: Vec<String> = std::env::args().skip(1).collect();
    if a.first().is_some_and(|x| x == "--hands") {
        return hands();
    }
    let (tx, rx) = channel();
    let tx = Mutex::new(tx);
    let t0 = std::time::Instant::now();
    let Some(t) = Task::start(
        Start::here(),
        &a[0],
        Arc::new(move |e| {
            let _ = tx.lock().unwrap().send(e);
        }),
    ) else {
        return println!("{}", serde_json::json!(rx.recv().ok()));
    };
    let mut more = a[1..].iter();
    for e in rx {
        println!(
            "{:5.1}s {}",
            t0.elapsed().as_secs_f32(),
            serde_json::json!(e)
        );
        match e {
            Event::NeedAllow { id, once, what, .. } => {
                let yes = std::env::var_os("ASK_YES").is_some() && !once && what == "run";
                t.tell(Tell::Allow { id, yes })
            }
            Event::NeedAnswer { id, .. } => t.tell(Tell::Answer {
                id,
                text: "whatever you think is best".into(),
            }),
            Event::Said { .. } => match more.next() {
                Some(m) => t.tell(Tell::More { text: m.clone() }),
                None if std::env::var_os("ASK_KEEP").is_some() => t.tell(Tell::Remember),
                None => break,
            },
            Event::Recipe { .. } => break,
            Event::Ended { .. } => break,
            _ => {}
        }
    }
}

//! One request through the live session (src/task.rs) with the person's real Claude Code. Test tool only:
//!   cargo run -p hidfi-stream --example ask_task -- "how much free disk space do I have" ["and then?" ...]
//! Prints every event as JSON. Says no to everything that needs the person.
use hidfi_stream::task::{hands, Event, Start, Task, Tell};
use std::sync::{mpsc::channel, Arc, Mutex};

fn main() {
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
            Event::NeedAllow { id, .. } => t.tell(Tell::Allow { id, yes: false }),
            Event::NeedAnswer { id, .. } => t.tell(Tell::Answer {
                id,
                text: "whatever you think is best".into(),
            }),
            Event::Said { .. } => match more.next() {
                Some(m) => t.tell(Tell::More { text: m.clone() }),
                None => break,
            },
            Event::Ended { .. } => break,
            _ => {}
        }
    }
}

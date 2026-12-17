//! The voice path end to end on this computer (D-36): HTTPS, the page, a ticket, the model.
//! cargo run --release -p hidfi-companion --example voice_check -- <dir with models/ggml-base.en.bin>
//! Serves one port; prints it; a ticket "ok" is admitted (stands in for the board's).
use hidfi_stream::server::{Admit, Gate};
use std::net::TcpListener;
use std::sync::Arc;

struct Ok1;
impl Gate for Ok1 {
    fn admit_voice(&self, tn: &str, vn: &str, ticket: &[u8]) -> Admit {
        self.admit(tn, vn, ticket)
    }
    fn admit(&self, _tn: &str, _vn: &str, ticket: &[u8]) -> Admit {
        if ticket == b"ok" {
            Admit::Yes(1)
        } else {
            Admit::No
        }
    }
}

fn main() {
    let dir = std::path::PathBuf::from(std::env::args().nth(1).expect("dir"));
    let v = hidfi_companion::voice::setup(&dir, "Studio").expect("voice");
    let l = TcpListener::bind("127.0.0.1:0").unwrap();
    println!("port {}", l.local_addr().unwrap().port());
    let sessions = Arc::new(hidfi_stream::voice::Sessions::default());
    for s in l.incoming().flatten() {
        let (v, sessions) = (v.clone(), sessions.clone());
        std::thread::spawn(move || {
            let peer = s.peer_addr().unwrap();
            if let Err(e) = hidfi_stream::voice::serve(s, peer, &v, &Ok1, &sessions) {
                eprintln!("{peer}: {e}");
            }
        });
    }
}

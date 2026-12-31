//! What the window costs with many Minis: `window_bench 47 1000 5000 [out-dir]`. For each number: a copy of the state, the
//! model, its JSON, in ms (the median of nine); with a folder, the model is written there for the page's own measurement
//! (companion/tests/window_speed.py).
use hidfi_companion::service::{BoardState, View};
use hidfi_companion::window;
use serde_json::json;
use std::time::Instant;

fn many(n: usize) -> View {
    let mut v = window::samples::all()
        .into_iter()
        .map(|s| s.1)
        .find(|v| matches!(v.board, BoardState::Found { .. }))
        .expect("a state with a HID-Fi");
    let rooms = ["Kitchen", "Bedroom", "Living room", "Hall", "Garage"];
    let nodes: Vec<_> = (1..=n)
        .map(|i| {
            json!({"node": i, "mac": format!("588c81{i:06x}"), "name": format!("Mini {i}"), "room": rooms[i % 5], "things": [
                {"no": 0, "kind": "light", "name": "Light", "set": true}, {"no": 1, "kind": "sign", "name": "Sign", "set": true},
                {"no": 2, "kind": "mic", "name": "Microphone", "set": true}, {"no": 3, "kind": "button", "name": "Button"}]})
        })
        .collect();
    let m = std::sync::Arc::make_mut(&mut v.minis);
    m.home = true;
    m.list = json!({"cores": [{"core": 0, "mac": "68ee8f000001"}], "nodes": nodes});
    m.there = (1..=n as i32)
        .map(|i| {
            let k = hidfi_companion::minis::line::Known {
                seen: if i % 9 == 0 {
                    hidfi_mini::home::Seen::Away
                } else {
                    hidfi_mini::home::Seen::There
                },
                mic: Some(i % 7 != 0),
                minutes: (i % 50) as u16,
                via: Some(0x68EE_8F00_0001),
                version: Some(0x010000),
            };
            (i, k)
        })
        .collect();
    v
}
fn median(mut f: impl FnMut()) -> f64 {
    let mut t: Vec<f64> = (0..9)
        .map(|_| {
            let s = Instant::now();
            f();
            s.elapsed().as_secs_f64() * 1000.0
        })
        .collect();
    t.sort_by(f64::total_cmp);
    t[4]
}
fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let dir = args.iter().find(|a| a.parse::<usize>().is_err());
    for n in args.iter().filter_map(|a| a.parse::<usize>().ok()) {
        let v = many(n);
        let copy = median(|| drop(std::hint::black_box(v.clone())));
        let model = median(|| drop(std::hint::black_box(window::model(&v))));
        let usual = median(|| {
            drop(std::hint::black_box(
                window::model_without_minis(&v).json.to_string(),
            ))
        });
        let w = window::model(&v);
        let text = median(|| drop(std::hint::black_box(w.json.to_string())));
        println!("{n} Minis: copy {copy:.2} ms, model {model:.2} ms, text {text:.2} ms, {} KB; a change that is not about them {usual:.2} ms", w.json.to_string().len() / 1024);
        if let Some(d) = dir {
            std::fs::write(format!("{d}/{n}.json"), w.json.to_string()).expect("written");
        }
    }
}

//! Which of the OS's change notifications did the agent's own input cause?
//!
//! The agent knows when each input entered the computer (it sent it through the board); the
//! OS reports changes with their arrival time. An element that changes while no input is in
//! flight is "live" (a terminal scrolling, a clock) after `k` such changes, and is never blamed
//! on the agent again. Measured on a Mac (80 inputs, 2,546 notifications, 6% caused): 100%
//! precision and recall at windows up to 50 ms, with no baseline. Port of tools/agent/causal.py.

use std::collections::{HashMap, HashSet};

/// One input the agent sent: when it was sent and when the board said it was done (seconds).
#[derive(Clone, Copy, Debug)]
pub struct Input {
    pub sent: f64,
    pub done: f64,
}

/// One OS notification: arrival time and the element it came from.
#[derive(Clone, Debug)]
pub struct Event<K> {
    pub t: f64,
    pub key: K,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Label {
    Caused,
    Live,
    Background,
}

/// Labels decided as events arrive (only the past is used, as a running agent must).
/// Returns the labels and the live set at the end.
pub fn attribute_online<K: Clone + Eq + std::hash::Hash>(
    inputs: &[Input],
    events: &[Event<K>],
    window: f64,
    k: u32,
) -> (Vec<Label>, HashSet<K>) {
    let mut spans: Vec<(f64, f64)> = inputs.iter().map(|i| (i.sent, i.done + window)).collect();
    spans.sort_by(|a, b| a.0.total_cmp(&b.0));
    let (mut live, mut quiet, mut labels, mut j) =
        (HashSet::new(), HashMap::<K, u32>::new(), Vec::new(), 0usize);
    for e in events {
        while j < spans.len() && spans[j].1 < e.t {
            j += 1;
        }
        let inside = spans[j..spans.len().min(j + 3)]
            .iter()
            .any(|(a, b)| *a <= e.t && e.t <= *b);
        if live.contains(&e.key) {
            labels.push(Label::Live);
        } else if inside {
            labels.push(Label::Caused);
        } else {
            labels.push(Label::Background);
            let n = quiet.entry(e.key.clone()).or_insert(0);
            *n += 1;
            if *n >= k {
                live.insert(e.key.clone());
            }
        }
    }
    (labels, live)
}

#[cfg(test)]
mod tests {
    use super::*;

    const INPUTS: [Input; 2] = [
        Input {
            sent: 1.000,
            done: 1.045,
        },
        Input {
            sent: 3.000,
            done: 3.045,
        },
    ];

    #[test]
    fn online_learning_needs_no_baseline() {
        let mut ev: Vec<Event<&str>> = (0..40)
            .map(|i| Event {
                t: 0.1 * i as f64,
                key: "term",
            })
            .collect();
        ev.push(Event {
            t: 1.024,
            key: "doc",
        });
        ev.push(Event {
            t: 3.024,
            key: "doc",
        });
        ev.sort_by(|a, b| a.t.total_cmp(&b.t));
        let (labels, live) = attribute_online(&INPUTS, &ev, 0.05, 2);
        let doc: Vec<Label> = ev
            .iter()
            .zip(&labels)
            .filter(|(e, _)| e.key == "doc")
            .map(|(_, l)| *l)
            .collect();
        assert_eq!(doc, vec![Label::Caused, Label::Caused]);
        assert_eq!(live, HashSet::from(["term"]));
        assert!(ev
            .iter()
            .zip(&labels)
            .all(|(e, l)| !(e.key == "term" && e.t > 0.2 && *l == Label::Caused)));
    }

    #[test]
    fn outside_every_window_is_background() {
        let ev = vec![Event { t: 2.0, key: 7u32 }];
        assert_eq!(
            attribute_online(&INPUTS, &ev, 0.05, 2).0,
            vec![Label::Background]
        );
    }
}

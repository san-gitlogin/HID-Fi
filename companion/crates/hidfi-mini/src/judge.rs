//! What a computer does with the sound of one call (measured with E14, E21, E22 of the Mini project; the numbers are from there):
//! was that really a call, when is the person done, and did they say yes to a question. No clock, no thread and no speech
//! model of its own: [`Judge::step`] is told the time, and an [`Engine`] writes down and finds where somebody speaks.
use regex::Regex;
use std::sync::LazyLock;

pub const RATE: usize = 16_000;
/// Seconds of sound in one place of a call (sound.h: 20 ms).
const PLACE: f32 = 0.02;
/// From the end of the word: sure already? still not: it was no call.
const EARLY: f32 = 0.6;
const LATE: f32 = 1.5;
/// Seconds of silence: write it down; a whole request is over; at most, for somebody who pauses much; it is not whole yet; only
/// the call so far.
const LOOK: f32 = 0.35;
pub const QUIET: f32 = 0.8;
const SLOW: f32 = 2.0;
pub const OPEN: f32 = 3.0;
const WAIT: f32 = 6.0;
/// The longest request, and the longest call.
const LONG: f32 = 13.0;
const END: f32 = 14.0;
/// So long there is time to say yes. Anything but a clear yes is a no, and so is silence.
const ANSWER: f32 = 6.0;

/// The hint for the first look, and the other one: a speech model that hears nothing repeats its hint, so whatever stands in the
/// hint is heard again with another one. What was really said stays.
const HINT: &str =
    "Hi ESP, what time is it? Commands for a home: lights, curtains, temperature, kitchen.";
const OTHER: &str = "Hi ESP, close the door. Commands for a home: doors, music, camera, window.";

pub trait Engine {
    /// Where somebody speaks, in seconds.
    fn spoken(&mut self, pcm: &[f32]) -> Vec<(f32, f32)>;
    /// The words. `hint` may be empty.
    fn write(&mut self, pcm: &[f32], hint: &str) -> String;
}
/// What the home knows about a sentence.
pub trait Sense {
    /// The hint with the names of this home.
    fn names(&mut self) -> String;
    /// After how much silence this request is over: [`QUIET`] when it is whole, [`OPEN`] when not.
    fn ready(&mut self, text: &str) -> f32;
    /// The question to ask before it is done, if there is one.
    fn asks(&mut self, text: &str) -> Option<String>;
}
#[derive(Clone, Debug, PartialEq)]
pub enum Out {
    /// Nobody called: the Mini stops, and nothing of it is kept.
    NoCall { place: u16 },
    /// Ask this; the call stays open for the answer. Then say so with [`Judge::asked`].
    Ask(String),
    /// What was said after the call. `yes`: the answer to the question, if there was one.
    Done {
        place: u16,
        text: String,
        yes: Option<bool>,
    },
}

/// -> what was said after the call, or `None`: it was no call. Up to two short words before it may be misheard ("Lie, ESP"), and its
/// last letter when it was spelled out ("I-E-S-T"). "Dei ESP", said fast, is written DSP or DESP,
/// and "Hi ESP" IESP, ISP or HESP (5 of 25 calls through the air, 2026-12-31).
pub fn called(t: &str) -> Option<String> {
    static R: LazyLock<Regex> = LazyLock::new(|| {
        Regex::new(r"(?is)^\W*(?:(?:[a-z']{1,5}\W+|\d\W+){0,2}?(?:(?:[ad]e?|e)\W?s\W?p|e[-. ]+s[-. ]+[a-z])|(?:h?ie?|hey?e?)sp)\b\W*(.*)$").expect("a pattern")
    });
    R.captures(t.trim()).map(|c| c[1].trim().to_string())
}
fn words(t: &str, extra: &str) -> Vec<String> {
    t.to_lowercase()
        .split(|c: char| !(c.is_ascii_lowercase() || extra.contains(c)))
        .filter(|w| !w.is_empty())
        .map(str::to_string)
        .collect()
}
/// The letters of a sentence as plain words.
pub fn plain(t: &str) -> Vec<String> {
    words(t, "")
}
fn echo(t: &str, hint: &str) -> bool {
    called(t).is_some_and(|c| !c.is_empty())
        && !hint.is_empty()
        && plain(hint)
            .join(" ")
            .contains(&plain(&called(t).unwrap_or_default()).join(" "))
}
/// Only a clear yes is one, and nothing else may be said with it.
pub fn yes(t: &str) -> bool {
    matches!(
        words(t, "'").join(" ").as_str(),
        "yes"
            | "yes please"
            | "yeah"
            | "yep"
            | "yes yes"
            | "yes do it"
            | "yes i am"
            | "yes i'm sure"
            | "yes i am sure"
            | "yes sure"
            | "sure"
            | "do it"
            | "yes go ahead"
            | "go ahead"
            | "yes turn it on"
            | "yes turn it off"
    )
}
/// After how much silence a request to the home is over. `whole`: every word of it was understood.
pub fn over(text: &str, whole: bool) -> f32 {
    const MORE: [&str; 11] = [
        "and", "the", "to", "in", "of", "a", "an", "my", "for", "then", "at",
    ];
    const NUMBERS: &str = " one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen seventeen eighteen nineteen twenty thirty forty fifty sixty seventy eighty ninety hundred half ";
    // With the digits: "set it to 50" does not end in "to".
    let w = words(text, "0123456789");
    let Some(end) = w.last() else { return OPEN };
    if !whole
        || MORE.contains(&end.as_str())
        || (w.len() == 2 && w[0] == "turn" && (w[1] == "on" || w[1] == "off"))
    {
        return OPEN;
    }
    // "twenty" may go on with "one", "21" with ".5"
    let last = text
        .trim_end_matches([' ', '.', '!', '?', ','])
        .split_whitespace()
        .last()
        .unwrap_or("")
        .to_lowercase();
    if last.ends_with(|c: char| c.is_ascii_digit()) || NUMBERS.contains(&format!(" {last} ")) {
        1.4
    } else {
        QUIET
    }
}

fn level(x: &[f32]) -> Vec<f32> {
    let mean = x.iter().sum::<f32>() / x.len().max(1) as f32;
    let top = x
        .iter()
        .fold(1.0 / 32768.0, |m: f32, v| m.max((v - mean).abs()));
    x.iter().map(|v| (v - mean) / top * 0.9).collect()
}
/// Pauses over half a second inside a sentence cut to 0.3 s: the speech model makes two sentences of it otherwise, or guesses.
fn tight(x: &[f32], t: &[(f32, f32)]) -> Vec<f32> {
    let at = |s: f32| ((s * RATE as f32) as usize).min(x.len());
    let (mut out, mut from) = (Vec::with_capacity(x.len()), 0);
    for w in t.windows(2) {
        if w[1].0 - w[0].1 > 0.5 {
            out.extend(&x[from..at(w[0].1 + 0.15).max(from)]);
            from = at(w[1].0 - 0.15);
        }
    }
    out.extend(&x[from.min(x.len())..]);
    out
}

/// One call, from the word to the end of the request.
pub struct Judge {
    /// Everything since place 0 of this call.
    pcm: Vec<f32>,
    word: u16,
    sure: bool,
    tried: Vec<(u16, bool)>,
    text: String,
    looked: f32,
    base: f32,
    question: Option<Question>,
}
struct Question {
    /// Where the answer begins, and until when it is waited for. `None`: it has not been asked yet.
    from: Option<(usize, f32)>,
    place: u16,
}
impl Judge {
    /// `word`: the place where the Mini noticed the call.
    pub fn new(word: u16) -> Judge {
        Judge {
            pcm: Vec::new(),
            word,
            sure: false,
            tried: vec![],
            text: String::new(),
            looked: -9.0,
            base: OPEN,
            question: None,
        }
    }
    /// The next 20 ms, or those that are missing.
    pub fn sound(&mut self, place: u16, pcm: Option<&[i16]>) {
        let n = (RATE as f32 * PLACE) as usize;
        let at = place as usize * n;
        if at > RATE * 40 {
            return;
        }
        if self.pcm.len() < at + n {
            self.pcm.resize(at + n, 0.0);
        }
        if let Some(p) = pcm {
            for (o, v) in self.pcm[at..at + n].iter_mut().zip(p) {
                *o = *v as f32 / 32768.0;
            }
        }
    }
    fn write(e: &mut dyn Engine, x: &[f32], hint: &str) -> String {
        let x = level(x);
        let r = e.write(&x, hint);
        if !echo(&r, hint) {
            return r;
        }
        let r = e.write(&x, OTHER);
        if echo(&r, OTHER) {
            String::new()
        } else {
            r
        }
    }
    /// `t`: seconds since the call was opened. `cut`: the Mini sends no more. `again`: the latest place where the word came again.
    pub fn step(
        &mut self,
        t: f32,
        cut: bool,
        again: u16,
        e: &mut dyn Engine,
        h: &mut dyn Sense,
    ) -> Option<Out> {
        if self.question.is_some() {
            return self.answer(t, cut, e);
        }
        let a = self.word.saturating_sub(50);
        let from = (a as usize * (RATE as f32 * PLACE) as usize).min(self.pcm.len());
        let len = (self.pcm.len() - from) as f32 / RATE as f32;
        let after = len - (self.word - a) as f32 * PLACE;
        let gone = cut || t > END;
        if !self.sure {
            let late = after >= LATE || gone;
            if (!late && after < EARLY) || self.tried.contains(&(self.word, late)) {
                return None;
            }
            self.tried.push((self.word, late));
            self.text = Self::write(e, &self.pcm[from..], HINT);
            self.sure = called(&self.text).is_some();
            if self.sure || !late {
                return None;
            }
            if again > self.word {
                self.word = again; // the word came again meanwhile: look there
                return None;
            }
            return Some(Out::NoCall {
                place: again.max(self.word),
            });
        }
        // Is the person done? It depends on what was said and how, not on one fixed silence.
        if after < 1.0 && !gone {
            return None;
        }
        let x = &self.pcm[from..];
        let s = e.spoken(&level(x));
        let word = (self.word - a) as f32 * PLACE + 0.4;
        let own: Vec<(f32, f32)> = s.iter().copied().filter(|q| q.1 > word).collect();
        let quiet = len - s.last().map_or(0.0, |q| q.1);
        let n = own.last().map_or(0.0, |q| (q.1 * 10.0).round() / 10.0);
        let fresh = |looked: f32| (n - looked).abs() <= 0.15;
        if !own.is_empty() && quiet >= LOOK && !fresh(self.looked) {
            self.looked = n;
            self.text = Self::write(e, &tight(x, &s), &h.names());
            self.base = h.ready(&called(&self.text).unwrap_or_default());
        }
        let pause = own.windows(2).map(|w| w[1].0 - w[0].1).fold(0.0, f32::max);
        let need = if own.is_empty() {
            WAIT
        } else if !fresh(self.looked) {
            OPEN
        } else {
            self.base.max((1.3 * pause).min(SLOW))
        };
        if !gone && after <= LONG && quiet < need {
            return None;
        }
        let place = again.max(self.word);
        if own.is_empty() || !fresh(self.looked) {
            self.text = Self::write(e, &tight(x, &s), &h.names());
        } else if !gone {
            if let Some(q) = h.asks(&called(&self.text).unwrap_or_default()) {
                self.question = Some(Question { from: None, place });
                return Some(Out::Ask(q));
            }
        }
        Some(Out::Done {
            place,
            text: called(&self.text).unwrap_or_default(),
            yes: None,
        })
    }
    /// The question has been said, now. What was heard until here may be the question itself.
    pub fn asked(&mut self, t: f32) {
        let from = self.pcm.len() + RATE / 5;
        if let Some(q) = self.question.as_mut() {
            q.from = Some((from, t + ANSWER));
        }
    }
    fn answer(&mut self, t: f32, cut: bool, e: &mut dyn Engine) -> Option<Out> {
        let q = self.question.as_ref()?;
        let (from, end) = q.from?;
        let done = |yes| {
            Some(Out::Done {
                place: q.place,
                text: called(&self.text).unwrap_or_default(),
                yes: Some(yes),
            })
        };
        if let Some(y) = self.pcm.get(from..).filter(|y| y.len() > RATE / 2) {
            let y = level(y);
            if e.spoken(&y)
                .last()
                .is_some_and(|s| y.len() as f32 / RATE as f32 - s.1 > 0.5)
            {
                // No hint here: the model would hear its own hint in the silence.
                return done(yes(&e.write(&y, "")));
            }
        }
        if cut || t >= end {
            done(false)
        } else {
            None
        }
    }
}

#[cfg(test)]
#[path = "judge/tests.rs"]
mod tests;

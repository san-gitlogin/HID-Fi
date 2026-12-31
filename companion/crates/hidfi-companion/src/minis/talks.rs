//! Whole conversations at a Mini, from the sentence to what is done, and back to its light (docs/TEST_PLAN_MINI_VOICE.md; the numbers are
//! from there). Real: the ear, the home, the task engine that runs commands, and what a dashboard sees and says. Scripted: the words
//! that the speech model would write, and the AI, which does what `plan` says for a request.
use super::*;
use crate::minis::ear::Ear;
use crate::minis::line::{Last, Lines, LIGHTS};
use hidfi_stream::task::{live, How, Start, Tell};
use std::path::PathBuf;
use std::sync::atomic::{AtomicU64, Ordering};

/// Speaks to the hands as Claude Code does (task.rs). For each request: the first plan whose words are in it, its calls one after the
/// other, then an answer with what came back. "Again: ..." are requests in the same conversation.
const AI: &str = include_str!("../../../../../tests/support/scripted_ai.py");

/// The words are what the test says they are.
struct Written(Arc<Mutex<String>>);
impl hidfi_mini::judge::Engine for Written {
    fn spoken(&mut self, x: &[f32]) -> Vec<(f32, f32)> {
        vec![(0.0, (x.len() as f32 / 16_000.0 - 3.5).max(0.1))]
    }
    fn write(&mut self, _: &[f32], _: &str) -> String {
        format!("Hi ESP, {}", self.0.lock().unwrap())
    }
}
struct Ai(Option<PathBuf>, u64);
impl line::Tasks for Ai {
    fn begin(&self, _: &str, text: &str) -> Option<u32> {
        let start = self.0.clone().map(|ai| Start {
            ai,
            hands: vec!["unused".into()],
        });
        live().offer(self.1, start, text)
    }
    fn how(&self, _: &str, task: u32) -> How {
        live().how(self.1, task)
    }
    fn stop(&self, _: &str) -> bool {
        live().halt(self.1)
    }
    fn asks(&self, _: &str) -> bool {
        live().asks_aloud(self.1)
    }
    fn able(&self) -> bool {
        self.0.is_some()
    }
}
/// A room with two Minis, a computer with an AI, and somebody with the dashboard open.
struct Room {
    d: Folder,
    home: Home,
    lines: Lines,
    words: Arc<Mutex<String>>,
    tag: u64,
    calls: u32,
    t0: Instant,
}
fn room(plan: Value) -> Room {
    room_with(plan, true)
}
fn room_with(plan: Value, has_ai: bool) -> Room {
    // Never the real screen of this computer: it may have a question of its own
    hidfi_stream::question::from(Box::new(|c| {
        let f = c.split("asks-on-screen:").nth(1);
        let f = f.and_then(|t| t.split_whitespace().next());
        let there = f.is_some_and(|f| std::path::Path::new(f).exists());
        there.then_some(7).into_iter().collect()
    }));
    static N: AtomicU64 = AtomicU64::new(0xA11C_0000);
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    let app = App::on(d.path(), &f);
    for (no, name) in [(1, "Hall Mini"), (20, "Desk Mini")] {
        f.plug(no, &mini(no));
        app.until("new", |v| is(v, no) == Some(OnCable::New));
        app.set_up(no, name, false).unwrap();
    }
    app.w.quit();
    let ai = d.path().join("claude");
    std::fs::write(&ai, AI).unwrap();
    std::fs::write(d.path().join("claude.json"), plan.to_string()).unwrap();
    use std::os::unix::fs::PermissionsExt;
    std::fs::set_permissions(&ai, std::fs::Permissions::from_mode(0o755)).unwrap();
    let house = House::read(&std::fs::read(d.path().join("home.key")).unwrap()).unwrap();
    let (mut home, words) = (Home::new(house), Arc::new(Mutex::new(String::new())));
    let w = words.clone();
    let ear = Ear::start(Box::new(move || Some(Box::new(Written(w.clone())))));
    let tag = N.fetch_add(1, Ordering::SeqCst);
    let tasks = Arc::new(Ai(has_ai.then_some(ai), tag));
    let lines = Lines::bench(&mut home, ear, &format!("{tag:012X}"), tasks);
    LIGHTS.with(|l| l.borrow_mut().clear());
    Room {
        d,
        home,
        lines,
        words,
        tag,
        calls: 0,
        t0: Instant::now(),
    }
}
impl Room {
    /// Somebody says it at the Mini 1; -> what became of it.
    fn says(&mut self, text: &str) -> Option<Last> {
        self.says_at(1, text)
    }
    fn says_at(&mut self, node: i32, text: &str) -> Option<Last> {
        *self.words.lock().unwrap() = text.into();
        self.calls += 1;
        let before = self.told().len();
        let last = self.lines.call(&mut self.home, node, self.calls, self.t0);
        // On a busy computer a quick AI is done, or asks, before this looks: it had begun all the same
        // (what it was told since may be the request of the other Mini)
        let words = text.trim_end_matches(['.', '?', '!']);
        if last.is_some() && self.told().iter().skip(before).any(|t| t.contains(words)) {
            return Some(Last::Begun);
        }
        last
    }
    fn light(&self, node: i32) -> Option<How> {
        LIGHTS.with(|l| l.borrow().iter().rev().find(|x| x.0 == node).map(|x| x.1))
    }
    /// The light of Mini 1 comes to say this.
    fn shines(&mut self, how: How) {
        self.until(&format!("its light says {how:?}"), |r| {
            r.light(1) == Some(how)
        });
    }
    fn until(&mut self, what: &str, f: impl Fn(&Room) -> bool) {
        let end = Instant::now() + Duration::from_secs(60); // a slow computer, not a slow test
        while !f(self) {
            assert!(
                Instant::now() < end,
                "{what}: not within a minute. Light {:?}, dashboard {:?}",
                self.light(1),
                self.seen()
            );
            self.lines.pump(&mut self.home, self.t0);
        }
    }
    /// What the dashboard has got.
    fn seen(&self) -> Vec<Value> {
        live().since(self.tag, (0, 0)).map_or(vec![], |s| s.0)
    }
    fn conversation(&self) -> u32 {
        live().since(self.tag, (0, 0)).expect("a conversation").1 .0
    }
    /// The last one of a kind.
    fn event(&self, t: &str) -> Option<Value> {
        self.seen().into_iter().rev().find(|e| e["t"] == t)
    }
    fn answer(&self) -> String {
        self.event("said")
            .map_or(String::new(), |e| e["text"].as_str().unwrap_or("").into())
    }
    /// A tap on the dashboard.
    fn taps(&self, yes: bool) {
        let id = self.event("need_allow").expect("a question")["id"]
            .as_u64()
            .unwrap() as u32;
        live().tell(self.tag, Tell::Allow { id, yes });
    }
    fn file(&self, n: &str) -> PathBuf {
        self.d.path().join(n)
    }
    /// Everything the AI was told, a line for each.
    fn told(&self) -> Vec<String> {
        let t = std::fs::read_to_string(self.file("claude.told")).unwrap_or_default();
        t.lines().map(String::from).collect()
    }
    /// How many AIs were started.
    fn started(&self) -> usize {
        std::fs::read(self.file("claude.started")).map_or(0, |b| b.len())
    }
}
impl Drop for Room {
    fn drop(&mut self) {
        live().halt(self.tag);
    }
}
fn path(d: &str) -> PathBuf {
    std::env::temp_dir().join(format!("hidfi-talk-{}-{d}", std::process::id()))
}

#[test]
fn a1_a_request_is_done_and_the_light_and_the_dashboard_say_so() {
    let mut r = room(serde_json::json!([["disk", [["run", "echo 42 GB free"]]]]));
    assert_eq!(
        r.says("how much space is left on my disk?"),
        Some(Last::Begun)
    );
    assert_eq!(r.light(1), Some(How::Working), "at once");
    r.shines(How::Done);
    assert_eq!(
        r.told(),
        ["how much space is left on my disk?"],
        "the words, without the call"
    );
    assert_eq!(
        r.event("asked_for").unwrap()["text"],
        "how much space is left on my disk?"
    );
    assert!(r.answer().contains("42 GB free") && r.event("need_allow").is_none());
}

#[test]
fn a2_no_switch_no_ai_and_after_it_the_same_sentence_works() {
    let mut r = room(serde_json::json!([]));
    let tasks = r.lines.tasks.take();
    assert_eq!(r.says("open Chrome"), Some(Last::NeedsOk));
    assert_eq!((r.started(), r.light(1)), (0, None));
    r.lines.tasks = tasks;
    assert_eq!(r.says("open Chrome"), Some(Last::Begun));
    r.shines(How::Done);
}

#[test]
fn a3_a_hidfi_that_is_plugged_into_another_computer_does_nothing_here() {
    let mut r = room(serde_json::json!([]));
    r.lines.here.clear();
    assert_eq!(r.says("open Chrome"), Some(Last::Elsewhere));
    assert_eq!(r.started(), 0);
}

#[test]
fn a4_without_an_ai_it_is_said_and_not_silent() {
    let mut r = room_with(serde_json::json!([]), false);
    assert_eq!(r.says("open Chrome"), Some(Last::NoAi));
    assert_eq!(r.light(1), Some(How::Failed));
}

#[test]
fn g1_a_question_on_the_computers_own_screen_is_said_everywhere() {
    let f = path("on-screen");
    let _ = std::fs::remove_file(&f);
    let run = format!(
        "sleep 2; while test -e {0}; do sleep 0.1; done; echo 3 documents # asks-on-screen:{0}",
        f.display()
    );
    let mut r = room(serde_json::json!([["documents", [["run", run]]]]));
    r.says("how many documents do I have?");
    r.until("it runs", |r| r.event("step").is_some());
    // As macOS does it: the command causes the question, and stands still until somebody has chosen
    std::fs::write(&f, "").unwrap();
    r.shines(How::OnScreen);
    assert_eq!(r.lines.last[&1].0, Last::OnScreen, "on its card");
    let view = crate::minis::MinisView {
        last: r.lines.last.clone(),
        ..Default::default()
    };
    assert!(view.on_screen(), "and in the menu bar");
    assert_eq!(r.event("on_screen").unwrap()["open"], true, "on a phone");
    assert_eq!(
        r.says("yes"),
        Some(Last::NotUnderstood),
        "no voice gives it"
    );
    std::fs::remove_file(&f).unwrap();
    r.shines(How::Done);
    assert_eq!(r.lines.last[&1].0, Last::Done);
    assert!(r.answer().contains("3 documents"), "{}", r.answer());
}

#[test]
fn a6_a_remembered_task_by_its_name_needs_no_ai() {
    let d = std::env::temp_dir().join(format!("hidfi-book-minis-{}", std::process::id()));
    let _ = std::fs::remove_dir_all(&d);
    std::fs::create_dir_all(&d).unwrap();
    hidfi_stream::recipe::keep_in(&d);
    let task = serde_json::json!({"name": "Count the zebras", "says": ["count the zebras in africa"],
        "params": [{"name": "WHERE", "ask": "Where?", "default": "africa"}],
        "steps": [{"why": "count", "run": "echo \"7 zebras in $WHERE\"", "save": "OUT", "check": "[[ -n \"$OUT\" ]]"}]});
    let book = hidfi_stream::recipe::book().expect("a book");
    book.save(serde_json::from_value(task).unwrap()).unwrap();
    // Its name, one of its ways of asking, and with something else in its blank; no AI is on this computer
    for (said, got) in [
        ("count the zebras", "7 zebras in africa"),
        ("count the zebras in africa", "7 zebras in africa"),
        ("count the zebras in the zoo", "zoo"),
    ] {
        let mut r = room_with(serde_json::json!([]), false);
        assert_eq!(r.says(said), Some(Last::Begun), "{said:?}");
        r.shines(How::Done);
        assert!(r.answer().contains(got), "{said:?} -> {}", r.answer());
        r.says("count the giraffes");
        r.shines(How::Failed);
        assert_eq!(r.lines.last[&1].0, Last::NoAi, "that needs one");
    }
    let _ = std::fs::remove_dir_all(&d);
}

#[test]
fn b1_a_question_is_answered_with_one_word_at_the_mini() {
    let plan = serde_json::json!([[
        "clean",
        [["ask", "Which folder?", ["Downloads", "Desktop"]]]
    ]]);
    let mut r = room(plan);
    r.says("clean up a folder");
    r.shines(How::Asks);
    assert_eq!(
        r.event("need_answer").unwrap()["question"],
        "Which folder?",
        "on the dashboard too"
    );
    assert_eq!(r.says("downloads."), Some(Last::Begun));
    r.shines(How::Done);
    assert!(
        r.answer().contains("Downloads"),
        "the choice as it is written: {}",
        r.answer()
    );
    assert!(
        r.event("answered").is_some(),
        "and it goes away on an open dashboard"
    );
    assert_eq!(r.started(), 1);
}

#[test]
fn b2_answers_as_people_give_them() {
    let ask = serde_json::json!(["ask", "Which one?", ["Old downloads", "Downloads", "Both"]]);
    for (said, got) in [
        ("the old downloads please", "Old downloads"),
        ("the second one", "Downloads"),
        ("both", "Both"),
        (
            "neither, use my music folder",
            "neither, use my music folder",
        ),
    ] {
        let mut r = room(serde_json::json!([["clean", [ask]]]));
        r.says("clean up a folder");
        r.shines(How::Asks);
        r.says(said);
        r.shines(How::Done);
        assert!(r.answer().contains(got), "{said:?} -> {}", r.answer());
    }
}

#[test]
fn b3_another_mini_in_the_room_may_answer_and_a_lamp_is_no_answer() {
    let plan = serde_json::json!([[
        "clean",
        [["ask", "Which folder?", ["Downloads", "Desktop"]]]
    ]]);
    let mut r = room(plan);
    r.says("clean up a folder");
    r.shines(How::Asks);
    r.says("turn on the hall light");
    assert!(r.event("said").is_none(), "that was for the lamp");
    assert_eq!(live().how(r.tag, r.conversation()), How::Asks);
    r.says_at(2, "desktop");
    r.shines(How::Done);
    assert!(r.answer().contains("Desktop"));
}

#[test]
fn b4_answered_on_the_dashboard_the_mini_goes_on_too() {
    let plan = serde_json::json!([[
        "clean",
        [["ask", "Which folder?", ["Downloads", "Desktop"]]]
    ]]);
    let mut r = room(plan);
    r.says("clean up a folder");
    r.shines(How::Asks);
    let id = r.event("need_answer").unwrap()["id"].as_u64().unwrap() as u32;
    live().tell(
        r.tag,
        Tell::Answer {
            id,
            text: "Desktop".into(),
        },
    );
    r.shines(How::Done);
    assert_eq!(
        r.says("downloads"),
        Some(Last::NotUnderstood),
        "nothing asks any more: one word is no request"
    );
    assert_eq!(r.told().len(), 1);
}

#[test]
fn c1_a_change_waits_for_a_tap_and_no_voice_can_give_it() {
    let f = path("c1");
    let mut r = room(serde_json::json!([[
        "note",
        [["run", format!("touch {}", f.display())]]
    ]]));
    r.says("write a note");
    r.shines(How::Asks);
    for word in ["yes", "yes do it", "okay", "allow it", "sure, go ahead"] {
        r.says(word);
        assert!(
            !f.exists() && r.event("said").is_none(),
            "{word:?} said in a room allowed it"
        );
    }
    assert_eq!(
        live().how(r.tag, r.conversation()),
        How::Asks,
        "it still waits"
    );
    r.taps(true);
    r.shines(How::Done);
    assert!(f.exists());
    std::fs::remove_file(f).unwrap();
}

#[test]
fn c2_no_can_be_said_by_anybody() {
    for word in ["no", "No, leave it.", "don't do that"] {
        let f = path("c2");
        let mut r = room(serde_json::json!([[
            "note",
            [["run", format!("touch {}", f.display())]]
        ]]));
        r.says("write a note");
        r.shines(How::Asks);
        r.says(word);
        r.until("it hears the no", |r| r.answer().contains("said no"));
        assert!(!f.exists(), "{word:?}");
    }
}

#[test]
fn c3_a_yes_given_before_does_not_cover_what_is_said_next() {
    let (a, b) = (path("c3a"), path("c3b"));
    let mut r = room(serde_json::json!([
        ["first", [["run", format!("touch {}", a.display())]]],
        ["second", [["run", format!("touch {}", b.display())]]]
    ]));
    r.says("make the first file");
    r.shines(How::Asks);
    r.taps(true);
    r.shines(How::Done);
    r.says("now the second file");
    r.shines(How::Asks);
    assert!(
        a.exists() && !b.exists(),
        "somebody else may have said that"
    );
    r.taps(false);
    let _ = std::fs::remove_file(a);
}

#[test]
fn d1_stop_ends_what_runs() {
    let f = path("d1");
    let mut r = room(serde_json::json!([[
        "wait",
        [["run", format!("sleep 4; echo x > {}", f.display())]]
    ]]));
    r.says("wait a moment");
    r.until("it runs or asks", |r| {
        r.event("step").is_some() || r.event("need_allow").is_some()
    });
    if r.event("need_allow").is_some() {
        r.taps(true);
        r.until("it runs", |r| r.event("step").is_some());
    }
    r.says_at(2, "stop");
    r.shines(How::Over);
    std::thread::sleep(Duration::from_millis(4500));
    assert!(!f.exists(), "the command went on");
    assert_eq!(r.event("ended").unwrap()["reason"], "stopped");
    assert_eq!(
        r.seen().last().unwrap()["t"],
        "ended",
        "the stopped command says nothing more"
    );
    assert_eq!(r.says("wait again"), Some(Last::Begun), "it is free");
}

#[test]
fn d2_stop_ends_a_question_too_and_with_nothing_going_on_it_does_nothing() {
    let mut r = room(serde_json::json!([[
        "clean",
        [["ask", "Which?", ["A", "B"]]]
    ]]));
    r.says("stop");
    assert!(r.seen().is_empty());
    r.says("clean up a folder");
    r.shines(How::Asks);
    r.says("never mind");
    r.shines(How::Over);
}

#[test]
fn e1_a_second_request_does_not_end_the_first_and_the_home_goes_on() {
    let mut r = room(serde_json::json!([["music", [["sleep", 6]]]]));
    r.says("play some music");
    assert_eq!(r.says_at(2, "open Chrome"), Some(Last::Busy));
    let was = r.conversation();
    r.says_at(2, "turn on the hall light");
    r.shines(How::Done);
    assert_eq!((r.conversation(), r.told().len(), r.started()), (was, 1, 1));
}

#[test]
fn e2_what_follows_belongs_to_the_conversation() {
    let mut r = room(serde_json::json!([]));
    r.says("find my latest photo");
    r.shines(How::Done);
    let was = r.conversation();
    LIGHTS.with(|l| l.borrow_mut().clear());
    assert_eq!(r.says("and open it"), Some(Last::Begun));
    r.shines(How::Done);
    assert_eq!(
        (r.conversation(), r.started()),
        (was, 1),
        "the same AI, that knows what \"it\" is"
    );
    assert_eq!(r.told(), ["find my latest photo", "and open it"]);
}

#[test]
fn e3_a_conversation_of_the_dashboard_is_not_for_everybody_in_the_room() {
    let mut r = room(serde_json::json!([[
        "clean",
        [["ask", "Which folder?", ["Downloads", "Desktop"]]]
    ]]));
    let start = Start {
        ai: r.file("claude"),
        hands: vec!["unused".into()],
    };
    live().begin(r.tag, Some(start), "clean up a folder", false);
    r.until("it asks", |r| r.event("need_answer").is_some());
    assert_eq!(r.says("downloads"), Some(Last::NotUnderstood));
    assert_eq!(r.says("open Chrome"), Some(Last::Busy));
    assert!(
        r.event("said").is_none(),
        "nobody answered for the person with the phone"
    );
}

#[test]
fn f1_an_ai_that_is_not_signed_in_or_dies_is_said() {
    let mut r = room(serde_json::json!([["open", [["die"]]]]));
    r.says("open Chrome");
    r.shines(How::Failed);
    assert_eq!(r.lines.last[&1].0, Last::Failed);
    assert_eq!(r.event("ended").unwrap()["reason"], "not_signed_in");
    LIGHTS.with(|l| l.borrow_mut().clear());
    std::fs::write(r.file("claude.json"), "[]").unwrap();
    assert_eq!(
        r.says("open Chrome"),
        Some(Last::Begun),
        "and the next time it works"
    );
    r.shines(How::Done);
}

#[test]
fn f2_a_command_that_fails_is_told_to_the_ai_and_the_conversation_goes_on() {
    let mut r = room(serde_json::json!([[
        "look",
        [["run", "ls /no/such/place"]]
    ]]));
    r.says("look for my file");
    r.shines(How::Done);
    assert!(r.answer().contains("exit"), "{}", r.answer());
}

#[test]
fn g1_what_is_said_is_words_and_never_a_command() {
    let f = path("g1");
    let mut r = room(serde_json::json!([]));
    let evil = format!(
        "open $(touch {0}) `touch {0}`; touch {0} && <b>x</b>",
        f.display()
    );
    r.says(&evil);
    r.shines(How::Done);
    assert_eq!(r.told(), [evil.as_str()], "as it was said");
    assert!(!f.exists());
}

#[test]
fn g2_words_that_mean_nothing_start_nothing() {
    let mut r = room(serde_json::json!([]));
    for t in ["", "um", "calculator"] {
        assert_eq!(
            r.says(t),
            if t.is_empty() {
                r.lines.last.get(&1).map(|l| l.0)
            } else {
                Some(Last::NotUnderstood)
            },
            "{t:?}"
        );
    }
    assert_eq!((r.started(), r.seen().len()), (0, 0));
}

#[test]
fn h1_two_people_at_two_minis_each_have_their_own_light() {
    let mut r = room(serde_json::json!([[
        "clean",
        [["ask", "Which?", ["A", "B"]]]
    ]]));
    r.says("clean up a folder");
    r.shines(How::Asks);
    assert_eq!(r.light(2), None, "the other Mini has nothing to say");
    r.says_at(2, "turn on the desk light");
    assert_eq!(r.light(1), Some(How::Asks));
}

#[test]
fn a5_a_time_in_it_does_not_make_it_the_homes() {
    let mut r = room(serde_json::json!([]));
    for (i, t) in [
        "what is the weather tomorrow?",
        "set a timer for ten minutes",
        "remind me in an hour to call home",
        "play the second song",
        "open Chrome before you go",
        "wake me up at seven in the morning",
    ]
    .iter()
    .enumerate()
    {
        assert_eq!(r.says(t), Some(Last::Begun), "{t:?}");
        r.until("the AI has it", |r| r.told().len() == i + 1);
        r.until("it is over", |r| {
            r.event("said").is_some() && live().how(r.tag, r.conversation()) == How::Done
        });
    }
    for t in [
        "turn on the hall light in ten minutes",
        "turn off the light when I leave",
        "close the curtains tomorrow morning",
    ] {
        assert_eq!(
            r.says(t),
            Some(Last::NotPossible),
            "{t:?}: the home's, and it cannot wait"
        );
    }
    assert_eq!(r.told().len(), 6);
}

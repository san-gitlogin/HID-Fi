//! The update centre: one thread that knows the newest release, what each board
//! here runs and is offered, and every update in flight. It never blocks the
//! service (pairing, heartbeats, screen sharing): the service hands it the
//! boards it sees and reads back a view.

use std::collections::{HashMap, HashSet};
use std::path::{Path, PathBuf};
use std::sync::atomic::Ordering;
use std::sync::mpsc::{channel, Receiver, RecvTimeoutError, Sender};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant, SystemTime};

use hidfi_core::ota::Release;
use hidfi_flash::update::{Journal, Step};

use super::*;

/// One board's update state, as the tray and window show it.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct BoardUpd {
    pub mac: String,
    pub firmware: Option<String>,
    pub offer: Offer,
    pub job: Job,
    /// A cable update stopped part way (unplugged, closed): where. Resume carries on.
    pub resumable: Option<String>,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum CompUpd {
    None,
    Available {
        to: String,
        size: u64,
    },
    Downloading {
        to: String,
    },
    /// Checked against the signed manifest; installed when the person asks.
    Ready {
        to: String,
        path: PathBuf,
    },
    /// Put in place of this app and started; it takes over (handover.rs).
    Installing {
        to: String,
    },
    Failed {
        why: String,
    },
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct UpdView {
    pub boards: Vec<BoardUpd>,
    pub companion: CompUpd,
    /// The newest release read, if any.
    pub latest: Option<String>,
    /// Why no release could be read (shown quietly; boards are still served).
    pub problem: Option<String>,
    pub checking: bool,
    /// A check the person asked for ended less than a minute ago: say what it found, whatever it was.
    pub answered: bool,
}

impl Default for UpdView {
    fn default() -> Self {
        UpdView {
            boards: Vec::new(),
            companion: CompUpd::None,
            latest: None,
            problem: None,
            checking: false,
            answered: false,
        }
    }
}

impl UpdView {
    pub fn board(&self, mac: &str) -> Option<&BoardUpd> {
        self.boards.iter().find(|b| b.mac == mac)
    }
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum UpdCmd {
    CheckNow,
    /// Consent to update this board: over the air, or by cable (`cable`).
    Update {
        mac: String,
        cable: bool,
    },
    Cancel(String),
    RestartNow(String),
    GetCompanion,
    OpenInstaller,
}

/// A board on this computer's USB, and its address when it answers.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct BoardHere {
    pub mac: String,
    pub url: Option<String>,
}

/// For a board's MAC: its link, and whether this computer is paired with it.
pub type LinkFor = dyn Fn(&str) -> (Arc<dyn BoardLink>, bool) + Send + Sync;

/// (plan, MAC, the board over the network, image, table, journal, the release's version, job)
pub type CableFn = dyn Fn(CablePlan, &str, Option<(&dyn BoardLink, &str)>, &[u8], &[u8], &Path, &str, &Shared)
    + Send
    + Sync;

/// Installs the checked installer and starts it; Err says why not.
pub type InstallFn = dyn Fn(&Path) -> Result<(), String> + Send + Sync;

pub struct CenterEnv {
    pub fetch: Arc<dyn Fetch>,
    /// Status for any board; signed requests only for a paired one (`paired`).
    pub link_for: Arc<LinkFor>,
    pub relay: Arc<dyn RelayStarter>,
    pub cable: Arc<CableFn>,
    pub com_ports: Arc<dyn Fn() -> Vec<ComPort> + Send + Sync>,
    /// Install the checked installer and start it; Err says why not (the
    /// installer has then been opened for the person instead).
    pub install: Arc<InstallFn>,
    pub source: String,
    pub dir: PathBuf,
    pub this_version: String,
    pub trusted: Vec<[u8; 65]>,
    pub clock: Arc<dyn Clock>,
}

struct Running {
    sh: Arc<Shared>,
    done_at: Option<Instant>,
}

/// After `n` failed release checks in a row: 1, 2, 4, 8 ... minutes, never more
/// than the daily check. A network that drops once must not hide a release for a day.
pub fn retry_delay(n: u32) -> Duration {
    let mins = 1u64 << n.saturating_sub(1).min(16);
    Duration::from_secs(mins * 60).min(CHECK_EVERY)
}

/// Is the next look for a release due? Kept in wall-clock time: the monotonic
/// clock stops while the computer sleeps (macOS, Linux), so "a day" of it was
/// days of a laptop's life - v4.1 and v4.2 heard of a release only after a day
/// awake. A clock set back by more than one wait counts as due.
pub fn release_due(now: SystemTime, next: SystemTime) -> bool {
    match next.duration_since(now) {
        Err(_) => true,
        Ok(left) => left.is_zero() || left > CHECK_EVERY,
    }
}

/// How long the answer to "Check for updates" stays.
const ANSWER_SHOWN: Duration = Duration::from_secs(60);

/// A board runs firmware newer than the newest release known here: a release
/// came out since the last look (the board was updated from another computer,
/// or by cable). Worth a look now instead of up to a day later.
pub fn board_ahead(firmware: &str, known: Option<&Release>) -> bool {
    let Some(known) = known else { return false };
    match (
        hidfi_core::ota::parse_version(firmware),
        hidfi_core::ota::parse_version(&known.version),
    ) {
        (Some(b), Some(k)) => b > k,
        _ => false,
    }
}

pub fn journal_path(dir: &Path, mac: &str) -> PathBuf {
    dir.join("updates")
        .join(format!("{}.json", mac.replace(':', "").to_uppercase()))
}

/// A journal left by a cable update that did not reach its end.
pub fn resumable(dir: &Path, mac: &str) -> Option<String> {
    let j = Journal::load(&journal_path(dir, mac))?;
    (j.step < Step::Restarted).then(|| format!("{:?}", j.step))
}

pub fn start(
    env: CenterEnv,
    boards: Arc<Mutex<Vec<BoardHere>>>,
    publish: Box<dyn Fn(UpdView) + Send>,
) -> Sender<UpdCmd> {
    let (tx, rx) = channel();
    std::thread::Builder::new()
        .name("updates".into())
        .spawn(move || run(env, boards, publish, rx))
        .expect("spawning the update thread");
    tx
}

type Rel = Option<(Release, Vec<u8>, Vec<u8>)>;

fn run(
    env: CenterEnv,
    boards: Arc<Mutex<Vec<BoardHere>>>,
    publish: Box<dyn Fn(UpdView) + Send>,
    rx: Receiver<UpdCmd>,
) {
    let env = Arc::new(env);
    let rel: Arc<Mutex<Rel>> = Arc::default();
    let mut view = UpdView::default();
    let mut next_release = env.clock.wall();
    // Firmware versions already looked for once (board_ahead): a board ahead of
    // every release (a development build) must not ask GitHub every loop.
    let mut looked_for: HashSet<String> = HashSet::new();
    // Failed checks in a row: the next one comes sooner than a day, backing off.
    let failures = Arc::new(std::sync::atomic::AtomicU32::new(0));
    let retry_due: Arc<Mutex<Option<Duration>>> = Arc::default();
    let mut seen: HashMap<String, (Seen, Instant)> = HashMap::new();
    let mut jobs: HashMap<String, Running> = HashMap::new();
    let comp: Arc<Mutex<CompUpd>> = Arc::new(Mutex::new(CompUpd::None));
    let checking = Arc::new(std::sync::atomic::AtomicBool::new(false));
    let problem: Arc<Mutex<Option<String>>> = Arc::default();
    // "Check for updates" was pressed and its answer is owed; when it was given.
    let mut asked = false;
    let mut answered_at: Option<Instant> = None;
    loop {
        let now = env.clock.now();
        let wall = env.clock.wall();
        if release_due(wall, next_release) && !checking.load(Ordering::SeqCst) {
            next_release = wall + CHECK_EVERY;
            checking.store(true, Ordering::SeqCst);
            let (e, r, c, p) = (env.clone(), rel.clone(), checking.clone(), problem.clone());
            let (fails, due) = (failures.clone(), retry_due.clone());
            std::thread::spawn(move || {
                match fetch_release(e.fetch.as_ref(), &e.source, &e.trusted) {
                    Ok(x) => {
                        *r.lock().unwrap_or_else(|e| e.into_inner()) = Some(x);
                        *p.lock().unwrap_or_else(|e| e.into_inner()) = None;
                        fails.store(0, Ordering::SeqCst);
                    }
                    Err(why) => {
                        *p.lock().unwrap_or_else(|e| e.into_inner()) = Some(why);
                        let n = fails.fetch_add(1, Ordering::SeqCst) + 1;
                        *due.lock().unwrap_or_else(|e| e.into_inner()) = Some(retry_delay(n));
                    }
                }
                c.store(false, Ordering::SeqCst);
            });
        }
        if let Some(d) = retry_due.lock().unwrap_or_else(|e| e.into_inner()).take() {
            next_release = wall + d;
        }
        let is_checking = checking.load(Ordering::SeqCst);
        let here = boards.lock().unwrap_or_else(|e| e.into_inner()).clone();
        let busy = jobs.values().any(|j| j.done_at.is_none());
        let every = if busy {
            Duration::from_secs(2)
        } else {
            Duration::from_secs(30)
        };
        let release = rel.lock().unwrap_or_else(|e| e.into_inner()).clone();
        let mut out = Vec::new();
        for b in &here {
            let (link, paired) = (env.link_for)(&b.mac);
            if let Some(url) = &b.url {
                let stale = seen
                    .get(&b.mac)
                    .is_none_or(|(_, at)| now.duration_since(*at) >= every);
                if stale {
                    if let Ok(v) = link.status(url) {
                        seen.insert(b.mac.clone(), (Seen::from_status(&v), now));
                    }
                }
            }
            let s = b.url.as_ref().and(seen.get(&b.mac)).map(|(s, _)| s);
            let job = jobs.get(&b.mac).map(|j| j.sh.get()).unwrap_or(Job::Idle);
            out.push(BoardUpd {
                mac: b.mac.clone(),
                firmware: s.and_then(|s| s.firmware.clone()),
                offer: offer(
                    s,
                    release.as_ref().map(|r| &r.0),
                    &env.this_version,
                    paired && b.url.is_some(),
                ),
                job,
                resumable: resumable(&env.dir, &b.mac),
            });
        }
        for f in out.iter().filter_map(|b| b.firmware.as_deref()) {
            if board_ahead(f, release.as_ref().map(|r| &r.0)) && looked_for.insert(f.to_string()) {
                log::info!(
                    "a board runs {f}, newer than the newest release known here - looking again"
                );
                next_release = wall;
            }
        }
        // A finished job's result stays on screen for a while, then clears.
        for j in jobs.values_mut() {
            let end = matches!(
                j.sh.get(),
                Job::Done { .. } | Job::RolledBack | Job::Stopped | Job::Failed { .. }
            );
            if end && j.done_at.is_none() {
                j.done_at = Some(now);
            }
        }
        jobs.retain(|_, j| {
            j.done_at
                .is_none_or(|t| now.duration_since(t) < Duration::from_secs(600))
        });
        let mut c = comp.lock().unwrap_or_else(|e| e.into_inner()).clone();
        if c == CompUpd::None {
            if let Some(a) = companion_offer(release.as_ref().map(|r| &r.0), &env.this_version) {
                let to = release
                    .as_ref()
                    .and_then(|r| r.0.companion.as_ref())
                    .map(|c| c.version.clone())
                    .unwrap_or_default();
                c = CompUpd::Available { to, size: a.size };
            }
        }
        // Answered once the release is read and every board was asked again (just above).
        if asked && !is_checking {
            asked = false;
            answered_at = Some(now);
        }
        let next = UpdView {
            boards: out,
            companion: c,
            latest: release.as_ref().map(|r| r.0.version.clone()),
            problem: problem.lock().unwrap_or_else(|e| e.into_inner()).clone(),
            checking: is_checking || asked,
            answered: answered_at.is_some_and(|t| now.duration_since(t) < ANSWER_SHOWN),
        };
        if next != view {
            view = next;
            publish(view.clone());
        }

        let wait = if busy {
            Duration::from_millis(500)
        } else {
            Duration::from_secs(2)
        };
        // Test builds only (feature "test-ota-key", which also trusts the TEST
        // key): HIDFI_TEST_AUTO_UPDATE=1 presses Download, then Install and
        // restart, as soon as they are offered - so the update of the app itself
        // runs end to end without a person (companion/tests/self_update_mac.py).
        #[cfg(feature = "test-ota-key")]
        let auto = if std::env::var_os("HIDFI_TEST_AUTO_UPDATE").is_some() {
            match &view.companion {
                CompUpd::Available { .. } => Some(UpdCmd::GetCompanion),
                CompUpd::Ready { .. } => Some(UpdCmd::OpenInstaller),
                _ => None,
            }
        } else {
            None
        };
        #[cfg(not(feature = "test-ota-key"))]
        let auto: Option<UpdCmd> = None;
        let got = match auto {
            Some(c) => Ok(c),
            None => rx.recv_timeout(wait),
        };
        match got {
            Err(RecvTimeoutError::Disconnected) => break,
            Err(RecvTimeoutError::Timeout) => {}
            // Everything it can be about: the release, this app, and every board - whose last update's
            // result makes way for what can be done now.
            Ok(UpdCmd::CheckNow) => {
                next_release = env.clock.wall();
                asked = true;
                answered_at = None;
                seen.clear();
                jobs.retain(|_, j| j.done_at.is_none());
                let mut c = comp.lock().unwrap_or_else(|e| e.into_inner());
                if matches!(*c, CompUpd::Failed { .. }) {
                    *c = CompUpd::None;
                }
            }
            Ok(UpdCmd::Cancel(mac)) => {
                if let Some(j) = jobs.get(&mac) {
                    j.sh.cancel.store(true, Ordering::SeqCst);
                }
            }
            Ok(UpdCmd::RestartNow(mac)) => {
                if let Some(j) = jobs.get(&mac) {
                    j.sh.restart_now.store(true, Ordering::SeqCst);
                }
            }
            Ok(UpdCmd::Update { mac, cable }) => {
                if jobs.get(&mac).is_some_and(|j| j.done_at.is_none()) {
                    continue; // one update per board at a time
                }
                let Some(r) = release.clone() else { continue };
                let Some(b) = here.iter().find(|b| b.mac == mac).cloned() else {
                    continue;
                };
                let sh = Shared::new();
                jobs.insert(
                    mac.clone(),
                    Running {
                        sh: sh.clone(),
                        done_at: None,
                    },
                );
                let s = b.url.as_ref().and(seen.get(&mac)).map(|(s, _)| s.clone());
                let e = env.clone();
                std::thread::spawn(move || {
                    let (link, paired) = (e.link_for)(&mac);
                    if !cable {
                        let Some(url) = b.url.clone() else {
                            return sh.set(Job::Failed {
                                why: "the board is not reachable over the network".into(),
                            });
                        };
                        let (m, sig) = (r.1.clone(), r.2.clone());
                        let e2 = e.clone();
                        let rel2 = r.0.clone();
                        let files = move || -> Result<Vec<(String, Vec<u8>)>, String> {
                            let img = fetch_asset(
                                e2.fetch.as_ref(),
                                &e2.source,
                                &rel2.image,
                                image_cap(),
                            )?;
                            Ok(vec![
                                (MANIFEST.into(), m.clone()),
                                (SIGNATURE.into(), sig.clone()),
                                (rel2.image.name.clone(), img),
                            ])
                        };
                        return air_job(
                            link.as_ref(),
                            &url,
                            &r.0,
                            &files,
                            e.relay.as_ref(),
                            e.clock.as_ref(),
                            &sh,
                        );
                    }
                    // HIDFI_CABLE_PREFER=native: tests only, to exercise the native path
                    // and its rescue on a board whose COM port is known.
                    let prefer_native =
                        std::env::var("HIDFI_CABLE_PREFER").as_deref() == Ok("native");
                    let known = com_known(&e.dir.join("updates"), &mac);
                    let plan = match cable_plan(
                        s.as_ref(),
                        paired,
                        &(e.com_ports)(),
                        known.as_deref(),
                        prefer_native,
                    ) {
                        Ok(p) => p,
                        Err(why) => return sh.set(Job::Failed { why }),
                    };
                    sh.set(Job::Cable {
                        step: "downloading the release".into(),
                        bytes: 0,
                        total: r.0.image.size,
                    });
                    let Some(ta) = r.0.table.clone() else {
                        return sh.set(Job::Failed {
                            why: "this release has no partition table for the cable".into(),
                        });
                    };
                    let got = fetch_asset(e.fetch.as_ref(), &e.source, &r.0.image, image_cap())
                        .and_then(|img| {
                            Ok((img, fetch_asset(e.fetch.as_ref(), &e.source, &ta, 0x1000)?))
                        });
                    let (img, table) = match got {
                        Ok(x) => x,
                        Err(why) => return sh.set(Job::Failed { why }),
                    };
                    if sh.cancel.load(Ordering::SeqCst) {
                        return sh.set(Job::Stopped);
                    }
                    let jp = journal_path(&e.dir, &mac);
                    if let Some(d) = jp.parent() {
                        let _ = std::fs::create_dir_all(d);
                    }
                    let l = b.url.as_deref().map(|u| (link.as_ref(), u));
                    (e.cable)(plan, &mac, l, &img, &table, &jp, &r.0.version, &sh);
                });
            }
            Ok(UpdCmd::GetCompanion) => {
                let Some(r) = release.clone() else { continue };
                let Some(a) = companion_offer(Some(&r.0), &env.this_version).cloned() else {
                    continue;
                };
                let to =
                    r.0.companion
                        .as_ref()
                        .map(|c| c.version.clone())
                        .unwrap_or_default();
                *comp.lock().unwrap_or_else(|e| e.into_inner()) =
                    CompUpd::Downloading { to: to.clone() };
                let (e, c) = (env.clone(), comp.clone());
                std::thread::spawn(move || {
                    let r =
                        fetch_installer(e.fetch.as_ref(), &e.source, &a, &e.dir.join("downloads"));
                    *c.lock().unwrap_or_else(|e| e.into_inner()) = match r {
                        Ok(path) => CompUpd::Ready { to, path },
                        Err(why) => CompUpd::Failed { why },
                    };
                });
            }
            Ok(UpdCmd::OpenInstaller) => {
                let ready = match &*comp.lock().unwrap_or_else(|e| e.into_inner()) {
                    CompUpd::Ready { to, path } => Some((to.clone(), path.clone())),
                    _ => None,
                };
                if let Some((to, path)) = ready {
                    *comp.lock().unwrap_or_else(|e| e.into_inner()) =
                        CompUpd::Installing { to: to.clone() };
                    let (install, c) = (env.install.clone(), comp.clone());
                    std::thread::spawn(move || {
                        if let Err(why) = install(&path) {
                            log::warn!("Companion {to}: {why}");
                            *c.lock().unwrap_or_else(|e| e.into_inner()) = CompUpd::Failed { why };
                        }
                    });
                }
            }
        }
    }
}

/// Everything the centre needs except what only the service knows (which boards
/// are paired, and this computer's id): main builds it, tests build their own.
pub struct UpdatesSetup {
    pub fetch: Arc<dyn Fetch>,
    pub relay: Arc<dyn RelayStarter>,
    pub cable: Arc<CableFn>,
    pub com_ports: Arc<dyn Fn() -> Vec<ComPort> + Send + Sync>,
    pub install: Arc<InstallFn>,
    pub source: String,
    pub this_version: String,
    pub trusted: Vec<[u8; 65]>,
    pub clock: Arc<dyn Clock>,
}

impl UpdatesSetup {
    /// The real thing: HTTPS from the release source (HIDFI_RELEASES overrides
    /// it), the serial ports, the system's opener for the installer.
    pub fn real() -> UpdatesSetup {
        UpdatesSetup {
            fetch: Arc::new(real::UreqFetch::new()),
            relay: Arc::new(real::Relay),
            cable: Arc::new(|plan, mac, link, img, table, journal, to, sh| {
                real::cable_job(plan, mac, link, img, table, journal, to, sh)
            }),
            com_ports: Arc::new(real::com_ports),
            install: Arc::new(|p: &Path| {
                super::install::install_and_restart(p).map_err(|why| {
                    // The person can still install it by hand.
                    open_path(p);
                    format!("{why}. The installer is open: install it from there")
                })
            }),
            source: std::env::var("HIDFI_RELEASES")
                .ok()
                .filter(|s| s.ends_with('/'))
                .unwrap_or_else(|| RELEASES.into()),
            this_version: env!("CARGO_PKG_VERSION").into(),
            trusted: trusted_keys(),
            clock: Arc::new(RealClock),
        }
    }

    pub fn into_env(self, dir: PathBuf, link_for: Arc<LinkFor>) -> CenterEnv {
        CenterEnv {
            fetch: self.fetch,
            link_for,
            relay: self.relay,
            cable: self.cable,
            com_ports: self.com_ports,
            install: self.install,
            source: self.source,
            dir,
            this_version: self.this_version,
            trusted: self.trusted,
            clock: self.clock,
        }
    }
}

/// Opens the downloaded installer with the system (Finder / Explorer / xdg-open),
/// when installing it in place could not be done.
fn open_path(p: &Path) {
    let p = p.as_os_str();
    #[cfg(target_os = "macos")]
    let _ = std::process::Command::new("open").arg(p).spawn();
    #[cfg(windows)]
    let _ = std::process::Command::new("explorer")
        .arg("/select,")
        .arg(p)
        .spawn();
    #[cfg(target_os = "linux")]
    let _ = std::process::Command::new("xdg-open")
        .arg(
            std::path::Path::new(p)
                .parent()
                .unwrap_or(std::path::Path::new(".")),
        )
        .spawn();
}

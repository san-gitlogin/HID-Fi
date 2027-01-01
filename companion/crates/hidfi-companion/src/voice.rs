//! Voice on this computer (D-36, D-90): the speech engine and the HTTPS identity the voice page needs.
//!
//! The engine and its model are part of this program (crate `hidfi-stt`): nothing is fetched, and it works without the internet.
//! It is loaded when somebody speaks (a tenth of a second) and let go when nobody has spoken for a while. The certificate is made
//! once and kept, so a phone accepts it once.

use hidfi_stream::voice::{Recognise, Voice};
use hidfi_stt::{Finder, Stt, SttError};
use std::path::Path;
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

/// So long after the last word the engine is let go: its 120 MB are of more use to somebody else then.
const REST: Duration = Duration::from_secs(600);

/// Up to v6.0 the speech model was a download of 148 MB in the app's folder. Nothing reads it any more.
pub fn clear_old_model(dir: &Path) {
    let d = dir.join("models");
    for f in [
        "ggml-base.en.bin",
        "ggml-base.en.part",
        "speech-finder-5.1.2.bin",
    ] {
        if std::fs::remove_file(d.join(f)).is_ok() {
            log::info!("voice: the old speech model {f} is gone, this version has its own");
        }
    }
    let _ = std::fs::remove_file(dir.join("speech-finder-5.1.2.bin"));
    let _ = std::fs::remove_dir(d); // only when nothing else is in it
}

/// This computer's HTTPS identity for the voice page, made once and kept (key file 0600).
pub fn tls_config(dir: &Path) -> Result<Arc<rustls::ServerConfig>, String> {
    let (cp, kp) = (dir.join("voice-tls.der"), dir.join("voice-tls.key"));
    let (cert, key) = match (std::fs::read(&cp), std::fs::read(&kp)) {
        (Ok(c), Ok(k)) => (c, k),
        _ => {
            let ck = rcgen::generate_simple_self_signed(vec!["hidfi-companion.local".to_string()])
                .map_err(|e| e.to_string())?;
            let (c, k) = (ck.cert.der().to_vec(), ck.signing_key.serialize_der());
            std::fs::write(&cp, &c).map_err(|e| e.to_string())?;
            std::fs::write(&kp, &k).map_err(|e| e.to_string())?;
            #[cfg(unix)]
            {
                use std::os::unix::fs::PermissionsExt;
                let _ = std::fs::set_permissions(&kp, std::fs::Permissions::from_mode(0o600));
            }
            (c, k)
        }
    };
    let provider = Arc::new(rustls::crypto::aws_lc_rs::default_provider());
    let cfg = rustls::ServerConfig::builder_with_provider(provider)
        .with_safe_default_protocol_versions()
        .map_err(|e| e.to_string())?
        .with_no_client_auth()
        .with_single_cert(
            vec![rustls::pki_types::CertificateDer::from(cert)],
            rustls::pki_types::PrivateKeyDer::Pkcs8(key.into()),
        )
        .map_err(|e| e.to_string())?;
    Ok(Arc::new(cfg))
}

/// One engine for the whole app: a phone and two Minis may speak at the same time.
struct Kept {
    now: Mutex<Option<(Arc<Stt>, Instant)>>,
    rest: Duration,
}
static KEPT: Kept = Kept::new(REST);
impl Kept {
    const fn new(rest: Duration) -> Kept {
        Kept {
            now: Mutex::new(None),
            rest,
        }
    }
    fn lock(&self) -> std::sync::MutexGuard<'_, Option<(Arc<Stt>, Instant)>> {
        self.now.lock().unwrap_or_else(|e| e.into_inner())
    }
    fn get(&'static self) -> Result<Arc<Stt>, String> {
        let mut k = self.lock();
        if let Some((s, used)) = k.as_mut() {
            *used = Instant::now();
            return Ok(s.clone());
        }
        let s = Arc::new(Stt::load().map_err(|e| e.to_string())?);
        *k = Some((s.clone(), Instant::now()));
        drop(k);
        // It looks after itself only while there is something to let go
        let _ = std::thread::Builder::new()
            .name("voice-rest".into())
            .spawn(move || loop {
                std::thread::sleep(self.rest / 4);
                let mut k = self.lock();
                match k.as_ref() {
                    Some((_, used)) if used.elapsed() < self.rest => {}
                    _ => {
                        *k = None;
                        return;
                    }
                }
            });
        Ok(s)
    }
    fn with<T>(&'static self, f: impl FnOnce(&Stt) -> Result<T, SttError>) -> Result<T, String> {
        let s = self.get()?;
        let r = f(&s);
        if let Some(k) = self.lock().as_mut() {
            k.1 = Instant::now();
        }
        r.map_err(|e| e.to_string())
    }
}

/// Speech to text for the dashboard's recordings.
pub fn recogniser() -> Recognise {
    Arc::new(|wav: &[u8]| {
        let pcm = hidfi_stt::wav_to_pcm(wav).map_err(|e| e.to_string())?;
        KEPT.with(|s| s.transcribe(&pcm))
    })
}

/// The same for what is said at a Mini.
pub fn for_minis() -> crate::minis::Engines {
    use hidfi_mini::judge::{Engine, Word};
    struct Real(Finder);
    impl Engine for Real {
        fn spoken(&mut self, pcm: &[f32]) -> Vec<(f32, f32)> {
            self.0.spoken(pcm).unwrap_or_else(|e| {
                log::warn!("Minis: {e}");
                vec![]
            })
        }
        fn write(&mut self, pcm: &[f32], names: &[String]) -> Vec<Word> {
            let w = KEPT.with(|s| s.hear(pcm, names)).unwrap_or_else(|e| {
                log::warn!("Minis: {e}");
                vec![]
            });
            let (w, word) = (w.into_iter(), |w: hidfi_stt::Word| Word {
                text: w.text,
                from: w.from,
                to: w.to,
            });
            w.map(word).collect()
        }
    }
    struct Here;
    impl crate::minis::line::Tasks for Here {
        fn begin(&self, board: &str, text: &str) -> Option<u32> {
            use hidfi_stream::task::{live, Start};
            live().offer(tag(board)?, Start::here(), text)
        }
        fn how(&self, board: &str, task: u32) -> hidfi_stream::task::How {
            hidfi_stream::task::live().how(tag(board).unwrap_or(0), task)
        }
        fn stop(&self, board: &str) -> bool {
            tag(board).is_some_and(|t| hidfi_stream::task::live().halt(t))
        }
        fn able(&self) -> bool {
            hidfi_stream::task::Start::here().is_some()
        }
        fn asks(&self, board: &str) -> bool {
            tag(board).is_some_and(|t| hidfi_stream::task::live().asks_aloud(t))
        }
    }
    /// As the screen's tickets name a board: its MAC as a number.
    fn tag(board: &str) -> Option<u64> {
        u64::from_str_radix(board, 16).ok()
    }
    crate::minis::Engines {
        tasks: Arc::new(Here),
        ready: Box::new(|| true),
        make: Box::new(|| {
            let f = Finder::new().map_err(|e| log::warn!("Minis: {e}")).ok()?;
            Some(Box::new(Real(f)) as Box<dyn Engine>)
        }),
    }
}

/// Everything the screen server needs to answer voice, or why not.
pub fn setup(dir: &Path, name: &str) -> Result<Voice, String> {
    Ok(Voice {
        tls: tls_config(dir)?,
        recognise: recogniser(),
        name: name.to_string(),
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_identity_is_made_once_and_kept() {
        let d = std::env::temp_dir().join(format!("hidfi-voice-{}", std::process::id()));
        std::fs::create_dir_all(&d).unwrap();
        tls_config(&d).unwrap();
        let first = std::fs::read(d.join("voice-tls.der")).unwrap();
        tls_config(&d).unwrap();
        assert_eq!(
            std::fs::read(d.join("voice-tls.der")).unwrap(),
            first,
            "a phone accepts it once"
        );
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            let m = std::fs::metadata(d.join("voice-tls.key"))
                .unwrap()
                .permissions()
                .mode()
                & 0o777;
            assert_eq!(m, 0o600);
        }
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    fn the_old_model_goes_and_nothing_else_does() {
        let d = tempfile::tempdir().unwrap();
        let m = d.path().join("models");
        std::fs::create_dir(&m).unwrap();
        for f in [
            "ggml-base.en.bin",
            "speech-finder-5.1.2.bin",
            "my own notes.txt",
        ] {
            std::fs::write(m.join(f), "x").unwrap();
        }
        std::fs::write(d.path().join("state.json"), "{}").unwrap();
        clear_old_model(d.path());
        clear_old_model(d.path());
        assert!(d.path().join("state.json").exists() && m.join("my own notes.txt").exists());
        assert_eq!(std::fs::read_dir(&m).unwrap().count(), 1);
        std::fs::remove_file(m.join("my own notes.txt")).unwrap();
        clear_old_model(d.path());
        assert!(!m.exists());
    }

    /// Loaded when somebody speaks, kept while they do, let go afterwards, and there again the next time.
    #[test]
    fn the_engine_is_let_go_when_nobody_speaks() {
        static K: Kept = Kept::new(Duration::from_secs(4));
        let quiet = vec![0.0; 16_000];
        assert!(K.lock().is_none());
        let begun = Instant::now();
        while begun.elapsed() < Duration::from_secs(6) {
            assert_eq!(K.with(|s| s.transcribe(&quiet)), Ok(String::new()));
            std::thread::sleep(Duration::from_millis(300));
            assert!(K.lock().is_some(), "somebody is still speaking");
        }
        let end = Instant::now() + Duration::from_secs(20);
        while K.lock().is_some() {
            assert!(Instant::now() < end, "it is never let go");
            std::thread::sleep(Duration::from_millis(100));
        }
        assert_eq!(K.with(|s| s.transcribe(&quiet)), Ok(String::new()));
    }

    #[test]
    fn a_recording_that_is_none_is_said_so() {
        assert!(recogniser()(b"hello").unwrap_err().contains("not a WAV"));
    }
}

//! Voice on this computer (D-36): the speech model and the HTTPS identity the voice page needs.
//!
//! The model (whisper base.en, 148 MB, MIT) is fetched once into the app's folder and checked
//! against its SHA-256 before it is ever loaded; it then recognises a spoken command in about
//! 130 ms on the M3 Pro (measured), offline. The certificate is made once and kept, so a phone
//! accepts it once.

use hidfi_stream::voice::{Recognise, Voice};
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex};

/// whisper.cpp's base.en, as published by its author (ggerganov/whisper.cpp on Hugging Face).
pub const MODEL_NAME: &str = "ggml-base.en.bin";
pub const MODEL_URL: &str =
    "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-base.en.bin";
pub const MODEL_SHA256: &str = "a03779c86df3323075f5e796cb2ce5029f00ec8869eee3fdfb897afe36c6d002";
const MODEL_CAP: usize = 200 * 1024 * 1024;

/// Where the model is kept: in the app's own folder.
pub fn model_path(dir: &Path) -> PathBuf {
    dir.join("models").join(MODEL_NAME)
}

const MODEL_LEN: u64 = 147_964_211;
/// Is there a file that can be the model? A look that costs nothing: [`model_ok`] reads all of it.
pub fn model_there(path: &Path) -> bool {
    std::fs::metadata(path).is_ok_and(|m| m.len() == MODEL_LEN)
}
/// The model, checked: `true` when the file there is exactly the published one. A piece at a time: it is 148 MB. Never on the
/// thread that starts the app (it took most of the start, 2026-12-31).
pub fn model_ok(path: &Path) -> bool {
    use sha2::{Digest, Sha256};
    use std::io::Read;
    let Ok(mut f) = std::fs::File::open(path) else {
        return false;
    };
    let (mut h, mut b) = (Sha256::new(), vec![0u8; 1 << 20]);
    loop {
        match f.read(&mut b) {
            Ok(0) => return hex::encode(h.finalize()) == MODEL_SHA256,
            Ok(n) => h.update(&b[..n]),
            Err(_) => return false,
        }
    }
}

/// Fetches the model once (background), checked before it is kept.
pub fn fetch_model(dir: &Path, fetch: &dyn crate::updates::Fetch) -> Result<PathBuf, String> {
    let path = model_path(dir);
    if model_ok(&path) {
        return Ok(path);
    }
    let bytes = fetch.get(MODEL_URL, MODEL_CAP)?;
    if hidfi_core::sha256_hex(&bytes) != MODEL_SHA256 {
        return Err("the speech model did not match its published checksum".into());
    }
    std::fs::create_dir_all(path.parent().unwrap()).map_err(|e| e.to_string())?;
    let tmp = path.with_extension("part");
    std::fs::write(&tmp, &bytes).map_err(|e| e.to_string())?;
    std::fs::rename(&tmp, &path).map_err(|e| e.to_string())?;
    Ok(path)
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

type Kept = Arc<Mutex<Option<hidfi_stt::Stt>>>;
/// One speech model for the whole app, 150 MB: a phone and a Mini take turns.
fn kept(path: &Path) -> Kept {
    static ALL: Mutex<Vec<(PathBuf, Kept)>> = Mutex::new(Vec::new());
    let mut a = ALL.lock().unwrap_or_else(|e| e.into_inner());
    if let Some(k) = a.iter().find(|k| k.0 == path) {
        return k.1.clone();
    }
    let k = Kept::default();
    a.push((path.into(), k.clone()));
    k
}
/// `f` with the model, loaded on first use and kept (loading takes a few seconds once).
fn with<T>(
    path: &Path,
    engine: &Kept,
    f: impl FnOnce(&hidfi_stt::Stt) -> Result<T, hidfi_stt::SttError>,
) -> Result<T, String> {
    let mut e = engine.lock().unwrap_or_else(|e| e.into_inner());
    if e.is_none() {
        if !path.exists() {
            return Err("voice is getting ready: the speech model (148 MB) is downloading once - try again in a minute".into());
        }
        *e = Some(hidfi_stt::Stt::load(path).map_err(|e| e.to_string())?);
    }
    f(e.as_ref().expect("just loaded")).map_err(|e| e.to_string())
}

/// Speech to text for the dashboard's recordings.
pub fn recogniser(dir: &Path) -> Recognise {
    let path = model_path(dir);
    let engine = kept(&path);
    Arc::new(move |wav: &[u8]| {
        let pcm = hidfi_stt::wav_to_pcm(wav).map_err(|e| e.to_string())?;
        with(&path, &engine, |s| s.transcribe(&pcm))
    })
}

/// The same model for what is said at a Mini.
pub fn for_minis(dir: &Path) -> crate::minis::Engines {
    struct Real(PathBuf, Kept, hidfi_stt::Vad);
    impl hidfi_mini::judge::Engine for Real {
        fn spoken(&mut self, pcm: &[f32]) -> Vec<(f32, f32)> {
            self.2.spoken(pcm).unwrap_or_else(|e| {
                log::warn!("Minis: {e}");
                vec![]
            })
        }
        fn write(&mut self, pcm: &[f32], hint: &str) -> String {
            with(&self.0, &self.1, |s| s.hear(pcm, hint)).unwrap_or_else(|e| {
                log::warn!("Minis: {e}");
                String::new()
            })
        }
    }
    let (dir, path) = (dir.to_path_buf(), model_path(dir));
    let p = path.clone();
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
        ready: Box::new(move || path.exists()),
        make: Box::new(move || {
            let k = kept(&p);
            let v = hidfi_stt::Vad::new(&dir)
                .map_err(|e| log::warn!("Minis: {e}"))
                .ok()?;
            // Load it now: the first sentence should not wait for it
            with(&p, &k, |_| Ok(()))
                .map_err(|e| log::warn!("Minis: {e}"))
                .ok()?;
            Some(Box::new(Real(p.clone(), k, v)) as Box<dyn hidfi_mini::judge::Engine>)
        }),
    }
}

/// Everything the screen server needs to answer voice, or why not.
pub fn setup(dir: &Path, name: &str) -> Result<Voice, String> {
    Ok(Voice {
        tls: tls_config(dir)?,
        recognise: recogniser(dir),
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
    fn a_model_that_is_not_the_published_one_is_never_used() {
        struct Bad;
        impl crate::updates::Fetch for Bad {
            fn get(&self, _: &str, _: usize) -> Result<Vec<u8>, String> {
                Ok(b"not the model".to_vec())
            }
        }
        let d = std::env::temp_dir().join(format!("hidfi-voice-m-{}", std::process::id()));
        assert!(fetch_model(&d, &Bad).unwrap_err().contains("checksum"));
        assert!(!model_path(&d).exists());
        let r = recogniser(&d);
        let silence: Vec<u8> = {
            let mut v =
                b"RIFF\0\0\0\0WAVEfmt \x10\0\0\0\x01\0\x01\0\x80\x3e\0\0\0\x7d\0\0\x02\0\x10\0data"
                    .to_vec();
            v.extend(&(16000u32 * 2).to_le_bytes());
            v.extend(vec![0u8; 32000]);
            v
        };
        assert!(r(&silence).unwrap_err().contains("getting ready"));
        let _ = std::fs::remove_dir_all(&d);
    }
}

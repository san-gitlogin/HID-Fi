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

/// The model, checked: `true` when the file there is exactly the published one.
pub fn model_ok(path: &Path) -> bool {
    std::fs::read(path).is_ok_and(|b| hidfi_core::sha256_hex(&b) == MODEL_SHA256)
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

/// Speech to text, the model loaded on first use and kept (loading takes a few seconds once).
pub fn recogniser(dir: &Path) -> Recognise {
    let path = model_path(dir);
    let engine: Arc<Mutex<Option<hidfi_stt::Stt>>> = Arc::default();
    Arc::new(move |wav: &[u8]| {
        let pcm = hidfi_stt::wav_to_pcm(wav).map_err(|e| e.to_string())?;
        let mut e = engine.lock().unwrap_or_else(|e| e.into_inner());
        if e.is_none() {
            if !path.exists() {
                return Err("voice is getting ready: the speech model (148 MB) is downloading once - try again in a minute".into());
            }
            *e = Some(hidfi_stt::Stt::load(&path).map_err(|e| e.to_string())?);
        }
        e.as_ref()
            .unwrap()
            .transcribe(&pcm)
            .map_err(|e| e.to_string())
    })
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

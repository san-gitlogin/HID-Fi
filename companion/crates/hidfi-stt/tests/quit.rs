//! A program that ends while the speech model is loaded ends quietly (docs/DECISIONS.md, D-49). Needs the model: HIDFI_STT_MODEL,
//! or the one the installed app downloaded; without it the test says so and passes.
use std::path::PathBuf;
use std::process::Command;

fn model() -> Option<PathBuf> {
    let there = std::env::var_os("HIDFI_STT_MODEL")
        .map(PathBuf::from)
        .or_else(|| {
            let home = PathBuf::from(std::env::var_os("HOME")?);
            Some(home.join("Library/Application Support/HID-Fi Companion/models/ggml-base.en.bin"))
        })?;
    there.is_file().then_some(there)
}

#[test]
fn ending_with_the_model_loaded_is_not_a_crash() {
    let Some(m) = model() else {
        eprintln!("skipped: no speech model here (HIDFI_STT_MODEL)");
        return;
    };
    let me = std::env::current_exe().unwrap();
    let file = format!("examples/quit_loaded{}", std::env::consts::EXE_SUFFIX);
    // Beside this test's folder; from cargo 1.101 on, some folders further up.
    let program = me
        .ancestors()
        .map(|d| d.join(&file))
        .find(|p| p.is_file())
        .unwrap_or_else(|| panic!("{file} is not built above {}", me.display()));
    for how in ["return", "exit", "busy"] {
        let o = Command::new(&program).arg(&m).arg(how).output().unwrap();
        let said = String::from_utf8_lossy(&o.stderr);
        assert!(
            o.status.success(),
            "{how}: {} {}",
            o.status,
            said.lines().last().unwrap_or("")
        );
    }
}

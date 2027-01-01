//! A program that ends while the speech model is loaded, even while it works, ends quietly (docs/DECISIONS.md, D-49).
use std::process::Command;

#[test]
fn ending_with_the_model_loaded_is_not_a_crash() {
    let me = std::env::current_exe().unwrap();
    let file = format!("examples/quit_loaded{}", std::env::consts::EXE_SUFFIX);
    // Beside this test's folder; from cargo 1.101 on, some folders further up.
    let program = me
        .ancestors()
        .map(|d| d.join(&file))
        .find(|p| p.is_file())
        .unwrap_or_else(|| panic!("{file} is not built above {}", me.display()));
    for how in ["return", "exit", "busy"] {
        let o = Command::new(&program).arg(how).output().unwrap();
        let said = String::from_utf8_lossy(&o.stderr);
        assert!(
            o.status.success(),
            "{how}: {} {}",
            o.status,
            said.lines().last().unwrap_or("")
        );
    }
}

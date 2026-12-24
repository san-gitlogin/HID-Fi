//! A command nested thousands of times is judged like any other: it must never bring the app down (a stack overflow cannot
//! be caught). On a thread as small as the app's own; the reports of a planted endless recursion led here (2026-12-24).
use hidfi_core::policy;

#[test]
fn a_command_nested_thousands_of_times_is_judged_and_never_a_crash() {
    let nested = [
        "sudo ",
        "env ",
        "nohup ",
        "time ",
        "command ",
        "! ",
        "$(",
        "(",
        "{ ",
        "xargs ",
        "bash -c ",
        "if ",
        "\"$(",
        "find . -exec ",
        "&{",
        "@(",
        "-not ",
        "foreach-object {",
        "`",
        "<(",
        "${x:-",
        "$((",
        "while ",
        "nice ",
        "echo a; ",
        "a | ",
        "eval ",
        "sh -c '",
        "try {",
        "[",
        "\"$x",
        "\\",
        "{",
        "case x in x) ",
        "f() { ",
    ];
    for p in nested {
        for n in [8, 200, 2000] {
            let t = p.repeat(n) + "ls";
            std::thread::Builder::new()
                .stack_size(2 << 20)
                .spawn(move || {
                    policy::shell(&t);
                    policy::powershell::judge(&t);
                    policy::reads_web(&t);
                    policy::powershell::reads_web(&t);
                    policy::commands_in(&t);
                })
                .unwrap()
                .join()
                .unwrap_or_else(|_| panic!("{p:?} x {n}"));
        }
    }
}

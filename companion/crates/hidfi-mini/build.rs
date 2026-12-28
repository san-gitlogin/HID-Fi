//! The rules of the Minis are one set of C++ headers, tested with planted faults in their own project and used unchanged by
//! the board, the Minis and this app. `cpp/mini.cpp` puts a plain C interface around them.
fn main() {
    let rules = "../../../hid_fi/src/mini";
    println!("cargo:rerun-if-changed=cpp/mini.cpp");
    println!("cargo:rerun-if-changed={rules}");
    let mut b = cc::Build::new();
    b.cpp(true)
        .std("c++17")
        .file("cpp/mini.cpp")
        .include(rules)
        .define("HM_OWN_CRYPTO", None)
        .warnings(false);
    // Nothing in there throws, and nothing thrown may ever cross into Rust.
    if b.get_compiler().is_like_msvc() {
        b.flag("/EHs-c-").define("_HAS_EXCEPTIONS", "0");
    } else {
        b.flag("-fno-exceptions").flag("-fno-rtti");
    }
    b.compile("hidfi_mini_rules");
}

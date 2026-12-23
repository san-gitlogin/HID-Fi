//! Which app is in front, as `press` asks it, and how long the asking takes. Reads only.
fn main() {
    let t = std::time::Instant::now();
    let f = hidfi_stream::front::front();
    println!("{:?} in {:?}", f, t.elapsed());
}

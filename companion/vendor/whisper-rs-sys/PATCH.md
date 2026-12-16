# whisper-rs-sys 0.15.0, patched for cross-building (D-36)

Two checks in `build.rs` asked about the **build machine** (`cfg!(target_os = ...)` in a build script) where they
meant the **target**: cross-building the Companion for Windows on a Mac linked Apple's `ggml-blas` and left out
Windows' `/utf-8` and `advapi32`. Both now read the target (`TARGET`), as the rest of the script already does.
Nothing else is changed. Drop this patch once upstream reads the target in both places.

And: when the target links the C runtime statically (`+crt-static`, as the Companion does on Windows - no runtime
DLL), whisper.cpp is built with `/MT` too (`CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded`); with the default `/MD` every C
function it calls stays unresolved at link time (seen cross-building, and the same on a Windows machine).

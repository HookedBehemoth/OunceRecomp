//! The game-free checks, one test binary: `cargo test` in ounce/ (`cargo test -p ounce-tests <name>` for some).

mod frame;
mod host_reads;
mod nvn;
mod patch_kinds;
mod python;
mod renderer;
mod source;
#[cfg(target_os = "linux")]   // (the harness is of fork, seccomp and /proc)
mod twin;

//! `ounce tool sdl [<dir>]`: the SDL3 every game's executable links (libs/src/host/media/hos_sdl.c calls it directly), so a
//! player's PC needs no SDL of its own.
//!
//! SDL 3.4.20, the pinned release tarball checked by SHA-256, built unmodified by clang against the build's sysroot
//! (sysroot.rs) as a static library. SDL loads its back ends at run time (X11, Wayland, PipeWire, PulseAudio, ALSA, udev,
//! D-Bus), so it needs their headers to build and nothing of them to link: the headers come from this PC's
//! `/usr/include` after the sysroot's (`-idirafter`), and the game's link against the sysroot makes a function that the
//! sysroot's glibc lacks a failed build.
//!
//! The result is `<dir>/<key>/`: `libSDL3.a`, `include/SDL3/` (its public headers), `LICENSE.txt` (zlib) and `sdl.txt`,
//! the recipe and its stamp. The default `<dir>` is the cache folder's `sdl/`, which `ounce build` makes when it is not
//! there; a release ships it as `prebuilt/sdl`.

use crate::fail;
use crate::fetch::{fetch, run, Pinned};
use sha2::{Digest, Sha256};
use std::path::{Path, PathBuf};
use std::process::Command;

const SDL: Pinned = Pinned {
    file: "SDL3-3.4.20.tar.gz",
    url: "https://github.com/libsdl-org/SDL/releases/download/release-3.4.20/SDL3-3.4.20.tar.gz",
    sha256: "f3bb06f55bed9557227a700af2ea62e49497ebdf58037732a731a5fb3ef8581f",
};

/// The static library the game links, in the recipe's folder
pub const LIB: &str = "libSDL3.a";
/// Its public headers (`<SDL3/SDL.h>`), in the recipe's folder
pub const INCLUDE: &str = "include";

/// A release's SDL under its sources' root (the AppImage's)
pub const PREBUILT: &str = "prebuilt/sdl";

const OPTIONS: &[&str] = &[
    "CMAKE_BUILD_TYPE=Release", "CMAKE_C_COMPILER=clang", "CMAKE_CXX_COMPILER=clang++", "SDL_SHARED=OFF", "SDL_STATIC=ON",
    "CMAKE_POSITION_INDEPENDENT_CODE=ON",
    "SDL_TEST_LIBRARY=OFF", "SDL_TESTS=OFF", "SDL_EXAMPLES=OFF", "SDL_DEPS_SHARED=ON", "SDL_INSTALL=OFF", "SDL_RPATH=OFF",
];

fn recipe() -> String {
    format!(
        "SDL as the game links it (ounce tool sdl), unmodified: {} sha256 {}\nsysroot: {}\ncmake: {}\nflags: -march=x86-64-v3 --sysroot -idirafter /usr/include; static\n",
        SDL.url,
        SDL.sha256,
        crate::sysroot::key(),
        OPTIONS.join(" ")
    )
}

pub fn key() -> String {
    let h = Sha256::digest(recipe().as_bytes());
    format!("SDL3-3.4.20-{:02x}{:02x}{:02x}{:02x}", h[0], h[1], h[2], h[3])
}

fn complete(dir: &Path) -> bool {
    std::fs::read_to_string(dir.join("sdl.txt")).is_ok_and(|t| t == recipe()) && dir.join(LIB).is_file() && dir.join(INCLUDE).join("SDL3/SDL.h").is_file()
}

/// The folder of this recipe's build under `dir`, built first unless it is there
pub fn ensure(dir: &Path, jobs: usize, sysroot: &Path) -> PathBuf {
    let out = dir.join(key());
    if complete(&out) {
        return out;
    }
    let t = std::time::Instant::now();
    let work = dir.join(format!("build-{}", std::process::id()));
    let _ = std::fs::remove_dir_all(&work);
    std::fs::create_dir_all(&work).unwrap_or_else(|e| fail(format!("{}: {e}", work.display())));
    let log = work.join("build.log");
    println!("sdl: building {} (the log is {})", out.display(), log.display());
    let tar = fetch(dir, &SDL, &log);
    let mut c = Command::new("tar");
    c.arg("-xf").arg(&tar).arg("-C").arg(&work);
    run(c, "the unpacking of SDL", &log);
    let (src, build) = (work.join(SDL.file.trim_end_matches(".tar.gz")), work.join("build"));
    let sr = format!("--sysroot={}", sysroot.display());
    let mut c = Command::new("cmake");
    c.args(["-G", "Ninja", "-S"]).arg(&src).arg("-B").arg(&build).args(OPTIONS.iter().map(|o| format!("-D{o}")));
    c.arg(format!("-DCMAKE_C_FLAGS=-march=x86-64-v3 {sr} -idirafter /usr/include"));
    run(c, "SDL's configure", &log);
    let mut c = Command::new("ninja");
    c.arg("-C").arg(&build).arg("-j").arg(jobs.to_string()).arg("SDL3-static");
    run(c, "SDL's build", &log);
    let stage = work.join("out");
    std::fs::create_dir_all(&stage).unwrap_or_else(|e| fail(e));
    std::fs::copy(build.join(LIB), stage.join(LIB)).unwrap_or_else(|e| fail(format!("{}: {e}", build.join(LIB).display())));
    std::fs::copy(src.join("LICENSE.txt"), stage.join("LICENSE.txt")).unwrap_or_else(|e| fail(e));
    let headers = stage.join(INCLUDE).join("SDL3");
    std::fs::create_dir_all(&headers).unwrap_or_else(|e| fail(e));
    for e in std::fs::read_dir(src.join("include/SDL3")).unwrap_or_else(|e| fail(e)).flatten() {
        std::fs::copy(e.path(), headers.join(e.file_name())).unwrap_or_else(|e| fail(e));
    }
    backends(&stage.join(LIB)).unwrap_or_else(|e| fail(e));
    std::fs::write(stage.join("sdl.txt"), recipe()).unwrap_or_else(|e| fail(e));
    let _ = std::fs::remove_dir_all(&out);
    std::fs::rename(&stage, &out).unwrap_or_else(|e| fail(format!("{}: {e}", out.display())));
    let _ = std::fs::remove_dir_all(&work);
    println!("sdl: {} ({:.1} MB) in {:.0} s", out.display(), std::fs::metadata(out.join(LIB)).map_or(0, |m| m.len()) as f64 / 1e6, t.elapsed().as_secs_f64());
    out
}

/// The libraries SDL loads at run time, each a back end its configure found headers for: a PC without some of the
/// headers builds an SDL without those back ends, and the build stops instead
const BACKENDS: &[&str] = &[
    "libX11.so.6", "libX11-xcb.so.1", "libXcursor.so.1", "libXext.so.6", "libXfixes.so.3", "libXi.so.6", "libXrandr.so.2",
    "libXss.so.1", "libXtst.so.6", "libxkbcommon.so.0", "libwayland-client.so.0", "libwayland-cursor.so.0",
    "libwayland-egl.so.1", "libdecor-0.so.0", "libpipewire-0.3.so.0", "libpulse.so.0", "libasound.so.2", "libjack.so.0",
    "libsndio.so.7", "libudev.so.1", "libdbus-1.so.3", "libusb-1.0.so.0", "libdrm.so.2", "libgbm.so.1", "liburing-ffi.so.2",
    "libfribidi.so.0", "libthai.so.0",
];

fn backends(lib: &Path) -> Result<(), String> {
    let data = std::fs::read(lib).map_err(|e| format!("{}: {e}", lib.display()))?;
    let has = |name: &str| data.windows(name.len() + 1).any(|w| w[..name.len()] == *name.as_bytes() && w[name.len()] == 0);
    let missing: Vec<&str> = BACKENDS.iter().copied().filter(|b| !has(b)).collect();
    if missing.is_empty() {
        return Ok(());
    }
    Err(format!("{}: SDL was built without the back ends that load {} (their headers were not found)", lib.display(), missing.join(", ")))
}

/// The SDL a build links: a release's under `root` (prebuilt/sdl), else this recipe's in the cache folder's `sdl/`,
/// built first unless it is there
pub fn find(root: &Path, cache_dir: &Path, jobs: usize, sysroot: &Path) -> PathBuf {
    let p = root.join(PREBUILT);
    if !p.join("sdl.txt").is_file() {
        return ensure(&cache_dir.join("sdl"), jobs, sysroot);
    }
    if !complete(&p) {
        fail(format!("{} is not this ounce's SDL (ounce tool sdl makes it)", p.display()));
    }
    p
}

pub fn command(args: &[String]) {
    let (mut dir, mut jobs) = (None::<PathBuf>, std::thread::available_parallelism().map_or(1, |n| n.get()));
    let mut it = args.iter();
    while let Some(a) = it.next() {
        match a.as_str() {
            "-j" => jobs = it.next().and_then(|v| v.parse().ok()).unwrap_or_else(|| fail("-j N")),
            _ if dir.is_none() && !a.starts_with('-') => dir = Some(a.into()),
            _ => fail("tool sdl [<dir>] [-j N]"),
        }
    }
    let config = crate::config();
    let dir = dir.unwrap_or_else(|| config.cache_dir().join("sdl"));
    let sysroot = crate::sysroot::find(&ounce_core::games::root().unwrap_or_else(|e| fail(e)), &config.cache_dir());
    println!("sdl: {}", ensure(&dir, jobs, &sysroot).display());
}
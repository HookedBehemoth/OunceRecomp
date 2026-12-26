//! The commands a user types: `ounce build <game>`, `ounce run <game>`, `ounce test <game>` and `ounce config`. Each
//! finds the game under the checkout's games/, its dump in the config and its folders in the layout (ounce_core).

use crate::{config, fail};
use ounce_core::config::Config;
use ounce_core::games::{self, Game};
use ounce_core::layout::{Kind, Layout};
use std::io::{BufRead, BufReader, Write};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};

/// The checkout, the game named by the first argument, and the arguments after it.
pub(crate) fn game_args<'a>(cmd: &str, args: &'a [String]) -> (Layout, Game, &'a [String]) {
    let root = games::root().unwrap_or_else(|e| fail(e));
    let Some(name) = args.first().filter(|a| !a.starts_with('-')) else {
        fail(format!("{cmd} <game>: the games are {}", games::list(&root).join(", ")))
    };
    let game = Game::load(&root, name).unwrap_or_else(|e| fail(e));
    (Layout::new(root, name), game, &args[1..])
}

/// Runs `cmd`, its output shown and appended to `log`; fails naming `what` and the log.
fn logged(mut cmd: Command, what: &str, log: &Path) {
    let prog = cmd.get_program().to_string_lossy().into_owned();
    let mut child = cmd.stdout(Stdio::piped()).stderr(Stdio::piped()).spawn().unwrap_or_else(|e| {
        fail(if e.kind() == std::io::ErrorKind::NotFound { format!("{what}: {prog} is not installed") } else { format!("{what}: {prog}: {e}") })
    });
    let file = std::fs::OpenOptions::new().create(true).append(true).open(log).unwrap_or_else(|e| fail(format!("{}: {e}", log.display())));
    let file = std::sync::Arc::new(std::sync::Mutex::new(file));
    let threads: Vec<_> = [
        Box::new(child.stdout.take().unwrap()) as Box<dyn std::io::Read + Send>,
        Box::new(child.stderr.take().unwrap()),
    ]
    .into_iter()
    .enumerate()
    .map(|(k, pipe)| {
        let file = file.clone();
        std::thread::spawn(move || {
            for line in BufReader::new(pipe).split(b'\n').map_while(Result::ok) {
                let _ = writeln!(file.lock().unwrap(), "{}", String::from_utf8_lossy(&line));
                if k == 0 {
                    let _ = writeln!(std::io::stdout(), "{}", String::from_utf8_lossy(&line));
                } else {
                    let _ = writeln!(std::io::stderr(), "{}", String::from_utf8_lossy(&line));
                }
            }
        })
    })
    .collect();
    for t in threads {
        let _ = t.join();
    }
    let st = child.wait().unwrap_or_else(|e| fail(e));
    if !st.success() {
        fail(format!("{what} failed ({st}); the log is {}", log.display()));
    }
}

/// A release's archives of the Meson build (appdir.rs ships them): each at its path in the build folder, the boundary's
/// inventory at its own, and the static libc++ in LIBCXX_FOLDER
pub const PREBUILT_LINK: &str = "prebuilt/link";
pub const LIBCXX_FOLDER: &str = "libcxx";
const LIBCXX_ARCHIVES: [&str; 2] = ["lib/libc++.a", "lib/libc++abi.a"];
/// The renderer's static library in a Meson build folder, and its Ninja target: its sources with the translator's and
/// zstd's objects (libs/src/vk/meson.build), which the game's executable links
pub const RENDERER_TARGET: &str = "libs/src/vk/libounce_renderer.a";
/// The PC below the runtime, the renderer and libs (libs/src/host/meson.build): on every system
pub const HOST_TARGET: &str = "libs/src/host/libhost.a";
/// What runs the game's program on it (libs/src/guest/meson.build)
pub const GUEST_TARGET: &str = "libs/src/guest/libguest.a";
/// The translated frame's archive (hrhost/), which the executable of a game with `spine` in its game.toml links; not
/// built on Windows yet
pub const MODULE_STATIC_TARGET: &str = "hrhost/libhrhost.a";
/// a twin build's (docs/twin.md): its replace entries run the game's body against libs' port at a sampled call
pub const MODULE_TWIN_TARGET: &str = "hrhost/libhrhost_twin.a";
/// a coverage build's (docs/ports.md#coverage): libs and hrhost with clang's profile counters, and hrhost's writer of them
pub const MODULE_COVERAGE_TARGET: &str = "hrhost/libhrhost_cov.a";
pub const NN_COVERAGE_TARGET: &str = "libs/libnn_cov.a";
/// the symbol of libs/src/ounce/ounce_Coverage.cpp that a coverage build's link asks for, so that its writer is linked
const COVERAGE_WRITER: &str = "hos_coverage";

/// clang's profile runtime (compiler-rt's), whose buffer writer libs/src/ounce/ounce_Coverage.cpp calls: from the clang that compiles
/// libs (libs/src/vk/meson/clang.ini), so that its counters' format is the runtime's
fn profile_runtime() -> PathBuf {
    let out = Command::new("clang++").arg("-print-runtime-dir").output().unwrap_or_else(|e| fail(format!("clang++ -print-runtime-dir: {e}")));
    let dir = PathBuf::from(String::from_utf8_lossy(&out.stdout).trim());
    // (the per-target folder's name, else the older lib/linux/ one's)
    let old = dir.parent().map(|d| d.join("linux/libclang_rt.profile-x86_64.a"));
    [Some(dir.join("libclang_rt.profile.a")), old].into_iter().flatten().find(|p| p.is_file()).unwrap_or_else(|| {
        fail(format!("no clang profile runtime (libclang_rt.profile.a) in {}: a coverage build needs compiler-rt's", dir.display()))
    })
}

/// The Vulkan headers the renderer is built with against the sysroot (where the system's /usr/include cannot be on
/// the path): the cache folder's `appimage/Vulkan-Headers-<version>`, fetched once (outside the sources: Meson takes no
/// absolute include folder inside them)
#[cfg_attr(windows, allow(dead_code))]
pub fn vulkan_headers(cache_dir: &Path, log: &Path) -> PathBuf {
    const VULKAN_HEADERS: crate::fetch::Pinned = crate::fetch::Pinned {
        file: "Vulkan-Headers-1.4.363.tar.gz",
        url: "https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/v1.4.363.tar.gz",
        sha256: "cbaf687d3c59b9666fe080e7f8396b6b4f4d344a768ee6b337c59852f4526b68",
    };
    let dl = cache_dir.join("appimage");
    let vk = dl.join(VULKAN_HEADERS.file.trim_end_matches(".tar.gz"));
    if !vk.join("include/vulkan/vulkan.h").is_file() {
        let tar = crate::fetch::fetch(&dl, &VULKAN_HEADERS, log);
        let mut c = Command::new("tar");
        c.arg("-xf").arg(&tar).arg("-C").arg(&dl);
        crate::fetch::run(c, "the unpacking of the Vulkan headers", log);
    }
    vk
}

/// The Meson build folder `dir` was set up with a native file that is gone (it moved with the renderer): Meson can neither
/// build in it nor reconfigure it
pub(crate) fn native_file_gone(dir: &Path) -> bool {
    let text = std::fs::read_to_string(dir.join("meson-private/cmd_line.txt")).unwrap_or_default();
    let line = text.lines().find(|l| l.starts_with("native_file")).unwrap_or("");
    line.split('\'').skip(1).step_by(2).any(|f| !Path::new(f).is_file())
}

/// The renderer's Meson build folder (work/renderer) set up: `meson setup` when it has no build.ninja yet, or again
/// (--reconfigure) when the options changed (`ounce-options.txt`). Returns the sysroot's libc++ the build uses, when
/// it has one. ounce build runs it, and tables.rs when a table is asked for before any build
pub(crate) fn renderer_setup(layout: &Layout, log: &Path, sysroot: Option<&Path>, jobs: usize) -> Option<PathBuf> {
    let dir = layout.renderer_build();
    let mut options = Vec::<String>::new();
    let mut cxx_dir = None::<PathBuf>;
    if cfg!(windows) {
        // (no system include folder holds the Vulkan headers on Windows: the Vulkan SDK's)
        let sdk = std::env::var_os("VULKAN_SDK").map(PathBuf::from).filter(|d| d.join("Include/vulkan/vulkan.h").is_file());
        let sdk = sdk.unwrap_or_else(|| fail("the Vulkan SDK is not installed (VULKAN_SDK names no Include/vulkan/vulkan.h): the renderer's build needs its headers"));
        options.push(format!("-Dvulkan_headers={}", sdk.display()));
        #[cfg(windows)]
        options.push(format!("-Dsdl_headers={}", crate::windows::sdl(&config().cache_dir()).display()));
        #[cfg(windows)]
        options.push(format!("-Dffmpeg_headers={}", crate::windows::ffmpeg(&config().cache_dir()).display()));
    } else if let Some(sr) = sysroot {
        let cache = config().cache_dir();
        #[cfg(not(windows))]
        {
            // (an older commit's Meson build may not know an option)
            let known = std::fs::read_to_string(layout.root.join("meson.options")).unwrap_or_default();
            if known.contains("'sdl_headers'") {
                options.push(format!("-Dsdl_headers={}", crate::sdl::find(&layout.root, &cache, jobs, sr).display()));
            }
            if known.contains("'ffmpeg_headers'") {
                options.push(format!("-Dffmpeg_headers={}", crate::ffmpeg::find(&layout.root, &cache, jobs, sr).display()));
            }
        }
        match crate::static_llvm::libcxx(&layout.root, &cache.join("libcxx"), sr, jobs, log) {
            Ok(cxx) => {
                options.extend([
                    format!("-Dsysroot={}", sr.display()),
                    format!("-Dlibcxx={}", cxx.display()),
                    format!("-Dvulkan_headers={}", vulkan_headers(&cache, log).display()),
                ]);
                cxx_dir = Some(cxx);
            }
            Err(e) => {
                println!(
                    "the renderer: no libc++ for the sysroot ({e}); it is built with the system's compiler libraries and headers, \
                     and the game links only if they need nothing newer than glibc {}.{} (install git and CMake for the sysroot build)",
                    crate::sysroot::GLIBC.0,
                    crate::sysroot::GLIBC.1
                );
                options.extend(["-Dsysroot=".into(), "-Dlibcxx=".into(), "-Dvulkan_headers=/usr".into()]);
            }
        }
    }
    let stamp = dir.join("ounce-options.txt");
    let have = std::fs::read_to_string(&stamp).ok();
    let want = options.join("\n");
    let gone = native_file_gone(&dir);
    if gone || !dir.join("build.ninja").is_file() || have.as_deref() != Some(want.as_str()) {
        // (asked only when Meson sets the folder up: a build that only runs Ninja names a missing ninja itself, logged)
        for (tool, why) in [("meson", "the renderer's build"), ("ninja", "the renderer's build"), ("clang++", "the renderer's compiler (libs/src/vk/meson/clang.ini)")] {
            if Command::new(tool).arg("--version").stdout(Stdio::null()).stderr(Stdio::null()).status().is_err() {
                fail(format!("{tool} is not installed: {why} needs it"));
            }
        }
        let mut c = Command::new("meson");
        c.current_dir(&layout.root).arg("setup").arg("--native-file").arg(renderer_folder(&layout.root).to_string() + "/meson/clang.ini").arg(&dir);
        if dir.join("build.ninja").is_file() {
            // (Meson checks a reconfigure's options against those the folder was set up with: a new one needs a fresh folder)
            let names = |text: &str| text.lines().map(|l| l.split('=').next().unwrap_or(l).to_string()).collect::<Vec<_>>();
            let how = if !gone && names(have.as_deref().unwrap_or("")) == names(&want) { "--reconfigure" } else { "--wipe" };
            println!("the renderer: its options or its folder changed, meson setup {how} (a whole rebuild)");
            c.arg(how);
        }
        c.args(&options);
        logged(c, "meson setup", log);
        std::fs::write(&stamp, &want).unwrap_or_else(|e| fail(format!("{}: {e}", stamp.display())));
    }
    cxx_dir
}

/// What the executable links of the Meson build, and the C++ library it was built with, whose headers the host's own C++
/// files take too (host.rs; None: the system's)
struct Archives {
    libs: Vec<String>,
    libcxx: Option<PathBuf>,
}

/// The renderer: a release's prebuilt one, else Meson and Ninja in the checkout's work/renderer: the same build for
/// every game. On Linux it is built as the release's is, against the sysroot (`sysroot`), libc++ (static_llvm.rs
/// `libcxx`) and the pinned Vulkan headers, so it needs no symbol version the sysroot lacks; the game's link resolves
/// every reference it makes. Without libc++ (no git or CMake) it falls back to
/// the system's compiler libraries and headers, and links only if they need nothing newer than the sysroot's glibc.
/// renderer_setup sets its folder up (a change of its options reconfigures and rebuilds it). On Windows: the
/// Vulkan SDK's headers (VULKAN_SDK). Returns the static libraries the executable links: the renderer's, libs' with
/// host, and
/// hrhost's when `spine` asks for it (the same build: its options and its C++ library; not on Windows); a twin build's
/// is libhrhost_twin.a, a coverage build's libhrhost_cov.a and libnn_cov.a with clang's profile runtime.
fn renderer(layout: &Layout, log: &Path, sysroot: Option<&Path>, jobs: usize, spine: bool) -> Archives {
    let spine = spine && !cfg!(windows);
    if layout.kind != Kind::Normal && !spine {
        fail("build: a twin or coverage build is of hrhost's libs: the game has no spine (game.toml), or this is Windows");
    }
    // (a release ships them built: no Meson, Ninja or C++ compiler on a player's PC)
    let prebuilt = layout.root.join(PREBUILT_LINK);
    if prebuilt.is_dir() {
        if matches!(layout.kind, Kind::Twin | Kind::Coverage) {
            fail("build: a release has no twin or coverage build: it needs a checkout");
        }
        println!("the renderer and libs: {} (prebuilt)", prebuilt.display());
        if spine {
            crate::tables::take_inventory(layout, &prebuilt);
        }
        let cxx = prebuilt.join(LIBCXX_FOLDER);
        return Archives { libs: linked(&prebuilt, &link_archives(layout.kind, spine), Some(&cxx)), libcxx: Some(cxx) };
    }
    let dir = layout.renderer_build();
    let cxx_dir = renderer_setup(layout, log, sysroot, jobs);
    let mut archives = link_archives(layout.kind, spine);
    // (an older commit's reference build (ounce check, statecmp) has not every one)
    archives.retain(|a| ![HOST_TARGET, GUEST_TARGET].contains(a) || layout.root.join(a).with_file_name("meson.build").is_file());
    if renderer_folder(&layout.root) == OLD_RENDERER_FOLDER {
        archives.iter_mut().filter(|a| **a == RENDERER_TARGET).for_each(|a| *a = OLD_RENDERER_TARGET);
    }
    let mut ninja_targets = archives.clone();
    // (the boundary's inventory, which every build of the game's lift reads, a twin build's too: its own step
    // writes none; a tree from before the tables left git writes it into games/<game>/, tables.rs)
    if spine && crate::tables::legacy(layout).is_none() {
        ninja_targets.push(crate::tables::INVENTORY_TARGET);
    }
    let mut c = Command::new("ninja");
    c.arg("-C").arg(&dir).arg("-j").arg(jobs.to_string()).args(&ninja_targets);
    logged(c, "the build of renderer and libs", log);
    // (the tables made from libs' declarations, in work/<game>/: the inventory's copy, then the ports map)
    if spine {
        let inv = crate::tables::take_inventory(layout, &dir);
        crate::tables::write_ports(layout, &inv);
    }
    let mut libs = linked(&dir, &archives, cxx_dir.as_deref());
    if layout.kind == Kind::Coverage {
        libs.push(profile_runtime().to_string_lossy().into_owned());
        libs.push(format!("--undefined={COVERAGE_WRITER}"));
    }
    Archives { libs, libcxx: cxx_dir }
}

/// The archives of the Meson build that a game's executable links, as Ninja names them, in the link's order. The one list
/// of them: a build makes and links these, and a release ships these (ship_link)
pub fn link_archives(kind: Kind, spine: bool) -> Vec<&'static str> {
    let (module, nn) = match kind {
        Kind::Normal | Kind::Statecmp => (MODULE_STATIC_TARGET, "libs/libnn.a"),
        Kind::Twin => (MODULE_TWIN_TARGET, "libs/libnn.a"),
        Kind::Coverage => (MODULE_COVERAGE_TARGET, NN_COVERAGE_TARGET),
    };
    let mut archives = vec![RENDERER_TARGET];
    if spine {
        archives.push(module);
    }
    archives.extend(["libs/libounce.a", nn, GUEST_TARGET, HOST_TARGET]);
    archives
}

/// The renderer's folder before it moved to libs, and its archive there
const OLD_RENDERER_FOLDER: &str = "renderer";
const OLD_RENDERER_TARGET: &str = "renderer/libounce_renderer.a";

/// The renderer's folder: an older commit's reference build (ounce check, statecmp) has it at the tree's top
fn renderer_folder(root: &Path) -> &'static str {
    if root.join(OLD_RENDERER_FOLDER).join("meson.build").is_file() { OLD_RENDERER_FOLDER } else { "libs/src/vk" }
}

/// What the link takes of the build folder `dir` (or a release's), then the C++ library's archives
fn linked(dir: &Path, archives: &[&str], cxx: Option<&Path>) -> Vec<String> {
    let mut libs: Vec<PathBuf> = archives.iter().map(|a| dir.join(a)).collect();
    match cxx {
        Some(cxx) => libs.extend(LIBCXX_ARCHIVES.iter().map(|a| cxx.join(a))),
        None => libs.push("-lstdc++".into()),
    }
    libs.iter().map(|l| l.to_string_lossy().into_owned()).collect()
}

/// A release's PREBUILT_LINK folder `to`, from the build folder `dir` and the libc++ it was built with: what linked()
/// names there, and what a build reads beside it (the inventory, libc++'s headers for the host's C++). Meson's archives are
/// thin, an index of the object files' paths: each is written whole
pub fn ship_link(dir: &Path, libcxx: &Path, to: &Path) -> Result<(), String> {
    let folder_of = |p: &Path| p.parent().map_or(Ok(()), |d| std::fs::create_dir_all(d).map_err(|e| format!("{}: {e}", d.display())));
    for archive in link_archives(Kind::Normal, true) {
        let out = to.join(archive);
        folder_of(&out)?;
        // (from the build folder: the paths in a thin archive are relative to it. `ar -M` reads a name up to a blank)
        let script = format!("CREATE whole.a.tmp\nADDLIB {archive}\nSAVE\nEND\n");
        let mut c = Command::new("ar").arg("-M").current_dir(dir).stdin(Stdio::piped()).spawn().map_err(|e| format!("ar (binutils): {e}"))?;
        c.stdin.take().map_or(Ok(()), |mut i| i.write_all(script.as_bytes())).map_err(|e| format!("ar: {e}"))?;
        let status = c.wait().map_err(|e| format!("ar: {e}"))?;
        let whole = dir.join("whole.a.tmp");
        if !status.success() || !whole.is_file() {
            return Err(format!("ar -M: {archive} was not written whole ({status})"));
        }
        std::fs::copy(&whole, &out).and_then(|_| std::fs::remove_file(&whole)).map_err(|e| format!("{}: {e}", out.display()))?;
    }
    let inventory = to.join(crate::tables::INVENTORY_TARGET);
    folder_of(&inventory)?;
    std::fs::copy(dir.join(crate::tables::INVENTORY_TARGET), &inventory).map_err(|e| format!("{}: {e}", inventory.display()))?;
    for part in LIBCXX_ARCHIVES.iter().copied().chain(["include"]) {
        crate::appdir::copy(&libcxx.join(part), &to.join(LIBCXX_FOLDER).join(part), &|_| false)?;
    }
    Ok(())
}

/// `ounce build <game> [-j N] [--gen-parts]`, or `ounce build <game> --out <dir> --dump <src> [--quality q]`: the
/// renderer and FFmpeg (ffmpeg.rs), then the lift, the compiles and the link (`ounce tool build` as a child, its output in build.log).
pub fn build(args: &[String]) {
    let (mut layout, game, rest) = game_args("build", args);
    let config = config();
    let (mut out, mut dump, mut pass) = (None::<PathBuf>, None::<String>, Vec::<String>::new());
    let mut wrap = None::<String>;
    let mut jobs = config.jobs();
    let mut it = rest.iter();
    while let Some(a) = it.next() {
        let mut val = || it.next().cloned().unwrap_or_else(|| fail(format!("{a} wants a value")));
        match a.as_str() {
            "-j" => jobs = Some(val().parse().unwrap_or_else(|_| fail("-j N"))),
            "--out" => out = Some(val().into()),
            "--dump" => dump = Some(val()),
            "--quality" => pass.extend(["--quality".into(), val()]),
            "--gen-parts" | "--progress" | "--shaders" => pass.push(a.clone()),
            "--twin" => layout.kind = Kind::Twin,
            "--coverage" => layout.kind = Kind::Coverage,
            "--statecmp" => (layout.kind, wrap) = (Kind::Statecmp, Some(val())),
            _ => fail(format!("build: what is {a}? (ounce help)")),
        }
    }
    if out.is_some() != dump.is_some() {
        fail("build: --out and --dump go together (a player's game folder made from a dump)");
    }
    if layout.kind != Kind::Normal && out.is_some() {
        fail("build: --twin, --coverage and --statecmp are the checkout's builds beside the normal one (work/<game>-twin/, -coverage/, -statecmp/), not a player's game folder");
    }
    // (--statecmp: the functions whose f_ the lift wraps, by label or address, statecmp.rs)
    if let Some(w) = &wrap {
        let addrs = crate::statecmp::entries(&game.dir, w).unwrap_or_else(|e| fail(format!("build --statecmp: {e}")));
        pass.extend(["--wrap".into(), addrs.iter().map(|a| format!("{a:#x}")).collect::<Vec<_>>().join(",")]);
    }
    // (the checkout's own plain build says what it is of, current.rs)
    let plain = layout.kind == Kind::Normal && out.is_none() && pass.is_empty();
    let sources = if plain { crate::current::sources(&layout.root) } else { None };
    // (a missing dump stops the build before anything runs)
    let exefs = if dump.is_none() { Some(config.dump(&game.name).unwrap_or_else(|e| fail(e)).join("exefs")) } else { None };
    std::fs::create_dir_all(layout.work()).unwrap_or_else(|e| fail(format!("{}: {e}", layout.work().display())));
    let log = layout.build_log();
    std::fs::write(&log, "").unwrap_or_else(|e| fail(format!("{}: {e}", log.display())));
    // (Linux: the sysroot, the renderer, FFmpeg and SDL built against it; Windows: MSVC's, and the pinned FFmpeg and SDL, windows.rs)
    #[cfg(windows)]
    let sysroot = None::<PathBuf>;
    #[cfg(not(windows))]
    let sysroot = Some(crate::sysroot::find(&layout.root, &config.cache_dir()));
    let threads = jobs.unwrap_or_else(|| std::thread::available_parallelism().map_or(1, |n| n.get()));
    let Archives { libs: static_libs, libcxx } = renderer(&layout, &log, sysroot.as_deref(), threads, game.spine);
    #[cfg(windows)]
    let ffmpeg = crate::windows::ffmpeg(&config.cache_dir());
    #[cfg(not(windows))]
    let ffmpeg = crate::ffmpeg::find(&layout.root, &config.cache_dir(), jobs.unwrap_or_else(|| std::thread::available_parallelism().map_or(1, |n| n.get())), sysroot.as_ref().unwrap());
    let s = |p: &Path| p.to_string_lossy().into_owned();
    let mut a: Vec<String> = vec!["tool".into(), "build".into()];
    match (&out, &dump) {
        (Some(o), Some(d)) => a.extend([s(o), "--dump".into(), d.clone()]),
        _ => a.extend([s(&layout.game_dir()), "--exefs".into(), s(exefs.as_ref().unwrap()), "--gen".into(), s(&layout.lift_dir())]),
    }
    a.extend(["--ffmpeg".into(), s(&ffmpeg), "--game".into(), s(&game.dir), "--root".into(), s(&layout.root)]);
    a.extend(["--obj".into(), s(&layout.obj_dir())]);
    for lib in &static_libs {
        a.extend(["--static-lib".into(), lib.clone()]);
    }
    if let Some(r) = &sysroot {
        a.extend(["--sysroot".into(), s(r)]);
    }
    if let Some(c) = &libcxx {
        a.extend(["--libcxx".into(), s(c)]);
    }
    // (the SDL the executable links: Linux the pinned recipe's static library (sdl.rs), Windows the pinned build's import
    // library, windows.rs)
    #[cfg(windows)]
    let sdl = crate::windows::sdl(&config.cache_dir());
    #[cfg(not(windows))]
    let sdl = crate::sdl::find(&layout.root, &config.cache_dir(), threads, sysroot.as_deref().unwrap());
    a.extend(["--sdl".into(), s(&sdl)]);
    if let Some(j) = jobs {
        a.extend(["-j".into(), j.to_string()]);
    }
    a.extend(pass);
    let mut c = Command::new(std::env::current_exe().unwrap_or_else(|e| fail(e)));
    c.args(&a);
    logged(c, "the build", &log);
    #[cfg(not(windows))]
    weak_check(&layout, &static_libs, &layout.obj_dir(), &out.as_deref().map_or(layout.game_dir(), |o| o.to_path_buf()).join(&game.exe), &log);
    if out.is_none() {
        crate::current::mark(&layout, &game, sources.as_deref());
    }
    println!("built {}; the log is {}", out.as_deref().map_or(layout.game_dir(), |o| o.to_path_buf()).display(), log.display());
}

/// The weak bodies of libs' that the executable's link kept (weakcheck.rs): one that hrhost/weak_allowed.txt does not
/// list fails the build. The link drops unused sections (--gc-sections, link.rs), so a weak body in a member it
/// extracted that its report (in the folder `report`) does not say it dropped is one the game can run. And libs' weak references that the executable (`exe`) does not define, which are 0 at run time: one
/// the link keeps fails, one in dropped code unless hrhost/weak_undefined_allowed.txt lists it
#[cfg(not(windows))]
fn weak_check(layout: &Layout, static_libs: &[String], report: &Path, exe: &Path, log: &Path) {
    let report = (report.join(crate::link::LINK_GC), report.join(crate::link::LINK_EXTRACTED));
    let Some(libs) = static_libs.iter().find(|l| l.ends_with("libs/libnn.a") || l.ends_with(NN_COVERAGE_TARGET)) else { return };
    let undefined = layout.root.join("hrhost/weak_undefined_allowed.txt");
    let r = crate::weakcheck::check(Path::new(libs), (&report.0, &report.1), &layout.root.join("hrhost/weak_allowed.txt"), "the executable", Some((exe, &undefined)));
    let (ok, lines) = match r {
        Ok(l) => (true, l),
        Err(l) => (false, l),
    };
    let text = lines.join("\n") + "\n";
    if let Ok(mut f) = std::fs::OpenOptions::new().create(true).append(true).open(log) {
        let _ = f.write_all(text.as_bytes());
    }
    if ok {
        print!("{text}");
    } else {
        eprint!("{text}");
        fail(format!("the weak check of the executable's link failed; the log is {}", log.display()));
    }
}

/// `key=value`
pub(crate) fn switch(v: &str) -> (String, String) {
    let (k, v) = v.split_once('=').unwrap_or_else(|| fail(format!("--set {v}: key=value")));
    (k.to_string(), v.to_string())
}

/// `--stop <at>[,<anchor>[,<scenario>]]`: where the run ends itself (ounce_core::run::Stop)
fn stop_arg(v: &str) -> ounce_core::run::Stop {
    let n: Vec<u64> = v.split(',').map(|x| x.parse().unwrap_or_else(|_| fail(format!("--stop {v}: <at>[,<anchor>[,<scenario>]] in presents")))).collect();
    if n.is_empty() || n.len() > 3 {
        fail(format!("--stop {v}: <at>[,<anchor>[,<scenario>]] in presents"));
    }
    ounce_core::run::Stop { at: n[0], anchor: n.get(1).copied().unwrap_or(0), scenario: n.get(2).copied().unwrap_or(0) }
}

/// `ounce run <game> ...`
pub fn run(args: &[String]) {
    let (mut layout, game, rest) = game_args("run", args);
    let config = config();
    let mut o = ounce_core::run::Options::default();
    let mut it = rest.iter();
    while let Some(a) = it.next() {
        let mut val = || it.next().cloned().unwrap_or_else(|| fail(format!("{a} wants a value")));
        match a.as_str() {
            "--headless" => o.headless = true,
            "--seconds" => o.seconds = Some(val().parse().unwrap_or_else(|_| fail("--seconds N"))),
            "--hang" => o.hang = Some(val().parse().unwrap_or_else(|_| fail("--hang SECONDS"))),
            "--max-presents" => o.max_presents = Some(val().parse().unwrap_or_else(|_| fail("--max-presents N"))),
            "--record" => o.record = Some(val()),
            "--replay" => o.replay = Some(val()),
            "--bench" => o.bench = Some(val().parse().unwrap_or_else(|_| fail("--bench <frames>"))),
            "--shots" => o.shot_every = Some(val().parse().unwrap_or_else(|_| fail("--shots <every N presents>"))),
            "--name" => o.name = Some(val()),
            "--stop" => o.stop = Some(stop_arg(&val())),
            "--set" => o.set.push(switch(&val())),
            "--build" => o.build = Some(PathBuf::from(val())),
            "--like" => o.like = Some(PathBuf::from(val())),
            "--saves" => o.saves = Some(PathBuf::from(val())),
            "--superluminal" => o.superluminal = Some(PathBuf::from(val())),
            "--core" => o.core = true,
            "--twin" => layout.kind = Kind::Twin,
            "--coverage" => layout.kind = Kind::Coverage,
            _ => fail(format!("run: what is {a}? (ounce help)")),
        }
    }
    if o.record.is_some() && o.replay.is_some() {
        fail("run: --record or --replay, not both");
    }
    crate::exclusive::wait_memory(config.run_mem_gb() << 10);
    let r = ounce_core::run::run(&layout, &config, &game, &o).unwrap_or_else(|e| fail(e));
    println!("{}; the log is {}", r.summary, r.dir.join("log.txt").display());
    if let Some(c) = crate::crash::write(&layout, &game, &r.dir, Some(&r.summary)) {
        let first = crate::crash::summary(&r.dir).and_then(|s| s.into_iter().next()).unwrap_or_default();
        println!("{first}; the crash report is {}", c.display());
    }
    if o.bench.is_some() {
        let log = std::fs::read_to_string(r.dir.join("log.txt")).unwrap_or_default();
        for l in log.lines().filter(|l| l.contains("bench: ") && !l.contains("not ready") && !l.contains("bench: messages")) {
            println!("{}", l.split_once("] ").map_or(l, |x| x.1));
        }
    }
}

/// `ounce test <game> [--name T] [--golden | --golden-reset] [--keep-shots] [--set NAME=VALUE]...`: the smoke test T
/// of games/<game>/tests.toml (without --name: its default tests, in turn). One headless run each with the test's
/// settings, then the verdict (smoke.rs) against the data folder's `<game>/golden/<T>/` (--golden adds the run to the
/// golden set, --golden-reset starts the set with it). `--golden-kept` adds the test's last run, kept with --keep-shots
/// and checked by eye, without a new run. Exits 0 when every test passes.
pub fn test(args: &[String]) {
    let (layout, game, rest) = game_args("test", args);
    let config = config();
    let (mut names, mut golden, mut reset, mut keep, mut set) = (game.default_tests.clone(), false, false, false, Vec::new());
    let (mut kept, mut core, mut run_name, mut build) = (false, false, None::<String>, None::<PathBuf>);
    let (mut times, mut against, mut exclusive, mut full, mut hang) = (1, None::<String>, false, false, None::<u64>);
    let mut it = rest.iter();
    while let Some(a) = it.next() {
        let mut val = || it.next().cloned().unwrap_or_else(|| fail(format!("{a} wants a value")));
        match a.as_str() {
            "--name" => names = vec![val()],
            "--golden" => golden = true,
            "--golden-reset" => (golden, reset) = (true, true),
            "--keep-shots" => keep = true,
            "--golden-kept" => kept = true,
            "--core" => core = true,
            "--run" => run_name = Some(val()),
            "--build" => build = Some(PathBuf::from(val())),
            "--set" => set.push(switch(&val())),
            "--hang" => hang = Some(val().parse().unwrap_or_else(|_| fail("--hang SECONDS"))),
            // (N threads of the run's own spin, as other programs load the PC: debug.stress)
            "--stress" => set.push(switch(&format!("debug.stress={}", val().parse::<u32>().unwrap_or_else(|_| fail("--stress N"))))),
            "--repeat" => times = val().parse().ok().filter(|n| *n > 0).unwrap_or_else(|| fail("--repeat N")),
            "--against" => against = Some(val()),
            "--full" => full = true,
            // (left in only with --repeat and --against, whose runs take the lock each: main.rs exclusive_flags)
            "--exclusive" => exclusive = true,
            _ => fail(format!("test: what is {a}? (ounce help)")),
        }
    }
    let tests: Vec<&str> = game.tests.keys().map(String::as_str).collect();
    if tests.is_empty() {
        fail(format!("test: {} has no smoke tests (games/{}/tests.toml)", game.name, game.name));
    }
    if names.is_empty() {
        fail(format!("test: games/{}/tests.toml names no default test: pass --name, one of {}", game.name, tests.join(", ")));
    }
    if names.len() > 1 && (golden || kept) {
        fail(format!("test: --golden and --golden-kept are for one test: pass --name, one of {}", names.join(", ")));
    }
    if names.len() > 1 && run_name.is_some() {
        fail(format!("test: --run names one test's run folder: pass --name, one of {}", names.join(", ")));
    }
    if times > 1 || against.is_some() {
        if golden || kept || keep || core || run_name.is_some() {
            fail("test: --repeat and --against go with --name, --build and --set only");
        }
        if let Some(n) = names.iter().find(|n| !game.tests.contains_key(*n)) {
            fail(format!("test: no test {n} for {}: one of {}", game.name, tests.join(", ")));
        }
        crate::repeat::command(&layout, &game, &crate::repeat::Opts { names, times, against, build, set, exclusive });
    }
    let mut pass = true;
    for name in &names {
        // (the run folder: test-<name>, or --run's, so a check's run leaves the test's own alone)
        let run_name = run_name.clone().unwrap_or_else(|| format!("test-{name}"));
        let Some(t) = game.tests.get(name) else {
            fail(format!("test: no test {name} for {} (games/{}/tests.toml has {})", game.name, game.name, tests.join(", ")))
        };
        if names.len() > 1 {
            println!("== {name}");
        }
        let span = crate::smoke::Span {
            skip: t.smoke_skip as u64,
            last: t.smoke_last.map(u64::from),
            window: t.smoke_window as u64,
            max_glyph_up: t.max_glyph_up,
            cells_bad: t.cells_bad.unwrap_or(crate::smoke::CELLS_BAD),
        };
        let gd = layout.golden(&config).join(name);
        if kept {
            let dir = layout.run_dir(&run_name);
            if !dir.join("shots").is_dir() {
                fail(format!("test: {} has no shots (run with --keep-shots first)", dir.display()));
            }
            let (lines, _) = crate::smoke::verdict(&dir, &gd, span, true, false).unwrap_or_else(|e| fail(e));
            for l in &lines {
                println!("{l}");
            }
            return;
        }
        let mut o = test_options(&game, name, t, &gd, &set, run_name, core);
        o.build = build.clone();
        o.hang = hang.or(o.hang);
        // (a folder given is another's: a player's has its pack)
        if o.build.is_none() {
            crate::shaders::dev(&layout.root, &config, &game.name, &layout.game_dir()).unwrap_or_else(|e| fail(format!("test: the shaders: {e}")));
        }
        crate::exclusive::wait_memory(test_need_mb(&config, &gd));
        let r = ounce_core::run::run(&layout, &config, &game, &o).unwrap_or_else(|e| fail(e));
        std::fs::write(r.dir.join("run.out"), format!("{}\n", r.summary)).unwrap_or_else(|e| fail(e));
        crate::crash::write(&layout, &game, &r.dir, Some(&r.summary));
        // (the saves and caches the run made)
        let _ = std::fs::remove_dir_all(r.dir.join("user"));
        let (lines, ok) = crate::smoke::verdict(&r.dir, &gd, span, golden, reset).unwrap_or_else(|e| fail(e));
        let report = r.dir.join("verdict.txt");
        let _ = std::fs::write(&report, lines.join("\n") + "\n");
        // (a pass in short; a failure, a golden run's record and --full whole)
        if ok && !golden && !full {
            println!("{name}: {}", crate::smoke::brief(&lines));
            println!("the whole verdict: {}", report.display());
            println!("{}", crate::smoke::last_line(&lines));
        } else {
            for l in &lines {
                println!("{l}");
            }
        }
        // (a run whose pictures fail keeps them: one that fails once in many runs shows what was wrong)
        let pictures_failed = !ok && crate::smoke::last_line(&lines).contains("pictures");
        if pictures_failed {
            println!("its pictures are kept: {}", r.dir.join("shots").display());
        } else if !keep && !golden {
            let _ = std::fs::remove_dir_all(r.dir.join("shots"));
        }
        pass &= ok;
    }
    std::process::exit(if pass { 0 } else { 1 });
}

/// The memory a test's run needs free before it starts (MB): its golden runs' peak RSS and `limits.run_mem_margin_gb`,
/// else `limits.run_mem_gb` (exclusive::wait_memory)
pub(crate) fn test_need_mb(config: &ounce_core::config::Config, gd: &Path) -> u64 {
    match crate::smoke::golden_peak_rss_mb(gd) {
        Some(peak) => peak + (config.run_mem_margin_gb() << 10),
        None => config.run_mem_gb() << 10,
    }
}

/// Presents a test's run goes past the last one its verdict needs: the shot taken at a present is written three
/// presents later, and the counts line of a present is logged as it is shown
const STOP_MARGIN: u64 = 30;

/// Where a test's run ends : soon after the last present its verdict
/// needs, the latest of its last shot compared (smoke_last; counted from the anchor when it has one, stop_anchor), the
/// flicker check's last present, the scenario's end (stop_scenario) and the golden runs' last counts line
/// (smoke::golden_presents), so the medians are of the lines the golden runs have
pub(crate) fn test_stop(t: &games::Test, gd: &Path) -> ounce_core::run::Stop {
    let setting = |k: &str| t.set.iter().find_map(|s| s.strip_prefix(k)?.strip_prefix('=')?.parse::<u64>().ok());
    let flicker = setting("flicker_from").map(|f| f + setting("flicker_presents").unwrap_or(600));
    let anchored = t.anchor.is_some();
    let shots = t.smoke_last.map(u64::from);
    let at = [crate::smoke::golden_presents(gd), flicker, shots.filter(|_| !anchored)].into_iter().flatten().max().unwrap_or(0);
    ounce_core::run::Stop {
        at: at + STOP_MARGIN,
        anchor: shots.filter(|_| anchored).map_or(0, |s| s + STOP_MARGIN),
        scenario: if t.scenario.is_some() { STOP_MARGIN } else { 0 },
    }
}

/// A smoke test's run: headless, its length, its settings (`{golden}` its golden folder `gd`), its scenario and saves,
/// then `set`
/// A test's setting or path with `{golden}` its golden folder `gd`. `{golden}/..` is the folder of every test's goldens,
/// written without `gd`, which a new test does not have until its first golden run: a path through it is not found (a
/// night variant whose overlay was `{golden}/../kokiri_outdoor/overlay` ran without its overlay, on the title screen)
pub(crate) fn golden_path(s: &str, gd: &Path) -> String {
    let root = gd.parent().unwrap_or(gd).to_string_lossy();
    s.replace("{golden}/..", &root).replace("{golden}", &gd.to_string_lossy())
}

pub(crate) fn test_options(game: &Game, name: &str, t: &games::Test, gd: &Path, set: &[(String, String)], run_name: String, core: bool) -> ounce_core::run::Options {
    // (every test takes the GPU's timestamps, for the verdict's gpu_ms)
    let mut settings: Vec<(String, String)> = vec![("debug.gputime".into(), "1".into())];
    settings.extend(t.set.iter().map(|s| switch(&golden_path(s, gd))));
    if let Some(s) = &t.scenario {
        let f = game.dir.join("scenarios").join(s);
        if !f.is_file() {
            fail(format!("test: {name}: no scenario {}", f.display()));
        }
        settings.push(("input.scenario".into(), f.to_string_lossy().into_owned()));
    }
    match t.anchor {
        Some(games::Anchor::InPlay) => settings.push(("shots_from".into(), "in_play".into())),
        Some(games::Anchor::Scenario) => {
            // (its scenario's anchor command: without one no shot is taken)
            let text = t.scenario.as_ref().and_then(|s| std::fs::read_to_string(game.dir.join("scenarios").join(s)).ok()).unwrap_or_default();
            if !text.lines().any(|l| l.split('#').next().unwrap_or("").trim() == "anchor") {
                fail(format!("test: {name}: anchor = \"scenario\" wants a scenario with an anchor command"));
            }
            settings.push(("shots_from".into(), "scenario".into()));
        }
        None => {}
    }
    // (unpaced where the scene is settled; --set pacing=on paces it throughout)
    settings.push(("pacing".into(), "settled".into()));
    settings.extend(set.iter().cloned());
    ounce_core::run::Options {
        headless: true,
        hang: Some(ounce_core::run::HANG_SECONDS),
        max_presents: Some(t.max_presents),
        stop: Some(test_stop(t, gd)),
        name: Some(run_name),
        shot_every: Some(120),
        set: settings,
        core,
        saves: t.saves.as_ref().map(|s| std::path::PathBuf::from(golden_path(s, gd))),
        ..Default::default()
    }
}

/// `ounce twin <game> [--name T] [--only <name>[,<name>...]] [--samples N] [--presents N] [--seconds N] [--set key=value]...`:
/// the smoke test T's scene (default the game's first default test; three times its length, its last present or its
/// seconds, unless --presents or --seconds) run from the twin build (`ounce build <game> --twin`)
/// with debug.twin (docs/twin.md); its `twin:` lines summed up a function each, the differences after them, all of it
/// in the run folder's twin.txt. Exits 1 when a sample differs or fails (rounding alone does not)
pub fn twin(args: &[String]) {
    let (mut layout, game, rest) = game_args("twin", args);
    layout.kind = Kind::Twin;
    let config = config();
    let (mut name, mut only, mut samples, mut seconds, mut set) = (game.default_tests.first().cloned(), "*".to_string(), None::<u32>, None::<u64>, Vec::new());
    let mut presents = None::<u64>;
    let mut it = rest.iter();
    while let Some(a) = it.next() {
        let mut val = || it.next().cloned().unwrap_or_else(|| fail(format!("{a} wants a value")));
        match a.as_str() {
            "--name" => name = Some(val()),
            "--only" => only = val(),
            "--samples" => samples = Some(val().parse().unwrap_or_else(|_| fail("--samples N"))),
            "--seconds" => seconds = Some(val().parse().unwrap_or_else(|_| fail("--seconds N"))),
            "--presents" => presents = Some(val().parse().unwrap_or_else(|_| fail("--presents N"))),
            "--set" => set.push(switch(&val())),
            _ => fail(format!("twin: what is {a}? (ounce help)")),
        }
    }
    let labels = ounce_core::labels::read(&game.dir.join("labels.txt")).unwrap_or_else(|e| fail(e));
    for l in ounce_core::labels::split(&only).into_iter().filter(|l| !l.ends_with('*')) {
        if ounce_core::labels::named(&labels, l).unwrap_or_else(|e| fail(format!("twin: --only {e}"))).is_empty() {
            fail(format!("twin: --only {l}: no name in games/{}/labels.txt", game.name));
        }
    }
    let Some(name) = name else { fail(format!("twin: games/{}/tests.toml names no default test: pass --name", game.name)) };
    let Some(t) = game.tests.get(&name) else { fail(format!("twin: no test {name} for {} (games/{}/tests.toml)", game.name, game.name)) };
    set.push(("debug.twin".into(), match samples {
        Some(n) => format!("{only}@{n}"),
        None => only.clone(),
    }));
    let mut o = test_options(&game, &name, t, &layout.golden(&config).join(&name), &set, format!("twin-{name}"), false);
    // (three times the test's length by default: a function's later sampled calls, 500 or 1000, come only then)
    o.seconds = seconds;
    o.max_presents = Some(presents.unwrap_or(0).max(t.max_presents) * 3);
    o.stop = presents.or(o.stop.map(|s| s.at.max(s.anchor) * 3)).map(|at| ounce_core::run::Stop { at, ..Default::default() });
    crate::exclusive::wait_memory(test_need_mb(&config, &layout.golden(&config).join(&name)));
    let r = ounce_core::run::run(&layout, &config, &game, &o).unwrap_or_else(|e| fail(e));
    println!("{}", r.summary);
    let crashed = crate::crash::write(&layout, &game, &r.dir, Some(&r.summary)).is_some();
    let _ = std::fs::remove_dir_all(r.dir.join("user"));
    let _ = std::fs::remove_dir_all(r.dir.join("shots"));
    let log = std::fs::read_to_string(r.dir.join("log.txt")).unwrap_or_default();
    let (lines, ok) = twin_summary(&log, &only, crashed);
    for l in &lines {
        println!("{l}");
    }
    let _ = std::fs::write(r.dir.join("twin.txt"), lines.join("\n") + "\n");
    println!("the twin report is {}", r.dir.join("twin.txt").display());
    std::process::exit(if ok { 0 } else { 1 });
}

/// A twin run's log read: a line a function (its samples: same, rounding, differs, failed), then each sample that was
/// not the same with its lines; false when one differs or failed
pub fn twin_summary(log: &str, only: &str, crashed: bool) -> (Vec<String>, bool) {
    let mut per: std::collections::BTreeMap<String, [u32; 4]> = std::collections::BTreeMap::new();
    let mut details: Vec<String> = Vec::new();
    let mut keep = false;
    for l in log.lines().filter_map(|l| l.split_once("twin: ").map(|x| x.1)) {
        // (a sample's own lines are indented)
        if l.starts_with("  ") {
            if keep {
                details.push(l.to_string());
            }
        } else if let Some((label, rest)) = l.split_once(" call ") {
            let kind = rest.split_once(": ").map(|x| x.1).unwrap_or("").split(&[':', ' '][..]).next().unwrap_or("");
            let k = match kind {
                "same" => 0,
                "rounding" => 1,
                "differs" => 2,
                "failed" => 3,
                _ => continue,
            };
            per.entry(label.to_string()).or_default()[k] += 1;
            keep = k != 0;
            if keep {
                details.push(l.to_string());
            }
        }
    }
    let mut out = vec![format!("twin: {} functions sampled", per.len())];
    let mut ok = true;
    for (label, [same, rounding, differs, failed]) in &per {
        ok &= *differs == 0 && *failed == 0;
        let verdict = if *differs > 0 { "DIFFERS" } else if *failed > 0 { "FAILED" } else if *rounding > 0 { "rounding" } else { "same" };
        out.push(format!("  {label}: {verdict} ({same} same, {rounding} rounding, {differs} differ, {failed} failed)"));
    }
    if !details.is_empty() {
        out.push("the samples that were not the same:".into());
        out.extend(details);
    }
    // (nothing compared is no pass: the labels asked for by name that no sample was taken of, or none at all)
    let missing: Vec<&str> = ounce_core::labels::split(only).into_iter().filter(|l| !l.contains('*') && !per.contains_key(*l)).collect();
    let mut why = Vec::new();
    if !ok {
        why.push("a difference or a failure".to_string());
    }
    if !missing.is_empty() {
        why.push(format!("never sampled: {}", missing.join(", ")));
    } else if per.is_empty() {
        why.push("nothing sampled".to_string());
    }
    if crashed {
        why.push("the game crashed".to_string());
    }
    out.push(if why.is_empty() { "TWIN: PASS".to_string() } else { format!("TWIN: FAIL ({})", why.join("; ")) });
    (out, why.is_empty())
}

/// `ounce config [path | get <key> | set <key> <value>]`
pub fn config_cmd(args: &[String]) {
    let mut c: Config = config();
    match args.iter().map(String::as_str).collect::<Vec<_>>()[..] {
        [] => {
            println!("# {}", c.path.display());
            print!("{}", c.text());
        }
        ["path"] => println!("{}", c.path.display()),
        ["get", key] => match c.show(key) {
            Some(v) => println!("{v}"),
            None => fail(format!("{key} is not set in {}", c.path.display())),
        },
        ["set", key, value] => {
            c.set(key, value).unwrap_or_else(|e| fail(e));
            println!("{key} = {value} (in {})", c.path.display());
        }
        _ => fail("config [path | get <key> | set <key> <value>]"),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// A release ships every archive that a game's link names, whole: a build folder of thin archives, shipped, holds
    /// each file linked() then asks of it
    #[cfg(target_os = "linux")]
    #[test]
    fn release_ships_the_link() {
        let base = std::env::temp_dir().join(format!("ounce-ship-{}", std::process::id()));
        let (dir, cxx, to) = (base.join("build"), base.join("cxx"), base.join("shipped"));
        let write = |p: PathBuf| {
            std::fs::create_dir_all(p.parent().unwrap()).unwrap();
            std::fs::write(p, "text").unwrap();
        };
        for (i, a) in link_archives(Kind::Normal, true).iter().enumerate() {
            write(dir.join(format!("{i}.o")));
            write(dir.join(a));
            std::fs::remove_file(dir.join(a)).unwrap();
            assert!(Command::new("ar").args(["cr", "--thin", a, &format!("{i}.o")]).current_dir(&dir).status().unwrap().success());
            assert!(std::fs::read(dir.join(a)).unwrap().starts_with(b"!<thin>"));
        }
        write(dir.join(crate::tables::INVENTORY_TARGET));
        for a in LIBCXX_ARCHIVES {
            write(cxx.join(a));
        }
        write(cxx.join("include/c++/v1/vector"));
        ship_link(&dir, &cxx, &to).unwrap();
        std::fs::remove_dir_all(&dir).unwrap();   // (a player has no build folder)
        for l in linked(&to, &link_archives(Kind::Normal, true), Some(&to.join(LIBCXX_FOLDER))) {
            let text = std::fs::read(&l).unwrap_or_else(|e| panic!("{l}: {e}: the link names it and a release does not ship it"));
            assert!(!text.starts_with(b"!<thin>"), "{l} is thin: its objects are not in it");
        }
        assert!(to.join(crate::tables::INVENTORY_TARGET).is_file() && to.join("libcxx/include/c++/v1/vector").is_file());
        std::fs::remove_dir_all(&base).unwrap();
    }
    /// `{golden}` is the test's golden folder; `{golden}/..` the folder of all tests' goldens, not a path through the
    /// test's own (which a new test does not have yet)
    #[test]
    fn golden_paths_go_round_a_missing_folder() {
        let gd = std::path::Path::new("/data/golden/kokiri_outdoor_night");
        assert_eq!(super::golden_path("fs.overlay={golden}/../kokiri_outdoor/overlay", gd), "fs.overlay=/data/golden/kokiri_outdoor/overlay");
        assert_eq!(super::golden_path("{golden}/user", gd), "/data/golden/kokiri_outdoor_night/user");
    }
    /// A function a line, the samples that were not the same after, and the verdict: a difference or a failure fails,
    /// rounding alone does not
    #[test]
    fn twin_lines_are_summed_up() {
        let log = "[1.0] twin: sampling 1 pattern(s)\n[1.1] twin: a call 1: same (2 pages by the game, 2 by the port)\n\
                   [1.2] twin: b call 1: rounding: 1 runs, 4 bytes (1 pages by the game, 1 by the port)\n[1.2] twin:   x0+0x8: 4 bytes\n\
                   [1.3] twin: a call 2: same (2 pages by the game, 2 by the port)\n";
        let (lines, ok) = super::twin_summary(log, "a,b", false);
        assert!(ok, "{lines:?}");
        assert_eq!(lines[1..3], ["  a: same (2 same, 0 rounding, 0 differ, 0 failed)".to_string(), "  b: rounding (0 same, 1 rounding, 0 differ, 0 failed)".into()]);
        assert!(lines.contains(&"  x0+0x8: 4 bytes".to_string()) && lines.last().unwrap() == "TWIN: PASS");
        let (lines, ok) = super::twin_summary(&format!("{log}[2.0] twin: c call 5: failed: the port: made the system call 16\n"), "*", false);
        assert!(!ok && lines.iter().any(|l| l == "  c: FAILED (0 same, 0 rounding, 0 differ, 1 failed)") && lines.last().unwrap() == "TWIN: FAIL (a difference or a failure)", "{lines:?}");
        // (nothing compared is no pass)
        let last = |log: &str, only: &str, crashed: bool| {
            let (lines, ok) = super::twin_summary(log, only, crashed);
            assert!(!ok);
            lines.last().unwrap().clone()
        };
        assert_eq!(last(log, "a,d,e", false), "TWIN: FAIL (never sampled: d, e)");
        assert_eq!(last("", "*", false), "TWIN: FAIL (nothing sampled)");
        assert_eq!(last(log, "*", true), "TWIN: FAIL (the game crashed)");
    }
}

//! ounce: builds, runs and tests the games of this checkout (`build`, `run`, `test`; commands.rs), checks the PC
//! (`probe`), lints libs' and hrhost's sources (`lint`), reads dumps (`dump`) and keeps the user's config (`config`).
//! `ounce tool ...` holds the low-level steps a build is made of, and the window's build of a player's game folder.

#[cfg(feature = "clang")]
#[cfg(unix)]
mod appdir;
#[cfg(feature = "clang")]
mod boundary;
#[cfg(feature = "clang")]
mod clang;
mod cache;
mod commands;
mod compile;
mod affected;
mod coverage;
mod current;
mod crash;
mod debug;
mod dlist;
mod dlist_bin;
mod dump;
mod elf;
mod exclusive;
mod fetch;
mod ffmpeg;
mod gate;
#[cfg(feature = "clang")]
mod host;
mod labels;
mod lift;
mod liftstamp;
mod liftstats;
mod link;
mod linkstamp;
mod lint;
mod llvm;
mod nvn;
mod objeq;
mod probe;
mod settings;
mod shaders;
mod profile;
mod progress;
mod regen;
mod repeat;
mod smoke;
mod static_llvm;
mod statecmp;
mod check;
mod sdl;
mod sysroot;
mod tables;
mod textures;
mod verify;
#[cfg(feature = "clang")]
mod version;
#[cfg_attr(windows, allow(dead_code))]
mod weakcheck;
mod worktree;
#[cfg_attr(not(windows), allow(dead_code))]
mod windows;

use std::path::PathBuf;
// (Windows: the zlib and zstd LLVM's libraries call; named so that they are linked, build.rs)
#[cfg(windows)]
use libz_sys as _;
#[cfg(windows)]
use zstd_sys as _;
use std::time::Instant;

/// the LLVM the lifter's IR text is written for
#[cfg(feature = "clang")]
const LLVM_MAJOR: u32 = 23;

const HELP: &str = "ounce <command> ...
  build <game> [-j N] [--gen-parts] [--shaders] [--twin | --coverage | --statecmp <label>]
                                         the game's build into work/<game>/ (game/, lift/, obj/, build.log);
                                         --shaders: its shader pack and caches too, as a player's folder has;
                                         --twin: the twin build into work/<game>-twin/ (docs/twin.md)
                                         --coverage: libs with profile counters into work/<game>-coverage/
                                         (docs/ports.md#coverage)
                                         --statecmp: f_<label> wrapped by libs/src/ounce/ounce_StateCompare.cpp, into
                                         work/<game>-statecmp/ (ounce statecmp)
  build <game> --out <dir> --dump <file.nup|folder> [--quality fast|high]
                                         a portable player's game folder made from a dump
  run <game> [--headless] [--seconds N] [--hang <seconds>] [--max-presents N] [--record R | --replay R] [--bench N] [--shots N] [--name N]
            [--build <game folder>] [--like <run folder>] [--saves <folder>] [--set key=value]... [--superluminal <capture>] [--core] [--twin | --coverage]
                                         the game from its build (or a player's game folder, with its romfs/); runs
                                         write work/<game>/runs/<name>/; --set gives a setting for this run
                                         (e.g. fs.overlay=<folder>; the game's --list-settings lists them);
                                         --hang: end it after so long without a present or a file read;
                                         --max-presents: end it there when its --stop has not come
                                         --like: an earlier run's settings and frame size (from its log)
                                         --saves: a headless run starts from that folder's save/, temp/, cache/
                                         --superluminal: a Superluminal CPU capture of the run (paths.superluminal)
                                         --core: keep the system's core dump of a crash (off: the game ends at
                                         once); a crash writes the run folder's crash.txt either way;
                                         --twin: the twin build's (ounce build --twin), its runs in work/<game>-twin/
                                         (--coverage: the coverage build's, in work/<game>-coverage/)
  twin <game> [--name T] [--only <label>[,<label>...]] [--samples N] [--presents N] [--seconds N] [--set key=value]...
                                         twin runs (docs/twin.md): test T's scene from the twin build, the game's
                                         bodies of the replaced functions (--only: labels, a trailing * a prefix;
                                         default all) against libs' ports at sampled calls; a line a function and
                                         the differences, in the run folder's twin.txt; exits 1 on a difference.
                                         Three times the test's presents (--presents), without a limit in
                                         seconds unless --seconds gives one
  statecmp <game> --label <label> --ref <commit> --test T [--only N] [--dump <root>[+<off>->]...:<size or class>]...
           [--follow D:S] [--set key=value]...
                                         what the label's calls leave, compared with a build of <commit>'s sources
                                         where the game's body runs (docs/twin.md, when the twin can't run the body):
                                         both built with --statecmp (the reference kept in the main checkout's
                                         work/statecmp/<commit>/), T run twice from it and once from this checkout;
                                         a line a call: same, or the words that differ; exits 1 on a difference
  check <game> [--scenes S[,S...]] [--ref <commit>] [--frames N] [--stress N] [--no-issuers]
                                         the game in a known state against a stored capture of <commit>'s build
                                         (default HEAD; docs/dlist.md, ounce check): each scene frozen early and
                                         settled, N frames (4) compared with the rules; a verdict per difference,
                                         a known exception or new; exits 1 on a new one; --stress: N threads of the
                                         run spin (debug.stress), a load like another run's; --no-issuers:
                                         commands align whoever issued them (dlist diff's)
  regen <game>                           the tables made from libs' declarations brought up to date in work/<game>/
                                         (boundary.tsv, ports.tsv; the build makes them too), and the committed
                                         tools/boundary/counts.tsv rewritten if the tree gives other counts (after a
                                         merge by hand: docs/agents.md); in the normal case nothing to commit
  coverage <game> [--name T]... [--no-run] [--twin <report or folder>]...
                                         which ports the smoke tests run (docs/ports.md#coverage): each test (default
                                         all) from the coverage build, joined with ports.tsv and the twin runs'
                                         reports (default the twin build's runs); in work/<game>-coverage/coverage.txt
  nvn <game> [--section <letter>] [--write] [--why <label>]
                                         which game functions still call NVN (docs/graphics/seam/nvn-ownership.md):
                                         each section's totals from nvn-ownership.tsv, or --section's rows; --write
                                         counts again (the tools/re export and libs' side of the boundary, joined with
                                         the coverage runs' NVN call sites of ounce coverage) and rewrites the TSV;
                                         --why: why a function is taken as libs' or not
  test <game> [--name T] [--golden | --golden-reset | --golden-kept] [--keep-shots] [--core] [--run <folder>] [--build <game folder>] [--full] [--stress N] [--hang <seconds>] [--set key=value]...
                                         a smoke test of games/<game>/tests.toml (without --name: its default ones):
                                         a short headless run against the golden runs, then a verdict: a pass in
                                         three lines (--full: whole), a failure whole; all of it is in the run
                                         folder's verdict.txt; --stress: N threads of the run spin
                                         (debug.stress), a loaded PC: the verdict must be the same;
                                         --hang: hung after so long without a present or a file read (180)
  test <game> --repeat <n> [--against <game folder|checkout|commit>] [--name T] [--build <game folder>] [--set key=value]...
                                         the test n times, on this build and on another one beside it: a line a run
                                         (verdict, frame rate, times, memory, colours, validation messages), then
                                         how many passed and the medians a side; exits 1 when a run of this build fails
                                         --run: the run folder's name (default test-<test>), for one test
                                         --build: another build's game folder runs (ounce statecmp's reference)
  debug <game> [--name T] [--break <where>]... [--ex <gdb command>]... [--script <file>] [--seconds N] [--set key=value]...
                                         test T's scene under gdb, nobody at it (docs/debugging.md): at the first
                                         --break or crash the --ex commands run (default: the backtrace and the locals)
                                         and the game ends; --script: a gdb script with its own breakpoints and run;
                                         what gdb printed is in the run folder's debugger.txt
  verify <game> [--level quick|standard|full] [--affected [<base>]] [--exclusive]
                                         the checks a change passes before it lands (docs/agents.md): quick = the
                                         build, libs' tests, ounce lint, ounce's tests; standard = + the default smoke
                                         tests; full = + the other smoke tests and a crash on purpose; a summary in
                                         work/<game>/verify.txt. --affected (standard): + the other smoke tests that
                                         run what changed since <base> (default HEAD~1), from the coverage report;
                                         every test when it cannot tell
  worktree <name> [--base <commit>]      a worktree to work in: work/wt/<name> on the branch wt/<name> (from the main
                                         checkout's branch), its ounce built and its libs tests set up
  worktree --remove <name>               it and its branch deleted, if it has no change and its commits are on the main
                                         checkout's branch
  profile <game> [--scene S]... [--size WxH] [--frames N] [--shaders] [--census <stages.jsonl>] [--superluminal <capture>]
                                         the scenes of games/<game>/profile.toml, a headless benchmark each: frame
                                         time, CPU a frame by part, GPU a frame by pass; --shaders adds a per-draw run
                                         naming the costliest programs; the report goes to work/<game>/profile.txt
  probe                                  the Vulkan device check: one line per requirement, then the verdict
  lint [--write-stubs] [--write-counts [--accept-untyped]] [--census] [--repo <checkout>]
                                         the checks of libs' and hrhost's sources (libs' rules, the deviations, the
                                         boundary's counts, the ports map, the vtables; docs/boundary.md): an error a
                                         line, else lint: ok; --write-stubs rewrites libs/tools/stub_bodies.txt,
                                         --write-counts tools/boundary/counts.tsv and tools/lint/untyped.tsv first
                                         (an untyped count that grew is kept unless --accept-untyped, for a file that
                                         only moved); --census prints the
                                         boundary's counts instead (the inventory: work/oot/boundary.tsv, made first)
  dlist show|find|diff <frame> ...       the frames a run's debug.dlist captured: the command tree, the commands that
                                         match, two frames aligned (ounce dlist; docs/dlist.md)
  dump <file.nup|folder> [--extract <dir>] [--set] [--verify] [--title <t>] [--only exefs|romfs]
                                         a dump: its titles and which game it is; --set records it in the config
  config [path | get <key> | set <key> <value>]
                                         the config file (keys: <game>.dump, paths.cache, paths.data, paths.superluminal, limits.jobs,
                                         limits.cache_days, limits.run_mem_gb, limits.run_mem_margin_gb,
                                         limits.run_slots, limits.build_mem)
  tool ...                               the low-level commands (ounce tool help)
build, run, test, debug, twin, statecmp, coverage, verify, profile and tool also take:
  --exclusive, --no-exclusive            the PC's lock, on by default in a checkout but for tool, profile and a run in a
                                         window: a build, a benchmark, a profile or a test that must run alone
                                         takes the whole PC; a game run (run, test, debug, twin, coverage) one of
                                         limits.run_slots (2) slots; each waits for it (a child ounce of the one
                                         holding it goes on); never wrap ounce in flock
  --mem <size>                           runs in a systemd user scope capped at <size> (MemoryMax, no swap); an
                                         --exclusive build is capped at limits.build_mem (default 18G)";

const TOOL_HELP: &str = "ounce tool <command> ...
  compile-ll <in.ll> <out.o> [--hot]   one partition's IR -> its object
  compile-all <lift dir> <out dir> [-j N] [--check <obj dir>]
  lift-compile <out dir> --game <dir> [-j N] [--check <obj dir>] [--cache <dir>] [--root <dir>] [--exefs <dir>]
               [--stats <file>]        the lift and the compile of every partition and generated module, in memory;
                                       --stats writes its numbers (seconds, counts, sizes) as JSON
  lift-stats <game> --exefs <dir> --out <stats.json> [--bench <file>] [-j N] [--work <dir>]
                                       lift-compile measured with no object cache, its output in a log that is never
                                       printed and removed with the objects: only numbers are printed and written;
                                       --bench: the numbers as github-action-benchmark's customSmallerIsBetter
  lift-stats --compare <baseline.json> <stats.json> [--warn <pct>] [--fail <pct>]
                                       two measurements: a time or the memory grown by more than --fail (25) percent
                                       fails, by more than --warn (10) warns; sizes warn; times are judged only on the
                                       same CPU and jobs
  build <out dir> --ffmpeg <dir> --game <dir> --obj <dir> [-j N] [--cache <dir>] [--version <text>]
        [--check <obj dir>] [--gen <lift dir> [--gen-parts]] [--map <file>] [--progress] [--root <dir>] [--exefs <dir>]
        [--dump <file.nup|folder> [--title <t>] [--dump-dir <dir>]] [--no-textures] [--quality fast|high] [--shaders]
        [--sysroot <dir>] [--libcxx <dir>] --sdl <dir>
                                       the lift, every compile and the link in this process (feature clang), then
                                       <out>/prepared, the texture store: without --dump kept while current, else copied
                                       from the main checkout's build or converted; --dump makes <out> a game folder: the
                                       exefs read in memory, romfs/ copied while the lift runs, then its own
                                       prepared/tex and the romfs's texture files with their texels zeroed, user/;
                                       --dump-dir also writes the dump there (exefs/, romfs/ whole) for the developer
                                       tools; objects, rt64/ and the link order go to --obj; a game folder (or
                                       --shaders) also gets shaders.pack and its shader caches filled by the game's
                                       --precompile
  dump <src> --check [--game <dir>]    `@@` lines: which game the dump is (every game without --game; the window's check)
  link <out> <objs.rsp> [--order <hot_order.bin>] [--map <file>] [--labels <file>] [--print] [-- <libs>...]
                                       the game's link (a list of objects), lld in this process
  textures <out dir> --game <dir> [--romfs <dir>] [--fast] [-j N] [--only <prefix>]...
                                       the prepared texture store from a romfs; --compare <a> <b> checks two stores
  shaders <romfs> --out <pack> [--game <dir>] [--all]
                                       the shader pack: the programs the models' materials reach and the other
                                       shader archives' (--all: every program, the census's seed)
  shaders --precompile <game folder> [--exe <name>]
                                       the game's renderer fills the folder's shader caches from its shaders.pack
  tables <game>                        the tables made from libs' declarations brought up to date in work/<game>/
                                       (the boundary's inventory, the ports map; tables.rs): their paths, a line each
                                       (boundary<TAB>path, ports<TAB>path); tools/re reads them so
  settings <file.settings> --out <file.h>
                                       a settings class's C++ from its description (libs/README.md: the game's
                                       settings; libs/settings/meson.build runs it)
  settings --layout <file.settings>... where the classes' values are, a row each (`re settings check` compares them
                                       with the game's image)
  merge-table <base> <ours> <theirs> <path>
                                       git's merge driver of the generated tables (regen.rs; .gitattributes'
                                       merge=ounce-table, docs/agents.md): rows, counts or cells merged
  objeq <a.o> <b.o>                    equal as linker input: allocated sections, symbols but FILE ones, relocations
  objeq --libs [<commit>]              libs' and hrhost's objects have the commit's code (default HEAD), whatever their
                                       debug information says: for a change of names or comments (objeq.rs)
  weak-check <libs.a> <link-gc.txt> <link-extracted.tsv> <allowed.txt> [--name <what>] [--undefined <linked file> <undefined_allowed.txt>]
                                       the weak check ounce build runs after the game's link, on its report (its
                                       --print-gc-sections and --why-extract files: weakcheck.rs; needs c++filt)
  compile-c <out.o> -- <clang args>... a C file compiled in this process by clang's libraries (feature clang)
  boundary --compdb <json> --flags-of <source> --scan <dir>... --cpp <out> [--labels <file>] [--inventory <tsv>] [--depfile <d>]
                                       the bodies of the GUEST_CALL declarations and the boundary's inventory, read by
                                       clang's libraries in this process (feature clang; docs/boundary.md)
  version [<root>]                     the version text a build stamps (feature clang)
  llvm-version                         the libLLVM this process uses
  static-llvm [<dir>] [-j N] [--prune] the static LLVM, clang and lld a release links (default work/llvm-static; needs
                                       git, cmake, ninja, clang and lld); a folder stamped with this recipe is left as
                                       it is; --prune keeps only what the link and appdir read (0.4 GB)
  cache-keys                           the recipes' names, `name=value` a line (sysroot, ffmpeg, sdl, static_llvm):
                                       CI's cache keys
  sysroot [<dir>]                      the sysroot every compile and link is made against: glibc 2.35, Linux 5.15's
                                       headers, GCC 12's start files, libgcc and libstdc++ from Ubuntu 22.04's pinned
                                       packages, in <dir>/<recipe> (default the cache folder's sysroot/; a release
                                       ships it as prebuilt/sysroot; needs curl and tar)
  sdl [<dir>] [-j N]                   the SDL3 every game links (3.4.20, static, against the sysroot, its back ends
                                       loaded at run time) in <dir>/<recipe> (default the cache folder's sdl/, which
                                       ounce build makes when it is not there; a release ships it as prebuilt/sdl; needs
                                       curl, tar, cmake, ninja and the back ends' headers)
  portable <file>...                   the libraries and glibc versions a program needs; fails on a library outside
                                       glibc's and libgcc's, a glibc newer than the sysroot's, or a C++ library
  appdir <dir> [--llvm <static LLVM dir>] [--appimage <file>] [-j N]
                                       the release: the renderer, ounce (static LLVM) and ounce-gui built against the
                                       sysroot and checked as portable, the AppDir in <dir>, then the AppImage (default
                                       OunceRecomp-x86_64.AppImage beside <dir>); needs meson, ninja, cargo, clang, lld
                                       and mksquashfs, and `tool static-llvm` first
  ffmpeg [<dir>] [-j N]                the FFmpeg the game links (VP9, dav1d's AV1, swscale; static) in <dir>/<recipe>
                                       (default the cache folder's ffmpeg/; a release ships it as prebuilt/ffmpeg; needs
                                       curl, tar, clang, meson, ninja, nasm, make and pkg-config)";

/// `--progress`: the `@@` lines a front end reads are printed
pub static PROGRESS: std::sync::atomic::AtomicBool = std::sync::atomic::AtomicBool::new(false);

pub fn progress_on() -> bool {
    PROGRESS.load(std::sync::atomic::Ordering::Relaxed)
}

pub fn fail(msg: impl std::fmt::Display) -> ! {
    if progress_on() {
        println!("@@error {}", msg.to_string().replace('\n', "; "));
    }
    eprintln!("ounce: {msg}");
    std::process::exit(1)
}

/// The user's config file (ounce_core::config); a file that does not parse stops ounce.
pub fn config() -> ounce_core::config::Config {
    ounce_core::config::Config::load().unwrap_or_else(|e| fail(e))
}

/// `@@stage <key> <what>` with --progress: a step of `build` begins
fn stage(key: &str, what: &str) {
    if progress_on() {
        println!("@@stage {key} {what}");
    }
}

/// Whether a command takes the PC's lock without being told: in a checkout, where agents and builds share the PC (three
/// games at once took all of its memory), every one that builds or plays without a window. A player's build, from a
/// release, has nothing beside it.
fn locks_by_default(argv: &[String], checkout: bool) -> bool {
    checkout
        && match argv.first().map(String::as_str) {
            Some("build" | "test" | "debug" | "twin" | "statecmp" | "coverage" | "verify" | "check") => true,
            Some("run") => argv.iter().any(|a| a == "--headless"),
            _ => false,
        }
}

/// `--exclusive` put in where a command takes the lock by default, `--no-exclusive` taken out
fn default_exclusive(argv: &mut Vec<String>, checkout: bool) {
    let refused = argv.iter().any(|a| a == "--no-exclusive");
    argv.retain(|a| a != "--no-exclusive");
    let asks_help = argv.iter().any(|a| a == "--help" || a == "-h");
    if !refused && !asks_help && argv.len() > 1 && locks_by_default(argv, checkout) && !argv.iter().any(|a| a == "--exclusive") {
        argv.push("--exclusive".into());
    }
}

/// `--exclusive` and `--mem <size>` of build, run and test, taken out of the arguments: the memory-capped scope (ounce
/// runs again inside it), then the lock, before the command runs (exclusive.rs).
fn exclusive_flags(argv: &mut Vec<String>) {
    // (verify, statecmp and check give --exclusive to each step they run, verify.rs, statecmp.rs, check.rs)
    if argv.first().is_some_and(|c| c == "verify" || c == "statecmp" || c == "check") {
        return;
    }
    // (so do test's --repeat and --against, repeat.rs)
    if argv.first().is_some_and(|c| c == "test") && argv.iter().any(|a| a == "--repeat" || a == "--against") {
        return;
    }
    let (mut exclusive, mut mem) = (false, None::<String>);
    let mut k = 1;
    while k < argv.len() {
        match argv[k].as_str() {
            "--exclusive" => {
                exclusive = true;
                argv.remove(k);
            }
            "--mem" => {
                let v = argv.get(k + 1).cloned().unwrap_or_else(|| fail("--mem <size>, such as 8G"));
                mem = Some(v);
                argv.drain(k..k + 2);
            }
            // (a flag's value is never taken for one of these)
            "--set" | "--name" | "--record" | "--replay" | "--saves" | "--out" | "--dump" | "--build" | "--like" | "--scene" | "--size" | "--frames" | "--census" | "--only" | "--break" | "--ex" | "--script" => k += 2,
            _ => k += 1,
        }
    }
    let cmd = argv.first().map_or("", String::as_str);
    if !(exclusive || mem.is_some()) {
        return;
    }
    if !matches!(cmd, "build" | "run" | "test" | "debug" | "twin" | "coverage" | "profile" | "tool") {
        fail(format!("{cmd}: --exclusive and --mem go with build, run, test, debug, twin, coverage, profile and tool"));
    }
    if mem.is_none() && exclusive && matches!(cmd, "build" | "tool") {
        mem = config().build_mem();
    }
    if let Some(m) = &mem {
        exclusive::in_scope(m);
    }
    if exclusive {
        exclusive::acquire(need_of(argv));
    }
}

/// What a command takes of the machine under --exclusive (exclusive.rs): a game run a slot; a build, a benchmark
/// (`run --bench`, `profile`), a Superluminal capture and a test that must run alone (tests.toml's `alone`) all of it.
fn need_of(argv: &[String]) -> exclusive::Need {
    use exclusive::Need;
    let has = |f: &str| argv.iter().any(|a| a == f);
    match argv.first().map(String::as_str) {
        Some("run") if !has("--bench") && !has("--superluminal") => Need::Run,
        Some("debug" | "twin" | "coverage") => Need::Run,
        // (golden runs are what every run is compared with: recorded with nothing beside them)
        Some("test") if has("--golden") || has("--golden-reset") => Need::Machine,
        Some("test") => {
            // (the tests it runs: --name's, else the game's default ones; a file that does not load: the whole machine)
            let game = argv.get(1).and_then(|g| ounce_core::games::Game::load(&ounce_core::games::root().ok()?, g).ok());
            let Some(game) = game else { return Need::Machine };
            let named: Vec<&String> = argv.windows(2).filter(|w| w[0] == "--name").map(|w| &w[1]).collect();
            let names: Vec<&String> = if named.is_empty() { game.default_tests.iter().collect() } else { named };
            if names.iter().any(|n| game.tests.get(*n).is_some_and(|t| t.alone)) { Need::Machine } else { Need::Run }
        }
        _ => Need::Machine,
    }
}

fn main() {
    let mut argv: Vec<String> = std::env::args().skip(1).collect();
    default_exclusive(&mut argv, ounce_core::games::root().is_ok_and(|r| r.join(".git").exists()));
    exclusive_flags(&mut argv);
    match argv.first().map(String::as_str) {
        #[cfg(feature = "clang")]
        Some("build") => commands::build(&argv[1..]),
        Some("run") => commands::run(&argv[1..]),
        Some("test") => commands::test(&argv[1..]),
        Some("debug") => {
            let (layout, game, rest) = commands::game_args("debug", &argv[1..]);
            debug::command(&layout, &game, rest);
        }
        Some("twin") => commands::twin(&argv[1..]),
        Some("statecmp") => statecmp::command(&argv[1..]),
        Some("check") => check::command(&argv[1..]),
        Some("regen") => regen::command(&argv[1..]),
        Some("coverage") => coverage::command(&argv[1..]),
        Some("nvn") => nvn::command(&argv[1..]),
        Some("verify") => verify::command(&argv[1..]),
        Some("worktree") => worktree::command(&argv[1..]),
        Some("profile") => profile::command(&argv[1..]),
        Some("probe") => probe::command(),
        Some("lint") => lint::command(&argv[1..]),
        Some("dump") => dump::command(&argv[1..]),
        Some("dlist") => dlist::command(&argv[1..]),
        Some("config") => commands::config_cmd(&argv[1..]),
        Some("tool") => tool(&argv[1..]),
        Some("help" | "-h" | "--help") | None => println!("{HELP}"),
        Some(c) => fail(format!("what is {c}? (ounce help)")),
    }
}

/// `ounce tool weak-check ...` (weakcheck.rs)
fn weak_check(argv: &[String]) {
    let (mut files, mut name, mut undefined) = (Vec::new(), "the link".to_string(), None);
    let mut it = argv.iter();
    while let Some(a) = it.next() {
        match a.as_str() {
            "--name" => name = it.next().cloned().unwrap_or_else(|| fail("weak-check: --name <what>")),
            "--undefined" => match (it.next(), it.next()) {
                (Some(l), Some(u)) => undefined = Some((PathBuf::from(l), PathBuf::from(u))),
                _ => fail("weak-check: --undefined <linked file> <undefined_allowed.txt>"),
            },
            _ => files.push(PathBuf::from(a)),
        }
    }
    let [libs, gc, extracted, allowed] = &files[..] else { fail(TOOL_HELP) };
    match weakcheck::check(libs, (gc, extracted), allowed, &name, undefined.as_ref().map(|(l, u)| (l.as_path(), u.as_path()))) {
        Ok(lines) => println!("{}", lines.join("\n")),
        Err(lines) => {
            eprintln!("{}", lines.join("\n"));
            std::process::exit(1);
        }
    }
}

/// `ounce tool <command> ...`
fn tool(argv: &[String]) {
    match argv.first().map(String::as_str) {
        Some("compile-ll") => {
            let hot = argv.iter().any(|a| a == "--hot");
            let files: Vec<&String> = argv[1..].iter().filter(|a| !a.starts_with("--")).collect();
            if files.len() != 2 {
                fail(TOOL_HELP);
            }
            let (src, obj) = (PathBuf::from(files[0]), PathBuf::from(files[1]));
            compile::init().unwrap_or_else(|e| fail(e));
            let ir = std::fs::read(&src).unwrap_or_else(|e| fail(format!("{}: {e}", src.display())));
            let t = Instant::now();
            let level = if hot { compile::Level::Hot } else { compile::Level::Cold };
            let o = if argv.iter().any(|a| a == "--codegen-only") {
                // (a diagnosis: the IR as given, code generation alone)
                llvm::compile(&ir, "<stdin>", &llvm::Recipe { cpu: compile::CPU, pipeline: "", level: if hot { 2 } else { 1 }, slp: false, rotation: None })
            } else {
                compile::partition(&ir, "<stdin>", level)
            }
            .unwrap_or_else(|e| fail(e));
            std::fs::write(&obj, &o).unwrap_or_else(|e| fail(format!("{}: {e}", obj.display())));
            println!("{}: {} bytes in {:.2} s", obj.display(), o.len(), t.elapsed().as_secs_f64());
        }
        Some("compile-all") => compile_all(&argv[1..]),
        Some("link") => link_cmd(&argv[1..]),
        Some("lift-compile") => lift_compile(&argv[1..]),
        Some("lift-stats") => liftstats::command(&argv[1..]),
        Some("dump") => dump::command(&argv[1..]),
        Some("textures") => textures::command(&argv[1..]),
        Some("shaders") => shaders::command(&argv[1..]),
        #[cfg(feature = "clang")]
        Some("build") => build(&argv[1..]),
        Some("weak-check") => weak_check(&argv[1..]),
        Some("merge-table") => regen::merge_driver(&argv[1..]),
        Some("tables") => tables::command(&argv[1..]),
        Some("objeq") if argv.get(1).is_some_and(|a| a == "--libs") => {
            std::process::exit(if objeq::libs(argv.get(2).map(String::as_str)) { 0 } else { 1 });
        }
        Some("settings") => settings::command(&argv[1..]).unwrap_or_else(|e| fail(e)),
        Some("objeq") => {
            let [a, b] = &argv[1..] else { fail("objeq <a.o> <b.o>") };
            let read = |p: &String| std::fs::read(p).unwrap_or_else(|e| fail(format!("{p}: {e}")));
            let (same, lines) = objeq::compare(&read(a), &read(b)).unwrap_or_else(|e| fail(e));
            println!("{}", lines.join("\n"));
            std::process::exit(if same { 0 } else { 1 });
        }
        #[cfg(feature = "clang")]
        Some("boundary") => boundary::command(&argv[1..], &resource_dir()).unwrap_or_else(|e| fail(e)),
        #[cfg(feature = "clang")]
        Some("compile-c") => {
            let Some(k) = argv.iter().position(|a| a == "--") else { fail("compile-c <out.o> -- <clang args>...") };
            let [out] = &argv[1..k] else { fail("compile-c <out.o> -- <clang args>...") };
            let t = Instant::now();
            let o = clang::compile(&argv[k + 1..]).unwrap_or_else(|e| fail(e));
            std::fs::write(out, &o).unwrap_or_else(|e| fail(format!("{out}: {e}")));
            println!("{out}: {} bytes in {:.2} s", o.len(), t.elapsed().as_secs_f64());
        }
        #[cfg(feature = "clang")]
        Some("version") => println!("{}", version::describe(std::path::Path::new(argv.get(1).map_or(".", |s| s.as_str())))),
        Some("static-llvm") => static_llvm::command(&argv[1..]),
        Some("ffmpeg") => ffmpeg::command(&argv[1..]),
        Some("sysroot") => sysroot::command(&argv[1..]),
        Some("sdl") => sdl::command(&argv[1..]),
        Some("portable") => elf::command(&argv[1..]),
        #[cfg(feature = "clang")]
        #[cfg(unix)]
        Some("appdir") => appdir::command(&argv[1..]),
        #[cfg(not(unix))]
        Some("appdir") => fail("tool appdir makes the Linux AppImage: run it on Linux"),
        Some("llvm-version") => println!("{}", llvm::version()),
        Some("cache-keys") => {
            println!("sysroot={}\nffmpeg={}\nsdl={}\nstatic_llvm={}", sysroot::key(), ffmpeg::key(), sdl::key(), static_llvm::key())
        }
        None | Some("help" | "--help" | "-h") => println!("{TOOL_HELP}"),
        // (an error, not the help: git's merge driver run by an ounce without merge-table would take ours as merged)
        Some(c) => {
            eprintln!("{TOOL_HELP}");
            fail(format!("tool {c}: no such tool command (an older ounce? cargo build --release)"))
        }
    }
}

/// `compile-all <lift dir> <out dir> [-j N] [--check <obj dir>]`: every lift_*.ll and gen/*.ll of a lift, compiled
/// (lift_h*: hot, the rest cold); --check compares each object with the one of the same name there
fn compile_all(args: &[String]) {
    let mut jobs = std::thread::available_parallelism().map_or(1, |n| n.get());
    let (mut dirs, mut check) = (Vec::new(), None::<PathBuf>);
    let mut it = args.iter();
    while let Some(a) = it.next() {
        match a.as_str() {
            "-j" => jobs = it.next().and_then(|v| v.parse().ok()).unwrap_or_else(|| fail("-j N")),
            "--check" => check = Some(PathBuf::from(it.next().unwrap_or_else(|| fail("--check <obj dir>")))),
            _ => dirs.push(PathBuf::from(a)),
        }
    }
    let [src, out] = &dirs[..] else { fail("compile-all <lift dir> <out dir> [-j N] [--check <obj dir>]") };
    std::fs::create_dir_all(out).unwrap_or_else(|e| fail(format!("{}: {e}", out.display())));
    // (the partitions, lift_*.ll, and the generated code, gen/*.ll, compiled as lift_answers is)
    let list = |d: &std::path::Path| -> Vec<PathBuf> {
        std::fs::read_dir(d).unwrap_or_else(|e| fail(format!("{}: {e}", d.display()))).filter_map(|e| e.ok()).map(|e| e.path()).collect()
    };
    let mut parts: Vec<(PathBuf, u64, compile::Level)> = list(src)
        .into_iter()
        .filter(|p| p.file_name().unwrap().to_string_lossy().starts_with("lift_"))
        .chain(list(&src.join("gen")))
        .filter(|p| p.extension().is_some_and(|x| x == "ll"))
        .map(|p| {
            let hot = p.file_name().unwrap().to_string_lossy().starts_with("lift_h");
            let n = std::fs::metadata(&p).map_or(0, |m| m.len());
            (p, n, if hot { compile::Level::Hot } else { compile::Level::Cold })
        })
        .collect();
    // (the hot ones first, at their rotation threshold, then the cold ones; the largest first in each)
    parts.sort_by_key(|p| (p.2 == compile::Level::Cold, std::cmp::Reverse(p.1)));
    compile::init().unwrap_or_else(|e| fail(e));
    let t0 = Instant::now();
    let next = std::sync::atomic::AtomicUsize::new(0);
    let res = std::sync::Mutex::new((0usize, 0usize, 0f64));
    std::thread::scope(|s| {
        for _ in 0..jobs.max(1) {
            s.spawn(|| loop {
                let k = next.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
                let Some((p, _, level)) = parts.get(k) else { break };
                let stem = p.file_stem().unwrap().to_string_lossy().into_owned();
                let ir = std::fs::read(p).unwrap_or_else(|e| fail(format!("{}: {e}", p.display())));
                let t = Instant::now();
                let o = compile::partition(&ir, "<stdin>", *level).unwrap_or_else(|e| fail(format!("{stem}: {e}")));
                let dt = t.elapsed().as_secs_f64();
                drop(ir);
                std::fs::write(out.join(format!("{stem}.o")), &o).unwrap();
                let same = check.as_ref().map(|c| std::fs::read(c.join(format!("{stem}.o"))).ok().as_deref() == Some(&o[..]));
                let mut r = res.lock().unwrap();
                r.0 += 1;
                r.2 += dt;
                if same == Some(false) {
                    r.1 += 1;
                }
                println!(
                    "{stem}: {:?} {:.1} s{} [{}/{}, {:.0} s]",
                    level,
                    dt,
                    match same { Some(true) => ", same", Some(false) => ", DIFFERS", None => "" },
                    r.0,
                    parts.len(),
                    t0.elapsed().as_secs_f64()
                );
            });
        }
    });
    let r = res.into_inner().unwrap();
    println!("compile: {} partitions, {:.0} s wall, {:.0} s in compiles{}", r.0, t0.elapsed().as_secs_f64(), r.2,
             if check.is_some() { format!(", {} differ", r.1) } else { String::new() });
    if r.1 > 0 {
        std::process::exit(1);
    }
}

/// `link <out> <objs.rsp> [--order <hot_order.bin>] [--map <file>] [--print] [-- <libs>...]`
fn link_cmd(args: &[String]) {
    let (mut pos, mut order, mut map, mut libs, mut print) = (Vec::new(), None::<PathBuf>, None::<PathBuf>, Vec::new(), false);
    let mut label_file = None::<PathBuf>;
    let mut it = args.iter();
    while let Some(a) = it.next() {
        match a.as_str() {
            "--order" => order = it.next().map(PathBuf::from),
            "--map" => map = it.next().map(PathBuf::from),
            "--print" => print = true,
            "--labels" => label_file = it.next().map(PathBuf::from),
            "--" => libs.extend(it.by_ref().cloned()),
            _ => pos.push(PathBuf::from(a)),
        }
    }
    let [out, rsp] = &pos[..] else { fail("link <out> <objs.rsp> [--order <hot_order.bin>] [--map <file>] [-- <libs>...]") };
    let objects: Vec<PathBuf> = std::fs::read_to_string(rsp)
        .unwrap_or_else(|e| fail(format!("{}: {e}", rsp.display())))
        .lines()
        .map(|l| PathBuf::from(l.trim().trim_matches('"')))
        .filter(|p| !p.as_os_str().is_empty())
        .collect();
    let dir = out.parent().filter(|d| !d.as_os_str().is_empty()).unwrap_or(std::path::Path::new("."));
    let order = order.map(|b| link::order_file(&b, dir).unwrap_or_else(|e| fail(e)));
    let root = ounce_core::games::root().unwrap_or_else(|e| fail(e));
    let x = link::Exe { out, map: map.as_deref(), report: None, objects: &objects, order: order.as_deref(), libs: &libs };
    #[cfg(windows)]
    let a = link::exe_args_windows(&x, &windows::msvc().lib);
    #[cfg(not(windows))]
    let a = link::exe_args(&x, &link::Sysroot { root: sysroot::find(&root, &config().cache_dir()) });
    if print {
        println!("{}", a.join(" "));
    }
    let t = Instant::now();
    match if cfg!(windows) { link::lld_coff(&a) } else { link::lld(&a) } {
        Ok(m) => {
            print!("{m}");
            println!("linked {}: {} MB in {:.1} s", out.display(), std::fs::metadata(out).map_or(0, |m| m.len() >> 20), t.elapsed().as_secs_f64());
        }
        Err(m) => fail(format!("the link failed:\n{m}")),
    }
    if let Some(f) = label_file {
        let l = labels::read(&f).unwrap_or_else(|e| fail(e));
        let (n, missing) = labels::apply(out, &l).unwrap_or_else(|e| fail(e));
        println!("labels: {n} functions named{}", if missing.is_empty() { String::new() } else {
            format!("; no function for {}", missing.iter().map(|a| format!("{a:08x}")).collect::<Vec<_>>().join(", ")) });
    }
}

/// `lift-compile <out dir> [-j N] [--check <obj dir>] OPTS`: ounce-lift's pipeline and the compile in this process
fn lift_compile(args: &[String]) {
    let jobs = std::thread::available_parallelism().map_or(1, |n| n.get());
    let mut run = ounce_lift::pipeline::Run { jobs, hot_first: true, ..Default::default() };
    let (mut cjobs, mut out, mut check, mut cache_dir) = (jobs, None::<PathBuf>, None::<PathBuf>, None::<PathBuf>);
    let mut stats = None::<PathBuf>;
    let mut it = args.iter();
    while let Some(a) = it.next() {
        let mut val = || PathBuf::from(it.next().unwrap_or_else(|| fail(format!("{a} wants a value"))));
        match a.as_str() {
            "-j" => cjobs = val().to_string_lossy().parse().unwrap_or_else(|_| fail("-j N")),
            "--check" => check = Some(val()),
            "--stats" => stats = Some(val()),
            "--cache" => cache_dir = Some(val()),
            "--game" => run.opts.game = val(),
            "--root" => run.opts.root = val(),
            "--exefs" => run.opts.exefs = Some(val()),
            _ if out.is_none() && !a.starts_with('-') => out = Some(PathBuf::from(a)),
            _ => fail(format!("lift-compile: what is {a}?")),
        }
    }
    let out = out.unwrap_or_else(|| fail("lift-compile <out dir> --game <dir> [-j N] [--check <obj dir>] [--root <dir>] [--exefs <dir>]"));
    let t = Instant::now();
    let cache = cache_dir.map(|d| cache::Cache::open(&d).unwrap_or_else(|e| fail(e)));
    let gate = gate::Gate::new();
    let aux = lift::Aux { gen: None, gen_parts: false, gate: &gate, progress: None };
    let d = lift::lift_compile(&run, &out, cjobs, cache.as_ref(), check.as_deref(), &aux, &liftstamp::Last::default()).unwrap_or_else(|e| fail(e));
    let (cpu, hwm) = ounce_lift::pipeline::usage();
    if let Some(p) = stats {
        let m = liftstats::metrics(&d, t.elapsed().as_secs_f64(), cpu, hwm);
        std::fs::write(&p, m.to_string()).unwrap_or_else(|e| fail(format!("{}: {e}", p.display())));
    }
    println!(
        "lift-compile: {} objects, {:.0} s wall, {:.0} s in compiles, {:.0} s CPU, peak {:.0} MB{}",
        d.objects.len(),
        t.elapsed().as_secs_f64(),
        d.compile_s,
        cpu,
        hwm,
        if check.is_some() { format!(", {} differ", d.differ.len()) } else { String::new() }
    );
    if !d.differ.is_empty() {
        println!("differ: {}", d.differ.join(" "));
        std::process::exit(1);
    }
}

/// clang's resource headers, one rule per kind of ounce: a release's (static LLVM) are `<prefix>/lib/clang/<major>`
/// beside `<prefix>/bin/ounce`, as clang's own driver finds them; a development build's are the system clang's, the
/// folder llvm-config named when it was built
#[cfg(feature = "clang")]
pub(crate) fn resource_dir() -> PathBuf {
    #[cfg(feature = "static-llvm")]
    let dir = std::env::current_exe()
        .ok()
        .and_then(|e| Some(e.parent()?.parent()?.join("lib/clang").join(LLVM_MAJOR.to_string())))
        .unwrap_or_else(|| fail("the executable's folder is not known: no clang resource headers"));
    #[cfg(not(feature = "static-llvm"))]
    let dir = PathBuf::from(env!("HK_CLANG_RESOURCE_DIR"));
    if !dir.join("include/stddef.h").is_file() {
        fail(format!("{} has no clang resource headers (include/stddef.h)", dir.display()));
    }
    dir
}

/// `build <out dir> ...`: the game folder (the executable, image.bin) from the dump, and its checks
#[cfg(feature = "clang")]
/// Puts `from` (moved, or copied beside `to` first) at `to` as a new file: synced, then renamed over the old one. A game
/// running from the folder maps the executable; a copy over it in place (truncate + write)
/// changed its code under it and crashed it. The rename leaves it the old files.
fn install(from: &std::path::Path, to: &std::path::Path, moved: bool) -> Result<(), String> {
    let err = |p: &std::path::Path, e: std::io::Error| format!("{}: {e}", p.display());
    let tmp = if moved { from.to_path_buf() } else { to.with_extension("install.tmp") };
    if !moved {
        std::fs::copy(from, &tmp).map_err(|e| format!("{} -> {}: {e}", from.display(), tmp.display()))?;
    }
    // (opened for writing: Windows flushes only a handle that may write)
    std::fs::OpenOptions::new().write(true).open(&tmp).and_then(|f| f.sync_all()).map_err(|e| err(&tmp, e))?;
    std::fs::rename(&tmp, to).map_err(|e| err(to, e))?;
    // (the folder's entry synced too; Windows opens no folder as a file, and its rename is in the file system's log)
    if cfg!(windows) {
        return Ok(());
    }
    let dir = to.parent().filter(|d| !d.as_os_str().is_empty()).unwrap_or(std::path::Path::new("."));
    std::fs::File::open(dir).and_then(|f| f.sync_all()).map_err(|e| err(dir, e))
}

fn build(args: &[String]) {
    let jobs = gate::default_jobs();
    let mut run = ounce_lift::pipeline::Run { jobs: std::thread::available_parallelism().map_or(1, |n| n.get()), hot_first: true, ..Default::default() };
    let (mut cjobs, mut out, mut check) = (jobs, None::<PathBuf>, None::<PathBuf>);
    let (mut cache_dir, mut version) = (None::<PathBuf>, None::<String>);
    let mut sysroot_dir = None::<PathBuf>;
    let (mut gen, mut gen_parts, mut progress) = (None::<PathBuf>, false, false);
    let (mut dump_src, mut dump_dir, mut title) = (None::<PathBuf>, None::<PathBuf>, None::<String>);
    let mut settings = ounce_tex::convert::Settings::FAST;
    let (mut obj_dir, mut no_textures, mut with_shaders) = (None::<PathBuf>, false, false);
    let (mut ffmpeg, mut sdl_dir, mut libcxx) = (None::<PathBuf>, None::<PathBuf>, None::<PathBuf>);
    let mut static_libs = Vec::<String>::new();
    let mut it = args.iter();
    while let Some(a) = it.next() {
        let mut val = || it.next().cloned().unwrap_or_else(|| fail(format!("{a} wants a value")));
        match a.as_str() {
            "-j" => cjobs = val().parse().unwrap_or_else(|_| fail("-j N")),
            "--check" => check = Some(val().into()),
            "--static-lib" => static_libs.push(val()),
            "--ffmpeg" => ffmpeg = Some(val().into()),
            "--cache" => cache_dir = Some(val().into()),
            "--version" => version = Some(val()),
            "--sysroot" => sysroot_dir = Some(val().into()),
            "--sdl" => sdl_dir = Some(val().into()),
            "--libcxx" => libcxx = Some(val().into()),
            "--gen" => gen = Some(val().into()),
            "--gen-parts" => gen_parts = true,
            "--progress" => progress = true,
            "--game" => run.opts.game = val().into(),
            "--root" => run.opts.root = val().into(),
            "--exefs" => run.opts.exefs = Some(val().into()),
            "--dump" => dump_src = Some(val().into()),
            "--dump-dir" => dump_dir = Some(val().into()),
            "--title" => title = Some(val()),
            "--quality" => settings = textures::quality(&val()),
            "--no-textures" => no_textures = true,
            "--shaders" => with_shaders = true,
            "--obj" => obj_dir = Some(val().into()),
            "--wrap" => {
                let v = val();
                for a in v.split(',') {
                    let n = a.strip_prefix("0x").and_then(|h| u64::from_str_radix(h, 16).ok());
                    run.opts.wrap.push(n.unwrap_or_else(|| fail(format!("--wrap <0x address>[,...], not {a}"))));
                }
            }
            _ if out.is_none() && !a.starts_with('-') => out = Some(PathBuf::from(a)),
            _ => fail(format!("build: what is {a}?")),
        }
    }
    if progress {
        PROGRESS.store(true, std::sync::atomic::Ordering::Relaxed);
        let hook = std::panic::take_hook();
        std::panic::set_hook(Box::new(move |info| {
            println!("@@error {}", info.to_string().replace('\n', "; "));
            hook(info)
        }));
    }
    let (Some(out), Some(ffmpeg), Some(sdl_dir), Some(obj)) = (out, ffmpeg, sdl_dir, obj_dir) else {
        fail("build <out dir> --ffmpeg <dir> --sdl <dir> --game <dir> --obj <dir> [...]")
    };
    let major = llvm::version().split('.').next().and_then(|m| m.parse::<u32>().ok());
    if major != Some(LLVM_MAJOR) {
        fail(format!("this process runs LLVM {}, but the lifter's IR is written for LLVM {LLVM_MAJOR}", llvm::version()));
    }
    let t0 = Instant::now();
    // (a game folder (--dump): the exefs read first, so the lift starts while the romfs is copied into the folder; the
    // build's own files (objects, rt64/, the map, the link order) go to --obj, not into the folder)
    let config = config();
    let game_folder = dump_src.is_some();
    if progress {
        let textures = !no_textures;
        let keys = [(game_folder, "dump"), (true, "host"), (true, "lift"), (true, "link"), (game_folder, "romfs"), (textures, "textures"), (game_folder || with_shaders, "shaders")];
        println!("@@stages {}", keys.iter().filter(|k| k.0).map(|k| k.1).collect::<Vec<_>>().join(" "));
    }
    let hollowed_list = out.join("prepared").join(textures::HOLLOWED);
    let romfs = dump_src.map(|src| {
        stage("dump", "reading the dump and checking it is the game");
        std::fs::create_dir_all(&out).unwrap_or_else(|e| fail(format!("{}: {e}", out.display())));
        let dir = dump_dir.clone().unwrap_or_else(|| out.clone());
        let (d, exefs) = dump::exefs(&src, title.as_deref(), &dir, &run.opts.game, dump_dir.is_some()).unwrap_or_else(|e| fail(e));
        run.opts.exefs_files = Some(std::sync::Arc::new(exefs));
        let stale: Vec<String> = std::fs::read_to_string(&hollowed_list).map(|t| t.lines().map(String::from).collect()).unwrap_or_default();
        dump::romfs(d, dump_dir.is_some().then(|| out.clone()), stale)
    });
    let root = run.opts.root.clone();
    let version = version.unwrap_or_else(|| version::describe(&root));
    let rt64 = obj.join("rt64");
    for d in [&out, &obj, &rt64] {
        std::fs::create_dir_all(d).unwrap_or_else(|e| fail(format!("{}: {e}", d.display())));
    }
    for (name, text) in ounce_lift::gen::rt64(&root).unwrap_or_else(|e| fail(e)) {
        std::fs::write(rt64.join(name), text).unwrap_or_else(|e| fail(e));
    }
    let cache_dir = cache_dir.unwrap_or_else(|| ounce_core::layout::Layout::cache(&config));
    let cache = cache::Cache::open(&cache_dir).unwrap_or_else(|e| fail(e));
    // (the system's headers and libraries: Linux's sysroot, or on Windows MSVC's and the SDK's, windows.rs)
    let sysroot_dir = if cfg!(windows) { None } else { Some(sysroot_dir.unwrap_or_else(|| sysroot::find(&root, &config.cache_dir()))) };
    #[cfg(windows)]
    let msvc = windows::msvc();
    #[cfg(not(windows))]
    let msvc = windows::Msvc { include: Vec::new(), lib: Vec::new() };
    let resource = resource_dir();
    let tc = host::Toolchain { resource_dir: &resource, sysroot: sysroot_dir.as_deref(), msvc: &msvc.include };
    let gate = gate::Gate::new();
    let prog = progress::Progress::new(progress, cjobs, &cache_dir);
    if gen_parts && gen.is_none() {
        fail("--gen-parts wants --gen <dir>");
    }
    let aux = lift::Aux { gen: gen.as_deref(), gen_parts, gate: &gate, progress: Some(&prog) };
    println!("build: {version}; {cjobs} jobs, the memory gate {}", if std::env::var("OUNCE_MEM_GATE").is_ok_and(|v| v == "0") { "off" } else { "on" });
    compile::init().unwrap_or_else(|e| fail(e));
    let game = ounce_lift::game::Game::load(&run.opts.game).unwrap_or_else(|e| fail(e));
    // (a developer's build's texture store key: a walk of the romfs, made beside the lift and the link)
    let tex_key = (!game_folder && !no_textures).then(|| {
        let romfs_dir = config.dump(&game.name).unwrap_or_else(|e| fail(e)).join("romfs");
        let g = game.clone();
        (romfs_dir.clone(), std::thread::spawn(move || textures::dev_key(&romfs_dir, &g, settings)))
    });
    // (the host's C at LLVM's defaults, then the runtime at its two -mllvm options, then the lift and its compile)
    stage("host", "compiling the host's C");
    let t = Instant::now();
    let sources = game.sources(&root).unwrap_or_else(|e| fail(e));
    let host_jobs = host::host_jobs(&root, &rt64, &sources, &version, &ffmpeg, &sdl_dir, libcxx.as_deref()).unwrap_or_else(|e| fail(e));
    let rt = host::rt_job(&root, &rt64);
    let hits = host::compile(&host_jobs, &obj, cjobs, Some(&cache), &tc, &aux).unwrap_or_else(|e| fail(e))
        + host::compile(std::slice::from_ref(&rt), &obj, 1, Some(&cache), &tc, &aux).unwrap_or_else(|e| fail(e));
    println!("host C: {} files ({hits} from the cache) in {:.1} s", host_jobs.len() + 1, t.elapsed().as_secs_f64());
    // (the patch declarations the lift scans, against what the compiler made of them)
    let host_objs: Vec<PathBuf> = host_jobs.iter().filter(|j| j.obj.starts_with("host_")).map(|j| obj.join(&j.obj)).collect();
    match ounce_lift::patch::check_records(&root, &sources, &host_objs) {
        Ok(line) => println!("{line}"),
        Err(e) => fail(e),
    }
    stage("lift", "lifting and compiling the game's code");
    // (the last lift's modules when nothing it reads changed, liftstamp.rs: not for a check against a folder, the
    // partitions' IR or a game folder's exefs in memory)
    let stamp = obj.join("lift.stamp");
    let fixed = liftstamp::fixed(&[
        ("compiler", cache::compiler_id()),
        ("game", run.opts.game.display().to_string()),
        ("root", run.opts.root.display().to_string()),
        ("exefs", format!("{:?}", run.opts.exefs)),
        ("max_func", run.opts.max_func.to_string()),
        ("wrap", format!("{:?}", run.opts.wrap)),
        ("only", format!("{:?} {}", run.only, run.skip)),
        ("gen", format!("{:?}", gen)),
        ("LIFT2_DEFAULT_NAN", std::env::var("LIFT2_DEFAULT_NAN").unwrap_or_default()),
    ]);
    let stampable = check.is_none() && !gen_parts && run.opts.exefs_files.is_none() && run.opts.exefs.is_some();
    let t = Instant::now();
    let reused = if stampable { liftstamp::check(&stamp, &fixed) } else { Err("a check, --gen-parts or a game folder's build".into()) };
    let modules: Vec<liftstamp::Module> = match reused {
        Ok(m) => {
            for x in &m {
                cache.touch_key(&x.key);
            }
            println!("lift and compile: nothing the lift reads changed: the last lift's {} modules ({:.2} s)", m.len(), t.elapsed().as_secs_f64());
            m
        }
        Err(why) => {
            let (known, last) = (liftstamp::known(&stamp), liftstamp::last(&stamp));
            let _ = std::fs::remove_file(&stamp);
            // (what the last lift left: the partitions of the same inputs taken from it, ounce_lift::reuse)
            let deps_file = obj.join("lift.deps");
            run.identity = liftstamp::identity(&known);
            run.prev = stampable.then(|| std::fs::read(&deps_file).ok().and_then(|b| ounce_lift::reuse::Deps::decode(&b).ok())).flatten().map(std::sync::Arc::new);
            println!("lift: {why}");
            if let Some(g) = gen.as_deref() {
                // (an earlier lift's partitions: the count changes with the code, and without --gen-parts none are current)
                for e in std::fs::read_dir(g).into_iter().flatten().flatten() {
                    let n = e.file_name().to_string_lossy().into_owned();
                    if n.starts_with("lift_") && n.ends_with(".ll") {
                        let _ = std::fs::remove_file(e.path());
                    }
                }
            }
            let process = liftstamp::process_files();
            let process: Vec<_> = process.iter().map(|p| (p.clone(), ounce_lift::input::Ident::of(p), ounce_lift::input::View::Whole)).collect();
            ounce_lift::input::record();
            let d = lift::lift_compile(&run, &obj, cjobs, Some(&cache), check.as_deref(), &aux, &last).unwrap_or_else(|e| fail(e));
            let mut read = ounce_lift::input::take();
            println!(
                "lift and compile: {} modules ({} from the cache, {} of them partitions not lifted again), the lift's state freed at {:.0} s; {:.0} s",
                d.objects.len(),
                d.cached,
                d.reused,
                d.lift_s,
                t0.elapsed().as_secs_f64()
            );
            if !d.differ.is_empty() {
                fail(format!("objects unlike the check folder's: {}", d.differ.join(" ")));
            }
            prog.save();
            let m: Vec<liftstamp::Module> = d.objects.iter().map(|(name, ir, key)| liftstamp::Module { name: name.clone(), ir: *ir, key: key.clone() }).collect();
            if stampable {
                read.extend(process);
                let t = Instant::now();
                match liftstamp::write(&stamp, &fixed, &read, &d.wrote, &m, &known) {
                    Ok(()) => println!("lift: its stamp, {} files read, written in {:.2} s", read.len(), t.elapsed().as_secs_f64()),
                    Err(e) => println!("lift: no stamp ({e}): the next build lifts again"),
                }
                if let Some(deps) = &d.deps {
                    let tmp = deps_file.with_extension("deps.tmp");
                    if let Err(e) = std::fs::write(&tmp, deps.encode()).and_then(|_| std::fs::rename(&tmp, &deps_file)) {
                        println!("lift: {}: {e}", deps_file.display());
                    }
                }
            }
            m
        }
    };
    // (the link's order: the partitions largest IR first, the generated code, the runtime, the host)
    let mut parts: Vec<&liftstamp::Module> = modules.iter().filter(|o| o.name.starts_with("lift_")).collect();
    parts.sort_by_key(|o| std::cmp::Reverse(o.ir));
    let mut objects: Vec<PathBuf> = parts.iter().map(|o| obj.join(format!("{}.o", o.name))).collect();
    for g in ["a64_table", "a64_hooks", "a64_code_slots", "a64_data_slots", "a64_stubs", "hos_image", "nvn2_exports"] {
        objects.push(obj.join(format!("{g}.o")));
    }
    objects.push(obj.join(&rt.obj));
    objects.extend(host_jobs.iter().map(|j| obj.join(&j.obj)));
    // (linked and labelled beside, then renamed over the old one: see install)
    let exe = out.join(format!("{}.new", game.exe));
    // (the link map on Windows, where it names the functions; on Linux the labels do, and the weak check reads the
    // link's report, link.rs LINK_GC and LINK_EXTRACTED)
    let map = obj.join(format!("{}.map", game.exe));
    let game_dir = if run.opts.game.is_dir() { run.opts.game.clone() } else { run.opts.game.parent().unwrap().to_path_buf() };
    let order_bin = game_dir.join("hot_order.bin");
    let order = order_bin.exists().then(|| link::order_file(&order_bin, &obj).unwrap_or_else(|e| fail(e)));
    let ffmpeg_libs: &[&str] = if cfg!(windows) { &windows::FFMPEG_LIBS } else { &ffmpeg::LIBS };
    let mut libs: Vec<String> = static_libs;
    libs.extend(ffmpeg_libs.iter().map(|l| ffmpeg.join("lib").join(l).to_string_lossy().into_owned()));
    libs.push(sdl_dir.join(if cfg!(windows) { windows::SDL_LIB } else { sdl::LIB }).to_string_lossy().into_owned());
    let x = link::Exe { out: &exe, map: cfg!(windows).then_some(map.as_path()), report: (!cfg!(windows)).then_some(obj.as_path()), objects: &objects, order: order.as_deref(), libs: &libs };
    stage("link", "linking");
    let t = Instant::now();
    let link_args = if cfg!(windows) { link::exe_args_windows(&x, &msvc.lib) } else { link::exe_args(&x, &link::Sysroot { root: sysroot_dir.clone().unwrap() }) };
    let _ = std::fs::write(obj.join("link.args"), link_args.join("\n") + "\n");
    // (the last build's link of the same files, its executable and image installed as it left them: no link, linkstamp.rs)
    let link_stamp = obj.join("link.stamp");
    let link_key = linkstamp::key(&link_args, &[game.labels.clone(), obj.join("image.bin")]);
    let made: Vec<PathBuf> = [out.join(&game.exe), out.join("image.bin"), obj.join(link::LINK_GC), obj.join(link::LINK_EXTRACTED)].into();
    let relink = cfg!(windows) || !linkstamp::current(&link_stamp, &link_key, &made);
    if relink {
        let _ = std::fs::remove_file(&link_stamp);
        let linked = if cfg!(windows) { link::lld_coff(&link_args) } else { link::lld(&link_args) };
        if let Err(m) = linked {
            fail(format!("the link failed:\n{m}"));
        }
        // (the labels rename ELF symbols; on Windows the link map names the functions)
        let n = if cfg!(windows) {
            0
        } else {
            let l = labels::read(&game.labels).unwrap_or_else(|e| fail(e));
            labels::apply(&exe, &l).unwrap_or_else(|e| fail(e)).0
        };
        println!("linked {} ({} MB, {n} functions named) in {:.1} s", out.join(&game.exe).display(), std::fs::metadata(&exe).map_or(0, |m| m.len() >> 20), t.elapsed().as_secs_f64());
    } else {
        println!("link: nothing it reads changed, the executable and the image as the last build installed them");
    }
    // (the folder the game runs from: the image beside the executable, where ounce_GameFolder.cpp looks without an argument)
    let mut installs: Vec<(PathBuf, PathBuf)> = if relink { vec![(obj.join("image.bin"), out.join("image.bin"))] } else { Vec::new() };
    // (Windows: the DLLs the executable links, SDL's and FFmpeg's, beside it)
    if cfg!(windows) {
        installs.push((sdl_dir.join(windows::SDL_DLL), out.join("SDL3.dll")));
        installs.extend(windows::FFMPEG_DLLS.iter().map(|d| (ffmpeg.join("bin").join(d), out.join(d))));
    }
    for (from, to) in installs {
        if from != to {
            install(&from, &to, false).unwrap_or_else(|e| fail(e));
        }
    }
    if relink {
        install(&exe, &out.join(&game.exe), true).unwrap_or_else(|e| fail(e));
        if !cfg!(windows) {
            if let Err(e) = linkstamp::write(&link_stamp, &link_key, &made) {
                println!("link: no stamp ({e})");
            }
        }
    }
    // (the window's title and icon, which the runtime reads beside the executable)
    std::fs::write(out.join("title.txt"), format!("{}\n", game.title)).unwrap_or_else(|e| fail(format!("title.txt: {e}")));
    if let Some(icon) = &game.icon {
        std::fs::copy(icon, out.join("icon.bmp")).unwrap_or_else(|e| fail(format!("{}: {e}", icon.display())));
    }
    if let Some(r) = romfs {
        stage("romfs", "copying the romfs");
        dump::finish_romfs(r).unwrap_or_else(|e| fail(e));
    }
    // (the prepared assets: the texture store from the romfs; in a game folder, from its romfs, whose texture files
    // are then written with their texels zeroed: the back end takes them from the store)
    if game_folder && !no_textures {
        stage("textures", "converting the textures");
        let t = Instant::now();
        let hollow = ounce_tex::run::HollowTo { dir: out.join("romfs"), level: textures::HOLLOW_LEVEL };
        let st = textures::make(&out.join("romfs"), &out.join("prepared/tex"), &game, settings, cjobs, Vec::new(), Some(hollow)).unwrap_or_else(|e| fail(e));
        let mut list = st.hollowed.join("\n");
        list.push('\n');
        std::fs::write(&hollowed_list, list).unwrap_or_else(|e| fail(format!("{}: {e}", hollowed_list.display())));
        println!("textures and the romfs's texture files: {:.0} s", t.elapsed().as_secs_f64());
    } else if let Some((romfs_dir, key)) = tex_key {
        // (a developer's build: its store kept, copied from the main checkout's or converted: textures::dev_store)
        stage("textures", "preparing the textures");
        let key = key.join().unwrap_or_else(|_| fail("the texture store's key: its thread panicked")).unwrap_or_else(|e| fail(e));
        textures::dev_store(&root, &out, &romfs_dir, &game, settings, cjobs, key).unwrap_or_else(|e| fail(e));
    }
    // (shaders ahead of time: a player's game folder always, a developer's build with --shaders, shaders.rs)
    if game_folder || with_shaders {
        stage("shaders", "preparing the shaders");
        let romfs_dir = if game_folder { out.join("romfs") } else { config.dump(&game.name).unwrap_or_else(|e| fail(e)).join("romfs") };
        shaders::step(&romfs_dir, &game, &out).unwrap_or_else(|e| fail(e));
    }
    if game_folder {
        // (the saves: the host keeps them in user/ beside the executable when the folder has one)
        let user = out.join("user");
        std::fs::create_dir_all(&user).unwrap_or_else(|e| fail(format!("{}: {e}", user.display())));
    }
    // (the build stamp `ounce run` compares with the checkout: the commit, then the version text)
    let commit = std::process::Command::new("git").arg("-C").arg(&root).args(["rev-parse", "HEAD"]).output().ok()
        .filter(|o| o.status.success()).map_or("unknown".into(), |o| String::from_utf8_lossy(&o.stdout).trim().to_string());
    std::fs::write(out.join("build.txt"), format!("{commit}\n{version}\n")).unwrap_or_else(|e| fail(format!("build.txt: {e}")));
    let days = config.cache_days();
    let pruned = if cache.prune_due() {
        let (pn, pf, pk) = cache.prune(days);
        format!("{pn} files unused for {days} days removed ({} MB), {} MB kept", pf >> 20, pk >> 20)
    } else {
        "pruned within the hour".into()
    };
    let (cpu, hwm) = ounce_lift::pipeline::usage();
    println!("build: {:.1} s wall, {cpu:.0} s CPU, peak {hwm:.0} MB; cache: {pruned}", t0.elapsed().as_secs_f64());
    stage("done", &out.display().to_string());
}

#[cfg(test)]
mod tests {
    use super::default_exclusive;
    use std::io::{Read, Seek};

    #[test]
    fn install_leaves_an_open_file_its_old_contents() {
        let d = std::env::temp_dir().join(format!("hk-install-{}", std::process::id()));
        std::fs::create_dir_all(&d).unwrap();
        let (new, live) = (d.join("new.so"), d.join("live.so"));
        std::fs::write(&live, b"old contents").unwrap();
        std::fs::write(&new, b"new").unwrap();
        let mut held = std::fs::File::open(&live).unwrap();
        super::install(&new, &live, false).unwrap();
        assert!(new.exists(), "a copy keeps its source");
        let mut s = String::new();
        held.seek(std::io::SeekFrom::Start(0)).unwrap();
        held.read_to_string(&mut s).unwrap();
        assert_eq!(s, "old contents");
        assert_eq!(std::fs::read(&live).unwrap(), b"new");
        super::install(&new, &live, true).unwrap();
        assert!(!new.exists(), "a move takes its source");
        assert_eq!(std::fs::read_dir(&d).unwrap().count(), 1, "no temporary file left");
        std::fs::remove_dir_all(&d).unwrap();
    }

    fn after(words: &str, checkout: bool) -> String {
        let mut argv: Vec<String> = words.split(' ').map(str::to_string).collect();
        default_exclusive(&mut argv, checkout);
        argv.join(" ")
    }

    #[test]
    fn a_checkout_takes_the_lock_unless_told_not_to() {
        assert_eq!(after("test oot --repeat 3 --against abc", true), "test oot --repeat 3 --against abc --exclusive");
        assert_eq!(after("run oot --headless", true), "run oot --headless --exclusive");
        assert_eq!(after("build oot --exclusive", true), "build oot --exclusive");
        assert_eq!(after("build oot --no-exclusive", true), "build oot");
        assert_eq!(after("run oot", true), "run oot");
        assert_eq!(after("tool portable x", true), "tool portable x");
        assert_eq!(after("build oot", false), "build oot");
    }
}

//! `ounce statecmp <game> --label <label> --ref <commit> --test <test> [--only N] [--dump <spec>]... [--follow D:S]`:
//! what a function's calls leave, compared between a build where the label runs the game's body (the reference, the
//! sources of <commit>) and this checkout's, for the functions the twin cannot sample (docs/twin.md, "When the twin
//! can't run the body"). Both are statecmp builds (`ounce build <game> --statecmp <label>`: f_<label> calls
//! libs/src/ounce/ounce_StateCompare.cpp around the function, ounce/lift part.rs), built by this ounce. The reference's checkout and build
//! are kept in the main checkout's work/statecmp/<commit>/, under a lock, for every worktree. The test runs twice from
//! the reference and once from this build; each run writes the calls' dumps, which are compared call by call after
//! their pointers are rewritten (relative to an object of the same call, else to their region, a code pointer as its
//! guest address). A word the two reference runs leave different is reported apart, not as a difference.

use crate::fail;
use ounce_core::layout::{Kind, Layout};
use std::collections::{BTreeMap, BTreeSet, HashMap};
use std::fmt::Write as _;
use std::path::{Path, PathBuf};
use std::process::Command;

/// The entries of a list of labels (games/<game>/labels.txt) or 0x addresses, comma-separated
pub fn entries(game_dir: &Path, list: &str) -> Result<Vec<u64>, String> {
    let labels = std::fs::read_to_string(game_dir.join("labels.txt")).unwrap_or_default();
    list.split(',')
        .filter(|l| !l.is_empty())
        .map(|l| {
            if let Some(h) = l.strip_prefix("0x") {
                return u64::from_str_radix(h, 16).map_err(|_| format!("{l}: no address"));
            }
            labels
                .lines()
                .find_map(|line| {
                    let mut w = line.split_whitespace();
                    let (a, n) = (w.next()?, w.next()?);
                    (n == l).then(|| u64::from_str_radix(a, 16).ok()).flatten()
                })
                .ok_or_else(|| format!("{l}: no such label in {}", game_dir.join("labels.txt").display()))
        })
        .collect()
}

/// A class's size from libs' headers: `static_assert(sizeof(<Name>) == <n>)`, the name's last part; a qualified name
/// (gsys::DepthPicks) prefers the headers of its first part's folder (libs/include/gsys)
fn type_size(root: &Path, name: &str) -> Result<u64, String> {
    let (ns, last) = name.rsplit_once("::").map_or(("", name), |(a, b)| (a.split("::").next().unwrap_or(""), b));
    let re = regex::Regex::new(&format!(r"static_assert\(\s*sizeof\(\s*(?:[A-Za-z_:]*::)?{}\s*\)\s*==\s*(0x[0-9a-fA-F]+|[0-9]+)\s*[,)]", regex::escape(last))).unwrap();
    let mut found: Vec<(bool, u64, String)> = Vec::new();
    // (the settings classes' headers are made in the renderer's build folder)
    let mut stack = vec![root.join("libs/include"), root.join("work/renderer/libs/settings")];
    while let Some(d) = stack.pop() {
        for e in std::fs::read_dir(&d).into_iter().flatten().flatten() {
            let p = e.path();
            if p.is_dir() {
                stack.push(p);
            } else if p.extension().is_some_and(|x| x == "h") {
                let t = std::fs::read_to_string(&p).unwrap_or_default();
                for c in re.captures_iter(&t) {
                    let v = &c[1];
                    let n = v.strip_prefix("0x").map_or_else(|| v.parse().ok(), |h| u64::from_str_radix(h, 16).ok());
                    let home = !ns.is_empty() && p.starts_with(root.join("libs/include").join(ns));
                    found.push((home, n.unwrap_or(0), p.strip_prefix(root).unwrap_or(&p).display().to_string()));
                }
            }
        }
    }
    let home: Vec<_> = found.iter().filter(|f| f.0).collect();
    let pick: Vec<_> = if home.is_empty() { found.iter().collect() } else { home };
    let sizes: BTreeSet<u64> = pick.iter().map(|f| f.1).collect();
    match sizes.len() {
        1 => Ok(*sizes.iter().next().unwrap()),
        0 => Err(format!("{name}: no static_assert(sizeof({last}) == <n>) in libs/include: give the bytes")),
        _ => Err(format!("{name}: sizes {} ({}): qualify it or give the bytes", sizes.iter().map(|s| format!("{s:#x}")).collect::<Vec<_>>().join(", "), pick.iter().map(|f| f.2.as_str()).collect::<Vec<_>>().join(", "))),
    }
}

/// A --dump spec, `<root>[+<off>->]...:<size or class>` (x0..x7 the call's registers, ret its result; +0x10-> the pointer
/// at +0x10 of what the call left), as ounce_StateCompare.cpp reads it: `obj <root>[,<off>]... <size>`
fn dump_line(root: &Path, spec: &str) -> Result<String, String> {
    let (path, size) = spec.split_once(':').ok_or_else(|| format!("--dump {spec}: <root>[+<off>->]...:<size or class>"))?;
    let size = match size.strip_prefix("0x").map(|h| u64::from_str_radix(h, 16)) {
        Some(Ok(n)) => n,
        Some(Err(_)) => return Err(format!("--dump {spec}: the size {size}")),
        None if size.chars().all(|c| c.is_ascii_digit()) => size.parse().unwrap(),
        None => type_size(root, size)?,
    };
    let (reg, mut rest) = path.split_at(path.find('+').unwrap_or(path.len()));
    if !(reg == "ret" || (reg.len() == 2 && reg.starts_with('x') && ('0'..='7').contains(&reg.chars().nth(1).unwrap()))) {
        return Err(format!("--dump {spec}: the root is x0..x7 or ret"));
    }
    let mut line = format!("obj {reg}");
    while !rest.is_empty() {
        let Some(r) = rest.strip_prefix('+') else { return Err(format!("--dump {spec}: +<off>-> after the root")) };
        let (off, after) = r.split_once("->").ok_or_else(|| format!("--dump {spec}: +<off>-> (a pointer followed)"))?;
        let o = off.strip_prefix("0x").map_or_else(|| off.parse().ok(), |h| u64::from_str_radix(h, 16).ok());
        let o = o.ok_or_else(|| format!("--dump {spec}: the offset {off}"))?;
        let _ = write!(line, ",{o:#x}");
        rest = after;
    }
    Ok(format!("{line} {size:#x}"))
}

/// The renderer's GPU addresses (libs/src/vk/vk_address_map.cpp: NVN_GPU_BASE, VBASE and the virtual pools' terabyte)
const GPU_VA: (u64, u64) = (0x4000_0000, 0x200_0000_0000);

/// One call's dump (libs/src/ounce/ounce_StateCompare.cpp)
#[derive(Default)]
struct Call {
    n: u64,
    lr: u64,
    ranges: Vec<(String, u64, u64)>,
    args: Vec<u64>,
    ret: u64,
    objs: Vec<(String, u64, Vec<u8>)>,
    codes: HashMap<u64, u64>,
}

fn hex(s: &str) -> u64 {
    u64::from_str_radix(s.trim_start_matches("0x"), 16).unwrap_or(0)
}

fn read_calls(path: &Path) -> Result<BTreeMap<u64, Call>, String> {
    let text = std::fs::read_to_string(path).map_err(|e| format!("{}: {e}", path.display()))?;
    let mut out = BTreeMap::new();
    let mut c = Call::default();
    for line in text.lines() {
        let w: Vec<&str> = line.splitn(5, ' ').collect();
        match w[0] {
            "call" if w.len() >= 5 => c = Call { n: w[1].parse().unwrap_or(0), lr: hex(w[4]), ..Default::default() },
            "range" if w.len() >= 4 => c.ranges.push((w[1].to_string(), hex(w[2]), hex(w[3]))),
            "arg" if w.len() >= 3 => c.args.push(hex(w[2])),
            "ret" if w.len() >= 2 => c.ret = hex(w[1]),
            "obj" if w.len() >= 5 => {
                let b = w[4].as_bytes();
                let bytes = (0..b.len() / 2).map(|k| u8::from_str_radix(std::str::from_utf8(&b[2 * k..2 * k + 2]).unwrap_or("0"), 16).unwrap_or(0)).collect();
                // (the runtime names a spec's pointer hops x0,0x10: x0+0x10->)
                let mut parts = w[1].split(',');
                let mut path = parts.next().unwrap_or("").to_string();
                for p in parts {
                    let (off, rest) = p.split_at(p.find('+').unwrap_or(p.len()));
                    path = format!("{path}+{off}->{rest}");
                }
                c.objs.push((path, hex(w[2]), bytes));
            }
            "code" if w.len() >= 3 => {
                c.codes.insert(hex(w[1]), hex(w[2]));
            }
            "end" => {
                let call = std::mem::take(&mut c);
                out.insert(call.n, call);
            }
            _ => {}
        }
    }
    Ok(out)
}

/// A word as two builds can compare it: a pointer into an object of the call (@<path>+<off>), a code pointer (code
/// <guest address>), a pointer into a region (<kind>+<off>), else its value
fn word(c: &Call, v: u64) -> String {
    if let Some(g) = c.codes.get(&v) {
        return format!("code {g:#x}");
    }
    if v >= 0x10000 {
        if let Some((p, a, _)) = c.objs.iter().find(|(_, a, b)| v >= *a && v < a + b.len() as u64) {
            return format!("@{p}+{:#x}", v - a);
        }
        // (a pool mapped from Vulkan first: it may lie in a region)
        let r = c.ranges.iter().filter(|r| r.0 == "gpu").chain(c.ranges.iter().filter(|r| r.0 != "gpu")).find(|r| v >= r.1 && v - r.1 < r.2);
        if let Some((k, base, _)) = r {
            return format!("{k}+{:#x}", v - base);
        }
    }
    format!("{v:#x}")
}

/// A call's words by (object, offset), as word() reads them; the bytes after an object's last whole word one by one
fn words(c: &Call, ret: bool) -> BTreeMap<(String, u64), String> {
    let mut m = BTreeMap::new();
    if ret {
        m.insert(("ret".to_string(), 0), word(c, c.ret));
    }
    for (p, _, b) in &c.objs {
        for (k, ch) in b.chunks(8).enumerate() {
            let s = if ch.len() == 8 { word(c, u64::from_le_bytes(ch.try_into().unwrap())) } else { ch.iter().map(|x| format!("{x:02x}")).collect() };
            m.insert((p.clone(), 8 * k as u64), s);
        }
    }
    m
}

/// The keys two calls' words differ at (a key one of them lacks: an object only one dumped, or past the other's end)
fn differ(a: &BTreeMap<(String, u64), String>, b: &BTreeMap<(String, u64), String>) -> Vec<(String, u64)> {
    let keys: BTreeSet<&(String, u64)> = a.keys().chain(b.keys()).collect();
    keys.into_iter().filter(|k| a.get(*k) != b.get(*k)).cloned().collect()
}

struct Opts {
    label: String,
    /// the result compared (the inventory says the label returns one, or --ret)
    ret: bool,
    /// the argument registers compared (the inventory's registers column), as two builds see them (word())
    args: Vec<usize>,
    reference: String,
    test: String,
    only: u64,
    dumps: Vec<String>,
    follow: (u64, u64),
    set: Vec<String>,
    exclusive: bool,
    /// the last runs' dumps compared again, nothing built or run
    no_run: bool,
}

/// The main checkout (the worktrees' common one), where work/statecmp/ is shared
pub(crate) fn main_checkout(root: &Path) -> PathBuf {
    let out = Command::new("git").arg("-C").arg(root).args(["rev-parse", "--path-format=absolute", "--git-common-dir"]).output();
    let dir = out.ok().filter(|o| o.status.success()).map(|o| PathBuf::from(String::from_utf8_lossy(&o.stdout).trim()));
    dir.and_then(|d| d.parent().map(Path::to_path_buf)).unwrap_or_else(|| fail("statecmp: no git checkout (git rev-parse --git-common-dir)"))
}

pub(crate) fn git(root: &Path, args: &[&str]) -> Result<String, String> {
    let o = Command::new("git").arg("-C").arg(root).args(args).output().map_err(|e| format!("git: {e}"))?;
    if !o.status.success() {
        return Err(format!("git {}: {}", args.join(" "), String::from_utf8_lossy(&o.stderr).trim()));
    }
    Ok(String::from_utf8_lossy(&o.stdout).trim().to_string())
}

/// Before it was libs'
const OLD_WRAPPER: &str = "runtime/statecmp.c";
/// The last commit that has it: a commit older than the file is given that copy
const OLD_WRAPPER_COMMIT: &str = "4ec07d5b3";
/// What a checkout has around the wrapped function: libs' file, or an older commit's
fn wrapper(dir: &Path) -> Option<PathBuf> {
    ["libs/src/ounce/ounce_StateCompare.cpp", OLD_WRAPPER].iter().map(|f| dir.join(f)).find(|p| p.is_file())
}

/// The reference's checkout at <commit>, made once: a worktree of the main checkout, detached, with the wrapper
/// (OLD_WRAPPER_COMMIT's, when the commit is older than any) and this ounce where its Meson build looks for one
pub(crate) fn reference_checkout(root: &Path, dir: &Path, commit: &str) -> Result<(), String> {
    if !dir.join("runtime/sources.txt").is_file() {
        let main = main_checkout(root);
        let _ = git(&main, &["worktree", "prune"]);
        git(&main, &["worktree", "add", "--detach", &dir.to_string_lossy(), commit])?;
    }
    if wrapper(dir).is_none() {
        // (its settings are this checkout's, unknown to that runtime: the copy reads the environment, as run_both gives it)
        let c = git(root, &["show", &format!("{OLD_WRAPPER_COMMIT}:{OLD_WRAPPER}")])?;
        let c = c.replace("setting_str(SET_DBG_STATECMP_OUT)", "getenv(\"HOS_STATECMP_OUT\")").replace("setting_str(SET_DBG_STATECMP)", "getenv(\"HOS_STATECMP\")");
        std::fs::write(dir.join(OLD_WRAPPER), c).map_err(|e| format!("{OLD_WRAPPER}: {e}"))?;
        let name = "statecmp.c";
        let list = dir.join("runtime/sources.txt");
        let t = std::fs::read_to_string(&list).map_err(|e| e.to_string())?;
        let t = if t.contains("\ntexwatch.c\n") { t.replacen("\ntexwatch.c\n", &format!("\ntexwatch.c\n{name}\n"), 1) } else { t + name + "\n" };
        std::fs::write(&list, t).map_err(|e| e.to_string())?;
    }
    let ounce = dir.join("ounce/target/release/ounce");
    let exe = std::env::current_exe().map_err(|e| e.to_string())?;
    if std::fs::read_link(&ounce).ok().as_deref() != Some(exe.as_path()) {
        std::fs::create_dir_all(ounce.parent().unwrap()).map_err(|e| e.to_string())?;
        let _ = std::fs::remove_file(&ounce);
        #[cfg(unix)]
        std::os::unix::fs::symlink(&exe, &ounce).map_err(|e| format!("{}: {e}", ounce.display()))?;
    }
    Ok(())
}

/// This ounce again in `root` (OUNCE_CHECKOUT), its output in `log`; Err: the log's last lines
pub(crate) fn child(root: &Path, args: &[String], env: &[(&str, String)], log: &Path) -> Result<String, String> {
    let exe = std::env::current_exe().map_err(|e| e.to_string())?;
    let f = std::fs::File::create(log).map_err(|e| format!("{}: {e}", log.display()))?;
    let st = Command::new(exe)
        .current_dir(root)
        .env("OUNCE_CHECKOUT", root)
        .envs(env.iter().map(|(k, v)| (*k, v.as_str())))
        .args(args)
        .stdout(f.try_clone().map_err(|e| e.to_string())?)
        .stderr(f)
        .status()
        .map_err(|e| e.to_string())?;
    let text = std::fs::read_to_string(log).unwrap_or_default();
    let tail: Vec<&str> = text.lines().rev().take(12).collect::<Vec<_>>().into_iter().rev().collect();
    if st.success() { Ok(tail.join("\n")) } else { Err(format!("{} ({st}); the log is {}:\n{}", args.join(" "), log.display(), tail.join("\n"))) }
}

pub fn command(args: &[String]) {
    let (layout, game, rest) = crate::commands::game_args("statecmp", args);
    let mut o = Opts { no_run: false, ret: false, args: Vec::new(), label: String::new(), reference: String::new(), test: String::new(), only: 0, dumps: Vec::new(), follow: (1, 0x100), set: Vec::new(), exclusive: false };
    let mut it = rest.iter();
    while let Some(a) = it.next() {
        let mut val = || it.next().cloned().unwrap_or_else(|| fail(format!("{a} wants a value")));
        match a.as_str() {
            "--label" => o.label = val(),
            "--ref" => o.reference = val(),
            "--test" | "--name" => o.test = val(),
            "--only" => o.only = val().parse().unwrap_or_else(|_| fail("--only N (calls)")),
            "--dump" => o.dumps.push(val()),
            "--follow" => {
                let v = val();
                let p = v.split_once(':').and_then(|(d, s)| Some((d.parse().ok()?, s.strip_prefix("0x").map_or_else(|| s.parse().ok(), |h| u64::from_str_radix(h, 16).ok())?)));
                o.follow = p.unwrap_or_else(|| fail("--follow <depth>:<bytes>, such as 1:0x100"));
            }
            "--set" => o.set.push(val()),
            "--ret" => o.ret = true,
            "--no-run" => o.no_run = true,
            "--exclusive" => o.exclusive = true,
            _ => fail(format!("statecmp: what is {a}? (ounce help)")),
        }
    }
    if o.label.is_empty() || o.reference.is_empty() || o.test.is_empty() {
        fail("statecmp <game> --label <label> --ref <commit> --test <test> [--only N] [--dump <root>[+<off>->]...:<size or class>]... [--follow D:S]");
    }
    if !game.tests.contains_key(&o.test) {
        fail(format!("statecmp: no test {} in games/{}/tests.toml", o.test, game.name));
    }
    if o.dumps.is_empty() {
        o.dumps.push("x0:0x100".into());
    }
    // (what the label takes and returns, from the inventory when libs declares it: else neither is compared)
    let inventory = if game.spine { std::fs::read_to_string(crate::tables::boundary(&layout)).unwrap_or_default() } else { String::new() };
    if let Some(c) = inventory.lines().map(|l| l.split('\t').collect::<Vec<_>>()).find(|c| c.len() > 4 && c[1] == o.label) {
        o.ret |= c[3] != "none";
        o.args = c[4].split(',').filter_map(|r| r.get(1..)?.parse().ok()).filter(|k| *k < 8).collect();
    }
    let entry = entries(&game.dir, &o.label).unwrap_or_else(|e| fail(format!("statecmp: {e}")));
    let [entry] = entry[..] else { fail("statecmp: one label") };
    let mut spec = vec![format!("calls {}", o.only), format!("follow {} {:#x}", o.follow.0, o.follow.1)];
    for d in &o.dumps {
        spec.push(dump_line(&layout.root, d).unwrap_or_else(|e| fail(format!("statecmp: {e}"))));
    }
    let spec = spec.join(";");
    let commit = git(&layout.root, &["rev-parse", &format!("{}^{{commit}}", o.reference)]).unwrap_or_else(|e| fail(format!("statecmp: --ref: {e}")));
    let cache = main_checkout(&layout.root).join("work/statecmp");
    std::fs::create_dir_all(&cache).unwrap_or_else(|e| fail(format!("{}: {e}", cache.display())));
    let mine = Layout { root: layout.root.clone(), game: game.name.clone(), kind: Kind::Statecmp };
    let out = mine.work().join("statecmp");
    std::fs::create_dir_all(&out).unwrap_or_else(|e| fail(format!("{}: {e}", out.display())));
    let ex: Vec<String> = if o.exclusive { vec!["--exclusive".into()] } else { Vec::new() };
    if !o.no_run {
        run_both(&o, &layout, &game, entry, &spec, &commit, &cache, &out, &ex);
    }
    let read = |side: &str| read_calls(&out.join(format!("{}-{side}.txt", o.label))).unwrap_or_else(|e| fail(format!("statecmp: {e}")));
    let (r1, r2, this) = (read("ref1"), read("ref2"), read("this"));
    let (report, differs) = compare(&o, &r1, &r2, &this);
    let file = out.join(format!("{}.txt", o.label));
    std::fs::write(&file, &report).unwrap_or_else(|e| fail(e));
    print!("{report}");
    println!("statecmp: the report is {}", file.display());
    std::process::exit(if differs { 1 } else { 0 });
}

/// The two builds (this checkout's, the reference's unless it is current) and the three runs, which write the dumps
#[allow(clippy::too_many_arguments)]
fn run_both(o: &Opts, layout: &Layout, game: &ounce_core::games::Game, entry: u64, spec: &str, commit: &str, cache: &Path, out: &Path, ex: &[String]) {
    let refdir = cache.join(commit);
    let mine = Layout { root: layout.root.clone(), game: game.name.clone(), kind: Kind::Statecmp };

    // (this checkout's statecmp build, beside its normal one)
    let wrap = format!("{entry:#x}");
    let build_args = |_: ()| -> Vec<String> { [vec!["build".into(), game.name.clone(), "--statecmp".into(), wrap.clone()], ex.to_vec()].concat() };
    println!("statecmp: {} ({entry:#x}) against {} ({}), test {}", o.label, o.reference, &commit[..12], o.test);
    println!("statecmp: this checkout's build ({})", mine.work().display());
    child(&layout.root, &build_args(()), &[], &out.join("build.log")).unwrap_or_else(|e| fail(format!("statecmp: this checkout's build failed: {e}")));

    // (the reference: its checkout and build kept for every worktree, under its lock while it is built and run)
    let lock_path = cache.join(format!("{commit}.lock"));
    let lock = std::fs::OpenOptions::new().create(true).truncate(false).write(true).open(&lock_path).unwrap_or_else(|e| fail(format!("{}: {e}", lock_path.display())));
    if lock.try_lock().is_err() {
        println!("statecmp: waiting for {} (another statecmp builds or runs this reference)", lock_path.display());
        lock.lock().unwrap_or_else(|e| fail(format!("{}: {e}", lock_path.display())));
    }
    reference_checkout(&layout.root, &refdir, commit).unwrap_or_else(|e| fail(format!("statecmp: the reference's checkout: {e}")));
    let theirs = Layout { root: refdir.clone(), game: game.name.clone(), kind: Kind::Statecmp };
    let stamp = theirs.work().join("statecmp-wrap.txt");
    let exe_now = std::env::current_exe().ok().and_then(|e| std::fs::metadata(e).ok()?.modified().ok());
    let built = std::fs::read_to_string(&stamp).ok().is_some_and(|s| s.trim() == wrap)
        && theirs.game_dir().join(&game.exe).is_file()
        && std::fs::metadata(&stamp).ok().and_then(|m| m.modified().ok()) >= exe_now;
    if built {
        println!("statecmp: the reference's build ({}) is current", theirs.work().display());
    } else {
        println!("statecmp: the reference's build ({})", theirs.work().display());
        std::fs::create_dir_all(theirs.work()).unwrap_or_else(|e| fail(e));
        let _ = std::fs::remove_file(&stamp);
        child(&refdir, &build_args(()), &[], &theirs.work().join("statecmp-build.log")).unwrap_or_else(|e| fail(format!("statecmp: the reference's build failed: {e}")));
        std::fs::write(&stamp, &wrap).unwrap_or_else(|e| fail(e));
    }

    let env_copy = wrapper(&refdir).and_then(|p| std::fs::read_to_string(p).ok()).is_some_and(|c| c.contains("getenv(\"HOS_STATECMP\")"));
    // (the test: twice from the reference, once from this build, as the lock gives them slots)
    let runs = [("ref1", theirs.game_dir()), ("ref2", theirs.game_dir()), ("this", mine.game_dir())];
    let results: Vec<Result<String, String>> = std::thread::scope(|s| {
        let hs: Vec<_> = runs
            .iter()
            .map(|(side, dir)| {
                let file = out.join(format!("{}-{side}.txt", o.label));
                let _ = std::fs::remove_file(&file);
                let mut a: Vec<String> = vec!["test".into(), game.name.clone(), "--name".into(), o.test.clone(), "--run".into(), format!("statecmp-{}-{side}", o.label)];
                a.extend(["--build".into(), dir.to_string_lossy().into_owned()]);
                for kv in &o.set {
                    a.extend(["--set".into(), kv.clone()]);
                }
                a.extend(ex.iter().cloned());
                // (the spec as settings, or for a reference's copy of the old wrapper that reads the environment, there)
                let by_env = *side != "this" && env_copy;
                let env = if by_env { vec![("HOS_STATECMP", spec.to_string()), ("HOS_STATECMP_OUT", file.to_string_lossy().into_owned())] } else { Vec::new() };
                if !by_env {
                    a.extend(["--set".into(), format!("debug.statecmp={spec}"), "--set".into(), format!("debug.statecmp_out={}", file.display())]);
                }
                let log = out.join(format!("{}-{side}.log", o.label));
                let root = layout.root.clone();
                s.spawn(move || {
                    // (the verdict does not matter: the reference's pictures may differ; the dump does)
                    let r = child(&root, &a, &env, &log);
                    let text = r.unwrap_or_else(|e| e);
                    if file.is_file() { Ok(text) } else { Err(format!("no dump ({}): {text}", file.display())) }
                })
            })
            .collect();
        hs.into_iter().map(|h| h.join().unwrap_or_else(|_| Err("panicked".into()))).collect()
    });
    drop(lock);
    for ((side, _), r) in runs.iter().zip(&results) {
        if let Err(e) = r {
            fail(format!("statecmp: the run {side}: {e}"));
        }
    }
}

/// The report: a line a call of the reference's (same, or the words that differ, the first 8), and the summary
fn compare(o: &Opts, r1: &BTreeMap<u64, Call>, r2: &BTreeMap<u64, Call>, this: &BTreeMap<u64, Call>) -> (String, bool) {
    let mut s = String::new();
    let (mut same, mut diff, mut missing, mut empty) = (0, 0, 0, 0);
    let _ = writeln!(s, "statecmp {} --ref {} --test {}: {} calls in the reference (and {} in its second run), {} in this build", o.label, o.reference, o.test, r1.len(), r2.len(), this.len());
    for (n, a) in r1 {
        let Some(b) = this.get(n) else {
            missing += 1;
            let _ = writeln!(s, "call {n}: none in this build");
            continue;
        };
        let (wa, wb) = (words(a, o.ret), words(b, o.ret));
        // (what the reference's second run leaves otherwise: words the game does not write the same each time)
        let noise: BTreeSet<(String, u64)> = r2.get(n).map(|c| differ(&wa, &words(c, o.ret)).into_iter().collect()).unwrap_or_default();
        let all = differ(&wa, &wb);
        let (quiet, loud): (Vec<_>, Vec<_>) = all.into_iter().partition(|k| noise.contains(k));
        // (GPU addresses that all lie the same distance from the reference's: an earlier GPU allocation's size
        // differs, not this call's; a GPU address is no CPU pointer, so word() leaves it as it is)
        let gpu = |w: &BTreeMap<(String, u64), String>, k: &(String, u64)| {
            w.get(k).and_then(|s| u64::from_str_radix(s.strip_prefix("0x")?, 16).ok()).filter(|v| (GPU_VA.0..GPU_VA.1).contains(v))
        };
        let shifts: BTreeSet<i64> = loud.iter().filter_map(|k| Some(gpu(&wb, k)? as i64 - gpu(&wa, k)? as i64)).collect();
        let (moved, loud): (Vec<_>, Vec<_>) = match shifts.iter().next() {
            Some(&d) if shifts.len() == 1 => loud.into_iter().partition(|k| gpu(&wa, k).zip(gpu(&wb, k)).is_some_and(|(x, y)| y as i64 - x as i64 == d)),
            _ => (Vec::new(), loud),
        };
        // (an object asked for whose address lies in no range the game's memory has is not dumped: nothing was compared)
        if wa.is_empty() && wb.is_empty() {
            empty += 1;
            let _ = writeln!(s, "call {n}: nothing compared (no object of --dump could be read)");
            continue;
        }
        let lr = if a.lr != b.lr { format!(", this build's {:#x}", b.lr) } else { String::new() };
        let arg = |c: &Call, k: usize| c.args.get(k).map(|v| word(c, *v)).unwrap_or_default();
        let odd: Vec<String> = o.args.iter().filter(|&&k| arg(a, k) != arg(b, k)).map(|&k| format!("x{k} {} / {}", arg(a, k), arg(b, k))).collect();
        let args = if odd.is_empty() { String::new() } else { format!(" (called otherwise: {})", odd.join(", ")) };
        if loud.is_empty() {
            same += 1;
            let _ = write!(s, "call {n} (lr {:#x}{lr}): same, {} words{args}", a.lr, wa.len());
        } else {
            diff += 1;
            let _ = write!(s, "call {n} (lr {:#x}{lr}): different, {} of {} words{args}", a.lr, loud.len(), wa.len().max(wb.len()));
            for k in loud.iter().take(8) {
                let g = |w: &BTreeMap<(String, u64), String>| w.get(k).cloned().unwrap_or_else(|| "none".into());
                let _ = write!(s, "\n    {}+{:#x}: reference {}, this build {}", k.0, k.1, g(&wa), g(&wb));
            }
            if loud.len() > 8 {
                let _ = write!(s, "\n    ... {} more", loud.len() - 8);
            }
        }
        if let (Some(k), Some(d)) = (moved.first(), shifts.iter().next()) {
            let _ = write!(s, "\n    {} words hold GPU addresses {}{:#x} from the reference's, all alike (an earlier GPU allocation differs; not counted): {}+{:#x}...", moved.len(), if *d < 0 { "-" } else { "+" }, d.unsigned_abs(), k.0, k.1);
        }
        if !quiet.is_empty() {
            let at: Vec<String> = quiet.iter().take(6).map(|k| format!("{}+{:#x}", k.0, k.1)).collect();
            let _ = write!(s, "\n    {} words differ in the reference itself too (not counted): {}{}", quiet.len(), at.join(", "), if quiet.len() > 6 { ", ..." } else { "" });
        }
        let _ = writeln!(s);
    }
    for n in this.keys().filter(|n| !r1.contains_key(n)) {
        missing += 1;
        let _ = writeln!(s, "call {n}: none in the reference");
    }
    if this.is_empty() {
        let _ = writeln!(s, "this build made no call of f_{}: libs may call its port by its C++ name (wrap a caller the game keeps)", o.label);
    }
    let _ = writeln!(s, "statecmp: {same} same, {diff} different, {missing} without a partner, {empty} with nothing compared");
    (s, diff > 0 || missing > 0 || empty > 0 || this.is_empty() || r1.is_empty())
}

#[cfg(test)]
mod tests {
    use super::*;

    fn call(objs: Vec<(&str, u64, Vec<u8>)>, ranges: Vec<(&str, u64, u64)>) -> Call {
        Call {
            n: 1,
            objs: objs.into_iter().map(|(p, a, b)| (p.to_string(), a, b)).collect(),
            ranges: ranges.into_iter().map(|(k, a, b)| (k.to_string(), a, b)).collect(),
            ..Default::default()
        }
    }

    #[test]
    fn pointers_compare_by_object_and_region() {
        // (two builds: the object at another address, a pointer to its +8 and one into the heap at the same offset)
        let mk = |base: u64, heap: u64| {
            let mut b = Vec::new();
            b.extend((base + 8).to_le_bytes());
            b.extend((heap + 0x40).to_le_bytes());
            b.extend(7u64.to_le_bytes());
            call(vec![("x0", base, b)], vec![("heap", heap, 0x1000)])
        };
        let (a, b) = (mk(0x7000_0000, 0x5000_0000), mk(0x7100_0000, 0x5200_0000));
        assert!(differ(&words(&a, true), &words(&b, true)).is_empty());
        assert_eq!(words(&a, true)[&("x0".to_string(), 0)], "@x0+0x8");
        assert_eq!(words(&a, true)[&("x0".to_string(), 8)], "heap+0x40");
        let mut c = mk(0x7000_0000, 0x5000_0000);
        c.objs[0].2[16] = 8;
        assert_eq!(differ(&words(&a, true), &words(&c, true)), vec![("x0".to_string(), 16)]);
    }

    #[test]
    fn nothing_compared_is_no_pass() {
        let o = Opts { no_run: true, ret: false, args: Vec::new(), label: "f".into(), reference: "HEAD".into(), test: "t".into(), only: 0, dumps: Vec::new(), follow: (1, 0x100), set: Vec::new(), exclusive: false };
        let run = |objs: &[(&str, u64, Vec<u8>)]| BTreeMap::from([(1, call(objs.to_vec(), Vec::new()))]);
        let (none, some) = (run(&[]), run(&[("x0", 0x7000_0000, vec![1; 8])]));
        let (report, failed) = compare(&o, &none, &none, &none);
        assert!(failed && report.contains("nothing compared"), "{report}");
        assert!(!compare(&o, &some, &some, &some).1);
    }

    #[test]
    fn dump_specs() {
        let root = Path::new("/nonexistent");
        assert_eq!(dump_line(root, "x0:0x50").unwrap(), "obj x0 0x50");
        assert_eq!(dump_line(root, "x1+0x10->+0x8->:64").unwrap(), "obj x1,0x10,0x8 0x40");
        assert_eq!(dump_line(root, "ret:0x20").unwrap(), "obj ret 0x20");
        assert!(dump_line(root, "x9:0x20").is_err());
        assert!(dump_line(root, "x0:agl::MemoryPool").unwrap_err().contains("agl::MemoryPool"));
        assert!(dump_line(root, "x0+0x10:0x20").is_err());
    }
}

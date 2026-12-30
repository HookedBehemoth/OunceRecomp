//! `--exclusive`: the machine's lock, one per user, in `$XDG_RUNTIME_DIR/ounce/` on Linux (`%LOCALAPPDATA%\ounce\` on
//! Windows). `main` takes it once, before the command runs, and holds it until ounce exits; nothing else takes it.
//!
//! It hands out the machine whole, or one of `limits.run_slots` (default 2) game-run slots:
//! - a build, a benchmark, a profile and a test that must run alone (tests.toml's `alone`) take the whole machine:
//!   `exclusive.lock` exclusively, with no run beside them;
//! - a game run (`run`, `test`, `twin`, `coverage`) takes `exclusive.lock` shared and one slot, `run-slot-<k>.lock`;
//! - one waiting for the whole machine holds `exclusive.turn` while it waits, and a run starts only while it can take
//!   that turn, so runs that follow each other do not keep a build out for ever.
//!
//! The ones waiting go first come, first served: each holds a numbered ticket in `queue/` while it waits, and only the
//! one with the lowest number tries for the locks above. A ticket is alive while its file is locked, so one whose ounce
//! was killed is passed over (and removed). An ounce of before the queue holds no ticket and may still overtake.
//!
//! An ounce of before the slots takes `exclusive.lock` exclusively, as the whole machine: the two still agree.
//!
//! A run's memory: before it starts, a run waits until the memory free, less what the runs beside it may still grow
//! to, holds its need (`wait_memory`; its test's golden peak RSS and a margin, commands.rs). Each slot's holder file
//! names its need, so the others count it; while it waits, also `waiting`: a run waiting in a lower slot holds its need
//! against one in a higher slot, not the other way round, so two runs that wait do not each keep the memory from the
//! other for ever.
//!
//! It cannot deadlock on itself:
//! - a child ounce inherits `OUNCE_EXCLUSIVE=<holder pid>` and goes on without waiting while that holder is its
//!   ancestor and holds the lock;
//! - a holder that is an ancestor but not ounce (an outer `flock` on the lock file, seen in /proc/locks) is an error;
//! - a waiter prints the holders (their pids and commands, written beside the lock) when it starts to wait, then every 5 minutes.
//!
//! `--mem <size>` runs ounce again, once, in a systemd user scope with that memory cap and no swap (Linux); where no
//! scope can be made it warns and goes on without a cap. On Windows ounce puts itself in a job object whose processes
//! together may commit at most that much.

use crate::fail;
use std::fs::File;
use std::io::Write;
use std::path::{Path, PathBuf};
use std::time::{Duration, Instant};

/// How often a waiter says that it still waits
const SAY_EVERY: Duration = Duration::from_secs(300);

/// the marker a child inherits: the pid of the ounce holding the lock
const HOLDER_ENV: &str = "OUNCE_EXCLUSIVE";
/// set in the process systemd-run starts, so that it does not make another scope
const SCOPE_ENV: &str = "OUNCE_MEM_SCOPE";

fn dir() -> PathBuf {
    #[cfg(windows)]
    let base = std::env::var_os("LOCALAPPDATA").map(PathBuf::from).unwrap_or_else(std::env::temp_dir);
    #[cfg(not(windows))]
    let base = std::env::var_os("XDG_RUNTIME_DIR")
        .filter(|v| !v.is_empty())
        .map(PathBuf::from)
        .unwrap_or_else(|| std::env::temp_dir().join(format!("ounce-{}", unsafe { libc::getuid() })));
    base.join("ounce")
}

pub fn lock_path() -> PathBuf {
    dir().join("exclusive.lock")
}

fn holder_path() -> PathBuf {
    dir().join("exclusive.holder")
}

fn turn_path() -> PathBuf {
    dir().join("exclusive.turn")
}

fn slot_path(k: u32) -> PathBuf {
    dir().join(format!("run-slot-{k}.lock"))
}

fn slot_holder_path(k: u32) -> PathBuf {
    dir().join(format!("run-slot-{k}.holder"))
}

/// A place in the queue of the ounces waiting: the file `<number>-<pid>` in the queue's folder, locked while its ounce
/// waits. Dropped, the place is given up.
struct Ticket {
    dir: PathBuf,
    number: u64,
    path: PathBuf,
    _file: File,
}

/// The queue's tickets, alive or not: number, pid and path, the lowest number first.
fn tickets(dir: &Path) -> Vec<(u64, u32, PathBuf)> {
    let mut v: Vec<(u64, u32, PathBuf)> = std::fs::read_dir(dir)
        .into_iter()
        .flatten()
        .flatten()
        .filter_map(|e| {
            let name = e.file_name();
            let (number, pid) = name.to_str()?.split_once('-')?;
            Some((number.parse().ok()?, pid.parse().ok()?, e.path()))
        })
        .collect();
    v.sort();
    v
}

impl Ticket {
    /// The place behind every ticket in the queue.
    fn take(dir: &Path) -> Ticket {
        std::fs::create_dir_all(dir).unwrap_or_else(|e| fail(format!("{}: {e}", dir.display())));
        // (one at a time, so that no two get one number: held for these few lines only)
        let numbers = dir.join("numbers.lock");
        let lock = open(&numbers);
        lock.lock().unwrap_or_else(|e| fail(format!("{}: {e}", numbers.display())));
        let number = tickets(dir).last().map_or(1, |t| t.0 + 1);
        let path = dir.join(format!("{number}-{}", std::process::id()));
        let file = open(&path);
        file.lock().unwrap_or_else(|e| fail(format!("{}: {e}", path.display())));
        Ticket { dir: dir.to_path_buf(), number, path, _file: file }
    }

    /// The pids of the ounces that wait before this one, the next first. (Only lower numbers are looked at: a ticket
    /// made but not locked yet has a higher one.)
    fn ahead(&self) -> Vec<u32> {
        tickets(&self.dir)
            .into_iter()
            .take_while(|t| t.0 < self.number)
            .filter_map(|(_, pid, path)| {
                let file = File::options().write(true).open(&path).ok()?;
                if matches!(file.try_lock(), Err(std::fs::TryLockError::WouldBlock)) {
                    return Some(pid);
                }
                // (its ounce ended without giving it up)
                let _ = std::fs::remove_file(&path);
                None
            })
            .collect()
    }
}

impl Drop for Ticket {
    fn drop(&mut self) {
        let _ = std::fs::remove_file(&self.path);
    }
}

/// What a command takes of the machine.
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Need {
    /// all of it: a build, a benchmark, a test that must run alone
    Machine,
    /// one game-run slot
    Run,
}

/// the slot this ounce holds (its holder file gets the run's memory need)
static SLOT: std::sync::OnceLock<u32> = std::sync::OnceLock::new();

/// `pid`'s parent (Linux); None elsewhere or when it is gone
fn parent(pid: u32) -> Option<u32> {
    let stat = std::fs::read_to_string(format!("/proc/{pid}/stat")).ok()?;
    // (the command in the second field may hold spaces and parentheses: the fields after the last ')')
    stat.rsplit_once(')')?.1.split_whitespace().nth(1)?.parse().ok()
}

/// whether `pid` is this process or one of its ancestors
fn is_ancestor(pid: u32) -> bool {
    let mut p = std::process::id();
    for _ in 0..256 {
        if p == pid {
            return true;
        }
        match parent(p) {
            Some(q) if q > 0 && q != p => p = q,
            _ => return false,
        }
    }
    false
}

fn command_of(pid: u32) -> String {
    let raw = std::fs::read(format!("/proc/{pid}/cmdline")).unwrap_or_default();
    let s: Vec<String> = raw.split(|&b| b == 0).filter(|a| !a.is_empty()).map(|a| String::from_utf8_lossy(a).into_owned()).collect();
    if s.is_empty() { "?".into() } else { s.join(" ") }
}

/// The pids holding a lock on `file` (not the ones waiting), from /proc/locks; empty where there is none.
#[cfg(target_os = "linux")]
fn lock_holders(file: &File) -> Vec<u32> {
    use std::os::unix::fs::MetadataExt;
    let Ok(m) = file.metadata() else { return Vec::new() };
    // (by inode alone: on btrfs stat's device is the subvolume's, not the one /proc/locks shows)
    let ino = m.ino().to_string();
    let text = std::fs::read_to_string("/proc/locks").unwrap_or_default();
    // ("1: FLOCK  ADVISORY  WRITE 1234 00:1a:5678 0 EOF"; a waiter's line has "->" after the number)
    text.lines()
        .filter(|l| !l.contains("->"))
        .filter_map(|l| {
            let f: Vec<&str> = l.split_whitespace().collect();
            (f.len() >= 6 && f[5].rsplit(':').next() == Some(ino.as_str())).then(|| f[4].parse().ok()).flatten()
        })
        .collect()
}

#[cfg(not(target_os = "linux"))]
fn lock_holders(_: &File) -> Vec<u32> {
    Vec::new()
}

fn open(path: &Path) -> File {
    File::options().create(true).truncate(false).write(true).open(path).unwrap_or_else(|e| fail(format!("{}: {e}", path.display())))
}

/// A holder file's pid and the rest of its lines (the command, then `need <MB>` once its run knows it).
fn read_holder(path: &Path) -> Option<(u32, Vec<String>)> {
    let text = std::fs::read_to_string(path).ok()?;
    let mut lines = text.lines();
    let pid = lines.next()?.trim().parse().ok()?;
    Some((pid, lines.map(String::from).collect()))
}

/// Who holds the machine's lock, as one line: each pid holding it (from /proc/locks), named by its holder file (the
/// whole machine's or a slot's), else by its command line; where /proc/locks cannot be read, the holder files.
fn describe_holders(main: &File) -> String {
    let mut named: Vec<(u32, String)> = Vec::new();
    if let Some((p, l)) = read_holder(&holder_path()) {
        named.push((p, format!("pid {p} (the whole machine): {}", l.first().map_or("?", |s| s.as_str()))));
    }
    for k in 0..slots() {
        if let Some((p, l)) = read_holder(&slot_holder_path(k)) {
            named.push((p, format!("pid {p} (run slot {k}): {}", l.first().map_or("?", |s| s.as_str()))));
        }
    }
    let pids = lock_holders(main);
    let mut out: Vec<String> = pids
        .iter()
        .map(|&p| named.iter().rev().find(|(q, _)| *q == p).map_or_else(|| format!("pid {p}: {}", command_of(p)), |(_, s)| s.clone()))
        .collect();
    if pids.is_empty() && cfg!(not(target_os = "linux")) {
        out = named.into_iter().map(|(_, s)| s).collect();
    }
    if out.is_empty() { "unknown".into() } else { out.join("; ") }
}

/// how many game runs may go at once (`limits.run_slots`, default 2)
pub fn slots() -> u32 {
    crate::config().run_slots()
}

/// Takes the lock, waiting for it, unless an ancestor ounce holds it already: the whole machine, or a game-run slot.
/// Held until the process exits.
pub fn acquire(need: Need) {
    let path = lock_path();
    std::fs::create_dir_all(dir()).unwrap_or_else(|e| fail(format!("{}: {e}", dir().display())));
    let file = open(&path);
    // (the marker counts while the ounce it names is an ancestor and still holds the lock)
    if let Some(pid) = std::env::var(HOLDER_ENV).ok().and_then(|v| v.parse::<u32>().ok()) {
        if cfg!(not(target_os = "linux")) || (is_ancestor(pid) && lock_holders(&file).contains(&pid)) {
            return;
        }
    }
    let turn = open(&turn_path());
    let n = slots().max(1);
    let slot_files: Vec<File> = (0..n).map(|k| open(&slot_path(k))).collect();
    let (t0, mut said) = (Instant::now(), None::<Instant>);
    let mut have_turn = false;
    let ticket = Ticket::take(&dir().join("queue"));
    let try_err = |e: std::fs::TryLockError, p: &Path| match e {
        std::fs::TryLockError::WouldBlock => false,
        std::fs::TryLockError::Error(e) => fail(format!("{}: {e}", p.display())),
    };
    let got: Option<u32> = loop {
        let ahead = ticket.ahead();
        match need {
            _ if !ahead.is_empty() => {}
            Need::Machine => {
                // (the turn held while waiting: no new run starts meanwhile)
                if !have_turn {
                    have_turn = turn.try_lock().map_or_else(|e| try_err(e, &turn_path()), |()| true);
                }
                if have_turn && file.try_lock().map_or_else(|e| try_err(e, &path), |()| true) {
                    let _ = turn.unlock();
                    break None;
                }
            }
            Need::Run => {
                // (only while no one waits for the whole machine: the turn is free)
                if turn.try_lock().map_or_else(|e| try_err(e, &turn_path()), |()| true) {
                    let mut got = None;
                    if file.try_lock_shared().map_or_else(|e| try_err(e, &path), |()| true) {
                        got = (0..n).find(|&k| slot_files[k as usize].try_lock().map_or_else(|e| try_err(e, &slot_path(k)), |()| true));
                        if got.is_none() {
                            let _ = file.unlock();
                        }
                    }
                    let _ = turn.unlock();
                    if got.is_some() {
                        break got;
                    }
                }
            }
        }
        if let Some(&p) = lock_holders(&file).iter().find(|&&p| is_ancestor(p)) {
            fail(format!(
                "a caller of this ounce (pid {p}: {}) holds {}: run ounce without flock; --exclusive takes the lock itself",
                command_of(p),
                path.display()
            ));
        }
        if said.is_none_or(|t| t.elapsed() >= SAY_EVERY) {
            let what = match need {
                Need::Machine => "the whole machine".to_string(),
                Need::Run => format!("a game-run slot (of {n})"),
            };
            let mut line = format!("ounce: waiting for {what} ({} at {:.0} s): held by {}", path.display(), t0.elapsed().as_secs_f64(), describe_holders(&file));
            if need == Need::Run {
                if let Some(&p) = lock_holders(&turn).first() {
                    line.push_str(&format!("; next, waiting for the whole machine: pid {p}: {}", command_of(p)));
                }
            }
            if let Some(&p) = ahead.first() {
                line.push_str(&format!("; {} ahead in the queue, first pid {p}: {}", ahead.len(), command_of(p)));
            }
            eprintln!("{line}");
            said = Some(Instant::now());
        }
        std::thread::sleep(Duration::from_millis(250));
    };
    drop(ticket);
    if said.is_some() {
        eprintln!("ounce: got {} after {:.0} s", match got {
            Some(k) => format!("run slot {k}"),
            None => "the whole machine".into(),
        }, t0.elapsed().as_secs_f64());
    }
    let args: Vec<String> = std::env::args().collect();
    let holder = got.map_or_else(holder_path, slot_holder_path);
    let _ = std::fs::File::create(&holder).and_then(|mut f| writeln!(f, "{}\n{}", std::process::id(), args.join(" ")));
    if let Some(k) = got {
        let _ = SLOT.set(k);
        // (the slot's lock kept with the machine's)
        std::mem::forget(slot_files.into_iter().nth(k as usize));
    }
    // (set before any thread is started)
    std::env::set_var(HOLDER_ENV, std::process::id().to_string());
    std::mem::forget(file);
}

/// The RSS (MB) of `pid` and every process below it (an ounce and its game).
fn tree_rss_mb(pid: u32) -> u64 {
    let mut kids: std::collections::HashMap<u32, Vec<u32>> = std::collections::HashMap::new();
    for e in std::fs::read_dir("/proc").into_iter().flatten().flatten() {
        let Some(p) = e.file_name().to_str().and_then(|s| s.parse::<u32>().ok()) else { continue };
        if let Some(q) = parent(p) {
            kids.entry(q).or_default().push(p);
        }
    }
    let (mut todo, mut sum) = (vec![pid], 0);
    while let Some(p) = todo.pop() {
        sum += ounce_core::sys::rss_mb(p);
        todo.extend(kids.get(&p).into_iter().flatten());
    }
    sum
}

/// What the runs in the other slots may still grow by (MB): each holder's need less what it holds now; a run that still
/// waits in a higher slot than this one's holds none (wait_memory)
fn others_pending_mb() -> u64 {
    let mine = std::process::id();
    let my_slot = SLOT.get().copied();
    (0..slots())
        .filter_map(|k| {
            let f = File::open(slot_path(k)).ok()?;
            let (pid, lines) = read_holder(&slot_holder_path(k))?;
            // (a holder file left by a run that ended, or this one's, does not count; where the locks' holders cannot be
            // read, Windows, a holder whose process is gone)
            if pid == mine || (cfg!(target_os = "linux") && !lock_holders(&f).contains(&pid)) || (cfg!(not(target_os = "linux")) && !ounce_core::sys::alive(pid)) {
                return None;
            }
            if lines.iter().any(|l| l == "waiting") && my_slot.is_some_and(|m| k > m) {
                return None;
            }
            let need: u64 = lines.iter().find_map(|l| l.strip_prefix("need ")?.trim().parse().ok())?;
            Some(need.saturating_sub(tree_rss_mb(pid)))
        })
        .sum()
}

/// Waits until `need_mb` of memory is free beside what the runs in the other slots may still grow by, and names the
/// need in this run's slot holder file for them. 0: no wait.
pub fn wait_memory(need_mb: u64) {
    if let Some(&k) = SLOT.get() {
        let p = slot_holder_path(k);
        if let Some((pid, lines)) = read_holder(&p) {
            let cmd = lines.first().cloned().unwrap_or_default();
            let _ = std::fs::write(&p, format!("{pid}\n{cmd}\nneed {need_mb}\n{}", if need_mb > 0 { "waiting\n" } else { "" }));
        }
    }
    if need_mb == 0 {
        return;
    }
    // (the need held, no longer waiting)
    let started = || {
        if let Some(&k) = SLOT.get() {
            let p = slot_holder_path(k);
            if let Some((pid, lines)) = read_holder(&p) {
                let cmd = lines.first().cloned().unwrap_or_default();
                let _ = std::fs::write(&p, format!("{pid}\n{cmd}\nneed {need_mb}\n"));
            }
        }
    };
    let (t0, mut said) = (Instant::now(), None::<Instant>);
    loop {
        let (avail, _) = ounce_core::sys::meminfo();
        let pending = others_pending_mb();
        if avail.saturating_sub(pending) >= need_mb {
            started();
            break;
        }
        if said.is_none_or(|t| t.elapsed() >= SAY_EVERY) {
            eprintln!(
                "ounce: waiting for {:.1} GB of memory ({:.0} s): {:.1} GB free, {:.1} GB of it kept for the runs beside this one",
                need_mb as f64 / 1024.0,
                t0.elapsed().as_secs_f64(),
                avail as f64 / 1024.0,
                pending as f64 / 1024.0
            );
            said = Some(Instant::now());
        }
        std::thread::sleep(Duration::from_secs(1));
    }
}

/// Runs this ounce again in a systemd user scope capped at `size` (MemoryMax, no swap). Returns when it is already in
/// one, or when no scope can be made (with a warning).
pub fn in_scope(size: &str) {
    if std::env::var_os(SCOPE_ENV).is_some() {
        return;
    }
    if !size.trim_end_matches(['K', 'M', 'G', 'T']).parse::<u64>().is_ok_and(|n| n > 0) {
        fail(format!("--mem {size}: a size such as 8G"));
    }
    #[cfg(target_os = "linux")]
    {
        use std::os::unix::process::CommandExt;
        let probe = std::process::Command::new("systemd-run")
            .args(["--user", "--scope", "-q", "true"])
            .stdout(std::process::Stdio::null())
            .stderr(std::process::Stdio::null())
            .status();
        if probe.is_ok_and(|s| s.success()) {
            let exe = std::env::current_exe().unwrap_or_else(|e| fail(e));
            let err = std::process::Command::new("systemd-run")
                .args(["--user", "--scope", "-q", "-p"])
                .arg(format!("MemoryMax={size}"))
                .args(["-p", "MemorySwapMax=0", "--"])
                .arg(exe)
                .args(std::env::args_os().skip(1))
                .env(SCOPE_ENV, size)
                .exec();
            fail(format!("systemd-run: {err}"));
        }
    }
    #[cfg(windows)]
    {
        // (a job object whose processes together may commit at most `size`: this ounce and every process it starts,
        // which a job's children join by themselves)
        use windows_sys::Win32::System::JobObjects::*;
        use windows_sys::Win32::System::Threading::GetCurrentProcess;
        let (n, unit) = size.split_at(size.trim_end_matches(['K', 'M', 'G', 'T']).len());
        let shift = match unit {
            "K" => 10,
            "M" => 20,
            "G" => 30,
            "T" => 40,
            _ => 0,
        };
        let bytes = n.parse::<u64>().unwrap_or(0) << shift;
        // SAFETY: a job made here and kept for the process's life, its limits struct, this process's pseudo-handle
        let ok = unsafe {
            let job = CreateJobObjectW(std::ptr::null(), std::ptr::null());
            let mut l: JOBOBJECT_EXTENDED_LIMIT_INFORMATION = std::mem::zeroed();
            l.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_JOB_MEMORY;
            l.JobMemoryLimit = bytes as usize;
            !job.is_null()
                && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &l as *const _ as *const _, std::mem::size_of_val(&l) as u32) != 0
                && AssignProcessToJobObject(job, GetCurrentProcess()) != 0
        };
        if ok {
            std::env::set_var(SCOPE_ENV, size);
            return;
        }
        eprintln!("ounce: warning: no job object could be made: running without the {size} memory cap");
    }
    #[cfg(not(windows))]
    eprintln!("ounce: warning: no systemd user scope here: running without the {size} memory cap");
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_queue_is_first_come_first_served() {
        let dir = std::env::temp_dir().join(format!("ounce-queue-test-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        let me = std::process::id();
        let (a, b, c) = (Ticket::take(&dir), Ticket::take(&dir), Ticket::take(&dir));
        assert_eq!((a.ahead().len(), b.ahead().len(), c.ahead().len()), (0, 1, 2));
        // (one that gives up in the middle, then the first gone: the next is at the front)
        drop(b);
        assert_eq!(c.ahead(), [me]);
        drop(a);
        assert!(c.ahead().is_empty());
        // (a newcomer goes behind)
        let d = Ticket::take(&dir);
        assert_eq!((c.ahead().len(), d.ahead().len()), (0, 1));
        drop((c, d));
        std::fs::remove_dir_all(&dir).unwrap();
    }

    #[test]
    fn a_killed_waiters_ticket_is_passed_over() {
        let dir = std::env::temp_dir().join(format!("ounce-queue-dead-test-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("7-1"), "").unwrap();
        let t = Ticket::take(&dir);
        assert_eq!(t.number, 8);
        assert!(t.ahead().is_empty());
        assert!(!dir.join("7-1").exists());
        drop(t);
        std::fs::remove_dir_all(&dir).unwrap();
    }
}

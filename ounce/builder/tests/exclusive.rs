//! `--exclusive` against a lock of the test's own (XDG_RUNTIME_DIR in a temporary folder): a second ounce waits for
//! the holder, a child ounce of the holder goes on, and an ounce under an outer flock of the lock stops at once; a game
//! run goes beside another in the second slot, and waits while both are taken or while one waits for the whole machine.
//! Each ounce runs `run <no such game> --exclusive` (a game run) or `profile <no such game> --exclusive` (the whole
//! machine), which fails naming the game right after it has the lock. The config is an empty one of the test's own.
#![cfg(target_os = "linux")]

use std::fs::File;
use std::path::{Path, PathBuf};
use std::process::{Command, Output, Stdio};
use std::time::{Duration, Instant};

fn runtime_dir(name: &str) -> PathBuf {
    let d = std::env::temp_dir().join(format!("ounce-excl-{name}-{}", std::process::id()));
    std::fs::create_dir_all(d.join("ounce")).unwrap();
    d
}

fn ounce(rt: &Path) -> Command {
    let mut c = Command::new(env!("CARGO_BIN_EXE_ounce"));
    c.args(["run", "no-such-game", "--exclusive"]).env("XDG_RUNTIME_DIR", rt).env("XDG_CONFIG_HOME", rt).env_remove("OUNCE_EXCLUSIVE");
    c.stdout(Stdio::piped()).stderr(Stdio::piped());
    c
}

/// an ounce that takes the whole machine
fn ounce_whole(rt: &Path) -> Command {
    let mut c = Command::new(env!("CARGO_BIN_EXE_ounce"));
    c.args(["profile", "no-such-game", "--exclusive"]).env("XDG_RUNTIME_DIR", rt).env("XDG_CONFIG_HOME", rt).env_remove("OUNCE_EXCLUSIVE");
    c.stdout(Stdio::piped()).stderr(Stdio::piped());
    c
}

/// locks held by another process (a shell, then the sleep it becomes): each file of the lock folder, shared or not
fn hold_these(rt: &Path, files: &[(&str, bool)]) -> std::process::Child {
    let mut script = String::new();
    for (k, (f, shared)) in files.iter().enumerate() {
        script.push_str(&format!("exec {}>'{}'; flock {}{}; ", k + 3, rt.join("ounce").join(f).display(), if *shared { "-s " } else { "" }, k + 3));
    }
    script.push_str("exec sleep 30");
    let c = Command::new("bash").args(["-c", &script]).spawn().expect("bash");
    // (until it holds the last one)
    let (last, shared) = files[files.len() - 1];
    let f = File::create(rt.join("ounce").join(last)).unwrap();
    loop {
        let free = if shared { f.try_lock().is_ok() } else { f.try_lock_shared().is_ok() };
        if !free {
            break;
        }
        f.unlock().unwrap();
        std::thread::sleep(Duration::from_millis(20));
    }
    c
}

fn stderr(o: &Output) -> String {
    String::from_utf8_lossy(&o.stderr).into_owned()
}

/// the lock held by this test process (an ancestor of the ounce it starts)
fn hold(rt: &Path) -> File {
    let f = File::create(rt.join("ounce/exclusive.lock")).unwrap();
    f.lock().unwrap();
    f
}

/// the lock held by another process (not an ancestor): `flock <lock> sleep 30`, killed to let it go
fn hold_elsewhere(rt: &Path) -> std::process::Child {
    let lock = rt.join("ounce/exclusive.lock");
    let c = Command::new("flock").arg(&lock).args(["sleep", "30"]).spawn().expect("flock(1)");
    // (until it has the lock)
    let f = File::create(&lock).unwrap();
    while f.try_lock().is_ok() {
        f.unlock().unwrap();
        std::thread::sleep(Duration::from_millis(20));
    }
    c
}

fn release(mut c: std::process::Child) {
    // (flock's child, sleep, would keep the lock: the whole group goes)
    let _ = Command::new("pkill").arg("-P").arg(c.id().to_string()).status();
    let _ = c.kill();
    let _ = c.wait();
}

#[test]
fn a_second_ounce_waits_for_the_holder() {
    let rt = runtime_dir("wait");
    let held = hold_elsewhere(&rt);
    let child = ounce(&rt).spawn().unwrap();
    std::thread::sleep(Duration::from_millis(1500));
    let t = Instant::now();
    release(held);
    let o = child.wait_with_output().unwrap();
    let e = stderr(&o);
    assert!(e.contains("waiting for"), "{e}");
    assert!(e.contains("no game"), "it went on once the lock was free: {e}");
    assert!(t.elapsed() < Duration::from_secs(5));
    std::fs::remove_dir_all(&rt).unwrap();
}

#[test]
fn a_child_of_the_holder_goes_on() {
    let rt = runtime_dir("child");
    let held = hold(&rt);
    let o = ounce(&rt).env("OUNCE_EXCLUSIVE", std::process::id().to_string()).output().unwrap();
    let e = stderr(&o);
    assert!(!e.contains("waiting") && e.contains("no game"), "{e}");
    drop(held);
    // (a marker naming a process that does not hold the lock is not trusted: pid 1 is everyone's ancestor)
    let held = hold_elsewhere(&rt);
    let child = ounce(&rt).env("OUNCE_EXCLUSIVE", "1").spawn().unwrap();
    std::thread::sleep(Duration::from_millis(800));
    release(held);
    let e = stderr(&child.wait_with_output().unwrap());
    assert!(e.contains("waiting for") && e.contains("no game"), "{e}");
    std::fs::remove_dir_all(&rt).unwrap();
}

#[test]
fn an_outer_flock_is_an_error_at_once() {
    let rt = runtime_dir("flock");
    let lock = rt.join("ounce/exclusive.lock");
    File::create(&lock).unwrap();
    let t = Instant::now();
    let mut c = Command::new("flock");
    c.arg(&lock).arg(env!("CARGO_BIN_EXE_ounce")).args(["run", "no-such-game", "--exclusive"]).env("XDG_RUNTIME_DIR", &rt);
    let o = c.output().expect("flock(1)");
    let e = stderr(&o);
    assert!(!o.status.success() && e.contains("run ounce without flock"), "{e}");
    assert!(t.elapsed() < Duration::from_secs(3));
    std::fs::remove_dir_all(&rt).unwrap();
}

#[test]
fn a_run_goes_beside_another_and_waits_for_two() {
    let rt = runtime_dir("slots");
    // (one run in slot 0: a second goes on at once, in slot 1)
    let one = hold_these(&rt, &[("exclusive.lock", true), ("run-slot-0.lock", false)]);
    let o = ounce(&rt).output().unwrap();
    let e = stderr(&o);
    assert!(!e.contains("waiting") && e.contains("no game"), "{e}");
    // (two runs: a third waits, and so does the whole machine's)
    let two = hold_these(&rt, &[("exclusive.lock", true), ("run-slot-1.lock", false)]);
    let (run, whole) = (ounce(&rt).spawn().unwrap(), ounce_whole(&rt).spawn().unwrap());
    std::thread::sleep(Duration::from_millis(1500));
    release(one);
    release(two);
    let (r, w) = (stderr(&run.wait_with_output().unwrap()), stderr(&whole.wait_with_output().unwrap()));
    assert!(r.contains("waiting for a game-run slot (of 2)") && r.contains("no game"), "{r}");
    assert!(w.contains("waiting for the whole machine") && w.contains("no game"), "{w}");
    std::fs::remove_dir_all(&rt).unwrap();
}

#[test]
fn a_run_waits_while_the_whole_machine_is_wanted() {
    let rt = runtime_dir("turn");
    // (a run in slot 0, an ounce waiting for the whole machine: a run does not start in slot 1 meanwhile)
    let one = hold_these(&rt, &[("exclusive.lock", true), ("run-slot-0.lock", false)]);
    let whole = ounce_whole(&rt).spawn().unwrap();
    std::thread::sleep(Duration::from_millis(600));
    let run = ounce(&rt).spawn().unwrap();
    std::thread::sleep(Duration::from_millis(1500));
    release(one);
    let (w, r) = (stderr(&whole.wait_with_output().unwrap()), stderr(&run.wait_with_output().unwrap()));
    assert!(w.contains("waiting for the whole machine") && w.contains("no game"), "{w}");
    assert!(r.contains("waiting for a game-run slot") && r.contains("next, waiting for the whole machine") && r.contains("no game"), "{r}");
    std::fs::remove_dir_all(&rt).unwrap();
}

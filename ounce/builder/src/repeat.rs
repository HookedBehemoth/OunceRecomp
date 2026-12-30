//! `ounce test <game> --repeat <n> [--against <build>]`: each test run n times, on this checkout's build and on another
//! one beside it, a line a run and a summary a side. A run is `ounce test` again, so each takes its own run slot; the two
//! sides' n-th runs start together, so that a load on the PC meets both. Their times are for comparing the sides, not a
//! benchmark (`ounce run --bench`).
//!
//! `--against` takes a game folder, a checkout (its work/<game>/game) or a commit, built once in the main checkout's
//! work/statecmp/<commit>/ as `ounce check`'s reference is.

use crate::fail;
use crate::statecmp::{child, git, main_checkout, reference_checkout};
use ounce_core::games::Game;
use ounce_core::layout::{Kind, Layout};
use std::path::{Path, PathBuf};

/// What `ounce test` was given for its runs
pub struct Opts {
    pub names: Vec<String>,
    pub times: u32,
    pub against: Option<String>,
    pub build: Option<PathBuf>,
    pub set: Vec<(String, String)>,
    pub exclusive: bool,
}

struct Side {
    name: String,
    build: Option<PathBuf>,
}

/// A side's run: its verdict's lines
struct Run {
    test: String,
    side: usize,
    lines: Vec<String>,
}

pub fn command(layout: &Layout, game: &Game, o: &Opts) -> ! {
    // (two at once would write the same run folders)
    std::fs::create_dir_all(layout.work()).unwrap_or_else(|e| fail(e));
    let lock_path = layout.work().join("repeat.lock");
    let lock = std::fs::File::create(&lock_path).unwrap_or_else(|e| fail(format!("{}: {e}", lock_path.display())));
    if lock.try_lock().is_err() {
        fail("test: another --repeat runs in this checkout: wait for it, or run this one from another worktree");
    }
    let mut sides = vec![Side { name: "this".into(), build: o.build.clone() }];
    if let Some(a) = &o.against {
        sides.push(Side { name: "against".into(), build: Some(against(layout, game, a, o.exclusive)) });
    }
    let mut runs: Vec<Run> = Vec::new();
    for test in &o.names {
        for i in 1..=o.times {
            let pair: Vec<Run> = std::thread::scope(|s| {
                let hs: Vec<_> = sides.iter().enumerate().map(|(k, side)| s.spawn(move || one(layout, game, o, test, k, side, i))).collect();
                hs.into_iter().map(|h| h.join().unwrap_or_else(|_| fail("test: a run's thread panicked"))).collect()
            });
            for r in &pair {
                println!("{test} {:<7} {i}: {}  {}", sides[r.side].name, crate::smoke::last_line(&r.lines), crate::smoke::brief(&r.lines));
            }
            runs.extend(pair);
        }
    }
    println!();
    let mut ok = true;
    for test in &o.names {
        for (k, side) in sides.iter().enumerate() {
            let of: Vec<&Run> = runs.iter().filter(|r| r.side == k && &r.test == test).collect();
            let passed = of.iter().filter(|r| crate::smoke::last_line(&r.lines) == "VERDICT: PASS").count();
            ok &= k != 0 || passed == of.len();
            println!("{test} {:<7} {passed} of {} passed; median {}", side.name, of.len(), medians(&of.iter().map(|r| &r.lines[..]).collect::<Vec<_>>()));
        }
    }
    println!("each run's verdict: {}/repeat-<test>-<side>-<n>/verdict.txt", layout.work().join("runs").display());
    println!("REPEAT: {}", if ok { "PASS" } else { "FAIL" });
    std::process::exit(i32::from(!ok));
}

fn one(layout: &Layout, game: &Game, o: &Opts, test: &str, k: usize, side: &Side, i: u32) -> Run {
    let name = format!("repeat-{test}-{}-{i}", side.name);
    let dir = layout.run_dir(&name);
    let _ = std::fs::remove_dir_all(&dir);
    let mut a: Vec<String> = ["test", &game.name, "--name", test, "--run", &name].iter().map(|s| s.to_string()).collect();
    if let Some(b) = &side.build {
        a.extend(["--build".into(), b.to_string_lossy().into_owned()]);
    }
    for (key, v) in &o.set {
        a.extend(["--set".into(), format!("{key}={v}")]);
    }
    if o.exclusive {
        a.push("--exclusive".into());
    }
    let log = layout.work().join(format!("{name}.log"));
    let r = child(&layout.root, &a, &log);
    let mut lines: Vec<String> = std::fs::read_to_string(dir.join("verdict.txt")).unwrap_or_default().lines().map(str::to_string).collect();
    if lines.is_empty() {
        // (no verdict: the run did not start)
        lines.push(format!("VERDICT: FAIL (no verdict: {})", r.err().unwrap_or_default().lines().last().unwrap_or("").trim()));
    }
    let _ = std::fs::remove_file(&log);
    Run { test: test.into(), side: k, lines }
}

/// The game folder `--against` names
fn against(layout: &Layout, game: &Game, what: &str, exclusive: bool) -> PathBuf {
    let has_game = |d: &Path| d.join(&game.exe).is_file();
    let p = Path::new(what);
    for d in [p.to_path_buf(), p.join("work").join(&game.name).join("game")] {
        if has_game(&d) {
            return ounce_core::sys::canonical(&d).unwrap_or(d);
        }
    }
    if p.is_dir() {
        fail(format!("test: --against {what}: no {} in it (build it first)", game.exe));
    }
    let commit = git(&layout.root, &["rev-parse", "--verify", &format!("{what}^{{commit}}")])
        .unwrap_or_else(|_| fail(format!("test: --against {what}: neither a game folder, a checkout nor a commit")));
    let cache = main_checkout(&layout.root).join("work/statecmp");
    std::fs::create_dir_all(&cache).unwrap_or_else(|e| fail(format!("{}: {e}", cache.display())));
    let dir = cache.join(&commit);
    let theirs = Layout { root: dir.clone(), game: game.name.clone(), kind: Kind::Normal };
    let lock_path = cache.join(format!("{commit}.lock"));
    let lock = std::fs::OpenOptions::new().create(true).truncate(false).write(true).open(&lock_path).unwrap_or_else(|e| fail(format!("{}: {e}", lock_path.display())));
    lock.lock().unwrap_or_else(|e| fail(format!("{}: {e}", lock_path.display())));
    if !has_game(&theirs.game_dir()) {
        println!("test: the build of {} ({})", &commit[..12], dir.display());
        reference_checkout(&layout.root, &dir, &commit).unwrap_or_else(|e| fail(format!("test: --against's checkout: {e}")));
        std::fs::create_dir_all(dir.join("work").join(&game.name)).unwrap_or_else(|e| fail(e));
        let mut a = vec!["build".to_string(), game.name.clone()];
        if exclusive {
            a.push("--exclusive".into());
        }
        child(&dir, &a, &theirs.work().join("against-build.log")).unwrap_or_else(|e| fail(format!("test: --against's build failed: {e}")));
    }
    theirs.game_dir()
}

/// The runs' median frame rate, times and memory
fn medians(runs: &[&[String]]) -> String {
    let mut out = Vec::new();
    for (key, unit) in crate::smoke::BRIEF {
        let mut v: Vec<f64> = runs.iter().filter_map(|r| crate::smoke::number(r, key)).collect();
        v.sort_by(f64::total_cmp);
        if !v.is_empty() {
            let m = if v.len() % 2 == 1 { v[v.len() / 2] } else { (v[v.len() / 2 - 1] + v[v.len() / 2]) / 2.0 };
            out.push(format!("{key} {}{unit}", (m * 100.0).round() / 100.0));
        }
    }
    if out.is_empty() { "none (no run gave numbers)".into() } else { out.join(", ") }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn medians_leave_out_runs_without_numbers() {
        let run = |fps: &str| vec![format!("numbers:  presents 10 (golden 10)  fps {fps} (golden 60.0)  cpu_ms 9.5 (golden -)")];
        let (a, b, none) = (run("100.0"), run("50.0"), run("-"));
        assert_eq!(medians(&[&a, &b, &none]), "fps 75, cpu_ms 9.5 ms");
        assert!(medians(&[&none[..0]]).starts_with("none"));
    }
}

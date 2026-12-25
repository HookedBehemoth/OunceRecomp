//! `ounce verify <game> [--level quick|standard|full] [--exclusive]`: the checks a change passes before it lands, one
//! command, one summary. The levels add up (docs/agents.md says which a change needs):
//! - quick: the game's build (`ounce build`), libs' unit tests (`meson test -C build/zoo --suite libs`), the lint of
//!   libs' and hrhost's sources and the boundary's lists (`ounce lint`), and ounce's own tests (`cargo test`, held to
//!   ounce/tests/known_failures.txt: the checks that fail on the branch today, each with why; a failure not in it
//!   fails, one in it that passes is named so it comes off the list);
//! - standard: then the game's default smoke tests (`ounce test <game>`: crashes, exit, pictures, counts);
//! - full: then its other smoke tests, and a crash on purpose (debug.crash) that the verdict must fail and crash.txt
//!   must name: the safety net itself checked.
//!
//! `--affected [<base>]` (standard): the other smoke tests that run what changed since <base> as well (affected.rs: the
//! diff's functions and labels in the coverage report), or all of them when it cannot tell; the output says which and
//! why.
//!
//! Every step is its own process; build and test are this ounce again, given --exclusive when verify has it, so the
//! machine's lock is taken by each step and never held between them. A failed build ends it; other failures are
//! counted and the rest still run. The summary goes to work/<game>/verify.txt, and the exit code is 0 only when every
//! step passed.

use crate::fail;
use ounce_core::games::{self, Game};
use std::io::Write;
use std::path::Path;
use std::process::Command;
use std::time::Instant;

#[derive(Clone, Copy, PartialEq, PartialOrd)]
enum Level {
    Quick,
    Standard,
    Full,
}

/// the present at which the full level's crash check crashes (the title screen is up well before it)
const CRASH_AT: u32 = 300;
/// how much of a failed step's output is shown
const FAILED_LINES: usize = 40;
/// the crash check's run folder (its own: the test's run folder keeps the test's own run)
const CRASH_RUN: &str = "verify-crash-check";

#[derive(Clone, Copy, PartialEq)]
enum Kind {
    /// passes when the command does
    Plain,
    /// the crash check: the verdict must fail the run, and crash.txt name the crashing function
    Crash,
    /// cargo test, its failures held to the known ones
    Cargo,
}

struct Step {
    name: String,
    cmd: Command,
    kind: Kind,
    /// a failed step ends the verify (the build)
    stop: bool,
    /// a smoke test's step: run beside another one
    smoke: Option<Smoke>,
}

/// A smoke test's step, which runs beside another (the machine's run slots), or by itself when the test must run alone
struct Smoke {
    /// its run folder's name
    run: String,
    alone: bool,
    /// how long its run may be (the longest start first)
    presents: u64,
}

fn step(name: impl Into<String>, cmd: Command) -> Step {
    Step { name: name.into(), cmd, kind: Kind::Plain, stop: false, smoke: None }
}

/// A run that ended in VK_ERROR_DEVICE_LOST: a GPU reset, which ends every run on the GPU, the one beside it too
fn device_lost(run: &Path, out: &str) -> bool {
    let log = std::fs::read(run.join("log.txt")).unwrap_or_default();
    out.contains("VK_ERROR_DEVICE_LOST") || String::from_utf8_lossy(&log).contains("VK_ERROR_DEVICE_LOST")
}

/// The known failures: test name -> why (ounce/tests/known_failures.txt: "<test name>  # why")
fn known_failures(path: &Path) -> Vec<(String, String)> {
    std::fs::read_to_string(path)
        .unwrap_or_default()
        .lines()
        .filter_map(|l| {
            let (name, why) = l.split_once('#').map_or((l, ""), |(n, w)| (n, w.trim()));
            let name = name.trim();
            (!name.is_empty()).then(|| (name.to_string(), why.to_string()))
        })
        .collect()
}

/// cargo test's output against the known failures: Err(why) when it did not build or a test failed that is not known;
/// Ok(note) else, naming known ones that passed
fn cargo_outcome(out: &str, ok: bool, known: &[(String, String)]) -> Result<String, String> {
    let failed: Vec<&str> = out.lines().filter_map(|l| l.strip_prefix("test ")?.strip_suffix(" ... FAILED")).collect();
    let passed: u64 = out
        .lines()
        .filter_map(|l| l.strip_prefix("test result: ")?.split("; ").next()?.rsplit_once(". ")?.1.strip_suffix(" passed")?.parse::<u64>().ok())
        .sum();
    if !ok && failed.is_empty() {
        return Err("it did not build or a test binary did not run: see the log".into());
    }
    let new: Vec<&str> = failed.iter().copied().filter(|f| !known.iter().any(|(k, _)| k == f)).collect();
    let fixed: Vec<&str> = known.iter().map(|(k, _)| k.as_str()).filter(|k| !failed.contains(k) && out.contains(&format!("test {k} ... ok"))).collect();
    let mut note = format!("{passed} passed, {} known failures", failed.len() - new.len());
    if !fixed.is_empty() {
        note.push_str(&format!("; passes now, take it off ounce/tests/known_failures.txt: {}", fixed.join(", ")));
    }
    if new.is_empty() { Ok(note) } else { Err(format!("{note}; NEW failures: {}", new.join(", "))) }
}

pub fn command(args: &[String]) {
    let root = games::root().unwrap_or_else(|e| fail(e));
    let Some(name) = args.first().filter(|a| !a.starts_with('-')) else {
        fail(format!("verify <game>: the games are {}", games::list(&root).join(", ")))
    };
    let game = Game::load(&root, name).unwrap_or_else(|e| fail(e));
    let (mut level, mut exclusive, mut affected) = (Level::Standard, false, None::<String>);
    let mut it = args[1..].iter().peekable();
    while let Some(a) = it.next() {
        match a.as_str() {
            "--level" => {
                level = match it.next().map(String::as_str) {
                    Some("quick" | "0") => Level::Quick,
                    Some("standard" | "1") => Level::Standard,
                    Some("full" | "2") => Level::Full,
                    v => fail(format!("verify: --level quick|standard|full, not {}", v.unwrap_or("nothing"))),
                }
            }
            "--exclusive" => exclusive = true,
            // (a base commit may follow)
            "--affected" => affected = Some(it.next_if(|b| !b.starts_with("--")).cloned().unwrap_or_else(|| "HEAD~1".into())),
            _ => fail(format!("verify: what is {a}? (ounce help)")),
        }
    }
    let me = std::env::current_exe().unwrap_or_else(|e| fail(e));
    let ounce = |words: &[&str]| {
        let mut c = Command::new(&me);
        c.args(words).current_dir(&root);
        if exclusive {
            c.arg("--exclusive");
        }
        c
    };
    let mut steps = vec![Step { stop: true, ..step("build", ounce(&["build", name])) }];
    let zoo = root.join("build/zoo");
    let gone = crate::commands::native_file_gone(&zoo);
    if gone || !zoo.join("build.ninja").is_file() {
        println!("libs' unit tests: build/zoo is {}, set up", if gone { "of an older tree" } else { "missing" });
        let o = crate::worktree::zoo_setup(&root).args(gone.then_some("--wipe")).output().unwrap_or_else(|e| fail(format!("meson: {e}")));
        if !o.status.success() {
            fail(format!("meson setup build/zoo failed:\n{}{}", String::from_utf8_lossy(&o.stdout), String::from_utf8_lossy(&o.stderr)));
        }
    }
    let mut libs = Command::new("meson");
    libs.args(["test", "-C"]).arg(&zoo).args(["--suite", "libs", "--print-errorlogs"]).current_dir(&root);
    steps.push(step("libs tests", libs));
    // (this ounce's lint of libs' and hrhost's sources and the boundary's lists; it takes no lock)
    let mut lint = Command::new(&me);
    lint.arg("lint").current_dir(&root);
    steps.push(step("lint", lint));
    let mut cargo = Command::new("cargo");
    cargo.args(["test", "--no-fail-fast", "--manifest-path"]).arg(root.join("ounce/Cargo.toml")).current_dir(&root);
    steps.push(Step { kind: Kind::Cargo, ..step("ounce tests", cargo) });
    let smoke = |t: &str, run: String, presents: Option<u64>| {
        let test = &game.tests[t];
        Some(Smoke { run, alone: test.alone, presents: presents.unwrap_or(test.max_presents) })
    };
    if level >= Level::Standard {
        for t in &game.default_tests {
            steps.push(Step { smoke: smoke(t, format!("test-{t}"), None), ..step(format!("smoke test {t}"), ounce(&["test", name, "--name", t])) });
        }
    }
    // (--affected: the other tests that run what changed, at standard; at full they all run)
    let mut affected_lines = Vec::new();
    if let Some(base) = &affected {
        if level != Level::Standard {
            fail("verify: --affected adds smoke tests to --level standard (quick runs none, full runs them all)");
        }
        let a = crate::affected::affected(&root, &game, base);
        for l in &a.lines {
            println!("{l}");
        }
        let extra: Vec<String> = match a.tests {
            Some(t) => t.into_iter().collect(),
            None => game.tests.keys().filter(|t| !game.default_tests.contains(t)).cloned().collect(),
        };
        for t in &extra {
            steps.push(Step { smoke: smoke(t, format!("test-{t}"), None), ..step(format!("smoke test {t} (affected)"), ounce(&["test", name, "--name", t])) });
        }
        affected_lines = a.lines;
    }
    if level >= Level::Full {
        for t in game.tests.keys().filter(|t| !game.default_tests.contains(t)) {
            steps.push(Step { smoke: smoke(t, format!("test-{t}"), None), ..step(format!("smoke test {t}"), ounce(&["test", name, "--name", t])) });
        }
        if let Some(t) = game.default_tests.first() {
            let set = format!("debug.crash=segv@{CRASH_AT}");
            let cmd = ounce(&["test", name, "--name", t, "--set", &set, "--run", CRASH_RUN]);
            steps.push(Step { kind: Kind::Crash, smoke: smoke(t, CRASH_RUN.into(), Some(CRASH_AT.into())), ..step(format!("crash check ({t} with {set})"), cmd) });
        }
    }

    // (the stamp the game's log and the goldens carry)
    let head = crate::version::describe(&root);
    let lname = match level {
        Level::Quick => "quick",
        Level::Standard => "standard",
        Level::Full => "full",
    };
    let mut rows: Vec<Option<String>> = (0..steps.len()).map(|_| None).collect();
    let mut failed = 0;
    let t0 = Instant::now();
    let known = known_failures(&root.join("ounce/tests/known_failures.txt"));
    let work = root.join("work").join(name);
    let runs = work.join("runs");
    let _ = std::fs::create_dir_all(&work);
    // (whether a step's outcome passes: why not, else empty)
    let judge = |s: &Step, status: &std::io::Result<std::process::ExitStatus>, note: &str| -> String {
        let ok = match status {
            Ok(st) => match s.kind {
                Kind::Plain => st.success(),
                Kind::Crash => !st.success(),
                Kind::Cargo => !note.contains("NEW failures") && !note.contains("did not build"),
            },
            Err(_) => false,
        };
        let mut why = match status {
            Err(e) => format!(" ({e})"),
            Ok(_) if s.kind == Kind::Cargo && !ok => note.to_string(),
            Ok(st) if !ok => format!(" (exit {})", st.code().map_or("by a signal".into(), |c| c.to_string())),
            _ => String::new(),
        };
        // (the crash check: the verdict failed it, and crash.txt names the crashing function)
        if s.kind == Kind::Crash && ok {
            let run = runs.join(CRASH_RUN);
            let verdict = std::fs::read_to_string(run.join("verdict.txt")).unwrap_or_default();
            let crash = std::fs::read_to_string(run.join("crash.txt")).unwrap_or_default();
            if !verdict.contains("FAIL (") || !verdict.contains("crash") {
                why = " (the verdict did not fail on the crash)".into();
            } else if !crash.contains("hos_debug_crash") {
                why = format!(" (crash.txt does not name hos_debug_crash: {})", if crash.is_empty() { "none written" } else { "not symbolized" });
            }
        }
        why
    };
    let row = |s: &Step, secs: u64, why: &str, note: &str| {
        let pass = why.is_empty();
        format!("  {:<44} {}  {:>4} s{}", s.name, if pass { "PASS" } else { "FAIL" }, secs, if pass { note } else { why })
    };
    // (the steps before the smoke tests, one after another)
    let first_smoke = steps.iter().position(|s| s.smoke.is_some()).unwrap_or(steps.len());
    let mut stopped = false;
    for (i, s) in steps.iter_mut().enumerate().take(first_smoke) {
        println!("== verify: {}", s.name);
        let t = Instant::now();
        let mut note = String::new();
        let status = if s.kind == Kind::Cargo {
            // (its output to a log: a few thousand lines)
            let log = work.join("verify-cargo.log");
            let out = s.cmd.output();
            out.map(|o| {
                let text = format!("{}{}", String::from_utf8_lossy(&o.stdout), String::from_utf8_lossy(&o.stderr));
                let _ = std::fs::write(&log, &text);
                match cargo_outcome(&text, o.status.success(), &known) {
                    Ok(n) => note = format!(" ({n})"),
                    Err(e) => note = format!(" ({e}; {})", log.display()),
                }
                o.status
            })
        } else {
            // (its output to a log, the end of it shown when it fails)
            let log = work.join(format!("verify-{}.log", s.name.replace(' ', "-")));
            let run = std::fs::File::create(&log).and_then(|f| s.cmd.stdout(f.try_clone()?).stderr(f).status());
            if !run.as_ref().is_ok_and(|st| st.success()) {
                let text = std::fs::read(&log).unwrap_or_default();
                let text = String::from_utf8_lossy(&text);
                let all: Vec<&str> = text.lines().collect();
                println!("{}\n(the whole output: {})", all[all.len().saturating_sub(FAILED_LINES)..].join("\n"), log.display());
            }
            run
        };
        let why = judge(s, &status, &note);
        if !why.is_empty() {
            failed += 1;
        }
        rows[i] = Some(row(s, t.elapsed().as_secs(), &why, &note));
        if !why.is_empty() && s.stop {
            stopped = true;
            break;
        }
    }
    // (the smoke tests, as many at once as the machine has run slots, each test that must run alone by itself; the
    // longest first, the alone ones last. Each one's output goes to a log, printed when it ends)
    let width = crate::config().run_slots() as usize;
    if !stopped && first_smoke < steps.len() {
        let mut order: Vec<usize> = (first_smoke..steps.len()).collect();
        let key = |i: &usize| steps[*i].smoke.as_ref().map_or((false, 0), |m| (m.alone, u64::MAX - m.presents));
        order.sort_by_key(key);
        let mut queue: std::collections::VecDeque<usize> = order.into();
        struct Running {
            i: usize,
            child: std::process::Child,
            t: Instant,
            log: std::path::PathBuf,
            retried: bool,
        }
        let start = |s: &mut Step, i: usize, t: Instant, retried: bool, beside: usize| -> Result<Running, String> {
            let m = s.smoke.as_ref().unwrap();
            let log = work.join(format!("verify-{}.log", m.run));
            let f = std::fs::File::create(&log).map_err(|e| format!("{}: {e}", log.display()))?;
            let g = f.try_clone().map_err(|e| e.to_string())?;
            println!("== verify: {} (started{})", s.name, if beside > 0 { format!(", beside {beside} other") } else { String::new() });
            let child = s.cmd.stdout(f).stderr(g).spawn().map_err(|e| e.to_string())?;
            Ok(Running { i, child, t, log, retried })
        };
        let mut running: Vec<Running> = Vec::new();
        loop {
            while let Some(&i) = queue.front() {
                let alone = steps[i].smoke.as_ref().is_some_and(|m| m.alone);
                let blocked = (alone && !running.is_empty()) || running.iter().any(|r| steps[r.i].smoke.as_ref().is_some_and(|m| m.alone));
                if blocked || running.len() >= width {
                    break;
                }
                queue.pop_front();
                let beside = running.len();
                match start(&mut steps[i], i, Instant::now(), false, beside) {
                    Ok(r) => running.push(r),
                    Err(e) => {
                        failed += 1;
                        rows[i] = Some(row(&steps[i], 0, &format!(" ({e})"), ""));
                    }
                }
            }
            if running.is_empty() {
                break;
            }
            std::thread::sleep(std::time::Duration::from_millis(250));
            let mut k = 0;
            while k < running.len() {
                let status = match running[k].child.try_wait() {
                    Ok(None) => {
                        k += 1;
                        continue;
                    }
                    Ok(Some(st)) => Ok(st),
                    Err(e) => Err(e),
                };
                let r = running.swap_remove(k);
                let s = &steps[r.i];
                let out = std::fs::read_to_string(&r.log).unwrap_or_default();
                let why = judge(s, &status, "");
                let run = runs.join(&s.smoke.as_ref().unwrap().run);
                if !why.is_empty() && !r.retried && device_lost(&run, &out) {
                    println!("== verify: {} ended in VK_ERROR_DEVICE_LOST (a GPU reset ends every run beside it too): running it once more; the first run's output is {}", s.name, r.log.display());
                    let _ = std::fs::rename(&r.log, r.log.with_extension("lost.log"));
                    let beside = running.len();
                    match start(&mut steps[r.i], r.i, r.t, true, beside) {
                        Ok(again) => running.push(again),
                        Err(e) => {
                            failed += 1;
                            rows[r.i] = Some(row(&steps[r.i], r.t.elapsed().as_secs(), &format!(" ({e})"), ""));
                        }
                    }
                    continue;
                }
                // (a pass in a line; the crash check's failure is wanted, so it is not shown either)
                let shown = if why.is_empty() { String::new() } else { format!("\n{}", out.trim_end()) };
                println!("== verify: {}: {} in {} s{why}{shown}", s.name, if why.is_empty() { "PASS" } else { "FAIL" }, r.t.elapsed().as_secs());
                if !why.is_empty() {
                    failed += 1;
                }
                let note = if r.retried { " (run again after VK_ERROR_DEVICE_LOST)" } else { "" };
                rows[r.i] = Some(row(s, r.t.elapsed().as_secs(), &format!("{why}{}", if why.is_empty() { "" } else { note }), note));
            }
        }
    }
    let mut rows: Vec<String> = rows.into_iter().flatten().collect();
    if stopped {
        rows.push("  (the build failed: nothing after it ran)".into());
    }
    let verdict = if failed == 0 { "PASS".to_string() } else { format!("FAIL ({failed} step(s))") };
    let affected_text = if affected_lines.is_empty() { String::new() } else { affected_lines.join("\n") + "\n" };
    let text = format!(
        "verify {name} --level {lname}{} at {head}: {} s, smoke tests {width} at a time\n{affected_text}{}\nVERIFY: {verdict}\n",
        affected.as_deref().map_or(String::new(), |b| format!(" --affected {b}")),
        t0.elapsed().as_secs(),
        rows.join("\n")
    );
    println!("\n{text}");
    let out = work.join("verify.txt");
    if let Ok(mut f) = std::fs::File::create(&out) {
        let _ = f.write_all(text.as_bytes());
    }
    std::process::exit(if failed == 0 { 0 } else { 1 });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn cargo_failures_against_the_known_ones() {
        let known = vec![("a::b".to_string(), "why".to_string()), ("c::d".to_string(), "why".to_string())];
        let out = "test a::b ... FAILED\ntest c::d ... ok\ntest result: FAILED. 5 passed; 1 failed; 0 ignored\ntest result: ok. 3 passed; 0 failed\n";
        let ok = cargo_outcome(out, false, &known).unwrap();
        assert!(ok.starts_with("8 passed, 1 known failures") && ok.contains("take it off") && ok.contains("c::d"), "{ok}");
        let bad = cargo_outcome("test e::f ... FAILED\ntest a::b ... FAILED\n", false, &known).unwrap_err();
        assert!(bad.contains("NEW failures: e::f"), "{bad}");
        assert!(cargo_outcome("error[E0425]: cannot find value\n", false, &known).unwrap_err().contains("did not build"));
    }
}

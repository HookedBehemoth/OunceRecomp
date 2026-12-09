//! `ounce verify <game> [--level quick|standard|full] [--exclusive]`: the checks a change passes before it lands, one
//! command, one summary. The levels add up (docs/agents.md says which a change needs):
//! - quick: the game's build (`ounce build`), libs' unit tests and lint (`meson test -C build/zoo --suite libs`), and
//!   ounce's own tests (`cargo test`, held to ounce/tests/known_failures.txt: the checks that fail on the branch today,
//!   each with why; a failure not in it fails, one in it that passes is named so it comes off the list);
//! - standard: then the game's default smoke tests (`ounce test <game>`: crashes, exit, pictures, counts);
//! - full: then its other smoke tests, and a crash on purpose (debug.crash) that the verdict must fail and crash.txt
//!   must name: the safety net itself checked.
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
}

fn step(name: impl Into<String>, cmd: Command) -> Step {
    Step { name: name.into(), cmd, kind: Kind::Plain, stop: false }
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
    let (mut level, mut exclusive) = (Level::Standard, false);
    let mut it = args[1..].iter();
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
    let mut libs = Command::new("meson");
    libs.args(["test", "-C"]).arg(&zoo).args(["--suite", "libs", "--print-errorlogs"]).current_dir(&root);
    steps.push(step("libs tests and lint", libs));
    let mut cargo = Command::new("cargo");
    cargo.args(["test", "--no-fail-fast", "--manifest-path"]).arg(root.join("ounce/Cargo.toml")).current_dir(&root);
    steps.push(Step { kind: Kind::Cargo, ..step("ounce tests", cargo) });
    if level >= Level::Standard {
        for t in &game.default_tests {
            steps.push(step(format!("smoke test {t}"), ounce(&["test", name, "--name", t])));
        }
    }
    if level >= Level::Full {
        for t in game.tests.keys().filter(|t| !game.default_tests.contains(t)) {
            steps.push(step(format!("smoke test {t}"), ounce(&["test", name, "--name", t])));
        }
        if let Some(t) = game.default_tests.first() {
            let set = format!("debug.crash=segv@{CRASH_AT}");
            steps.push(Step { kind: Kind::Crash, ..step(format!("crash check ({t} with {set})"), ounce(&["test", name, "--name", t, "--set", &set, "--run", CRASH_RUN])) });
        }
    }

    // (the stamp the game's log and the goldens carry)
    let head = crate::version::describe(&root);
    let lname = match level {
        Level::Quick => "quick",
        Level::Standard => "standard",
        Level::Full => "full",
    };
    let mut rows: Vec<String> = Vec::new();
    let mut failed = 0;
    let t0 = Instant::now();
    let known = known_failures(&root.join("ounce/tests/known_failures.txt"));
    let work = root.join("work").join(name);
    let _ = std::fs::create_dir_all(&work);
    for s in &mut steps {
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
            s.cmd.status()
        };
        let ok = match &status {
            Ok(st) => match s.kind {
                Kind::Plain => st.success(),
                Kind::Crash => !st.success(),
                Kind::Cargo => !note.contains("NEW failures") && !note.contains("did not build"),
            },
            Err(_) => false,
        };
        let mut why = match &status {
            Err(e) => format!(" ({e})"),
            Ok(_) if s.kind == Kind::Cargo && !ok => note.clone(),
            Ok(st) if !ok => format!(" (exit {})", st.code().map_or("by a signal".into(), |c| c.to_string())),
            _ => String::new(),
        };
        // (the crash check: the verdict failed it, and crash.txt names the crashing function)
        if s.kind == Kind::Crash && ok {
            let run = root.join("work").join(name).join("runs").join(CRASH_RUN);
            let verdict = std::fs::read_to_string(run.join("verdict.txt")).unwrap_or_default();
            let crash = std::fs::read_to_string(run.join("crash.txt")).unwrap_or_default();
            if !verdict.contains("FAIL (") || !verdict.contains("crash") {
                why = " (the verdict did not fail on the crash)".into();
            } else if !crash.contains("hos_debug_crash") {
                why = format!(" (crash.txt does not name hos_debug_crash: {})", if crash.is_empty() { "none written" } else { "not symbolized" });
            }
        }
        let pass = why.is_empty();
        if !pass {
            failed += 1;
        }
        rows.push(format!("  {:<44} {}  {:>4} s{}", s.name, if pass { "PASS" } else { "FAIL" }, t.elapsed().as_secs(), if pass { &note } else { &why }));
        if !pass && s.stop {
            rows.push("  (the build failed: nothing after it ran)".into());
            break;
        }
    }
    let verdict = if failed == 0 { "PASS".to_string() } else { format!("FAIL ({failed} step(s))") };
    let text = format!("verify {name} --level {lname} at {head}: {} s\n{}\nVERIFY: {verdict}\n", t0.elapsed().as_secs(), rows.join("\n"));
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

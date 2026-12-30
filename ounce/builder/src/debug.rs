//! `ounce debug <game> [--name T] [--break <where>]... [--ex <gdb command>]... [--script <file>] [--seconds N]
//! [--set key=value]...`: a smoke test's scene run under gdb, without a person at it (docs/debugging.md).
//!
//! gdb starts the game, as this system lets a debugger attach to its own children only. The faults the runtime answers
//! itself (the write watch of ounce_WriteWatch.cpp, the upload guard of vk_UploadGuard.cpp) pass by; a real crash stops at `ReportCrash`
//! (libs/src/host/host_Crash.cpp), which only a fault no handler took reaches. At the first stop, a `--break` or a crash, the
//! `--ex` commands run in turn (default: the backtrace and the frame's locals), then the game ends. A `--script` is run
//! instead of all that, after the set-up: it has its own breakpoints and its own `run`. What gdb prints is in the run
//! folder's debugger.txt and is printed at the end.

use crate::fail;
use ounce_core::games::Game;
use ounce_core::layout::Layout;
use ounce_core::labels::Label;
use std::path::{Path, PathBuf};

/// What gdb does before anything of the user's
const SET_UP: &str = "set pagination off
set confirm off
set debuginfod enabled off
set breakpoint pending on
set print pretty on
set print thread-events off
handle SIGSEGV SIGBUS SIGILL SIGFPE nostop noprint pass
break host::ReportCrash
";

/// The run's gdb commands (`log`: the file what gdb prints is written to).
fn script(log: &Path, breaks: &[String], commands: &[String], own: Option<&Path>, labels: &[Label]) -> String {
    let mut s = format!("set logging file {}\nset logging overwrite on\nset logging enabled on\n{SET_UP}", log.display());
    if let Some(own) = own {
        s.push_str(&format!("source {}\n", own.display()));
        return s;
    }
    for b in breaks {
        // (a function of the game that libs does not declare: its symbol; any other name is C++'s, which gdb knows)
        let (name, rest) = b.split_once(' ').unwrap_or((b, ""));
        match labels.iter().find(|l| l.name == name && !l.is_cpp()) {
            Some(l) => s.push_str(&format!("break '{name}.f_{:08x}' {rest}\n", l.address)),
            None => s.push_str(&format!("break {b}\n")),
        }
    }
    s.push_str("run\n");
    if commands.is_empty() {
        s.push_str("bt 40\ninfo locals\n");
    }
    for c in commands {
        s.push_str(&format!("{c}\n"));
    }
    s
}

pub fn command(layout: &Layout, game: &Game, rest: &[String]) {
    let config = crate::config();
    let (mut name, mut breaks, mut commands, mut own) = (game.default_tests.first().cloned(), Vec::new(), Vec::new(), None::<PathBuf>);
    let (mut seconds, mut set) = (None::<u64>, Vec::new());
    let mut it = rest.iter();
    while let Some(a) = it.next() {
        let mut val = || it.next().cloned().unwrap_or_else(|| fail(format!("{a} wants a value")));
        match a.as_str() {
            "--name" => name = Some(val()),
            "--break" => breaks.push(val()),
            "--ex" => commands.push(val()),
            "--script" => own = Some(ounce_core::sys::canonical(val().as_ref()).unwrap_or_else(|e| fail(format!("debug: --script: {e}")))),
            "--seconds" => seconds = Some(val().parse().unwrap_or_else(|_| fail("--seconds N"))),
            "--set" => set.push(crate::commands::switch(&val())),
            _ => fail(format!("debug: what is {a}? (ounce help)")),
        }
    }
    if own.is_some() && !(breaks.is_empty() && commands.is_empty()) {
        fail("debug: --script or --break and --ex, not both");
    }
    let Some(name) = name else { fail(format!("debug: games/{}/tests.toml names no default test: pass --name", game.name)) };
    let Some(t) = game.tests.get(&name) else { fail(format!("debug: no test {name} for {} (games/{}/tests.toml)", game.name, game.name)) };
    let gd = layout.golden(&config).join(&name);
    let run_name = format!("debug-{name}");
    let mut o = crate::commands::test_options(game, &name, t, &gd, &set, run_name.clone(), false);
    // (a stop and gdb's reading of the symbols are no progress of the game's: a longer time without any)
    o.seconds = seconds;
    o.hang = Some(ounce_core::run::HANG_SECONDS * 5);
    let file = std::env::temp_dir().join(format!("ounce-debug-{}.gdb", std::process::id()));
    let log = layout.run_dir(&run_name).join("debugger.txt");
    let labels = ounce_core::labels::read(&game.dir.join("labels.txt")).unwrap_or_else(|e| fail(e));
    std::fs::write(&file, script(&log, &breaks, &commands, own.as_deref(), &labels)).unwrap_or_else(|e| fail(format!("{}: {e}", file.display())));
    o.wrapper = ["gdb", "-nx", "-q", "-batch", "-x", &file.to_string_lossy(), "--args"].map(String::from).to_vec();
    crate::exclusive::wait_memory(crate::commands::test_need_mb(&config, &gd));
    let r = ounce_core::run::run(layout, &config, game, &o);
    let _ = std::fs::remove_file(&file);
    let r = r.unwrap_or_else(|e| fail(e));
    let _ = std::fs::remove_dir_all(r.dir.join("user"));
    let _ = std::fs::remove_dir_all(r.dir.join("shots"));
    // (without the lines about the system's debug packages that do not fit its libraries)
    let text = std::fs::read_to_string(&log).unwrap_or_default();
    for l in text.lines().filter(|l| !l.starts_with("warning: the debug information found in")) {
        println!("{l}");
    }
    // (gdb ends by itself once its commands ran: a run ounce had to end never got through them)
    if !r.summary.contains(", exited with ") {
        println!("debug: gdb did not get through its commands before the run's end: no breakpoint was reached and nothing crashed, or the time ran out");
    }
    println!("{}; what gdb printed is {}, the game's log {}", r.summary, log.display(), r.dir.join("log.txt").display());
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_commands_run_at_the_first_stop() {
        let s = script(Path::new("/r/debugger.txt"), &["gsys::VolumeMask::Draw".into(), "heap_get if $x0 == 1".into()], &["p viewSlot".into()], None, &ounce_core::labels::parse("80001000 heap_get").unwrap());
        let at = |t: &str| s.lines().position(|l| l == t).unwrap_or_else(|| panic!("no {t}"));
        assert!(at("break host::ReportCrash") < at("break gsys::VolumeMask::Draw"));
        assert!(at("break gsys::VolumeMask::Draw") < at("run"));
        assert!(at("break 'heap_get.f_80001000' if $x0 == 1") < at("run"));
        assert!(at("run") < at("p viewSlot"));
        assert!(!s.contains("info locals"));
    }

    #[test]
    fn a_script_runs_the_game_itself() {
        let s = script(Path::new("/r/debugger.txt"), &[], &[], Some(Path::new("/s.gdb")), &[]);
        assert!(s.ends_with("source /s.gdb\n"));
        assert!(!s.lines().any(|l| l == "run"));
    }
}

//! `ounce coverage <game>`: which of libs' ports the smoke tests run, and which of those the twin runs compare
//! (docs/ports.md#coverage). The coverage build (`ounce build <game> --coverage`, work/<game>-coverage/) has clang's
//! profile counters in libs and hrhost, which libs/src/ounce/ounce_Coverage.cpp writes into the run folder (coverage.profraw). Each
//! test runs from that build; `llvm-profdata merge --text` reads its counters, a function each, and `llvm-cxxfilt`
//! names them. The functions are joined by name with work/<game>/ports.tsv (tables.rs), and the replaced ones with the twin runs'
//! reports (`ounce twin`'s twin.txt). The report is work/<game>-coverage/coverage.txt, a row a port in coverage.tsv.

use crate::commands::{game_args, test_options};
use crate::{config, fail};
use ounce_core::layout::{Kind, Layout};
use std::collections::{BTreeMap, BTreeSet};
use std::fmt::Write as _;
use std::io::Write as _;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};

/// The profile of a run: each function's name (as ports.tsv qualifies it) and whether it ran
pub type Profile = BTreeMap<String, bool>;

/// `llvm-profdata merge --text`'s output read: each function's (profile name, whether a counter is set). A counter of
/// the coverage build is a byte its region's first run sets
pub fn read_proftext(text: &str) -> Vec<(String, bool)> {
    let mut out = Vec::new();
    let mut lines = text.lines().peekable();
    while let Some(l) = lines.next() {
        if l.is_empty() || l.starts_with('#') || l.starts_with(':') {
            continue;
        }
        // (a function: its name, then "# Func Hash:", the hash, "# Num Counters:", n, "# Counter Values:", n values)
        if lines.peek() != Some(&"# Func Hash:") {
            continue;
        }
        let name = l.to_string();
        lines.next();
        lines.next();
        lines.next();
        let n: usize = lines.next().and_then(|v| v.trim().parse().ok()).unwrap_or(0);
        lines.next();
        let mut ran = false;
        for _ in 0..n {
            ran |= lines.next().is_some_and(|v| v.trim() != "0");
        }
        out.push((name, ran));
    }
    out
}

/// A profile name's symbol: a file-local function's is "<file>:<symbol>" (or ';'); a symbol has neither
pub fn profile_symbol(name: &str) -> &str {
    name.rfind([':', ';']).map_or(name, |k| &name[k + 1..])
}

/// A demangled name qualified as ports.tsv qualifies it: no return type, parameters, qualifiers, template arguments or
/// anonymous namespace (`int ns::C::g<int>(int) const` is `ns::C::g`)
pub fn qualified(demangled: &str) -> String {
    let mut s = demangled.replace("(anonymous namespace)", "{anonymous}");
    // (the qualifiers after the parameters)
    loop {
        let t = s.trim_end();
        let cut = [" const", " volatile", " &&", " &", " noexcept"].iter().find_map(|q| t.strip_suffix(q).map(str::len));
        match cut {
            Some(n) => s.truncate(n),
            None => {
                s.truncate(t.len());
                break;
            }
        }
    }
    // (the parameters: the last bracket pair, matched from the end)
    if s.ends_with(')') {
        let mut depth = 0i32;
        let b = s.as_bytes();
        for k in (0..b.len()).rev() {
            match b[k] {
                b')' | b'>' => depth += 1,
                b'(' | b'<' => {
                    depth -= 1;
                    if depth == 0 && b[k] == b'(' {
                        s.truncate(k);
                        break;
                    }
                }
                _ => {}
            }
        }
    }
    // (the template arguments, at any depth; an operator's own symbol is kept: `operator<`, `operator()`)
    let mut out = String::with_capacity(s.len());
    let mut depth = 0;
    let mut rest = s.as_str();
    while let Some(c) = rest.chars().next() {
        if depth == 0 && rest.starts_with("operator") {
            // (a symbol operator: its longest token)
            const TOKENS: [&str; 38] = [
                "()", "[]", "->*", "->", "<<=", ">>=", "<=>", "<<", ">>", "<=", ">=", "==", "!=", "&&", "||", "++", "--", "+=", "-=", "*=",
                "/=", "%=", "&=", "|=", "^=", "<", ">", "+", "-", "*", "/", "%", "^", "&", "|", "~", "!", "=",
            ];
            if let Some(t) = TOKENS.iter().find(|t| rest[8..].starts_with(**t)) {
                out.push_str(&rest[..8 + t.len()]);
                rest = &rest[8 + t.len()..];
                continue;
            }
        }
        match c {
            '<' => depth += 1,
            '>' if depth > 0 => depth -= 1,
            _ if depth == 0 => out.push(c),
            _ => {}
        }
        rest = &rest[c.len_utf8()..];
    }
    // (a return type: what is before the name's last space outside an operator's name)
    let name = match out.rfind(' ') {
        Some(k) if !out[..k].ends_with("operator") => out[k + 1..].to_string(),
        _ => out,
    };
    // (ports.tsv leaves an anonymous namespace out of the name)
    name.replace("{anonymous}::", "")
}

/// Runs `program args` with `input` on its stdin; its stdout
fn piped(program: &str, args: &[&str], input: &str) -> Result<String, String> {
    let mut c = Command::new(program)
        .args(args)
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .spawn()
        .map_err(|e| format!("{program}: {e}"))?;
    let mut stdin = c.stdin.take().unwrap();
    let input = input.to_string();
    let feeder = std::thread::spawn(move || {
        let _ = stdin.write_all(input.as_bytes());
    });
    let out = c.wait_with_output().map_err(|e| format!("{program}: {e}"))?;
    let _ = feeder.join();
    if !out.status.success() {
        return Err(format!("{program} {}: {}", args.join(" "), String::from_utf8_lossy(&out.stderr).trim()));
    }
    Ok(String::from_utf8_lossy(&out.stdout).into_owned())
}

/// A run's coverage.profraw read: each function, named as ports.tsv names it, and whether it ran (overloads and a
/// constructor's or destructor's variants are one name: one that ran is enough)
pub fn profile(raw: &Path) -> Result<Profile, String> {
    if !raw.is_file() {
        return Err(format!("{} is missing", raw.display()));
    }
    let r = raw.to_string_lossy();
    let text = piped("llvm-profdata", &["merge", "--text", "-o", "-", &r], "")?;
    let fns = read_proftext(&text);
    let symbols: Vec<&str> = fns.iter().map(|(n, _)| profile_symbol(n)).collect();
    let demangled = piped("llvm-cxxfilt", &[], &(symbols.join("\n") + "\n"))?;
    let mut out = Profile::new();
    for ((_, ran), d) in fns.iter().zip(demangled.lines()) {
        *out.entry(qualified(d)).or_default() |= *ran;
    }
    Ok(out)
}

/// A twin report's line a function (`  <label>: <verdict> (<n> same, <n> rounding, <n> differ, <n> failed)`) read:
/// the label and its counts [same, rounding, differ, failed]
pub fn twin_line(l: &str) -> Option<(String, [u32; 4])> {
    let l = l.strip_prefix("  ")?;
    let (label, rest) = l.split_once(": ")?;
    let inner = rest.split_once(" (")?.1.strip_suffix(')')?;
    let mut n = [0u32; 4];
    let parts: Vec<&str> = inner.split(", ").collect();
    if parts.len() != 4 {
        return None;
    }
    for (k, (part, word)) in parts.iter().zip(["same", "rounding", "differ", "failed"]).enumerate() {
        n[k] = part.strip_suffix(word)?.trim().parse().ok()?;
    }
    Some((label.to_string(), n))
}

/// The twin reports' counts, a label each, summed over the reports
pub fn twin_counts(reports: &[PathBuf]) -> BTreeMap<String, [u32; 4]> {
    let mut out: BTreeMap<String, [u32; 4]> = BTreeMap::new();
    for r in reports {
        for (label, n) in std::fs::read_to_string(r).unwrap_or_default().lines().filter_map(twin_line) {
            let e = out.entry(label).or_default();
            for k in 0..4 {
                e[k] += n[k];
            }
        }
    }
    out
}

/// A row of ports.tsv
#[derive(Clone, Debug)]
pub struct Port {
    pub address: String,
    pub label: String,
    pub how: String,
    pub symbol: String,
    pub file: String,
}

pub fn read_ports(text: &str) -> Vec<Port> {
    text.lines()
        .filter(|l| !l.starts_with('#') && !l.starts_with("address\t"))
        .filter_map(|l| {
            let f: Vec<&str> = l.split('\t').collect();
            (f.len() >= 5).then(|| Port { address: f[0].into(), label: f[1].into(), how: f[2].into(), symbol: f[3].into(), file: f[4].into() })
        })
        .collect()
}

/// What the twin runs found of a port
#[derive(Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Debug)]
pub enum Twin {
    /// not a replace entry: compared only as part of a replaced function that calls it
    NotReplaced,
    /// a replace entry that no twin run sampled
    NotSampled,
    Same,
    Rounding,
    Differs,
    /// no sample same or rounding, none differing: each failed (a system call, a fault, the time limit), no verdict
    Failed,
}

impl Twin {
    pub fn of(port: &Port, counts: &BTreeMap<String, [u32; 4]>) -> Twin {
        if !port.how.split('+').any(|h| h == "replace") {
            return Twin::NotReplaced;
        }
        match counts.get(&port.label) {
            None => Twin::NotSampled,
            Some([_, _, d, _]) if *d > 0 => Twin::Differs,
            Some([s, r, _, f]) if *f > 0 && s + r == 0 => Twin::Failed,
            Some([_, r, _, _]) if *r > 0 => Twin::Rounding,
            Some(_) => Twin::Same,
        }
    }

    pub fn word(self) -> &'static str {
        match self {
            Twin::NotReplaced => "-",
            Twin::NotSampled => "not sampled",
            Twin::Same => "same",
            Twin::Rounding => "rounding",
            Twin::Differs => "differs",
            Twin::Failed => "failed",
        }
    }
}

/// A port's subsystem: its file's folder under libs/include or libs/src (`nn/vfx`, `gsys`; libs/src/vfx is nn/vfx), or
/// hrhost
pub fn subsystem(file: &str) -> String {
    let rest = file.strip_prefix("libs/include/").or_else(|| file.strip_prefix("libs/src/")).unwrap_or(file);
    match rest.rsplit_once('/') {
        Some((dir, _)) if file.starts_with("libs/src/") && matches!(dir, "vfx" | "gfx" | "g3d" | "util" | "os" | "fs") => format!("nn/{dir}"),
        Some((dir, _)) => dir.to_string(),
        None => rest.to_string(),
    }
}

#[derive(Default)]
struct Tally {
    rows: usize,
    ran: usize,
    never: usize,
    unlinked: usize,
}

/// The report (the summary, the ports by subsystem, the replaced functions run and never twinned, the ports no test
/// runs by file) and the table, a row a port
pub fn report(ports: &[Port], runs: &[(String, Profile)], counts: &BTreeMap<String, [u32; 4]>, notes: &[String]) -> (String, String) {
    let mut tsv = String::from(
        "# ounce coverage (docs/ports.md#coverage): a row of ports.tsv each. linked: the coverage build's executable has the port's body; \
         tests: the tests that ran it (- none); twin: what the twin runs found of a replaced function (- not a replace entry)\n\
         entry: a replaced function's replace entry (hos_replace_<address>) ran in a test, called by the game's code (- not a replace entry)\n\
         address\tlabel\thow\tsymbol\tfile\tlinked\ttests\tentry\ttwin\n",
    );
    let (mut all, mut by_sub) = (Tally::default(), BTreeMap::<String, Tally>::new());
    let mut twin_n: BTreeMap<Twin, usize> = BTreeMap::new();
    let (mut ran_unsampled, mut replaced_never, mut cited_ran, mut libs_only) = (Vec::new(), 0usize, 0usize, 0usize);
    let mut never_by_file = BTreeMap::<String, BTreeSet<String>>::new();
    for p in ports {
        let linked = runs.iter().any(|(_, prof)| prof.contains_key(&p.symbol));
        let tests: Vec<&str> = runs.iter().filter(|(_, prof)| prof.get(&p.symbol) == Some(&true)).map(|(t, _)| t.as_str()).collect();
        let twin = Twin::of(p, counts);
        // (the game's code called the replace entry: only there can a twin run sample it)
        let entry = format!("hos_replace_{}", p.address);
        let entered = runs.iter().any(|(_, prof)| prof.get(&entry) == Some(&true));
        let sub = by_sub.entry(subsystem(&p.file)).or_default();
        for t in [&mut all, sub] {
            t.rows += 1;
            if !tests.is_empty() {
                t.ran += 1;
            } else if linked {
                t.never += 1;
            } else {
                t.unlinked += 1;
            }
        }
        if tests.is_empty() {
            never_by_file.entry(p.file.clone()).or_default().insert(p.symbol.clone());
        }
        *twin_n.entry(twin).or_default() += 1;
        if twin == Twin::NotReplaced {
            cited_ran += usize::from(!tests.is_empty());
        } else if tests.is_empty() {
            replaced_never += 1;
        } else if twin == Twin::NotSampled {
            libs_only += usize::from(!entered);
            ran_unsampled.push(format!("{} ({}){}", p.label, p.symbol, if entered { "" } else { ": called by libs only" }));
        }
        let tests = if tests.is_empty() { "-".to_string() } else { tests.join(",") };
        let entry = if twin == Twin::NotReplaced { "-" } else if entered { "yes" } else { "no" };
        let linked = if linked { "yes" } else { "no" };
        let _ = writeln!(tsv, "{}\t{}\t{}\t{}\t{}\t{linked}\t{tests}\t{entry}\t{}", p.address, p.label, p.how, p.symbol, p.file, twin.word());
    }
    let g = |t: Twin| twin_n.get(&t).copied().unwrap_or(0);
    let mut txt = String::new();
    let _ = writeln!(txt, "coverage: {} tests: {}", runs.len(), runs.iter().map(|(t, _)| t.as_str()).collect::<Vec<_>>().join(", "));
    for n in notes {
        let _ = writeln!(txt, "  {n}");
    }
    let _ = writeln!(txt, "ports: {} (rows of ports.tsv)", all.rows);
    let _ = writeln!(txt, "  run by a test: {}", all.ran);
    let _ = writeln!(txt, "  never run: {} (in the build, no test calls them)", all.never);
    let _ = writeln!(txt, "  not in the build: {} (unreachable: no caller in the lifted game or in libs, so the link drops them; or inline and never used)", all.unlinked);
    let _ = writeln!(txt, "replaced functions (a replace entry): {}", ports.len() - g(Twin::NotReplaced));
    let _ = writeln!(txt, "  twinned: {} same, {} rounding, {} differ, {} failed (no verdict)", g(Twin::Same), g(Twin::Rounding), g(Twin::Differs), g(Twin::Failed));
    let _ = writeln!(
        txt,
        "  run by a test, never twinned: {} ({} called by libs only: the game never called the replace entry, where a twin run samples)",
        ran_unsampled.len(),
        libs_only
    );
    let _ = writeln!(txt, "  never run by a test: {replaced_never}");
    let _ = writeln!(txt, "cited ports (no replace entry): {}: {cited_ran} run by a test, compared only inside a replaced function that calls them", g(Twin::NotReplaced));
    let _ = writeln!(txt, "\nby subsystem, the most unchecked first:");
    let mut subs: Vec<_> = by_sub.iter().collect();
    subs.sort_by_key(|(name, t)| (std::cmp::Reverse(t.never + t.unlinked), (*name).clone()));
    for (name, t) in subs {
        let _ = writeln!(txt, "  {name:<10} {:>4} rows: {:>4} run, {:>4} never run, {:>4} not in the build", t.rows, t.ran, t.never, t.unlinked);
    }
    let _ = writeln!(txt, "\nreplaced functions run by a test that no twin run sampled:");
    for r in &ran_unsampled {
        let _ = writeln!(txt, "  {r}");
    }
    let _ = writeln!(txt, "\nports no test runs, by file (most first):");
    let mut files: Vec<_> = never_by_file.into_iter().collect();
    files.sort_by_key(|(f, s)| (std::cmp::Reverse(s.len()), f.clone()));
    for (f, s) in files {
        let _ = writeln!(txt, "  {f} ({}): {}", s.len(), s.into_iter().collect::<Vec<_>>().join(", "));
    }
    (txt, tsv)
}

/// The twin reports to read: --twin's (a folder: the twin.txt of each of its folders, else its *.txt), else the twin
/// build's runs' (`ounce twin` writes work/<game>-twin/runs/twin-<test>/twin.txt)
fn twin_reports(root: &Path, game: &str, given: &[PathBuf]) -> Vec<PathBuf> {
    let list = |d: &Path| -> Vec<PathBuf> {
        let mut v: Vec<PathBuf> = std::fs::read_dir(d).into_iter().flatten().flatten().map(|e| e.path()).collect();
        v.sort();
        v
    };
    let in_folder = |d: &Path| -> Vec<PathBuf> {
        let runs: Vec<PathBuf> = list(d).into_iter().map(|p| p.join("twin.txt")).filter(|p| p.is_file()).collect();
        if !runs.is_empty() {
            return runs;
        }
        list(d).into_iter().filter(|p| p.extension().is_some_and(|e| e == "txt")).collect()
    };
    if given.is_empty() {
        let mut twin = Layout::new(root.to_path_buf(), game);
        twin.kind = Kind::Twin;
        return in_folder(&twin.work().join("runs"));
    }
    given.iter().flat_map(|g| if g.is_dir() { in_folder(g) } else { vec![g.clone()] }).collect()
}

/// `ounce coverage <game> [--name T]... [--no-run] [--twin <report or folder>]...`: each test (default every one of
/// tests.toml) from the coverage build in run folder coverage-<test>, then the report. --no-run reports on the last runs
pub fn command(args: &[String]) {
    let (mut layout, game, rest) = game_args("coverage", args);
    layout.kind = Kind::Coverage;
    let config = config();
    let (mut names, mut no_run, mut twin) = (Vec::<String>::new(), false, Vec::<PathBuf>::new());
    let mut it = rest.iter();
    while let Some(a) = it.next() {
        let mut val = || it.next().cloned().unwrap_or_else(|| fail(format!("{a} wants a value")));
        match a.as_str() {
            "--name" => names.push(val()),
            "--no-run" => no_run = true,
            "--twin" => twin.push(PathBuf::from(val())),
            _ => fail(format!("coverage: what is {a}? (ounce help)")),
        }
    }
    // (every test: the default ones first)
    if names.is_empty() {
        names = game.default_tests.clone();
        names.extend(game.tests.keys().filter(|t| !game.default_tests.contains(t)).cloned());
    }
    let ports_file = crate::tables::ports(&layout);
    let ports = read_ports(&std::fs::read_to_string(&ports_file).unwrap_or_else(|e| fail(format!("{}: {e}", ports_file.display()))));
    let (mut runs, mut notes) = (Vec::new(), Vec::new());
    for name in &names {
        let Some(t) = game.tests.get(name) else { fail(format!("coverage: no test {name} for {} (games/{}/tests.toml)", game.name, game.name)) };
        let run_name = format!("coverage-{name}");
        if !no_run {
            println!("== {name}");
            let gd = layout.golden(&config).join(name);
            let o = test_options(&game, name, t, &gd, &[], run_name.clone(), false);
            crate::exclusive::wait_memory(crate::commands::test_need_mb(&config, &gd));
            let r = ounce_core::run::run(&layout, &config, &game, &o).unwrap_or_else(|e| fail(e));
            println!("{}", r.summary);
            crate::crash::write(&layout, &game, &r.dir, Some(&r.summary));
            let _ = std::fs::remove_dir_all(r.dir.join("user"));
            let _ = std::fs::remove_dir_all(r.dir.join("shots"));
        }
        let dir = layout.run_dir(&run_name);
        let log = std::fs::read_to_string(dir.join("log.txt")).unwrap_or_default();
        // (what leaves a run's coverage short of the test's: a crash, a scenario that did not reach its end)
        if log.contains("CRASH:") || log.contains("FATAL:") {
            notes.push(format!("{name}: the run crashed (crash.txt): its coverage stops there"));
        }
        if t.scenario.is_some() && !log.contains("scenario: done") {
            notes.push(format!("{name}: the scenario did not reach its end"));
        }
        match profile(&dir.join("coverage.profraw")) {
            Ok(p) => runs.push((name.clone(), p)),
            Err(e) => notes.push(format!("{name}: no profile ({e})")),
        }
    }
    if runs.is_empty() {
        fail(format!("coverage: no run has a profile: {}", notes.join("; ")));
    }
    let reports = twin_reports(&layout.root, &game.name, &twin);
    let shown: Vec<String> = reports.iter().map(|p| p.strip_prefix(&layout.root).unwrap_or(p).display().to_string()).collect();
    notes.push(format!("twin reports: {}", if shown.is_empty() { "none".to_string() } else { shown.join(", ") }));
    let (txt, tsv) = report(&ports, &runs, &twin_counts(&reports), &notes);
    let (txt_path, tsv_path) = (layout.work().join("coverage.txt"), layout.work().join("coverage.tsv"));
    std::fs::write(&txt_path, &txt).unwrap_or_else(|e| fail(format!("{}: {e}", txt_path.display())));
    std::fs::write(&tsv_path, &tsv).unwrap_or_else(|e| fail(format!("{}: {e}", tsv_path.display())));
    // (the summary and the subsystems: the lists are in the file)
    print!("{}", txt.split("\nreplaced functions run by a test").next().unwrap_or(&txt));
    println!("\nthe report is {} (a row a port: {})", txt_path.display(), tsv_path.display());
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn names_are_qualified_as_ports_tsv() {
        assert_eq!(qualified("nn::vfx::EmitterSetHandle::GetEmitterSet() const"), "nn::vfx::EmitterSetHandle::GetEmitterSet");
        assert_eq!(qualified("int ns::C::g<int>(int) const"), "ns::C::g");
        assert_eq!(qualified("gsys::X<int, 4>::Y(gsys::Z<int>&)"), "gsys::X::Y");
        assert_eq!(qualified("gsys::VfxActorBone::~VfxActorBone()"), "gsys::VfxActorBone::~VfxActorBone");
        assert_eq!(qualified("cfun"), "cfun");
        assert_eq!(qualified("agl::Foo::operator()(int)"), "agl::Foo::operator()");
        assert_eq!(qualified("bool agl::Foo::operator<(agl::Foo const&) const"), "agl::Foo::operator<");
        assert_eq!(qualified("agl::Foo::operator<<<int>(int)"), "agl::Foo::operator<<");
        assert_eq!(qualified("agl::Foo::operator bool() const"), "agl::Foo::operator bool");
        assert_eq!(qualified("gsys::(anonymous namespace)::Step::Use() const"), "gsys::Step::Use");
        assert_eq!(profile_symbol("libs/src/a.cpp:_ZL5locali"), "_ZL5locali");
        assert_eq!(profile_symbol("_ZN2ns1C1fEi"), "_ZN2ns1C1fEi");
    }

    #[test]
    fn proftext_is_read() {
        let t = "# IR level Instrumentation Flag\n:single_byte_coverage\n_Z6unusedi\n# Func Hash:\n24\n# Num Counters:\n2\n# Counter Values:\n0\n0\n\n\
                 a.cpp:_ZL5locali\n# Func Hash:\n24\n# Num Counters:\n2\n# Counter Values:\n0\n1\n";
        assert_eq!(read_proftext(t), vec![("_Z6unusedi".to_string(), false), ("a.cpp:_ZL5locali".to_string(), true)]);
    }

    #[test]
    fn ports_are_joined_with_runs_and_twin_reports() {
        let ports = read_ports(
            "# x\naddress\tlabel\thow\tsymbol\tfile\n1\ta_lbl\treplace\tgsys::A::F\tlibs/include/gsys/gsys_A.h\n\
             2\tb_lbl\tcitation+replace\tgsys::A::G\tlibs/include/gsys/gsys_A.h\n3\t-\tcitation\tnn::vfx::B::H\tlibs/src/vfx/vfx_B.cpp\n\
             4\tc_lbl\treplace\tgsys::A::K\tlibs/include/gsys/gsys_A.h\n",
        );
        let run = Profile::from([("hos_replace_1".to_string(), true), ("gsys::A::F".to_string(), true), ("gsys::A::G".to_string(), true), ("nn::vfx::B::H".to_string(), false)]);
        let counts = BTreeMap::from([("a_lbl".to_string(), [2, 0, 1, 0]), ("c_lbl".to_string(), [0, 0, 0, 3])]);
        assert_eq!(twin_line("  a_lbl: DIFFERS (2 same, 0 rounding, 1 differ, 0 failed)"), Some(("a_lbl".into(), [2, 0, 1, 0])));
        assert_eq!(twin_line("  a::F(a::B &, int): same (2 same, 0 rounding, 0 differ, 0 failed)"), Some(("a::F(a::B &, int)".into(), [2, 0, 0, 0])));
        assert_eq!(twin_line("  x0+0x8: 1 bytes: game 05"), None);
        let (txt, tsv) = report(&ports, &[("kokiri".into(), run)], &counts, &[]);
        assert!(tsv.contains("1\ta_lbl\treplace\tgsys::A::F\tlibs/include/gsys/gsys_A.h\tyes\tkokiri\tyes\tdiffers\n"), "{tsv}");
        assert!(tsv.contains("\tgsys::A::G\tlibs/include/gsys/gsys_A.h\tyes\tkokiri\tno\tnot sampled\n"), "{tsv}");
        assert!(tsv.contains("\tnn::vfx::B::H\tlibs/src/vfx/vfx_B.cpp\tyes\t-\t-\t-\n"), "{tsv}");
        assert!(tsv.contains("\tgsys::A::K\tlibs/include/gsys/gsys_A.h\tno\t-\tno\tfailed\n"), "{tsv}");
        assert!(txt.contains("  run by a test: 2\n  never run: 1 ") && txt.contains("not in the build: 1 "), "{txt}");
        assert!(txt.contains("  b_lbl (gsys::A::G): called by libs only\n") && txt.contains("never twinned: 1 (1 called by libs only"), "{txt}");
        assert_eq!(subsystem("libs/src/vfx/vfx_B.cpp"), "nn/vfx");
        assert_eq!(subsystem("hrhost/spine.cpp"), "hrhost");
    }
}

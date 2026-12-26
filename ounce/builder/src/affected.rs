//! `ounce verify <game> --level standard --affected [<base>]`: the smoke tests that run what a change touched, beside the
//! default ones. The change is `git diff <base>` (default HEAD~1: the last commit and what is not committed yet) and the
//! files not tracked yet. Each changed file is read for what it can reach:
//! - libs and hrhost sources: the functions whose lines changed (a line of comments only changes nothing), looked up in
//!   the coverage report (`work/<game>-coverage/coverage.tsv`, its symbol's `tests` column), else in the coverage runs'
//!   profiles (every function of libs and hrhost, not only the ports). A changed line outside any function (a type, a
//!   macro, a constant, an include) can reach anything;
//! - games/<game>/labels.txt: the labels whose lines changed, looked up by label in the coverage report (a label of no
//!   port names game code only);
//! - games/<game>/tests.toml and scenarios/: the tests whose section or scenario changed;
//! - docs and Markdown: nothing.
//!
//! Anything else (the runtime, the renderer, the game's patches, ounce, the build) and anything the coverage cannot place
//! means every test. So does a coverage report that is missing or stale: its build is no ancestor of HEAD, or more than
//! STALE commits behind it. The checkout's own coverage is read, else the main checkout's.

use crate::coverage::{profile, qualified, Profile};
use crate::lint::ports::{declarations, split_lines};
use ounce_core::games::Game;
use ounce_core::layout::{Kind, Layout};
use std::collections::{BTreeMap, BTreeSet};
use std::path::{Path, PathBuf};
use std::process::Command;

/// a coverage build this many commits behind HEAD is stale: what runs where has moved since
pub(crate) const STALE: u64 = 100;

/// What --affected found: the tests (None: every test), and the lines that say why
pub struct Affected {
    pub tests: Option<BTreeSet<String>>,
    pub lines: Vec<String>,
}

fn git(root: &Path, args: &[&str]) -> Option<String> {
    let o = Command::new("git").arg("-C").arg(root).args(args).output().ok()?;
    o.status.success().then(|| String::from_utf8_lossy(&o.stdout).into_owned())
}

/// A changed file: its path (the new one; the old one for a deleted file), its old path, and the lines changed: the
/// removed ones by their old number, the added ones by their new (1-based)
#[derive(Default, Debug)]
struct Change {
    path: String,
    old_path: Option<String>,
    removed: Vec<usize>,
    added: Vec<usize>,
    new_file: bool,
}

/// `git diff -U0`'s output read
fn parse_diff(text: &str) -> Vec<Change> {
    let mut out: Vec<Change> = Vec::new();
    let (mut old_n, mut new_n) = (0usize, 0usize);
    for l in text.lines() {
        if l.starts_with("diff --git ") {
            out.push(Change::default());
            continue;
        }
        let Some(c) = out.last_mut() else { continue };
        if let Some(p) = l.strip_prefix("--- ") {
            c.old_path = p.strip_prefix("a/").map(String::from);
            c.new_file = p == "/dev/null";
        } else if let Some(p) = l.strip_prefix("+++ ") {
            c.path = match p.strip_prefix("b/") {
                Some(p) => p.to_string(),
                None => c.old_path.clone().unwrap_or_default(),
            };
        } else if let Some(h) = l.strip_prefix("@@ -") {
            // (@@ -<old>[,<n>] +<new>[,<n>] @@)
            let mut w = h.split_whitespace();
            let num = |s: Option<&str>| s.and_then(|s| s.trim_start_matches('+').split(',').next()?.parse().ok()).unwrap_or(0);
            old_n = num(w.next());
            new_n = num(w.next());
        } else if l.starts_with('-') {
            c.removed.push(old_n);
            old_n += 1;
        } else if l.starts_with('+') {
            c.added.push(new_n);
            new_n += 1;
        }
    }
    out
}

/// The functions a C or C++ text's lines are in (qualified as the coverage names them); Err: a line of code outside any
/// function (its number)
fn functions_at(text: &str, at: &[usize]) -> Result<BTreeSet<String>, usize> {
    let lines = split_lines(text);
    let decls = declarations(&lines);
    let mut out = BTreeSet::new();
    for &n in at {
        // (a line of comments or blanks changes no code)
        if n == 0 || lines.get(n - 1).is_none_or(|l| l.0.trim().is_empty()) {
            continue;
        }
        let k = n - 1;
        match decls.iter().filter(|d| d.first <= k && k <= d.end).min_by_key(|d| d.end - d.first) {
            Some(d) => {
                let mut name = d.scope.clone();
                name.push(d.name.clone());
                out.insert(qualified(&name.join("::")));
            }
            None => return Err(n),
        }
    }
    Ok(out)
}

/// How many commits HEAD has since the commit a build is of; None: it is no ancestor of HEAD
pub(crate) fn commits_behind(root: &Path, built: &str) -> Option<u64> {
    git(root, &["merge-base", "--is-ancestor", built, "HEAD"])?;
    git(root, &["rev-list", "--count", &format!("{built}..HEAD")])?.trim().parse().ok()
}

/// The coverage this checkout's verify reads: the report's rows (symbol -> tests, label -> tests), the tests it ran, the
/// runs' profiles when they are needed, and what it is of
struct Coverage {
    by_symbol: BTreeMap<String, BTreeSet<String>>,
    by_label: BTreeMap<String, BTreeSet<String>>,
    tests: BTreeSet<String>,
    layout: Layout,
    profiles: Option<Vec<(String, Profile)>>,
}

impl Coverage {
    /// the coverage of the checkout at `root`: Err says why there is none fit to use
    fn load(root: &Path, main: &Path, game: &str) -> Result<(Coverage, String), String> {
        let mut why = Vec::new();
        for r in [root, main] {
            let mut layout = Layout::new(r.to_path_buf(), game);
            layout.kind = Kind::Coverage;
            let (tsv, txt) = (layout.work().join("coverage.tsv"), layout.work().join("coverage.txt"));
            let Ok(table) = std::fs::read_to_string(&tsv) else {
                why.push(format!("no {}", tsv.display()));
                continue;
            };
            // (the commit the coverage build is of: its game folder's stamp)
            let stamp = std::fs::read_to_string(layout.game_dir().join("build.txt")).unwrap_or_default();
            let built = stamp.lines().next().unwrap_or("").trim().to_string();
            let behind = commits_behind(root, &built);
            let short = &built[..built.len().min(10)];
            match behind {
                None => {
                    why.push(format!("{} is stale: its build ({}) is no ancestor of HEAD", tsv.display(), if built.is_empty() { "unknown" } else { short }));
                    continue;
                }
                Some(n) if n > STALE => {
                    why.push(format!("{} is stale: its build {short} is {n} commits behind HEAD (more than {STALE})", tsv.display()));
                    continue;
                }
                _ => {}
            }
            let mut c = Coverage { by_symbol: BTreeMap::new(), by_label: BTreeMap::new(), tests: BTreeSet::new(), layout, profiles: None };
            for l in table.lines().filter(|l| !l.starts_with('#') && !l.starts_with("address\t") && !l.starts_with("entry:")) {
                let f: Vec<&str> = l.split('\t').collect();
                if f.len() < 7 {
                    continue;
                }
                let tests: BTreeSet<String> = f[6].split(',').filter(|t| *t != "-" && !t.is_empty()).map(String::from).collect();
                c.by_symbol.entry(f[3].to_string()).or_default().extend(tests.iter().cloned());
                if f[1] != "-" {
                    c.by_label.entry(f[1].to_string()).or_default().extend(tests);
                }
            }
            // (the tests it ran: coverage.txt's first line, "coverage: <n> tests: a, b")
            let head = std::fs::read_to_string(&txt).unwrap_or_default();
            if let Some(list) = head.lines().next().and_then(|l| l.split_once(" tests: ")) {
                c.tests = list.1.split(", ").map(|t| t.trim().to_string()).filter(|t| !t.is_empty()).collect();
            }
            let line = format!("coverage: {} (its build {short}, {} commit(s) behind HEAD; {} tests)", tsv.display(), behind.unwrap_or(0), c.tests.len());
            return Ok((c, line));
        }
        Err(why.join("; "))
    }

    /// the tests that ran a function: Some(tests) (maybe none), or None when the coverage does not know it
    fn tests_of(&mut self, symbol: &str) -> Option<BTreeSet<String>> {
        if let Some(t) = self.by_symbol.get(symbol) {
            return Some(t.clone());
        }
        // (not a port: the runs' profiles hold every function of libs and hrhost)
        if self.profiles.is_none() {
            let mut runs = Vec::new();
            for t in &self.tests {
                if let Ok(p) = profile(&self.layout.run_dir(&format!("coverage-{t}")).join("coverage.profraw")) {
                    runs.push((t.clone(), p));
                }
            }
            self.profiles = Some(runs);
        }
        let runs = self.profiles.as_ref().unwrap();
        if !runs.iter().any(|(_, p)| p.contains_key(symbol)) {
            return None;
        }
        Some(runs.iter().filter(|(_, p)| p.get(symbol) == Some(&true)).map(|(t, _)| t.clone()).collect())
    }
}

/// the main checkout of a worktree (the checkout itself when it is one)
fn main_checkout(root: &Path) -> PathBuf {
    match git(root, &["rev-parse", "--git-common-dir"]) {
        Some(common) => {
            let p = root.join(common.trim());
            let p = p.canonicalize().unwrap_or(p);
            p.parent().map_or_else(|| root.to_path_buf(), Path::to_path_buf)
        }
        None => root.to_path_buf(),
    }
}

/// The tests a change reaches (see the module's comment)
pub fn affected(root: &Path, game: &Game, base: &str) -> Affected {
    let mut lines = vec![format!("affected: the change since {base} (git diff {base}, and the files not tracked yet)")];
    let all = |mut lines: Vec<String>, why: String| {
        lines.push(format!("affected: every test: {why}"));
        Affected { tests: None, lines }
    };
    let Some(diff) = git(root, &["diff", "-U0", "--no-color", "--no-ext-diff", "--find-renames", base, "--"]) else {
        return all(lines, format!("git diff {base} failed (is {base} a commit?)"));
    };
    let mut changes = parse_diff(&diff);
    for f in git(root, &["ls-files", "--others", "--exclude-standard"]).unwrap_or_default().lines().filter(|l| !l.is_empty() && !l.starts_with("work/")) {
        let n = std::fs::read_to_string(root.join(f)).map_or(1, |t| t.lines().count().max(1));
        changes.push(Change { path: f.to_string(), old_path: None, removed: vec![], added: (1..=n).collect(), new_file: true });
    }
    if changes.is_empty() {
        lines.push("affected: nothing changed: the default tests".into());
        return Affected { tests: Some(BTreeSet::new()), lines };
    }
    let gdir = format!("games/{}/", game.name);
    let mut cov: Option<Coverage> = None;
    let mut cov_why: Option<String> = None;
    let mut need_cov = |cov: &mut Option<Coverage>, lines: &mut Vec<String>| -> Result<(), String> {
        if cov.is_some() {
            return Ok(());
        }
        if let Some(w) = &cov_why {
            return Err(w.clone());
        }
        match Coverage::load(root, &main_checkout(root), &game.name) {
            Ok((c, line)) => {
                lines.push(format!("affected: {line}"));
                *cov = Some(c);
                Ok(())
            }
            Err(w) => {
                cov_why = Some(w.clone());
                Err(w)
            }
        }
    };
    let mut tests: BTreeSet<String> = BTreeSet::new();
    let show = |t: &BTreeSet<String>| if t.is_empty() { "no test".to_string() } else { t.iter().cloned().collect::<Vec<_>>().join(", ") };
    for c in &changes {
        let p = c.path.as_str();
        if p.starts_with("docs/") || p.ends_with(".md") {
            lines.push(format!("  {p}: docs, no test"));
            continue;
        }
        if p == format!("{gdir}tests.toml") {
            // (the tests whose [tests.<name>] section holds a changed line)
            let text = std::fs::read_to_string(root.join(p)).unwrap_or_default();
            let mut section: Vec<Option<String>> = Vec::new();
            let mut cur = None;
            for l in text.lines() {
                if let Some(n) = l.trim().strip_prefix("[tests.").and_then(|r| r.strip_suffix(']')) {
                    cur = Some(n.to_string());
                }
                section.push(cur.clone());
            }
            let hit: BTreeSet<String> = c.added.iter().chain(&c.removed).filter_map(|&n| section.get(n.saturating_sub(1)).cloned().flatten()).collect();
            lines.push(format!("  {p}: {}", show(&hit)));
            tests.extend(hit);
            continue;
        }
        if let Some(s) = p.strip_prefix(&format!("{gdir}scenarios/")) {
            let hit: BTreeSet<String> = game.tests.iter().filter(|(_, t)| t.scenario.as_deref() == Some(s)).map(|(n, _)| n.clone()).collect();
            lines.push(format!("  {p}: {}", show(&hit)));
            tests.extend(hit);
            continue;
        }
        if p == format!("{gdir}labels.txt") {
            // (a label's line: "<address> <name> ...")
            let old = c.old_path.as_deref().and_then(|o| git(root, &["show", &format!("{base}:{o}")])).unwrap_or_default();
            let new = std::fs::read_to_string(root.join(p)).unwrap_or_default();
            let name = |text: &str, n: usize| text.lines().nth(n.saturating_sub(1)).and_then(|l| (!l.trim_start().starts_with('#')).then(|| l.split_whitespace().nth(1)).flatten()).map(String::from);
            let labels: BTreeSet<String> = c.removed.iter().filter_map(|&n| name(&old, n)).chain(c.added.iter().filter_map(|&n| name(&new, n))).collect();
            if labels.is_empty() {
                lines.push(format!("  {p}: comments only, no test"));
                continue;
            }
            if let Err(w) = need_cov(&mut cov, &mut lines) {
                return all(lines, format!("{p} changed and there is no coverage to place its labels ({w})"));
            }
            let cv = cov.as_ref().unwrap();
            let (mut ports, mut hit) = (0, BTreeSet::new());
            for l in &labels {
                if let Some(t) = cv.by_label.get(l) {
                    ports += 1;
                    hit.extend(t.iter().cloned());
                }
            }
            lines.push(format!("  {p}: {} label(s), {ports} of them ports: {}", labels.len(), show(&hit)));
            tests.extend(hit);
            continue;
        }
        let code = ["c", "cpp", "h", "hpp", "inl"].iter().any(|e| p.ends_with(&format!(".{e}")));
        if code && (p.starts_with("libs/") || p.starts_with("hrhost/")) {
            let new = if root.join(p).is_file() { std::fs::read_to_string(root.join(p)).unwrap_or_default() } else { String::new() };
            let old = if c.new_file { String::new() } else { c.old_path.as_deref().and_then(|o| git(root, &["show", &format!("{base}:{o}")])).unwrap_or_default() };
            let fns = match (functions_at(&old, &c.removed), functions_at(&new, &c.added)) {
                (Ok(a), Ok(b)) => a.into_iter().chain(b).collect::<BTreeSet<String>>(),
                (Err(n), _) => return all(lines, format!("{p}: a line outside any function changed (line {n} before the change)")),
                (_, Err(n)) => return all(lines, format!("{p}: a line outside any function changed (line {n})")),
            };
            if fns.is_empty() {
                lines.push(format!("  {p}: comments only, no test"));
                continue;
            }
            if let Err(w) = need_cov(&mut cov, &mut lines) {
                return all(lines, format!("{p} changed and there is no coverage to place its functions ({w})"));
            }
            let cv = cov.as_mut().unwrap();
            let mut hit = BTreeSet::new();
            for f in &fns {
                match cv.tests_of(f) {
                    Some(t) => hit.extend(t),
                    None => return all(lines, format!("{p}: {f} is not in the coverage (a new function, or one the coverage build did not have): run ounce coverage for its tests")),
                }
            }
            lines.push(format!("  {p}: {} function(s) ({}): {}", fns.len(), fns.iter().take(4).cloned().collect::<Vec<_>>().join(", ") + if fns.len() > 4 { ", ..." } else { "" }, show(&hit)));
            tests.extend(hit);
            continue;
        }
        return all(lines, format!("{p}: not one the coverage places (the runtime, the renderer, the patches, ounce or the build reach every test)"));
    }
    // (a test the coverage never ran: its coverage is unknown, so it runs)
    if let Some(cv) = &cov {
        let unknown: Vec<String> = game.tests.keys().filter(|t| !cv.tests.contains(*t)).cloned().collect();
        if !unknown.is_empty() {
            lines.push(format!("affected: tests the coverage did not run, run too: {}", unknown.join(", ")));
            tests.extend(unknown);
        }
    }
    let extra: BTreeSet<String> = tests.into_iter().filter(|t| game.tests.contains_key(t) && !game.default_tests.contains(t)).collect();
    lines.push(format!("affected: the default tests{}", if extra.is_empty() { String::new() } else { format!(" and {}", extra.iter().cloned().collect::<Vec<_>>().join(", ")) }));
    Affected { tests: Some(extra), lines }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn diffs_are_read_by_line() {
        let d = "diff --git a/libs/a.cpp b/libs/a.cpp\nindex 1..2 100644\n--- a/libs/a.cpp\n+++ b/libs/a.cpp\n@@ -3 +3,2 @@ ctx\n-x\n+y\n+z\n\
                 @@ -10,0 +12 @@\n+w\ndiff --git a/n.h b/n.h\nnew file mode 100644\n--- /dev/null\n+++ b/n.h\n@@ -0,0 +1,2 @@\n+a\n+b\n";
        let c = parse_diff(d);
        assert_eq!(c.len(), 2);
        assert_eq!((c[0].path.as_str(), c[0].removed.clone(), c[0].added.clone()), ("libs/a.cpp", vec![3], vec![3, 4, 12]));
        assert!(c[1].new_file && c[1].path == "n.h" && c[1].added == vec![1, 2]);
    }

    #[test]
    fn changed_lines_are_placed_in_their_functions() {
        let text = "namespace gsys {\n// a comment\nstruct S { int a; };\nvoid A::F(int x) {\n    x++;\n}\nnamespace {\nint G() { return 1; }\n}\n}\n";
        assert_eq!(functions_at(text, &[5]).unwrap(), BTreeSet::from(["gsys::A::F".to_string()]));
        assert_eq!(functions_at(text, &[4, 8]).unwrap(), BTreeSet::from(["gsys::A::F".to_string(), "gsys::G".to_string()]));
        assert!(functions_at(text, &[2]).unwrap().is_empty(), "a comment changes no code");
        assert_eq!(functions_at(text, &[3]), Err(3), "a type is outside any function");
    }
}

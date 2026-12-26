//! The functions of libs that nothing in the executable reaches: a port that was never connected, or one whose callers
//! went. The game runs its own function meanwhile, and the port grows old unseen.
//!
//! The graph is that of the virtual calls' check (virtuals.rs, clang's reading of every source): the roots are the
//! boundary's entries, what C calls and the initializers that run at start. A function that a source of libs defines and
//! that none of them reaches is an error, named with how many others only it reaches; tools/lint/unreached.tsv lists
//! those that wait, one reason a row, and a row covers what its function reaches. A row must go when its function is
//! reached or gone.

use std::collections::{BTreeMap, HashMap, HashSet};
use std::path::Path;

const WAITING: &str = "tools/lint/unreached.tsv";

/// The rows' errors: `rows` the scan's, `waiting` the names listed
pub(crate) fn check_rows(rows: &[String], waiting: &[String]) -> Vec<String> {
    let reached = super::virtuals::reached(rows);
    // (key -> its file and its name)
    let mut dead: BTreeMap<&str, (&str, &str)> = BTreeMap::new();
    let mut edges: HashMap<&str, Vec<&str>> = HashMap::new();
    for r in rows {
        let f: Vec<&str> = r.split('\t').collect();
        match f[..] {
            ["def", file, name, key] if !reached.contains(key) => {
                dead.insert(key, (file, name));
            }
            ["edge", from, to] if !reached.contains(from) => edges.entry(from).or_default().push(to),
            _ => {}
        }
    }
    // (what a function reaches, itself too when `own`)
    let closure = |start: &[&str]| {
        let mut seen: HashSet<&str> = HashSet::new();
        let mut todo: Vec<&str> = start.iter().flat_map(|k| edges.get(k).into_iter().flatten().copied()).collect();
        while let Some(k) = todo.pop() {
            if seen.insert(k) {
                todo.extend(edges.get(k).into_iter().flatten().copied());
            }
        }
        seen
    };
    let mut errors: Vec<String> = waiting
        .iter()
        .filter(|w| !dead.values().any(|(_, name)| name == w))
        .map(|w| format!("{WAITING}: [unreached] {w}: it is reached now, or gone: remove its row"))
        .collect();
    let listed: Vec<&str> = dead.iter().filter(|(_, (_, name))| waiting.iter().any(|w| w == name)).map(|(k, _)| *k).collect();
    let covered = closure(&listed);
    let mut left: Vec<&str> = dead.keys().copied().filter(|k| !covered.contains(k) && !listed.contains(k)).collect();
    // (the entry points: what no other of them reaches; then one of each circle that is left)
    let below: HashSet<&str> = left.iter().flat_map(|k| closure(&[*k]).into_iter().filter(move |t| t != k)).collect();
    let mut tops: Vec<&str> = left.iter().copied().filter(|k| !below.contains(k)).collect();
    let mut named = closure(&tops);
    left.retain(|k| !tops.contains(k));
    for k in left {
        if !named.contains(k) {
            tops.push(k);
            named.insert(k);
            named.extend(closure(&[k]));
        }
    }
    errors.extend(tops.into_iter().map(|k| {
        let (file, name) = dead[k];
        let with = closure(&[k]).into_iter().filter(|t| *t != k && dead.contains_key(t)).count();
        let with = if with > 0 { format!(", nor the {with} that only such functions call") } else { String::new() };
        format!("{file}: [unreached] {name}: nothing in the executable reaches it{with}: connect it (GUEST_REPLACE), delete it, or list it in {WAITING} with what it waits for")
    }));
    errors
}

pub(crate) fn check(repo: &Path, rows: &[String]) -> Vec<String> {
    let waiting: Vec<String> = super::virtuals::rows_of(repo, WAITING).into_iter().map(|r| r[0].clone()).collect();
    check_rows(rows, &waiting)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn an_unreached_function_is_an_error_unless_it_waits() {
        let rows: Vec<String> = [
            "root\ta::Run void (void)",
            "edge\ta::Run void (void)\ta::Used void (void)",
            "def\tlibs/src/a.cpp\ta::Run\ta::Run void (void)",
            "def\tlibs/src/a.cpp\ta::Used\ta::Used void (void)",
            "def\tlibs/src/a.cpp\ta::Old\ta::Old void (void)",
            "def\tlibs/src/a.cpp\ta::OldPart\ta::OldPart void (void)",
            "edge\ta::Old void (void)\ta::OldPart void (void)",
            "def\tlibs/src/a.cpp\ta::Round\ta::Round void (void)",
            "edge\ta::Round void (void)\ta::Round void (void)",
        ]
        .map(String::from)
        .to_vec();
        let errors = check_rows(&rows, &[]);
        assert_eq!(errors.len(), 2, "{errors:?}");
        assert!(errors[0].starts_with("libs/src/a.cpp: [unreached] a::Old: nothing in the executable reaches it, nor the 1 "));
        assert!(errors[1].contains("a::Round"));
        assert!(check_rows(&rows, &["a::Old".into(), "a::Round".into()]).is_empty());
        let errors = check_rows(&rows, &["a::Old".into(), "a::Round".into(), "a::Used".into()]);
        assert!(errors.len() == 1 && errors[0].contains("a::Used: it is reached now"));
    }
}

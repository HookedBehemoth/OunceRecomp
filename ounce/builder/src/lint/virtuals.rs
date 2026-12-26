//! The C++ virtual calls of libs. A C++ virtual call reads the object's vtable as the host's: on an object
//! the game made, whose vtable is the game's, it jumps to the lifted function in the slot with the object where the
//! function's context belongs (the polish's crash, 7e3ece67a; RenderPipeline::Build's work items). A game object's slot
//! is a GUEST_VIRTUAL of a GUEST_CLASS (docs/boundary.md "Virtual functions").
//!
//! The check parses every source of libs/src that the build's compile database
//! (work/renderer/compile_commands.json, as `ounce build` leaves it) compiles, with clang's libraries
//! (src/boundary_shim.cpp, VirtualCalls), and finds each call that dispatches through the object's vtable (not
//! qualified, not of a final function or class) and each delete of a class with a virtual destructor, and each
//! construction of a class with a vtable. A call's class (the object's, as the call names it) must be one libs makes an
//! object of (it or a class derived from it, constructed in libs/src), or a row of tools/lint/host-virtuals.tsv
//! with why (libs makes its objects where the scan does not see it). Only calls in functions the boundary's entries reach
//! fail (a GUEST_REPLACE, GUEST_HOOK or GUEST_WRAP, the patches' functions, and what they call, reference, construct or
//! override, transitively): the others are counted in a note, and fail when a function that reaches them is connected.
//! tools/lint/game-virtuals-todo.tsv holds the classes found on the game's objects that are not converted yet, with
//! their count of reached calls: no more may be, and a row must fall with them.
//! Without a compile database (no build yet) the check says so and passes.

use std::path::Path;

const HOST_VIRTUALS: &str = "tools/lint/host-virtuals.tsv";
const TODO: &str = "tools/lint/game-virtuals-todo.tsv";
const COMPDB: &str = "work/renderer/compile_commands.json";
const FOLDERS: [&str; 2] = ["libs/src", "games"];

/// A file's rows (# comments), split at tabs
pub(crate) fn rows_of(repo: &Path, file: &str) -> Vec<Vec<String>> {
    let text = std::fs::read_to_string(repo.join(file)).unwrap_or_default();
    text.lines().filter(|l| !l.trim().is_empty() && !l.starts_with('#')).map(|l| l.split('\t').map(|f| f.trim().to_string()).collect()).collect()
}

/// host-virtuals.tsv's classes (the first column of each row)
fn host_classes(repo: &Path) -> Vec<String> {
    rows_of(repo, HOST_VIRTUALS).into_iter().map(|r| r[0].clone()).collect()
}

/// game-virtuals-todo.tsv's classes and their counts of calls: those known to be on the game's objects, reached, and
/// not yet a GUEST_VIRTUAL (the lint lets that many be, no more)
fn todo_classes(repo: &Path) -> Vec<(String, usize)> {
    rows_of(repo, TODO).into_iter().map(|r| (r[0].clone(), r.get(1).and_then(|n| n.parse().ok()).unwrap_or(0))).collect()
}

/// Why there are no rows
pub(crate) enum NoCalls {
    /// Nothing to look at yet, or no clang to look with: a note
    NotChecked(String),
    /// A source did not parse, so none is checked: an error, or a lint that looked at nothing would say ok
    Failed(String),
}

/// The calls' rows (file, line, class, function)
#[cfg(feature = "clang")]
pub(crate) fn calls(repo: &Path) -> Result<Vec<String>, NoCalls> {
    let compdb = repo.join(COMPDB);
    if !compdb.is_file() {
        return Err(NoCalls::NotChecked(format!("virtual calls: not checked ({COMPDB} is missing: ounce build first)")));
    }
    crate::boundary::virtual_calls(&compdb, repo, &FOLDERS, &crate::resource_dir()).map_err(|e| NoCalls::Failed(format!("virtual calls: {e}")))
}

#[cfg(not(feature = "clang"))]
pub(crate) fn calls(_repo: &Path) -> Result<Vec<String>, NoCalls> {
    Err(NoCalls::NotChecked("virtual calls: not checked (this ounce is built without clang)".into()))
}

/// The functions the boundary's entries reach: the roots (a GUEST_REPLACE, GUEST_HOOK or GUEST_WRAP; the patches'
/// functions; a global's initializer that runs code at start; "", what is in no function) and what each reaches (a
/// call, a reference, a construction, an override, a GUEST_VIRTUAL_DEFAULT's port, a global's initializer from what
/// refers to it, the default member initializers from a constructor), transitively
pub(crate) fn reached(rows: &[String]) -> std::collections::HashSet<&str> {
    let mut edges: std::collections::HashMap<&str, Vec<&str>> = Default::default();
    let mut todo: Vec<&str> = vec![""];
    for r in rows {
        if let Some(e) = r.strip_prefix("edge\t") {
            if let Some((from, to)) = e.split_once('\t') {
                edges.entry(from).or_default().push(to);
            }
        } else if let Some(k) = r.strip_prefix("root\t") {
            todo.push(k);
        }
    }
    let mut seen: std::collections::HashSet<&str> = Default::default();
    while let Some(k) = todo.pop() {
        if seen.insert(k) {
            todo.extend(edges.get(k).into_iter().flatten().copied());
        }
    }
    seen
}

/// The calls on a class that libs never makes an object of (nor of a class derived from it) and that host-virtuals.tsv
/// does not list, in functions the boundary's entries reach, grouped by their class; and how many such calls nothing
/// reaches yet (they fail once their function is connected)
pub(crate) fn check_rows(rows: &[String], hosts: &[String], todo: &[(String, usize)]) -> (Vec<String>, usize) {
    let made: std::collections::BTreeSet<&str> = rows.iter().filter_map(|r| r.strip_prefix("made\t")).collect();
    let reached = reached(rows);
    let mut by: std::collections::BTreeMap<String, Vec<String>> = Default::default();
    let mut dormant = 0;
    for r in rows {
        let Some(call) = r.strip_prefix("call\t") else { continue };
        let f: Vec<&str> = call.split('\t').collect();
        let [file, line, class, function, caller] = f[..] else { continue };
        if made.contains(class) || hosts.iter().any(|h| h == class) {
            continue;
        }
        if !reached.contains(caller) {
            dormant += 1;
            continue;
        }
        by.entry(class.to_string()).or_default().push(format!("{file}:{line} {function}"));
    }
    let mut errors: Vec<String> = Vec::new();
    for (class, n) in todo {
        let reached = by.get(class).map_or(0, Vec::len);
        if reached < *n {
            errors.push(format!("{TODO}: [game-virtual-call] {class}: {reached} reached calls, the file says {n}: lower its row (remove it at 0)"));
        }
    }
    by.retain(|class, sites| !todo.iter().any(|(c, n)| c == class && sites.len() <= *n));
    errors.extend(by
        .into_iter()
        .map(|(class, sites)| {
            let shown: Vec<&str> = sites.iter().take(4).map(String::as_str).collect();
            let more = if sites.len() > 4 { format!(" and {} more", sites.len() - 4) } else { String::new() };
            format!(
                "{HOST_VIRTUALS}: [game-virtual-call] {class}: C++ virtual calls at {}{more}, reached from the boundary, and libs makes no object of it: on the game's objects each is a GUEST_VIRTUAL of a GUEST_CLASS (docs/boundary.md); list {class} here only when libs alone makes its objects (where the scan does not see it)",
                shown.join(", ")
            )
        }));
    (errors, dormant)
}

/// The lint's errors, and a note when it could not look
pub fn check(repo: &Path) -> (Vec<String>, Option<String>) {
    match calls(repo) {
        Ok(rows) => {
            // (the scan's rows, for a look at what reaches what: OUNCE_VIRTUALS_DUMP=<file>)
            if let Ok(path) = std::env::var("OUNCE_VIRTUALS_DUMP") {
                let _ = std::fs::write(path, rows.join("\n"));
            }
            let (mut errors, dormant) = check_rows(&rows, &host_classes(repo), &todo_classes(repo));
            errors.extend(super::unreached::check(repo, &rows));
            errors.extend(super::host_memory::check(repo, &rows));
            let note = (dormant > 0).then(|| format!("virtual calls: {dormant} more on classes libs makes no object of, in functions no GUEST_REPLACE reaches yet (an error once one does)"));
            (errors, note)
        }
        Err(NoCalls::NotChecked(note)) => (Vec::new(), Some(note)),
        Err(NoCalls::Failed(error)) => (vec![error], None),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[cfg(feature = "clang")]
    #[test]
    fn a_source_that_does_not_parse_is_an_error() {
        let dir = std::env::temp_dir().join(format!("ounce-virtuals-{}", std::process::id()));
        std::fs::create_dir_all(dir.join("libs/src")).unwrap();
        // (nothing built yet: a note)
        assert!(matches!(check(&dir), (e, Some(_)) if e.is_empty()));
        let source = dir.join("libs/src/a.cpp");
        std::fs::write(&source, "#include \"not_there.h\"\n").unwrap();
        let db = dir.join(COMPDB);
        std::fs::create_dir_all(db.parent().unwrap()).unwrap();
        let entry = serde_json::json!([{ "directory": dir, "file": source, "command": format!("clang++ -c {}", source.display()) }]);
        std::fs::write(&db, entry.to_string()).unwrap();
        let (errors, note) = check(&dir);
        std::fs::remove_dir_all(&dir).unwrap();
        assert!(errors.len() == 1 && errors[0].contains("a.cpp") && note.is_none(), "{errors:?} {note:?}");
    }

    #[test]
    fn listed_classes_pass() {
        let rows: Vec<String> = [
            "call\tlibs/src/a.cpp\t3\tgsys::Item\tCreate\tgsys::Build void (void)",
            "call\tlibs/src/b.cpp\t9\tnn::gfx::ResourceBackend\tQueueFlush\tgsys::Build void (void)",
            "call\tlibs/src/c.cpp\t4\tsead::Heap\tAlloc\tgsys::Build void (void)",
            "call\tlibs/src/d.cpp\t5\tgsys::Item\tDestroy\tgsys::Unused void (void)",
            "made\tsead::Heap",
            "root\tgsys::Run void (void)",
            "edge\tgsys::Run void (void)\tgsys::Build void (void)",
        ]
        .map(String::from)
        .to_vec();
        let (errors, dormant) = check_rows(&rows, &["nn::gfx::ResourceBackend".to_string()], &[]);
        assert_eq!(errors.len(), 1);
        assert_eq!(dormant, 1);
        assert!(errors[0].contains("[game-virtual-call] gsys::Item: C++ virtual calls at libs/src/a.cpp:3 Create, reached from the boundary"));
        let (errors, _) = check_rows(&rows, &["nn::gfx::ResourceBackend".to_string()], &[("gsys::Item".to_string(), 1)]);
        assert!(errors.is_empty());
        let (errors, _) = check_rows(&rows, &["nn::gfx::ResourceBackend".to_string()], &[("gsys::Item".to_string(), 2)]);
        assert!(errors[0].contains("1 reached calls, the file says 2"));
    }
}

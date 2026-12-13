//! The game's vtables that libs' classes mirror, checked against the game's image.
//!
//! games/oot/vtables.txt labels the vtables a GUEST_CLASS names; the lift checks each GUEST_VIRTUAL's slot in them
//! (docs/boundary.md). games/oot/vtable_facts.tsv records what the image proves about each vtable (its slots, the size
//! of an object of that class where an allocation proves it, the functions that allocate it), written by
//! tools/boundary/vtables.py --write, which reads the code with tools/re's decoder (docs/ports.md).
//!
//! The check fails when
//! - vtable_facts.tsv does not hold the vtables of vtables.txt, in its order;
//! - a label of vtables.txt is named by no GUEST_CLASS in libs or hrhost (unused);
//! - a class that names one vtable and asserts its size (static_assert(sizeof(Class) == N), the class mirrors the whole
//!   object) has another size than the image's allocation, unless tools/boundary/known_sizes.tsv lists it (and one
//!   listed that no longer differs fails too);
//! - with the image at hand: an address is no vtable start (no code pointer there, or one just before it: the address
//!   is inside another vtable), or its slots differ from the table's.

use super::ports::{export_dir, function_entries, split_lines, DIRS};
use super::{hex, re, read_lossy, read_utf8, rel, splitlines, walk, SUFFIXES};
use std::collections::{HashMap, HashSet};
use std::io::{Read, Seek, SeekFrom};
use std::path::Path;

const VTABLES: &str = "games/oot/vtables.txt";
const FACTS: &str = "games/oot/vtable_facts.tsv";
// (the size mismatches found and not fixed yet, each with why: class, vtable, why; a listed one that no longer
// mismatches fails too, so take it off)
const KNOWN: &str = "tools/boundary/known_sizes.tsv";
const COLUMN0: &str = "vtable";

/// [(label, address)] of vtables.txt, in its order
fn read_vtables(repo: &Path) -> Vec<(String, u64)> {
    let text = read_utf8(&repo.join(VTABLES));
    let mut out = Vec::new();
    for line in splitlines(&text) {
        let line = line.split('#').next().unwrap().trim();
        if line.is_empty() {
            continue;
        }
        let mut f = line.split_whitespace();
        let (Some(a), Some(label)) = (f.next(), f.next()) else { crate::fail(format!("{VTABLES}: {line:?}")) };
        out.push((label.to_string(), hex(a).unwrap_or_else(|| crate::fail(format!("{VTABLES}: {line:?}")))));
    }
    out
}

/// a GUEST_CLASS in libs or hrhost: the class, the vtables it names, where, and the sizes its file asserts for it
struct GuestClass {
    name: String,
    labels: Vec<String>,
    path: String,
    line: usize,
    sizes: Vec<u64>,
}

fn guest_classes(repo: &Path) -> Vec<GuestClass> {
    let mut out = Vec::new();
    for d in DIRS {
        for p in walk(&repo.join(d), &SUFFIXES) {
            let code = split_lines(&read_lossy(&p)).into_iter().map(|(c, _)| c).collect::<Vec<_>>().join("\n");
            for m in re!(r"\bGUEST_CLASS\s*\(([^)]*)\)\s*([A-Za-z_]\w*)").captures_iter(&code) {
                let start = m.get(0).unwrap().start();
                let line_start = code[..start].rfind('\n').map_or(0, |k| k + 1);
                if code[line_start..start].contains("#define") {
                    continue;
                }
                let name = m[2].to_string();
                let assert = regex::Regex::new(&format!(r"static_assert\s*\(\s*sizeof\s*\(\s*(?:[\w:]*::)?{name}\s*\)\s*==\s*(0x[0-9a-fA-F]+|\d+)\s*[,)]")).unwrap();
                let sizes = assert
                    .captures_iter(&code)
                    .map(|c| {
                        let s = &c[1];
                        if s.starts_with("0x") { hex(s).unwrap() } else { s.parse().unwrap_or_else(|_| crate::fail(format!("{}: sizeof {s}", p.display()))) }
                    })
                    .collect();
                out.push(GuestClass {
                    name,
                    labels: m[1].split(',').map(str::trim).filter(|x| !x.is_empty()).map(String::from).collect(),
                    path: rel(&p, repo),
                    line: code[..start].bytes().filter(|&b| b == b'\n').count() + 1,
                    sizes,
                });
            }
        }
    }
    out
}

fn read_facts(repo: &Path) -> Option<Vec<Vec<String>>> {
    let path = repo.join(FACTS);
    if !path.exists() {
        return None;
    }
    let text = read_utf8(&path);
    Some(
        splitlines(&text)
            .into_iter()
            .filter(|l| !l.is_empty() && !l.starts_with('#') && !l.starts_with(&format!("{COLUMN0}\t")))
            .map(|l| l.split('\t').map(String::from).collect())
            .collect(),
    )
}

/// [((class, vtable), why)] of the known size mismatches, in the file's order
fn read_known(repo: &Path) -> Vec<((String, String), String)> {
    let path = repo.join(KNOWN);
    let mut out: Vec<((String, String), String)> = Vec::new();
    if path.exists() {
        let text = read_utf8(&path);
        for line in splitlines(&text) {
            if !line.trim().is_empty() && !line.starts_with('#') {
                let mut f = line.splitn(3, '\t');
                let (Some(name), Some(label), Some(why)) = (f.next(), f.next(), f.next()) else { crate::fail(format!("{KNOWN}: {line:?}")) };
                let key = (name.to_string(), label.to_string());
                match out.iter_mut().find(|(k, _)| *k == key) {
                    Some(row) => row.1 = why.to_string(),
                    None => out.push((key, why.to_string())),
                }
            }
        }
    }
    out
}

/// the tools/re export: image.bin from its base, the function entries, the SDK symbols in the code
pub(crate) struct Image {
    base: u64,
    file: std::cell::RefCell<std::fs::File>,
    len: u64,
    entries: HashSet<u64>,
    symbols: HashSet<u64>,
}

impl Image {
    pub fn new(export: &Path) -> Image {
        let meta_text = read_utf8(&export.join("meta.tsv"));
        let meta: Vec<Vec<&str>> = splitlines(&meta_text).into_iter().map(|l| l.split('\t').collect()).collect();
        let field = |r: usize, c: usize| meta.get(r).and_then(|m| m.get(c)).and_then(|v| hex(v)).unwrap_or_else(|| crate::fail(format!("{}: meta.tsv", export.display())));
        let base = field(0, 1);
        let code: Vec<(u64, u64)> = (2..meta.len()).filter(|&r| meta[r][0] == "module").map(|r| (field(r, 4), field(r, 5))).collect();
        let names = read_utf8(&export.join("names.tsv"));
        let symbols = splitlines(&names)
            .into_iter()
            .filter_map(|l| hex(l.split('\t').next().unwrap()))
            .filter(|a| code.iter().any(|(lo, hi)| lo <= a && a < hi))
            .collect();
        let path = export.join("image.bin");
        let file = std::fs::File::open(&path).unwrap_or_else(|e| crate::fail(format!("{}: {e}", path.display())));
        let len = file.metadata().map(|m| m.len()).unwrap_or(0);
        Image { base, file: std::cell::RefCell::new(file), len, entries: function_entries(export), symbols }
    }

    pub(crate) fn word(&self, a: u64) -> Option<u64> {
        let o = a.checked_sub(self.base)?;
        if self.len < 8 || o > self.len - 8 {
            return None;
        }
        let mut f = self.file.borrow_mut();
        let mut w = [0u8; 8];
        f.seek(SeekFrom::Start(o)).ok()?;
        f.read_exact(&mut w).ok()?;
        Some(u64::from_le_bytes(w))
    }

    fn is_code_pointer(&self, w: Option<u64>) -> bool {
        w.is_some_and(|w| self.entries.contains(&w) || self.symbols.contains(&w))
    }

    pub fn slots(&self, a: u64) -> usize {
        let mut n = 0;
        while self.is_code_pointer(self.word(a + 8 * n)) {
            n += 1;
        }
        n as usize
    }

    /// why a is no vtable start, or None
    pub fn start_error(&self, a: u64) -> Option<&'static str> {
        if !self.is_code_pointer(self.word(a)) {
            return Some("holds no code pointer");
        }
        if self.is_code_pointer(a.checked_sub(8).and_then(|b| self.word(b))) {
            return Some("is inside a vtable: the word before it is a code pointer too");
        }
        None
    }
}

/// The lint's errors (export: the tools/re export folder; by default found as ports.rs finds it)
pub fn check(repo: &Path, export: Option<&Path>) -> Vec<String> {
    let mut errors = Vec::new();
    let vt = read_vtables(repo);
    let (mut seen_a, mut seen_l): (HashMap<u64, &str>, HashSet<&str>) = Default::default();
    for (label, a) in &vt {
        if let Some(other) = seen_a.get(a) {
            errors.push(format!("{VTABLES}: [vtable-twice] {label} and {other} at {a:#x}"));
        }
        if seen_l.contains(label.as_str()) {
            errors.push(format!("{VTABLES}: [vtable-twice] {label} listed twice"));
        }
        seen_a.insert(*a, label);
        seen_l.insert(label);
    }
    let facts = read_facts(repo);
    let listed: Option<Vec<(String, Option<u64>)>> = facts.as_ref().map(|rows| rows.iter().map(|r| (r[0].clone(), r.get(1).and_then(|a| hex(a)))).collect());
    let rows = if listed.is_none_or(|l| l.len() != vt.len() || l.iter().zip(&vt).any(|((l, a), (m, b))| l != m || *a != Some(*b))) {
        errors.push(format!(
            "{FACTS}: [vtable-stale] not the vtables of {VTABLES}: python3 -I tools/boundary/vtables.py --write (needs the game's image), committed with the change"
        ));
        facts.unwrap_or_default()
    } else {
        facts.unwrap()
    };
    let classes = guest_classes(repo);
    let named: HashSet<&str> = classes.iter().flat_map(|c| c.labels.iter().map(String::as_str)).collect();
    for (label, _) in &vt {
        if !named.contains(label.as_str()) {
            errors.push(format!("{VTABLES}: [vtable-unused] {label}: no GUEST_CLASS names it"));
        }
    }
    let mut by_label: HashMap<&str, &Vec<String>> = HashMap::new();
    for r in &rows {
        by_label.insert(&r[0], r);
    }
    let col = |r: &Vec<String>, k: usize| r.get(k).cloned().unwrap_or_default();
    let mut known = read_known(repo);
    for c in &classes {
        if c.labels.len() != 1 || c.sizes.is_empty() || !by_label.contains_key(c.labels[0].as_str()) {
            continue;
        }
        let row = by_label[c.labels[0].as_str()];
        let proven = col(row, 3);
        if proven == "-" || proven.contains('|') {
            continue;
        }
        let p = hex(&proven).unwrap_or_else(|| crate::fail(format!("{FACTS}: size {proven:?}")));
        let wrong: Vec<u64> = c.sizes.iter().copied().filter(|&s| s != p).collect();
        let key = (c.name.clone(), c.labels[0].clone());
        if let Some(k) = known.iter().position(|(k, _)| *k == key) {
            if wrong.is_empty() {
                errors.push(format!("{KNOWN}: [class-size-known] {} ({}) asserts the game's size now: take its row off", c.name, c.labels[0]));
            }
            known.remove(k);
            continue;
        }
        for s in wrong {
            errors.push(format!(
                "{}:{}: [class-size] {} asserts sizeof {s:#x}; the game allocates {proven} for objects of {} ({})",
                c.path,
                c.line,
                c.name,
                c.labels[0],
                col(row, 4)
            ));
        }
    }
    for ((name, label), _) in &known {
        errors.push(format!(
            "{KNOWN}: [class-size-known] {name} ({label}): no such class asserting a size, or the game's size is not proven: take its row off"
        ));
    }
    let export = export.map(Path::to_path_buf).or_else(|| export_dir(repo));
    if let Some(export) = export {
        let image = Image::new(&export);
        for (label, a) in &vt {
            if let Some(why) = image.start_error(*a) {
                errors.push(format!("{VTABLES}: [vtable-start] {label} at {a:#x} {why}"));
            } else if let Some(r) = by_label.get(label.as_str()) {
                if col(r, 2) != image.slots(*a).to_string() {
                    errors.push(format!("{FACTS}: [vtable-stale] {label}: {} slots in the image, the table says {}", image.slots(*a), col(r, 2)));
                }
            }
        }
    }
    errors
}

#[cfg(test)]
mod tests {
    use super::super::ports::fixture::*;
    use super::*;
    use std::collections::BTreeMap;

    const F1: u64 = 0x80001000;
    const F2: u64 = 0x80001100;

    fn words() -> BTreeMap<u64, u64> {
        BTreeMap::from([(0x80003010, F1), (0x80003018, F2), (0x80003030, F1), (0x80003038, 0), (0x80003050, F1), (0x80003058, F2), (0x80003060, 0x80003800)])
    }

    /// vtable_facts.tsv as tools/boundary/vtables.py --write writes it
    fn render(rows: &[[&str; 5]]) -> String {
        let mut s = String::from("# The game's vtables of games/oot/vtables.txt as its image shows them, written by tools/boundary/vtables.py --write (docs/ports.md): do not edit\nvtable\taddress\tslots\tsize\tallocated\n");
        for r in rows {
            s.push_str(&r.join("\t"));
            s.push('\n');
        }
        s
    }

    #[test]
    fn image() {
        let e = make_export(&words(), &[F1, F2]);
        let image = Image::new(&e.0);
        assert_eq!((image.slots(0x80003010), image.slots(0x80003030), image.slots(0x80003050)), (2, 1, 2));
        assert_eq!(image.start_error(0x80003010), None);
        assert!(image.start_error(0x80003018).unwrap().contains("inside a vtable"));
        assert!(image.start_error(0x80003020).unwrap().contains("no code pointer"));
    }

    #[test]
    fn checked() {
        let header = Q_H.replace("struct JobQueue {", "struct GUEST_CLASS(vt_a) JobQueue {") + "static_assert(sizeof(engine::JobQueue) == 0x40);\n";
        let repo = make_repo(&header);
        let r = &repo.0;
        let e = make_export(&words(), &[F1, F2]);
        let ex = Some(e.0.as_path());
        let errors = check(r, ex);
        assert!(errors.iter().any(|e| e.contains("[vtable-stale]")), "{errors:?}");
        assert!(errors.iter().any(|e| e.contains("[vtable-unused] vt_b")), "{errors:?}");
        put(r, FACTS, &render(&[["vt_a", "80003010", "2", "0x48", "f_80001200"], ["vt_b", "80003030", "1", "-", "-"]]));
        put(r, VTABLES, "80003010 vt_a\n80003030 vt_b\n80003018 vt_c\n");
        let errors = check(r, ex);
        assert!(errors.iter().any(|e| e.contains("[vtable-start] vt_c at 0x80003018 is inside a vtable")), "{errors:?}");
        put(r, VTABLES, "80003010 vt_a\n80003030 vt_b\n");
        put(r, "libs/include/engine/b.h", "struct GUEST_CLASS(vt_b) B {};\n");
        let errors = check(r, ex);
        assert_eq!(errors.len(), 1, "{errors:?}");
        assert!(errors[0].contains("q.h:3: [class-size] JobQueue asserts sizeof 0x40; the game allocates 0x48"), "{errors:?}");
        std::fs::create_dir_all(r.join(KNOWN).parent().unwrap()).unwrap();
        put(r, KNOWN, "JobQueue\tvt_a\ta finding\n");
        assert_eq!(check(r, ex), Vec::<String>::new());
        put(r, "libs/include/engine/q.h", &header.replace("== 0x40", "== 0x48"));
        assert!(check(r, ex)[0].contains("[class-size-known] JobQueue (vt_a) asserts the game's size now"));
        put(r, FACTS, &render(&[["vt_a", "80003010", "3", "0x48", "f_80001200"], ["vt_b", "80003030", "1", "-", "-"]]));
        assert!(check(r, ex).iter().any(|e| e.contains("vt_a: 2 slots in the image, the table says 3")));
    }
}

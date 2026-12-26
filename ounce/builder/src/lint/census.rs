//! The boundary between libs and the game, counted.
//!
//! Each mechanism's count per subsystem: the lists that declare the boundary (counted where they are) and the uses of
//! the lifting concepts in libs/ and hrhost/ (per subsystem: libs/src/<sub>, libs/include/<sub>, nn/<sub> as <sub>).
//! tools/boundary/counts.tsv holds the counts as committed: the lint fails when one grows past its row. Porting makes
//! them shrink; `ounce lint --write-counts` records the new counts (commit counts.tsv with the change that moved them, so
//! the diff shows the pile going down, or why it grew); `ounce lint --census` prints them.

use super::{re, read_lossy, read_utf8, rel, walk, SUFFIXES};
use regex::Regex;
use std::collections::{BTreeMap, HashSet};
use std::path::Path;

const COUNTS: &str = "tools/boundary/counts.tsv";

// (mechanism, pattern) counted in libs/ and hrhost/, per subsystem, in code (comments and strings left out)
const USES: [(&str, &str); 5] = [
    ("has_virtuals", r"\bHasVirtuals\s*\("),
    ("is_engine_object", r"\bIsEngineObject\s*\("),
    ("addresses_use", r"\baddresses\s*\.\s*p[A-Z]\w*"),
    ("hr_p_use", r"\bhr_p[A-Z]\w*"),
    ("engine_p_use", r"\bengine::p[A-Z]\w*"),
];
// (mechanism, pattern) banned in libs/ and hrhost/ (docs/boundary.md, "Banned"). Each use is an error of the lint,
// whatever counts.tsv says; they have no row there. RunCode is GuestCall's own (libs/include/guest/guest_BoundaryCode.h, which the generated
// bodies call), nobody else's
const BANNED: [(&str, &str); 2] = [("run_code", r"\bRunCode\s*\("), ("weak", r"__attribute__\s*\(\(\s*weak\s*\)\)|\bgnu::weak\b")];
const BANNED_EXEMPT: [(&str, &str); 1] = [("run_code", "libs/include/guest/guest_BoundaryCode.h")];
// (hrhost's wrappers: a cast of an untyped pointer to a libs type, which a function declared with libs' types needs not;
// a patch goes on the libs declaration itself, docs/boundary.md)
const HRHOST_CAST: (&str, &str) =
    ("hrhost_cast", r"\b(?:static|reinterpret)_cast\s*<\s*(?:const\s+)?(?:agl|gsys|sead|engine|tera|game|nn)::[\w:]+\s*(?:const\s*)?[*&]+\s*>");
const PATCHES: &str = "games/oot/patches";
const IMAGE_SYMBOLS: &str = "games/oot/patches/image_symbols.h";
const CALL_LIST: &str = "libs/include/engine/engine_CallList.h";
const HR_HOST: &str = "hrhost/hr_host.h";
const HR_HOST_IMPORTS: &str = "/* ---- what hrhost/ calls in the game's patches";

type Counts = BTreeMap<(String, String), i64>;

/// Comments and the insides of strings blanked
pub(crate) fn strip(text: &str) -> String {
    let t = re!(r"(?s)/\*.*?\*/").replace_all(text, |m: &regex::Captures| m[0].chars().map(|c| if c == '\n' { '\n' } else { ' ' }).collect::<String>());
    let t = re!(r"//[^\n]*").replace_all(&t, "");
    re!(r#""(?:[^"\\\n]|\\.)*""#).replace_all(&t, "\"\"").into_owned()
}

fn subsystem(rel: &str) -> String {
    let parts: Vec<&str> = rel.split('/').collect();
    if parts[0] != "libs" {
        return parts[0].to_string();
    }
    let mut sub = if parts.len() > 3 { parts[2] } else { "-" };
    if sub == "nn" && parts.len() > 4 {
        sub = parts[3];
    }
    sub.to_string()
}

/// libs' and hrhost's sources: (path relative to the repo, the code without comments and strings)
fn sources(repo: &Path) -> Vec<(String, String)> {
    ["libs/include", "libs/src", "hrhost"]
        .iter()
        .flat_map(|d| walk(&repo.join(d), &SUFFIXES))
        .map(|p| (rel(&p, repo), strip(&read_lossy(&p))))
        .collect()
}

fn line_of(code: &str, pos: usize) -> usize {
    code[..pos].bytes().filter(|&b| b == b'\n').count() + 1
}

/// Each use of a banned mechanism: (mechanism, file, line)
fn banned(sources: &[(String, String)]) -> Vec<(&'static str, String, usize)> {
    let res: Vec<Regex> = BANNED.iter().map(|(_, p)| Regex::new(p).unwrap()).collect();
    let mut out = Vec::new();
    for (rel, code) in sources {
        for ((name, _), r) in BANNED.iter().zip(&res) {
            if BANNED_EXEMPT.contains(&(*name, rel.as_str())) {
                continue;
            }
            out.extend(r.find_iter(code).map(|m| (*name, rel.clone(), line_of(code, m.start()))));
        }
    }
    out
}

/// `inventory`: the boundary's inventory's text (work/oot/boundary.tsv, tables.rs): the game functions libs and hrhost
/// call by a GUEST_CALL declaration, and those they replace by a GUEST_REPLACE, GUEST_HOOK or GUEST_WRAP one
fn count(repo: &Path, sources: &[(String, String)], inventory: &str) -> Counts {
    let mut out = Counts::new();
    let add = |out: &mut Counts, m: &str, s: &str, n: i64| *out.entry((m.to_string(), s.to_string())).or_insert(0) += n;
    let uses: Vec<(&str, Regex)> = USES.iter().map(|(m, p)| (*m, Regex::new(p).unwrap())).collect();
    let cast = Regex::new(HRHOST_CAST.1).unwrap();
    for (rel, code) in sources {
        let extra = if rel.starts_with("hrhost/") { Some((HRHOST_CAST.0, &cast)) } else { None };
        for (name, r) in uses.iter().map(|(m, r)| (*m, r)).chain(extra) {
            let n = r.find_iter(code).count() as i64;
            if n != 0 {
                add(&mut out, name, &subsystem(rel), n);
            }
        }
    }

    let read = |rel: &str| if repo.join(rel).exists() { strip(&read_utf8(&repo.join(rel))) } else { String::new() };
    let lines_of = |text: &str, kind: &str| Regex::new(&format!(r"(?m)^\s*{kind}\(")).unwrap().find_iter(text).count() as i64;
    let image = read(IMAGE_SYMBOLS);
    for kind in ["IMAGE_FN", "IMAGE_DATA", "IMAGE_ALIAS"] {
        out.insert((kind.to_lowercase(), "image_symbols".into()), lines_of(&image, kind));
    }
    let mut by_address: BTreeMap<&str, i64> = BTreeMap::new();
    for c in re!(r"(?m)^\s*(?:IMAGE_FN|IMAGE_DATA|IMAGE_ALIAS)\((0x[0-9a-fA-F]+)").captures_iter(&image) {
        *by_address.entry(c.get(1).unwrap().as_str()).or_insert(0) += 1;
    }
    out.insert(("extra_name".into(), "image_symbols".into()), by_address.values().map(|n| n - 1).sum());
    // (a guest call, a patch (replace, hook), a virtual function, per subsystem of the header that declares it: its
    // declared column, file:line; only its file counts, so a declaration that moves changes no count)
    // (a virtual function (virtual), a class test (virtual_is) and a call through a code pointer (code) once per
    // declaration, whatever vtables or targets it names; a code call of no known target: code_unchecked; a virtual
    // function of a class of no known vtable, GUEST_CLASS(): virtual_unchecked)
    let mut seen = HashSet::new();
    for line in super::splitlines(inventory) {
        let cols: Vec<&str> = line.split('\t').collect();
        if cols.len() != 9 {
            continue;
        }
        let mut kind = cols[0];
        if cols[0] == "code" && cols[1] == "-" {
            kind = "code_unchecked";
        } else if cols[0] == "virtual" && cols[1].starts_with("-+") {
            kind = "virtual_unchecked";
        }
        if matches!(kind, "virtual" | "virtual_is" | "code" | "code_unchecked" | "virtual_unchecked") && !seen.insert((kind, cols[6], cols[8])) {
            continue;
        }
        if matches!(kind, "guest_call" | "replace" | "hook" | "wrap" | "virtual" | "virtual_is" | "code" | "code_unchecked" | "virtual_unchecked" | "sdk" | "answer" | "svc") {
            let file = cols[8].rsplit_once(':').map_or(cols[8], |(f, _)| f);
            add(&mut out, kind, &subsystem(file), 1);
        }
    }

    let call_list = read(CALL_LIST);
    for kind in ["ENGINE_CALL", "ENGINE_SLOT", "ENGINE_PLACE", "ENGINE_ADDRESS"] {
        out.insert((kind.to_lowercase(), "engine_CallList".into()), lines_of(&call_list, kind));
    }

    // (hr_host.h: hrhost's entries the game's patches call, then what hrhost calls in the game's patches)
    let hr_host = if repo.join(HR_HOST).exists() { read_utf8(&repo.join(HR_HOST)) } else { String::new() };
    let (declared, imports) = match hr_host.find(HR_HOST_IMPORTS) {
        Some(cut) => (strip(&hr_host[..cut]), strip(&hr_host[cut..])),
        None => (strip(&hr_host), String::new()),
    };
    let entries: HashSet<&str> = re!(r"\b(hr_host_\w+)\s*\(").captures_iter(&declared).map(|c| c.get(1).unwrap().as_str()).collect();
    out.insert(("hr_host_entry".into(), "hr_host".into()), entries.len() as i64);
    let imported: HashSet<&str> =
        re!(r"(?m)^\s*[A-Za-z_][\w \t*]*?\b(\w+)\s*\([^;]*\)\s*;").captures_iter(&imports).map(|c| c.get(1).unwrap().as_str()).collect();
    out.insert(("hr_host_import".into(), "hr_host".into()), imported.len() as i64);

    let mut patches: Vec<_> = std::fs::read_dir(repo.join(PATCHES))
        .into_iter()
        .flatten()
        .flatten()
        .map(|e| e.path())
        .filter(|p| p.extension().is_some_and(|e| e == "c" || e == "cpp"))
        .collect();
    patches.sort();
    for p in patches {
        let code = strip(&read_lossy(&p));
        for kind in ["PATCH_FUNC", "PATCH_AT", "PATCH_AT_SITE", "GUEST_FN"] {
            let n = lines_of(&code, kind);
            if n != 0 {
                add(&mut out, &kind.to_lowercase(), "patches", n);
            }
        }
        let n = re!(r"\bcount_call\s*\(").find_iter(&code).count() as i64;
        if n != 0 {
            add(&mut out, "count_call", "patches", n);
        }
    }
    out.retain(|_, v| *v != 0);
    out
}

fn read_counts(repo: &Path) -> Counts {
    let path = repo.join(COUNTS);
    let mut rows = Counts::new();
    if path.exists() {
        let text = read_utf8(&path);
        for line in super::splitlines(&text).into_iter().skip(1) {
            if !line.is_empty() && !line.starts_with('#') {
                let f: Vec<&str> = line.split('\t').collect();
                let [m, s, n] = f[..] else { crate::fail(format!("{COUNTS}: {line:?}: three columns")) };
                rows.insert((m.into(), s.into()), n.trim().parse().unwrap_or_else(|_| crate::fail(format!("{COUNTS}: {line:?}: a count"))));
            }
        }
    }
    rows
}

/// counts.tsv rewritten from the sources
pub fn write(repo: &Path, inventory: &str) {
    let counts = count(repo, &sources(repo), inventory);
    write_counts(repo, &counts);
}

fn write_counts(repo: &Path, counts: &Counts) {
    let text: String = std::iter::once("mechanism\tsubsystem\tcount\n".to_string())
        .chain(counts.iter().map(|((m, s), n)| format!("{m}\t{s}\t{n}\n")))
        .collect();
    let path = repo.join(COUNTS);
    let _ = std::fs::create_dir_all(path.parent().unwrap());
    std::fs::write(&path, text).unwrap_or_else(|e| crate::fail(format!("{}: {e}", path.display())));
}

/// The lint's errors: each use of a banned mechanism, each count above its row in counts.tsv
pub fn check(repo: &Path, inventory: &str) -> Vec<String> {
    let sources = sources(repo);
    let mut errors: Vec<String> =
        banned(&sources).into_iter().map(|(name, rel, line)| format!("[banned] {name} in {rel}:{line}: docs/boundary.md, Banned, says what takes its place")).collect();
    if !repo.join(COUNTS).exists() {
        errors.push(format!("{COUNTS}: missing (ounce lint --write-counts)"));
        return errors;
    }
    let (have, now) = (read_counts(repo), count(repo, &sources, inventory));
    for ((m, s), n) in &now {
        let was = have.get(&(m.clone(), s.clone())).copied().unwrap_or(0);
        if *n > was {
            errors.push(format!(
                "{COUNTS}: [boundary-grew] {m} in {s}: {n}, the file says {was}: port it away, or record why it grows (ounce lint --write-counts, committed with the change)"
            ));
        }
    }
    errors
}

/// The census's table (`ounce lint --census`): each count, the file's where it differs, the totals, the banned uses;
/// write: counts.tsv rewritten too
pub fn print(repo: &Path, inventory: &str, write: bool) {
    let sources = sources(repo);
    let (now, have) = (count(repo, &sources, inventory), read_counts(repo));
    let width = now.keys().map(|(m, _)| m.chars().count()).max().unwrap_or(0) + 2;
    for ((m, s), n) in &now {
        let was = have.get(&(m.clone(), s.clone()));
        let note = match was {
            Some(w) if w != n => format!("   (file: {w})"),
            _ => String::new(),
        };
        println!("{m:<width$}{s:<16}{n:>6}{note}");
    }
    let mut totals: BTreeMap<&str, i64> = BTreeMap::new();
    for ((m, _), n) in &now {
        *totals.entry(m).or_insert(0) += n;
    }
    println!("totals: {}", totals.iter().map(|(m, n)| format!("{m} {n}")).collect::<Vec<_>>().join(", "));
    for (name, rel, line) in banned(&sources) {
        println!("[banned] {name} in {rel}:{line}");
    }
    if write {
        write_counts(repo, &now);
        println!("written: {COUNTS}");
    }
    let gone = have.iter().filter(|(k, v)| now.get(*k).is_none_or(|n| n < v)).count();
    if gone > 0 && !write {
        println!("{gone} counts went down: --write-counts records them");
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn subsystems_and_strip() {
        assert_eq!(subsystem("libs/src/gfx/a.cpp"), "gfx");
        assert_eq!(subsystem("libs/include/nn/vfx/a.h"), "vfx");
        assert_eq!(subsystem("libs/include/a.h"), "-");
        assert_eq!(subsystem("hrhost/a.cpp"), "hrhost");
        assert_eq!(strip("a /* x\ny */ b // RunCode(\n\"RunCode(\" c"), "a     \n     b \n\"\" c");
    }
}

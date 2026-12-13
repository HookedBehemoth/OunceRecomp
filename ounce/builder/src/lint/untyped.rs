//! The untyped names' ratchet: per file of libs/include and libs/src, the identifiers named unk (unk08, unk_10,
//! pUnk80, Flag_Unk4: the field or constant whose meaning is not known yet), the void * parameters of declarations
//! (a pointer whose type is not written down) and the loose prefixed constants (`constexpr u32 kSlot_Foo = 3;`,
//! `static constexpr u32 Flag_X = 1;`: a group of them is one typed enum, or a flags enum for a bit set).
//! tools/lint/untyped.tsv holds the counts as committed: the lint fails when a file's count grows past its row (a new
//! file starts at 0). Typing makes them shrink; `ounce lint --write-counts` records the counts that shrank and keeps
//! the rows of those that grew (the lint still fails on them); `--accept-untyped` records those too, for a file that
//! only moved (commit untyped.tsv with the change that moved them).

use super::census::strip;
use super::{re, read_lossy, read_utf8, rel, splitlines, walk};
use std::collections::BTreeMap;
use std::path::Path;

const UNTYPED: &str = "tools/lint/untyped.tsv";

/// A file's counts: unk-named identifiers, void * parameters, loose prefixed constants
#[derive(Clone, Copy, Default, PartialEq, Debug)]
pub(crate) struct Untyped {
    pub unk: i64,
    pub void_params: i64,
    pub constants: i64,
}

/// The counts of one file's code (comments and strings taken out first)
pub(crate) fn count_text(code: &str) -> Untyped {
    let ident = re!(r"\b[A-Za-z_]\w*\b");
    let unk = re!(r"(?:^|_)[uU]nk|[a-z0-9]Unk");
    let void_param = re!(r"\bvoid\s*\*+(?:\s*const\b)?(?:\s*\*+)?(?:\s*[A-Za-z_]\w*)?\s*(?:=\s*nullptr\s*)?[,)]");
    let int = r"(?:[us](?:8|16|32|64)|int|unsigned(?:\s+int)?|u?int(?:8|16|32|64)_t|size_t)";
    let constant = re!(&format!(r"(\bstatic\s+)?\bconstexpr\s+(?:const\s+)?{int}\s+([A-Za-z_]\w*)\s*="));
    let k_name = re!(r"^k[A-Z]\w*_\w+$");
    let member_name = re!(r"^[A-Z]\w*_\w+$");
    let mut out = Untyped::default();
    out.constants = constant
        .captures_iter(code)
        .filter(|c| k_name.is_match(&c[2]) || (c.get(1).is_some() && member_name.is_match(&c[2])))
        .count() as i64;
    out.unk = ident.find_iter(code).filter(|m| unk.is_match(m.as_str())).count() as i64;
    for m in void_param.find_iter(code) {
        // (the parameter starts a list or follows a comma; a leading const is skipped)
        let mut before = code[..m.start()].trim_end();
        if let Some(b) = before.strip_suffix("const") {
            before = b.trim_end();
        }
        if before.ends_with('(') || before.ends_with(',') {
            out.void_params += 1;
        }
    }
    out
}

/// libs' files (relative to the repo) and their counts, those with any
fn count(repo: &Path) -> BTreeMap<String, Untyped> {
    ["libs/include", "libs/src"]
        .iter()
        .flat_map(|d| walk(&repo.join(d), &["h", "hpp", "cpp"]))
        .map(|p| (rel(&p, repo), count_text(&strip(&read_lossy(&p)))))
        .filter(|(_, c)| *c != Untyped::default())
        .collect()
}

fn read(repo: &Path) -> BTreeMap<String, Untyped> {
    let path = repo.join(UNTYPED);
    let mut rows = BTreeMap::new();
    if !path.exists() {
        return rows;
    }
    for line in splitlines(&read_utf8(&path)) {
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        let f: Vec<&str> = line.split('\t').collect();
        // (a row of three columns is one from before the constants were counted: theirs is not known yet)
        let (file, unk, void_params, constants) = match f[..] {
            [file, unk, void_params, constants] => (file, unk, void_params, Some(constants)),
            [file, unk, void_params] => (file, unk, void_params, None),
            _ => crate::fail(format!("{UNTYPED}: {line:?}: four columns")),
        };
        let n = |s: &str| s.trim().parse().unwrap_or_else(|_| crate::fail(format!("{UNTYPED}: {line:?}: a count")));
        rows.insert(file.to_string(), Untyped { unk: n(unk), void_params: n(void_params), constants: constants.map_or(i64::MAX, n) });
    }
    rows
}

/// untyped.tsv rewritten from the sources: a count that grew keeps its row unless `accept` (a file that only moved);
/// the counts kept that way, as lines
pub fn write(repo: &Path, accept: bool) -> Vec<String> {
    let was = if repo.join(UNTYPED).exists() { read(repo) } else { BTreeMap::new() };
    let mut kept = Vec::new();
    let mut text = String::from("# file\tunk-named identifiers\tvoid * parameters\tloose prefixed constants (ounce lint --write-counts; docs in ounce/builder/src/lint/untyped.rs)\n");
    for (file, mut c) in count(repo) {
        let w = was.get(&file).copied().unwrap_or_default();
        if !accept {
            for (what, n, before) in [("unk-named identifiers", &mut c.unk, w.unk), ("void * parameters", &mut c.void_params, w.void_params), ("loose prefixed constants", &mut c.constants, w.constants)] {
                if *n > before {
                    kept.push(format!("{file}: {n} {what} kept at {before}"));
                    *n = before;
                }
            }
        }
        if c != Untyped::default() {
            text.push_str(&format!("{file}\t{}\t{}\t{}\n", c.unk, c.void_params, c.constants));
        }
    }
    let path = repo.join(UNTYPED);
    std::fs::create_dir_all(path.parent().unwrap()).unwrap_or_else(|e| crate::fail(format!("{}: {e}", path.display())));
    std::fs::write(&path, text).unwrap_or_else(|e| crate::fail(format!("{}: {e}", path.display())));
    kept
}

/// The lint's errors: each file whose count is above its row (no row: 0)
pub fn check(repo: &Path) -> Vec<String> {
    if !repo.join(UNTYPED).exists() {
        return vec![format!("{UNTYPED}: missing (ounce lint --write-counts)")];
    }
    let was = read(repo);
    let mut errors = Vec::new();
    for (file, c) in count(repo) {
        let w = was.get(&file).copied().unwrap_or_default();
        for (what, n, before) in [("unk-named identifiers", c.unk, w.unk), ("void * parameters", c.void_params, w.void_params), ("loose prefixed constants", c.constants, w.constants)] {
            if n > before {
                errors.push(format!(
                    "{UNTYPED}: [untyped-grew] {file}: {n} {what}, the file says {before}: name and type them (a group of prefixed constants is one typed enum; ounce lint --write-counts --accept-untyped only when a file moved)"
                ));
            }
        }
    }
    errors
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn counts() {
        let c = count_text("struct A { u32 unk08; void* pUnk10; u8 junk; u32 Flag_Unk4; };\nvoid F(void* p, const void* q, void** pp);\nvoid G(void);\nauto x = static_cast<void*>(y);\n");
        assert_eq!(c, Untyped { unk: 3, void_params: 3, constants: 0 });
    }

    #[test]
    fn constants() {
        let c = count_text("constexpr u32 kSlot_Foo = 3;\nstatic constexpr u8 Flag_On = 1;\nconstexpr s32 kCount = 4;\nconstexpr u32 Mode_A = 1;\nstatic constexpr f32 kScale_A = 1.0f;\nstatic constexpr int kPass_B = 2;\n");
        assert_eq!(c.constants, 3);
    }
}

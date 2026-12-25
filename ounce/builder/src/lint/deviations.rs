//! Deviations: the places where libs does not do what the game does, and the rules that keep them written down.
//!
//! A deviation has a row in games/oot/deviations.tsv (id, kind, the game's function, what differs, why) and a tag where
//! it is in the code: a comment `DEVIATION(<id>)` (C or C++), or `OUNCE_DEVIATION(<id>);` in libs code, which also logs
//! "deviation: <id>" the first time the path runs (engine/engine_Deviation.h). Each tag names a row and each row has a tag.
//!
//! What needs a tag, in libs/ and hrhost/ (a tag on the line or within two lines of it):
//! - prose that admits a difference: "(ours", "not the game's", "not the engine's", "libs does not", "libs makes no",
//!   "for now", "until ... is ported";
//! - a weak function body (`__attribute__((weak))` with a body): what runs when the integration defines nothing;
//! - an engine::Fatal whose message says libs lacks something ("libs does not", "which libs", "is not built",
//!   "not supported", "unknown class", "of its own", ...): a path of the game's that libs stops at instead of running;
//! - a function whose body is empty or one `return <constant>;` unless the line says it is the game's own: an
//!   f_<address> citation on the line of the definition, or "engine: ..." (as "// engine: empty (f_...)") on it or the
//!   line above. The bodies that were there before this rule are listed in libs/tools/stub_bodies.txt (path, function)
//!   until each is read against the game: a new one fails, and so does a listed one that is gone (`ounce lint --write-stubs`
//!   rewrites the list).

use super::{re, read_lossy, read_utf8, rel, splitlines, walk, SUFFIXES};
use std::collections::{BTreeSet, HashSet};
use std::path::Path;

const KINDS: [(&str, &str); 7] = [
    ("stand-in", "libs does something simpler, or nothing, where the game does more"),
    ("own-layout", "libs keeps its own data or places where the game has others"),
    ("policy", "a difference chosen on purpose (the result only has to be equivalent)"),
    ("unported-path", "libs stops the game (engine::Fatal) on a path of the game's it does not have"),
    ("weak-default", "a weak body that runs only when the integration defines no strong one"),
    ("platform", "the host does what the console needs done another way"),
    ("test-only", "a switch for checks and captures, off unless a test or a run asks for it"),
];
const REGISTRY: &str = "games/oot/deviations.tsv";
const STUBS: &str = "libs/tools/stub_bodies.txt";
const STUBS_HEAD: &str = "# Functions of libs whose body is empty or returns a constant, there before the stub-body rule (ounce lint):\n\
# path, then the function. Read each against the game; then cite it, note it or tag it, and remove its line.\n";
const COLUMNS: [&str; 5] = ["id", "kind", "game", "what", "why"];
const TAG_DIRS: [&str; 5] = ["libs/include", "libs/src", "hrhost", "games/oot/patches", "runtime"];
const RULE_DIRS: [&str; 3] = ["libs/include", "libs/src", "hrhost"];
const NEAR: usize = 2;

/// The ids of the line's tags: (OUNCE_)DEVIATION(<id>) with no letter or digit just before it.
fn tags(line: &str) -> Vec<&str> {
    let tag = re!(r"(?:OUNCE_)?DEVIATION\(([^)\s]*)\)");
    let mut out = Vec::new();
    let mut at = 0;
    while let Some(c) = tag.captures_at(line, at) {
        let m = c.get(0).unwrap();
        if line[..m.start()].chars().next_back().is_some_and(|ch| ch.is_ascii_alphanumeric()) {
            at = m.start() + line[m.start()..].chars().next().map_or(1, char::len_utf8);
            continue;
        }
        out.push(c.get(1).unwrap().as_str());
        at = m.end();
    }
    out
}

fn files(repo: &Path, dirs: &[&str]) -> Vec<(String, std::path::PathBuf)> {
    dirs.iter().flat_map(|d| walk(&repo.join(d), &SUFFIXES)).map(|p| (rel(&p, repo), p)).collect()
}

fn read_registry(repo: &Path, errors: &mut Vec<String>) -> HashSet<String> {
    let mut rows = HashSet::new();
    let path = repo.join(REGISTRY);
    if !path.exists() {
        errors.push(format!("{REGISTRY}: missing"));
        return rows;
    }
    let text = read_utf8(&path);
    let lines = splitlines(&text);
    if lines.first().is_none_or(|l| l.split('\t').collect::<Vec<_>>() != COLUMNS) {
        errors.push(format!("{REGISTRY}:1: [deviation-registry] the header is not {}", super::py_repr(&COLUMNS.join("\t"))));
    }
    let id_re = re!(r"^[a-z][a-z0-9]*(?:-[a-z0-9]+)*$");
    for (k, line) in lines.iter().enumerate().skip(1) {
        let n = k + 1;
        if line.trim().is_empty() || line.starts_with('#') {
            continue;
        }
        let f: Vec<&str> = line.split('\t').collect();
        let place = format!("{REGISTRY}:{n}");
        if f.len() != COLUMNS.len() || !f.iter().all(|x| !x.trim().is_empty()) {
            errors.push(format!("{place}: [deviation-registry] wants {} non-empty tab-separated columns", COLUMNS.len()));
            continue;
        }
        if !id_re.is_match(f[0]) {
            errors.push(format!("{place}: [deviation-registry] id {}: lowercase words joined by '-'", super::py_repr(f[0])));
        }
        if rows.contains(f[0]) {
            errors.push(format!("{place}: [deviation-registry] id {} twice", f[0]));
        }
        if !KINDS.iter().any(|(k, _)| *k == f[1]) {
            let kinds: Vec<&str> = KINDS.iter().map(|(k, _)| *k).collect();
            errors.push(format!("{place}: [deviation-registry] kind {} is not one of {}", super::py_repr(f[1]), kinds.join(", ")));
        }
        rows.insert(f[0].to_string());
    }
    rows
}

/// The text with comments and the insides of string and character literals blanked, and its preprocessor lines (newlines
/// kept; each byte blanked by a space, so a position in it is the same in the text).
pub(crate) fn strip_code(text: &str) -> String {
    let b = text.as_bytes();
    let n = b.len();
    let mut out: Vec<u8> = Vec::with_capacity(n);
    let mut i = 0;
    while i < n {
        let c = b[i];
        if b[i..].starts_with(b"//") {
            let j = b[i..].iter().position(|&x| x == b'\n').map_or(n, |k| i + k);
            out.resize(out.len() + (j - i), b' ');
            i = j;
        } else if b[i..].starts_with(b"/*") {
            let j = text[i + 2..].find("*/").map_or(n, |k| i + 2 + k + 2);
            out.extend(b[i..j].iter().map(|&x| if x == b'\n' { b'\n' } else { b' ' }));
            i = j;
        } else if c == b'"' || c == b'\'' {
            let mut j = i + 1;
            while j < n && b[j] != c {
                j += if b[j] == b'\\' { 2 } else { 1 };
            }
            out.push(c);
            out.resize(out.len() + (j.min(n) - i - 1), b' ');
            if j < n {
                out.push(c);
            }
            i = j + 1;
        } else {
            out.push(c);
            i += 1;
        }
    }
    let code = String::from_utf8(out).expect("blanked by whole characters");
    // (preprocessor lines, continued ones too)
    re!(r"(?m)^[ \t]*#(?:[^\n]*\\\n)*[^\n]*")
        .replace_all(&code, |m: &regex::Captures| m[0].bytes().map(|x| if x == b'\n' { '\n' } else { ' ' }).collect::<String>())
        .into_owned()
}

const KEYWORDS: [&str; 21] = [
    "if", "for", "while", "switch", "catch", "do", "else", "return", "new", "delete", "sizeof", "alignof", "decltype",
    "static_assert", "namespace", "class", "struct", "union", "enum", "requires", "co_return",
];

/// (line, qualified name, "empty" | "const") of each function defined here whose body is empty or returns a constant
pub(crate) fn stub_bodies(text: &str, code: &str) -> Vec<(usize, String, &'static str)> {
    let mut line_at = vec![0usize];
    line_at.extend(text.bytes().enumerate().filter(|&(_, x)| x == b'\n').map(|(k, _)| k + 1));
    let lineno = |pos: usize| line_at.partition_point(|&x| x <= pos);
    let ret_re = re!(r"(?s)\Areturn\s+(.+?)\s*;\z");
    let const_re = re!(r"\A(?:nullptr|true|false|[-+]?(?:0x[0-9a-fA-F]+|\d[\d.']*(?:e[-+]?\d+)?)[uUlLfF]*|'.{0,4}'|\{\s*\}|[\w:]+\{\s*\}|[A-Z]\w*(?:::\w+)+)\z");
    let mut found = Vec::new();
    let mut open: Vec<usize> = Vec::new();
    for (pos, x) in code.bytes().enumerate() {
        if x == b'{' {
            open.push(pos);
            continue;
        }
        if x != b'}' {
            continue;
        }
        let Some(start) = open.pop() else { continue };
        let body = code[start + 1..pos].trim();
        let kind = if body.is_empty() {
            "empty"
        } else {
            match ret_re.captures(body) {
                Some(r) if const_re.is_match(r[1].trim()) => "const",
                _ => continue,
            }
        };
        let k = code[..start].rfind([';', '{', '}']).map_or(0, |k| k + 1);
        let head = &code[k..start];
        if let Some(name) = function_name(head) {
            found.push((lineno(start - head.trim_start().len()), name, kind));
        }
    }
    found
}

/// the head with its leading access specifiers ("public:", "private:" ...; not "public::") taken off
fn strip_access(h: &str) -> &str {
    let mut i = h.len() - h.trim_start().len();
    let mut any = false;
    loop {
        let rest = &h[i..];
        let Some(kw) = ["public", "private", "protected"].into_iter().find(|k| rest.starts_with(k)) else { break };
        let after = rest[kw.len()..].trim_start();
        let Some(next) = after.strip_prefix(':') else { break };
        if next.starts_with(':') {
            break;
        }
        i = h.len() - next.len();
        any = true;
    }
    if any { &h[i..] } else { h }
}

/// The qualified name of a function definition's head (what precedes its '{'), or None: not a function, or a
/// constructor, destructor, operator, lambda or control statement
fn function_name(head: &str) -> Option<String> {
    let h = re!(r"(?s)__attribute__\s*\(\(.*?\)\)").replace_all(head, " ");
    let h = re!(r"(?s)\[\[.*?\]\]").replace_all(&h, " ");
    let h = strip_access(&h).trim();
    if !h.ends_with(')') && !re!(r"\)\s*(?:const|noexcept|override|final|volatile|&|&&|->[^()]*|\s)*$").is_match(h) {
        return None;
    }
    // (the parameters: the last parenthesis group at the top level)
    let end = h.rfind(')')?;
    let hb = h.as_bytes();
    let mut depth = 0;
    let mut i = end as isize;
    while i >= 0 {
        match hb[i as usize] {
            b')' => depth += 1,
            b'(' => {
                depth -= 1;
                if depth == 0 {
                    break;
                }
            }
            _ => {}
        }
        i -= 1;
    }
    if i < 0 {
        return None;
    }
    let tail = &h[end + 1..];
    if tail.replace("::", "").contains(':') && !tail.contains("->") {
        return None; // (a constructor's initializers)
    }
    let before = h[..i as usize].trim_end();
    let m = re!(r"(~?[A-Za-z_]\w*(?:\s*::\s*~?[A-Za-z_]\w*)*)$").find(before)?;
    let name: String = m.as_str().split_whitespace().collect();
    let parts: Vec<&str> = name.split("::").collect();
    let short = *parts.last().unwrap();
    let ret = before[..m.start()].trim();
    let ret = re!(r"(?s)^template\s*<.*>\s*").replace(ret, "");
    let ret = re!(r#"\b(?:virtual|static|inline|constexpr|consteval|explicit|friend|extern\s*"C"|extern)\b"#).replace_all(&ret, " ");
    let ret = ret.trim();
    if KEYWORDS.contains(&short) || short.starts_with('~') || name.contains("operator") || ret.is_empty() {
        return None;
    }
    if re!(r"[=(\[\]{};,]|\breturn$|\belse$|\bnew$").is_match(ret) || ret.split_whitespace().last().is_some_and(|w| KEYWORDS.contains(&w)) {
        return None;
    }
    if parts.len() >= 2 && parts[parts.len() - 1] == parts[parts.len() - 2] {
        return None;
    }
    Some(name)
}

fn tagged_near(tags: &HashSet<usize>, lineno: usize, before: usize, after: usize) -> bool {
    (lineno.saturating_sub(before)..=lineno + after).any(|n| tags.contains(&n))
}

/// The lint's errors: the registry, the tags, the rules; write_stubs rewrites stub_bodies.txt from the sources.
pub fn check(repo: &Path, write_stubs: bool) -> Vec<String> {
    let mut errors = Vec::new();
    let rows = read_registry(repo, &mut errors);
    let mut used = HashSet::new();
    for (rel, path) in files(repo, &TAG_DIRS) {
        let text = read_lossy(&path);
        for (k, line) in splitlines(&text).into_iter().enumerate() {
            for id in tags(line) {
                if (id == "id" || id == "<id>") && rel.starts_with("libs/") {
                    continue; // (the documentation of the tag itself)
                }
                used.insert(id.to_string());
                if !rows.contains(id) {
                    errors.push(format!("{rel}:{}: [deviation-unknown] DEVIATION({id}) has no row in {REGISTRY}", k + 1));
                }
            }
        }
    }
    let mut untagged: Vec<&String> = rows.iter().filter(|r| !used.contains(*r)).collect();
    untagged.sort();
    for id in untagged {
        errors.push(format!("{REGISTRY}: [deviation-untagged] {id} is tagged nowhere ({})", TAG_DIRS.join(", ")));
    }

    let stub_path = repo.join(STUBS);
    let mut listed: BTreeSet<(String, String)> = BTreeSet::new();
    if stub_path.exists() {
        let text = read_utf8(&stub_path);
        for l in splitlines(&text) {
            if !l.is_empty() && !l.starts_with('#') {
                let mut f = l.split('\t');
                listed.insert((f.next().unwrap_or("").to_string(), f.next().unwrap_or("").to_string()));
            }
        }
    }
    let prose = re!(r"(?i)\(ours\b|not the game's|not the engine's|libs does not|libs makes no|\bfor now\b|\buntil\b[^.;]{0,60}\bis ported");
    let weak = re!(r"__attribute__\(\(weak\)\)");
    let fatal = re!(r"\b(?:engine::)?(?:Fatal|fatal)\s*\(");
    let lacks = re!(r"(?i)libs does not|which libs|is not built|not supported|unsupported|not ported|unknown (?:class|kind)|of its own");
    let cite = re!(r"\bf_[0-9a-f]{8}\b");
    let engine_note = re!(r"\bengine:\s");
    let mut seen_stubs: BTreeSet<(String, String)> = BTreeSet::new();
    for (rel, path) in files(repo, &RULE_DIRS) {
        if super::is_below_nn(&rel) {
            continue;
        }
        let text = read_lossy(&path);
        let lines = splitlines(&text);
        let tagged: HashSet<usize> = lines.iter().enumerate().filter(|(_, l)| !tags(l).is_empty()).map(|(k, _)| k + 1).collect();
        for (k, line) in lines.iter().enumerate() {
            let n = k + 1;
            if prose.is_match(line) && !tagged_near(&tagged, n, NEAR, NEAR) {
                let shown: String = line.trim().chars().take(100).collect();
                errors.push(format!("{rel}:{n}: [deviation-prose] says it differs from the game without a DEVIATION(<id>) tag: {shown}"));
            }
            if weak.is_match(line) && !line.contains("extern") && weak.replace_all(line, "").contains('(') && !tagged_near(&tagged, n, NEAR, 0) {
                if line.contains('{') || (n < lines.len() && lines[n].trim().starts_with('{')) {
                    errors.push(format!("{rel}:{n}: [deviation-weak] a weak body stands in for the integration's without a DEVIATION(<id>) tag"));
                }
            }
            if fatal.is_match(line) && !line.contains("void Fatal") && !line.contains("void fatal") {
                let message = lines[n.saturating_sub(4)..n].join(" ");
                if lacks.is_match(&message) && !tagged_near(&tagged, n, 4, 0) {
                    errors.push(format!(
                        "{rel}:{n}: [deviation-fatal] stops on a path libs does not have without a DEVIATION(<id>) tag (kind unported-path)"
                    ));
                }
            }
        }
        if !rel.starts_with("libs/") {
            continue;
        }
        for (n, name, kind) in stub_bodies(&text, &strip_code(&text)) {
            let near = &lines[n.saturating_sub(2).min(lines.len())..n.min(lines.len())];
            if tagged_near(&tagged, n, NEAR, 1)
                || cite.is_match(lines.get(n.wrapping_sub(1)).copied().unwrap_or(""))
                || near.iter().any(|l| engine_note.is_match(l))
            {
                continue;
            }
            let key = (rel.clone(), name);
            if !listed.contains(&key) && !write_stubs {
                errors.push(format!(
                    "{rel}:{n}: [stub-body] {} is {kind}: cite the game's function on its line (f_...), note it (// engine: empty (f_...)) or tag it DEVIATION(<id>)",
                    key.1
                ));
            }
            seen_stubs.insert(key);
        }
    }
    if write_stubs {
        let body: String = seen_stubs.iter().map(|(p, n)| format!("{p}\t{n}\n")).collect();
        if let Err(e) = std::fs::write(&stub_path, format!("{STUBS_HEAD}{body}")) {
            crate::fail(format!("{}: {e}", stub_path.display()));
        }
    } else {
        for (p, n) in listed.difference(&seen_stubs) {
            errors.push(format!("{STUBS}: [stub-body] {p} {n} is no longer an uncited empty or constant body: remove its line"));
        }
    }
    errors
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn tag_ids() {
        assert_eq!(tags("// DEVIATION(a-b) and OUNCE_DEVIATION(c);"), ["a-b", "c"]);
        // (a letter or digit just before: no tag, but what follows an underscore is one)
        assert_eq!(tags("XDEVIATION(a) 1DEVIATION(b) x_DEVIATION(c) XOUNCE_DEVIATION(d)"), ["c", "d"]);
    }

    #[test]
    fn stub_bodies_found() {
        let text = "namespace a {\nclass C {\npublic:\n    int Get() const { return 0; }\n    void Set(int) {}\n    C() {}\n    int Sum() { return x + 1; }\n};\nvoid C::Run() {   // f_80001000\n}\nconst char* Name() { return \"{\"; }\n}\n";
        let got = stub_bodies(text, &strip_code(text));
        let got: Vec<(usize, &str, &str)> = got.iter().map(|(n, s, k)| (*n, s.as_str(), *k)).collect();
        assert_eq!(got, [(3, "Get", "const"), (5, "Set", "empty"), (9, "C::Run", "empty")]);
        assert_eq!(strip_access("public: private: int F()"), " private: int F()");
        assert_eq!(strip_access("public::F()"), "public::F()");
    }
}

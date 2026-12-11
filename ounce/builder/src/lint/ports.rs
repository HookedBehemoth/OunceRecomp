//! The ports map: each game function libs ports, and where.
//!
//! games/oot/ports.tsv is generated, like games/oot/boundary.tsv: committed, and rewritten by `ounce lint --write-ports` only
//! when it changes. A row is one game function and one libs function that ports it, found one of these ways:
//! - replace, hook: a GUEST_REPLACE or GUEST_HOOK declaration (the inventory's rows, games/oot/boundary.tsv): every call
//!   of the game's function runs libs' (a port by construction);
//! - default: a GUEST_VIRTUAL_DEFAULT(slot, label, port) declaration: the member port is libs' port of label;
//! - citation: a comment beside a libs or hrhost declaration or definition of a function that names the game's function
//!   as f_<address> or by its label (games/oot/labels.txt): a trailing comment that begins with it
//!   ("void Init();   // f_8087fec0", "// texheap_owner_tag", "// engine: empty (f_80c97390)"), or the comment block just
//!   above that begins with it or ends its first line with it in parentheses ("/// f_81299720: the frame's vertices",
//!   "/// The holder's job ends (frame_list_end_submit)").
//!
//! The check fails when ports.tsv is not what --write-ports would write, when a label cited in those places is not in
//! games/oot/labels.txt, and, when the game's image is at hand (the tools/re export, work/re/oot/export of the main
//! checkout), when an f_<address> anywhere in libs or hrhost names no function entry of the game (data is g_<address>).

use super::{hex, re, read_lossy, read_utf8, rel, splitlines, walk, SUFFIXES};
use std::collections::{BTreeSet, HashMap, HashSet};
use std::path::{Path, PathBuf};

pub(crate) const PORTS: &str = "games/oot/ports.tsv";
const BOUNDARY: &str = "games/oot/boundary.tsv";
pub(crate) const LABELS: &str = "games/oot/labels.txt";
pub(crate) const DIRS: [&str; 3] = ["libs/include", "libs/src", "hrhost"];
const HEADER: &str = "# The game functions libs ports, written by ounce lint --write-ports from libs' and hrhost's sources and games/oot/boundary.tsv (docs/ports.md): do not edit\n";
const COLUMNS: [&str; 5] = ["address", "label", "how", "symbol", "file"];

// (a citation: f_<address> or a label)
macro_rules! cite {
    () => {
        r"(?:f_[0-9a-fA-F]{8}|[a-z][a-z0-9]*(?:_[a-z0-9]+)+)"
    };
}
const KEYWORDS: [&str; 20] = [
    "return", "if", "for", "while", "switch", "case", "else", "do", "using", "typedef", "static_assert", "sizeof", "new",
    "delete", "throw", "goto", "namespace", "decltype", "co_return", "alignof",
];

// -- the sources: code and comments by line

/// [(code, comment)] per line: the code with its comments and the insides of strings blanked, and the comments' text
/// (several on a line joined by a space)
pub(crate) fn split_lines(text: &str) -> Vec<(String, String)> {
    let token = re!(r#"(?s)//[^\n]*|/\*.*?(?:\*/|\z)|"(?:\\.|[^"\\\n])*"?|'(?:\\.|[^'\\\n])*'?"#);
    let mut code = String::with_capacity(text.len());
    let mut com: Vec<Vec<&str>> = vec![vec![]];
    let put_code = |s: &str, code: &mut String, com: &mut Vec<Vec<&str>>| {
        let mut parts = s.split('\n');
        code.push_str(parts.next().unwrap());
        for p in parts {
            code.push('\n');
            com.push(vec![]);
            code.push_str(p);
        }
    };
    let mut pos = 0;
    for m in token.find_iter(text) {
        put_code(&text[pos..m.start()], &mut code, &mut com);
        let t = m.as_str();
        if let Some(c) = t.strip_prefix("//") {
            com.last_mut().unwrap().push(c);
        } else if t.starts_with("/*") {
            let body = if t.ends_with("*/") { t.get(2..t.len() - 2).unwrap_or("") } else { &t[2..] };
            let mut lines = body.split('\n');
            com.last_mut().unwrap().push(lines.next().unwrap());
            for ln in lines {
                code.push('\n');
                com.push(vec![ln]);
            }
            code.push(' ');
        } else {
            let n = t.chars().count();
            if n > 1 {
                code.push(t.chars().next().unwrap());
                code.extend(std::iter::repeat_n(' ', n - 2));
                code.push(t.chars().next_back().unwrap());
            } else {
                code.push_str(t);
            }
        }
        pos = m.end();
    }
    put_code(&text[pos..], &mut code, &mut com);
    code.split('\n')
        .zip(com)
        .map(|(c, k)| (c.to_string(), k.iter().map(|x| x.trim()).filter(|x| !x.is_empty()).collect::<Vec<_>>().join(" ")))
        .collect()
}

/// text without each opener(...) (a macro or attribute with its balanced parentheses)
fn balanced_strip(text: &str, opener: &regex::Regex) -> String {
    let b = text.as_bytes();
    let mut out = Vec::new();
    let mut i = 0;
    for m in opener.find_iter(text) {
        if m.start() < i {
            continue;
        }
        let (mut j, mut depth) = (m.end(), 1);
        while j < b.len() && depth != 0 {
            depth += match b[j] {
                b'(' => 1,
                b')' => -1,
                _ => 0,
            };
            j += 1;
        }
        out.push(&text[i..m.start()]);
        i = j;
    }
    out.push(&text[i..]);
    out.join(" ")
}

fn clean_decl(text: &str) -> String {
    let mut text = re!(r"\[\[.*?\]\]").replace_all(text, " ").into_owned();
    for opener in [
        re!(r"\bGUEST_\w+\s*\("),
        re!(r"\b__attribute__\s*\("),
        re!(r"\balignas\s*\("),
        re!(r"\b__declspec\s*\("),
        re!(r"\bnoexcept\s*\("),
    ] {
        text = balanced_strip(&text, opener);
    }
    while let Some(m) = re!(r"\btemplate\s*<").find(&text) {
        let b = text.as_bytes();
        let (mut j, mut depth) = (m.end(), 1);
        while j < b.len() && depth != 0 {
            depth += match b[j] {
                b'<' => 1,
                b'>' => -1,
                _ => 0,
            };
            j += 1;
        }
        text = format!("{} {}", &text[..m.start()], &text[j..]);
    }
    text.split_whitespace().collect::<Vec<_>>().join(" ")
}

/// the declared function's name, if the statement (before its ; or {) declares or defines one, else None
fn function_name(stmt: &str, cls: Option<&str>) -> Option<String> {
    let text = clean_decl(stmt);
    if text.is_empty() || text.starts_with('#') {
        return None;
    }
    // (the first parenthesis outside template arguments)
    let mut depth = 0usize;
    let mut k = None;
    for (j, c) in text.bytes().enumerate() {
        match c {
            b'<' => depth += 1,
            b'>' => depth = depth.saturating_sub(1),
            b'(' if depth == 0 => {
                k = Some(j);
                break;
            }
            _ => {}
        }
    }
    let k = k?;
    let c = re!(r"((?:[A-Za-z_]\w*\s*(?:<[^()]*?>)?\s*::\s*)*(?:operator\s*(?:\(\)|[^\s(]+)|~?[A-Za-z_]\w*))\s*\($").captures(&text[..k + 1])?;
    let name: String = c[1].split_whitespace().collect();
    let prefix = text[..c.get(0).unwrap().start()].trim();
    if re!(r"[=.(]|->").is_match(prefix) || KEYWORDS.contains(&prefix.split_whitespace().next().unwrap_or("")) || KEYWORDS.contains(&name.as_str()) {
        return None;
    }
    if re!(r"^(?:struct|class|union|enum)\b").is_match(prefix) && !name.contains("operator") {
        return None;
    }
    let rest = &text[k..];
    let mut depth = 0i32;
    let mut end = None;
    for (j, c) in rest.bytes().enumerate() {
        depth += match c {
            b'(' => 1,
            b')' => -1,
            _ => 0,
        };
        if depth == 0 {
            end = Some(j);
            break;
        }
    }
    let after = rest[end? + 1..].trim();
    if !after.is_empty() && !re!(r"^(?:const\b|volatile\b|override\b|final\b|noexcept\b|&|->|=\s*(?:0|default|delete)\b|:|throw\b|$)").is_match(after) {
        return None;
    }
    let parts: Vec<&str> = name.split("::").collect();
    let last = parts[parts.len() - 1];
    let is_ctor = last.starts_with('~')
        || (parts.len() > 1 && last == re!(r"<.*").replace(parts[parts.len() - 2], ""))
        || cls.is_some_and(|c| c == last);
    if prefix.is_empty() && !is_ctor {
        return None;
    }
    if !prefix.is_empty()
        && !re!(r"[A-Za-z_]").is_match(&re!(r#"\b(?:static|virtual|inline|constexpr|consteval|explicit|friend|extern|"C")\b"#).replace_all(prefix, ""))
        && !is_ctor
    {
        return None;
    }
    Some(name)
}

/// a function declared or defined at namespace or class scope: its name, the first and last line (0-based) of the
/// declarator up to its ; or {, the line of a definition's closing } (a declaration's: `last`), the enclosing
/// namespaces and classes
#[derive(Debug)]
pub(crate) struct Decl {
    pub name: String,
    pub first: usize,
    pub last: usize,
    pub end: usize,
    pub scope: Vec<String>,
}

#[derive(Clone, Copy, PartialEq)]
enum Scope {
    Ns,
    Class,
    Func,
    Other,
}

/// pieces of the line cut at ; { } and :, the cuts kept (Python's re.split with a group)
fn pieces(code: &str) -> Vec<&str> {
    let mut out = Vec::new();
    let mut start = 0;
    for (i, c) in code.char_indices() {
        if matches!(c, ';' | '{' | '}' | ':') {
            out.push(&code[start..i]);
            out.push(&code[i..i + 1]);
            start = i + 1;
        }
    }
    out.push(&code[start..]);
    out
}

pub(crate) fn declarations(lines: &[(String, String)]) -> Vec<Decl> {
    let mut out = Vec::new();
    // (a scope, its name, and for a function's body its Decl in out)
    let mut stack: Vec<(Scope, Option<String>, Option<usize>)> = Vec::new();
    let mut stmt = String::new();
    let mut first: Option<usize> = None;
    let mut cont = false; // (a preprocessor line continued)
    for (ln, (code, _)) in lines.iter().enumerate() {
        let s = code.trim();
        if cont || s.starts_with('#') {
            cont = s.ends_with('\\');
            continue;
        }
        for piece in pieces(code) {
            if piece == ";" || piece == "{" {
                let text = stmt.trim();
                let top = stack.last().map_or(Scope::Ns, |s| s.0);
                let (mut kind, mut name) = (Scope::Other, None);
                let cls = stack.last().filter(|s| s.0 == Scope::Class).and_then(|s| s.1.as_deref());
                if top == Scope::Ns || top == Scope::Class {
                    let f = if text.contains('(') { function_name(text, cls) } else { None };
                    if let Some(f) = f {
                        let scope = stack.iter().filter(|(k, n, _)| matches!(k, Scope::Ns | Scope::Class) && n.as_deref().is_some_and(|n| !n.is_empty()));
                        out.push(Decl { name: f, first: first.unwrap_or(ln), last: ln, end: ln, scope: scope.map(|(_, n, _)| n.clone().unwrap()).collect() });
                        kind = Scope::Func;
                    } else if piece == "{" {
                        let t = clean_decl(text);
                        if let Some(m) = re!(r"^(?:inline\s+)?namespace\s*([\w:]*)").captures(&t) {
                            (kind, name) = (Scope::Ns, Some(m[1].to_string()));
                        } else if t.starts_with("extern") {
                            kind = Scope::Ns;
                        } else if let Some(m) = re!(r"^(?:typedef\s+)?(?:struct|class|union)\s+(?:\w+\s+)*?([A-Za-z_]\w*)\s*(?:final\s*)?(?::|$)").captures(&t) {
                            (kind, name) = (Scope::Class, Some(m[1].to_string()));
                        }
                    }
                }
                if piece == "{" {
                    let body = (kind == Scope::Func).then(|| out.len() - 1);
                    stack.push((kind, name, body));
                }
                stmt.clear();
                first = None;
            } else if piece == "}" {
                if let Some((_, _, Some(d))) = stack.pop() {
                    out[d].end = ln;
                }
                stmt.clear();
                first = None;
            } else if piece == ":" && stack.last().is_some_and(|s| s.0 == Scope::Class) && matches!(stmt.trim(), "public" | "private" | "protected") {
                stmt.clear();
                first = None;
            } else if !piece.is_empty() {
                if first.is_none() && !piece.trim().is_empty() {
                    first = Some(ln);
                }
                stmt.push_str(piece);
            }
        }
        stmt.push(' ');
    }
    out
}

fn citations(re: &regex::Regex, comment: &str) -> Vec<String> {
    let t = comment.trim_start_matches(['/', '!', '<', ' ']).trim();
    re.captures(t).map_or_else(Vec::new, |c| re!(r"\s*,\s*").split(&c[1]).map(String::from).collect())
}

/// the citations a comment begins with
pub(crate) fn head_citations(comment: &str) -> Vec<String> {
    // (a comment that begins with citations: "f_x", "f_x, f_y", "(f_x)", "f_x: ...", "label (...)", "engine: empty (f_x)")
    citations(re!(concat!(r"^(?:engine:\s+[^()]*?\(\s*)?\(?\s*(", cite!(), r"(?:\s*,\s*", cite!(), r")*)\s*(?:$|[):;,.]|\s+[(\-=]|\s+\+)")), comment)
}

/// the citations in parentheses a comment ends with ("... (f_x)", "... (label, label)")
pub(crate) fn tail_citations(comment: &str) -> Vec<String> {
    citations(re!(concat!(r"\(\s*(", cite!(), r"(?:\s*,\s*", cite!(), r")*)\s*\)\.?\s*$")), comment)
}

fn bare(comment: &str) -> &str {
    comment.trim_start_matches(['/', '!', '<', ' ']).trim()
}

/// (name, line (1-based), cited) for each declaration a comment beside it cites
fn file_citations(lines: &[(String, String)]) -> Vec<(String, usize, Vec<String>)> {
    let mut out = Vec::new();
    let or = |a: Vec<String>, b: &dyn Fn() -> Vec<String>| if a.is_empty() { b() } else { a };
    for d in declarations(lines) {
        let mut cited = Vec::new();
        for ln in d.first..=d.last {
            let c = &lines[ln].1;
            cited.extend(or(head_citations(c), &|| tail_citations(c)));
        }
        // (the comment block just above: comment-only lines, and the comment of the declaration's first line when it
        // ends the block: "GUEST_REPLACE(label) /// ... (f_...)" over its declaration)
        let mut k = d.first as isize - 1;
        while k >= 0 && lines[k as usize].0.trim().is_empty() && !lines[k as usize].1.is_empty() {
            k -= 1;
        }
        let top = (k + 1) as usize;
        if top < d.first {
            let block: Vec<&str> = (top..d.first).map(|j| bare(&lines[j].1)).collect();
            let joined = block.iter().copied().chain([bare(&lines[d.first].1)]).collect::<Vec<_>>().join(" ");
            cited.extend(or(head_citations(block[0]), &|| or(tail_citations(block[0]), &|| tail_citations(&joined))));
        }
        let mut seen: Vec<String> = Vec::new();
        for c in cited {
            if !seen.contains(&c) {
                seen.push(c);
            }
        }
        if !seen.is_empty() {
            let mut name = d.scope.clone();
            name.push(d.name);
            out.push((name.join("::"), d.first + 1, seen));
        }
    }
    out
}

// -- the game's labels and image

/// the subsystem prefixes labels.txt's header lists ("# Prefixes: actor_, agl_, ...")
fn label_prefixes(text: &str) -> Vec<String> {
    let b = text.as_bytes();
    // (the block ends at the next line that is no comment, or a comment line of only "#")
    let ends_block = |p: usize| -> bool {
        if p != 0 && b[p - 1] != b'\n' {
            return false;
        }
        match b.get(p) {
            None => false,
            Some(b'#') => {
                let rest = &text[p + 1..];
                let ws = rest.len() - rest.trim_start().len();
                ws == rest.len() || rest[..ws].contains('\n')
            }
            Some(_) => true,
        }
    };
    for m in re!(r"(?m)^# Prefixes:").find_iter(text) {
        let mut p = m.end();
        loop {
            if ends_block(p) {
                let mut found: BTreeSet<String> = BTreeSet::new();
                for c in re!(r"\b([a-z][a-z0-9]*(?:_[a-z0-9]+)*)_[,.\s]").captures_iter(&text[m.end()..p]) {
                    found.insert(c[1].to_string());
                }
                return found.into_iter().collect();
            }
            if p >= text.len() {
                break;
            }
            p += text[p..].chars().next().unwrap().len_utf8();
        }
    }
    Vec::new()
}

/// labels.txt: (name, address) in the order of the names' first lines, a later line's address for a name twice
pub(crate) fn read_labels(repo: &Path) -> (Vec<(String, u64)>, HashMap<String, u64>) {
    let text = read_utf8(&repo.join(LABELS));
    let mut order: Vec<(String, u64)> = Vec::new();
    let mut at: HashMap<String, usize> = HashMap::new();
    for line in splitlines(&text) {
        let line = line.trim();
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        let mut f = line.split_whitespace();
        let (Some(a), Some(name)) = (f.next(), f.next()) else { crate::fail(format!("{LABELS}: {line:?}")) };
        let a = hex(a).unwrap_or_else(|| crate::fail(format!("{LABELS}: {line:?}")));
        match at.get(name) {
            Some(&k) => order[k].1 = a,
            None => {
                at.insert(name.to_string(), order.len());
                order.push((name.to_string(), a));
            }
        }
    }
    let map = order.iter().cloned().collect();
    (order, map)
}

fn main_checkout(repo: &Path) -> PathBuf {
    let out = std::process::Command::new("git").arg("-C").arg(repo).args(["rev-parse", "--git-common-dir"]).output();
    match out {
        Ok(o) if o.status.success() => {
            let common = String::from_utf8_lossy(&o.stdout).trim().to_string();
            let p = repo.join(common);
            let p = p.canonicalize().unwrap_or(p);
            p.parent().map_or_else(|| repo.to_path_buf(), Path::to_path_buf)
        }
        _ => repo.to_path_buf(),
    }
}

/// the tools/re export of the game (OUNCE_WORK, else the main checkout's work/), or None
pub(crate) fn export_dir(repo: &Path) -> Option<PathBuf> {
    let base = match std::env::var_os("OUNCE_WORK").filter(|w| !w.is_empty()) {
        Some(w) => PathBuf::from(w),
        None => main_checkout(repo).join("work"),
    };
    let d = base.join("re/oot/export");
    (d.join("funcs.bin").exists() && d.join("image.bin").exists()).then_some(d)
}

/// the function entries of the export's funcs.bin (a count, then the addresses: u64 each)
pub(crate) fn function_entries(export: &Path) -> HashSet<u64> {
    let path = export.join("funcs.bin");
    let data = std::fs::read(&path).unwrap_or_else(|e| crate::fail(format!("{}: {e}", path.display())));
    let word = |k: usize| data.get(8 * k..8 * k + 8).map(|w| u64::from_le_bytes(w.try_into().unwrap()));
    let n = word(0).unwrap_or(0) as usize;
    (1..=n).map_while(word).collect()
}

// -- the map

/// a row: address, label, how (sorted, joined by +), symbol, file
type Row = [String; 5];

/// (rows, problems): rows sorted; problems: (file:line, message). One row per game function and libs symbol (an
/// overload's declarations share it); the file is the first that declares it (a header before its source), without a
/// line, so an edit elsewhere in it leaves the map alone
pub(crate) fn harvest(repo: &Path) -> (Vec<Row>, Vec<(String, String)>) {
    let (order, labels) = read_labels(repo);
    let prefixes = label_prefixes(&read_utf8(&repo.join(LABELS)));
    let prefix_re = regex::Regex::new(&format!("^(?:{})_", prefixes.iter().map(|p| regex::escape(p)).collect::<Vec<_>>().join("|"))).unwrap();
    let mut by_addr: HashMap<u64, &str> = HashMap::new();
    for (n, a) in &order {
        by_addr.insert(*a, n);
    }
    // (address, symbol) -> (label, hows, file)
    let mut rows: HashMap<(u64, String), (String, Vec<String>, String)> = HashMap::new();
    let mut problems = Vec::new();
    let mut add = |addr: u64, label: Option<&str>, how: &str, symbol: String, place: String| {
        let r = rows.entry((addr, symbol)).or_insert_with(|| (label.filter(|l| !l.is_empty()).unwrap_or_else(|| by_addr.get(&addr).copied().unwrap_or("-")).to_string(), vec![], place));
        if !r.1.iter().any(|h| h == how) {
            r.1.push(how.to_string());
        }
    };

    let inventory = repo.join(BOUNDARY);
    if inventory.exists() {
        let text = read_utf8(&inventory);
        for line in splitlines(&text) {
            let cols: Vec<&str> = line.split('\t').collect();
            if cols.len() != 9 || !matches!(cols[0], "replace" | "hook" | "virtual_default") {
                continue;
            }
            let addr = hex(cols[2]).unwrap_or_else(|| crate::fail(format!("{BOUNDARY}: {line:?}")));
            let (path, ln) = cols[8].rsplit_once(':').unwrap_or((cols[8], ""));
            if cols[0] == "virtual_default" {
                // (the port is the member GUEST_VIRTUAL_DEFAULT names, of the same class)
                let src = read_utf8(&repo.join(path));
                let text = ln.parse::<usize>().ok().and_then(|n| splitlines(&src).get(n.wrapping_sub(1)).map(|s| s.to_string())).unwrap_or_default();
                let m = re!(r"GUEST_VIRTUAL_DEFAULT\(\s*\w+\s*,\s*(\w+)\s*,\s*(\w+)\s*\)").captures(&text);
                match m {
                    Some(m) if &m[1] == cols[1] => {
                        let class = cols[6].rsplit_once("::").map_or(cols[6], |(c, _)| c);
                        add(addr, Some(cols[1]), "default", format!("{class}::{}", &m[2]), path.to_string());
                    }
                    _ => problems.push((cols[8].to_string(), format!("[ports] the inventory's default {} is not on this line", cols[1]))),
                }
            } else {
                add(addr, Some(cols[1]), cols[0], cols[6].to_string(), path.to_string());
            }
        }
    }

    for d in DIRS {
        for p in walk(&repo.join(d), &SUFFIXES) {
            let rel = rel(&p, repo);
            let lines = split_lines(&read_lossy(&p));
            for (symbol, ln, cited) in file_citations(&lines) {
                for c in cited {
                    if let Some(a) = c.strip_prefix("f_") {
                        add(u64::from_str_radix(a, 16).unwrap(), None, "citation", symbol.clone(), rel.clone());
                    } else if let Some(&a) = labels.get(&c) {
                        add(a, Some(&c), "citation", symbol.clone(), rel.clone());
                    } else if prefix_re.is_match(&c) {
                        problems.push((format!("{rel}:{ln}"), format!("[ports-label] {c} cited beside {symbol}: no label of {LABELS}")));
                    }
                }
            }
        }
    }
    let mut out: Vec<Row> = rows
        .into_iter()
        .map(|((a, s), (l, mut h, w))| {
            h.sort();
            [format!("{a:08x}"), l, h.join("+"), s, w]
        })
        .collect();
    out.sort_by(|a, b| (&a[0], &a[3]).cmp(&(&b[0], &b[3])));
    (out, problems)
}

/// (file:line, address) of every f_<address> in libs' and hrhost's sources, comments and code alike
fn cited_addresses(repo: &Path) -> Vec<(String, u64)> {
    let mut out = Vec::new();
    for d in DIRS {
        for p in walk(&repo.join(d), &SUFFIXES) {
            let rel = rel(&p, repo);
            let text = read_lossy(&p);
            for (k, line) in splitlines(&text).into_iter().enumerate() {
                for m in re!(r"\bf_[0-9a-fA-F]{8}\b").find_iter(line) {
                    out.push((format!("{rel}:{}", k + 1), u64::from_str_radix(&m.as_str()[2..], 16).unwrap()));
                }
            }
        }
    }
    out
}

pub(crate) fn render(rows: &[Row]) -> String {
    let mut s = format!("{HEADER}{}\n", COLUMNS.join("\t"));
    for r in rows {
        s.push_str(&r.join("\t"));
        s.push('\n');
    }
    s
}

/// ports.tsv rewritten when it changed, and how many ports it holds
pub fn write(repo: &Path) {
    let (rows, _) = harvest(repo);
    let path = repo.join(PORTS);
    let text = render(&rows);
    if std::fs::read_to_string(&path).ok().as_deref() != Some(text.as_str()) {
        std::fs::write(&path, &text).unwrap_or_else(|e| crate::fail(format!("{}: {e}", path.display())));
        println!("written: {PORTS}");
    }
    let mut hows: std::collections::BTreeMap<&str, usize> = Default::default();
    for r in &rows {
        for h in r[2].split('+') {
            *hows.entry(h).or_insert(0) += 1;
        }
    }
    let functions: HashSet<&String> = rows.iter().map(|r| &r[0]).collect();
    println!(
        "{} ports of {} game functions: {}",
        rows.len(),
        functions.len(),
        hows.iter().map(|(h, n)| format!("{h} {n}")).collect::<Vec<_>>().join(", ")
    );
    if export_dir(repo).is_none() {
        println!("the game's image is not at hand (work/re/oot/export): f_<address> citations not checked");
    }
}

/// The lint's errors: ports.tsv stale, a cited label that labels.txt lacks, and with the game's image (export: the
/// tools/re export folder; by default found as export_dir finds it) an f_<address> that names no function entry
pub fn check(repo: &Path, export: Option<&Path>) -> Vec<String> {
    let (rows, problems) = harvest(repo);
    let mut errors: Vec<String> = problems.into_iter().map(|(w, m)| format!("{w}: {m}")).collect();
    let path = repo.join(PORTS);
    if !path.exists() || read_utf8(&path) != render(&rows) {
        errors.push(format!("{PORTS}: [ports-stale] not what the sources and {BOUNDARY} give: ounce lint --write-ports (committed with the change)"));
    }
    let export = export.map(Path::to_path_buf).or_else(|| export_dir(repo));
    if let Some(export) = export {
        let entries = function_entries(&export);
        for (place, a) in cited_addresses(repo) {
            if !entries.contains(&a) {
                errors.push(format!(
                    "{place}: [ports-entry] f_{a:08x} is no function entry of the game (an address in a function names the function; data is g_<address>)"
                ));
            }
        }
        for r in &rows {
            if !entries.contains(&u64::from_str_radix(&r[0], 16).unwrap()) {
                errors.push(format!("{}: [ports-entry] {} ports {} at f_{}: no function entry of the game", r[4], r[3], r[1], r[0]));
            }
        }
    }
    errors
}

/// The small checkouts and images the tests of ports.rs and vtables.rs make.
#[cfg(test)]
pub(crate) mod fixture {
    use crate::lint::TempDir;
    use std::collections::BTreeMap;
    use std::path::Path;

    pub const LABELS_TXT: &str = "# labels
# Prefixes: actor_, job_, vfx_,
#   world_.

80001000 heap_alloc_ptr        # the allocator
80001100 vfx_thing_construct   # a constructor
80002000 job_queue_push        # pushes
80002100 job_lock_own          # the default
80002200 vfx_draw_list_add     # adds
";
    pub const BOUNDARY_TSV: &str = "# inventory\nkind\tlabel\taddress\tresult\tregisters\tstack\tsymbol\tsignature\tdeclared\n\
replace\tjob_queue_push\t0x80002000\tw0\tx0,x1\t0\tengine::JobQueue::Push\tbool(const void *)\tlibs/include/engine/q.h:7\n\
virtual_default\tjob_lock_own\t0x80002100\tnone\tx0\t0\tengine::JobQueue::Lock\tvoid()\tlibs/include/engine/q.h:8\n";
    pub const Q_H: &str = r#"#pragma once
namespace engine {
struct JobQueue {
    int count = 0;   // f_80009999: not beside a function
    /// Pushes the job; false when it is
    GUEST_REPLACE(job_queue_push) /// queued already (f_80002000)
    bool Push(const void* p);
    GUEST_VIRTUAL_DEFAULT(0x20, job_lock_own, LockOwn) void Lock();
    void LockOwn();   // job_lock_own
    void Add(int x);  // vfx_draw_list_add
    void Wake(int index,
              int except);   // f_80002200, f_80002300
    /// f_80001100: makes it
    JobQueue();
    /// The thing it adds (vfx_missing_label)
    void Missing();
    void Part();      // vfx_draw_list_add's: a part only
};
}  // namespace engine
"#;
    pub const Q_CPP: &str = r#"#include "engine/q.h"
namespace engine {
namespace {
// "f_80002400 in a string" is no citation
void Helper() {}   // (f_80002500)
}
void JobQueue::Add(int x) {   // f_80002200
    Push(nullptr);   // f_80002000: a call, no port
}
}
"#;

    pub fn make_repo(header: &str) -> TempDir {
        let t = TempDir::new("repo");
        t.put("games/oot/labels.txt", LABELS_TXT);
        t.put("games/oot/boundary.tsv", BOUNDARY_TSV);
        t.put("games/oot/vtables.txt", "# vtables\n80003010 vt_a  # A\n80003030 vt_b\n");
        t.put("libs/include/engine/q.h", header);
        t.put("libs/src/engine/q.cpp", Q_CPP);
        std::fs::create_dir_all(t.0.join("hrhost")).unwrap();
        t
    }

    /// a tools/re export: words {address: u64} (code as u32 words below the code's end), function entries
    pub fn make_export(words: &BTreeMap<u64, u64>, entries: &[u64]) -> TempDir {
        let t = TempDir::new("export");
        let (base, end, code) = (0x80000000u64, 0x80004000u64, (0x80001000u64, 0x80002000u64));
        let mut mem = vec![0u8; (end - base) as usize];
        for (&a, &w) in words {
            let o = (a - base) as usize;
            if w < 1 << 32 && a < code.1 {
                mem[o..o + 4].copy_from_slice(&(w as u32).to_le_bytes());
            } else {
                mem[o..o + 8].copy_from_slice(&w.to_le_bytes());
            }
        }
        t.put("image.bin", &mem);
        t.put("meta.tsv", format!("base\t{base:#x}\nend\t{end:#x}\nmodule\tmain\t{base:#x}\t{end:#x}\t{:#x}\t{:#x}\n", code.0, code.1));
        t.put("names.tsv", "");
        let mut e = entries.to_vec();
        e.sort();
        let mut funcs = (e.len() as u64).to_le_bytes().to_vec();
        for a in e {
            funcs.extend(a.to_le_bytes());
        }
        t.put("funcs.bin", funcs);
        t
    }

    pub fn put(repo: &Path, rel: &str, text: &str) {
        std::fs::write(repo.join(rel), text).unwrap();
    }
}

#[cfg(test)]
mod tests {
    use super::fixture::*;
    use super::*;

    #[test]
    fn split_lines_of_code_and_comments() {
        let lines = split_lines("int a; // one\nchar* s = \"// no\"; /* two\nthree */ int b;\n");
        assert_eq!(lines[0], ("int a; ".to_string(), "one".to_string()));
        assert_eq!(lines[1].1, "two");
        assert!(!lines[1].0.contains("no"));
        assert_eq!(lines[2], ("  int b;".to_string(), "three".to_string()));
    }

    #[test]
    fn declarations_found() {
        let decls = declarations(&split_lines(Q_H));
        let names: BTreeSet<&str> = decls.iter().map(|d| d.name.as_str()).collect();
        assert_eq!(names, BTreeSet::from(["Push", "Lock", "LockOwn", "Add", "Wake", "JobQueue", "Missing", "Part"]));
        let by = |n: &str| decls.iter().find(|d| d.name == n).unwrap();
        assert_eq!(by("Push").scope, ["engine", "JobQueue"]);
        assert_eq!((by("Wake").first, by("Wake").last), (10, 11));
        // (a call in a body is no declaration)
        let names: Vec<String> = declarations(&split_lines(Q_CPP)).into_iter().map(|d| d.name).collect();
        assert_eq!(names, ["Helper", "JobQueue::Add"]);
    }

    #[test]
    fn citations_found() {
        assert_eq!(head_citations("/ f_80001100: makes it"), ["f_80001100"]);
        assert_eq!(head_citations("f_80002200, f_80002300"), ["f_80002200", "f_80002300"]);
        assert_eq!(head_citations("engine: empty (f_80c97390)"), ["f_80c97390"]);
        assert!(head_citations("vfx_draw_list_add's: a part only").is_empty());
        assert_eq!(tail_citations("The holder's job ends (frame_list_end_submit)"), ["frame_list_end_submit"]);
        assert!(tail_citations("as f_80001100 does it").is_empty());
    }

    #[test]
    fn prefixes_of_labels() {
        assert_eq!(label_prefixes(LABELS_TXT), ["actor", "job", "vfx", "world"]);
        assert_eq!(label_prefixes("# Prefixes: a_, b_c_\n#\n# not_ this_\n"), ["a", "b_c"]);
        assert!(label_prefixes("# Prefixes: a_, b_").is_empty());
    }

    #[test]
    fn harvested() {
        let repo = make_repo(Q_H);
        let (rows, problems) = harvest(&repo.0);
        let got: BTreeSet<(&str, &str, &str)> = rows.iter().map(|r| (r[0].as_str(), r[2].as_str(), r[3].as_str())).collect();
        assert_eq!(
            got,
            BTreeSet::from([
                ("80002000", "citation+replace", "engine::JobQueue::Push"),
                ("80002100", "citation+default", "engine::JobQueue::LockOwn"),
                ("80002200", "citation", "engine::JobQueue::Add"),
                ("80002200", "citation", "engine::JobQueue::Wake"),
                ("80002300", "citation", "engine::JobQueue::Wake"),
                ("80001100", "citation", "engine::JobQueue::JobQueue"),
                ("80002500", "citation", "engine::Helper"),
            ])
        );
        let files: BTreeSet<&str> = rows.iter().filter(|r| r[3] == "engine::JobQueue::Add").map(|r| r[4].as_str()).collect();
        assert_eq!(files, BTreeSet::from(["libs/include/engine/q.h"]));
        let msgs: Vec<&str> = problems.iter().map(|(_, m)| m.as_str()).collect();
        assert_eq!(msgs, ["[ports-label] vfx_missing_label cited beside engine::JobQueue::Missing: no label of games/oot/labels.txt"]);
    }

    #[test]
    fn checked() {
        let repo = make_repo(Q_H);
        let r = &repo.0;
        let export = make_export(&Default::default(), &[0x80001000, 0x80001100, 0x80002000, 0x80002100, 0x80002200, 0x80002300, 0x80002500]);
        let errors = check(r, Some(&export.0));
        assert!(errors.iter().any(|e| e.contains("[ports-stale]")), "{errors:?}");
        // (the cited address of a field, no function's entry; a label that labels.txt lacks)
        assert!(errors.iter().any(|e| e.contains("q.h:4: [ports-entry] f_80009999")), "{errors:?}");
        assert!(errors.iter().any(|e| e.contains("q.cpp:4: [ports-entry] f_80002400")), "{errors:?}");
        assert!(errors.iter().any(|e| e.contains("[ports-label] vfx_missing_label")), "{errors:?}");
        let (rows, _) = harvest(r);
        put(r, PORTS, &render(&rows));
        let fixed = Q_H.replace("f_80009999", "g_80009999").replace(" (vfx_missing_label)", "");
        put(r, "libs/include/engine/q.h", &fixed);
        put(r, "libs/src/engine/q.cpp", &Q_CPP.replace("f_80002400", "g_80002400"));
        assert_eq!(check(r, Some(&export.0)), Vec::<String>::new());
        // (a citation more: the map is stale)
        put(r, "libs/include/engine/q.h", &fixed.replace("void Missing();", "void Missing();   // f_80001000"));
        let kinds: Vec<String> = check(r, Some(&export.0)).iter().map(|e| e.split(": ").nth(1).unwrap().split(']').next().unwrap().to_string()).collect();
        assert_eq!(kinds, ["[ports-stale"]);
    }
}

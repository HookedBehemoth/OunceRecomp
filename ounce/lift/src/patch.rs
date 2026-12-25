//! The host's patch declarations, read from its C and C++ source (runtime/patch.h says how each is written): a token scanner of
//! a fixed grammar (comments, literals, line continuations, nested parentheses; no C parser), the declarations' grammar
//! and cross-checks, each error with file:line exactly as the Python side words it; the rows they make (probes.Value,
//! probes.At) resolved to their functions over the plan with the lift's checks (probes.resolve, errors); the HLE'd
//! functions' declared effects (host_effects); the PATCH_FUNCs against the plan (check_funcs).

use crate::export::{GuestCalls, HleFact, MetaAt, MetaValue, PatchDecl, RowEffect};
use std::collections::{BTreeMap, BTreeSet, HashMap, HashSet};
use std::path::Path;

pub const KINDS: [&str; 18] = [
    "PATCH_AT", "PATCH_AT_SITE", "PATCH_FUNC", "PATCH_FUNC_SYM", "HLE", "NV", "HLE_EFFECTS", "PATCH_ANSWER", "SVC", "PATCH_WORD", "PATCH_NOP",
    "PATCH_SKIP", "IMAGE_DATA", "IMAGE_ALIAS", "IMAGE_FN", "GUEST_FN", "GUEST_FN_PTR", "PATCH_REDIRECT",
];
/// the kinds of the image header (Game::image_symbols): no record in the objects (a header's declaration is in every
/// file that includes it); the link checks them (each names a symbol the lift defines)
pub const HEADER_KINDS: [&str; 3] = ["IMAGE_DATA", "IMAGE_ALIAS", "IMAGE_FN"];

/// (file, line) of a declaration
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Where(pub String, pub u32);

pub type Res<T> = Result<T, String>;

pub fn fail<T>(w: &Where, msg: impl AsRef<str>) -> Res<T> {
    Err(format!("patch declarations: {}:{}: {}", w.0, w.1, msg.as_ref()))
}

// ---- tokens

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum TK {
    Id,
    Num,
    Str,
    Chr,
    P,
    Pp,
}

#[derive(Clone, Debug)]
pub struct Tok {
    pub kind: TK,
    pub text: String,
    pub line: u32,
}

const PUNCT3: [&str; 3] = ["<<=", ">>=", "..."];
const PUNCT2: [&str; 20] = ["->", "++", "--", "<<", ">>", "<=", ">=", "==", "!=", "&&", "||", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "##"];

fn starts(t: &[char], i: usize, s: &str) -> bool {
    (i..).zip(s.chars()).all(|(k, c)| t.get(k) == Some(&c))
}

fn find(t: &[char], from: usize, s: &str) -> Option<usize> {
    (from..t.len()).find(|&k| starts(t, k, s))
}

/// patch_scan.tokens: comments and line continuations go; a directive is one "pp" token
pub fn tokens(text: &str, path: &str) -> Res<Vec<Tok>> {
    let t: Vec<char> = text.chars().collect();
    let n = t.len();
    let mut out = Vec::new();
    let (mut i, mut line, mut bol) = (0usize, 1u32, true);
    let splice = |mut j: usize, line: &mut u32| {
        while starts(&t, j, "\\\n") {
            j += 2;
            *line += 1;
        }
        j
    };
    while i < n {
        i = splice(i, &mut line);
        if i >= n {
            break;
        }
        let c = t[i];
        if c == '\n' {
            line += 1;
            bol = true;
            i += 1;
            continue;
        }
        if matches!(c, ' ' | '\t' | '\r' | '\u{c}' | '\u{b}') {
            i += 1;
            continue;
        }
        if starts(&t, i, "//") {
            while i < n && t[i] != '\n' {
                i = if t[i] != '\\' {
                    splice(i + 1, &mut line)
                } else if starts(&t, i, "\\\n") {
                    splice(i, &mut line)
                } else {
                    i + 1
                };
            }
            continue;
        }
        if starts(&t, i, "/*") {
            let j = match find(&t, i + 2, "*/") {
                Some(j) => j,
                None => return fail(&Where(path.into(), line), "a comment that does not end"),
            };
            line += t[i..j].iter().filter(|&&c| c == '\n').count() as u32;
            i = j + 2;
            continue;
        }
        let start = line;
        if c == '#' && bol {
            let mut buf = String::new();
            i += 1;
            while i < n && t[i] != '\n' {
                if starts(&t, i, "\\\n") {
                    i = splice(i, &mut line);
                    buf.push(' ');
                    continue;
                }
                if starts(&t, i, "/*") {
                    let j = match find(&t, i + 2, "*/") {
                        Some(j) => j,
                        None => return fail(&Where(path.into(), line), "a comment that does not end"),
                    };
                    line += t[i..j].iter().filter(|&&c| c == '\n').count() as u32;
                    i = j + 2;
                    buf.push(' ');
                    continue;
                }
                if starts(&t, i, "//") {
                    while i < n && t[i] != '\n' {
                        i += 1;
                    }
                    break;
                }
                buf.push(t[i]);
                i += 1;
            }
            out.push(Tok { kind: TK::Pp, text: buf.trim().to_string(), line: start });
            bol = false;
            continue;
        }
        // (a C++ raw string, R"<delimiter>(...)<delimiter>", the encoding's prefix before it or none)
        if let Some(k) = ["R\"", "LR\"", "uR\"", "UR\"", "u8R\""].iter().find(|q| starts(&t, i, q)).map(|q| i + q.len()) {
            let open = (k..n.min(k + 17)).find(|&k| t[k] == '(');
            let end = open.and_then(|o| {
                let close: String = std::iter::once(')').chain(t[k..o].iter().copied()).chain(['"']).collect();
                find(&t, o + 1, &close).map(|e| e + close.chars().count())
            });
            let Some(end) = end else { return fail(&Where(path.into(), start), "a raw string that does not end") };
            line += t[i..end].iter().filter(|&&c| c == '\n').count() as u32;
            out.push(Tok { kind: TK::Str, text: t[i..end].iter().collect(), line: start });
            i = end;
        } else if c == '"' || c == '\'' {
            let mut j = i + 1;
            loop {
                if j >= n || t[j] == '\n' {
                    return fail(&Where(path.into(), start), "a literal that does not end");
                }
                if t[j] == '\\' {
                    j += 2;
                    continue;
                }
                if t[j] == c {
                    break;
                }
                j += 1;
            }
            out.push(Tok { kind: if c == '"' { TK::Str } else { TK::Chr }, text: t[i..j + 1].iter().collect(), line: start });
            i = j + 1;
        } else if c.is_ascii_alphabetic() || c == '_' {
            let mut j = i;
            while j < n && (t[j].is_ascii_alphanumeric() || t[j] == '_') {
                j += 1;
            }
            out.push(Tok { kind: TK::Id, text: t[i..j].iter().collect(), line: start });
            i = j;
        } else if c.is_ascii_digit() || (c == '.' && i + 1 < n && t[i + 1].is_ascii_digit()) {
            let mut j = i;
            // (a digit separator, 1'000, is the number's)
            let digit = |c: char| c.is_ascii_alphanumeric() || c == '_';
            while j < n && (digit(t[j]) || t[j] == '.' || (t[j] == '\'' && t.get(j + 1).is_some_and(|&c| digit(c))) || ((t[j] == '+' || t[j] == '-') && matches!(t[j - 1], 'e' | 'E' | 'p' | 'P'))) {
                j += 1;
            }
            out.push(Tok { kind: TK::Num, text: t[i..j].iter().collect(), line: start });
            i = j;
        } else {
            let p = PUNCT3.iter().chain(PUNCT2.iter()).find(|q| starts(&t, i, q)).map(|q| q.to_string()).unwrap_or_else(|| c.to_string());
            i += p.chars().count();
            out.push(Tok { kind: TK::P, text: p, line: start });
        }
        bol = false;
    }
    Ok(out)
}

// ---- declarations

#[derive(Clone, Debug)]
pub struct Decl {
    pub kind: &'static str,
    pub args: Vec<Vec<Tok>>,
    pub at: Where,
}

fn words(s: &str) -> Vec<String> {
    let mut w = Vec::new();
    let mut cur = String::new();
    for c in s.chars() {
        if c.is_ascii_alphanumeric() || c == '_' {
            cur.push(c);
        } else if !cur.is_empty() {
            w.push(std::mem::take(&mut cur));
        }
    }
    if !cur.is_empty() {
        w.push(cur);
    }
    w
}

/// whether the brace at `at` opens a C++ namespace or an extern "C" block: what stands in one stands at file scope
fn opens_a_scope(toks: &[Tok], at: usize) -> bool {
    let before = &toks[..at];
    if let [.., e, c] = before {
        if e.text == "extern" && c.kind == TK::Str {
            return true;
        }
    }
    let name = before.iter().rev().take_while(|t| (t.kind == TK::Id && t.text != "namespace") || t.text == ":").count();
    before.len() > name && before[before.len() - name - 1].text == "namespace"
}

/// patch_scan.declarations: one file's
pub fn declarations(text: &str, path: &str) -> Res<Vec<Decl>> {
    let toks = tokens(text, path)?;
    let (mut out, mut depth, mut cond) = (Vec::new(), 0i64, Vec::<u32>::new());
    let mut scopes: Vec<i64> = Vec::new(); // (the depths at which the open namespaces and extern "C" blocks end)
    let mut i = 0;
    while i < toks.len() {
        let tk = &toks[i];
        match tk.kind {
            TK::Pp => {
                let word = tk.text.split_whitespace().next().unwrap_or("");
                if matches!(word, "if" | "ifdef" | "ifndef") {
                    cond.push(tk.line);
                } else if word == "endif" {
                    if cond.pop().is_none() {
                        return fail(&Where(path.into(), tk.line), "#endif without #if");
                    }
                } else if word == "define" {
                    let w = words(&tk.text);
                    if w.len() > 2 && !KINDS.contains(&w[1].as_str()) && w[2..].iter().any(|x| KINDS.contains(&x.as_str())) {
                        return fail(&Where(path.into(), tk.line), format!("a declaration made by another macro (#define {})", w[1]));
                    }
                }
                i += 1;
                continue;
            }
            TK::P => {
                match tk.text.as_str() {
                    "{" if opens_a_scope(&toks, i) => scopes.push(depth),
                    "{" => depth += 1,
                    "}" if scopes.last() == Some(&depth) => {
                        scopes.pop();
                    }
                    "}" => depth -= 1,
                    _ => {}
                }
                i += 1;
                continue;
            }
            TK::Id if KINDS.contains(&tk.text.as_str()) => {
                let kind = *KINDS.iter().find(|k| **k == tk.text).unwrap();
                let at = Where(path.into(), tk.line);
                if depth != 0 {
                    return fail(&at, format!("{kind} inside a function or an initializer: declarations stand at file scope"));
                }
                if let Some(c) = cond.last() {
                    return fail(&at, format!("{kind} inside conditional compilation (#if at line {c})"));
                }
                if i + 1 >= toks.len() || toks[i + 1].text != "(" {
                    return fail(&at, format!("{kind} without its arguments"));
                }
                let (mut args, mut cur, mut par, mut j) = (Vec::new(), Vec::new(), 0i64, i + 2);
                loop {
                    if j >= toks.len() {
                        return fail(&at, format!("{kind}'s arguments do not end"));
                    }
                    let t = &toks[j];
                    if t.kind == TK::Pp {
                        return fail(&at, format!("a directive inside {kind}'s arguments"));
                    }
                    if t.text == "(" {
                        par += 1;
                    } else if t.text == ")" {
                        if par == 0 {
                            break;
                        }
                        par -= 1;
                    }
                    if t.text == "," && par == 0 {
                        args.push(std::mem::take(&mut cur));
                    } else {
                        cur.push(t.clone());
                    }
                    j += 1;
                }
                if !cur.is_empty() || !args.is_empty() {
                    args.push(cur);
                }
                out.push(Decl { kind, args, at });
                i = j + 1;
                continue;
            }
            _ => {}
        }
        i += 1;
    }
    if let Some(c) = cond.last() {
        return fail(&Where(path.into(), *c), "#if without #endif");
    }
    Ok(out)
}

// ---- the grammar

fn joined(arg: &[Tok]) -> String {
    arg.iter().map(|t| t.text.as_str()).collect::<Vec<_>>().join(" ")
}

/// Python's int(text.rstrip("uUlL"), 0)
fn py_int(s: &str) -> Option<i128> {
    let s = s.trim_end_matches(['u', 'U', 'l', 'L']);
    let (radix, body) = match s.get(..2).map(|p| p.to_ascii_lowercase()) {
        Some(p) if p == "0x" => (16, &s[2..]),
        Some(p) if p == "0o" => (8, &s[2..]),
        Some(p) if p == "0b" => (2, &s[2..]),
        _ => (10, s),
    };
    let body = body.strip_prefix('_').filter(|_| radix != 10).unwrap_or(body);
    if body.is_empty() || body.starts_with('_') || body.ends_with('_') || body.contains("__") {
        return None;
    }
    let digits: String = body.chars().filter(|&c| c != '_').collect();
    if radix == 10 && digits.len() > 1 && digits.starts_with('0') && digits.chars().any(|c| c != '0') {
        return None;
    }
    i128::from_str_radix(&digits, radix).ok()
}

fn num(arg: &[Tok], at: &Where, what: &str) -> Res<i128> {
    if arg.len() != 1 || arg[0].kind != TK::Num {
        return fail(at, format!("{what}: a number, not {}", py_repr(&joined(arg))));
    }
    match py_int(&arg[0].text) {
        Some(v) => Ok(v),
        None => fail(at, format!("{what}: not a number: {}", arg[0].text)),
    }
}

/// Python's repr of a str (the error messages' %r)
fn py_repr(s: &str) -> String {
    let q = if s.contains('\'') && !s.contains('"') { '"' } else { '\'' };
    let mut o = String::new();
    o.push(q);
    for c in s.chars() {
        match c {
            '\\' => o.push_str("\\\\"),
            '\n' => o.push_str("\\n"),
            '\t' => o.push_str("\\t"),
            '\r' => o.push_str("\\r"),
            c if c == q => {
                o.push('\\');
                o.push(c);
            }
            c => o.push(c),
        }
    }
    o.push(q);
    o
}

/// the arguments of `name(...)` written as one argument, or None
fn call<'a>(arg: &'a [Tok], name: &str) -> Option<Vec<Vec<&'a Tok>>> {
    if arg.len() < 3 || arg[0].text != name || arg[1].text != "(" || arg[arg.len() - 1].text != ")" {
        return None;
    }
    let (mut inner, mut cur, mut par) = (Vec::new(), Vec::new(), 0i64);
    for t in &arg[2..arg.len() - 1] {
        if t.text == "(" {
            par += 1;
        } else if t.text == ")" {
            par -= 1;
        }
        if t.text == "," && par == 0 {
            inner.push(std::mem::take(&mut cur));
        } else {
            cur.push(t);
        }
    }
    inner.push(cur);
    Some(inner)
}

fn owned(a: &[&Tok]) -> Vec<Tok> {
    a.iter().map(|t| (*t).clone()).collect()
}

fn ident(arg: &[Tok], at: &Where, what: &str) -> Res<String> {
    if arg.len() != 1 || arg[0].kind != TK::Id {
        return fail(at, format!("{what}: a name, not {}", py_repr(&joined(arg))));
    }
    Ok(arg[0].text.clone())
}

/// a C identifier, a quoted linker symbol ("_ZN..." / "?..."), or a C++ qualified name (`ns::name`, Itanium-mangled)
fn image_symbol(arg: &[Tok], at: &Where, what: &str) -> Res<String> {
    if arg.len() == 1 && arg[0].kind == TK::Id {
        return Ok(arg[0].text.clone());
    }
    if arg.len() == 1 && arg[0].kind == TK::Str {
        let s = &arg[0].text;
        let inner = &s[1..s.len() - 1];
        if inner.is_empty() || inner.bytes().any(|b| b <= b' ' || b == b'\\' || b == b'"') {
            return fail(at, format!("{what}: invalid symbol string {}", py_repr(&joined(arg))));
        }
        return Ok(inner.to_string());
    }
    if arg.len() >= 4
        && arg.len() % 3 == 1
        && (0..arg.len()).all(|i| if i % 3 == 0 { arg[i].kind == TK::Id } else { arg[i].kind == TK::P && arg[i].text == ":" })
    {
        use std::fmt::Write;
        let mut mangled = String::from("_ZN");
        for i in (0..arg.len()).step_by(3) {
            let part = &arg[i].text;
            write!(mangled, "{}{part}", part.len()).unwrap();
        }
        mangled.push('E');
        return Ok(mangled);
    }
    fail(at, format!("{what}: a name or C++ symbol, not {}", py_repr(&joined(arg))))
}

fn reg_in(r: &str, prefix: char, n: u32) -> bool {
    let mut c = r.chars();
    c.next() == Some(prefix) && {
        let d = c.as_str();
        !d.is_empty() && d.chars().all(|x| x.is_ascii_digit()) && (d == "0" || !d.starts_with('0')) && d.parse::<u32>().is_ok_and(|v| v < n)
    }
}
fn is_x(r: &str) -> bool {
    reg_in(r, 'x', 31)
}
fn is_w(r: &str) -> bool {
    reg_in(r, 'w', 31)
}
fn is_s(r: &str) -> bool {
    reg_in(r, 's', 32)
}
fn is_q(r: &str) -> bool {
    reg_in(r, 'q', 32)
}
fn is_v(r: &str) -> bool {
    reg_in(r, 'v', 32)
}

#[derive(Clone, Debug, PartialEq)]
pub enum Guest {
    Computed,
    List(Vec<u64>),
}

#[derive(Clone, Debug, PartialEq)]
pub enum Operand {
    Arg(String),
    Guest(Guest),
    Io(Vec<String>),
}

/// patch_scan.operand
fn operand(arg: &[Tok], at: &Where) -> Res<Operand> {
    if let Some(inner) = call(arg, "as") {
        if inner.len() != 2 {
            return fail(at, "as(<operand>, name)");
        }
        ident(&owned(&inner[1]), at, "as's name")?;
        let o = operand(&owned(&inner[0]), at)?;
        if !matches!(o, Operand::Arg(_)) {
            return fail(at, format!("as() names a value operand, not {}", match o {
                Operand::Guest(_) => "guest",
                _ => "io",
            }));
        }
        return Ok(o);
    }
    if let Some(inner) = call(arg, "ld") {
        if inner.len() != 2 {
            return fail(at, "ld(xN or sp, K)");
        }
        let base = ident(&owned(&inner[0]), at, "ld's base")?;
        if !is_x(&base) && base != "sp" {
            return fail(at, format!("ld's base: xN or sp, not {base}"));
        }
        let off = if inner[1].len() == 1 { inner[1][0].text.clone() } else { num(&owned(&inner[1]), at, "ld's offset")?.to_string() };
        return Ok(Operand::Arg(format!("[{base}+{off}]")));
    }
    if let Some(inner) = call(arg, "add") {
        if inner.len() != 2 {
            return fail(at, "add(xN, K)");
        }
        let base = ident(&owned(&inner[0]), at, "add's base")?;
        if !is_x(&base) {
            return fail(at, format!("add's base: xN, not {base}"));
        }
        return Ok(Operand::Arg(format!("{base}+{}", num(&owned(&inner[1]), at, "add's offset")?)));
    }
    if let Some(inner) = call(arg, "k") {
        if inner.len() != 1 {
            return fail(at, "k(K)");
        }
        num(&owned(&inner[0]), at, "k's value")?;
        return Ok(Operand::Arg(format!("#{}", inner[0][0].text)));
    }
    if let Some(inner) = call(arg, "guest") {
        if inner.len() == 1 && inner[0].len() == 1 && inner[0][0].text == "computed" {
            return Ok(Operand::Guest(Guest::Computed));
        }
        let mut v = Vec::new();
        for a in &inner {
            v.push(num(&owned(a), at, "a guest callee")? as u64);
        }
        return Ok(Operand::Guest(Guest::List(v)));
    }
    if let Some(inner) = call(arg, "io") {
        let mut regs = Vec::new();
        for a in &inner {
            regs.push(ident(&owned(a), at, "an io register")?);
        }
        let bad: Vec<&String> = regs.iter().filter(|r| !(is_x(r) || is_w(r) || is_q(r))).collect();
        if !bad.is_empty() {
            return fail(at, format!("io registers: xN, wN or qN, not {}", bad.iter().map(|s| s.as_str()).collect::<Vec<_>>().join(", ")));
        }
        return Ok(Operand::Io(regs));
    }
    let r = ident(arg, at, "an operand")?;
    if !(is_x(&r) || is_w(&r) || is_s(&r) || is_q(&r)) && r != "sp" {
        return fail(at, format!("unknown operand {r}"));
    }
    Ok(Operand::Arg(r))
}

/// a PATCH_AT / PATCH_AT_SITE, parsed
#[derive(Clone, Debug)]
pub struct Site {
    pub kind: &'static str,
    pub at: Where,
    pub pc: u64,
    pub word: u32,
    pub mode: String,
    pub result: Option<String>,
    pub fname: String,
    pub args: Vec<String>,
    pub guest: Option<Guest>,
    pub io: Vec<String>,
}

fn is_result(r: &str) -> bool {
    is_x(r) || is_w(r) || is_s(r) || is_q(r) || r == "none"
}

impl Site {
    pub fn new(d: &Decl) -> Res<Site> {
        let (a, at) = (&d.args, &d.at);
        if a.len() < 5 {
            return fail(at, format!("{}(pc, word(W), mode, result, fn, operand...)", d.kind));
        }
        let pc = num(&a[0], at, "pc")? as u64;
        let w = call(&a[1], "word");
        let w = match w {
            Some(w) if w.len() == 1 => w,
            _ => return fail(at, format!("the instruction word is written word(0x...), not {}", py_repr(&joined(&a[1])))),
        };
        let word = num(&owned(&w[0]), at, "word")? as u32;
        let mode = ident(&a[2], at, "mode")?;
        if !matches!(mode.as_str(), "after" | "before" | "instead") {
            return fail(at, format!("mode: after, before or instead, not {mode}"));
        }
        let res = ident(&a[3], at, "result")?;
        if !is_result(&res) {
            return fail(at, format!("unknown result {res}"));
        }
        let fname = ident(&a[4], at, "the host function")?;
        let mut s = Site { kind: d.kind, at: at.clone(), pc, word, mode, result: (res != "none").then_some(res), fname, args: Vec::new(), guest: None, io: Vec::new() };
        let mut ops = Vec::new();
        for x in &a[5..] {
            if !x.is_empty() {
                ops.push(operand(x, at)?);
            }
        }
        let nops = ops.len();
        for (k, o) in ops.into_iter().enumerate() {
            match o {
                Operand::Guest(g) => {
                    if k != 0 {
                        return fail(at, "guest(...) comes first");
                    }
                    s.guest = Some(g);
                }
                Operand::Io(r) => {
                    if k != nops - 1 {
                        return fail(at, "io(...) comes last");
                    }
                    if d.kind == "PATCH_AT_SITE" {
                        return fail(at, "io(...) only in the PATCH_AT of its function");
                    }
                    s.io = r;
                }
                Operand::Arg(v) => s.args.push(v),
            }
        }
        Ok(s)
    }
}

/// an operand's or result's C type (patch_scan.ctype)
fn ctype(a: Option<&str>) -> &'static str {
    let Some(a) = a else { return "void" };
    let mut c = a.chars();
    let f = c.next().unwrap_or(' ');
    let rest = c.as_str();
    if (matches!(f, 'w' | 's' | 'q') && !rest.is_empty() && rest.chars().all(|x| x.is_ascii_digit())) || f == '#' {
        return match f {
            'w' | '#' => "uint32_t",
            's' => "float",
            _ => "hos_q",
        };
    }
    "uint64_t"
}

fn signature(s: &Site) -> (&'static str, bool, Vec<&'static str>, Vec<String>) {
    (ctype(s.result.as_deref()), s.guest.is_some(), s.args.iter().map(|a| ctype(Some(a))).collect(), s.io.clone())
}

/// (reads, clobbers) of a declaration's effect clauses (patch_scan._effects, allowed: reads, clobbers)
/// the SDK majors a declaration belongs to, sdk(min) or sdk(min, max), both inclusive: on an image of another SDK the
/// declaration is left out (PatchSet::for_sdk), on one of these its symbol must exist
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct SdkRange(pub u32, pub u32);

impl SdkRange {
    pub const ANY: SdkRange = SdkRange(0, u32::MAX);
    pub fn has(&self, major: u32) -> bool {
        self.0 <= major && major <= self.1
    }
}

/// `sdk(min)` or `sdk(min, max)`; None if the argument is not an sdk(...)
fn sdk_range(a: &[Tok], at: &Where) -> Option<Res<SdkRange>> {
    let inner = call(a, "sdk")?;
    let bad = || fail(at, "sdk(min) or sdk(min, max): the SDK majors the declaration belongs to");
    if inner.is_empty() || inner.len() > 2 {
        return Some(bad());
    }
    let mut v = Vec::new();
    for x in &inner {
        match num(&owned(x), at, "an SDK major") {
            Ok(n) if (1..1000).contains(&n) => v.push(n as u32),
            Ok(_) => return Some(bad()),
            Err(e) => return Some(Err(e)),
        }
    }
    let r = SdkRange(v[0], *v.get(1).unwrap_or(&u32::MAX));
    Some(if r.0 > r.1 { bad() } else { Ok(r) })
}

/// (reads, clobbers, sdk)
fn effects(args: &[&Vec<Tok>], at: &Where) -> Res<(Vec<String>, Option<String>, SdkRange)> {
    let allowed = ["reads", "clobbers"];
    let mut reads: Option<Vec<String>> = None;
    let mut clobbers: Option<String> = None;
    let mut sdk: Option<SdkRange> = None;
    for a in args {
        if let Some(r) = sdk_range(a, at) {
            if sdk.is_some() {
                return fail(at, "sdk(...) twice");
            }
            sdk = Some(r?);
            continue;
        }
        let name = a.first().filter(|t| t.kind == TK::Id).map(|t| t.text.clone());
        let inner = name.as_ref().and_then(|n| call(a, n));
        let (Some(name), Some(inner)) = (name, inner) else {
            return fail(at, format!("an effect: reads(...), clobbers(...) or sdk(...), not {}", py_repr(&joined(a))));
        };
        if !allowed.contains(&name.as_str()) {
            return fail(at, format!("an effect: reads(...), clobbers(...) or sdk(...), not {}", py_repr(&joined(a))));
        }
        if (name == "reads" && reads.is_some()) || (name == "clobbers" && clobbers.is_some()) {
            return fail(at, format!("{name}(...) twice"));
        }
        if name == "reads" {
            let last = inner.last().unwrap();
            if inner.len() < 2 || last.len() != 1 || last[0].kind != TK::Str {
                return fail(at, "reads(reg..., \"why\"): the registers, then the reason as a string");
            }
            let mut regs = Vec::new();
            for r in &inner[..inner.len() - 1] {
                regs.push(ident(&owned(r), at, "a register read")?);
            }
            let bad: Vec<&String> = regs.iter().filter(|r| !(is_x(r) || is_v(r) || *r == "sp")).collect();
            if !bad.is_empty() {
                return fail(at, format!("reads: xN, vN or sp, not {}", bad.iter().map(|s| s.as_str()).collect::<Vec<_>>().join(", ")));
            }
            reads = Some(regs);
        } else {
            if inner.len() != 1 || inner[0].len() != 1 || inner[0][0].kind != TK::Str {
                return fail(at, "clobbers(\"why\"): the reason as a string");
            }
            clobbers = Some(inner[0][0].text.clone());
        }
    }
    Ok((reads.unwrap_or_default(), clobbers, sdk.unwrap_or(SdkRange::ANY)))
}

/// a PATCH_FUNC / PATCH_FUNC_SYM, parsed
#[derive(Clone, Debug)]
pub struct Func {
    pub kind: &'static str,
    pub at: Where,
    pub addr: Option<u64>,
    pub word: Option<u32>,
    pub body: Option<u64>,
    pub symbol: Option<String>,
    pub name: String,
    pub orig_name: String,
    pub result: Option<String>,
    pub fname: String,
    pub orig: bool,
    pub args: Vec<String>,
}

fn is_func_operand(r: &str) -> bool {
    reg_in(r, 'x', 9) || reg_in(r, 'w', 9) || reg_in(r, 's', 8) || reg_in(r, 'q', 8) || r == "x30" || r == "sp"
}

impl Func {
    fn new(d: &Decl) -> Res<Func> {
        let (a, at) = (&d.args, &d.at);
        let (mut addr, mut word, mut body, mut symbol) = (None, None, None, None);
        let (key, rest) = if d.kind == "PATCH_FUNC" {
            if a.len() < 6 {
                return fail(at, "PATCH_FUNC(addr, word(W), body(H), aapcs, result, fn, operand...)");
            }
            addr = Some(num(&a[0], at, "the function's address")? as u64);
            let w = match call(&a[1], "word") {
                Some(w) if w.len() == 1 => w,
                _ => return fail(at, format!("the function's first word is written word(0x...), not {}", py_repr(&a[1].iter().map(|t| t.text.as_str()).collect::<Vec<_>>().join(" ")))),
            };
            word = Some(num(&owned(&w[0]), at, "word")? as u32);
            let b = match call(&a[2], "body") {
                Some(b) if b.len() == 1 => b,
                _ => return fail(at, format!("the function's body hash is written body(0x...), not {}", py_repr(&a[2].iter().map(|t| t.text.as_str()).collect::<Vec<_>>().join(" ")))),
            };
            body = Some(num(&owned(&b[0]), at, "body")? as u64);
            (a[0][0].text.clone(), &a[3..])
        } else {
            if a.len() < 4 || a[0].is_empty() {
                return fail(at, "PATCH_FUNC_SYM(symbol, aapcs, result, fn, operand...)");
            }
            let s = ident(&a[0], at, "the symbol")?;
            symbol = Some(s.clone());
            (format!("sym_{s}"), &a[1..])
        };
        let abi = ident(&rest[0], at, "abi")?;
        if abi != "aapcs" {
            return fail(at, format!("abi: aapcs, not {abi} (a function of the context is an HLE(...))"));
        }
        let res = ident(&rest[1], at, "result")?;
        let results = ["none", "x0", "w0", "s0", "q0"];
        if !results.contains(&res.as_str()) {
            return fail(at, format!("a function's result: {}, not {res}", results.join(", ")));
        }
        let fname = ident(&rest[2], at, "the host function")?;
        let mut f = Func {
            kind: d.kind,
            at: at.clone(),
            addr,
            word,
            body,
            symbol,
            name: format!("hos_func_{key}"),
            orig_name: format!("hos_orig_{key}"),
            result: (res != "none").then_some(res),
            fname,
            orig: false,
            args: Vec::new(),
        };
        let ops: Vec<&Vec<Tok>> = rest[3..].iter().filter(|x| !x.is_empty()).collect();
        if ops.len() > 16 {
            return fail(at, format!("{} operands: runtime/patch.h takes at most 16", ops.len()));
        }
        for (k, x) in ops.iter().enumerate() {
            if x.len() == 1 && x[0].text == "orig" {
                if k != 0 {
                    return fail(at, "orig comes first");
                }
                f.orig = true;
                continue;
            }
            match operand(x, at)? {
                Operand::Guest(_) => return fail(at, "guest(...) is a PATCH_AT's: a function calls guest code through a GUEST_FN without it"),
                Operand::Io(_) => return fail(at, "io(...) is a PATCH_AT's: a function returns its result"),
                Operand::Arg(v) if !is_func_operand(&v) => {
                    return fail(at, format!("a function's operand: x0-x8, w0-w8, s0-s7, q0-q7, x30 or sp, not {v}"))
                }
                Operand::Arg(v) => f.args.push(v),
            }
        }
        Ok(f)
    }
}

/// an HLE / NV / HLE_EFFECTS
#[derive(Clone, Debug)]
pub struct Replaced {
    pub kind: &'static str,
    pub at: Where,
    pub symbol: String,
    pub reads: Vec<String>,
    pub clobbers: Option<String>,
    pub sdk: SdkRange,
}

impl Replaced {
    fn new(d: &Decl) -> Res<Replaced> {
        let (a, at) = (&d.args, &d.at);
        if a.is_empty() || a[0].is_empty() {
            return fail(at, format!("{}(symbol, effect...)", d.kind));
        }
        let symbol = ident(&a[0], at, "the symbol")?;
        let eff: Vec<&Vec<Tok>> = a[1..].iter().filter(|x| !x.is_empty()).collect();
        let (reads, clobbers, sdk) = effects(&eff, at)?;
        if d.kind == "HLE_EFFECTS" && reads.is_empty() && clobbers.is_none() {
            return fail(at, "HLE_EFFECTS without an effect");
        }
        if d.kind == "NV" && sdk != SdkRange::ANY {
            return fail(at, "NV takes no sdk(...): a proc the image lacks is never asked for");
        }
        Ok(Replaced { kind: d.kind, at: at.clone(), symbol, reads, clobbers, sdk })
    }
}

/// a PATCH_ANSWER
#[derive(Clone, Debug)]
pub struct Answer {
    pub at: Where,
    pub symbol: String,
    pub value: i128,
    pub sdk: SdkRange,
}

impl Answer {
    fn new(d: &Decl) -> Res<Answer> {
        let (a, at) = (&d.args, &d.at);
        let sdk = match a.get(3).map(|x| sdk_range(x, at)) {
            None => SdkRange::ANY,
            Some(Some(r)) if a.len() == 4 => r?,
            _ => return fail(at, "PATCH_ANSWER(symbol, value, \"why\", [sdk(...)])"),
        };
        if a.len() != 3 && a.len() != 4 {
            return fail(at, "PATCH_ANSWER(symbol, value, \"why\", [sdk(...)])");
        }
        let symbol = ident(&a[0], at, "the symbol")?;
        let value = num(&a[1], at, "the answer")?;
        if a[2].len() != 1 || a[2][0].kind != TK::Str || a[2][0].text.chars().count() <= 2 {
            return fail(at, "PATCH_ANSWER(symbol, value, \"why\"): the reason as a string");
        }
        Ok(Answer { at: at.clone(), symbol, value, sdk })
    }
}

/// an SVC: the host's answer to `svc #number`, hos_svc_<number>(ctx, x0..x7, pc) -> x0 | x1 << 64 (runtime/patch.h)
#[derive(Clone, Debug)]
pub struct Svc {
    pub at: Where,
    pub number: u32,
    pub name: String,
    /// the argument registers it reads, x0 up
    pub inputs: u32,
    /// the registers it writes, x0 up (x0 and x1 returned, any further one through the context)
    pub results: u32,
}

impl Svc {
    fn new(d: &Decl) -> Res<Svc> {
        let (a, at) = (&d.args, &d.at);
        if a.len() != 4 {
            return fail(at, "SVC(number, name, inputs, results)");
        }
        let n = num(&a[0], at, "the svc number")?;
        if !(0..0x100).contains(&n) || a[0][0].text != format!("0x{n:02X}") {
            return fail(at, format!("the svc number: two upper-case hex digits, 0x{:02X} (its host function's name)", n.clamp(0, 0xFF)));
        }
        let name = ident(&a[1], at, "the name")?;
        let inputs = num(&a[2], at, "the inputs")?;
        let results = num(&a[3], at, "the results")?;
        if !(0..=8).contains(&inputs) || !(0..=8).contains(&results) {
            return fail(at, "SVC's inputs and results: registers x0 up, 0 to 8");
        }
        Ok(Svc { at: at.clone(), number: n as u32, name, inputs: inputs as u32, results: results as u32 })
    }
}

/// AArch64 NOP, a PATCH_NOP's word
pub const NOP: u32 = 0xd503_201f;

/// a PATCH_WORD, PATCH_NOP or PATCH_SKIP: the instruction at pc, `word` in the game, is `new` in the image the lift
/// decodes and the run loads (a NOP; a SKIP's B to `to`)
#[derive(Clone, Debug)]
pub struct WordPatch {
    pub kind: &'static str,
    pub at: Where,
    pub pc: u64,
    pub word: u32,
    pub new: u32,
    /// a SKIP's target
    pub to: Option<u64>,
}

impl WordPatch {
    fn new(d: &Decl) -> Res<WordPatch> {
        let (a, at) = (&d.args, &d.at);
        let (form, n) = match d.kind {
            "PATCH_WORD" => ("PATCH_WORD(pc, word(W), new, \"why\")", 4),
            "PATCH_NOP" => ("PATCH_NOP(pc, word(W), \"why\")", 3),
            _ => ("PATCH_SKIP(pc, word(W), to, \"why\")", 4),
        };
        if a.len() != n {
            return fail(at, form);
        }
        if a[n - 1].len() != 1 || a[n - 1][0].kind != TK::Str || a[n - 1][0].text.chars().count() <= 2 {
            return fail(at, format!("{form}: the reason as a string"));
        }
        let pc = num(&a[0], at, "pc")?;
        if pc & 3 != 0 || !(0..1 << 64).contains(&pc) {
            return fail(at, format!("{}: {pc:#x} is no instruction's address", d.kind));
        }
        let word = match call(&a[1], "word") {
            Some(w) if w.len() == 1 => num(&owned(&w[0]), at, "word")? as u32,
            _ => return fail(at, format!("the instruction word is written word(0x...), not {}", py_repr(&joined(&a[1])))),
        };
        let (new, to) = match d.kind {
            "PATCH_NOP" => (NOP, None),
            "PATCH_WORD" => {
                let v = num(&a[2], at, "the new word")?;
                if !(0..1 << 32).contains(&v) {
                    return fail(at, format!("PATCH_WORD: the new word {v:#x} is not 32 bits"));
                }
                (v as u32, None)
            }
            _ => {
                let to = num(&a[2], at, "the target")?;
                let off = to - pc;
                if to & 3 != 0 || off == 0 || !(-(1 << 27)..1 << 27).contains(&off) {
                    return fail(at, format!("PATCH_SKIP from {pc:#x} to {to:#x}: a B reaches another word within 128 MiB"));
                }
                (0x1400_0000 | ((off >> 2) as u32 & 0x03ff_ffff), Some(to as u64))
            }
        };
        if new == word {
            return fail(at, format!("{} at {pc:#x}: the word is {word:#010x} already", d.kind));
        }
        if ounce_decode::decode(new).is_none() {
            return fail(at, format!("{} at {pc:#x}: {new:#010x} is no instruction the lift decodes", d.kind));
        }
        Ok(WordPatch { kind: d.kind, at: at.clone(), pc: pc as u64, word, new, to })
    }
}

/// a PATCH_REDIRECT: the guest's accesses of [addr, addr + size) whose address the lift knows, and its 8-byte loads of
/// each slot (a relocated word that holds addr: a GOT entry), go through the host's thread-local cell (redirect.rs)
#[derive(Clone, Debug)]
pub struct Redirect {
    pub at: Where,
    pub addr: u64,
    pub size: u64,
    pub cell: String,
    pub slots: Vec<u64>,
}

impl Redirect {
    fn new(d: &Decl) -> Res<Redirect> {
        const FORM: &str = "PATCH_REDIRECT(addr, size, cell, slots(slot, ...), \"why\")";
        let (a, at) = (&d.args, &d.at);
        if a.len() != 5 {
            return fail(at, FORM);
        }
        let addr = num(&a[0], at, "the address")? as u64;
        let size = num(&a[1], at, "the size")?;
        if !(1..=4096).contains(&size) {
            return fail(at, format!("PATCH_REDIRECT: the size {size} is not 1 to 4096 bytes"));
        }
        let cell = ident(&a[2], at, "the cell")?;
        let Some(inner) = call(&a[3], "slots") else {
            return fail(at, FORM);
        };
        let mut slots = Vec::new();
        for s in inner.iter().filter(|s| !s.is_empty()) {
            slots.push(num(&owned(s), at, "a slot")? as u64);
        }
        if a[4].len() != 1 || a[4][0].kind != TK::Str || a[4][0].text.chars().count() <= 2 {
            return fail(at, "PATCH_REDIRECT(...): the reason as a string");
        }
        Ok(Redirect { at: at.clone(), addr, size: size as u64, cell, slots })
    }
}

/// an IMAGE_DATA: a name for the image's bytes at addr, of a C type (its tokens)
#[derive(Clone, Debug)]
pub struct ImageData {
    pub at: Where,
    pub addr: u64,
    pub ty: String,
    pub name: String,
}

/// an IMAGE_FN: a name for the lifted function at addr
#[derive(Clone, Debug)]
pub struct ImageFn {
    pub at: Where,
    pub addr: u64,
    pub name: String,
}

/// a typed call's operand, as(reg, type, name)
#[derive(Clone, Debug, PartialEq)]
pub struct GuestOp {
    pub reg: String,
    pub ty: String,
    pub name: String,
}

/// a GUEST_FN (addr: the function), a GUEST_FN_PTR (none: a code pointer the caller gives), or one of the boundary's
/// (addr: the function; GUEST_VIRTUAL: its slot's offset)
#[derive(Clone, Debug)]
pub struct GuestFnDecl {
    pub kind: &'static str,
    pub at: Where,
    pub addr: Option<u64>,
    /// x0, w0, s0, d0, q0, or a run of registers from 0 (s0_s3: four floats; x0_x1, s0_s2, d0_d3: a GUEST_CALL's
    /// composite or homogeneous result); None: none
    pub result: Option<String>,
    pub name: String,
    pub ops: Vec<GuestOp>,
}

impl GuestFnDecl {
    /// the summary bits of its argument registers
    pub fn reads(&self) -> u128 {
        self.ops.iter().map(|o| var_bit(&var(&o.reg))).sum()
    }
    /// the summary bits of its result registers
    pub fn writes(&self) -> u128 {
        self.result.as_deref().map_or(0, result_bits)
    }
}

/// the summary bits of a result: one register (x0) or a run of them from 0 (x0_x1)
fn result_bits(r: &str) -> u128 {
    match r.split_once('_') {
        Some((a, b)) => {
            let last: u32 = b[1..].parse().unwrap_or(0);
            (0..=last).map(|n| var_bit(&var(&format!("{}{n}", &a[..1])))).sum()
        }
        None => var_bit(&var(r)),
    }
}

fn is_guest_reg(r: &str) -> bool {
    reg_in(r, 'x', 9) || reg_in(r, 'w', 9) || reg_in(r, 's', 8) || reg_in(r, 'd', 8) || reg_in(r, 'q', 8)
}

/// a typed call's operands and result: (result, operands)
fn guest_sig(res: &[Tok], ops: &[Vec<Tok>], at: &Where) -> Res<(Option<String>, Vec<GuestOp>)> {
    let r = ident(res, at, "result")?;
    let results = ["none", "x0", "w0", "s0", "d0", "q0", "s0_s3"];
    if !results.contains(&r.as_str()) {
        return fail(at, format!("a typed call's result: {}, not {r}", results.join(", ")));
    }
    let mut out: Vec<GuestOp> = Vec::new();
    for a in ops.iter().filter(|a| !a.is_empty()) {
        let Some(inner) = call(a, "as").filter(|i| i.len() == 3) else {
            return fail(at, format!("a typed call's operand is as(reg, type, name), not {}", py_repr(&joined(a))));
        };
        let reg = ident(&owned(&inner[0]), at, "the operand's register")?;
        if !is_guest_reg(&reg) {
            return fail(at, format!("a typed call's register: x0-x8, w0-w8, s0-s7, d0-d7 or q0-q7, not {reg}"));
        }
        if out.iter().any(|o| var(&o.reg) == var(&reg)) {
            return fail(at, format!("{reg}: a register given twice"));
        }
        if inner[1].is_empty() {
            return fail(at, format!("{reg}: the operand's type is missing"));
        }
        let name = ident(&owned(&inner[2]), at, "the operand's name")?;
        out.push(GuestOp { reg, ty: inner[1].iter().map(|t| t.text.as_str()).collect::<Vec<_>>().join(" "), name });
    }
    if out.len() > 16 {
        return fail(at, format!("{} operands: runtime/patch.h takes at most 16", out.len()));
    }
    Ok(((r != "none").then_some(r), out))
}

impl GuestFnDecl {
    fn new(d: &Decl) -> Res<GuestFnDecl> {
        let (a, at) = (&d.args, &d.at);
        if d.kind == "GUEST_FN" {
            if a.len() < 3 {
                return fail(at, "GUEST_FN(addr, result, fn, as(reg, type, name)...)");
            }
            let addr = num(&a[0], at, "the function's address")? as u64;
            // (its host symbol hos_guest_<addr> is pasted from the text: one spelling)
            if a[0][0].text != format!("0x{addr:08x}") {
                return fail(at, format!("the function's address is written 0x{addr:08x} (eight lower-case hex digits)"));
            }
            let name = ident(&a[2], at, "the stub")?;
            let (result, ops) = guest_sig(&a[1], &a[3..], at)?;
            Ok(GuestFnDecl { kind: d.kind, at: at.clone(), addr: Some(addr), result, name, ops })
        } else {
            if a.len() < 2 {
                return fail(at, "GUEST_FN_PTR(fn, result, as(reg, type, name)...)");
            }
            let name = ident(&a[0], at, "the stub")?;
            let (result, ops) = guest_sig(&a[1], &a[2..], at)?;
            Ok(GuestFnDecl { kind: d.kind, at: at.clone(), addr: None, result, name, ops })
        }
    }
}

/// the word patches applied to the image, before anything reads its code: {pc: the game's word}. A pc outside the code
/// or holding another word than the declared one stops (another game version)
pub fn apply_words(img: &mut crate::image::Image, words: &[WordPatch]) -> Res<BTreeMap<u64, u32>> {
    let mut original = BTreeMap::new();
    for w in words {
        if !img.in_code(w.pc) {
            return fail(&w.at, format!("{} at {:#x}: not in the image's code", w.kind, w.pc));
        }
        let got = img.word(w.pc);
        if got != w.word {
            return fail(&w.at, format!("{} at {:#x} holds {got:08x}, not {:08x} (another game version?)", w.kind, w.pc, w.word));
        }
        let o = (w.pc - img.base) as usize;
        img.mem[o..o + 4].copy_from_slice(&w.new.to_le_bytes());
        original.insert(w.pc, got);
    }
    Ok(original)
}

/// the scan's result (patch_scan.PatchSet)
#[derive(Default, Debug, Clone)]
pub struct PatchSet {
    pub sites: Vec<Site>,
    pub funcs: Vec<Func>,
    pub hle: BTreeMap<String, Replaced>,
    pub nv: BTreeMap<String, Replaced>,
    pub declared: BTreeMap<String, Replaced>,
    pub answers: BTreeMap<String, Answer>,
    /// by number
    pub svcs: BTreeMap<u32, Svc>,
    /// the word patches, in declaration order (one per pc)
    pub words: Vec<WordPatch>,
    /// the image header's names, the typed calls (GUEST_FN, GUEST_FN_PTR)
    pub data: Vec<ImageData>,
    pub image_fns: Vec<ImageFn>,
    pub guest_fns: Vec<GuestFnDecl>,
    /// the boundary's guest calls (game.toml boundary, boundary_rows): each is one of image_fns too; and its patches'
    /// registers (each is one of funcs too), checked against the summaries as the calls are
    pub game_fns: Vec<GuestFnDecl>,
    /// the boundary's virtual functions (GUEST_VIRTUAL): (the declaration, its addr the vtable GUEST_CLASS names; the
    /// slot's offset), checked in that vtable and in the image's vtables derived from it (Session::image_names)
    pub virtual_slots: Vec<(GuestFnDecl, u64)>,
    /// the boundary's class tests (GUEST_VIRTUAL_IS): (the declaration, its slot, the function it compares the slot
    /// with), which a vtable of the class or one derived from it holds there
    pub slot_holds: Vec<(GuestFnDecl, u64, u64)>,
    /// the PATCH_REDIRECTs, in declaration order
    pub redirects: Vec<Redirect>,
}

/// the boundary's inventory (game.toml boundary; ounce tool boundary writes it, docs/boundary.md): a guest_call row is a
/// call the module makes of the game's function f_<label>, named as an IMAGE_FN and checked as a GUEST_FN; a replace or
/// a hook or a wrap row is a patch of libs' (GUEST_REPLACE, GUEST_HOOK, GUEST_WRAP): the function replaced as a
/// PATCH_FUNC replaces it, by the entry hos_<kind>_<label> the generator wrote (a hook's and a wrap's with orig:
/// hos_orig_<label>, the game's body, runs after the hook unless it replaced it, and where the wrap calls it), its registers checked as a GUEST_FN's. A call of a patched function runs the patch. A virtual
/// row is a virtual function of a game class (GUEST_VIRTUAL), labelled <vtable>+0x<slot> at the address of the vtable its
/// class names (GUEST_CLASS): the function in that slot of that vtable and of the vtables derived from it is checked as a
/// GUEST_FN's; a virtual_default row is the game's function such a slot holds by default, which the body compares the
/// slot with (named and checked as a guest_call's). An sdk row (GUEST_REPLACE_SDK) is an HLE of the symbol its label starts
/// with, an answer row (GUEST_ANSWER_SDK, <symbol>=0x<value>) a PATCH_ANSWER, each with sdk(...) and clobbers after a space
/// when declared, an sdk row reads(x29) too when it walks its callers' frames; a svc row (GUEST_SVC) an SVC, its label the number. Columns: kind, label, address, result, registers, stack, symbol,
/// signature, declared
pub fn boundary_rows(text: &str, rel: &str) -> Res<BoundaryRows> {
    let mut out: Vec<GuestFnDecl> = Vec::new();
    let mut patches: Vec<(GuestFnDecl, Func)> = Vec::new();
    let mut virtuals: Vec<(GuestFnDecl, u64)> = Vec::new();
    let mut holds: Vec<(GuestFnDecl, u64, String)> = Vec::new();
    let mut names: Vec<(String, u64, Where)> = Vec::new();
    let (mut hle, mut answers, mut svcs) = (Vec::new(), Vec::new(), Vec::new());
    let mut header = false;
    for (i, line) in text.lines().enumerate() {
        let at = Where(rel.to_string(), i as u32 + 1);
        if line.starts_with('#') || line.trim().is_empty() {
            continue;
        }
        let c: Vec<&str> = line.split('\t').collect();
        if !header {
            if c.first() != Some(&"kind") || c.len() != 9 {
                return fail(&at, "the boundary's inventory starts with its header: kind, label, address, result, registers, stack, symbol, signature, declared");
            }
            header = true;
            continue;
        }
        const ROWS: [&str; 12] = ["guest_call", "replace", "hook", "wrap", "virtual", "virtual_default", "virtual_is", "name", "code", "sdk", "answer", "svc"];
        if c.len() != 9 || !ROWS.contains(&c[0]) {
            return fail(&at, format!("a row of 9 columns of the kind {}, not {line:?}", ROWS.join(", ")));
        }
        // (a call through a code pointer of no known target, a virtual function of a class of no known vtable
        // (GUEST_CLASS()): counted, nothing to check)
        if (c[0] == "code" && c[1] == "-") || (c[0] == "virtual" && c[1].starts_with("-+")) {
            continue;
        }
        let (label, at) = (c[1], Where(format!("{rel} ({})", c[8]), i as u32 + 1));
        if c[0] == "sdk" || c[0] == "answer" {
            let mut w = label.split(' ');
            let first = w.next().unwrap();
            let (symbol, value) = first.split_once('=').map_or((first, None), |(s, v)| (s, py_int(v)));
            let (mut sdk, mut clobbers, mut reads) = (SdkRange::ANY, None, Vec::new());
            for x in w {
                match (x, sdk_range(&tokens(x, rel)?, &at)) {
                    (_, Some(r)) => sdk = r?,
                    ("clobbers", _) => clobbers = Some(String::new()),
                    ("reads(x29)", _) => reads.push("x29".to_string()),
                    _ => return fail(&at, format!("{label}: a symbol, then sdk(...), clobbers and reads(x29)")),
                }
            }
            let symbol = symbol.to_string();
            match (c[0], value) {
                ("sdk", None) => hle.push(Replaced { kind: "HLE", at, symbol, reads, clobbers, sdk }),
                ("answer", Some(value)) => answers.push(Answer { at, symbol, value, sdk }),
                _ => return fail(&at, format!("{label}: an answer row's label is <symbol>=0x<value>, an sdk row's a symbol")),
            }
            continue;
        }
        if c[0] == "svc" {
            // (its registers: x0 up to the last one it reads; its results: x0 up)
            let number = label.strip_prefix("0x").and_then(|n| u32::from_str_radix(n, 16).ok());
            let last = |r: &str| r[1..].parse::<u32>().ok().filter(|&n| n < 8 && (r.starts_with('x') || r.starts_with('w'))).map(|n| n + 1);
            let results = if c[3] == "none" { Some(0) } else { last(c[3].rsplit('_').next().unwrap()) };
            let inputs = c[4].split(',').filter(|r| *r != "-").try_fold(0, |m, r| last(r).map(|n| m.max(n)));
            let (Some(number), Some(inputs), Some(results)) = (number, inputs, results) else {
                return fail(&at, format!("svc {label}: {} -> {}: registers x0 to x7", c[4], c[3]));
            };
            svcs.push(Svc { at, number, name: c[6].to_string(), inputs, results });
            continue;
        }
        if label.len() == 10 && label.starts_with("f_") && label[2..].chars().all(|ch| ch.is_ascii_hexdigit()) {
            return fail(&at, format!("GUEST_CALL({label}): label the function in the label file; the call names it f_<label>"));
        }
        let addr = c[2].strip_prefix("0x").and_then(|a| u64::from_str_radix(a, 16).ok());
        let Some(addr) = addr else { return fail(&at, format!("{label}: the address {}", c[2])) };
        let result = c[3].split_whitespace().next().unwrap_or("");
        let run = |r: &str| match r.split_once('_') {
            Some((a, b)) => a.len() == 2 && &a[1..] == "0" && b.len() >= 2 && b[..1] == a[..1] && "xsdq".contains(&a[..1]) && b[1..].parse::<u32>().is_ok_and(|n| n < 4),
            None => ["x0", "w0", "s0", "d0", "q0", "none"].contains(&r),
        };
        if !run(result) {
            return fail(&at, format!("{label}: the result {result}"));
        }
        let mut ops: Vec<GuestOp> = Vec::new();
        // (x30, last: the entry reads its caller's address, which no argument of the function is)
        let is_patch = matches!(c[0], "replace" | "hook" | "wrap");
        let (registers, caller) = match c[4].strip_suffix("x30") {
            Some(r) if is_patch => (r.trim_end_matches(','), true),
            _ => (c[4], false),
        };
        for reg in registers.split(',').filter(|r| !matches!(*r, "-" | "")) {
            if !is_guest_reg(reg) || ops.iter().any(|o| var(&o.reg) == var(reg)) {
                return fail(&at, format!("{label}: {reg}: no argument's register, or given twice"));
            }
            ops.push(GuestOp { reg: reg.to_string(), ty: String::new(), name: String::new() });
        }
        let result = (result != "none").then(|| result.to_string());
        if c[0] == "virtual" || c[0] == "virtual_is" {
            // (<the vtable's label>+0x<slot>, for _is =<the function's label>: the address is the vtable's)
            let (vt_slot, held) = label.split_once('=').map_or((label, None), |(a, b)| (a, Some(b.to_string())));
            let slot = vt_slot.split_once("+0x").and_then(|(_, s)| u64::from_str_radix(s, 16).ok());
            let Some(slot) = slot.filter(|s| s % 8 == 0) else { return fail(&at, format!("{label}: a virtual row's label is <vtable>+0x<slot>, the slot a multiple of 8")) };
            if c[0] == "virtual_is" && held.is_none() {
                return fail(&at, format!("{label}: a virtual_is row's label is <vtable>+0x<slot>=<the function's label>"));
            }
            let kind = if held.is_some() { "GUEST_VIRTUAL_IS" } else { "GUEST_VIRTUAL" };
            let g = GuestFnDecl { kind, at, addr: Some(addr), result, name: format!("{} {vt_slot}", c[6]), ops };
            match held {
                Some(h) => holds.push((g, slot, h)),
                None => virtuals.push((g, slot)),
            }
            continue;
        }
        if c[0] == "name" {
            names.push((label.to_string(), addr, at));
            continue;
        }
        if c[0] != "guest_call" && c[0] != "virtual_default" && c[0] != "code" {
            // (a hook and a wrap call the game's body, orig: after the hook unless it replaced it, where the wrap asks)
            let (kind, hook) = match c[0] {
                "hook" => ("GUEST_HOOK", true),
                "wrap" => ("GUEST_WRAP", true),
                _ => ("GUEST_REPLACE", false),
            };
            // (a replacement's composite of 16 bytes or fewer: x0 and x1, which its entry writes)
            if result.as_deref().is_some_and(|r| r.contains('_') && !(kind == "GUEST_REPLACE" && r == "x0_x1")) {
                return fail(&at, format!("{label}: a patch's result is one register (a GUEST_REPLACE's pair x0_x1), not {}", result.unwrap()));
            }
            if patches.iter().any(|p| p.1.addr == Some(addr)) {
                return fail(&at, format!("{label}: patched twice (the generator refuses it)"));
            }
            // (arguments on the stack: the entry reads them at the call's SP, so the function reads SP, which its
            // callers keep in the context for it as for a PATCH_FUNC's sp operand)
            let Ok(stack) = c[5].parse::<u32>() else { return fail(&at, format!("{label}: the stack {}", c[5])) };
            let mut args: Vec<String> = ops.iter().map(|o| o.reg.clone()).collect();
            if stack > 0 {
                args.push("sp".into());
            }
            if caller {
                args.push("x30".into());
            }
            let func = Func {
                kind,
                at: at.clone(),
                addr: Some(addr),
                word: None,
                body: None,
                symbol: None,
                name: format!("hos_{}_{label}", c[0]),
                orig_name: format!("hos_orig_{label}"),
                result: result.clone(),
                // (one function may patch two labels: each has an entry of its own)
                fname: format!("hos_{}_{label}", c[0]),
                orig: hook,
                args,
            };
            patches.push((GuestFnDecl { kind, at, addr: Some(addr), result, name: format!("{} {}", c[6], label), ops }, func));
            continue;
        }
        let name = format!("f_{label}");
        if out.iter().any(|o| o.name == name) {
            continue; // (one function that two declarations call: the generator checked they agree)
        }
        out.push(GuestFnDecl { kind: "GUEST_CALL", at, addr: Some(addr), result, name, ops });
    }
    // (a slot compared with a function: the function's address by its name row)
    let mut slot_holds = Vec::new();
    for (g, slot, h) in holds {
        let Some(n) = names.iter().find(|n| n.0 == h) else { return fail(&g.at, format!("{}: no name row of {h}", g.name)) };
        slot_holds.push((g, slot, n.1));
    }
    let names = names.into_iter().map(|(l, a, at)| (format!("f_{l}"), a, at)).collect();
    Ok(BoundaryRows { calls: out, patches, virtuals, slot_holds, names, hle, answers, svcs })
}

/// the inventory's rows as the lift reads them: the calls (and the defaults a devirtualized virtual function compares its
/// slot with), the patches with their PATCH_FUNCs, the virtual functions with their slots
pub struct BoundaryRows {
    pub calls: Vec<GuestFnDecl>,
    pub patches: Vec<(GuestFnDecl, Func)>,
    pub virtuals: Vec<(GuestFnDecl, u64)>,
    /// (the declaration, its slot, the function it compares the slot with)
    pub slot_holds: Vec<(GuestFnDecl, u64, u64)>,
    /// (f_<label>, its address, where): the functions the module names, unchecked
    pub names: Vec<(String, u64, Where)>,
    /// the SDK's functions the module replaces and answers, the supervisor calls it answers
    pub hle: Vec<Replaced>,
    pub answers: Vec<Answer>,
    pub svcs: Vec<Svc>,
}

/// one answer a supervisor call
fn add_svc(svcs: &mut BTreeMap<u32, Svc>, s: Svc) -> Res<()> {
    if let Some(o) = svcs.get(&s.number) {
        return fail(&s.at, format!("svc 0x{:02X} declared again (the first at {}:{})", s.number, o.at.0, o.at.1));
    }
    svcs.insert(s.number, s);
    Ok(())
}

fn is_header(rel: &str) -> bool {
    rel.ends_with(".h") || rel.ends_with(".hpp")
}

/// patch_scan.scan_texts: [(file name, text)]
pub fn scan_texts(texts: &[(String, String)]) -> Res<PatchSet> {
    let (mut sites, mut replaced, mut funcs, mut answers) = (Vec::new(), Vec::new(), Vec::new(), Vec::new());
    let mut svcs: BTreeMap<u32, Svc> = BTreeMap::new();
    let mut words: Vec<WordPatch> = Vec::new();
    let mut redirects: Vec<Redirect> = Vec::new();
    let (mut data, mut image_fns, mut guest_fns, mut game_fns) = (Vec::new(), Vec::new(), Vec::new(), Vec::new());
    let mut virtual_slots: Vec<(GuestFnDecl, u64)> = Vec::new();
    let mut slot_holds: Vec<(GuestFnDecl, u64, u64)> = Vec::new();
    let mut header: Option<&str> = None;
    // (every file tokenised, one without a declaration too: a malformed one is reported, not skipped)
    for (rel, text) in texts {
        if rel.ends_with(".tsv") {
            let BoundaryRows { calls, patches, virtuals, slot_holds: holds, names, hle, answers: constant, svcs: calls_of_svc } = boundary_rows(text, rel)?;
            replaced.extend(hle);
            answers.extend(constant);
            for s in calls_of_svc {
                add_svc(&mut svcs, s)?;
            }
            virtual_slots.extend(virtuals);
            slot_holds.extend(holds);
            for (name, addr, at) in names {
                if !image_fns.iter().any(|f: &ImageFn| f.name == name) {
                    image_fns.push(ImageFn { at, addr, name });
                }
            }
            for g in calls {
                image_fns.push(ImageFn { at: g.at.clone(), addr: g.addr.unwrap(), name: g.name.clone() });
                game_fns.push(g);
            }
            for (g, f) in patches {
                game_fns.push(g);
                funcs.push(f);
            }
            continue;
        }
        for d in declarations(text, rel)? {
            // (the image header's kinds in one header, the others in source files: a header's records would recur)
            if HEADER_KINDS.contains(&d.kind) {
                if !is_header(rel) || header.is_some_and(|h| h != rel) {
                    return fail(&d.at, format!("{} stands in the game's one image header (game.toml image_symbols){}", d.kind, header.map_or(String::new(), |h| format!(", {h}"))));
                }
                header = Some(rel);
            } else if is_header(rel) {
                return fail(&d.at, format!("{} in a header: its record would be in every file that includes it", d.kind));
            }
            match d.kind {
                "IMAGE_DATA" => {
                    let (a, at) = (&d.args, &d.at);
                    if a.len() != 3 || a[1].is_empty() {
                        return fail(at, "IMAGE_DATA(addr, type, name)");
                    }
                    let addr = num(&a[0], at, "the address")? as u64;
                    data.push(ImageData { at: at.clone(), addr, ty: joined(&a[1]), name: image_symbol(&a[2], at, "the name")? });
                    continue;
                }
                "IMAGE_ALIAS" => {
                    let (a, at) = (&d.args, &d.at);
                    if a.len() != 2 {
                        return fail(at, "IMAGE_ALIAS(addr, symbol)");
                    }
                    let addr = num(&a[0], at, "the address")? as u64;
                    data.push(ImageData { at: at.clone(), addr, ty: String::new(), name: image_symbol(&a[1], at, "the symbol")? });
                    continue;
                }
                "IMAGE_FN" => {
                    let (a, at) = (&d.args, &d.at);
                    let named = 1;
                    if a.len() != 2 {
                        return fail(at, "IMAGE_FN(addr, name)");
                    }
                    let addr = num(&a[0], at, "the function's address")? as u64;
                    let name = ident(&a[named], at, "the name")?;
                    if !name.starts_with("f_") || (name.len() == 10 && name[2..].chars().all(|c| c.is_ascii_hexdigit())) {
                        return fail(at, format!("{} {name}: a function's name is f_<label>, not f_<address>", d.kind));
                    }
                    image_fns.push(ImageFn { at: at.clone(), addr, name });
                    continue;
                }
                "GUEST_FN" | "GUEST_FN_PTR" => {
                    guest_fns.push(GuestFnDecl::new(&d)?);
                    continue;
                }
                _ => {}
            }
            match d.kind {
                "PATCH_AT" | "PATCH_AT_SITE" => sites.push(Site::new(&d)?),
                "PATCH_FUNC" | "PATCH_FUNC_SYM" => funcs.push(Func::new(&d)?),
                "PATCH_ANSWER" => answers.push(Answer::new(&d)?),
                "PATCH_WORD" | "PATCH_NOP" | "PATCH_SKIP" => words.push(WordPatch::new(&d)?),
                "PATCH_REDIRECT" => {
                    let r = Redirect::new(&d)?;
                    for o in &redirects {
                        if r.addr < o.addr + o.size && o.addr < r.addr + r.size {
                            return fail(&r.at, format!("PATCH_REDIRECT of {:#x}: it overlaps the one at {}:{}", r.addr, o.at.0, o.at.1));
                        }
                        if let Some(s) = r.slots.iter().find(|s| o.slots.contains(s)) {
                            return fail(&r.at, format!("PATCH_REDIRECT: the slot {s:#x} is the one's at {}:{} too", o.at.0, o.at.1));
                        }
                    }
                    redirects.push(r);
                }
                "SVC" => add_svc(&mut svcs, Svc::new(&d)?)?,
                _ => replaced.push(Replaced::new(&d)?),
            }
        }
    }
    let mut first: HashMap<&str, &Site> = HashMap::new();
    for s in &sites {
        if s.kind == "PATCH_AT" {
            if let Some(f) = first.get(s.fname.as_str()) {
                return fail(&s.at, format!("a second PATCH_AT of {} (the first at {}:{}): further sites are PATCH_AT_SITE", s.fname, f.at.0, f.at.1));
            }
            first.insert(&s.fname, s);
        }
    }
    for s in &sites {
        if s.kind == "PATCH_AT_SITE" {
            let f = first.get(s.fname.as_str());
            let f = match f {
                Some(f) if !(f.at.0 == s.at.0 && f.at.1 > s.at.1) => f,
                _ => return fail(&s.at, format!("PATCH_AT_SITE of {} before or without its PATCH_AT", s.fname)),
            };
            if signature(f) != signature(s) {
                return fail(&s.at, format!("PATCH_AT_SITE of {}: its result or operands differ from the PATCH_AT at {}:{}", s.fname, f.at.0, f.at.1));
            }
        }
    }
    type SiteKey<'a> = (u64, &'a str, &'a str, &'a [String], Option<&'a str>);
    let mut seen: HashMap<SiteKey, &Where> = HashMap::new();
    for s in &sites {
        let k = (s.pc, s.mode.as_str(), s.fname.as_str(), &s.args[..], s.result.as_deref());
        if let Some(w) = seen.get(&k) {
            return fail(&s.at, format!("the same site as {}:{}", w.0, w.1));
        }
        seen.insert(k, &s.at);
    }
    // (one word patch per pc; a row at a patched pc runs before it, the only place a row of the game's instruction is
    // still one)
    let mut patched: HashMap<u64, &WordPatch> = HashMap::new();
    for w in &words {
        if let Some(o) = patched.get(&w.pc) {
            return fail(&w.at, format!("a second word patch at {:#x} (the first at {}:{})", w.pc, o.at.0, o.at.1));
        }
        patched.insert(w.pc, w);
    }
    for s in &sites {
        if let Some(w) = patched.get(&s.pc).filter(|_| s.mode != "before") {
            return fail(&s.at, format!("{} {} at {:#x}: {} at {}:{} replaces that instruction; only a before row shares its address", s.kind, s.mode, s.pc, w.kind, w.at.0, w.at.1));
        }
    }
    let mut seen: HashMap<String, &Where> = HashMap::new();
    for h in &funcs {
        let k = match (h.addr, &h.symbol) {
            (Some(a), _) => format!("#{a}"),
            (None, Some(s)) => s.clone(),
            _ => unreachable!(),
        };
        if let Some(w) = seen.get(&k) {
            return fail(&h.at, format!("a second declaration of {} (the first at {}:{})", h.name, w.0, w.1));
        }
        seen.insert(k, &h.at);
    }
    let mut fns: HashMap<&str, &Where> = HashMap::new();
    for f in &funcs {
        if let Some(w) = fns.get(f.fname.as_str()) {
            return fail(&f.at, format!("{} replaces a second function (the first at {}:{})", f.fname, w.0, w.1));
        }
        fns.insert(&f.fname, &f.at);
    }
    let mut seen: HashMap<(&str, &str), &Where> = HashMap::new();
    for r in &replaced {
        if let Some(w) = seen.get(&(r.kind, r.symbol.as_str())) {
            return fail(&r.at, format!("{} declared again (the first at {}:{})", r.symbol, w.0, w.1));
        }
        seen.insert((r.kind, &r.symbol), &r.at);
    }
    let hle: HashMap<&str, &Replaced> = replaced.iter().filter(|r| r.kind == "HLE").map(|r| (r.symbol.as_str(), r)).collect();
    for r in &replaced {
        if r.kind == "HLE_EFFECTS" {
            if let Some(h) = hle.get(r.symbol.as_str()) {
                return fail(&r.at, format!("HLE_EFFECTS of {}, which HLE declares at {}:{}: its effects go there", r.symbol, h.at.0, h.at.1));
            }
        }
    }
    let mut seen: HashMap<&str, &Where> = HashMap::new();
    for a in &answers {
        if let Some(w) = seen.get(a.symbol.as_str()) {
            return fail(&a.at, format!("PATCH_ANSWER of {} again (the first at {}:{})", a.symbol, w.0, w.1));
        }
        seen.insert(&a.symbol, &a.at);
        let other = hle.get(a.symbol.as_str()).copied().or_else(|| replaced.iter().find(|r| r.kind == "HLE_EFFECTS" && r.symbol == a.symbol));
        if let Some(o) = other {
            return fail(&a.at, format!("PATCH_ANSWER of {}, which {} declares at {}:{}", a.symbol, o.kind, o.at.0, o.at.1));
        }
    }
    // (a function the image header names and the boundary calls: one name; at another address, an error below)
    let mut kept: Vec<ImageFn> = Vec::new();
    for f in image_fns {
        if !kept.iter().any(|k| k.name == f.name && k.addr == f.addr) {
            kept.push(f);
        }
    }
    let image_fns = kept;
    // (one symbol per name: the header's names (the data's and functions' aliases) in the whole
    // host, a stub (static) in its file and apart from the header's; one stub per function in a file)
    let mut names: HashMap<String, &Where> = HashMap::new();
    let all = data.iter().map(|d| (d.name.clone(), &d.at)).chain(image_fns.iter().map(|f| (f.name.clone(), &f.at)));
    for (n, w) in all {
        if let Some(o) = names.get(&n) {
            return fail(w, format!("{n} declared again (the first at {}:{})", o.0, o.1));
        }
        names.insert(n, w);
    }
    let mut stubs: HashMap<(&str, &str), &Where> = HashMap::new();
    let mut fns: HashMap<(&str, u64), &Where> = HashMap::new();
    for g in &guest_fns {
        if let Some(o) = names.get(&g.name).or_else(|| stubs.get(&(g.at.0.as_str(), g.name.as_str()))) {
            return fail(&g.at, format!("{} declared again (the first at {}:{})", g.name, o.0, o.1));
        }
        stubs.insert((&g.at.0, &g.name), &g.at);
        if let Some(a) = g.addr {
            if let Some(o) = fns.get(&(g.at.0.as_str(), a)) {
                return fail(&g.at, format!("a second GUEST_FN of {a:#x} in its file (the first at {}:{})", o.0, o.1));
            }
            fns.insert((&g.at.0, a), &g.at);
        }
    }
    let mut ps = PatchSet { sites, funcs, svcs, words, data, image_fns, guest_fns, game_fns, virtual_slots, slot_holds, redirects, ..Default::default() };
    // (dict by symbol: a later declaration of one kind would replace an earlier, but the checks above refuse those)
    for r in replaced {
        let m = match r.kind {
            "HLE" => &mut ps.hle,
            "NV" => &mut ps.nv,
            _ => &mut ps.declared,
        };
        m.insert(r.symbol.clone(), r);
    }
    for a in answers {
        ps.answers.insert(a.symbol.clone(), a);
    }
    Ok(ps)
}

/// the declarations of `files` (Game::sources), read as UTF-8 with replacement; named by their paths under `root`
pub fn scan(root: &Path, files: &[std::path::PathBuf]) -> Res<PatchSet> {
    let mut texts = Vec::new();
    for p in files {
        let b = crate::input::read(p).map_err(|e| format!("patch declarations: {}: {e}", p.display()))?;
        texts.push((crate::game::shown(root, p), String::from_utf8_lossy(&b).into_owned()));
    }
    scan_texts(&texts)
}

/// host_effects.HLE_ARGS: what an HLE'd function reads besides its declared reads (x0-x8, v0-v7, SP, x30)
const HLE_ARGS: u128 = 0x1FF | (0xFF << 36) | (1 << 31) | (1 << 30);

impl PatchSet {
    /// the set without the HLE, HLE_EFFECTS and PATCH_ANSWER declarations of other SDK majors than the image's;
    /// (the number left out)
    pub fn for_sdk(&mut self, major: u32) -> usize {
        let n = self.hle.len() + self.declared.len() + self.answers.len();
        self.hle.retain(|_, r| r.sdk.has(major));
        self.declared.retain(|_, r| r.sdk.has(major));
        self.answers.retain(|_, a| a.sdk.has(major));
        n - (self.hle.len() + self.declared.len() + self.answers.len())
    }
    /// the symbols HLE(...) and PATCH_ANSWER(...) replace
    pub fn hle_symbols(&self) -> BTreeSet<String> {
        self.hle.keys().chain(self.answers.keys()).cloned().collect()
    }
    /// the declaration of a hooked symbol's effects: its HLE, its declared effects, or its NVN proc's (by the proc's
    /// name: a C++-mangled NVN export is the same proc as the C one)
    fn effects_of(&self, symbol: &str) -> Option<&Replaced> {
        self.hle
            .get(symbol)
            .or_else(|| self.declared.get(symbol))
            .or_else(|| self.nv.get(crate::eden::nvn_proc_name(symbol).unwrap_or(symbol)))
    }
    /// host_effects' facts of a hooked symbol (stops, answer, clobbers, hle_reads)
    pub fn hle_fact(&self, symbol: &str) -> HleFact {
        let stops = if self.hle.contains_key(symbol) || self.answers.contains_key(symbol) || self.declared.contains_key(symbol) {
            false
        } else {
            match crate::eden::nvn_proc_name(symbol) {
                Some(p) => !self.nv.contains_key(p),
                None => true,
            }
        };
        let answer = self.answers.get(symbol).map(|a| (a.value & 0xFFFF_FFFF_FFFF_FFFF) as u64);
        let d = self.effects_of(symbol);
        // (host_effects.HLE_ARGS: x0-x8, v0-v7, SP, x30, and the declared reads)
        let mut reads: u128 = HLE_ARGS;
        if let Some(d) = d {
            for r in &d.reads {
                reads |= var_bit(r);
            }
        }
        HleFact(symbol.to_string(), stops, answer, d.is_some_and(|d| d.clobbers.is_some()), reads)
    }
    /// [symbol, value] of the answers
    pub fn answers(&self) -> Vec<(String, u64)> {
        self.answers.values().map(|a| (a.symbol.clone(), (a.value & 0xFFFF_FFFF_FFFF_FFFF) as u64)).collect()
    }
}

/// probes._var: xN, wN -> xN; sN, qN, vN -> vN; sp
pub fn var(a: &str) -> String {
    if a == "sp" {
        return "sp".into();
    }
    let (f, rest) = a.split_at(1);
    format!("{}{rest}", if f == "x" || f == "w" { "x" } else { "v" })
}

/// a guest variable's summary bit: xN N, sp 31, vN 36+N
pub fn var_bit(v: &str) -> u128 {
    if v == "sp" {
        return 1 << 31;
    }
    let n: u32 = v[1..].parse().unwrap_or_else(|_| panic!("register {v}"));
    if v.starts_with('x') {
        1 << n
    } else {
        1 << (36 + n)
    }
}

// ---- rows (patch_scan.rows, probes.Value / At)

#[derive(Clone, Debug)]
pub struct Row {
    pub at: Where,
    /// a Value probe (an instruction's result replaced), else an At row
    pub value: bool,
    pub pc: u64,
    pub word: u32,
    pub fname: String,
    pub args: Vec<String>,
    pub result: Option<String>,
    pub mode: String,
    pub io: Vec<String>,
    pub guest: Option<Guest>,
    /// its function, once resolved
    pub func: u64,
}

impl Row {
    /// (the guest variables the row reads, those it writes) (Value.effects, At.effects)
    pub fn effects(&self) -> (BTreeSet<String>, BTreeSet<String>) {
        if self.value {
            return (self.args.iter().map(|a| var(a.split('+').next().unwrap())).collect(), BTreeSet::new());
        }
        let mut reads = BTreeSet::new();
        for a in &self.args {
            if a.starts_with('#') {
                continue;
            }
            reads.insert(var(if let Some(m) = a.strip_prefix('[') { m.split('+').next().unwrap() } else { a }));
        }
        reads.extend(self.io.iter().map(|r| var(r)));
        let mut writes: BTreeSet<String> = self.io.iter().map(|r| var(r)).collect();
        if let Some(r) = &self.result {
            writes.insert(var(r));
        }
        (reads, writes)
    }
}

pub fn is_call(w: u32) -> bool {
    match ounce_decode::decode(w) {
        Some(i) => i.enc.template == "blr" || (i.enc.template == "b" && i.f(ounce_decode::Fld::op) == 1),
        None => false,
    }
}
fn is_tail(w: u32) -> bool {
    ounce_decode::decode(w).is_some_and(|i| i.enc.template == "br")
}

/// (Value probes and At rows) of the sites, in declaration order (patch_scan.rows)
pub fn rows(sites: &[Site]) -> Res<Vec<Row>> {
    let mut out = Vec::new();
    for s in sites {
        let callish = is_call(s.word) || is_tail(s.word);
        let value = s.mode == "instead" && !callish;
        if value {
            if s.guest.is_some() || !s.io.is_empty() {
                return fail(&s.at, "an instruction's result replaced (instead, not a call) takes no guest or io");
            }
            if s.result.is_none() {
                return fail(&s.at, "an instruction's result replaced (instead, not a call) names its destination as result");
            }
        }
        out.push(Row {
            at: s.at.clone(),
            value,
            pc: s.pc,
            word: s.word,
            fname: s.fname.clone(),
            args: s.args.clone(),
            result: s.result.clone(),
            mode: s.mode.clone(),
            io: s.io.clone(),
            guest: s.guest.clone(),
            func: 0,
        });
    }
    Ok(out)
}

/// each row's function over the plan's bodies (probes.resolve: a site in no function or in several stops)
pub fn resolve(rows: &mut [Row], bodies: &[(u64, &[u64])]) -> Res<()> {
    for r in rows.iter_mut() {
        // (a body's span first: most bodies are far from the pc)
        let mut hits: Vec<u64> = bodies
            .iter()
            .filter(|(_, p)| !p.is_empty() && p[0] <= r.pc && r.pc <= p[p.len() - 1] && p.binary_search(&r.pc).is_ok())
            .map(|(e, _)| *e)
            .collect();
        hits.sort_unstable();
        if hits.len() != 1 {
            return fail(&r.at, format!("{:#x} is in {}", r.pc, if hits.is_empty() {
                "no lifted function".to_string()
            } else {
                format!("more than one function: {}", hits.iter().map(|e| format!("f_{e:08x}")).collect::<Vec<_>>().join(", "))
            }));
        }
        r.func = hits[0];
    }
    Ok(())
}

/// the template's writes of a word (scratch-builder run)
fn template_run(w: u32) -> Option<(crate::ir::Function, crate::ir::BlockId)> {
    use crate::ir::{BKey, Builder, Function};
    let i = ounce_decode::decode(w)?;
    let crate::sem::Kind::Sem(t, _) = crate::sem::kind(&i) else { return None };
    let mut f = Function::new(0);
    let blk = f.block(BKey::Pc(0));
    {
        let mut b = Builder::new(&mut f);
        b.at(blk);
        t(&mut b, &i, 0x1000);
    }
    Some((f, blk))
}

const TERMINATORS: [&str; 9] = ["b", "bcond", "cbz", "tbz", "ret", "br", "blr", "udf", "exc"];

/// (register, bits) of the one general register the word writes as its Rd (probes.dest)
pub fn dest(w: u32) -> Option<(u32, u32)> {
    use ounce_decode::Fld;
    let i = ounce_decode::decode(w)?;
    if !i.has(Fld::Rd) || TERMINATORS.contains(&i.enc.template) {
        return None;
    }
    let (f, blk) = template_run(w)?;
    let rd = i.f(Fld::Rd);
    if f.written != 1u128 << rd {
        return None;
    }
    if i.has(Fld::sf) {
        return Some((rd, if i.f(Fld::sf) != 0 { 64 } else { 32 }));
    }
    let v = f.b(blk).defs[rd as usize]?;
    let z = matches!(f.v(v).op, crate::ir::Op::Cast(crate::ir::CastOp::Zext)) && f.ty(f.arg(v, 0)) == crate::ty::I32;
    Some((rd, if z { 32 } else { 64 }))
}

/// probes.CALLER_SAVED: x0-x18, v0-v7, v16-v31
fn caller_saved(v: &str) -> bool {
    let n: u32 = v[1..].parse().unwrap_or(99);
    (v.starts_with('x') && n < 19) || (v.starts_with('v') && (n < 8 || (16..32).contains(&n)))
}

/// the guest variables the word writes (probes._written)
fn written(w: u32) -> Res<BTreeSet<String>> {
    let i = ounce_decode::decode(w).ok_or("probes: a row's word does not decode")?;
    let t = i.enc.template;
    let mut out = BTreeSet::new();
    if (t == "b" && i.f(ounce_decode::Fld::op) != 0) || t == "blr" {
        out.insert("x30".to_string());
        out.extend((0..19).map(|k| format!("x{k}")));
        out.extend((0..8).chain(16..32).map(|k| format!("v{k}")));
        return Ok(out);
    }
    if matches!(t, "b" | "bcond" | "cbz" | "tbz" | "ret" | "br" | "udf" | "exc") {
        return Ok(out);
    }
    let (f, _) = template_run(w).ok_or("probes: a row's instruction has no template")?;
    for v in 0..crate::ir::NVARS as u8 {
        if f.written >> v & 1 != 0 {
            out.insert(crate::ir::var_name(v));
        }
    }
    Ok(out)
}

/// what is wrong with one row against its function (probes.errors); jt and entries as the lift passes them
/// one resolved row's errors over its function's (pcs, words); `original`: the game's word at the row's pc when a word
/// patch replaced it (word(...) asserts the game's code)
pub fn errors(r: &Row, pcs: &[u64], words: &[u32], original: Option<u32>, jt: Option<&HashMap<u64, Vec<u64>>>, entries: Option<&HashSet<u64>>) -> Res<Vec<String>> {
    let word = |pc: u64| pcs.binary_search(&pc).ok().map(|k| words[k]);
    let kind = if r.value { "Value" } else { "At" };
    match word(r.pc).and(original).or(word(r.pc)) {
        Some(w) if w == r.word => {}
        got => {
            return Ok(vec![format!(
                "{kind} f_{:08x} at {:#x} holds {}, not {:08x} (another game version?)",
                r.func,
                r.pc,
                got.map_or("nothing".to_string(), |w| format!("{w:08x}")),
                r.word
            )])
        }
    }
    let mut out = Vec::new();
    if r.value {
        let ok = |a: &str| {
            let (b, rest) = match a.split_once('+') {
                Some((b, k)) => (b, Some(k)),
                None => (a, None),
            };
            let digits = |s: &str| !s.is_empty() && s.chars().all(|c| c.is_ascii_digit());
            (b.starts_with('x') && digits(&b[1..]) && rest.is_none_or(digits)) || (b.starts_with('s') && digits(&b[1..]) && rest.is_none())
        };
        let bad: Vec<&String> = r.args.iter().filter(|a| !ok(a)).collect();
        if !bad.is_empty() {
            out.push(format!("Value at {:#x}: operands xN, add(xN, K) or sN, not {}", r.pc, bad.iter().map(|s| s.as_str()).collect::<Vec<_>>().join(", ")));
        }
        match dest(r.word) {
            None => out.push(format!("Value at {:#x}: the instruction writes no single general register Rd to replace", r.pc)),
            Some((rd, bits)) => {
                let want = format!("{}{rd}", if bits == 32 { "w" } else { "x" });
                if r.result.as_deref() != Some(want.as_str()) {
                    out.push(format!("Value at {:#x}: the result is {}, the instruction's destination is {want}", r.pc, r.result.as_deref().unwrap_or("None")));
                }
            }
        }
        return Ok(out);
    }
    let replace = r.mode == "instead";
    let before = r.mode == "before";
    if replace && !is_call(r.word) && !is_tail(r.word) {
        out.push(format!("At f_{:08x} replacing {:#x}: not a BL, BLR or BR", r.func, r.pc));
    }
    if replace && is_tail(r.word) && jt.is_some_and(|j| j.get(&r.pc).is_some_and(|t| !t.is_empty())) {
        out.push(format!("At f_{:08x} replacing {:#x}: a jump table's BR, not a tail call", r.func, r.pc));
    }
    if before {
        for (&pc, &w) in pcs.iter().zip(words) {
            if let Some(i) = ounce_decode::decode(w) {
                if crate::build::target(&i, pc) == Some(r.pc) {
                    out.push(format!("At f_{:08x} before {:#x}: a branch target (from {pc:#x})", r.func, r.pc));
                    break;
                }
            }
            if jt.is_some_and(|j| j.get(&pc).is_some_and(|t| t.contains(&r.pc))) {
                out.push(format!("At f_{:08x} before {:#x}: a jump-table target (the BR at {pc:#x})", r.func, r.pc));
                break;
            }
        }
        if r.pc != r.func && entries.is_some_and(|e| e.contains(&r.pc)) {
            out.push(format!("At f_{:08x} before {:#x}: another function's entry", r.func, r.pc));
        }
    }
    let wr = if before { BTreeSet::new() } else { written(r.word)? };
    let bad: Vec<String> = r.effects().1.into_iter().filter(|v| !caller_saved(v) && !wr.contains(v)).collect();
    if !bad.is_empty() {
        out.push(format!("At f_{:08x} at {:#x} writes {}: callee-saved, not written by the instruction", r.func, r.pc, bad.join(", ")));
    }
    Ok(out)
}

/// the rows as the lift reads them (the export's values / rows)
pub fn meta_rows(rows: &[Row]) -> (Vec<MetaValue>, Vec<MetaAt>) {
    let (mut v, mut a) = (Vec::new(), Vec::new());
    for r in rows {
        if r.value {
            v.push(MetaValue { pc: r.pc, word: r.word, fname: r.fname.clone(), args: r.args.clone(), result: r.result.clone().unwrap(), func: r.func });
        } else {
            a.push(MetaAt {
                pc: r.pc,
                word: r.word,
                fname: r.fname.clone(),
                mode: r.mode.clone(),
                args: r.args.clone(),
                result: r.result.clone(),
                io: r.io.clone(),
                guest: r.guest.as_ref().map(|g| match g {
                    Guest::Computed => serde_json::Value::String("computed".into()),
                    Guest::List(l) => serde_json::json!(l),
                }),
                func: r.func,
            });
        }
    }
    (v, a)
}

/// summary.rows: each pc's rows' declared reads and writes before and after its instruction (Value probes first, then
/// At rows, each in declaration order)
pub fn row_effects(rows: &[Row]) -> Vec<RowEffect> {
    // (before reads, after reads, before writes, after writes, guest calls (None: computed), replace, any)
    type Acc = (u128, u128, u128, u128, Option<Vec<u64>>, bool, bool);
    let mut by: BTreeMap<u64, Acc> = BTreeMap::new();
    let order = rows.iter().filter(|r| r.value).chain(rows.iter().filter(|r| !r.value));
    for r in order {
        let e = by.entry(r.pc).or_insert((0, 0, 0, 0, Some(Vec::new()), false, false));
        let (rd, wr) = r.effects();
        let (rm, wm) = (rd.iter().map(|v| var_bit(v)).sum::<u128>(), wr.iter().map(|v| var_bit(v)).sum::<u128>());
        if !r.value && r.mode == "after" {
            e.1 |= rm;
            e.3 |= wm;
        } else {
            e.0 |= rm;
            e.2 |= wm;
        }
        // (calls: the tuple of guest callees, or "computed" (None here) once any row's is)
        let guest = if r.value { None } else { r.guest.clone() };
        let computed_now = e.4.is_none();
        if matches!(guest, Some(Guest::Computed)) || computed_now {
            if guest.is_some() {
                e.4 = None;
            }
        } else if let Some(Guest::List(l)) = guest {
            if let Some(c) = &mut e.4 {
                c.extend(l);
            }
        }
        e.5 = e.5 || (!r.value && r.mode == "instead");
        e.6 = true;
    }
    by.into_iter()
        .map(|(pc, (bu, au, bd, ad, calls, repl, _))| {
            RowEffect(pc, bu, au, bd, ad, match calls {
                None => GuestCalls::Computed("computed".into()),
                Some(l) => GuestCalls::List(l),
            }, repl)
        })
        .collect()
}

// ---- PATCH_FUNC (patch_scan.funcs, check_funcs, summary.func_facts)

/// a body's hash as body(H) names it: the first 64 bits of the SHA-1 of its words (little-endian)
pub fn body_hash(words: &[u32]) -> u64 {
    use sha1::{Digest, Sha1};
    let mut h = Sha1::new();
    for w in words {
        h.update(w.to_le_bytes());
    }
    u64::from_be_bytes(h.finalize()[..8].try_into().unwrap())
}

/// {address: Func} of the PATCH_FUNCs (a PATCH_FUNC_SYM through the image's function exports), checked against the
/// plan's bodies: the first error stops with file:line
pub fn check_funcs<'a>(ps: &'a PatchSet, exports: &[(String, u64)], bodies: &dyn Fn(u64) -> Option<(Vec<u64>, Vec<u32>)>) -> Res<BTreeMap<u64, &'a Func>> {
    let (found, errs) = func_errors(ps, exports, bodies);
    if let Some((w, m)) = errs.first() {
        return fail(w, m);
    }
    Ok(found)
}

/// ({address: Func}, [(where, what is wrong)]) of the PATCH_FUNCs against the plan's bodies (patch_scan.func_errors)
pub fn func_errors<'a>(ps: &'a PatchSet, exports: &[(String, u64)], bodies: &dyn Fn(u64) -> Option<(Vec<u64>, Vec<u32>)>) -> (BTreeMap<u64, &'a Func>, Vec<(Where, String)>) {
    let ex: HashMap<&str, u64> = exports.iter().map(|(n, a)| (n.as_str(), *a)).collect();
    let mut found = BTreeMap::new();
    let mut errs: Vec<(Where, String)> = Vec::new();
    for f in &ps.funcs {
        let a = match &f.symbol {
            None => f.addr,
            Some(s) => ex.get(s.as_str()).copied(),
        };
        match a {
            Some(a) => {
                if let Some(o) = found.insert(a, f) {
                    errs.push((f.at.clone(), format!("{} at {a:#x}: {} ({}:{}) replaces it too", f.kind, o.kind, o.at.0, o.at.1)));
                }
            }
            None => errs.push((f.at.clone(), format!("{}: the image exports no {}", f.kind, f.symbol.as_deref().unwrap_or("")))),
        }
    }
    for (&a, f) in &found {
        let b = bodies(a);
        let (pcs, words) = match b {
            Some((p, w)) if p.first() == Some(&a) => (p, w),
            _ => {
                errs.push((f.at.clone(), format!("{} at {a:#x}: no lifted function there", f.kind)));
                continue;
            }
        };
        let _ = pcs;
        if let Some(w) = f.word.filter(|&w| words[0] != w) {
            errs.push((f.at.clone(), format!("PATCH_FUNC at {a:#x}: the function's first word is {:#010x}, not {w:#010x}", words[0])));
        } else if let Some(h) = f.body.filter(|&h| body_hash(&words) != h) {
            errs.push((f.at.clone(), format!(
                "PATCH_FUNC at {a:#x}: the function's body is body({:#018x}), not body({h:#018x}) ({} instructions)",
                body_hash(&words),
                words.len()
            )));
        }
    }
    (found, errs)
}

/// the PATCH_FUNCs' facts as the summaries take them (summary.func_facts) and their names
pub fn func_facts(found: &BTreeMap<u64, &Func>) -> (Vec<PatchDecl>, Vec<(u64, String, String)>) {
    let decls = found
        .iter()
        .map(|(&e, f)| {
            let reads: BTreeSet<String> = f.args.iter().map(|a| var(a)).collect();
            PatchDecl(e, reads.iter().map(|v| var_bit(v)).sum(), f.result.as_deref().map_or(0, result_bits), f.orig)
        })
        .collect();
    let names = found.iter().map(|(&e, f)| (e, f.name.clone(), f.orig_name.clone())).collect();
    (decls, names)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn err(text: &str) -> String {
        scan_texts(&[("t.c".into(), text.into())]).unwrap_err()
    }

    #[test]
    fn scans_a_site_and_a_replacement() {
        let ps = scan_texts(&[(
            "t.c".into(),
            "/* x */ PATCH_AT(0x80001000, word(0x94000010), after, none, f, x0, ld(sp, 0x10), k(3)) { }\n\
             HLE(_ZN2nn2oe1fEv, reads(x9, \"why\")) { }\nPATCH_ANSWER(g, 1, \"why\");"
                .into(),
        )])
        .unwrap();
        assert_eq!(ps.sites[0].args, vec!["x0", "[sp+0x10]", "#3"]);
        assert_eq!(ps.hle["_ZN2nn2oe1fEv"].reads, vec!["x9"]);
        assert_eq!(ps.hle_symbols().len(), 2);
    }

    #[test]
    fn a_declaration_of_other_sdks_is_left_out() {
        let mut ps = scan_texts(&[(
            "t.c".into(),
            "HLE(a, sdk(22)) { }\nHLE(b, reads(x9, \"why\"), sdk(19, 20)) { }\nPATCH_ANSWER(c, 1, \"why\", sdk(22));\nHLE(d) { }".into(),
        )])
        .unwrap();
        assert_eq!(ps.hle["b"].sdk, SdkRange(19, 20));
        assert_eq!(ps.clone().for_sdk(22), 1);
        assert_eq!(ps.for_sdk(20), 2);
        assert_eq!(ps.hle_symbols().into_iter().collect::<Vec<_>>(), vec!["b", "d"]);
        assert_eq!(err("HLE(a, sdk(22, 20)) { }"), "patch declarations: t.c:1: sdk(min) or sdk(min, max): the SDK majors the declaration belongs to");
        assert_eq!(err("PATCH_ANSWER(c, 1, \"why\", 22);"), "patch declarations: t.c:1: PATCH_ANSWER(symbol, value, \"why\", [sdk(...)])");
        assert_eq!(err("NV(nvnFoo, sdk(22)) { }"), "patch declarations: t.c:1: NV takes no sdk(...): a proc the image lacks is never asked for");
    }

    #[test]
    fn the_boundary_rows_of_nothing_to_check() {
        // (a code pointer of no known target and a virtual function of a class of GUEST_CLASS(): counted, not checked)
        let h = "kind\tlabel\taddress\tresult\tregisters\tstack\tsymbol\tsignature\tdeclared\n";
        let text = format!(
            "{h}code\t-\t0x00000000\tnone\tx0\t0\tgsys::Run\tvoid (engine::GuestCode)\ta.h:1\n\
             virtual\t-+0x18\t0x00000000\tnone\tx0\t0\tgsys::Item::Begin\tvoid ()\ta.h:2\n\
             virtual\tvt_item+0x20\t0x84c81020\tnone\tx0\t0\tgsys::Item::Draw\tvoid ()\ta.h:3\n"
        );
        let rows = boundary_rows(&text, "b.tsv").unwrap();
        assert!(rows.calls.is_empty());
        assert_eq!(rows.virtuals.len(), 1);
        assert_eq!((rows.virtuals[0].0.addr, rows.virtuals[0].1), (Some(0x84c81020), 0x20));
    }

    #[test]
    fn a_file_without_declarations_is_read() {
        assert_eq!(err("int f(void) { return '; }"), "patch declarations: t.c:1: a literal that does not end");
    }

    #[test]
    fn a_cpp_file_is_read() {
        // (digit separators, raw strings, namespaces and extern "C" blocks; a class and a function are no file scope)
        let ps = scan_texts(&[(
            "t.cpp".into(),
            "constexpr int kA = 1'000'000, kB = 0xFF'FF;\nconst char* kText = R\"x(HLE(no) \"{\n)\" )x\";\nnamespace a::b {\nstruct S { int v{1}; };\n\
             namespace {\nHLE(f) { if (kA) { } }\n}  // namespace\nextern \"C\" {\nHLE(g) { }\n}\n}\nPATCH_ANSWER(h, 1, \"why\");"
                .into(),
        )])
        .unwrap();
        assert_eq!(ps.hle_symbols().into_iter().collect::<Vec<_>>(), vec!["f", "g", "h"]);
        assert_eq!((ps.hle["f"].at.1, ps.answers["h"].at.1), (7, 13));
        assert!(err("namespace a { struct S { HLE(f) }; }").contains("stand at file scope"));
        assert!(err("namespace a { }\nvoid f() { HLE(g) }").contains("stand at file scope"));
        assert!(err("auto s = R\"(x\";").contains("a raw string that does not end"));
        assert!(scan_texts(&[("a.hpp".into(), "HLE(f) { }".into())]).unwrap_err().contains("in a header"));
    }

    #[test]
    fn directives_after_a_comment() {
        // (a comment is one space (C's phase 3): a # after one that began a line starts a directive, after one that
        // follows a token on its line not, its newlines notwithstanding; as cpp)
        assert_eq!(err("/* a\n */ #if X\nHLE(f) {}\n#endif"), "patch declarations: t.c:3: HLE inside conditional compilation (#if at line 2)");
        let ps = scan_texts(&[("t.c".into(), "int a; /* a\n */ #if X\nHLE(f) {}".into())]).unwrap();
        assert!(ps.hle.contains_key("f"));
    }

    #[test]
    fn identifiers_and_numbers_are_ascii() {
        let t = tokens("a\u{e9}b 1\u{b2}", "t.c").unwrap();
        let texts: Vec<&str> = t.iter().map(|t| t.text.as_str()).collect();
        assert_eq!(texts, vec!["a", "\u{e9}", "b", "1", "\u{b2}"]);
    }

    #[test]
    fn errors_name_file_and_line() {
        assert_eq!(err("\n#if X\nHLE(f) {}\n#endif"), "patch declarations: t.c:3: HLE inside conditional compilation (#if at line 2)");
        assert_eq!(err("void g(void) { HLE(f); }"), "patch declarations: t.c:1: HLE inside a function or an initializer: declarations stand at file scope");
        assert_eq!(err("HLE /* open"), "patch declarations: t.c:1: a comment that does not end");
        assert_eq!(err("PATCH_ANSWER(f, 1, \"why\");\nPATCH_ANSWER(f, 2, \"why\");"), "patch declarations: t.c:2: PATCH_ANSWER of f again (the first at t.c:1)");
        assert_eq!(err("HLE_EFFECTS(f);"), "patch declarations: t.c:1: HLE_EFFECTS without an effect");
        assert_eq!(
            err("PATCH_AT(1, word(2), sideways, none, f);"),
            "patch declarations: t.c:1: mode: after, before or instead, not sideways"
        );
        assert_eq!(err("PATCH_AT(1, 2, after, none, f);"), "patch declarations: t.c:1: the instruction word is written word(0x...), not '2'");
        assert_eq!(err("PATCH_AT(1, word(2), after, none, f, x31);"), "patch declarations: t.c:1: unknown operand x31");
        assert_eq!(
            err("PATCH_AT_SITE(1, word(2), after, none, f, x0);"),
            "patch declarations: t.c:1: PATCH_AT_SITE of f before or without its PATCH_AT"
        );
        assert_eq!(err("#define MINE(x) HLE(x)"), "patch declarations: t.c:1: a declaration made by another macro (#define MINE)");
        assert_eq!(
            err("PATCH_FUNC_SYM(s, aapcs, x0, f, guest(0x10), x0);"),
            "patch declarations: t.c:1: guest(...) is a PATCH_AT's: a function calls guest code through a GUEST_FN without it"
        );
    }

    #[test]
    fn hle_reads_are_a_union() {
        // (a declared read of an argument register is the argument register, not a carry into the next bit)
        let ps = scan_texts(&[("t.c".into(), "HLE(f, reads(x0, x9, \"why\")) { }".into())]).unwrap();
        assert_eq!(ps.hle_fact("f").4, HLE_ARGS | 1 << 9);
    }

    #[test]
    fn svcs_by_number() {
        let ps = scan_texts(&[("t.c".into(), "SVC(0x01, SetHeapSize, 2, 2) { } SVC(0x2A, Flush, 0, 1) { }".into())]).unwrap();
        assert_eq!(ps.svcs.keys().copied().collect::<Vec<_>>(), vec![0x01, 0x2A]);
        assert_eq!((ps.svcs[&1].name.as_str(), ps.svcs[&1].inputs, ps.svcs[&1].results), ("SetHeapSize", 2, 2));
        for (text, msg) in [
            ("SVC(0x1, A, 0, 1) { }", "two upper-case hex digits, 0x01"),
            ("SVC(0x2a, A, 0, 1) { }", "two upper-case hex digits, 0x2A"),
            ("SVC(0x01, A, 9, 1) { }", "0 to 8"),
            ("SVC(0x01, A, 0) { }", "SVC(number, name, inputs, results)"),
            ("SVC(0x01, A, 0, 1) { } SVC(0x01, B, 0, 1) { }", "svc 0x01 declared again (the first at t.c:1)"),
        ] {
            let err = scan_texts(&[("t.c".into(), text.into())]).unwrap_err();
            assert!(err.contains(msg), "{text}: {err}");
        }
    }

    #[test]
    fn the_boundarys_sdk_functions_and_supervisor_calls() {
        let h = "kind\tlabel\taddress\tresult\tregisters\tstack\tsymbol\tsignature\tdeclared\n";
        let inv = |rows: &str| ("b.tsv".to_string(), format!("{h}{rows}"));
        let text = "sdk\t_ZN2nn2oe3GetEv\t0x00000000\tw0\t-\t0\tnn::oe::Get\tint()\tlibs/include/nn/oe.h:3\n\
                    sdk\t_ZN2nn2oe3SetEv sdk(19,20) clobbers\t0x00000000\tnone\tx0\t0\tnn::oe::Set\tvoid(void *)\tlibs/include/nn/oe.h:4\n\
                    answer\t_ZN2nn2oe2IsEv=0x1 sdk(22)\t0x00000000\tw0\t-\t0\tnn::oe::Is\tbool()\tlibs/include/nn/oe.h:5\n\
                    svc\t0x0E\t0x00000000\tx0_x2\tw2\t0\tguest::GetThreadCoreMask\tunsigned int()\tlibs/include/guest/svc.h:6\n\
                    svc\t0x2A\t0x00000000\tnone\t-\t0\tguest::Flush\tvoid()\tlibs/include/guest/svc.h:7\n";
        let mut ps = scan_texts(&[inv(text)]).unwrap();
        // (the same facts as the declarations in a source give)
        let c = "HLE(_ZN2nn2oe3GetEv) {}\nHLE(_ZN2nn2oe3SetEv, sdk(19, 20), clobbers(\"why\")) {}\nPATCH_ANSWER(_ZN2nn2oe2IsEv, 1, \"why\", sdk(22));\n\
                 SVC(0x0E, GetThreadCoreMask, 3, 3) {}\nSVC(0x2A, Flush, 0, 0) {}";
        let mut same = scan_texts(&[("t.c".into(), c.into())]).unwrap();
        for major in [22, 20] {
            for s in ["_ZN2nn2oe3GetEv", "_ZN2nn2oe3SetEv", "_ZN2nn2oe2IsEv"] {
                assert_eq!(format!("{:?}", ps.hle_fact(s)), format!("{:?}", same.hle_fact(s)), "{s}");
            }
            let mut other = ps.clone();
            assert_eq!(other.for_sdk(major), 1);
        }
        assert_eq!((ps.for_sdk(22), same.for_sdk(22)), (1, 1));
        assert_eq!((ps.hle_symbols(), ps.answers()), (same.hle_symbols(), same.answers()));
        let svcs = |p: &PatchSet| p.svcs.values().map(|s| (s.number, s.inputs, s.results)).collect::<Vec<_>>();
        assert_eq!(svcs(&ps), svcs(&same));
        // (one declaration a function, in a header or in a source)
        assert!(scan_texts(&[inv(text), ("t.c".into(), "HLE(_ZN2nn2oe3GetEv) {}".into())]).unwrap_err().contains("_ZN2nn2oe3GetEv declared again"));
        assert!(scan_texts(&[inv(text), ("t.c".into(), "SVC(0x2A, F, 0, 0) {}".into())]).unwrap_err().contains("svc 0x2A declared again"));
        assert!(scan_texts(&[inv("sdk\ta=0x1\t0\tnone\t-\t0\ta\tb\tc:1")]).unwrap_err().contains("an answer row's label"));
        assert!(scan_texts(&[inv("sdk\ta other\t0\tnone\t-\t0\ta\tb\tc:1")]).unwrap_err().contains("a symbol, then"));
        // (a caller's address: x30 after the arguments of a patch; an SDK function that walks the frames reads x29)
        let ps = scan_texts(&[inv("replace\tt_a\t0x80000010\tnone\tx1,x30\t0\ta\tvoid()\tc.h:1\nreplace\tt_b\t0x80000020\tw0\tx30\t16\tb\tint()\tc.h:2\nsdk\tt_c clobbers reads(x29)\t0\tnone\t-\t0\tc\tvoid()\tc.h:3\n")]).unwrap();
        assert_eq!(ps.funcs.iter().map(|f| f.args.join(",")).collect::<Vec<_>>(), ["x1,x30", "sp,x30"]);
        assert_eq!((ps.hle["t_c"].reads.clone(), ps.hle["t_c"].clobbers.is_some()), (vec!["x29".to_string()], true));
        assert!(scan_texts(&[inv("guest_call\tt_a\t0x80000010\tnone\tx1,x30\t0\ta\tvoid()\tc.h:1")]).unwrap_err().contains("no argument's register"));
        assert!(scan_texts(&[inv("svc\t0x01\t0\tnone\ts0\t0\ta\tb\tc:1")]).unwrap_err().contains("registers x0 to x7"));
    }

    #[test]
    fn nv_effects_of_a_mangled_export() {
        let ps = scan_texts(&[("t.c".into(), "NV(nvnFooBar, clobbers(\"why\")) { }".into())]).unwrap();
        for s in ["nvnFooBar", "_Z9nvnFooBarP9NVNdevice"] {
            let f = ps.hle_fact(s);
            assert!(!f.1 && f.3, "{s}: an NV proc, clobbering");
        }
    }

    #[test]
    fn numbers_as_python_reads_them() {
        assert_eq!(py_int("0x10u"), Some(16));
        assert_eq!(py_int("010"), None);
        assert_eq!(py_int("1_000"), Some(1000));
    }

    /// the one row of a declaration, at its function func
    fn row(decl: &str, func: u64) -> Row {
        let ps = scan_texts(&[("runtime/t.c".into(), format!("{decl} {{}}"))]).unwrap();
        let mut r = rows(&ps.sites).unwrap().remove(0);
        r.func = func;
        r
    }

    #[test]
    fn the_hosts_rows_are_sites_the_lift_takes() {
        // (the rows' table: every row's word decodes, and an At row follows no branch unless it runs
        // before it, follows a call that returns, or replaces a call or a tail call)
        let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("../..");
        let game = crate::game::Game::load(&root.join("games/oot")).unwrap();
        let ps = scan(&root, &game.sources(&root).unwrap()).unwrap();
        let rs = rows(&ps.sites).unwrap();
        assert!(rs.iter().filter(|r| !r.value).count() > 100);
        assert!(rs.iter().any(|r| r.value));
        for r in &rs {
            let i = ounce_decode::decode(r.word).unwrap_or_else(|| panic!("{:#x}: its word does not decode", r.pc));
            let branch = TERMINATORS.contains(&i.enc.template);
            assert!(r.value || r.mode == "before" || !branch || is_call(r.word) || (r.mode == "instead" && is_tail(r.word)), "{:#x} is a branch", r.pc);
            assert!((r.at.0.starts_with("runtime/") || r.at.0.starts_with("games/oot/patches/")) && r.at.1 > 0, "{:?}", r.at);
        }
    }

    #[test]
    fn a_word_or_an_instruction_that_differs_stops() {
        let r = row("PATCH_AT(0x80001004, word(0x8b020020), after, x0, f, x0, x1)", 0x8000_1000);
        let (pcs, words) = (vec![0x8000_1000, 0x8000_1004], vec![0xd503_201f, 0x8b02_0020]);
        assert!(errors(&r, &pcs, &words, None, None, None).unwrap().is_empty());
        let e = errors(&r, &pcs, &[0xd503_201f, 0x8b02_0021], None, None, None).unwrap();
        assert!(e[0].contains("another game version"), "{e:?}");
        let e = errors(&r, &pcs[..1], &words[..1], None, None, None).unwrap();
        assert!(e[0].contains("holds nothing"), "{e:?}");
    }

    #[test]
    fn before_a_branch_target_a_jump_table_target_or_an_entry_is_refused() {
        // cbz w0, +8; nop; ret
        let (pcs, words) = (vec![0x8000_3000, 0x8000_3004, 0x8000_3008], vec![0x3400_0040, 0xd503_201f, 0xd65f_03c0]);
        let r = row("PATCH_AT(0x80003004, word(0xd503201f), before, none, t_none, x0)", 0x8000_3000);
        assert!(errors(&r, &pcs, &words, None, Some(&HashMap::new()), Some(&HashSet::new())).unwrap().is_empty());
        let r = row("PATCH_AT(0x80003008, word(0xd65f03c0), before, none, t_none, x0)", 0x8000_3000);
        let e = errors(&r, &pcs, &words, None, Some(&HashMap::new()), Some(&HashSet::new())).unwrap();
        assert!(e[0].contains("a branch target"), "{e:?}");
        // br x16; nop; ret
        let (pcs, words) = (vec![0x8000_4000, 0x8000_4004, 0x8000_4008], vec![0xd61f_0200, 0xd503_201f, 0xd65f_03c0]);
        let r = row("PATCH_AT(0x80004004, word(0xd503201f), before, none, t_none, x0)", 0x8000_4000);
        let entry = HashSet::from([0x8000_4000]);
        assert!(errors(&r, &pcs, &words, None, Some(&HashMap::new()), Some(&entry)).unwrap().is_empty());
        let jt = HashMap::from([(0x8000_4000, vec![0x8000_4004, 0x8000_4008])]);
        let e = errors(&r, &pcs, &words, None, Some(&jt), Some(&entry)).unwrap();
        assert!(e[0].contains("jump-table target"), "{e:?}");
        let e = errors(&r, &pcs, &words, None, Some(&HashMap::new()), Some(&HashSet::from([0x8000_4000, 0x8000_4004]))).unwrap();
        assert!(e[0].contains("another function's entry"), "{e:?}");
        let r = row("PATCH_AT(0x80004000, word(0xd61f0200), before, none, t_none, x0)", 0x8000_4000);
        assert!(errors(&r, &pcs, &words, None, Some(&HashMap::new()), Some(&entry)).unwrap().is_empty());
    }

    #[test]
    fn a_value_probes_result_is_its_instructions_destination() {
        assert_eq!(dest(0x1e38_000c), Some((12, 32))); // fcvtzs w12, s0
        assert_eq!(dest(0x9e38_000c), Some((12, 64))); // fcvtzs x12, s0
        assert_eq!(dest(0xd280_054d), Some((13, 64))); // mov x13, #42
        assert_eq!(dest(0x5280_054d), Some((13, 32))); // mov w13, #42
        assert_eq!(dest(0x8b02_0020), Some((0, 64))); // add x0, x1, x2
        assert_eq!(dest(0xf900_0020), None); // str x0, [x1]
        assert_eq!(dest(0xd65f_03c0), None); // ret
        assert_eq!(dest(0xab02_0020), None); // adds x0, x1, x2: the flags too
        let (pcs, words) = (vec![0x1000], vec![0x1e38_000c]);
        for (res, ok) in [("w12", true), ("x12", false), ("w13", false)] {
            let r = row(&format!("PATCH_AT(0x1000, word(0x1e38000c), instead, {res}, t_v, s0)"), 0x1000);
            assert!(r.value);
            assert_eq!(errors(&r, &pcs, &words, None, None, None).unwrap().is_empty(), ok, "{res}");
        }
        let r = row("PATCH_AT(0x1000, word(0x1e38000c), instead, w12, t_v, w1)", 0x1000);
        assert!(errors(&r, &pcs, &words, None, None, None).unwrap()[0].contains("operands"));
        let r = row("PATCH_AT(0x1000, word(0xf9000020), instead, w0, t_v, x1)", 0x1000);
        assert!(errors(&r, &pcs, &[0xf900_0020], None, None, None).unwrap()[0].contains("no single general register"));
    }

    #[test]
    fn image_names_and_typed_calls() {
        let h = "IMAGE_DATA(0x84e5e258, uint64_t, g_a);\nIMAGE_FN(0x8002a580, f_b);\nIMAGE_DATA(0x84c227d0, const T, t_b);";
        let c = "GUEST_FN(0x831cd830, x0, len_a, as(x0, uint64_t, p));\nGUEST_FN_PTR(proc, s0_s3, as(w2, uint32_t, n));";
        let ps = scan_texts(&[("g/image.h".into(), h.into()), ("g/p.c".into(), c.into())]).unwrap();
        assert_eq!((ps.data.len(), ps.image_fns.len(), ps.guest_fns.len()), (2, 1, 2));
        assert_eq!(ps.data[1].ty, "const T");
        assert_eq!(ps.guest_fns[0].reads(), 1);
        assert_eq!(ps.guest_fns[1].writes(), 0xF << 36);
        let e = |files: &[(&str, &str)]| scan_texts(&files.iter().map(|(a, b)| (a.to_string(), b.to_string())).collect::<Vec<_>>()).unwrap_err();
        // (the boundary's inventory: a guest call names f_<label> and has its registers checked; its results a run of registers)
        let inv = "# x\nkind\tlabel\taddress\tresult\tregisters\tstack\tsymbol\tsignature\tdeclared\n\
                   guest_call\tb\t0x8002a580\ts0_s2\tx0,w1,s0\t0\tgsys::B\tV(void *, u32, float)\tlibs/include/b.h:3\n\
                   guest_call\tc\t0x8002a590\tnone x8\tx0,x8\t16\tgsys::C\tBig(void *)\tlibs/include/b.h:4\n";
        let g = scan_texts(&[("games/g/boundary.tsv".into(), inv.into())]).unwrap();
        assert_eq!((g.image_fns.len(), g.game_fns[0].name.as_str(), g.game_fns[0].reads(), g.game_fns[0].writes()), (2, "f_b", 1 | 2 | 1 << 36, 7 << 36));
        assert_eq!((g.game_fns[1].result.as_deref(), g.game_fns[1].reads(), g.game_fns[1].writes()), (None, 1 | 1 << 8, 0));
        assert!(g.game_fns[0].at.0.contains("libs/include/b.h:3"), "{:?}", g.game_fns[0].at);
        // (a patch's rows: a PATCH_FUNC by its label's entry, a hook's with the game's body as orig; a call of a patched
        // function too)
        let inv = "kind\tlabel\taddress\tresult\tregisters\tstack\tsymbol\tsignature\tdeclared\n\
                   replace\tb\t0x8002a580\tw0\tx0,s0\t0\thrhost::B\tunsigned int(void *, float)\thrhost/b.h:3\n\
                   guest_call\tb\t0x8002a580\tw0\tx0,s0\t0\tgsys::B\tunsigned int(void *, float)\tlibs/include/b.h:3\n\
                   hook\tc\t0x8002a590\tnone\tx0\t0\thrhost::C\tengine::PatchResult(void *)\thrhost/b.h:4\n\
                   wrap\td\t0x8002a5a0\tw0\tx0,x1\t0\thrhost::D\tbool(void *, int, engine::Original<bool (void *, int)>)\thrhost/b.h:5\n";
        let g = scan_texts(&[("games/g/boundary.tsv".into(), inv.into())]).unwrap();
        assert_eq!((g.funcs.len(), g.image_fns.len(), g.game_fns.len()), (3, 1, 4));
        let w = &g.funcs[2];
        assert_eq!((w.kind, w.name.as_str(), w.orig_name.as_str(), w.result.as_deref(), w.orig, w.args.join(",")), ("GUEST_WRAP", "hos_wrap_d", "hos_orig_d", Some("w0"), true, "x0,x1".into()));
        let (r, h) = (&g.funcs[0], &g.funcs[1]);
        assert_eq!((r.kind, r.addr, r.name.as_str(), r.result.as_deref(), r.orig, r.args.join(",")), ("GUEST_REPLACE", Some(0x8002a580), "hos_replace_b", Some("w0"), false, "x0,s0".into()));
        assert_eq!((h.kind, h.name.as_str(), h.orig_name.as_str(), h.result.as_deref(), h.orig), ("GUEST_HOOK", "hos_hook_c", "hos_orig_c", None, true));
        assert_eq!((r.word, r.body), (None, None));
        // (a patch with arguments on the stack reads SP: its callers keep it in the context, as for a PATCH_FUNC's sp)
        let inv = "kind\tlabel\taddress\tresult\tregisters\tstack\tsymbol\tsignature\tdeclared\n\
                   replace\tm\t0x8002a580\tw0\tx0,x1,x2,x3,x4,x5,x6,x7\t16\thrhost::M\tbool(u64, u64, u64, u64, u64, u64, u64, u64, u64)\thrhost/b.h:6\n";
        let g = scan_texts(&[("games/g/boundary.tsv".into(), inv.into())]).unwrap();
        assert_eq!(g.funcs[0].args.join(","), "x0,x1,x2,x3,x4,x5,x6,x7,sp");
        assert_eq!(g.game_fns[0].reads(), 0xff);
        let bad = |row: &str| e(&[("b.tsv", &format!("kind\tlabel\taddress\tresult\tregisters\tstack\tsymbol\tsignature\tdeclared\n{row}"))]);
        // (a replacement's pair x0_x1: both written; another run, or a hook's pair, is refused)
        let pair = scan_texts(&[("b.tsv".into(), "kind\tlabel\taddress\tresult\tregisters\tstack\tsymbol\tsignature\tdeclared\nreplace\tb\t0x8002a580\tx0_x1\tx0\t0\tB\tv()\tb.h:1".into())]).unwrap();
        assert_eq!(pair.game_fns[0].writes(), 3);
        assert_eq!(func_facts(&pair.funcs.iter().map(|f| (f.addr.unwrap(), f)).collect()).0[0].2, 3);
        assert!(bad("replace\tb\t0x8002a580\ts0_s1\tx0\t0\tB\tv()\tb.h:1").contains("one register"));
        assert!(bad("hook\tb\t0x8002a580\tx0_x1\tx0\t0\tB\tv()\tb.h:1").contains("one register"));
        assert!(bad("replace\tb\t0x8002a580\tnone\tx0\t0\tB\tv()\tb.h:1\nhook\tc\t0x8002a580\tnone\tx0\t0\tC\tv()\tb.h:2").contains("patched twice"));
        assert!(bad("guest_call\tb\t0x8002a580\tnone\tx0,w0\t0\tB\tv()\tb.h:1").contains("given twice"));
        assert!(bad("guest_call\tb\t0x8002a580\ts1_s2\tx0\t0\tB\tv()\tb.h:1").contains("the result s1_s2"));
        assert!(bad("replace\tb\t0x8002a580\tnone\tx0\tsome\tB\tv()\tb.h:1").contains("the stack some"));
        assert!(bad("guest_call\tf_8002a580\t0x8002a580\tnone\tx0\t0\tB\tv()\tb.h:1").contains("label the function"));
        assert!(e(&[("p.c", "IMAGE_FN(0x80001000, f_x);")]).contains("one image header"));
        assert!(e(&[("a.h", "IMAGE_FN(0x80001000, f_x);"), ("b.h", "IMAGE_FN(0x80001004, f_y);")]).contains("image_symbols), a.h"));
        assert!(e(&[("a.h", "GUEST_FN(0x80001000, x0, f, as(x0, uint64_t, a));")]).contains("in a header"));
        assert!(e(&[("a.h", "IMAGE_FN(0x80001000, f_80001000);")]).contains("f_<label>, not f_<address>"));
        assert!(e(&[("p.c", "GUEST_FN(0x80001000ull, x0, f);")]).contains("eight lower-case hex digits"));
        assert!(e(&[("p.c", "GUEST_FN(0x80001000, x1, f);")]).contains("result: none, x0"));
        assert!(e(&[("p.c", "GUEST_FN(0x80001000, x0, f, x0);")]).contains("as(reg, type, name)"));
        assert!(e(&[("p.c", "GUEST_FN(0x80001000, x0, f, as(x9, uint64_t, a));")]).contains("x0-x8"));
        assert!(e(&[("p.c", "GUEST_FN(0x80001000, x0, f, as(x0, uint64_t, a), as(w0, uint32_t, b));")]).contains("twice"));
        assert!(e(&[("p.c", "GUEST_FN(0x80001000, x0, f);\nGUEST_FN(0x80001000, x0, g);")]).contains("a second GUEST_FN of 0x80001000 in its file"));
        scan_texts(&[("p.c".into(), "GUEST_FN(0x80001000, x0, f);".into()), ("q.c".into(), "GUEST_FN(0x80001000, x0, f);".into())]).unwrap();
        assert!(e(&[("a.h", "IMAGE_FN(0x80001000, f_x);"), ("p.c", "GUEST_FN_PTR(f_x, none);")]).contains("f_x declared again"));
        scan_texts(&[("p.c".into(), "PATCH_AT(0x80001000, word(0x1), before, none, f, guest(computed), x0) {}".into())]).unwrap();
        let cxx = scan_texts(&[(
            "g/image.h".into(),
            "IMAGE_ALIAS(0x84e5e258, gsys::HeightMapParamTypeId);\nIMAGE_ALIAS(0x84e5e260, agl::utl::Foo);\n\
             IMAGE_ALIAS(0x84e5e268, \"?foo@bar@@YAXXZ\");\nIMAGE_DATA(0x84e5e270, uint64_t, gsys::Bar);"
                .into(),
        )])
        .unwrap();
        assert_eq!(
            cxx.data.iter().map(|d| d.name.as_str()).collect::<Vec<_>>(),
            vec!["_ZN4gsys20HeightMapParamTypeIdE", "_ZN3agl3utl3FooE", "?foo@bar@@YAXXZ", "_ZN4gsys3BarE"]
        );
        assert_eq!(crate::gen::llvm_sym("_ZN4gsys3BarE"), "@_ZN4gsys3BarE");
        assert_eq!(crate::gen::llvm_sym("?foo@bar@@YAXXZ"), "@\"?foo@bar@@YAXXZ\"");
    }

    #[test]
    fn hash_of_a_body() {
        // (sha1 of 4 zero bytes: 9069ca78e7450a28...)
        assert_eq!(body_hash(&[0]), 0x9069ca78e7450a28);
    }
}

/// the platform's facts (ounce/lift/data/horizon.toml)
#[derive(serde::Deserialize, Debug)]
pub struct Horizon {
    pub setjmp_names: Vec<String>,
    #[serde(default)]
    pub longjmp_names: Vec<String>,
    pub noreturn_names: Vec<String>,
    pub noreturn_parts: Vec<String>,
    pub os_namespaces: Vec<String>,
}

impl Horizon {
    pub fn load(root: &Path) -> Res<Horizon> {
        let p = root.join("ounce/lift/data/horizon.toml");
        let t = crate::input::read_to_string(&p).map_err(|e| format!("{}: {e}", p.display()))?;
        toml::from_str(&t).map_err(|e| format!("{}: {e}", p.display()))
    }
}

// ---- the build's cross-check: the records the compiler made of the declarations against the scan

/// the bytes of an object's sections named `name` (none: empty): a 64-bit ELF object, or an x86-64 COFF one (Windows)
fn elf_sections(path: &Path, name: &[u8]) -> Res<Vec<u8>> {
    let data = crate::input::read(path).map_err(|e| format!("patch declarations: {}: {e}", path.display()))?;
    if data.len() >= 20 && data[..2] == [0x64, 0x86] {
        return Ok(coff_sections(&data, name));
    }
    if data.len() < 0x40 || &data[..4] != b"\x7fELF" || data[4] != 2 {
        return Err(format!("patch declarations: {} is neither a 64-bit ELF object nor an x86-64 COFF one", path.display()));
    }
    let u16_at = |o: usize| u16::from_le_bytes([data[o], data[o + 1]]) as usize;
    let u32_at = |o: usize| u32::from_le_bytes(data[o..o + 4].try_into().unwrap()) as usize;
    let u64_at = |o: usize| u64::from_le_bytes(data[o..o + 8].try_into().unwrap()) as usize;
    let (shoff, shentsize, shnum, shstrndx) = (u64_at(0x28), u16_at(0x3a), u16_at(0x3c), u16_at(0x3e));
    let sec = |k: usize| shoff + k * shentsize;
    let strtab = u64_at(sec(shstrndx) + 0x18);
    let mut out = Vec::new();
    for k in 0..shnum {
        let h = sec(k);
        let start = strtab + u32_at(h);
        let end = start + data[start..].iter().position(|&b| b == 0).unwrap_or(0);
        if &data[start..end] == name && u32_at(h + 4) != 8 {
            // (not SHT_NOBITS)
            let (off, size) = (u64_at(h + 0x18), u64_at(h + 0x20));
            out.extend_from_slice(&data[off..off + size]);
        }
    }
    Ok(out)
}

/// the bytes of a COFF object's sections named `name`: a name longer than 8 bytes is `/<decimal offset>` into the string
/// table after the symbol table; an uninitialized section (IMAGE_SCN_CNT_UNINITIALIZED_DATA) holds nothing
fn coff_sections(data: &[u8], name: &[u8]) -> Vec<u8> {
    let u16_at = |o: usize| u16::from_le_bytes([data[o], data[o + 1]]) as usize;
    let u32_at = |o: usize| u32::from_le_bytes(data[o..o + 4].try_into().unwrap()) as usize;
    let (nsec, symtab, nsym, opt) = (u16_at(2), u32_at(8), u32_at(12), u16_at(16));
    let strtab = symtab + nsym * 18;
    let mut out = Vec::new();
    for k in 0..nsec {
        let h = 20 + opt + k * 40;
        let raw = &data[h..h + 8];
        let short = &raw[..raw.iter().position(|&b| b == 0).unwrap_or(8)];
        let full: &[u8] = match std::str::from_utf8(short).ok().and_then(|t| t.strip_prefix('/')).and_then(|n| n.parse::<usize>().ok()) {
            Some(off) => {
                let start = strtab + off;
                &data[start..start + data[start..].iter().position(|&b| b == 0).unwrap_or(0)]
            }
            None => short,
        };
        if full == name && u32_at(h + 36) & 0x80 == 0 {
            let (size, off) = (u32_at(h + 16), u32_at(h + 20));
            out.extend_from_slice(&data[off..off + size]);
        }
    }
    out
}

/// a declaration as tokens (a trailing comma before the closing parenthesis dropped: an empty operand list)
fn record_key(text: &str) -> Res<Vec<String>> {
    let mut v: Vec<String> = tokens(text, "<record>")?.into_iter().map(|t| t.text).collect();
    if v.len() >= 2 && v[v.len() - 2] == "," {
        v.remove(v.len() - 2);
    }
    Ok(v)
}

/// an error unless the hos_patch records of the host's objects are the declarations the scan reads in `files`
/// (Game::sources; as many, the same text as tokens): a declaration the compiler saw and the scan did not (or the
/// reverse) cannot ship. Ok: the report line.
pub fn check_records(root: &Path, files: &[std::path::PathBuf], objects: &[std::path::PathBuf]) -> Res<String> {
    let mut got: BTreeMap<Vec<String>, i64> = BTreeMap::new();
    for o in objects {
        for r in elf_sections(o, b"hos_patch")?.split(|&b| b == 0).filter(|r| !r.is_empty()) {
            *got.entry(record_key(&String::from_utf8_lossy(r))?).or_insert(0) += 1;
        }
    }
    let mut want: BTreeMap<Vec<String>, i64> = BTreeMap::new();
    for p in files {
        let b = crate::input::read(p).map_err(|e| format!("patch declarations: {}: {e}", p.display()))?;
        let text = String::from_utf8_lossy(&b);
        for d in declarations(&text, &crate::game::shown(root, p))? {
            let canon = format!(
                "{}({})",
                d.kind,
                d.args.iter().map(|a| a.iter().map(|t| t.text.as_str()).collect::<Vec<_>>().join(" ")).collect::<Vec<_>>().join(",")
            );
            *want.entry(record_key(&canon)?).or_insert(0) += 1;
        }
    }
    let total = |m: &BTreeMap<Vec<String>, i64>| m.values().sum::<i64>();
    if got != want {
        let only = |a: &BTreeMap<Vec<String>, i64>, b: &BTreeMap<Vec<String>, i64>| {
            let v: Vec<String> = a.iter().filter(|(k, n)| **n > b.get(*k).copied().unwrap_or(0)).take(4).map(|(k, _)| k.join(" ")).collect();
            if v.is_empty() { "-".to_string() } else { v.join("; ") }
        };
        return Err(format!(
            "patch declarations: the compiled host's records differ from the scan: {} records, {} declarations\n  compiled only: {}\n  scanned only: {}",
            total(&got),
            total(&want),
            only(&got, &want),
            only(&want, &got)
        ));
    }
    use sha2::{Digest, Sha256};
    let mut h = Sha256::new();
    for (k, n) in &want {
        h.update(format!("{n} {}\n", k.join(" ")));
    }
    let hex: String = h.finalize().iter().take(6).map(|b| format!("{b:02x}")).collect();
    Ok(format!("patch declarations: {}, the compiled host's records the same ({hex})", total(&want)))
}

// ---- the C a declaration's macro generates (the patch tools' suggestion)

/// (C type, parameter name) of one operand as runtime/patch.h makes it (patch_scan.param)
fn param(arg: &[Tok], at: &Where) -> Res<(String, String)> {
    if let Some(inner) = call(arg, "as") {
        if inner.len() == 2 {
            return Ok((param(&owned(&inner[0]), at)?.0, ident(&owned(&inner[1]), at, "as's name")?));
        }
    }
    if call(arg, "guest").is_some() {
        return Ok(("struct GuestContext *".into(), "g".into()));
    }
    if call(arg, "io").is_some() {
        return Ok((format!("struct hos_io_{} *", at.1), "io".into()));
    }
    for (name, ty) in [("ld", "uint64_t"), ("add", "uint64_t"), ("k", "uint32_t")] {
        if let Some(inner) = call(arg, name) {
            let mut parts = vec![name.to_string()];
            parts.extend(inner.iter().flat_map(|a| a.iter().map(|t| t.text.clone())));
            return Ok((ty.into(), parts.join("_")));
        }
    }
    let r = ident(arg, at, "an operand")?;
    Ok((ctype(Some(&r)).into(), r))
}

/// the C prototype a PATCH_AT's macro generates for its function (patch_scan.prototype)
pub fn prototype(d: &Decl) -> Res<String> {
    let s = Site::new(d)?;
    let mut ps = Vec::new();
    for a in d.args.iter().skip(5).filter(|a| !a.is_empty()) {
        let (ty, name) = param(a, &d.at)?;
        ps.push(format!("{ty}{}{name}", if ty.ends_with('*') { "" } else { " " }));
    }
    Ok(format!("{} {}({})", ctype(s.result.as_deref()), s.fname, if ps.is_empty() { "void".into() } else { ps.join(", ") }))
}

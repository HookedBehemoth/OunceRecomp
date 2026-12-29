//! The patch tools and the per-function dump: what a patch site is, whether the host's declarations fit the plan,
//! and a function's guest code, IR and LLVM IR. Each runs the lift's analysis from the dump
//! (session::Base, ~6 s) instead of reading a saved plan; nothing is written beside the lift. `scan` writes the host's
//! declarations as the lift reads them, as JSON, for the host's tests.

use ounce_lift::build::target;
use ounce_lift::callees::Callees;
use ounce_lift::export::Part;
use ounce_lift::part::{lift_part, Worker};
use ounce_lift::patch::{self, Guest, PatchSet, Where};
use ounce_lift::regs::{def_use, regs};
use ounce_lift::session::{host_texts, Base, Opts, Patches};
use serde_json::json;
use std::collections::{BTreeMap, HashMap, HashSet};
use std::path::PathBuf;

use crate::{fail, opt_arg, OPTS};

// ---- the common part: arguments, labels, the analysis

/// a line into the tool's text
macro_rules! p {
    ($o:expr) => { $o.push('\n') };
    ($o:expr, $($t:tt)*) => {{ use std::fmt::Write as _; writeln!($o, $($t)*).unwrap() }};
}

struct Args {
    o: Opts,
    pos: Vec<String>,
    flags: HashSet<String>,
    vals: HashMap<String, String>,
}

/// OPTS, the flags in `flags` (no value) and `vals` (one value), the rest positional
fn args(argv: Vec<String>, flags: &[&str], vals: &[&str], usage: &str) -> Args {
    let mut a = Args { o: Opts::default(), pos: Vec::new(), flags: HashSet::new(), vals: HashMap::new() };
    let mut it = argv.into_iter();
    while let Some(x) = it.next() {
        if flags.contains(&x.as_str()) {
            a.flags.insert(x);
        } else if vals.contains(&x.as_str()) {
            let v = it.next().unwrap_or_else(|| fail(format!("{x} wants a value; usage: {usage}")));
            a.vals.insert(x, v);
        } else if opt_arg(&mut a.o, &x, &mut it) {
        } else if x.starts_with("--") {
            fail(format!("what is {x}? usage: {usage} {OPTS}"));
        } else {
            a.pos.push(x);
        }
    }
    a
}

/// an address (0x.., f_.., hex) or a name of the label file
fn resolve_addr(arg: &str, base: &Base) -> u64 {
    let labels = ounce_core::labels::read(&base.game.labels).unwrap_or_else(|e| fail(e));
    ounce_core::labels::find_one(&labels, arg).unwrap_or_else(|e| fail(e))
}

fn base(o: &Opts) -> Base {
    Base::new(o).unwrap_or_else(|e| fail(e))
}

fn patches(b: &Base, ps: &PatchSet) -> Patches {
    b.patches(ps).unwrap_or_else(|e| fail(e))
}

/// an LLVM tool: OUNCE_LLVM_BIN/<name>, else the PATH's
fn llvm_tool(name: &str) -> PathBuf {
    if let Some(d) = std::env::var_os("OUNCE_LLVM_BIN").filter(|v| !v.is_empty()) {
        let p = PathBuf::from(d).join(name);
        if p.exists() {
            return p;
        }
    }
    PathBuf::from(name)
}

const MC_ATTRS: &str = "+v8.5a,+lse,+rcpc,+pauth,+dotprod,+fullfp16,+fp16fml,+i8mm,+bf16,+crc,+mte,+aes,+sha2";

/// llvm-mc's text of each word ("mnemonic operands"), a branch's target as an address, "(invalid)" for a word it
/// does not decode
fn disasm(pcs: &[u64], words: &[u32]) -> Vec<String> {
    use std::io::Write;
    use std::process::{Command, Stdio};
    let mut src = String::new();
    for w in words {
        src += &format!("0x{:02x} 0x{:02x} 0x{:02x} 0x{:02x}\n", w & 255, w >> 8 & 255, w >> 16 & 255, w >> 24);
    }
    let child = Command::new(llvm_tool("llvm-mc"))
        .args(["--disassemble", "-triple=aarch64", &format!("-mattr={MC_ATTRS}")])
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .spawn();
    let Ok(mut child) = child else { return words.iter().map(|w| format!(".word {w:#010x}   (no llvm-mc)")).collect() };
    let mut stdin = child.stdin.take().unwrap();
    let feed = std::thread::spawn(move || stdin.write_all(src.as_bytes()));
    let out = child.wait_with_output().unwrap_or_else(|e| fail(e));
    let _ = feed.join();
    let (stdout, stderr) = (String::from_utf8_lossy(&out.stdout), String::from_utf8_lossy(&out.stderr));
    let bad: HashSet<usize> = stderr
        .lines()
        .filter(|l| l.contains("invalid instruction encoding"))
        .filter_map(|l| l.strip_prefix("<stdin>:")?.split(':').next()?.parse::<usize>().ok())
        .map(|n| n - 1)
        .collect();
    let mut lines = stdout.lines().filter(|l| l.starts_with('\t')).map(|l| {
        let t = l.split("//").next().unwrap_or("").trim();
        let (mn, ops) = t.split_once('\t').unwrap_or((t, ""));
        format!("{mn} {}", ops.split_whitespace().collect::<Vec<_>>().join(" ")).trim().to_string()
    });
    (0..words.len())
        .map(|k| {
            if bad.contains(&k) {
                return "(invalid)".to_string();
            }
            let t = lines.next().unwrap_or_default();
            match ounce_decode::decode(words[k]).and_then(|i| target(&i, pcs[k])) {
                Some(tg) => format!("{t}   ; {tg:#x}"),
                None => t,
            }
        })
        .collect()
}

fn imm26_target(pc: u64, w: u32) -> u64 {
    let off = ((w & 0x3FF_FFFF) as i64) - (((w & 0x200_0000) as i64) << 1);
    (pc as i64 + off * 4) as u64
}

/// {callee: BL sites to it} over every body
fn callers(b: &Base, callees: &Callees) -> HashMap<u64, u64> {
    let mut n = HashMap::new();
    for body in &b.plan.bodies {
        for (&pc, &w) in body.pcs.iter().zip(&body.words) {
            if w & 0xFC00_0000 == 0x9400_0000 {
                *n.entry(callees.callee(imm26_target(pc, w))).or_insert(0) += 1;
            }
        }
    }
    n
}

fn wh(w: &Where) -> String {
    format!("{}:{}", w.0, w.1)
}

struct Names<'a>(&'a BTreeMap<u64, String>);
impl Names<'_> {
    fn of(&self, e: u64) -> String {
        match self.0.get(&e) {
            Some(l) => format!("f_{e:08x} ({l})"),
            None => format!("f_{e:08x}"),
        }
    }
}

// ---- scan

/// `ounce-lift scan [--game] [--root] [<out.json>]`: the host's declarations as the lift reads them (no dump)
pub fn scan(argv: Vec<String>) {
    let a = args(argv, &[], &[], "ounce-lift scan [<out.json>]");
    let game = ounce_lift::game::Game::load(&a.o.game).unwrap_or_else(|e| fail(e));
    let ps = patch::scan_texts(&host_texts(&a.o.root, &game).unwrap_or_else(|e| fail(e))).unwrap_or_else(|e| fail(e));
    let rows = patch::rows(&ps.sites).unwrap_or_else(|e| fail(e));
    let guest = |g: &Option<Guest>| match g {
        None => serde_json::Value::Null,
        Some(Guest::Computed) => json!("computed"),
        Some(Guest::List(l)) => json!(l),
    };
    let rows: Vec<_> = rows
        .iter()
        .map(|r| {
            json!({"where": [r.at.0, r.at.1], "value": r.value, "pc": r.pc, "word": r.word, "fn": r.fname, "args": r.args,
                   "result": r.result, "mode": r.mode, "io": r.io, "guest": guest(&r.guest)})
        })
        .collect();
    let funcs: Vec<_> = ps
        .funcs
        .iter()
        .map(|f| {
            let reads: std::collections::BTreeSet<String> = f.args.iter().map(|x| patch::var(x)).collect();
            json!({"where": [f.at.0, f.at.1], "kind": f.kind, "addr": f.addr, "name": f.name,
                   "orig_name": f.orig_name, "result": f.result, "args": f.args, "reads": reads,
                   "orig": f.orig})
        })
        .collect();
    let replaced = |m: &BTreeMap<String, patch::Replaced>| -> serde_json::Value {
        m.values()
            .map(|r| (r.symbol.clone(), json!({"where": [r.at.0, r.at.1], "kind": r.kind})))
            .collect::<serde_json::Map<_, _>>()
            .into()
    };
    let answers: serde_json::Map<_, _> =
        ps.answers.values().map(|x| (x.symbol.clone(), json!({"where": [x.at.0, x.at.1], "value": x.value.to_string()}))).collect();
    let out = json!({"rows": rows, "funcs": funcs, "hle": replaced(&ps.hle),
                     "answers": answers});
    let text = serde_json::to_string_pretty(&out).unwrap();
    match a.pos.first() {
        Some(p) => std::fs::write(p, text).unwrap_or_else(|e| fail(e)),
        None => println!("{text}"),
    }
}

// ---- site

/// (mode, result, operands, why) of a PATCH_AT suggested at the instruction
fn suggest(w: u32) -> (String, String, Vec<String>, String) {
    if patch::is_call(w) {
        let i = ounce_decode::decode(w).unwrap();
        let mut args: Vec<u32> = (0..8).collect();
        let rn = if i.enc.template == "b" { 0 } else { i.f(ounce_decode::Fld::Rn) };
        if (8..31).contains(&rn) {
            args[7] = rn;
        }
        let why = "a call: take the arguments that its callee has (a BLR's target the last), and x0 if it has a result";
        return ("instead".into(), "x0".into(), args.iter().map(|r| format!("x{r}")).collect(), why.into());
    }
    let (us, df) = def_use(w);
    let (mut res, mut order) = ("none".to_string(), Vec::new());
    if let Some((r, bits)) = patch::dest(w) {
        res = format!("{}{r}", if bits == 32 { "w" } else { "x" });
        order.push(r);
    }
    order.extend((0..31u32).filter(|r| (us | df) >> r & 1 != 0 && !order.contains(r)).collect::<Vec<_>>());
    ("after".into(), res, order.iter().take(6).map(|r| format!("x{r}")).collect(), "the instruction's registers".into())
}

/// the build's checks of one declaration's text at its function e
fn verdict(b: &Base, e: u64, decl: &str) -> Vec<String> {
    let ps = match patch::scan_texts(&[("<site>".into(), format!("{decl} {{}}"))]) {
        Ok(ps) => ps,
        Err(m) => return vec![m],
    };
    let mut rows = match patch::rows(&ps.sites) {
        Ok(r) => r,
        Err(m) => return vec![m],
    };
    let Some(r) = rows.first_mut() else { return vec!["no declaration".into()] };
    r.func = e;
    let entries: HashSet<u64> = b.plan.entries.iter().copied().collect();
    b.row_errors(r, &entries).unwrap_or_else(|m| vec![m])
}

fn prototype(decl: &str) -> String {
    patch::declarations(&format!("{decl} {{}}"), "<site>")
        .and_then(|d| d.first().map(patch::prototype).unwrap_or_else(|| Err("no declaration".into())))
        .unwrap_or_else(|e| format!("(no prototype: {e})"))
}

/// `ounce-lift site <address|label>... OPTS`
pub fn site(argv: Vec<String>) {
    let a = args(argv, &[], &[], "ounce-lift site <address|label>...");
    if a.pos.is_empty() {
        fail(format!("usage: ounce-lift site <address|label>... {OPTS}"));
    }
    let b = base(&a.o);
    let pcs: Vec<u64> = a.pos.iter().map(|x| resolve_addr(x, &b)).collect();
    match site_text(&b, &b.labels, &pcs) {
        Ok(t) => print!("{t}"),
        Err(e) => fail(e),
    }
}

/// what site prints of each pc
fn site_text(b: &Base, lab: &BTreeMap<u64, String>, pcs: &[u64]) -> Result<String, String> {
    let mut o = String::new();
    let n = Names(lab);
    let pa = b.patches(&b.usable(&b.ps)?)?;
    let calls = callers(b, &pa.callees);
    for (q, &pc) in pcs.iter().enumerate() {
        if q > 0 {
            p!(o);
        }
        let hits = b.containing(pc);
        if hits.is_empty() {
            return Err(format!("{pc:#x} is in no lifted function{}", if b.plan.hooks.contains(&pc) { " (an HLE'd function's entry)" } else { "" }));
        }
        let e = hits[0];
        let body = b.body(e).unwrap();
        let k = body.pcs.binary_search(&pc).unwrap();
        let w = body.words[k];
        let lo_k = k.saturating_sub(3);
        let hi_k = (k + 4).min(body.pcs.len());
        let text = disasm(&body.pcs[lo_k..hi_k], &body.words[lo_k..hi_k]);
        let to = ounce_decode::decode(w).and_then(|i| target(&i, pc)).map(|t| {
            let c = pa.callees.callee(t);
            if b.plan.entries.binary_search(&c).is_ok() { format!("   (to {})", n.of(c)) } else { String::new() }
        });
        p!(o, "{pc:#x}  {w:08x}  {}{}", text[k - lo_k], to.unwrap_or_default());
        p!(o, 
            "in {}, +{:#x} of {} instructions{}",
            n.of(e),
            pc - e,
            body.pcs.len(),
            if hits.len() == 1 { String::new() } else { format!("; also in {}", hits[1..].iter().map(|h| n.of(*h)).collect::<Vec<_>>().join(", ")) }
        );
        for j in lo_k..hi_k {
            p!(o, "  {} {:#x}  {:08x}  {}", if j == k { "->" } else { "  " }, body.pcs[j], body.words[j], text[j - lo_k]);
        }
        // (the paths into the instruction: a before row runs on every one of them)
        let mut into = Vec::new();
        for (&q, &wq) in body.pcs.iter().zip(&body.words) {
            if let Some(i) = ounce_decode::decode(wq) {
                if target(&i, q) == Some(pc) && q != pc.wrapping_sub(4) && !patch::is_call(wq) {
                    into.push(format!("a branch at {q:#x}"));
                }
            }
        }
        let mut jts: Vec<_> = b.plan.jt.iter().filter(|(_, t)| t.contains(&pc)).map(|(br, _)| *br).collect();
        jts.sort_unstable();
        into.extend(jts.iter().map(|br| format!("the jump table of the BR at {br:#x}")));
        if b.plan.entries.binary_search(&pc).is_ok() {
            into.push(if pc == e { "the function's entry (its callers)".into() } else { "the entry of a function of its own".into() });
        }
        if hits.len() > 1 {
            into.push(format!("the code of {} functions (split or shared: rows here run in each)", hits.len()));
        }
        p!(o, "paths into it other than from the instruction before: {}", if into.is_empty() { "none".into() } else { into.join("; ") });
        let (us, df) = def_use(w);
        p!(o, "reads {}; writes {}", regs(us), regs(df));
        p!(o, "{} BL sites of {}", calls.get(&e).copied().unwrap_or(0), n.of(e));
        let mut near = 0;
        for d in b.ps.sites.iter().filter(|d| body.pcs.binary_search(&d.pc).is_ok()) {
            near += 1;
            p!(o, "declared: {} {} {:#x} {} {}{}", wh(&d.at), d.kind, d.pc, d.mode, d.fname, if d.pc == pc { "  <- this instruction" } else { "" });
        }
        for f in b.ps.funcs.iter().filter(|f| f.addr == e) {
            near += 1;
            p!(o, "declared: {} {} of {}", wh(&f.at), f.kind, n.of(e));
        }
        if near == 0 {
            p!(o, "declared: nothing in {}", n.of(e));
        }
        let (mode, res, ops, why) = suggest(w);
        let decl = format!("PATCH_AT({pc:#x}, word({w:#010x}), {mode}, {res}, my_fn{})", ops.iter().map(|o| format!(", {o}")).collect::<String>());
        let errs = verdict(b, e, &decl);
        p!(o);
        p!(o, "/* suggested operands: {why} */");
        p!(o, "/* in {} */", n.of(e));
        p!(o, "{decl} {{   /* {} */", text[k - lo_k]);
        p!(o, "}}");
        p!(o, "/* generates: {} */", prototype(&decl));
        p!(o, "/* the build's checks: {} */", if errs.is_empty() { "it passes".into() } else { errs.join("; ") });
        if pc == e {
            p!(o, "/* the whole function: a GUEST_REPLACE on libs' declaration (docs/boundary.md) */");
        }
    }
    Ok(o)
}

// ---- check

fn declared_at(ps: &PatchSet, w: &Where) -> Option<&'static str> {
    ps.sites
        .iter()
        .find(|d| d.at == *w)
        .map(|d| d.kind)
        .or_else(|| ps.funcs.iter().find(|d| d.at == *w).map(|d| d.kind))
        .or_else(|| ps.hle.values().find(|d| d.at == *w).map(|d| d.kind))
        .or_else(|| ps.answers.values().find(|d| d.at == *w).map(|_| "PATCH_ANSWER"))
        .or_else(|| ps.words.iter().find(|d| d.at == *w).map(|d| d.kind))
}

fn count(ps: &PatchSet) -> usize {
    ps.sites.len() + ps.funcs.len() + ps.hle.len() + ps.words.len()
}

/// `ounce-lift check [<file:line> | - | --all] OPTS`
pub fn check(argv: Vec<String>) {
    let a = args(argv, &["--all", "-"], &[], "ounce-lift check [<file:line> | - | --all]");
    let b = base(&a.o);
    let texts = host_texts(&a.o.root, &b.game).unwrap_or_else(|e| fail(e));
    if a.flags.contains("-") {
        let mut stdin = String::new();
        std::io::Read::read_to_string(&mut std::io::stdin(), &mut stdin).unwrap_or_else(|e| fail(e));
        let mut all = texts;
        all.push(("<stdin>".into(), stdin));
        let mut after = patch::scan_texts(&all).unwrap_or_else(|e| fail(e));
        after.for_sdk(b.sdk.0 .0);
        let errs: Vec<_> = b.errors(&after).unwrap_or_else(|e| fail(e)).into_iter().filter(|(w, _)| w.0 == "<stdin>").collect();
        for (w, m) in &errs {
            println!("{}: {m}", wh(w));
        }
        if !errs.is_empty() {
            std::process::exit(1);
        }
        println!("proposed: {} declarations, no error the build would stop on", count(&after) - count(&b.ps) + after.answers.len() - b.ps.answers.len());
        return;
    }
    let only = match a.pos.first() {
        Some(x) if !a.flags.contains("--all") => {
            let (f, l) = x.rsplit_once(':').unwrap_or_else(|| fail(format!("{x}: file:line")));
            let w = Where(f.to_string(), l.parse().unwrap_or_else(|_| fail(format!("{x}: file:line"))));
            if declared_at(&b.ps, &w).is_none() {
                fail(format!("no declaration at {x}"));
            }
            Some(w)
        }
        _ => None,
    };
    let errs: Vec<_> = b.errors(&b.ps).unwrap_or_else(|e| fail(e)).into_iter().filter(|(w, _)| only.as_ref().is_none_or(|o| o == w)).collect();
    for (w, m) in &errs {
        println!("{}: {m}", wh(w));
    }
    println!(
        "{} declarations checked against the plan, {} errors{}",
        if only.is_some() { 1 } else { count(&b.ps) },
        errs.len(),
        if only.is_some() {
            ""
        } else {
            "; a guest function a host function calls without declaring it is not checkable here (the check host_reads compiles the host for that)"
        }
    );
    if !errs.is_empty() {
        std::process::exit(1);
    }
}

// ---- dump

/// `ounce-lift dump <address|label>... [--tree] [--opt O1|O2] [--asm] [-o <dir>] OPTS`: for each function, in
/// <dir>/<address>/ (default work/<game>/lift/dump: game-derived, never committed): guest.s, ir.txt, lift.ll and with --opt
/// lift.opt.ll, with --asm lift.s
pub fn dump(argv: Vec<String>) {
    let usage = "ounce-lift dump <address|label>... [--tree] [--opt O1|O2] [--asm] [-o <dir>]";
    let a = args(argv, &["--tree", "--asm"], &["--opt", "-o"], usage);
    if a.pos.is_empty() {
        fail(format!("usage: {usage} {OPTS}"));
    }
    let b = base(&a.o);
    let n = Names(&b.labels);
    let pa = patches(&b, &b.usable(&b.ps).unwrap_or_else(|e| fail(e)));
    let mut want: Vec<u64> = a.pos.iter().map(|x| resolve_addr(x, &b)).collect();
    if a.flags.contains("--tree") {
        for e in want.clone() {
            if let Some(body) = b.body(e) {
                for (&pc, &w) in body.pcs.iter().zip(&body.words) {
                    if w & 0x7C00_0000 == 0x1400_0000 {
                        let t = pa.callees.callee(imm26_target(pc, w));
                        if (w >> 31 == 1 || body.pcs.binary_search(&t).is_err()) && b.body(t).is_some() && !want.contains(&t) {
                            want.push(t);
                        }
                    }
                }
            }
        }
    }
    let dir = a.vals.get("-o").map(PathBuf::from).unwrap_or_else(|| ounce_core::layout::Layout::new(a.o.root.clone(), &b.game.name).lift_dir().join("dump"));
    let targets: HashSet<u64> = pa.parts.code_targets.iter().copied().collect();
    let mut w = Worker::default();
    for e in want {
        let Some(part) = pa.parts.parts.iter().find(|p| p.functions.iter().any(|f| f.entry == e)) else {
            eprintln!("{}: no lifted function there", n.of(e));
            continue;
        };
        let f = part.functions.iter().find(|f| f.entry == e).unwrap().clone();
        let one = Part { name: format!("f_{e:08x}"), functions: vec![f.clone()], names: part.names.clone() };
        let l = lift_part(&mut w, &pa.meta, b.img.base, &targets, &pa.callees, &one, false, &pa.names.fns, &[]);
        let out = dir.join(format!("{e:08x}"));
        std::fs::create_dir_all(&out).unwrap_or_else(|x| fail(x));
        let guest: Vec<String> = disasm(&f.pcs, &f.words).into_iter().zip(f.pcs.iter().zip(&f.words)).map(|(t, (p, w))| format!("{p:#x}  {w:08x}  {t}")).collect();
        std::fs::write(out.join("guest.s"), guest.join("\n") + "\n").unwrap();
        std::fs::write(out.join("ir.txt"), w.fun.text()).unwrap();
        let mut ll = l.head.clone();
        ll.extend_from_slice(&w.body);
        let llp = out.join("lift.ll");
        std::fs::write(&llp, &ll).unwrap();
        let level = a.vals.get("--opt").map(String::as_str);
        let clang = |extra: &[&str], to: &str| {
            let mut c = std::process::Command::new(llvm_tool("clang"));
            c.args(["-march=x86-64-v3", "-ffp-contract=off", "-g0", "-Wno-everything", "-x", "ir"]).arg(&llp).args(extra).arg("-o").arg(out.join(to));
            match c.status() {
                Ok(s) if s.success() => {}
                _ => eprintln!("{}: clang failed for {to}", n.of(e)),
            }
        };
        if let Some(lv) = level {
            clang(&[&format!("-{lv}"), "-S", "-emit-llvm"], "lift.opt.ll");
        }
        if a.flags.contains("--asm") {
            clang(&[&format!("-{}", level.unwrap_or("O1")), "-S"], "lift.s");
        }
        println!("{}: {} instructions -> {}", n.of(e), f.pcs.len(), out.display());
    }
}

// ---- re-export

/// `ounce-lift re-export <dir> OPTS`: the discovery's view for tools/re/re (the RE command), in <dir> (game-derived,
/// under work/, never committed): image.bin (the image from its base), meta.tsv (base, end, each module's code range),
/// funcs.bin (each function's entry and its body as runs of consecutive pcs: u64 count, u64 entries[count], u64
/// run offsets[count + 1], u64 (start, length) runs), jt.tsv (br, index load, index register, targets), plt.tsv
/// (stub, target, slot) and names.tsv (address, symbol, its demangled name without parameters; the hooks' symbols too)
pub fn re_export(argv: Vec<String>) {
    let usage = "ounce-lift re-export <dir>";
    let a = args(argv, &[], &[], usage);
    let [dir] = a.pos.as_slice() else { fail(format!("usage: {usage} {OPTS}")) };
    let dir = PathBuf::from(dir);
    std::fs::create_dir_all(&dir).unwrap_or_else(|e| fail(e));
    let b = base(&a.o);
    let img = &b.img;
    std::fs::write(dir.join("image.bin"), &img.mem).unwrap_or_else(|e| fail(e));
    let mut meta = format!("base\t{:#x}\nend\t{:#x}\n", img.base, img.end);
    for (m, &(lo, hi)) in img.modules.iter().zip(&img.code) {
        meta += &format!("module\t{}\t{:#x}\t{:#x}\t{:#x}\t{:#x}\n", m.name, m.base, m.base + m.size, lo, hi);
    }
    std::fs::write(dir.join("meta.tsv"), meta).unwrap_or_else(|e| fail(e));
    let (mut entries, mut offs, mut runs) = (Vec::new(), vec![0u64], Vec::new());
    for body in &b.plan.bodies {
        let mut pcs = b.plan.raw.get(&body.entry).cloned().unwrap_or_else(|| body.pcs.clone());
        pcs.sort_unstable();
        pcs.dedup();
        entries.push(body.entry);
        let mut k = 0;
        while k < pcs.len() {
            let mut n = 1;
            while k + n < pcs.len() && pcs[k + n] == pcs[k] + 4 * n as u64 {
                n += 1;
            }
            runs.push((pcs[k], n as u64));
            k += n;
        }
        offs.push(runs.len() as u64);
    }
    let mut out: Vec<u8> = Vec::with_capacity(8 * (1 + entries.len() * 2 + runs.len() * 2 + 1));
    out.extend_from_slice(&(entries.len() as u64).to_le_bytes());
    for v in entries.iter().chain(&offs) {
        out.extend_from_slice(&v.to_le_bytes());
    }
    for &(s, n) in &runs {
        out.extend_from_slice(&s.to_le_bytes());
        out.extend_from_slice(&n.to_le_bytes());
    }
    std::fs::write(dir.join("funcs.bin"), out).unwrap_or_else(|e| fail(e));
    let mut jt: Vec<_> = b.plan.jt.iter().collect();
    jt.sort_unstable_by_key(|x| *x.0);
    let mut t = String::new();
    for (br, targets) in jt {
        let (load, idx) = b.plan.jt_index.get(br).map_or((0, 255), |v| (v.0, v.1));
        let ts: Vec<String> = targets.iter().map(|x| format!("{x:x}")).collect();
        t += &format!("{br:x}\t{load:x}\t{idx}\t{}\n", ts.join(","));
    }
    std::fs::write(dir.join("jt.tsv"), t).unwrap_or_else(|e| fail(e));
    let plt: String = b.plan.plt.iter().map(|(s, t, slot)| format!("{s:x}\t{t:x}\t{slot:x}\n")).collect();
    std::fs::write(dir.join("plt.tsv"), plt).unwrap_or_else(|e| fail(e));
    let opts = cpp_demangle::DemangleOptions::new().no_params().no_return_type();
    let short = |sym: &str| cpp_demangle::Symbol::new(sym).ok().and_then(|d| d.demangle_with_options(&opts).ok()).unwrap_or_else(|| sym.to_string());
    let mut names = String::new();
    for (addr, sym) in b.facts.names.iter().map(|(a, s)| (*a, s.as_str())).chain(img.hooks.iter().map(|h| (h.addr, h.sym.as_str()))) {
        names += &format!("{addr:x}\t{sym}\t{}\n", short(sym).replace(['\t', '\n'], " "));
    }
    std::fs::write(dir.join("names.tsv"), names).unwrap_or_else(|e| fail(e));
    println!("re-export: {} functions, {} runs, {} tables, {} PLT stubs -> {}", entries.len(), runs.len(), b.plan.jt.len(), b.plan.plt.len(), dir.display());
}

#[cfg(test)]
mod tests {
    //! the tools on a small program of their own (no game): site, check, redirects

    use super::*;

    const F: u64 = 0x8000_1000;
    const C: u64 = 0x8000_2000;
    const DECLS: &str = "PATCH_AT(0x80001004, word(0x8b020020), after, x0, t_after, x0, x1) { return x0 + x1; }
PATCH_AT(0x80001008, word(0x940003fe), before, none, t_before, x0) {}
PATCH_AT(0x80001004, word(0x8b020021), after, none, t_word, x1) {}
PATCH_AT(0x80003000, word(0xd503201f), after, none, t_nowhere, x1) {}
PATCH_AT(0x80001004, word(0x8b020020), after, x19, t_x19, x1) { return x1; }
";

    fn code() -> Vec<(u64, Vec<u32>)> {
        vec![
            // cbz x0, +8; add x0, x1, x2; bl C; ret
            (F, vec![0xb400_0040, 0x8b02_0020, 0x9400_0000 | (((C - (F + 8)) / 4) as u32 & 0x3FF_FFFF), 0xd65f_03c0]),
            // add x0, x0, x1; ret
            (C, vec![0x8b01_0000, 0xd65f_03c0]),
        ]
    }

    fn root() -> PathBuf {
        PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../..")
    }

    fn base(decls: &str) -> Base {
        Base::synthetic(&code(), &[("runtime/t.c".into(), decls.into())], &root()).unwrap()
    }

    fn labels() -> BTreeMap<u64, String> {
        BTreeMap::from([(F, "t_function".to_string())])
    }

    #[test]
    fn site() {
        let b = base(DECLS);
        let t = site_text(&b, &labels(), &[0x8000_1008]).unwrap();
        assert!(t.contains("in f_80001000 (t_function)"), "{t}");
        assert!(t.contains("a branch at 0x80001000"), "{t}");
        assert!(t.contains("(to f_80002000)"), "{t}");
        assert!(t.contains("instead, x0, my_fn, x0, x1, x2, x3, x4, x5, x6, x7)"), "{t}");
        assert!(t.contains("runtime/t.c:2 PATCH_AT 0x80001008 before t_before  <- this instruction"), "{t}");
        let t = site_text(&b, &labels(), &[0x8000_1004]).unwrap();
        assert!(t.contains("paths into it other than from the instruction before: none"), "{t}");
        assert!(t.contains("reads x1-x2; writes x0"), "{t}");
        assert!(t.contains("PATCH_AT(0x80001004, word(0x8b020020), after, x0, my_fn, x0, x1, x2) {"), "{t}");
        assert!(t.contains("generates: uint64_t my_fn(uint64_t x0, uint64_t x1, uint64_t x2)"), "{t}");
        assert!(t.contains("the build's checks: it passes"), "{t}");
        // (at an entry)
        assert!(site_text(&b, &labels(), &[F]).unwrap().contains("a GUEST_REPLACE on libs' declaration"));
        assert!(site_text(&b, &labels(), &[0x8000_3000]).is_err());
    }

    #[test]
    fn check() {
        let b = base(DECLS);
        let errs: Vec<String> = b.errors(&b.ps).unwrap().into_iter().map(|(w, m)| format!("{}: {m}", wh(&w))).collect();
        assert_eq!(errs.len(), 4, "{errs:?}");
        assert!(errs[0].starts_with("runtime/t.c:2: ") && errs[0].contains("a branch target"), "{}", errs[0]);
        assert!(errs[1].starts_with("runtime/t.c:3: ") && errs[1].contains("another game version"), "{}", errs[1]);
        assert!(errs[2].starts_with("runtime/t.c:4: ") && errs[2].contains("no lifted function"), "{}", errs[2]);
        assert!(errs[3].starts_with("runtime/t.c:5: ") && errs[3].contains("x19"), "{}", errs[3]);
        assert_eq!(b.usable(&b.ps).unwrap().sites.len(), 1);
    }

    fn errs(b: &Base) -> Vec<String> {
        b.errors(&b.ps).unwrap().into_iter().map(|(w, m)| format!("{}: {m}", wh(&w))).collect()
    }

    #[test]
    fn a_word_patch_asserts_the_games_word() {
        let e = Base::synthetic(&code(), &[("runtime/t.c".into(), "PATCH_NOP(0x80001004, word(0x8b020021), \"t\");".into())], &root()).err().unwrap();
        assert!(e.contains("runtime/t.c:1: PATCH_NOP at 0x80001004 holds 8b020020, not 8b020021 (another game version?)"), "{e}");
    }

    #[test]
    fn a_nop_is_lifted_and_word_keeps_the_games_word() {
        // (the add no-op'd: the image holds a NOP there; a before row at it asserts the game's word)
        let b = base(
            "PATCH_NOP(0x80001004, word(0x8b020020), \"t\");
PATCH_AT(0x80001004, word(0x8b020020), before, none, t_before, x1) {}
",
        );
        assert_eq!(b.img.word(0x8000_1004), patch::NOP);
        assert_eq!(b.body(F).unwrap().words[1], patch::NOP);
        assert_eq!(b.original.get(&0x8000_1004), Some(&0x8b02_0020));
        assert!(errs(&b).is_empty(), "{:?}", errs(&b));
        assert!(b.patches(&b.ps).is_ok());
    }

    #[test]
    fn a_skip_is_a_branch_the_discovery_follows() {
        // (cbz skipped to the ret: the add and the BL are no longer in F's body, and the ret is a branch target)
        let b = base("PATCH_SKIP(0x80001000, word(0xb4000040), 0x8000100c, \"t\");\n");
        assert_eq!(b.img.word(F), 0x1400_0003);
        assert_eq!(b.body(F).unwrap().pcs, vec![F, F + 12]);
        assert!(errs(&b).is_empty(), "{:?}", errs(&b));
        let b = base("PATCH_SKIP(0x80001000, word(0xb4000040), 0x8000100c, \"t\");\nPATCH_AT(0x8000100c, word(0xd65f03c0), before, none, t_b, x0) {}\n");
        assert!(errs(&b)[0].contains("a branch target (from 0x80001000)"), "{:?}", errs(&b));
        // (a skip out of its function: C's entry is a tail call's target, not F's)
        let b = base("PATCH_SKIP(0x80001008, word(0x940003fe), 0x80002000, \"t\");\n");
        assert!(errs(&b)[0].contains("PATCH_SKIP at 0x80001008: 0x80002000 is not in its function f_80001000"), "{:?}", errs(&b));
        let e = patch::scan_texts(&[("t.c".into(), "PATCH_SKIP(0x80001000, word(0xb4000040), 0x90001000, \"t\");".into())]).unwrap_err();
        assert!(e.contains("a B reaches another word within 128 MiB"), "{e}");
        let e = patch::scan_texts(&[("t.c".into(), "PATCH_WORD(0x80001000, word(0xb4000040), 0xffffffff, \"t\");".into())]).unwrap_err();
        assert!(e.contains("no instruction the lift decodes"), "{e}");
    }

    #[test]
    fn word_patches_that_conflict_stop() {
        let scan = |t: &str| patch::scan_texts(&[("t.c".into(), t.into())]).unwrap_err();
        let e = scan("PATCH_NOP(0x80001004, word(0x8b020020), \"a\");\nPATCH_WORD(0x80001004, word(0x8b020020), 0x8b020021, \"b\");");
        assert!(e.contains("t.c:2: a second word patch at 0x80001004 (the first at t.c:1)"), "{e}");
        for mode in ["after", "instead"] {
            let e = scan(&format!("PATCH_NOP(0x80001004, word(0x8b020020), \"a\");\nPATCH_AT(0x80001004, word(0x8b020020), {mode}, x0, t_a, x1) {{ return x1; }}"));
            assert!(e.contains(&format!("t.c:2: PATCH_AT {mode} at 0x80001004: PATCH_NOP at t.c:1 replaces that instruction")), "{e}");
        }
        let e = scan("PATCH_NOP(0x80001004, word(0xd503201f), \"a\");");
        assert!(e.contains("the word is 0xd503201f already"), "{e}");
        // (in a function that libs replaces: its body never runs)
        let replaced = |decls: &str| {
            let rows = "kind\tlabel\taddress\tresult\tregisters\tstack\tsymbol\tsignature\tdeclared\nreplace\tt_f\t0x80001000\tx0\tx0\t0\tT\tu64(u64)\tt.h:1\n";
            Base::synthetic(&code(), &[("runtime/t.c".into(), decls.into()), ("boundary.tsv".into(), rows.into())], &root()).unwrap()
        };
        let b = replaced("PATCH_NOP(0x80001004, word(0x8b020020), \"t\");\n");
        assert!(errs(&b)[0].contains("f_80001000 is replaced by GUEST_REPLACE at boundary.tsv (t.h:1):2 without orig"), "{:?}", errs(&b));
        assert!(b.patches(&b.ps).is_err());
        // (a site there likewise)
        let b = replaced("PATCH_AT(0x80001004, word(0x8b020020), after, x0, t_a, x1) { return x1; }\n");
        assert!(errs(&b).iter().any(|e| e.contains("0x80001004: f_80001000 is replaced by GUEST_REPLACE at boundary.tsv (t.h:1):2 without orig")), "{:?}", errs(&b));
        assert!(b.patches(&b.ps).err().is_some_and(|e| e.contains("its body never runs, nor this patch")));
        // (a set the base was not built with)
        let other = patch::scan_texts(&[("runtime/u.c".into(), "PATCH_NOP(0x80002000, word(0x8b010000), \"t\");".into())]).unwrap();
        assert!(b.errors(&other).unwrap()[0].1.contains("not in the image this lift was built with"));
    }

    #[test]
    fn prototype_of_operands() {
        assert_eq!(prototype("PATCH_AT(0x1000, word(0x8b020020), after, w0, f, w1, s2, q3, ld(x4, 8))"), "uint32_t f(uint32_t w1, float s2, hos_q q3, uint64_t ld_x4_8)");
    }
    /// adrp x8, D; cbz x0, +12; ldr x9, [x8, #0x10]; ldr x10, [x8, #8]; ldr x11, [x8, #0x18]; str x9, [x10]; ret:
    /// the range at D + 0x10 (16 bytes) read at both of its words, the second after the branch (x8 a parameter both
    /// predecessors pass the page in), and its slot at D + 8; the store through the slot's value is no known address
    fn redirect_base(decls: &str, slot_holds: u64, relocated: bool, data: &str) -> Base {
        let code = vec![(F, vec![0xb000_0008, 0xb400_0060, 0xf940_0909, 0xf940_050a, 0xf940_0d0b, 0xf900_0149, 0xd65f_03c0])];
        let mut b = Base::synthetic(&code, &[("runtime/t.c".into(), decls.into())], &root()).unwrap();
        let d = b.img.end;
        b.img.mem.resize(b.img.mem.len() + 0x1000, 0);
        b.img.end += 0x1000;
        // (the segments by position: .text, .rodata, .data; an empty .rodata before a .data page)
        if data != ".rodata" {
            b.img.modules[0].segments.push(ounce_lift::image::Segment { name: ".rodata".into(), addr: d, size: 0 });
        }
        b.img.modules[0].segments.push(ounce_lift::image::Segment { name: data.into(), addr: d, size: 0x1000 });
        b.img.modules[0].size += 0x1000;
        let at = (d + 8 - b.img.base) as usize;
        b.img.mem[at..at + 8].copy_from_slice(&slot_holds.to_le_bytes());
        if relocated {
            b.facts.reloc_slots.push(d + 8);
        }
        b
    }

    fn lift_one(b: &Base) -> (ounce_lift::part::Lifted, String) {
        let pa = b.patches(&b.ps).unwrap();
        let targets: HashSet<u64> = pa.parts.code_targets.iter().copied().collect();
        let part = pa.parts.parts.iter().find(|p| p.functions.iter().any(|f| f.entry == F)).unwrap();
        let mut w = Worker::default();
        let l = lift_part(&mut w, &pa.meta, b.img.base, &targets, &pa.callees, part, false, &pa.names.fns, &[]);
        let text = String::from_utf8(l.head.iter().chain(w.body.iter()).copied().collect()).unwrap();
        (l, text)
    }

    #[test]
    fn a_redirect_sends_the_known_accesses_and_the_slot_loads_through_the_cell() {
        const D: u64 = 0x8000_2000;
        let decl = "PATCH_REDIRECT(0x80002010, 16, t_cell, slots(0x80002008), \"t\");\n";
        let b = redirect_base(decl, D + 0x10, true, ".data");
        assert!(errs(&b).is_empty(), "{:?}", errs(&b));
        let (l, text) = lift_one(&b);
        assert_eq!(l.redirected, vec![(F, 2, 1)], "{text}");
        assert!(text.contains("@t_cell = external thread_local(initialexec) global i64"), "{text}");
        assert_eq!(text.matches("load i64, ptr @t_cell, align 8").count(), 3, "{text}");
        // (the second word at the cell's address + 8; with the cell 0, the image's addresses)
        assert!(text.contains(", 8\n") || text.contains(", 8\r"), "{text}");
        assert!(text.contains("ptrtoint (ptr getelementptr (i8, ptr @hos_image_mem, i64 4112) to i64)"), "{text}");
        // (without the declaration: no cell)
        let (l, text) = lift_one(&redirect_base("", D + 0x10, true, ".data"));
        assert!(l.redirected.is_empty() && !text.contains("thread_local"), "{text}");
    }

    #[test]
    fn a_redirect_is_checked_against_the_image() {
        let decl = "PATCH_REDIRECT(0x80002010, 16, t_cell, slots(0x80002008), \"t\");\n";
        let e = errs(&redirect_base(decl, 0x8000_2010, false, ".data"));
        assert!(e[0].contains("runtime/t.c:1: PATCH_REDIRECT of 0x80002010: the slot 0x80002008 is no relocated word holding it (it holds 0x80002010)"), "{e:?}");
        let e = errs(&redirect_base(decl, 0x8000_2018, true, ".data"));
        assert!(e[0].contains("(it holds 0x80002018)"), "{e:?}");
        let e = errs(&redirect_base(decl, 0x8000_2010, true, ".rodata"));
        assert!(e[0].contains("PATCH_REDIRECT of 0x80002010: 16 bytes there are not the image's writable data"), "{e:?}");
        let scan = |t: &str| patch::scan_texts(&[("t.c".into(), t.into())]).unwrap_err();
        assert!(scan("PATCH_REDIRECT(0x1000, 0, c, slots(), \"t\");").contains("the size 0 is not 1 to 4096 bytes"));
        assert!(scan("PATCH_REDIRECT(0x1000, 8, c, 0x2000, \"t\");").contains("PATCH_REDIRECT(addr, size, cell, slots(slot, ...), \"why\")"));
        let e = scan("PATCH_REDIRECT(0x1000, 8, c, slots(), \"t\");\nPATCH_REDIRECT(0x1004, 8, d, slots(), \"t\");");
        assert!(e.contains("t.c:2: PATCH_REDIRECT of 0x1004: it overlaps the one at t.c:1"), "{e}");
    }
}

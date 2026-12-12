//! One partition's IR text (nx2/lift2/game.py lift_part, verify off): its functions, the PATCH_FUNC stubs, the
//! setjmp owners' sjcall_ stubs and the code-pointer-sites trailer.

use crate::bounds::Records;
use crate::build::{build, scope, Prog, Scratch};
use crate::emit::{sym, Decl, Module};
use crate::export::{Meta, Part};
use crate::ir::{Function, Sym};
use std::collections::{BTreeMap, HashSet};
use std::io::Write;

/// what a worker keeps from one partition's lift to the next: the function it builds every function into and the
/// text's buffer, so their memory is allocated (and faulted in) once
pub struct Worker {
    pub fun: Function,
    scratch: Scratch,
    /// the last partition's text after its header (Lifted::head)
    pub body: Vec<u8>,
}

impl Default for Worker {
    fn default() -> Worker {
        Worker { fun: Function::new(0), scratch: Scratch::default(), body: Vec::new() }
    }
}

pub struct Lifted {
    /// the text: the module's header (triple, declarations, helpers), then the worker's body
    pub head: Vec<u8>,
    pub lifted: usize,
    /// the code pointer sites translated (the trailer's count)
    pub sites: usize,
    /// reason -> functions skipped for it
    pub skipped: BTreeMap<String, usize>,
    /// (entry, accesses of a range, loads of a slot) of each function a PATCH_REDIRECT rewrote (redirect.rs)
    pub redirected: Vec<(u64, u32, u32)>,
}

/// `aliases`: {entry: names} of the lifted functions (runtime/patch.h IMAGE_FN, GUEST_FN), each defined beside its
/// function as an alias of f_<entry>. `wrap`: the entries of a statecmp build (Opts::wrap), each function's own
/// f_<entry> named hos_statecmp_body_<entry> and f_<entry> a call of it between hos_statecmp_enter and
/// hos_statecmp_leave (runtime/statecmp.c), so every call that reaches f_<entry> (a BL, a tail branch, a code pointer, a
/// GUEST_CALL's body) is seen, the game's body or a patch's entry alike
#[allow(clippy::too_many_arguments)]
pub fn lift_part(w: &mut Worker, meta: &Meta, img_base: u64, sj_rets: &[[u64; 5]], code_targets: &HashSet<u64>, rec: &Records, part: &Part, skip: bool, aliases: &BTreeMap<u64, Vec<String>>, wrap: &[u64]) -> Lifted {
    let insns = part.functions.iter().map(|f| f.pcs.len()).sum();
    let mut m = Module::new(&part.names, img_base, false, std::mem::take(&mut w.body), insns);
    let (fun, sc) = (&mut w.fun, &mut w.scratch);
    let mut extra: Vec<u8> = Vec::new();
    let mut n_code = 0;
    let mut lifted = 0;
    let mut skipped = BTreeMap::new();
    let mut wrapped: Vec<u64> = Vec::new();
    let mut redirected = Vec::new();
    for f in &part.functions {
        let fname = Sym::Entry(f.entry);
        if skip && f.plt.is_none() {
            if let Some(why) = scope(&f.pcs, &f.words) {
                *skipped.entry(why).or_insert(0) += 1;
                m.defined.insert(fname);
                continue;
            }
        }
        let prog = Prog::new(f, code_targets, rec, meta.omit);
        let built = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| build(f, &prog, fun, sc)));
        match built {
            Ok(()) => {}
            Err(e) if skip => {
                let msg = e.downcast_ref::<String>().cloned().or_else(|| e.downcast_ref::<&str>().map(|s| s.to_string()));
                eprintln!("f_{:08x}: {}", f.entry, msg.as_deref().unwrap_or("panic"));
                *skipped.entry(format!("failed: {}", msg.unwrap_or_default().split(" of ").next().unwrap_or(""))).or_insert(0) += 1;
                m.defined.insert(fname);
                continue;
            }
            Err(e) => std::panic::resume_unwind(e),
        }
        n_code += fun.code_sites;
        let (ranges, slots) = crate::redirect::apply(fun, &meta.redirects);
        if ranges + slots > 0 {
            redirected.push((f.entry, ranges, slots));
        }
        let wraps = wrap.contains(&f.entry);
        if wraps {
            wrapped.push(f.entry);
        }
        // (the function's own f_<entry>, under the name the wrapper calls when it is wrapped)
        let own = |a: u64| if wraps { format!("hos_statecmp_body_{a:08x}") } else { format!("f_{a:08x}") };
        match &f.func {
            Some(pf) => {
                // (a PATCH_FUNC: the lifted body is named orig_name; f_<entry> tail-calls the host function)
                m.add(fun, pf.orig_name);
                let mut n = Vec::new();
                sym(&mut n, &part.names, pf.name);
                let n = String::from_utf8(n).expect("utf-8");
                if !extra.is_empty() {
                    extra.push(b'\n');
                }
                write!(
                    extra,
                    "declare void @{n}(ptr captures(none))\ndefine void @{o}(ptr %ctx) {{\n  musttail call void @{n}(ptr %ctx)\n  ret void\n}}",
                    o = own(f.entry)
                )
                .unwrap();
            }
            None => m.add(fun, fname),
        }
        m.defined.insert(fname);
        lifted += 1;
        for n in aliases.get(&f.entry).into_iter().flatten() {
            if !extra.is_empty() {
                extra.push(b'\n');
            }
            write!(extra, "{} = alias void (ptr), ptr @f_{:08x}", crate::gen::llvm_sym(n), f.entry).unwrap();
        }
    }
    // (the setjmp owners whose sjcall_ stub the functions call, by address as their declarations sort)
    let mut stubs: Vec<u64> = m
        .decls()
        .filter_map(|d| match d {
            Decl::Fn(Sym::SjCall(e)) => Some(*e),
            _ => None,
        })
        .collect();
    stubs.sort_unstable();
    if !stubs.is_empty() {
        for &e in &stubs {
            m.defined.insert(Sym::SjCall(e));
        }
        if !extra.is_empty() {
            extra.push(b'\n');
        }
        extra.extend_from_slice(b"declare void @hos_sj_call(ptr captures(none), ptr, i64, i64, i64, i64, ptr, ptr, ptr, ptr)");
        for &e in &stubs {
            let k = sj_rets.binary_search_by_key(&e, |r| r[0]);
            let r = sj_rets[k.unwrap_or_else(|_| panic!("export: no sj_rets of {e:#x}"))];
            // (the owner, and its setjmp return addresses with their functions: a longjmp's target runs from there)
            for &a in [e].iter().chain(r[1..].iter().filter(|&&a| a != 0)) {
                if !m.defined.contains(&Sym::Entry(a)) {
                    m.declare(Decl::Fn(Sym::Entry(a)));
                }
            }
            let f = |a: u64| if a == 0 { "null".to_string() } else { format!("@f_{a:08x}") };
            write!(
                extra,
                "\ndefine internal void @sjcall_{e:08x}(ptr %ctx) {{\n  call void @hos_sj_call(ptr %ctx, ptr @f_{e:08x}, i64 {}, i64 {}, i64 {}, i64 {}, ptr {}, ptr {}, ptr {}, ptr {})\n  ret void\n}}",
                r[1], r[2], r[3], r[4], f(r[1]), f(r[2]), f(r[3]), f(r[4])
            )
            .unwrap();
        }
    }
    let (head, mut body) = m.finish();
    for &e in &wrapped {
        // (a lifted body: its definition renamed (emit.rs writes `define void @f_<entry>(`); a patched function's f_ was
        // written under the body's name above)
        let (from, to) = (format!("define void @f_{e:08x}("), format!("define void @hos_statecmp_body_{e:08x}("));
        if let Some(k) = body.windows(from.len()).position(|x| x == from.as_bytes()) {
            body.splice(k..k + from.len(), to.bytes());
        }
    }
    body.extend_from_slice(&extra);
    if !wrapped.is_empty() {
        body.extend_from_slice(b"\ndeclare void @hos_statecmp_enter(ptr captures(none), i64)\ndeclare void @hos_statecmp_leave(ptr captures(none), i64)");
        for &e in &wrapped {
            write!(
                body,
                "\ndefine void @f_{e:08x}(ptr %ctx) {{\n  call void @hos_statecmp_enter(ptr %ctx, i64 {e})\n  call void @hos_statecmp_body_{e:08x}(ptr %ctx)\n  call void @hos_statecmp_leave(ptr %ctx, i64 {e})\n  ret void\n}}"
            )
            .unwrap();
        }
    }
    write!(body, "\n; code pointer sites: {n_code}\n").unwrap();
    w.body = body;
    Lifted { head, lifted, sites: n_code as usize, skipped, redirected }
}

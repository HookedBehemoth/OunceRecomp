//! One partition's IR text: its functions, the replaced functions' tail calls and the
//! code-pointer-sites trailer.

use crate::callees::Callees;
use crate::build::{build, scope, Prog, Scratch};
use crate::emit::{params, sym, tail_to, Module, CC, RET};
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

/// f_<entry> of a replaced function: a tail call of the host's entry, which is a guest function itself
fn host_tail(own: &str, host: &str) -> String {
    format!("define {CC} {RET} @{own}({}) {{\n{}}}", params(), tail_to(host))
}

/// `aliases`: {entry: names} of the lifted functions (runtime/patch.h IMAGE_FN, GUEST_FN), each defined beside its
/// function as an alias of f_<entry>. `wrap`: the entries of a statecmp build (Opts::wrap), each function's own
/// f_<entry> named hos_statecmp_body_<entry> and f_<entry> a call of it between hos_statecmp_enter and
/// hos_statecmp_leave (libs/src/ounce/ounce_StateCompare.cpp), so every call that reaches f_<entry> (a BL, a tail branch, a code pointer, a
/// GUEST_CALL's body) is seen, the game's body or a patch's entry alike
#[allow(clippy::too_many_arguments)]
pub fn lift_part(w: &mut Worker, meta: &Meta, img_base: u64, code_targets: &HashSet<u64>, callees: &Callees, part: &Part, skip: bool, aliases: &BTreeMap<u64, Vec<String>>, wrap: &[u64]) -> Lifted {
    let insns = part.functions.iter().map(|f| f.pcs.len()).sum();
    let mut m = Module::new(&part.names, img_base, std::mem::take(&mut w.body), insns);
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
        let prog = Prog::new(f, code_targets, callees);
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
                // (a replaced function: the lifted body is named orig_name; f_<entry> tail-calls the host function)
                m.add(fun, pf.orig_name);
                let mut n = Vec::new();
                sym(&mut n, &part.names, pf.name);
                let n = String::from_utf8(n).expect("utf-8");
                if !extra.is_empty() {
                    extra.push(b'\n');
                }
                write!(extra, "{}\n{}", crate::emit::declare_fn(&n), host_tail(&own(f.entry), &n)).unwrap();
            }
            None => m.add(fun, fname),
        }
        m.defined.insert(fname);
        lifted += 1;
        for n in aliases.get(&f.entry).into_iter().flatten() {
            if !extra.is_empty() {
                extra.push(b'\n');
            }
            write!(extra, "{} = alias void (), ptr @f_{:08x}", crate::gen::llvm_sym(n), f.entry).unwrap();
        }
    }
    let (head, mut body) = m.finish();
    for &e in &wrapped {
        // (a lifted body: its definition renamed (emit.rs writes `define void @f_<entry>(`); a patched function's f_ was
        // written under the body's name above)
        let (from, to) = (format!("define {CC} {RET} @f_{e:08x}("), format!("define {CC} {RET} @hos_statecmp_body_{e:08x}("));
        if let Some(k) = body.windows(from.len()).position(|x| x == from.as_bytes()) {
            body.splice(k..k + from.len(), to.bytes());
        }
    }
    body.extend_from_slice(&extra);
    if !wrapped.is_empty() {
        // (x0-x7 in memory for the dump's roots, x30 the caller; x0 after the call)
        body.extend_from_slice(b"\ndeclare void @hos_statecmp_enter(i64, i64, ptr)\ndeclare void @hos_statecmp_leave(i64, i64)");
        for &e in &wrapped {
            write!(body, "\ndefine {CC} {RET} @f_{e:08x}({p}) {{\n  %regs = alloca [8 x i64], align 16\n", p = params()).unwrap();
            for k in 0..8 {
                write!(body, "  %r{k}p = getelementptr i64, ptr %regs, i64 {k}\n  store i64 %a.x{k}, ptr %r{k}p, align 8\n").unwrap();
            }
            write!(
                body,
                "  call void @hos_statecmp_enter(i64 {e}, i64 %a.x30, ptr %regs)\n  %r = call {CC} {RET} @hos_statecmp_body_{e:08x}({p})\n  %r0 = extractvalue {RET} %r, 0\n  call void @hos_statecmp_leave(i64 {e}, i64 %r0)\n  ret {RET} %r\n}}",
                p = params()
            )
            .unwrap();
        }
    }
    write!(body, "\n; code pointer sites: {n_code}\n").unwrap();
    w.body = body;
    Lifted { head, lifted, sites: n_code as usize, skipped, redirected }
}

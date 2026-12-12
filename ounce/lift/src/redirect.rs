//! PATCH_REDIRECT (runtime/patch.h): after a function's build, its accesses of a redirected range whose address the
//! lift knows, and its 8-byte loads of the range's slots, go through the host's thread-local cell.
//!
//! An address is known when it is an image address (ADRP, ADR, a literal's), a constant added to or taken from one, or a
//! block parameter every predecessor passes the same known address for (an ADRP before a branch or a loop). The
//! parameters are a fixed point: unknown until a predecessor passes something, then one address, or not one (two
//! addresses, or anything else; the entry block's parameters are the caller's registers: not one). A plain or atomic
//! access at addr + k of a range [addr, addr + size) then takes its address from Op::Redirect + k; an 8-byte load of a
//! slot (a relocated word holding addr: the GOT's) is Op::Redirect itself. Op::Redirect is the cell's value when it is
//! not 0, else addr: with every cell 0 the function does what the game's does, one thread-local load and a select more.
//! An address that comes from memory or from a register a call left (the context's) is not known: such accesses are not
//! redirected (the declaration's author checks the count the lift prints against the image's references).

use crate::export::MetaRedirect;
use crate::ir::{BinOp, BlockId, Function, Op, ValueId, Var};
use crate::ty::I64;
use std::collections::{HashMap, HashSet};
use std::sync::{Mutex, OnceLock};

#[derive(Clone, Copy, PartialEq, Debug)]
enum K {
    /// no predecessor has said yet
    Top,
    At(u64),
    /// not one address
    Bottom,
}

fn meet(a: K, b: K) -> K {
    match (a, b) {
        (K::Top, x) | (x, K::Top) => x,
        (K::At(x), K::At(y)) if x == y => K::At(x),
        _ => K::Bottom,
    }
}

fn shift(k: K, d: u64) -> K {
    match k {
        K::At(a) => K::At(a.wrapping_add(d)),
        k => k,
    }
}

/// the address v holds where the lift knows it (lat: the parameters')
fn known(f: &Function, lat: &HashMap<ValueId, K>, v: ValueId) -> K {
    let x = f.v(v);
    if x.ty != I64 {
        return K::Bottom;
    }
    match x.op {
        Op::ImgAddr(a) => K::At(a),
        Op::Param(_) => lat.get(&v).copied().unwrap_or(K::Bottom),
        Op::Bin(BinOp::Add) => {
            let (a, b) = (f.arg(v, 0), f.arg(v, 1));
            match (f.konst(a), f.konst(b)) {
                (_, Some(c)) => shift(known(f, lat, a), c as u64),
                (Some(c), _) => shift(known(f, lat, b), c as u64),
                _ => K::Bottom,
            }
        }
        Op::Bin(BinOp::Sub) => match f.konst(f.arg(v, 1)) {
            Some(c) => shift(known(f, lat, f.arg(v, 0)), (c as u64).wrapping_neg()),
            None => K::Bottom,
        },
        _ => K::Bottom,
    }
}

/// the cell's name for Op::Redirect (each name leaked once)
pub fn intern(s: &str) -> &'static str {
    static NAMES: OnceLock<Mutex<HashSet<&'static str>>> = OnceLock::new();
    let mut g = NAMES.get_or_init(Default::default).lock().unwrap();
    if let Some(&n) = g.get(s) {
        return n;
    }
    let n: &'static str = Box::leak(s.to_string().into_boxed_str());
    g.insert(n);
    n
}

/// rewrites f (after build: its blocks' parameters and predecessors final) for the redirects rs: (accesses of a range,
/// loads of a slot) rewritten
pub fn apply(f: &mut Function, rs: &[MetaRedirect]) -> (u32, u32) {
    if rs.is_empty() {
        return (0, 0);
    }
    let entry = f.entry_block();
    let mut param: Vec<(ValueId, BlockId, Var)> = Vec::new();
    for &b in &f.order {
        for &(var, v) in &f.b(b).params {
            param.push((v, b, var));
        }
    }
    let mut lat: HashMap<ValueId, K> = param.iter().map(|&(v, b, _)| (v, if b == entry { K::Bottom } else { K::Top })).collect();
    loop {
        let mut changed = false;
        for &(v, b, var) in &param {
            if b == entry {
                continue;
            }
            let mut k = K::Top;
            for &p in &f.b(b).preds {
                k = meet(
                    k,
                    match f.b(p).defs[var as usize] {
                        Some(i) if i == v => K::Top,
                        Some(i) => known(f, &lat, i),
                        None => K::Bottom,
                    },
                );
            }
            if lat[&v] != k {
                lat.insert(v, k);
                changed = true;
            }
        }
        if !changed {
            break;
        }
    }
    let (mut ranges, mut slots) = (0, 0);
    for bi in 0..f.order.len() {
        let b = f.order[bi];
        let ops = std::mem::take(&mut f.bm(b).ops);
        let mut out = Vec::with_capacity(ops.len());
        for v in ops {
            if matches!(f.v(v).op, Op::Load | Op::ALoad(_) | Op::Store | Op::AStore(_) | Op::Rmw(_) | Op::Cas) {
                if let K::At(a) = known(f, &lat, f.arg(v, 0)) {
                    if let Some(r) = rs.iter().find(|r| a >= r.addr && a - r.addr < r.size) {
                        let base = f.new_value(I64, Op::Redirect { cell: intern(&r.cell), addr: r.addr }, &[]);
                        out.push(base);
                        let at = if a == r.addr {
                            base
                        } else {
                            let k = f.new_value(I64, Op::Const((a - r.addr) as u128), &[]);
                            let s = f.new_value(I64, Op::Bin(BinOp::Add), &[base, k]);
                            out.push(s);
                            s
                        };
                        f.set_arg(v, 0, at);
                        ranges += 1;
                    } else if matches!(f.v(v).op, Op::Load) && f.ty(v) == I64 {
                        if let Some(r) = rs.iter().find(|r| r.slots.contains(&a)) {
                            f.set_op(v, Op::Redirect { cell: intern(&r.cell), addr: r.addr });
                            slots += 1;
                        }
                    }
                }
            }
            out.push(v);
        }
        f.bm(b).ops = out;
    }
    (ranges, slots)
}

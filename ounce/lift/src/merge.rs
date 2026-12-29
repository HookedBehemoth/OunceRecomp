//! Bodies that the discovery cut where a branch is no call: the code there goes on in the same frame, with registers that no
//! call hands over. So the function that branches gets the target's code too, and the branch stays inside it. The target
//! keeps its own function, for who calls it.
//!
//! Two signs of a cut, each in the function's own code: the branch leaves with the frame still allocated (SP is not what it
//! was at the entry); the code runs into the next entry with no branch.

use crate::build::target;
use crate::export::{Func, Part};
use crate::ir::Sym;
use crate::regs::{def_use, SPM};
use crate::sem::{self, Kind};
use ounce_decode::{decode, Fld};
use rayon::prelude::*;
use std::collections::{BTreeSet, HashMap, HashSet};

/// what an instruction adds to SP: None when it sets SP to something else
fn sp_step(w: u32) -> Option<i64> {
    let signed = |v: u32, bits: u32| ((v << (32 - bits)) as i32 >> (32 - bits)) as i64;
    let (rd, rn) = (w & 31, w >> 5 & 31);
    // (ADD, SUB (immediate), 64 bits)
    if matches!(w >> 23, 0x122 | 0x1A2) && rd == 31 {
        let imm = ((w >> 10 & 0xFFF) as i64) << (12 * (w >> 22 & 1));
        return (rn == 31).then_some(if w >> 30 & 1 != 0 { -imm } else { imm });
    }
    if rn == 31 {
        // (LDP, STP, post- and pre-indexed)
        if w >> 27 & 7 == 0b101 && w >> 25 & 1 == 0 && w >> 23 & 1 == 1 {
            let (opc, vector) = (w >> 30, w >> 26 & 1 != 0);
            let size = if vector { 4 << opc } else if opc == 2 { 8 } else { 4 };
            return Some(signed(w >> 15 & 0x7F, 7) * size);
        }
        // (LDR, STR (immediate), post- and pre-indexed)
        if w >> 27 & 7 == 0b111 && w >> 24 & 3 == 0 && w >> 21 & 1 == 0 && w >> 10 & 1 == 1 {
            return Some(signed(w >> 12 & 0x1FF, 9));
        }
    }
    (def_use(w).1 & SPM == 0).then_some(0)
}

/// the functions that f's code enters as code of its own
fn cuts(f: &Func, lifted: &HashSet<u64>) -> Vec<u64> {
    let at = |pc: u64| f.pcs.binary_search(&pc).ok();
    let inside = |pc: u64| at(pc).is_some() && (pc == f.entry || f.body_entries.binary_search(&pc).is_err());
    let mut out = BTreeSet::new();
    let mut seen: HashSet<u64> = HashSet::from([f.entry]);
    let mut todo: Vec<(u64, Option<i64>)> = vec![(f.entry, Some(0))];
    while let Some((pc, sp)) = todo.pop() {
        let Some(k) = at(pc) else { continue };
        let w = f.words[k];
        let Some(i) = decode(w) else { continue };
        let mut to: Vec<u64> = Vec::new();
        let mut next = sp;
        match sem::kind(&i) {
            Kind::B if i.f(Fld::op) == 0 => to.extend(target(&i, pc)),
            Kind::Bcond | Kind::Cbz | Kind::Tbz => to.extend(target(&i, pc).into_iter().chain([pc + 4])),
            Kind::Br => to.extend(f.jt.binary_search_by_key(&pc, |r| r.0).ok().map_or(&[][..], |k| &f.jt[k].1)),
            // (a call returns to the body, or not at all; an SVC too)
            Kind::B | Kind::Blr | Kind::Exc => to.extend(inside(pc + 4).then_some(pc + 4)),
            Kind::Sem(..) => {
                next = sp.zip(sp_step(w)).map(|(a, b)| a + b);
                if !inside(pc + 4) && lifted.contains(&(pc + 4)) {
                    out.insert(pc + 4);
                } else {
                    to.push(pc + 4);
                }
            }
            Kind::Ret | Kind::Udf | Kind::Missing => {}
        }
        for t in to {
            if inside(t) {
                if seen.insert(t) {
                    todo.push((t, next));
                }
            } else if next.is_some_and(|d| d != 0) && lifted.contains(&t) {
                out.insert(t);
            }
        }
    }
    out.remove(&f.entry);
    out.into_iter().collect()
}

/// {function: the entries whose bodies it takes}, by the partitions before any merge
pub fn find(parts: &[Part]) -> Vec<(u64, Vec<u64>)> {
    // (a replaced function's body is the host's)
    let lifted: HashSet<u64> = parts.iter().flat_map(|p| &p.functions).filter(|f| f.func.is_none() && f.plt.is_none()).map(|f| f.entry).collect();
    let cuts: HashMap<u64, Vec<u64>> =
        parts.par_iter().flat_map_iter(|p| &p.functions).filter(|f| f.plt.is_none()).map(|f| (f.entry, cuts(f, &lifted))).filter(|c| !c.1.is_empty()).collect();
    let mut out: Vec<(u64, Vec<u64>)> = cuts
        .iter()
        .map(|(&e, first)| {
            // (a body taken has its own cuts: theirs too)
            let (mut all, mut todo) = (BTreeSet::new(), first.clone());
            while let Some(t) = todo.pop() {
                if t != e && all.insert(t) {
                    todo.extend(cuts.get(&t).into_iter().flatten());
                }
            }
            (e, all.into_iter().collect())
        })
        .collect();
    out.sort_unstable();
    out
}

/// gives each function of `merges` the bodies it takes; the code pointer sites each partition gains, by partition
pub fn apply(parts: &mut [Part], merges: &[(u64, Vec<u64>)]) -> Vec<u64> {
    let at: HashMap<u64, (usize, usize)> =
        parts.iter().enumerate().flat_map(|(p, part)| part.functions.iter().enumerate().map(move |(k, f)| (f.entry, (p, k)))).collect();
    // (the bodies as they were: a function that is taken may take others itself; a patch row's function named as text, as
    // each partition numbers its names)
    let mut taken: HashMap<u64, (Func, Vec<String>, Vec<String>)> = HashMap::new();
    for t in merges.iter().flat_map(|m| &m.1) {
        let (p, k) = at[t];
        let f = &parts[p].functions[k];
        let text = |s: Sym| {
            let mut v = Vec::new();
            crate::emit::sym(&mut v, &parts[p].names, s);
            String::from_utf8(v).expect("utf-8")
        };
        taken.entry(*t).or_insert_with(|| (f.clone(), f.rows.iter().map(|r| text(r.func)).collect(), f.values.iter().map(|r| text(r.func)).collect()));
    }
    let mut gained = vec![0u64; parts.len()];
    for (e, targets) in merges {
        let (p, k) = at[e];
        let Part { functions, names, .. } = &mut parts[p];
        let f = &mut functions[k];
        for t in targets {
            let (g, rows, values) = &taken[t];
            let have: BTreeSet<u64> = f.pcs.iter().copied().collect();
            let new = |pc: u64| !have.contains(&pc);
            let mut code: Vec<(u64, u32)> = f.pcs.iter().copied().zip(f.words.iter().copied()).collect();
            code.extend(g.pcs.iter().copied().zip(g.words.iter().copied()).filter(|c| new(c.0)));
            code.sort_unstable();
            (f.pcs, f.words) = code.into_iter().unzip();
            f.body_entries.extend(g.body_entries.iter().filter(|&&x| new(x)));
            f.jt.extend(g.jt.iter().filter(|r| new(r.0)).cloned());
            f.jt.sort_unstable_by_key(|r| r.0);
            f.jt_index.extend(g.jt_index.iter().filter(|r| new(r.0)).cloned());
            f.jt_index.sort_unstable_by_key(|r| r.0);
            let sites: Vec<_> = g.code_sites.iter().filter(|r| new(r.0)).cloned().collect();
            gained[p] += sites.len() as u64;
            f.code_sites.extend(sites);
            f.code_sites.sort_unstable_by_key(|r| r.0);
            f.setjmps.extend(g.setjmps.iter().filter(|&&r| new(r - 4)));
            for (r, n) in g.rows.iter().zip(rows).filter(|r| new(r.0.pc)) {
                f.rows.push(crate::export::AtRow { func: names.sym(n), ..r.clone() });
            }
            for (r, n) in g.values.iter().zip(values).filter(|r| new(r.0.pc)) {
                f.values.push(crate::export::ValueRow { func: names.sym(n), ..r.clone() });
            }
            f.merged.push(*t);
        }
        f.body_entries.retain(|x| !targets.contains(x));
        f.body_entries.sort_unstable();
        f.body_entries.dedup();
        f.setjmps.sort_unstable();
        f.merged.sort_unstable();
    }
    gained
}


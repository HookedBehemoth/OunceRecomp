//! A guest function -> IR, and the patch rows' lowering.

use crate::callees::Callees;
use crate::export::{AtArg, AtRow, Func, Mode, Reg, ValueArg, ValueRow};
use crate::ir::*;
use crate::sem;
use crate::sem::{Code, Kind};
use crate::sem::int::{cond, getx, setx, sx};
use crate::ty::{Ty, I128, I32, I64, V2I64};
use ounce_decode::{decode, Insn, Fld};
use std::collections::{HashMap, HashSet};

/// what lifting one function needs to know (build_ir.Program, for one function: the export's facts)
pub struct Prog<'a> {
    pub entry: u64,
    /// the body's pcs, ascending
    pub body: &'a [u64],
    /// the body's pcs that are function entries, ascending
    pub entries: &'a [u64],
    /// by br
    pub jt: &'a [(u64, Vec<u64>)],
    pub jt_index: &'a [(u64, u64, u32, u32, Vec<u64>)],
    pub code_targets: &'a HashSet<u64>,
    /// by pc
    pub code_sites: &'a [(u64, u64, Option<u64>)],
    pub probes: HashMap<u64, &'a ValueRow>,
    pub before: HashMap<u64, Vec<&'a AtRow>>,
    pub after: HashMap<u64, Vec<&'a AtRow>>,
    pub replace: HashMap<u64, Vec<&'a AtRow>>,
    pub callees: &'a Callees,
    /// the function is a setjmp (horizon.toml setjmp_names)
    pub setjmp: bool,
    /// the return addresses of the function's own setjmp calls, ascending
    pub setjmps: &'a [u64],
    /// the function is longjmp (horizon.toml longjmp_names): its BR goes to a setjmp return address
    pub longjmp: bool,
}

impl<'a> Prog<'a> {
    pub fn new(f: &'a Func, code_targets: &'a HashSet<u64>, callees: &'a Callees) -> Prog<'a> {
        let mut p = Prog {
            entry: f.entry,
            body: &f.pcs,
            entries: &f.body_entries,
            jt: &f.jt,
            jt_index: &f.jt_index,
            code_targets,
            code_sites: &f.code_sites,
            probes: f.values.iter().map(|v| (v.pc, v)).collect(),
            before: HashMap::new(),
            after: HashMap::new(),
            replace: HashMap::new(),
            callees,
            setjmp: f.setjmp,
            setjmps: &f.setjmps,
            longjmp: f.longjmp,
        };
        for r in &f.rows {
            let m = match r.mode {
                Mode::Before => &mut p.before,
                Mode::After => &mut p.after,
                Mode::Instead => &mut p.replace,
            };
            m.entry(r.pc).or_default().push(r);
        }
        p
    }
    fn callee(&self, t: u64) -> u64 {
        self.callees.callee(t)
    }
    /// GUEST_ANSWER_SDK: the constant a call of c is answered with
    fn answer(&self, c: u64) -> Option<u64> {
        self.callees.answers.get(&c).copied()
    }
    /// a branch to t stays in the function (a goto), or leaves it (a tail call)
    fn inside(&self, t: u64) -> bool {
        self.in_body(t) && (t == self.entry || self.entries.binary_search(&t).is_err())
    }
    fn in_body(&self, pc: u64) -> bool {
        self.body.binary_search(&pc).is_ok()
    }
    /// the jump table's targets of the BR at pc
    fn jt(&self, pc: u64) -> Option<&'a [u64]> {
        self.jt.binary_search_by_key(&pc, |r| r.0).ok().map(|k| &self.jt[k].1[..])
    }
    /// (entry, page) of the code pointer site at pc
    fn code_site(&self, pc: u64) -> Option<(u64, Option<u64>)> {
        self.code_sites.binary_search_by_key(&pc, |r| r.0).ok().map(|k| (self.code_sites[k].1, self.code_sites[k].2))
    }
}

pub fn target(i: &Insn, pc: u64) -> Option<u64> {
    let off = match sem::kind(i) {
        Kind::B => sx(i.f(Fld::imm26), 26),
        Kind::Bcond | Kind::Cbz => sx(i.f(Fld::imm19), 19),
        Kind::Tbz => sx(i.f(Fld::imm14), 14),
        _ => return None,
    };
    Some((pc as i128 + (off << 2)) as u64)
}

/// None if every instruction decodes and has a template (the bin's "skipped: template X" otherwise)
pub fn scope(pcs: &[u64], words: &[u32]) -> Option<String> {
    for (&pc, &w) in pcs.iter().zip(words) {
        let i = match decode(w) {
            Some(i) => i,
            None => return Some(format!("word {w:08x} at {pc:#x} not decoded")),
        };
        if let Kind::Missing = sem::kind(&i) {
            return Some(format!("template {}", i.enc.template));
        }
    }
    None
}

/// a worker's buffers for build's per-function work, kept from one function to the next
#[derive(Default)]
pub struct Scratch {
    insns: Vec<Insn>,
    /// a bit per instruction: a block starts there
    leader: Vec<bool>,
    /// the blocks leaving the function (tail calls, indirect jumps, answers)
    exits: Vec<BlockId>,
    /// a byte per block: reached, or the depth-first search's state
    mark: Vec<u8>,
    /// blocks to visit, or the blocks closing a cycle
    blocks: Vec<BlockId>,
    stack: Vec<(BlockId, usize)>,
}

/// the function's IR into fun (emptied first: a worker lifts every function into the same one)
pub fn build(f: &Func, prog: &Prog, fun: &mut Function, sc: &mut Scratch) {
    let (entry, pcs, words) = (f.entry, &f.pcs[..], &f.words[..]);
    fun.reset(entry);
    fun.saves_context = prog.setjmp;
    if let Some(plt) = &f.plt {
        let e = fun.block(BKey::Pc(entry));
        let mut b = Builder::new(fun);
        b.at(e);
        let s = b.imgaddr(plt.slot);
        b.set(x(16), s);
        let t = if plt.target_is_code { b.codeaddr(plt.target) } else { b.imgaddr(plt.target) };
        b.set(x(17), t);
        let args = b.abi_args();
        fun.bm(e).term = Some(Term::Tail(Sym::Entry(prog.callee(plt.target)), Box::new(args)));
        fun.link();
        finish(fun);
        return;
    }
    let Scratch { insns, leader, exits, mark, blocks, stack } = sc;
    exits.clear();

    // the BR's table index read at its load: BR -> (block, value)
    let mut index_load: HashMap<u64, (u64, u32, u32)> = HashMap::new();
    // (plan::parts keeps the tables whose load is in the body with no probe or row up to the BR)
    for (br, load, reg, opt, _) in prog.jt_index {
        index_load.insert(*load, (*br, *reg, *opt));
    }
    let mut index_at: HashMap<u64, (BlockId, ValueId)> = HashMap::new();
    insns.clear();
    insns.extend(words.iter().map(|&w| decode(w).expect("decode")));
    // (a block starts at each instruction marked: a branch target in the body, the one after a branch)
    leader.clear();
    leader.resize(pcs.len(), false);
    let mut lead = |pc: u64| {
        if let Ok(k) = pcs.binary_search(&pc) {
            leader[k] = true;
        }
    };
    lead(entry);
    for (k, &pc) in pcs.iter().enumerate() {
        let i = &insns[k];
        let kd = sem::kind(i);
        if kd.is_term() {
            if let Some(tg) = target(i, pc) {
                lead(tg);
            }
            if let Kind::Br = kd {
                for &x in prog.jt(pc).unwrap_or(&[]) {
                    lead(x);
                }
            }
            lead(pc + 4);
        }
    }
    fun.block(BKey::Pc(entry));

    // the block a branch to t goes to: one of the function's, or a tail-call exit
    // (an answered callee, GUEST_ANSWER_SDK: a return with x0 the answer)
    fn goto(b: &mut Builder, prog: &Prog, exits: &mut Vec<BlockId>, t: u64) -> BlockId {
        if prog.inside(t) {
            return b.f.block(BKey::Pc(t));
        }
        let callee = prog.callee(t);
        let answer = prog.answer(callee);
        let key = BKey::Exit(if answer.is_some() { b'a' } else { b't' }, t);
        if let Some(blk) = b.f.find(key) {
            return blk;
        }
        let blk = b.f.block(key);
        exits.push(blk);
        let (here, cmp) = (b.blk, b.cmp);
        b.at(blk);
        let term = match answer {
            None => Term::Tail(Sym::Entry(callee), Box::new(b.abi_args())),
            Some(answer) => {
                let v = b.c64(answer as i128);
                b.set(x(0), v);
                Term::Ret(b.abi_results())
            }
        };
        b.f.bm(blk).term = Some(term);
        b.blk = here;
        b.cmp = cmp;
        blk
    }

    let mut cur: Option<BlockId> = None;
    let mut b = Builder::new(fun);
    // (a setjmp owner: the blocks that leave it release its frames)
    let mut leaves: Vec<BlockId> = Vec::new();
    for (k, &pc) in pcs.iter().enumerate() {
        if leader[k] || cur.is_none() {
            let nxt = b.f.block(BKey::Pc(pc));
            if let Some(c) = cur {
                if b.f.b(c).term.is_none() {
                    b.f.bm(c).term = Some(Term::Br(nxt));
                }
            }
            cur = Some(nxt);
            b.at(nxt);
        }
        let c = cur.unwrap();
        for row in prog.before.get(&pc).map(|v| v.as_slice()).unwrap_or(&[]) {
            at_post(&mut b, row);
        }
        if let Some(&(br, reg, opt)) = index_load.get(&pc) {
            let mut v = b.get(x(reg));
            if opt == 2 || opt == 6 {
                let t = b.trunc(v, I32);
                v = if opt == 2 { b.zext(t, I64) } else { b.sext(t, I64) };
            }
            index_at.insert(br, (c, v));
        }
        let i = &insns[k];
        let kd = sem::kind(i);
        let falls_out = |b: &mut Builder, exits: &mut Vec<BlockId>| {
            let g = goto(b, prog, exits, pc + 4);
            b.f.bm(c).term = Some(Term::Br(g));
        };
        // (a call that ends the body: of a function that does not return, unless the code goes on in the next function)
        let ends_in_call = |b: &mut Builder, exits: &mut Vec<BlockId>| {
            if prog.callees.is_function(pc + 4) {
                falls_out(b, exits);
            } else {
                b.f.bm(c).term = Some(Term::NoReturn(pc, i.word));
            }
        };
        if !kd.is_term() {
            let (lower, code) = match kd {
                Kind::Sem(f, c) => (Some(f), c),
                _ => (None, Code::No),
            };
            let site = prog.code_site(pc);
            let probe = prog.probes.get(&pc).copied();
            if let Some((_, Some(page))) = site {
                if probe.is_none() {
                    let v = b.get(x(i.f(Fld::Rn)));
                    if b.img_addr(v) != Some(page) && b.konst(v) != Some(page as u128) {
                        panic!("code pointer at {pc:#x}: x{} does not hold the page {page:#x} here", i.f(Fld::Rn));
                    }
                }
            }
            match probe {
                Some(p) => value_lower(&mut b, p),
                None => (lower.unwrap_or_else(|| panic!("{}", i.enc.template)))(&mut b, i, pc),
            }
            if let (Some((e, _)), None) = (site, probe) {
                let ca = b.codeaddr(e);
                setx(&mut b, i.f(Fld::Rd), ca, false);
                b.f.code_sites += 1;
            } else if code != Code::No
                && !prog.code_targets.is_empty()
                && (if i.has(Fld::Rd) { i.f(Fld::Rd) } else { 31 }) != 31
                && !(code == Code::Adr && i.f(Fld::op) != 0)
                && (!i.has(Fld::sf) || i.f(Fld::sf) != 0)
            {
                if let Some(v) = b.f.b(c).defs[x(i.f(Fld::Rd)) as usize] {
                    if let Some(k) = b.img_addr(v).or_else(|| b.konst(v).map(|x| x as u64)) {
                        if prog.code_targets.contains(&k) {
                            panic!("f_{k:08x}'s address formed at {pc:#x}, not a code_ptrs.sites shape");
                        }
                    }
                }
            }
            for row in prog.after.get(&pc).map(|v| v.as_slice()).unwrap_or(&[]) {
                at_post(&mut b, row);
            }
            if !prog.in_body(pc + 4) {
                falls_out(&mut b, exits);
                cur = None;
            }
            continue;
        }
        let is_bl = matches!(kd, Kind::B) && i.f(Fld::op) != 0;
        if prog.replace.contains_key(&pc) && (matches!(kd, Kind::Blr) || is_bl) {
            let ra = b.c64(pc as i128 + 4);
            b.set(x(30), ra);
            for row in &prog.replace[&pc] {
                at_post(&mut b, row);
            }
            for row in prog.after.get(&pc).map(|v| v.as_slice()).unwrap_or(&[]) {
                at_post(&mut b, row);
            }
            if !prog.in_body(pc + 4) {
                falls_out(&mut b, exits);
                cur = None;
            }
            continue;
        }
        if is_bl {
            let callee = prog.callee(target(i, pc).unwrap());
            if let Some(answer) = prog.answer(callee) {
                // (GUEST_ANSWER_SDK: no call; x0 the answer, x30 the BL's, everything else as it was)
                let ra = b.c64(pc as i128 + 4);
                b.set(x(30), ra);
                let v = b.c64(answer as i128);
                b.set(x(0), v);
                for row in prog.after.get(&pc).map(|v| v.as_slice()).unwrap_or(&[]) {
                    at_post(&mut b, row);
                }
                if !prog.in_body(pc + 4) {
                    falls_out(&mut b, exits);
                    cur = None;
                }
                continue;
            }
            let ra = b.c64(pc as i128 + 4);
            b.set(x(30), ra);
            let args = b.abi_args();
            let call = b.op(Op::Gcall(Sym::Entry(callee)), Ty::Void, &args);
            b.after_call(call);
            if prog.setjmps.binary_search(&(pc + 4)).is_ok() {
                // (the guest's setjmp has filled its buffer; the host's returns here, a second time when the guest's
                // longjmp jumps to pc + 4. The registers a longjmp restores are this function's own values)
                let mark = match b.f.sj_mark {
                    Some(m) => m,
                    None => {
                        let m = b.f.new_value(I64, Op::SjMark, &[]);
                        b.f.sj_mark = Some(m);
                        m
                    }
                };
                let r = b.op(Op::SjSave(pc + 4), I64, &[mark]);
                b.set(x(0), r);
            }
            for row in prog.after.get(&pc).map(|v| v.as_slice()).unwrap_or(&[]) {
                at_post(&mut b, row);
            }
            if !prog.in_body(pc + 4) {
                ends_in_call(&mut b, exits);
                cur = None;
            }
            continue;
        }
        if let Kind::Blr = kd {
            let rn = i.f(Fld::Rn);
            let tv = if rn != 31 { b.get(x(rn)) } else { b.c64(0) };
            let ra = b.c64(pc as i128 + 4);
            b.set(x(30), ra);
            let mut args = b.abi_args().to_vec();
            args.push(tv);
            let call = b.op(Op::Icall, Ty::Void, &args);
            b.after_call(call);
            for row in prog.after.get(&pc).map(|v| v.as_slice()).unwrap_or(&[]) {
                at_post(&mut b, row);
            }
            if !prog.in_body(pc + 4) {
                ends_in_call(&mut b, exits);
                cur = None;
            }
            continue;
        }
        if matches!(kd, Kind::Exc) && i.f(Fld::opc) == 0 {
            let imm = i.f(Fld::imm16);
            let Some((ins, outs)) = prog.callees.svc(imm) else {
                // (an SVC the host does not declare: a stop)
                b.f.bm(c).term = Some(Term::SvcStop(pc, imm));
                cur = None;
                continue;
            };
            // (hos_svc_<number>(x0..x7, pc, more) -> x0 | x1 << 64, no context: its inputs as values, undefined beyond;
            // its results x0 and x1 from the value, x2 up from more, a local array holding the registers' values before;
            // every other register keeps its value)
            let mut vals = Vec::with_capacity(9 + outs.saturating_sub(2) as usize);
            for k in 0..8 {
                vals.push(if k < ins { b.get(x(k)) } else { b.undef(I64) });
            }
            vals.push(b.c64(pc as i128));
            for k in 2..outs {
                vals.push(b.get(x(k)));
            }
            let kc = b.f.calls.len() as u32;
            b.f.calls.push(Call { effects: true, ctx: false, ..Call::new(Callee::Host(Sym::Svc(imm))) });
            let r = b.op(Op::RowIo { call: kc, nargs: 9 }, I128, &vals);
            if outs > 0 {
                let lo = b.trunc(r, I64);
                b.set(x(0), lo);
            }
            if outs > 1 {
                let s = b.c(64, I128);
                let hi = b.bin(BinOp::Lshr, r, s);
                let hi = b.trunc(hi, I64);
                b.set(x(1), hi);
            }
            for k in 2..outs {
                let v = b.op(Op::RowOut(k - 2), I64, &[r]);
                b.set(x(k), v);
            }
            if !prog.in_body(pc + 4) {
                falls_out(&mut b, exits);
                cur = None;
            }
            continue;
        }
        if prog.after.contains_key(&pc) {
            panic!("code after the branch at {pc:#x}");
        }
        if matches!(kd, Kind::Br) && prog.replace.contains_key(&pc) {
            // (a row in place of a tail call: its result the callee's, then return)
            for row in &prog.replace[&pc] {
                at_post(&mut b, row);
            }
            let r = b.abi_results();
            b.f.bm(c).term = Some(Term::Ret(r));
            leaves.push(c);
            cur = None;
            continue;
        }
        let term = match kd {
            Kind::B => Term::Br(goto(&mut b, prog, exits, target(i, pc).unwrap())),
            Kind::Bcond => {
                let cv = cond(&mut b, i.f(Fld::cond));
                let tb = goto(&mut b, prog, exits, target(i, pc).unwrap());
                let fb = goto(&mut b, prog, exits, pc + 4);
                Term::CondBr(cv, tb, fb)
            }
            Kind::Cbz => {
                let v = getx(&mut b, i.f(Fld::Rt), i.f(Fld::sf), false);
                let t0 = b.ty(v);
                let z = b.c(0, t0);
                let cv = b.icmp(if i.f(Fld::op) != 0 { "ne" } else { "eq" }, v, z);
                let tb = goto(&mut b, prog, exits, target(i, pc).unwrap());
                let fb = goto(&mut b, prog, exits, pc + 4);
                Term::CondBr(cv, tb, fb)
            }
            Kind::Tbz => {
                let bit = i.f(Fld::b5) << 5 | i.f(Fld::b40);
                let rt = i.f(Fld::Rt);
                let r = if rt != 31 { b.get(x(rt)) } else { b.c64(0) };
                let m = b.c64(1i128 << bit);
                let v = b.bin(BinOp::And, r, m);
                let z = b.c64(0);
                let cv = b.icmp(if i.f(Fld::op) != 0 { "ne" } else { "eq" }, v, z);
                let tb = goto(&mut b, prog, exits, target(i, pc).unwrap());
                let fb = goto(&mut b, prog, exits, pc + 4);
                Term::CondBr(cv, tb, fb)
            }
            Kind::Ret => {
                leaves.push(c);
                Term::Ret(b.abi_results())
            }
            Kind::Br => {
                let rn = i.f(Fld::Rn);
                let xv = if rn != 31 { b.get(x(rn)) } else { b.c64(0) };
                let ij = {
                    let key = BKey::Exit(b'j', pc);
                    let blk = b.f.block(key);
                    exits.push(blk);
                    blk
                };
                let mut targets: Vec<u64> = prog.jt(pc).unwrap_or(&[]).to_vec();
                targets.sort();
                targets.dedup();
                let at = index_at.get(&pc).copied();
                if at.is_some_and(|a| a.0 != c) {
                    panic!("f_{entry:08x}: the table of the BR at {pc:#x} is loaded in another block");
                }
                let term = if let Some((_, at)) = at {
                    let tab = &prog.jt_index.iter().find(|r| r.0 == pc).unwrap().4;
                    let cases: Vec<(u64, BlockId)> =
                        tab.iter().enumerate().map(|(n, &t2)| (n as u64, goto(&mut b, prog, exits, t2))).collect();
                    Term::Switch(at, cases, ij)
                } else if !targets.is_empty() {
                    let lo = targets[0];
                    let l = b.imgaddr(lo);
                    let d = b.bin(BinOp::Sub, xv, l);
                    let two = b.c64(2);
                    let idx = b.intr("fshr", I64, &[d, d, two]);
                    let cases: Vec<(u64, BlockId)> =
                        targets.iter().map(|&t2| ((t2 - lo) >> 2, goto(&mut b, prog, exits, t2))).collect();
                    Term::Switch(idx, cases, ij)
                } else {
                    Term::Br(ij)
                };
                let save = b.blk;
                b.at(ij);
                let tv = if rn != 31 { b.get(x(rn)) } else { b.c64(0) };
                let args = b.abi_args();
                b.f.bm(ij).term = Some(Term::IJump(Box::new(IJump { target: tv, pc, longjmp: prog.longjmp, args })));
                b.blk = save;
                term
            }
            _ => Term::Trap(pc, i.word),
        };
        b.f.bm(c).term = Some(term);
        cur = None;
    }
    fun.link();
    if fun.order.iter().any(|&bl| matches!(fun.b(bl).term, Some(Term::NoReturn(..) | Term::SvcStop(..)))) {
        // blocks that only what follows a stop reached: gone
        let e = fun.entry_block();
        mark.clear();
        mark.resize(fun.blocks.len(), 0);
        mark[e.0 as usize] = 1;
        blocks.clear();
        blocks.push(e);
        while let Some(bl) = blocks.pop() {
            for &s in fun.succs(bl) {
                if mark[s.0 as usize] == 0 {
                    mark[s.0 as usize] = 1;
                    blocks.push(s);
                }
            }
        }
        fun.retain_blocks(|bl| mark[bl.0 as usize] != 0);
        exits.retain(|bl| mark[bl.0 as usize] != 0);
    }
    if let Some(mark) = fun.sj_mark {
        for &bl in exits.iter().chain(&leaves) {
            let v = fun.new_value(Ty::Void, Op::SjRelease, &[mark]);
            fun.bm(bl).ops.push(v);
        }
    }
    for &bl in &fun.order {
        if fun.b(bl).term.is_none() {
            panic!("block {} has no terminator", fun.b(bl).name());
        }
    }
    cycle_edges(fun, mark, stack, blocks);
    for &bl in blocks.iter() {
        let v = fun.new_value(Ty::Void, Op::Barrier, &[]);
        fun.bm(bl).ops.push(v);
    }
    finish(fun);
}

/// the blocks whose terminator has an edge closing a cycle (back edges of a depth-first search from the entry, then
/// from any block it did not reach), into out; state and stack: buffers
pub fn cycle_edges(f: &Function, state: &mut Vec<u8>, stack: &mut Vec<(BlockId, usize)>, out: &mut Vec<BlockId>) {
    let entry = f.entry_block();
    // (0 unvisited, 1 on the stack, 2 done)
    state.clear();
    state.resize(f.blocks.len(), 0);
    out.clear();
    stack.clear();
    for root in std::iter::once(entry).chain(f.order.iter().copied().filter(|&b| b != entry)) {
        if state[root.0 as usize] != 0 {
            continue;
        }
        state[root.0 as usize] = 1;
        stack.push((root, 0));
        while let Some(top) = stack.last_mut() {
            let blk = top.0;
            let Some(&nxt) = f.succs(blk).get(top.1) else {
                state[blk.0 as usize] = 2;
                stack.pop();
                continue;
            };
            top.1 += 1;
            match state[nxt.0 as usize] {
                1 => {
                    if out.last() != Some(&blk) {
                        out.push(blk);
                    }
                }
                0 => {
                    state[nxt.0 as usize] = 1;
                    stack.push((nxt, 0));
                }
                _ => {}
            }
        }
    }
    // (each once: state 3 marks one kept)
    out.retain(|b| std::mem::replace(&mut state[b.0 as usize], 3) != 3);
}

// ---- patch rows

/// sem_fp.vread: V register n as ty
pub fn vread(b: &mut Builder, n: u32, ty: Ty) -> ValueId {
    let v = b.get(vreg(n));
    let w = ty.width();
    if w == 128 {
        return b.bitcast(v, ty);
    }
    if ty.is_vec() {
        let c = b.bitcast(v, V2I64);
        let e = b.extract(c, 0);
        return b.bitcast(e, ty);
    }
    let c = b.bitcast(v, Ty::vec(128 / w, ty));
    b.extract(c, 0)
}

/// sem_fp.vwrite: V register n = val zero-extended to 128 bits
pub fn vwrite(b: &mut Builder, n: u32, val: ValueId) {
    let t = b.ty(val);
    let w = t.width();
    if w == 128 {
        let c = b.bitcast(val, Ty::V128);
        b.set(vreg(n), c);
        return;
    }
    let xv = if !matches!(t, Ty::I(_)) { b.bitcast(val, Ty::I(w as u16)) } else { val };
    let xv = b.zext(xv, I64);
    let z = b.zero(Ty::V128);
    let ins = b.insert(z, xv, 0);
    b.set(vreg(n), ins);
}

/// probes.Value.lower: the instruction's result register gets fn(args)
fn value_lower(b: &mut Builder, p: &ValueRow) {
    let mut vals = Vec::with_capacity(p.args.len());
    for &a in &p.args {
        vals.push(match a {
            ValueArg::X(n, off) => {
                let v = getx(b, n, 1, false);
                match off {
                    Some(o) => {
                        let k = b.c64(o);
                        b.bin(BinOp::Add, v, k)
                    }
                    None => v,
                }
            }
            ValueArg::S(n) => vread(b, n, Ty::F32),
        });
    }
    let (ty, n) = match p.result {
        Reg::W(n) => (I32, n),
        Reg::X(n) => (I64, n),
        r => unreachable!("value result {r:?}"),
    };
    let r = b.call(Call::new(Callee::Host(p.func)), ty, &vals);
    setx(b, n, r, false);
}

/// probes.At.post: fn(args) at its place, its result in a register, io registers through a struct
fn at_post(b: &mut Builder, row: &AtRow) {
    // (what the function calls of the guest's runs below this SP: hos_guest.h, HosCallSite)
    let (sp, lr) = (b.get(SP), b.c64(row.pc as i128 + 4));
    b.call(Call { effects: true, ..Call::new(Callee::Rt("hos_call_note")) }, Ty::Void, &[sp, lr]);
    let mut vals = Vec::with_capacity(row.args.len() + row.io.len());
    for &a in &row.args {
        vals.push(match a {
            AtArg::Imm(k) => b.c(k, I32),
            AtArg::Sp => b.get(SP),
            AtArg::Load(base, off) => {
                let v = match base {
                    None => b.get(SP),
                    Some(n) => getx(b, n, 1, false),
                };
                let k = b.c64(off);
                let ad = b.bin(BinOp::Add, v, k);
                b.op(Op::Load, I64, &[ad])
            }
            AtArg::Reg(Reg::X(n)) => getx(b, n, 1, false),
            AtArg::Reg(Reg::W(n)) => getx(b, n, 0, false),
            AtArg::Reg(Reg::Q(n)) => vread(b, n, V2I64),
            AtArg::Reg(Reg::S(n)) => vread(b, n, Ty::F32),
        });
    }
    let ty = match row.result {
        None => Ty::Void,
        Some(Reg::X(_)) => I64,
        Some(Reg::W(_)) => I32,
        Some(Reg::S(_)) => Ty::F32,
        Some(Reg::Q(_)) => V2I64,
    };
    let guest = row.guest;
    let r = if !row.io.is_empty() {
        let nargs = vals.len() as u32;
        for &r in &row.io {
            vals.push(match r {
                Reg::Q(n) => vread(b, n, V2I64),
                Reg::X(n) | Reg::W(n) | Reg::S(n) => getx(b, n, 1, false),
            });
        }
        let k = b.f.calls.len() as u32;
        b.f.calls.push(Call { ctx: guest, ..Call::new(Callee::Host(row.func)) });
        let call = b.op(Op::RowIo { call: k, nargs }, ty, &vals);
        for (k, &r) in row.io.iter().enumerate() {
            let q = matches!(r, Reg::Q(_));
            let v = b.op(Op::RowOut(k as u32), if q { V2I64 } else { I64 }, &[call]);
            match r {
                Reg::Q(n) => vwrite(b, n, v),
                Reg::W(n) => {
                    let v = b.trunc(v, I32);
                    setx(b, n, v, false);
                }
                Reg::X(n) | Reg::S(n) => setx(b, n, v, false),
            }
        }
        call
    } else {
        b.call(Call { effects: true, ctx: guest, ..Call::new(Callee::Host(row.func)) }, ty, &vals)
    };
    match row.result {
        None => {}
        Some(Reg::S(n) | Reg::Q(n)) => vwrite(b, n, r),
        Some(Reg::X(n) | Reg::W(n)) => setx(b, n, r, false),
    }
}

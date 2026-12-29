//! The registers an instruction reads and writes, by its semantic template: what the discovery follows a jump table's index
//! through (plan.rs), and what `ounce-lift site` prints.

use crate::ir::*;
use crate::sem::{self, Kind};
use ounce_decode::{decode, Fld, Insn};
use std::cell::RefCell;

/// SP's bit in a mask of registers (ir::VARS' order: x0-x30, sp, n z c v, v0-v31)
pub const SPM: u128 = 1 << 31;
const NZCV: u128 = 0xF << 32;
const X30: u128 = 1 << 30;
const fn xm(n: u32) -> u128 {
    1u128 << n
}
const fn range(lo: u32, hi: u32) -> u128 {
    (1u128 << hi) - (1u128 << lo)
}

/// a worker's def/use cache: direct-mapped by word, and the scratch function the templates run on
struct DefUse {
    f: Function,
    slots: Vec<(u32, bool, u128, u128)>,
}

const DU_BITS: u32 = 16;

impl DefUse {
    fn new() -> DefUse {
        DefUse { f: Function::new(0), slots: vec![(0, false, 0, 0); 1 << DU_BITS] }
    }
    /// (use, def) of a decoded instruction
    fn get(&mut self, i: &Insn) -> (u128, u128) {
        let w = i.word;
        let h = (w.wrapping_mul(0x9E37_79B1) >> (32 - DU_BITS)) as usize;
        let s = self.slots[h];
        if s.1 && s.0 == w {
            return (s.2, s.3);
        }
        let got = self.compute(i);
        self.slots[h] = (w, true, got.0, got.1);
        got
    }
    fn compute(&mut self, i: &Insn) -> (u128, u128) {
        let run = |f: &mut Function, go: &mut dyn FnMut(&mut Builder)| -> (u128, u128) {
            f.reset(0);
            let blk = f.block(BKey::Pc(0));
            {
                let mut b = Builder::new(f);
                b.at(blk);
                go(&mut b);
            }
            let u = f.b(blk).params.iter().fold(0u128, |m, &(v, _)| m | bit(v));
            (u, f.written)
        };
        match sem::kind(i) {
            Kind::B => (0, if i.f(Fld::op) != 0 { X30 } else { 0 }),
            Kind::Bcond => (run(&mut self.f, &mut |b| {
                sem::int::cond(b, i.f(Fld::cond));
            }).0, 0),
            Kind::Cbz | Kind::Tbz => (run(&mut self.f, &mut |b| {
                sem::int::getx(b, i.f(Fld::Rt), 1, false);
            }).0, 0),
            Kind::Br | Kind::Blr => {
                let rn = i.f(Fld::Rn);
                (if rn != 31 { xm(rn) } else { 0 }, if matches!(sem::kind(i), Kind::Blr) { X30 } else { 0 })
            }
            Kind::Exc => {
                if i.f(Fld::opc) == 0 {
                    (range(0, 8), range(0, 8))
                } else {
                    (0, 0)
                }
            }
            Kind::Ret | Kind::Udf | Kind::Missing => (0, 0),
            Kind::Sem(t, _) => run(&mut self.f, &mut |b| t(b, i, 0x1000)),
        }
    }
}

thread_local! {
    static DU: RefCell<DefUse> = RefCell::new(DefUse::new());
}

/// (use, def) of a word's instruction: the registers its template reads and writes (0, 0 when it does not decode)
pub fn def_use(w: u32) -> (u128, u128) {
    match decode(w) {
        None => (0, 0),
        Some(i) => DU.with(|du| du.borrow_mut().get(&i)),
    }
}

/// the register names of a mask (ir.VARS order)
pub fn mask_names(m: u128) -> Vec<String> {
    (0..crate::ir::NVARS as u32)
        .filter(|&b| m >> b & 1 != 0)
        .map(|b| match b {
            0..=30 => format!("x{b}"),
            31 => "sp".into(),
            32 => "n".into(),
            33 => "z".into(),
            34 => "c".into(),
            35 => "v".into(),
            _ => format!("v{}", b - 36),
        })
        .collect()
}

/// a register mask as text: x0-x3,x8,sp,nzcv,v0-v1 (patch.regs)
pub fn regs(m: u128) -> String {
    let mut out: Vec<String> = Vec::new();
    for (prefix, base) in [("x", 0u32), ("v", 36u32)] {
        let n = if prefix == "x" { 31 } else { 32 };
        let mut k = 0;
        while k < n {
            if m >> (base + k) & 1 != 0 {
                let a = k;
                while k + 1 < n && m >> (base + k + 1) & 1 != 0 {
                    k += 1;
                }
                out.push(if a == k { format!("{prefix}{a}") } else { format!("{prefix}{a}-{prefix}{k}") });
            }
            k += 1;
        }
        if prefix == "x" {
            if m & SPM != 0 {
                out.push("sp".into());
            }
            if m & NZCV == NZCV {
                out.push("nzcv".into());
            } else {
                for (b, c) in ["n", "z", "c", "v"].iter().enumerate() {
                    if m >> (32 + b) & 1 != 0 {
                        out.push(c.to_string());
                    }
                }
            }
        }
    }
    if out.is_empty() {
        "-".into()
    } else {
        out.join(",")
    }
}

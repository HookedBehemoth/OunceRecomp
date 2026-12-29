//! The IR: typed SSA values in blocks, and the builder that keeps guest registers as SSA values.
//!
//! Values and blocks live in per-function arenas and are named by index. A value's index is its number in the emitted
//! text (`%v<n>`), so values are created in exactly the order ir.py creates them (constants and block parameters
//! included). A block reads a guest register with `get`; the first read of a register the block has not written becomes
//! a block parameter, and `finish` gives every predecessor the value it passes (Braun et al. without the trivial-phi
//! removal).

use crate::ty::{Ty, I1, I64};
use std::collections::HashMap;
use std::hash::{BuildHasherDefault, Hasher};
use std::num::NonZeroU32;

/// a guest register variable: x0-x30 (0-30), sp (31), the flags n z c v (32-35), v0-v31 (36-67); its index is its
/// bit in a mask
pub type Var = u8;
pub const NVARS: usize = 68;
pub const SP: Var = 31;
pub const FN: Var = 32;
pub const FZ: Var = 33;
pub const FC: Var = 34;
pub const FV: Var = 35;
pub const V0: Var = 36;
pub const FLAGS: [Var; 4] = [FN, FZ, FC, FV];

pub fn x(n: u32) -> Var {
    debug_assert!(n < 31);
    n as Var
}
pub fn vreg(n: u32) -> Var {
    V0 + n as Var
}
pub fn var_name(v: Var) -> String {
    match v {
        0..=30 => format!("x{v}"),
        SP => "sp".into(),
        FN => "n".into(),
        FZ => "z".into(),
        FC => "c".into(),
        FV => "v".into(),
        _ => format!("v{}", v - V0),
    }
}
pub fn var_parse(s: &str) -> Option<Var> {
    Some(match s {
        "sp" => SP,
        "n" => FN,
        "z" => FZ,
        "c" => FC,
        "v" => FV,
        _ if s.starts_with('x') => s[1..].parse::<u8>().ok().filter(|&n| n < 31)?,
        _ if s.starts_with('v') => V0 + s[1..].parse::<u8>().ok().filter(|&n| n < 32)?,
        _ => return None,
    })
}
pub fn var_type(v: Var) -> Ty {
    if is_flag(v) {
        I1
    } else if v >= V0 {
        Ty::V128
    } else {
        I64
    }
}
pub fn is_flag(v: Var) -> bool {
    (FN..=FV).contains(&v)
}
pub const fn bit(v: Var) -> u128 {
    1u128 << v
}
/// every variable's bit (regs.rs' masks)
pub const ALL: u128 = (1u128 << NVARS) - 1;

/// What AAPCS64 lets a call hand over, in the order of every guest function's parameters (emit.rs): SP, x30 (the
/// return address), x0-x7, x8 (the memory of a large result) and v0-v7. What every call has comes first: the host's calls stop
/// at the callee's last argument. The rest is undefined for the callee: x9-x18 and
/// the flags are scratch, x19-x29 and v8-v15 are the caller's, which the callee only saves
pub const ABI_ARGS: [Var; 19] = [
    SP, 30, 0, 1, 2, 3, 4, 5, 6, 7, 8, V0, V0 + 1, V0 + 2, V0 + 3, V0 + 4, V0 + 5, V0 + 6, V0 + 7,
];
/// where ABI_ARGS has a register
pub fn abi_place(v: Var) -> usize {
    ABI_ARGS.iter().position(|&a| a == v).expect("a register that a call hands over")
}
/// what it lets a call return: x0, x1 (a composite of 16 bytes or fewer), v0-v3 (a homogeneous aggregate)
pub const ABI_RESULTS: [Var; 6] = [0, 1, V0, V0 + 1, V0 + 2, V0 + 3];
/// the registers a call leaves as they were: x19-x29, SP, v8-v15 (AAPCS64 keeps the low halves of those; no code may
/// rely on the high ones)
pub fn is_callee_saved(v: Var) -> bool {
    matches!(v, 19..=29 | SP) || (V0 + 8..V0 + 16).contains(&v)
}

#[derive(Copy, Clone, PartialEq, Eq, Hash, Debug, PartialOrd, Ord)]
pub struct ValueId(NonZeroU32);
impl ValueId {
    /// the value's number (`%v<n>`)
    pub fn n(self) -> u32 {
        self.0.get()
    }
}

#[derive(Copy, Clone, PartialEq, Eq, Hash, Debug)]
pub struct BlockId(pub u32);

#[derive(Copy, Clone, PartialEq, Eq, Hash, Debug)]
pub enum BinOp {
    Add, Sub, Mul, And, Or, Xor, Shl, Lshr, Ashr, Udiv, Sdiv, Fadd, Fsub, Fmul, Fdiv,
}
impl BinOp {
    pub fn name(self) -> &'static str {
        use BinOp::*;
        match self {
            Add => "add", Sub => "sub", Mul => "mul", And => "and", Or => "or", Xor => "xor", Shl => "shl",
            Lshr => "lshr", Ashr => "ashr", Udiv => "udiv", Sdiv => "sdiv", Fadd => "fadd", Fsub => "fsub",
            Fmul => "fmul", Fdiv => "fdiv",
        }
    }
}

#[derive(Copy, Clone, PartialEq, Eq, Hash, Debug)]
pub enum CastOp {
    Zext, Sext, Trunc, Bitcast, Sitofp, Uitofp, Fptosi, Fptoui, Fpext, Fptrunc,
}
impl CastOp {
    pub fn name(self) -> &'static str {
        use CastOp::*;
        match self {
            Zext => "zext", Sext => "sext", Trunc => "trunc", Bitcast => "bitcast", Sitofp => "sitofp",
            Uitofp => "uitofp", Fptosi => "fptosi", Fptoui => "fptoui", Fpext => "fpext", Fptrunc => "fptrunc",
        }
    }
}

/// a symbol the IR names: a function `f_<addr>`, or any other
/// name of the export (HLE and patch functions), interned in the partition's `Names`
#[derive(Copy, Clone, PartialEq, Eq, Hash, Debug, PartialOrd, Ord)]
pub enum Sym {
    Entry(u64),
    /// a declared SVC's host function, `hos_svc_0x<NN>` (GUEST_SVC)
    Svc(u32),
    Name(u32),
}

/// what a call calls
#[derive(Copy, Clone, PartialEq, Eq, Hash, Debug)]
pub enum Callee {
    /// `llvm.<name>[.<ty>[.<ty>]]`: an LLVM intrinsic and its overload types (Void: none)
    Llvm(&'static str, [Ty; 2]),
    /// a runtime function of the host (a64_*, recomp_*)
    Rt(&'static str),
    /// an internal function of emit::helpers(), by index
    Helper(u8),
    /// a patch row's host function
    Host(Sym),
}

impl Callee {
    pub fn llvm(name: &'static str) -> Callee {
        Callee::Llvm(name, [Ty::Void; 2])
    }
    pub fn llvm1(name: &'static str, t: Ty) -> Callee {
        Callee::Llvm(name, [t, Ty::Void])
    }
    pub fn llvm2(name: &'static str, t: Ty, u: Ty) -> Callee {
        Callee::Llvm(name, [t, u])
    }
}

/// a call of an LLVM intrinsic, a runtime function, an internal helper or a host function (kept in the function's
/// call table: Op::Call and Op::RowIo name it by index)
#[derive(Copy, Clone, Debug)]
pub struct Call {
    pub callee: Callee,
    /// the running thread's or fiber's state (GuestContext) passed first
    pub ctx: bool,
    /// reads or writes state: never removed or moved
    pub effects: bool,
}

impl Call {
    pub fn new(callee: Callee) -> Call {
        Call { callee, ctx: false, effects: false }
    }
    /// a call with the thread's state
    pub fn ctx(callee: Callee, effects: bool) -> Call {
        Call { callee, ctx: true, effects }
    }
}

#[derive(Clone, Debug)]
pub enum Op {
    Const(u128),
    /// an operand whose value does not matter (an SVC's argument register beyond its inputs)
    Undef,
    /// a vector constant: its lanes packed, lane 0 in the low bits
    VConst(u128),
    /// the host function pointer of the function at a guest address (code_ptrs)
    CodeAddr(u64),
    /// an address in the relocated static guest image (@hos_image_mem + (a - hos_image_base))
    ImgAddr(u64),
    /// a PATCH_REDIRECT's address (redirect.rs): the guest address in the host's thread-local cell, or the image
    /// address addr when the cell holds 0
    Redirect { cell: &'static str, addr: u64 },
    Param(Var),
    Bin(BinOp),
    Icmp(&'static str),
    Fcmp(&'static str),
    Select,
    Cast(CastOp),
    FNeg,
    /// uadd sadd usub ssub: the overflow bit
    Ovf(&'static str),
    /// ctlz bitreverse bswap fshr
    Intr(&'static str),
    Extract(u32),
    Insert(u32),
    Shuffle(Box<[i32]>),
    /// a call of the function's call table
    Call(u32),
    Load,
    Store,
    ALoad(&'static str),
    AStore(&'static str),
    Rmw(&'static str),
    Cas,
    Fence(&'static str),
    CtxStore32(u32),
    CtxLoad(u32),
    CtxStore(u32),
    /// a BL: a call of a guest function with ABI_ARGS; its results are Op::Result's
    Gcall(Sym),
    /// a BLR at pc: ABI_ARGS, then the code pointer
    Icall,
    /// ABI_RESULTS[k] of a Gcall or an Icall
    Result(u8),
    /// the depth of the thread's setjmp frames as an owner is entered (guest_Jump.cpp)
    SjMark,
    /// where the setjmp call whose return address is pc has returned: 0, and again a longjmp's value. Operand: the mark
    SjSave(u64),
    /// the owner is left: its frames above the mark go
    SjRelease,
    Barrier,
    /// an At row's call of the call table that also takes a struct of the registers it rewrites: its first nargs
    /// arguments are the row's, the others the registers
    RowIo { call: u32, nargs: u32 },
    RowOut(u32),
}

#[derive(Clone, Debug)]
pub struct Value {
    pub ty: Ty,
    pub op: Op,
    a0: u32,
    an: u32,
}

#[derive(Clone, Debug)]
pub enum Term {
    Br(BlockId),
    CondBr(ValueId, BlockId, BlockId),
    Switch(ValueId, Vec<(u64, BlockId)>, BlockId),
    /// a return of ABI_RESULTS
    Ret([ValueId; 6]),
    /// a tail call of another function with ABI_ARGS
    Tail(Sym, Box<[ValueId; 19]>),
    /// a BR the lift could not resolve: a tail call of a code pointer
    IJump(Box<IJump>),
    /// a call of a callee proven never to return came back: (pc, word)
    NoReturn(u64, u32),
    /// an SVC the host does not declare: (pc, number), hos_svc_stop
    SvcStop(u64, u32),
    Trap(u64, u32),
}

#[derive(Clone, Debug)]
pub struct IJump {
    pub target: ValueId,
    pub pc: u64,
    /// longjmp's: the BR to a setjmp return address (hos_longjmp)
    pub longjmp: bool,
    pub args: [ValueId; 19],
}

#[derive(Copy, Clone, PartialEq, Eq, Hash, Debug)]
pub enum BKey {
    Pc(u64),
    /// an exit the lifter adds: (kind letter, pc): b't' a tail call's, b'j' an indirect jump's
    Exit(u8, u64),
}

#[derive(Clone, Debug)]
pub struct Block {
    pub key: BKey,
    pub ops: Vec<ValueId>,
    /// the block parameters in creation order
    pub params: Vec<(Var, ValueId)>,
    pub defs: [Option<ValueId>; NVARS],
    pub term: Option<Term>,
    pub preds: Vec<BlockId>,
}

impl Block {
    fn new(key: BKey) -> Block {
        Block {
            key,
            ops: Vec::new(),
            params: Vec::new(),
            defs: [None; NVARS],
            term: None,
            preds: Vec::new(),
        }
    }
    pub fn pc(&self) -> u64 {
        match self.key {
            BKey::Pc(p) | BKey::Exit(_, p) => p,
        }
    }
    fn add_param(&mut self, var: Var, v: ValueId) {
        self.params.push((var, v));
    }
    /// the block's label
    pub fn name(&self) -> BlockName {
        BlockName(self.key)
    }
}

pub struct BlockName(BKey);
impl std::fmt::Display for BlockName {
    fn fmt(&self, f: &mut std::fmt::Formatter) -> std::fmt::Result {
        match self.0 {
            BKey::Pc(p) => write!(f, "b{p:08x}"),
            BKey::Exit(k, p) => write!(f, "{}{p:08x}", k as char),
        }
    }
}

#[derive(Clone, PartialEq, Eq, Hash)]
enum CKey {
    Int(u128, Ty),
    Vec(u128, Ty),
    Code(u64),
    Img(u64),
    Undef(Ty),
}

pub struct Function {
    pub entry: u64,
    values: Vec<Value>,
    args: Vec<ValueId>,
    pub blocks: Vec<Block>,
    /// the live blocks in creation order
    pub order: Vec<BlockId>,
    map: FxMap<BKey, BlockId>,
    /// guest variables some block writes (a bit per Var)
    pub written: u128,
    consts: FxMap<CKey, ValueId>,
    /// the calls of Op::Call and Op::RowIo
    pub calls: Vec<Call>,
    /// every block's successors (link): succ[succ_at[b]..succ_at[b + 1]]
    succ_at: Vec<u32>,
    succ: Vec<BlockId>,
    /// writes FPCR: emitted strictfp (sem_fp)
    pub strict_fp: bool,
    /// target features (AES-NI, PCLMUL)
    pub target_features: Vec<&'static str>,
    pub code_sites: u32,
    /// a setjmp owner's Op::SjMark, made before the entry block (which may be a loop's head)
    pub sj_mark: Option<ValueId>,
    /// it is a setjmp: it stores registers that no call hands over, as zeros (a hash over them must be the same twice)
    pub saves_context: bool,
    /// emptied blocks of earlier lifts, their buffers kept
    spare: Vec<Block>,
    /// link's last-added mark per block; finish's work list
    seen: Vec<u32>,
    work: Vec<(BlockId, Var)>,
}

impl Function {
    pub fn new(entry: u64) -> Function {
        Function {
            entry,
            values: Vec::new(),
            args: Vec::new(),
            blocks: Vec::new(),
            order: Vec::new(),
            map: FxMap::default(),
            succ_at: Vec::new(),
            succ: Vec::new(),
            written: 0,
            consts: FxMap::default(),
            calls: Vec::new(),
            strict_fp: false,
            target_features: Vec::new(),
            code_sites: 0,
            sj_mark: None,
            saves_context: false,
            spare: Vec::new(),
            seen: Vec::new(),
            work: Vec::new(),
        }
    }

    /// empties the function for the lift of another, keeping every buffer (and the blocks' own) for reuse
    pub fn reset(&mut self, entry: u64) {
        self.entry = entry;
        self.values.clear();
        self.args.clear();
        let mut blocks = std::mem::take(&mut self.blocks);
        for mut b in blocks.drain(..) {
            b.ops.clear();
            b.params.clear();
            b.preds.clear();
            b.term = None;
            self.spare.push(b);
        }
        self.blocks = blocks;
        self.order.clear();
        self.map.clear();
        self.succ_at.clear();
        self.succ.clear();
        self.written = 0;
        self.consts.clear();
        self.calls.clear();
        self.strict_fp = false;
        self.target_features.clear();
        self.code_sites = 0;
        self.sj_mark = None;
        self.saves_context = false;
    }

    pub fn new_value(&mut self, ty: Ty, op: Op, args: &[ValueId]) -> ValueId {
        let a0 = self.args.len() as u32;
        self.args.extend_from_slice(args);
        self.values.push(Value { ty, op, a0, an: args.len() as u32 });
        ValueId(NonZeroU32::new(self.values.len() as u32).unwrap())
    }
    pub fn v(&self, v: ValueId) -> &Value {
        &self.values[v.n() as usize - 1]
    }
    pub fn ty(&self, v: ValueId) -> Ty {
        self.v(v).ty
    }
    /// v's k-th operand is now a (a rewrite after the build: redirect.rs)
    pub fn set_arg(&mut self, v: ValueId, k: usize, a: ValueId) {
        let x = &self.values[v.n() as usize - 1];
        assert!(k < x.an as usize, "set_arg: %v{} has {} operands", v.n(), x.an);
        self.args[x.a0 as usize + k] = a;
    }
    /// v is now the operation op of no operands, of the same type (a rewrite after the build: redirect.rs)
    pub fn set_op(&mut self, v: ValueId, op: Op) {
        let x = &mut self.values[v.n() as usize - 1];
        x.op = op;
        x.an = 0;
    }
    /// the function as text to read (ounce-lift dump's ir.txt): each live block with its parameters, operations and
    /// terminator
    pub fn text(&self) -> String {
        use std::fmt::Write;
        let names = crate::regs::mask_names(ALL);
        let mut s = format!("function f_{:08x}\n", self.entry);
        for &b in &self.order {
            let blk = &self.blocks[b.0 as usize];
            let params: Vec<String> = blk.params.iter().map(|(var, v)| format!("{}=%v{}", names[*var as usize], v.n())).collect();
            let preds: Vec<String> = blk.preds.iter().map(|p| self.blocks[p.0 as usize].name().to_string()).collect();
            writeln!(s, "{}({})   ; preds {}", blk.name(), params.join(", "), if preds.is_empty() { "-".into() } else { preds.join(" ") }).unwrap();
            for &v in &blk.ops {
                let args: Vec<String> = self.args(v).iter().map(|a| format!("%v{}", a.n())).collect();
                writeln!(s, "  %v{} = {:?} {:?} {}", v.n(), self.ty(v), self.v(v).op, args.join(", ")).unwrap();
            }
            match &blk.term {
                Some(t) => writeln!(s, "  {}", self.term_text(t)).unwrap(),
                None => writeln!(s, "  (no terminator)").unwrap(),
            }
        }
        s
    }
    fn term_text(&self, t: &Term) -> String {
        let n = |b: &BlockId| self.blocks[b.0 as usize].name().to_string();
        match t {
            Term::Br(b) => format!("br {}", n(b)),
            Term::CondBr(c, a, b) => format!("br %v{} ? {} : {}", c.n(), n(a), n(b)),
            Term::Switch(v, cases, d) => format!(
                "switch %v{} [{}] default {}",
                v.n(),
                cases.iter().map(|(k, b)| format!("{k}: {}", n(b))).collect::<Vec<_>>().join(", "),
                n(d)
            ),
            other => format!("{other:?}"),
        }
    }
    pub fn args(&self, v: ValueId) -> &[ValueId] {
        let x = self.v(v);
        &self.args[x.a0 as usize..(x.a0 + x.an) as usize]
    }
    pub fn arg(&self, v: ValueId, k: usize) -> ValueId {
        self.args(v)[k]
    }
    /// the constant's bits, if v is an integer constant ("const")
    pub fn call(&self, k: u32) -> &Call {
        &self.calls[k as usize]
    }
    pub fn konst(&self, v: ValueId) -> Option<u128> {
        match self.v(v).op {
            Op::Const(c) => Some(c),
            _ => None,
        }
    }
    pub fn img_addr(&self, v: ValueId) -> Option<u64> {
        match self.v(v).op {
            Op::ImgAddr(a) => Some(a),
            _ => None,
        }
    }
    pub fn nvalues(&self) -> usize {
        self.values.len()
    }

    pub fn block(&mut self, key: BKey) -> BlockId {
        if let Some(&b) = self.map.get(&key) {
            return b;
        }
        let id = BlockId(self.blocks.len() as u32);
        let blk = match self.spare.pop() {
            Some(mut b) => {
                b.key = key;
                b.defs = [None; NVARS];
                b
            }
            None => Block::new(key),
        };
        self.blocks.push(blk);
        self.order.push(id);
        self.map.insert(key, id);
        id
    }
    /// the successors of every block from their terminators, in the order the passes visit them: a branch's target, a
    /// conditional branch's two (one if equal), a switch's default then its cases' blocks, each once
    pub fn link(&mut self) {
        let n = self.blocks.len();
        self.succ_at.clear();
        self.succ.clear();
        let seen = &mut self.seen;
        seen.clear();
        seen.resize(n, u32::MAX);
        for k in 0..n {
            self.succ_at.push(self.succ.len() as u32);
            let mut add = |s: BlockId, succ: &mut Vec<BlockId>| {
                if seen[s.0 as usize] != k as u32 {
                    seen[s.0 as usize] = k as u32;
                    succ.push(s);
                }
            };
            match &self.blocks[k].term {
                Some(Term::Br(b)) => add(*b, &mut self.succ),
                Some(Term::CondBr(_, a, b)) => {
                    add(*a, &mut self.succ);
                    add(*b, &mut self.succ);
                }
                Some(Term::Switch(_, cases, def)) => {
                    add(*def, &mut self.succ);
                    for &(_, b) in cases {
                        add(b, &mut self.succ);
                    }
                }
                _ => {}
            }
        }
        self.succ_at.push(self.succ.len() as u32);
    }
    /// a block's successors (after link)
    pub fn succs(&self, b: BlockId) -> &[BlockId] {
        &self.succ[self.succ_at[b.0 as usize] as usize..self.succ_at[b.0 as usize + 1] as usize]
    }
    pub fn find(&self, key: BKey) -> Option<BlockId> {
        self.map.get(&key).copied()
    }
    pub fn b(&self, b: BlockId) -> &Block {
        &self.blocks[b.0 as usize]
    }
    pub fn bm(&mut self, b: BlockId) -> &mut Block {
        &mut self.blocks[b.0 as usize]
    }
    pub fn entry_block(&self) -> BlockId {
        self.map[&BKey::Pc(self.entry)]
    }
    /// drops the blocks not in keep (ids stay valid; the block leaves the order)
    pub fn retain_blocks(&mut self, keep: impl Fn(BlockId) -> bool) {
        let gone: Vec<BlockId> = self.order.iter().copied().filter(|&b| !keep(b)).collect();
        for b in gone {
            let k = self.b(b).key;
            self.map.remove(&k);
        }
        self.order.retain(|&b| keep(b));
    }
}

/// the last compare's flags and operands: cond() folds a condition on them into one compare
#[derive(Copy, Clone)]
pub struct Cmp {
    pub nzcv: [ValueId; 4],
    pub a: ValueId,
    pub b: ValueId,
    pub kind: &'static str,
}

/// appends operations to one block at a time; guest registers through get()/set()
pub struct Builder<'f> {
    pub f: &'f mut Function,
    pub blk: BlockId,
    pub cmp: Option<Cmp>,
}

impl<'f> Builder<'f> {
    pub fn new(f: &'f mut Function) -> Builder<'f> {
        Builder { f, blk: BlockId(u32::MAX), cmp: None }
    }
    pub fn at(&mut self, b: BlockId) {
        self.blk = b;
        self.cmp = None;
    }
    pub fn ty(&self, v: ValueId) -> Ty {
        self.f.ty(v)
    }
    pub fn konst(&self, v: ValueId) -> Option<u128> {
        self.f.konst(v)
    }
    pub fn img_addr(&self, v: ValueId) -> Option<u64> {
        self.f.img_addr(v)
    }

    // ---- values
    /// an integer constant (v masked to the width); a vector type is a splat (vconst)
    pub fn c(&mut self, v: i128, ty: Ty) -> ValueId {
        if ty.is_vec() {
            return self.vconst_splat(v as u64, ty);
        }
        let v = (v as u128) & ty.mask();
        let key = CKey::Int(v, ty);
        if let Some(&c) = self.f.consts.get(&key) {
            return c;
        }
        let c = self.f.new_value(ty, Op::Const(v), &[]);
        self.f.consts.insert(key, c);
        c
    }
    /// a register that holds nothing the guest may count on. Undefined bit by bit, not LLVM's poison: code that writes a part of
    /// such a register (BFXIL, INS of a lane) and reads that part back gets what it wrote
    pub fn undef(&mut self, ty: Ty) -> ValueId {
        let key = CKey::Undef(ty);
        if let Some(&c) = self.f.consts.get(&key) {
            return c;
        }
        let c = self.f.new_value(ty, Op::Undef, &[]);
        self.f.consts.insert(key, c);
        c
    }
    /// an i64 constant
    pub fn c64(&mut self, v: i128) -> ValueId {
        self.c(v, I64)
    }
    /// the address of the function at guest address e as the game sees it (code_ptrs)
    pub fn codeaddr(&mut self, e: u64) -> ValueId {
        let key = CKey::Code(e);
        if let Some(&c) = self.f.consts.get(&key) {
            return c;
        }
        let c = self.f.new_value(I64, Op::CodeAddr(e), &[]);
        self.f.consts.insert(key, c);
        c
    }
    /// a static address inside the relocated guest image (@hos_image_mem + (a - hos_image_base))
    pub fn imgaddr(&mut self, a: u64) -> ValueId {
        let key = CKey::Img(a);
        if let Some(&c) = self.f.consts.get(&key) {
            return c;
        }
        let c = self.f.new_value(I64, Op::ImgAddr(a), &[]);
        self.f.consts.insert(key, c);
        c
    }
    pub fn op(&mut self, op: Op, ty: Ty, args: &[ValueId]) -> ValueId {
        let v = self.f.new_value(ty, op, args);
        self.f.bm(self.blk).ops.push(v);
        v
    }

    pub fn get(&mut self, var: Var) -> ValueId {
        let b = self.blk;
        if let Some(v) = self.f.b(b).defs[var as usize] {
            return v;
        }
        // (a block's first read of a register it has not written: a parameter)
        let v = self.f.new_value(var_type(var), Op::Param(var), &[]);
        self.f.bm(b).add_param(var, v);
        self.f.bm(b).defs[var as usize] = Some(v);
        v
    }
    /// ABI_ARGS as a call or a tail call has them: each register's value
    pub fn abi_args(&mut self) -> [ValueId; 19] {
        ABI_ARGS.map(|v| self.get(v))
    }
    /// ABI_RESULTS as the function returns them
    pub fn abi_results(&mut self) -> [ValueId; 6] {
        ABI_RESULTS.map(|v| self.get(v))
    }
    /// after a guest call: its results, x30 as it was, x19-x29, SP and v8-v15 as they were, every other register undefined
    pub fn after_call(&mut self, call: ValueId) {
        for v in 0..NVARS as Var {
            if v != 30 && !is_callee_saved(v) {
                let p = self.undef(var_type(v));
                self.f.bm(self.blk).defs[v as usize] = Some(p);
            }
        }
        for (k, v) in ABI_RESULTS.into_iter().enumerate() {
            let r = self.op(Op::Result(k as u8), var_type(v), &[call]);
            self.f.bm(self.blk).defs[v as usize] = Some(r);
        }
        self.cmp = None;
    }
    pub fn set(&mut self, var: Var, value: ValueId) {
        assert_eq!(self.ty(value), var_type(var), "set {}", var_name(var));
        self.f.bm(self.blk).defs[var as usize] = Some(value);
        self.f.written |= bit(var);
    }

    // ---- integer helpers
    pub fn bin(&mut self, op: BinOp, a: ValueId, b: ValueId) -> ValueId {
        let ta = self.ty(a);
        assert_eq!(ta, self.ty(b), "{}", op.name());
        if let (Some(x), Some(y)) = (self.konst(a), self.konst(b)) {
            if let Some(r) = fold(op, x, y, ta.width()) {
                return self.c(r as i128, ta);
            }
        }
        if ta == I64 {
            match op {
                BinOp::Add => {
                    if let (Some(x), Some(y)) = (self.img_addr(a), self.konst(b)) {
                        return self.imgaddr(x.wrapping_add(y as u64));
                    }
                    if let (Some(x), Some(y)) = (self.konst(a), self.img_addr(b)) {
                        return self.imgaddr(y.wrapping_add(x as u64));
                    }
                }
                BinOp::Sub => {
                    if let (Some(x), Some(y)) = (self.img_addr(a), self.konst(b)) {
                        return self.imgaddr(x.wrapping_sub(y as u64));
                    }
                    if let (Some(x), Some(y)) = (self.img_addr(a), self.img_addr(b)) {
                        return self.c64(x.wrapping_sub(y) as i128);
                    }
                }
                _ => {}
            }
        }
        if op == BinOp::Add {
            if let Some(y) = self.konst(b) {
                if let Op::Bin(BinOp::Add) = self.f.v(a).op {
                    let (a0, a1) = (self.f.arg(a, 0), self.f.arg(a, 1));
                    if let Some(z) = self.konst(a1) {
                        // (x + c1) + c2 -> x + (c1 + c2): an address chain
                        let c = self.c(z.wrapping_add(y) as i128, ta);
                        return self.bin(BinOp::Add, a0, c);
                    }
                }
                if y == 0 {
                    return a;
                }
            }
        }
        self.op(Op::Bin(op), ta, &[a, b])
    }
    pub fn icmp(&mut self, pred: &'static str, a: ValueId, b: ValueId) -> ValueId {
        self.op(Op::Icmp(pred), I1, &[a, b])
    }
    pub fn select(&mut self, c: ValueId, a: ValueId, b: ValueId) -> ValueId {
        if let Some(k) = self.konst(c) {
            return if k != 0 { a } else { b };
        }
        let t = self.ty(a);
        self.op(Op::Select, t, &[c, a, b])
    }
    pub fn zext(&mut self, a: ValueId, ty: Ty) -> ValueId {
        if self.ty(a) == ty {
            return a;
        }
        if let Some(k) = self.konst(a) {
            return self.c(k as i128, ty);
        }
        self.op(Op::Cast(CastOp::Zext), ty, &[a])
    }
    pub fn sext(&mut self, a: ValueId, ty: Ty) -> ValueId {
        let ta = self.ty(a);
        if ta == ty {
            return a;
        }
        if let Some(k) = self.konst(a) {
            let w = ta.width();
            let v = if w < 128 && k >> (w - 1) & 1 == 1 { (k as i128) - (1i128 << w) } else { k as i128 };
            return self.c(v, ty);
        }
        self.op(Op::Cast(CastOp::Sext), ty, &[a])
    }
    pub fn trunc(&mut self, a: ValueId, ty: Ty) -> ValueId {
        if self.ty(a) == ty {
            return a;
        }
        if let Some(k) = self.konst(a) {
            return self.c(k as i128, ty);
        }
        if let Op::Cast(CastOp::Zext) = self.f.v(a).op {
            let s = self.f.arg(a, 0);
            if self.ty(s) == ty {
                return s;
            }
        }
        self.op(Op::Cast(CastOp::Trunc), ty, &[a])
    }
    pub fn intr(&mut self, name: &'static str, ty: Ty, args: &[ValueId]) -> ValueId {
        self.op(Op::Intr(name), ty, args)
    }
    pub fn not(&mut self, a: ValueId) -> ValueId {
        let t = self.ty(a);
        let m = self.c(-1, t);
        self.bin(BinOp::Xor, a, m)
    }

    // ---- vectors and FP: constants of FP types are kept as their bits
    /// a vector constant, one value per lane
    pub fn vconst(&mut self, bits: &[u64], ty: Ty) -> ValueId {
        let (n, lane) = ty.lanes();
        assert_eq!(bits.len(), n as usize);
        let w = lane.width();
        let m = if w >= 64 { u64::MAX } else { (1u64 << w) - 1 };
        let packed = bits.iter().enumerate().fold(0u128, |p, (k, &x)| p | ((x & m) as u128) << (k as u32 * w));
        let key = CKey::Vec(packed, ty);
        if let Some(&c) = self.f.consts.get(&key) {
            return c;
        }
        let c = self.f.new_value(ty, Op::VConst(packed), &[]);
        self.f.consts.insert(key, c);
        c
    }
    pub fn vconst_splat(&mut self, bits: u64, ty: Ty) -> ValueId {
        let n = ty.lanes().0 as usize;
        self.vconst(&vec![bits; n], ty)
    }
    pub fn zero(&mut self, ty: Ty) -> ValueId {
        if ty.is_vec() {
            self.vconst_splat(0, ty)
        } else {
            self.c(0, ty)
        }
    }
    pub fn bitcast(&mut self, a: ValueId, ty: Ty) -> ValueId {
        if self.ty(a) == ty {
            return a;
        }
        if let Op::Cast(CastOp::Bitcast) = self.f.v(a).op {
            let s = self.f.arg(a, 0);
            return self.bitcast(s, ty);
        }
        if let Some(k) = self.konst(a) {
            if !ty.is_vec() {
                return self.c(k as i128, ty);
            }
        }
        self.op(Op::Cast(CastOp::Bitcast), ty, &[a])
    }
    /// sitofp uitofp fptosi fptoui fpext fptrunc (and the integer casts on vectors)
    pub fn cast(&mut self, op: CastOp, a: ValueId, ty: Ty) -> ValueId {
        self.op(Op::Cast(op), ty, &[a])
    }
    /// a call of an LLVM intrinsic or a runtime function returning ty (Void for none)
    pub fn call(&mut self, call: Call, ty: Ty, args: &[ValueId]) -> ValueId {
        let k = self.f.calls.len() as u32;
        self.f.calls.push(call);
        self.op(Op::Call(k), ty, args)
    }
    pub fn extract(&mut self, vec: ValueId, i: u32) -> ValueId {
        let t = self.ty(vec).lanes().1.ty();
        self.op(Op::Extract(i), t, &[vec])
    }
    pub fn insert(&mut self, vec: ValueId, val: ValueId, i: u32) -> ValueId {
        let t = self.ty(vec);
        assert_eq!(t.lanes().1.ty(), self.ty(val));
        self.op(Op::Insert(i), t, &[vec, val])
    }
    /// shufflevector: lanes of a then b by index (-1: poison), the result has mask.len() lanes
    pub fn shuffle(&mut self, a: ValueId, b: ValueId, mask: &[i32]) -> ValueId {
        let lane = self.ty(a).lanes().1;
        let t = Ty::Vec(mask.len() as u8, lane);
        self.op(Op::Shuffle(mask.into()), t, &[a, b])
    }
}

/// the lane type of a vector's lanes as a Ty (convenience for templates)
pub fn lane_ty(t: Ty) -> Ty {
    t.lanes().1.ty()
}

pub fn fold(op: BinOp, a: u128, b: u128, w: u32) -> Option<u128> {
    let m = if w >= 128 { u128::MAX } else { (1u128 << w) - 1 };
    Some(match op {
        BinOp::Add => a.wrapping_add(b) & m,
        BinOp::Sub => a.wrapping_sub(b) & m,
        BinOp::And => a & b,
        BinOp::Or => a | b,
        BinOp::Xor => a ^ b,
        BinOp::Mul => a.wrapping_mul(b) & m,
        BinOp::Shl if b < w as u128 => (a << b) & m,
        BinOp::Lshr if b < w as u128 => a >> b,
        _ => return None,
    })
}

/// predecessor lists, and the values each predecessor passes for its successors' parameters (after link)
pub fn finish(f: &mut Function) {
    for k in 0..f.order.len() {
        let b = f.order[k];
        f.bm(b).preds.clear();
    }
    for k in 0..f.order.len() {
        let b = f.order[k];
        for j in 0..f.succs(b).len() {
            let s = f.succs(b)[j];
            f.bm(s).preds.push(b);
        }
    }
    let mut work = std::mem::take(&mut f.work);
    work.clear();
    for &b in &f.order {
        for &(var, _) in &f.b(b).params {
            work.push((b, var));
        }
    }
    while let Some((b, var)) = work.pop() {
        for k in 0..f.b(b).preds.len() {
            let p = f.b(b).preds[k];
            if f.b(p).defs[var as usize].is_some() {
                continue;
            }
            let v = f.new_value(var_type(var), Op::Param(var), &[]);
            let pb = f.bm(p);
            pb.add_param(var, v);
            pb.defs[var as usize] = Some(v);
            work.push((p, var));
        }
    }
    f.work = work;
}

/// FxHash (rustc's): the maps keyed by small integers in one function's lift need no DoS-resistant hash
#[derive(Default, Clone, Copy)]
pub struct Fx(u64);
impl Hasher for Fx {
    fn finish(&self) -> u64 {
        self.0
    }
    fn write(&mut self, bytes: &[u8]) {
        for c in bytes.chunks(8) {
            let mut w = [0u8; 8];
            w[..c.len()].copy_from_slice(c);
            self.write_u64(u64::from_le_bytes(w));
        }
    }
    fn write_u8(&mut self, i: u8) {
        self.write_u64(i as u64)
    }
    fn write_u16(&mut self, i: u16) {
        self.write_u64(i as u64)
    }
    fn write_u32(&mut self, i: u32) {
        self.write_u64(i as u64)
    }
    fn write_u64(&mut self, i: u64) {
        self.0 = (self.0.rotate_left(5) ^ i).wrapping_mul(0x51_7c_c1_b7_27_22_0a_95);
    }
    fn write_u128(&mut self, i: u128) {
        self.write_u64(i as u64);
        self.write_u64((i >> 64) as u64)
    }
    fn write_usize(&mut self, i: usize) {
        self.write_u64(i as u64)
    }
}
pub type FxMap<K, V> = HashMap<K, V, BuildHasherDefault<Fx>>;

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn folds_and_numbers() {
        let mut f = Function::new(0x1000);
        let e = f.block(BKey::Pc(0x1000));
        let mut b = Builder::new(&mut f);
        b.at(e);
        let x = b.get(x(0));
        let c1 = b.c64(8);
        let a = b.bin(BinOp::Add, x, c1);
        let c2 = b.c64(8);
        assert_eq!(c1, c2);
        let a2 = b.bin(BinOp::Add, a, c2);
        // x + 16, through a new constant
        assert_eq!(b.f.args(a2)[0], x);
        assert_eq!(b.konst(b.f.args(a2)[1]), Some(16));
        let m = b.c(-1, I1);
        assert_eq!(b.konst(m), Some(1));
        assert_eq!(var_parse("v31"), Some(67));
        assert_eq!(var_name(67), "v31");
    }
}

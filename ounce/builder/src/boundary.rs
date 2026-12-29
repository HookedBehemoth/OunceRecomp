//! The typed boundary between libs and the game, from the C++ declarations themselves (docs/boundary.md).
//!
//! libs declare what they call of the game as ordinary C++ functions with an annotation
//! (libs/include/engine/engine_Boundary.h):
//!
//! ```text
//! GUEST_CALL() void DrawColorCopyFirst(void* pObject, agl::DrawHolder& holder, void* pView);
//! ```
//!
//! The game's function is the one that games/<game>/labels.txt gives the declaration's name.
//!
//! `ounce tool boundary` reads every such declaration with clang's libraries in this process
//! (src/boundary_shim.cpp), with the flags that the build compiles libs/boundary with, and writes
//! - the bodies (--cpp): each calls the game's function f_<address> by its pointer, a guest function's (HOS_GUEST_CC,
//!   libs/include/guest/hos_guest.h), its arguments in the registers and stack words AAPCS64 gives them, and reads the result
//!   where AAPCS64 returns it;
//! - the entries of the patches (GUEST_REPLACE, GUEST_HOOK, GUEST_WRAP, the same files): hos_replace_<address>,
//!   hos_hook_<address> and hos_wrap_<address>, which the lifted f_<address> tail-calls with the call's context: each reads the
//!   arguments where AAPCS64 puts them, calls the libs function and writes its result where AAPCS64 returns it
//!   (::guest::PatchEntry); a hook runs the game's function after it, hos_orig_<address>, unless it replaced it; a wrap gets
//!   an engine::Original that calls hos_orig_<address> as a body calls a function (hos_original_<address>);
//! - the entries of the SDK's functions (GUEST_REPLACE_SDK, imp_<symbol>, which the lifted code calls for the image's import)
//!   and of the supervisor calls (GUEST_SVC, hos_svc_<number>); an answered SDK function's body (GUEST_ANSWER_SDK);
//! - the inventory (--inventory): a row a function a declaration, its name in labels.txt, address, registers and C++ signature, and where it is
//!   declared (file:line, which nothing compares). ounce build copies it to work/<game>/ (tables.rs), where the lift
//!   reads it (game.toml `boundary`): a call's row names f_<address>, a patch's puts its entry in the
//!   function's place, and the registers of each are checked against the function's summary; the census (ounce lint)
//!   counts it.
//!
//! Meson runs it (libs/boundary/meson.build) with a depfile: the headers the parse read and the folders scanned.

use std::ffi::{c_char, c_int, c_void, CStr, CString};
use std::collections::{BTreeSet, HashSet};
use std::fmt::Write as _;
use std::path::{Path, PathBuf};

use ounce_core::labels::{self, Label};

extern "C" {
    fn hk_boundary_scan(argv: *const *const c_char, argc: c_int, err: *mut *mut c_char) -> *mut c_char;
    fn hk_virtual_calls_scan(argv: *const *const c_char, argc: c_int, root: *const c_char, err: *mut *mut c_char) -> *mut c_char;
    fn hk_free(p: *mut c_void);
}

/// the annotations' kinds (hookshot.<kind>:<arguments>): a call of the game's function, the patches of the game's functions,
/// of the SDK's (sdk, answer: by their symbols) and of the kernel's calls (svc)
const KINDS: [&str; 10] = ["guest_call", "replace", "hook", "wrap", "guest_virtual", "guest_virtual_is", "guest_code", "sdk", "answer", "svc"];
/// a GUEST_CODE's first parameter: the code it calls
const CODE: &str = "engine::GuestCode";
/// a GUEST_SVC's last parameter, when it wants it: the svc's address
const SVC_ADDRESS: &str = "engine::SvcAddress";
/// a patch's last parameter, when it wants its caller (libs/include/guest/guest_Context.h)
const RETURN_ADDRESS: &str = "guest::ReturnAddress";
/// a GUEST_HOOK's result type, and its result parameter's template (engine_Boundary.h)
const PATCH_RESULT: &str = "engine::PatchResult";
/// a GUEST_WRAP's last parameter's template: the game's function it wraps (engine_Boundary.h)
const ORIGINAL: &str = "engine::Original";

// ---- AAPCS64: the Procedure Call Standard for the Arm 64-bit Architecture (2023Q3), 6.8 "Parameter passing" and 6.9
// "Result return"

/// The class of a type, what stages B and C decide by
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Kind {
    /// integral, enum, bool, pointer, reference: a general register
    Int,
    /// float or double: a floating-point register
    Fp,
    /// a homogeneous floating-point aggregate: count members of elem bytes (1 to 4 floats, or doubles)
    Hfa,
    /// any other aggregate, or a 16-byte integer
    Composite,
    /// a class the C++ ABI passes by a hidden reference (not trivially copyable): only a patch's result, made in the
    /// memory at x8
    Memory,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Shape {
    pub kind: Kind,
    pub size: u32,
    pub align: u32,
    pub elem: u32,
    pub count: u32,
}

impl Shape {
    pub const fn int(size: u32) -> Shape {
        Shape { kind: Kind::Int, size, align: size, elem: 0, count: 0 }
    }
    #[cfg(test)]
    pub const fn fp(size: u32) -> Shape {
        Shape { kind: Kind::Fp, size, align: size, elem: 0, count: 0 }
    }
    #[cfg(test)]
    pub const fn hfa(elem: u32, count: u32) -> Shape {
        Shape { kind: Kind::Hfa, size: elem * count, align: elem, elem, count }
    }
    #[cfg(test)]
    pub const fn composite(size: u32, align: u32) -> Shape {
        Shape { kind: Kind::Composite, size, align, elem: 0, count: 0 }
    }
}

/// Where one argument goes
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Place {
    /// a general register (w when at most 4 bytes)
    X(u32),
    /// a floating-point register
    V(u32),
    /// count floating-point registers from the first, a member each
    Hfa(u32, u32),
    /// count general registers from the first, the bytes in order
    Words(u32, u32),
    /// a copy the caller makes of a composite larger than 16 bytes: its address in a general register
    CopyX(u32),
    /// the same, its address on the stack at the offset
    CopyStack(u32),
    /// on the stack at the offset
    Stack(u32),
}

fn round_up(n: u32, a: u32) -> u32 {
    n.div_ceil(a) * a
}

/// Stage C, for the arguments in order: their places, and the bytes of stack they take (a multiple of 16)
pub fn place_arguments(shapes: &[Shape]) -> (Vec<Place>, u32) {
    let (mut ngrn, mut nsrn, mut nsaa) = (0u32, 0u32, 0u32);
    let mut stack = |size: u32, align: u32| {
        nsaa = round_up(nsaa, align.max(8));
        let at = nsaa;
        nsaa += round_up(size, 8);
        at
    };
    let mut out = Vec::new();
    for s in shapes {
        let p = match s.kind {
            Kind::Memory => unreachable!("a parameter of a class passed by a hidden reference: refused by parse_scan"),
            // (B.4: a copy in memory, passed by its address as a pointer would be)
            Kind::Composite if s.size > 16 => {
                if ngrn < 8 {
                    ngrn += 1;
                    Place::CopyX(ngrn - 1)
                } else {
                    Place::CopyStack(stack(8, 8))
                }
            }
            Kind::Fp if nsrn < 8 => {
                nsrn += 1;
                Place::V(nsrn - 1)
            }
            Kind::Fp => Place::Stack(stack(s.size, s.align)),
            Kind::Hfa if nsrn + s.count <= 8 => {
                nsrn += s.count;
                Place::Hfa(nsrn - s.count, s.count)
            }
            Kind::Hfa => {
                nsrn = 8; // (C.3: no later floating-point argument takes a register)
                Place::Stack(stack(s.size, s.align))
            }
            Kind::Int if ngrn < 8 => {
                ngrn += 1;
                Place::X(ngrn - 1)
            }
            Kind::Int => Place::Stack(stack(8, 8)),
            Kind::Composite => {
                let words = round_up(s.size, 8) / 8;
                if s.align == 16 {
                    ngrn = round_up(ngrn, 2); // (C.9: an even register for a quad-word aligned argument)
                }
                if ngrn + words <= 8 {
                    ngrn += words;
                    Place::Words(ngrn - words, words)
                } else {
                    ngrn = 8; // (C.13)
                    Place::Stack(stack(s.size, s.align))
                }
            }
        };
        out.push(p);
    }
    (out, round_up(nsaa, 16))
}

/// The registers of an argument's place, as the lift names them
pub fn place_registers(p: Place, s: &Shape) -> Vec<String> {
    let v = |n: u32, size: u32| format!("{}{n}", if size == 4 { 's' } else { 'd' });
    match p {
        Place::X(n) => vec![format!("{}{n}", if s.size > 4 { 'x' } else { 'w' })],
        Place::CopyX(n) => vec![format!("x{n}")],
        Place::V(n) => vec![v(n, s.size)],
        Place::Hfa(n, c) => (n..n + c).map(|r| v(r, s.elem)).collect(),
        Place::Words(n, c) => (n..n + c).map(|r| format!("x{r}")).collect(),
        Place::CopyStack(_) | Place::Stack(_) => Vec::new(),
    }
}

/// The result's registers as the lift names them ("none" for void), and whether it is returned in memory at x8
pub fn result_registers(s: Option<&Shape>) -> (String, bool) {
    let Some(s) = s else { return ("none".into(), false) };
    let range = |l: char, c: u32| if c == 1 { format!("{l}0") } else { format!("{l}0_{l}{}", c - 1) };
    match s.kind {
        Kind::Int => ((if s.size > 4 { "x0" } else { "w0" }).into(), false),
        Kind::Fp => ((if s.size == 4 { "s0" } else { "d0" }).into(), false),
        Kind::Hfa => (range(if s.elem == 4 { 's' } else { 'd' }, s.count), false),
        Kind::Composite if s.size <= 16 => (range('x', round_up(s.size, 8) / 8), false),
        Kind::Composite | Kind::Memory => ("none".into(), true),
    }
}

// ---- the declarations

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Method {
    /// a function, or a static member function
    None,
    /// a member function, the object first (x0)
    Plain,
    Const,
}

#[derive(Clone, Debug)]
pub struct Decl {
    pub kind: String,
    /// the game's function by its name in labels.txt (without a label file: the qualified name)
    pub label: String,
    /// the unit its code is written into (command)
    pub shard: String,
    /// the qualified name
    pub symbol: String,
    /// file:line, from the checkout
    pub at: String,
    pub file: PathBuf,
    pub method: Method,
    pub noexcept: bool,
    /// (canonical type, its class)
    pub params: Vec<(String, Shape)>,
    /// the canonical type, or None for void
    pub result: Option<(String, Shape)>,
    pub places: Vec<Place>,
    pub stack: u32,
    pub result_regs: String,
    pub indirect: bool,
    pub address: u64,
    /// a hook's engine::HookResult<T>& parameter, last: (T, its class), the game function's result
    pub hook_result: Option<(String, Shape)>,
    /// a virtual function's (GUEST_VIRTUAL): its slot, the vtables of its class (GUEST_CLASS: labels, addresses), and its
    /// default when devirtualized (the game function's name, its address, libs' port: a member of the same signature)
    pub virt: Option<Virtual>,
    /// a call through a code pointer's (GUEST_CODE): the game functions known to be called so (names, addresses)
    pub code: Option<Vec<(String, u64)>>,
    /// a wrap's (GUEST_WRAP) engine::Original<F> parameter, last: its type as C++ spells it
    pub original: Option<String>,
    /// an SDK function's (GUEST_REPLACE_SDK, GUEST_ANSWER_SDK), whose label is its symbol
    pub sdk: Option<Sdk>,
    /// a supervisor call's (GUEST_SVC), whose label is its number (0x and two hex digits)
    pub svc: Option<Svc>,
    /// a patch's last parameter that is its caller (guest::ReturnAddress): not an argument of the
    /// game's function
    pub caller: Option<Caller>,
}

/// What a patch asks of its caller
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Caller {
    /// x30
    Return,
}
impl Caller {
    fn of(ty: &str) -> Option<Caller> {
        match ty {
            RETURN_ADDRESS => Some(Caller::Return),
            _ => None,
        }
    }
    fn name(self) -> &'static str {
        match self {
            Caller::Return => RETURN_ADDRESS,
        }
    }
}

/// What an SDK function's declaration says beyond its type
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Sdk {
    /// the symbol given in place of the declaration's own
    pub symbol: Option<String>,
    /// the SDK majors that have the function, as declared: sdk(min) or sdk(min,max)
    pub range: Option<String>,
    /// an answer's value
    pub value: Option<u64>,
}

/// A supervisor call's results after x0 (an engine::SvcOut<T>& each: its place among the parameters, T, its class) and
/// whether its last parameter is the svc's address
#[derive(Clone, Debug, Default)]
pub struct Svc {
    pub outs: Vec<(usize, String, Shape)>,
    pub address: bool,
}

/// a macro's arguments: split at the commas outside parentheses and strings, trimmed
fn macro_arguments(text: &str) -> Vec<String> {
    let (mut out, mut cur, mut depth, mut quoted, mut escaped) = (Vec::new(), String::new(), 0, false, false);
    for c in text.chars() {
        match c {
            _ if escaped => escaped = false,
            '\\' if quoted => escaped = true,
            '"' => quoted = !quoted,
            '(' if !quoted => depth += 1,
            ')' if !quoted => depth -= 1,
            ',' if !quoted && depth == 0 => {
                out.push(std::mem::take(&mut cur).trim().to_string());
                continue;
            }
            _ => {}
        }
        cur.push(c);
    }
    if !cur.trim().is_empty() || !out.is_empty() {
        out.push(cur.trim().to_string());
    }
    out
}

/// the arguments of GUEST_REPLACE_SDK (answer: of GUEST_ANSWER_SDK)
fn sdk_arguments(text: &str, answer: bool) -> Result<Sdk, String> {
    let mut args = macro_arguments(text);
    let mut s = Sdk::default();
    let is_text = |a: &str| a.len() > 2 && a.starts_with('"') && a.ends_with('"');
    if answer {
        let value = args.first().and_then(|v| v.strip_prefix("0x").map_or_else(|| v.parse().ok(), |h| u64::from_str_radix(h, 16).ok()));
        let (Some(v), Some(why)) = (value, args.get(1)) else { return Err("GUEST_ANSWER_SDK(value, \"why\", option...): the value a number".into()) };
        if !is_text(why) {
            return Err(format!("GUEST_ANSWER_SDK(value, \"why\", option...): the reason as a string, not {why}"));
        }
        s.value = Some(v);
        args.drain(..2);
    }
    for a in args {
        let inside = |name: &str| a.strip_prefix(name).and_then(|r| r.trim().strip_prefix('(')).and_then(|r| r.strip_suffix(')'));
        if let Some(r) = inside("sdk") {
            let majors: Option<Vec<u32>> = r.split(',').map(|m| m.trim().parse().ok().filter(|m| (1..1000).contains(m))).collect();
            let Some(m) = majors.filter(|m| m.len() <= 2 && m[0] <= m[m.len() - 1] && s.range.is_none()) else { return Err(format!("{a}: sdk(min) or sdk(min, max), once")) };
            s.range = Some(format!("sdk({})", m.iter().map(u32::to_string).collect::<Vec<_>>().join(",")));
        } else if s.symbol.is_none() && !a.is_empty() && a.chars().all(|c| c.is_ascii_alphanumeric() || c == '_') && !a.starts_with(|c: char| c.is_ascii_digit()) {
            s.symbol = Some(a);
        } else {
            return Err(format!("{a:?}: a symbol, sdk(min[, max])"));
        }
    }
    Ok(s)
}

/// An Itanium symbol made where long is 4 bytes (Windows: u64 is unsigned long long there), as the console's compiler
/// makes it, whose u64 and s64 are unsigned long and long: y -> m and x -> l wherever they are a type (outside the names
/// of the source, <length><name>; ix is operator[])
fn console_symbol(symbol: &str) -> String {
    let b = symbol.as_bytes();
    let mut out = String::new();
    let mut i = 0;
    while i < b.len() {
        // (a substitution's or a template parameter's number, S0_ and T1_, is no length)
        let number = b[i].is_ascii_digit() && !(i > 0 && (b[i - 1] == b'S' || b[i - 1] == b'T'));
        if symbol.starts_with("_Z") && number {
            let digits = b[i..].iter().take_while(|c| c.is_ascii_digit()).count();
            let end = (i + digits + symbol[i..i + digits].parse::<usize>().unwrap_or(0)).min(b.len());
            out.push_str(&symbol[i..end]);
            i = end;
            continue;
        }
        out.push(match b[i] {
            b'y' if symbol.starts_with("_Z") => 'm',
            b'x' if symbol.starts_with("_Z") && b[i - 1] != b'i' => 'l',
            c => c as char,
        });
        i += 1;
    }
    out
}

#[derive(Clone, Debug, Default)]
pub struct Virtual {
    pub slot: u64,
    pub classes: Vec<(String, u64)>,
    pub default: Option<(String, u64, String)>,
}

impl Decl {
    #[allow(clippy::too_many_arguments)]
    pub fn new(kind: &str, label: &str, symbol: &str, at: String, file: PathBuf, method: Method, params: Vec<(String, Shape)>, result: Option<(String, Shape)>) -> Decl {
        let this = (method != Method::None).then_some(Shape::int(8));
        let shapes: Vec<Shape> = this.into_iter().chain(params.iter().map(|p| p.1)).collect();
        let (mut places, stack) = place_arguments(&shapes);
        if method != Method::None {
            places.remove(0);
        }
        // (a hook's own result is its engine::PatchResult: the game function's is none unless a HookResult<T>& sets it)
        let (result_regs, indirect) = result_registers(if kind == "hook" { None } else { result.as_ref().map(|r| &r.1) });
        Decl { kind: kind.into(), label: label.into(), shard: String::new(), symbol: symbol.into(), at, file, method, noexcept: false, params, result, places, stack, result_regs, indirect, address: 0, hook_result: None, virt: None, code: None, original: None, sdk: None, svc: None, caller: None }
    }

    /// a function of libs' that runs in the game's or the console's place (GUEST_REPLACE, GUEST_HOOK, GUEST_WRAP,
    /// GUEST_REPLACE_SDK, GUEST_SVC), not a call
    pub fn is_patch(&self) -> bool {
        matches!(self.kind.as_str(), "replace" | "hook" | "wrap" | "sdk" | "svc")
    }

    /// the supervisor call's parameters as declared, its results among them: Ok(k) the k-th of params, Err(k) of outs
    fn svc_places(&self) -> Vec<Result<usize, usize>> {
        let outs = &self.svc.as_ref().unwrap().outs;
        let (mut next, mut out) = (0, Vec::new());
        for at in 0..self.params.len() + outs.len() {
            out.push(match outs.iter().position(|o| o.0 == at) {
                Some(k) => Err(k),
                None => {
                    next += 1;
                    Ok(next - 1)
                }
            });
        }
        out
    }

    /// a hook's result parameter: the game function's result is its T, not the hook's own
    pub fn set_hook_result(&mut self, r: (String, Shape)) {
        (self.result_regs, self.indirect) = result_registers(Some(&r.1));
        self.hook_result = Some(r);
    }

    /// the game function's result: a call's and a replacement's own, a hook's HookResult<T>'s T
    pub fn game_result(&self) -> Option<&(String, Shape)> {
        if self.kind == "hook" {
            self.hook_result.as_ref()
        } else {
            self.result.as_ref()
        }
    }

    /// the entry the lifted function calls (a patch's)
    pub fn entry(&self) -> String {
        match self.kind.as_str() {
            // (the lift's names: Image's hooks, the svc's host function)
            "sdk" => format!("imp_{}", self.label),
            "svc" => format!("hos_svc_{}", self.label),
            k => format!("hos_{k}_{:08x}", self.address),
        }
    }

    /// the label's column of the inventory: an SDK function's symbol with what its declaration says of it
    fn row_label(&self) -> String {
        let Some(s) = &self.sdk else { return self.label.clone() };
        let mut l = self.label.clone();
        if let Some(v) = s.value {
            let _ = write!(l, "={v:#x}");
        }
        if let Some(r) = &s.range {
            let _ = write!(l, " {r}");
        }
        l
    }

    /// the argument registers in order, x8 last when the result is returned in memory
    pub fn registers(&self) -> Vec<String> {
        let mut r: Vec<String> = if self.method != Method::None { vec!["x0".into()] } else { Vec::new() };
        for (p, (_, s)) in self.places.iter().zip(&self.params) {
            r.extend(place_registers(*p, s));
        }
        if self.indirect {
            r.push("x8".into());
        }
        r
    }

    pub fn signature(&self) -> String {
        let hook = self.hook_result.as_ref().map(|r| format!("engine::HookResult<{}> &", r.0));
        let outs: Vec<String> = self.svc.iter().flat_map(|s| s.outs.iter().map(|o| format!("engine::SvcOut<{}> &", o.1))).collect();
        let mut ps: Vec<&str> = match &self.svc {
            Some(_) => self.svc_places().into_iter().map(|p| p.map_or_else(|k| outs[k].as_str(), |k| self.params[k].0.as_str())).collect(),
            None => self.params.iter().map(|p| p.0.as_str()).chain(self.caller.map(Caller::name)).chain(hook.as_deref()).chain(self.original.as_deref()).collect(),
        };
        if self.svc.as_ref().is_some_and(|s| s.address) {
            ps.push(SVC_ADDRESS);
        }
        format!("{}({}){}", self.result.as_ref().map_or("void", |r| r.0.as_str()), ps.join(", "), if self.method == Method::Const { " const" } else { "" })
    }

    /// the parameters as labels.txt gives them after an overload's name: the signature's, without its result
    fn parameters(&self) -> String {
        self.signature()[self.result.as_ref().map_or(4, |r| r.0.len())..].to_string()
    }

    /// a member function's object as the game's function takes it (a pointer, const for a const member)
    pub fn object(&self) -> Option<String> {
        let class = self.symbol.rsplit_once("::").map_or("", |c| c.0);
        match self.method {
            Method::None => None,
            Method::Plain => Some(format!("{class} *")),
            Method::Const => Some(format!("const {class} *")),
        }
    }
}

fn shape_of(cols: &[&str], what: &str) -> Result<Shape, String> {
    if cols.first() == Some(&"refused") {
        return Err(format!("{what}: {}", cols.get(1).unwrap_or(&"")));
    }
    let n = |k: usize| cols.get(k).and_then(|s| s.parse::<u32>().ok()).ok_or_else(|| format!("{what}: the scan's row {cols:?}"));
    let kind = match cols[0] {
        "int" => Kind::Int,
        "fp" => Kind::Fp,
        "hfa" => Kind::Hfa,
        "composite" => Kind::Composite,
        "memory" => Kind::Memory,
        k => return Err(format!("{what}: the scan's kind {k}")),
    };
    Ok(Shape { kind, size: n(1)?, align: n(2)?, elem: n(3)?, count: n(4)? })
}

fn shown(p: &Path, root: &Path) -> String {
    let p = p.canonicalize().unwrap_or_else(|_| p.to_path_buf());
    p.strip_prefix(root).map_or_else(|_| p.display().to_string(), |r| r.display().to_string())
}

/// The scan's lines (boundary_shim.cpp) -> the declarations
pub fn parse_scan(text: &str, root: &Path) -> Result<Vec<Decl>, String> {
    struct Raw<'a> {
        cols: Vec<&'a str>,
        params: Vec<(String, Shape)>,
        result: Option<(String, Shape)>,
        hook_result: Option<(String, Shape)>,
        classes: Option<Vec<String>>,
        original: Option<String>,
        /// an SDK function's own symbol
        symbol: Option<String>,
        outs: Vec<(usize, String, Shape)>,
    }
    let mut raws: Vec<Raw> = Vec::new();
    let mut errs = Vec::new();
    for line in text.lines() {
        let cols: Vec<&str> = line.split('\t').collect();
        match cols[0] {
            "decl" if cols.len() == 9 => raws.push(Raw { cols, params: Vec::new(), result: None, hook_result: None, classes: None, original: None, symbol: None, outs: Vec::new() }),
            "symbol" if cols.len() == 3 => {
                let Some(r) = raws.last_mut() else { return Err(format!("the scan: {line}")) };
                r.symbol = Some(if cols[2] == "llp64" { console_symbol(cols[1]) } else { cols[1].to_string() });
            }
            "class" if cols.len() == 2 => {
                let Some(r) = raws.last_mut() else { return Err(format!("the scan: {line}")) };
                // ("-": no GUEST_CLASS; an empty column: GUEST_CLASS(), a class of no known vtable)
                r.classes = (cols[1] != "-").then(|| cols[1].split(',').map(|c| c.trim().to_string()).filter(|c| !c.is_empty()).collect());
            }
            "original" if cols.len() == 2 => {
                let Some(r) = raws.last_mut() else { return Err(format!("the scan: {line}")) };
                r.original = Some(cols[1].to_string());
            }
            "param" | "result" | "hookresult" | "svcout" if cols.len() >= 3 => {
                let Some(r) = raws.last_mut() else { return Err(format!("the scan: {line}")) };
                let what = format!(
                    "{}:{}: {}: {}",
                    shown(Path::new(r.cols[3]), root),
                    r.cols[4],
                    r.cols[2],
                    match cols[0] {
                        "param" | "svcout" => format!("parameter {}", r.params.len() + r.outs.len() + 1),
                        "hookresult" => "the hook's result".into(),
                        _ => "the result".into(),
                    }
                );
                if r.hook_result.is_some() && cols[0] == "param" {
                    errs.push(format!("{what}: after the engine::HookResult<T>&: a hook's result parameter comes last"));
                    continue;
                }
                if r.original.is_some() && cols[0] == "param" {
                    errs.push(format!("{what}: after the {ORIGINAL}<F>: a wrap's original comes last"));
                    continue;
                }
                if cols[0] == "result" && cols[1] == "void" {
                    continue;
                }
                if cols[1].contains("(anonymous") {
                    errs.push(format!("{what}: {} is a type of an anonymous namespace", cols[1]));
                    continue;
                }
                match shape_of(&cols[2..], &what) {
                    Ok(s) if cols[0] == "param" && s.kind == Kind::Memory => {
                        errs.push(format!("{what}: a class passed by a hidden reference (not trivially copyable): pass a pointer"))
                    }
                    Ok(s) if cols[0] == "param" => r.params.push((cols[1].to_string(), s)),
                    Ok(s) if cols[0] == "svcout" && (s.kind != Kind::Int && s.kind != Kind::Composite || s.size > 8) => {
                        errs.push(format!("{what}: an engine::SvcOut<T> is one register, T a whole number, a pointer or a class of 8 bytes or fewer"))
                    }
                    Ok(s) if cols[0] == "svcout" => r.outs.push((r.params.len() + r.outs.len(), cols[1].to_string(), s)),
                    Ok(s) if cols[0] == "hookresult" => r.hook_result = Some((cols[1].to_string(), s)),
                    Ok(s) => r.result = Some((cols[1].to_string(), s)),
                    Err(e) => errs.push(e),
                }
            }
            _ => return Err(format!("the scan: {line}")),
        }
    }
    let mut out = Vec::new();
    for r in raws {
        let c = &r.cols;
        let file = PathBuf::from(c[3]);
        let at = format!("{}:{}", shown(&file, root), c[4]);
        let (kind, label) = c[1].trim_start_matches("hookshot.").split_once(':').unwrap_or((c[1], ""));
        let what = format!("{at}: {}", c[2]);
        if !KINDS.contains(&kind) {
            errs.push(format!("{what}: hookshot.{kind}: no such annotation ({})", KINDS.join(", ")));
            continue;
        }
        let mut virt = None;
        let mut code = None;
        let mut sdk = None;
        if kind == "guest_virtual" || kind == "guest_virtual_is" {
            // (<slot>, <slot>:<libs' port of the default>, or for _is <slot>:<the function's name>)
            let (slot_text, named) = label.split_once(':').map_or((label, None), |(s, n)| (s, Some(n.trim())));
            let slot = slot_text.strip_prefix("0x").and_then(|s| u64::from_str_radix(s, 16).ok());
            let Some(slot) = slot.filter(|s| s % 8 == 0) else {
                errs.push(format!("{what}: GUEST_VIRTUAL({}): the slot is its byte offset in the vtable, 0x<hex>, a multiple of 8", slot_text));
                continue;
            };
            let class = c[2].rsplit_once("::").map_or("", |x| x.0);
            let default = named.map(|n| if kind == "guest_virtual" { (format!("{class}::{n}"), 0, n.to_string()) } else { (n.to_string(), 0, String::new()) });
            let Some(classes) = r.classes.clone() else {
                errs.push(format!("{what}: a GUEST_VIRTUAL of a class without GUEST_CLASS: name the game vtable the class mirrors"));
                continue;
            };
            let classes: Vec<(String, u64)> = classes.into_iter().map(|c| (c, 0)).collect();
            // (GUEST_CLASS(): no vtable known, nothing checks the slot; only a plain GUEST_VIRTUAL, which needs none)
            if classes.is_empty() && default.is_some() {
                errs.push(format!("{what}: a GUEST_VIRTUAL_DEFAULT or GUEST_VIRTUAL_IS of a class of GUEST_CLASS(): name the game vtable that holds {}", default.as_ref().unwrap().0));
                continue;
            }
            if !matches!(c[5], "plain" | "const") {
                errs.push(format!("{what}: a GUEST_VIRTUAL is a member function, not static or C++ virtual ({}): libs' class has no table of its own, the object holds the game's", c[5]));
                continue;
            }
            if kind == "guest_virtual_is" && (c[5] != "const" || !r.params.is_empty() || r.result.as_ref().map(|x| x.0.as_str()) != Some("bool")) {
                errs.push(format!("{what}: a GUEST_VIRTUAL_IS is bool Name() const"));
                continue;
            }
            virt = Some(Virtual { slot, classes, default });
        } else if kind == "guest_code" {
            // (the names of the game functions known to be called through it, none or more)
            let targets: Vec<(String, u64)> = labels::split(label).into_iter().map(|l| (l.to_string(), 0)).collect();
            if c[5] != "-" || r.params.first().map(|p| p.0.as_str()) != Some(CODE) {
                errs.push(format!("{what}: a GUEST_CODE is a function (or a static member) whose first parameter is the code, {CODE}"));
                continue;
            }
            code = Some(targets);
        } else if kind == "sdk" || kind == "answer" {
            match sdk_arguments(label, kind == "answer") {
                Ok(s) => sdk = Some(s),
                Err(e) => {
                    errs.push(format!("{what}: {e}"));
                    continue;
                }
            }
        } else if kind == "svc" {
            if label.len() != 4 || !label.starts_with("0x") || !label[2..].chars().all(|ch| ch.is_ascii_digit() || ('A'..='F').contains(&ch)) {
                errs.push(format!("{what}: GUEST_SVC({label}): the svc's number, 0x and two upper-case hex digits"));
                continue;
            }
        }
        // (an SDK function is known by its symbol: the declaration's own, or the one its annotation gives; a function of
        // the game by the declaration's name, which resolve looks up)
        let label = match &sdk {
            Some(s) => s.symbol.clone().or(r.symbol.clone()).unwrap_or_default(),
            None if kind == "svc" => label.to_string(),
            None => c[2].to_string(),
        };
        if !matches!(file.extension().and_then(|e| e.to_str()), Some("h" | "hpp")) {
            errs.push(format!("{what}: stands in a header: its body is defined in another file"));
            continue;
        }
        let method = match c[5] {
            "-" => Method::None,
            "plain" => Method::Plain,
            "const" => Method::Const,
            // (a patch calls a virtual function by its qualified name, never through the object's table: the game's
            // object has the game's)
            "virtual" if kind != "guest_call" => Method::Plain,
            "virtualconst" if kind != "guest_call" => Method::Const,
            "virtual" | "virtualconst" => {
                errs.push(format!("{what}: a virtual function: {kind} calls one function"));
                continue;
            }
            m => {
                errs.push(format!("{what}: a member function the boundary does not call ({m})"));
                continue;
            }
        };
        if c[2].contains("(anonymous") || c[6] == "1" || c[8] == "1" {
            errs.push(format!("{what}: in an anonymous namespace, variadic or a template: not a function of one signature the body can define"));
            continue;
        }
        let mut params = r.params;
        if code.is_some() {
            params.remove(0);
        }
        let address = kind == "svc" && params.last().is_some_and(|p| p.0 == SVC_ADDRESS);
        if address {
            params.pop();
        }
        let caller = params.last().and_then(|p| Caller::of(&p.0));
        if caller.is_some() {
            params.pop();
        }
        let mut d = Decl::new(kind, &label, c[2], at, file, method, params, r.result);
        d.caller = caller;
        d.sdk = sdk;
        if kind == "svc" {
            // (a result's own place is a register too, the wrapper's pointer: the parameters after it are past it)
            let outs = r.outs.iter().map(|o| (o.0, o.1.clone(), o.2)).collect();
            d.svc = Some(Svc { outs, address });
            let shapes: Vec<Shape> = d.svc_places().into_iter().map(|p| p.map_or(Shape::int(8), |k| d.params[k].1)).collect();
            let (places, stack) = place_arguments(&shapes);
            d.places = d.svc_places().into_iter().zip(places).filter(|(p, _)| p.is_ok()).map(|(_, x)| x).collect();
            d.stack = stack;
        } else if !r.outs.is_empty() {
            errs.push(format!("{what}: an engine::SvcOut<T>& parameter is a GUEST_SVC's"));
            continue;
        }
        d.noexcept = c[7] == "1";
        d.virt = virt;
        d.code = code;
        d.original = r.original;
        if let Some(h) = r.hook_result {
            d.set_hook_result(h);
        }
        if let Some(e) = patch_error(&d) {
            errs.push(format!("{what}: {e}"));
            continue;
        }
        out.push(d);
    }
    if errs.is_empty() {
        Ok(out)
    } else {
        Err(errs.join("\n  "))
    }
}

/// What a declaration of its kind cannot be: a call's that has a hook's result parameter, a patch's whose result
/// one register cannot hold (a result of two or more registers, but a GUEST_REPLACE's composite of 16 bytes or
/// fewer in x0 and x1, which its entry writes and the lift takes as written). A patch's arguments on the stack are read
/// from the guest's stack at the call's SP, which the lift keeps in the context for it (the inventory's stack column)
pub fn patch_error(d: &Decl) -> Option<String> {
    let hook_result = d.result.as_ref().is_some_and(|r| r.0 == PATCH_RESULT);
    match d.kind.as_str() {
        "hook" if !hook_result => return Some(format!("a GUEST_HOOK returns {PATCH_RESULT}")),
        "hook" => {}
        _ if d.hook_result.is_some() => return Some("an engine::HookResult<T>& parameter is a GUEST_HOOK's".into()),
        _ => {}
    }
    let caller = |p: &(String, Shape)| Caller::of(&p.0).is_some();
    match (d.kind.as_str(), d.caller) {
        _ if d.params.iter().any(caller) => return Some(format!("a {RETURN_ADDRESS} parameter comes after the arguments, once")),
        ("replace" | "hook" | "wrap" | "sdk", Some(Caller::Return)) | (_, None) => {}
        (_, Some(c)) => {
            return Some(format!(
                "a {} parameter is a GUEST_REPLACE's, a GUEST_HOOK's, a GUEST_WRAP's or a GUEST_REPLACE_SDK's",
                c.name()
            ))
        }
    }
    match (d.kind.as_str(), &d.original) {
        ("wrap", None) => return Some(format!("a GUEST_WRAP's last parameter is the game's function, {ORIGINAL}<R(Args...)>")),
        ("wrap", Some(_)) => {}
        (_, Some(_)) => return Some(format!("an {ORIGINAL}<F> parameter is a GUEST_WRAP's")),
        _ => {}
    }
    if let Some(s) = &d.svc {
        let whole = |s: &Shape| s.size <= 8 && matches!(s.kind, Kind::Int | Kind::Composite);
        if d.method != Method::None {
            return Some("a GUEST_SVC is a function, or a static member".into());
        }
        if d.stack > 0 || d.params.iter().map(|p| &p.1).chain(d.result.iter().map(|r| &r.1)).any(|s| !whole(s)) {
            return Some("a GUEST_SVC's parameters and result are whole numbers, pointers and classes of 8 bytes or fewer, in x0 to x7".into());
        }
        if s.outs.len() > 7 || (d.result.is_none() && !s.outs.is_empty()) {
            return Some("a GUEST_SVC's engine::SvcOut<T> results are x1 to x7, after its result in x0".into());
        }
        return None;
    }
    if d.kind == "answer" {
        return match &d.result {
            None if d.sdk.as_ref().is_some_and(|s| s.value != Some(0)) => Some("a GUEST_ANSWER_SDK of a function without a result: its value is 0".into()),
            Some((_, s)) if s.size > 8 || !s.size.is_power_of_two() || !matches!(s.kind, Kind::Int | Kind::Composite) => {
                Some("a GUEST_ANSWER_SDK's result is x0: a whole number, a pointer or a class of 1, 2, 4 or 8 bytes".into())
            }
            _ => None,
        };
    }
    // (a class the C++ ABI returns in memory: a patch's entry makes it at x8; a body, which would take over the game's
    // object, and a wrap's original, refuse it)
    if d.game_result().is_some_and(|r| r.1.kind == Kind::Memory) && !matches!(d.kind.as_str(), "replace" | "hook" | "sdk") {
        return Some("the result is a class that is not trivially copyable (returned in memory at x8): only a GUEST_REPLACE's or a GUEST_HOOK's".into());
    }
    if !d.is_patch() {
        // (a call has the callee's type, and x86-64's C++ has none whose result is in more of v0-v3)
        return match &d.result {
            Some((_, s)) if s.kind == Kind::Hfa && !(s.count == 1 || (s.count == 2 && s.elem == 8)) => {
                Some(format!("the result in {}: C++ has no function type that returns it (one register, or two doubles)", d.result_regs))
            }
            _ => None,
        };
    }
    let pair = |s: &Shape| matches!(d.kind.as_str(), "replace" | "sdk") && s.kind == Kind::Composite && s.size <= 16;
    if d.game_result().is_some_and(|r| (r.1.kind == Kind::Hfa || (r.1.kind == Kind::Composite && r.1.size > 8 && !pair(&r.1))) && !d.indirect) {
        return Some(format!(
            "the result in {}: a patch's result is one register (x0, w0, s0, d0), a GUEST_REPLACE's composite of 16 bytes or fewer (x0 and x1) or the memory at x8",
            d.result_regs
        ));
    }
    None
}

/// The functions of the game that the declarations stand for: those at the lines of the label file that give a
/// declaration's name, with its parameters or, when it alone is declared by that name, without (no label file: address 0).
/// A name at several lines is a GUEST_REPLACE in the place of each: a declaration a line. Every C++ name of the file is
/// declared
pub fn resolve(decls: Vec<Decl>, labels: Option<&[Label]>, vtables: Option<&[Label]>) -> Result<Vec<Decl>, String> {
    let mut errs = Vec::new();
    // (a function's own name, or the port's that a GUEST_VIRTUAL_DEFAULT names for the function its slot holds)
    let name_of = |d: &Decl| match &d.virt {
        Some(v) => v.default.as_ref().filter(|x| !x.2.is_empty()).map(|x| x.0.clone()),
        None => (d.code.is_none() && d.sdk.is_none() && d.svc.is_none()).then(|| d.symbol.clone()),
    };
    let declared: BTreeSet<(String, String)> = decls.iter().filter_map(|d| Some((name_of(d)?, d.parameters()))).collect();
    let mut used = HashSet::new();
    let mut lines = |name: &str, d: &Decl, labels: &[Label]| -> Result<Vec<(String, u64)>, String> {
        let full = format!("{name}{}", d.parameters());
        let of = |n: &str| labels.iter().filter(|l| l.name == n).map(|l| (l.name.clone(), l.address)).collect::<Vec<_>>();
        let (mut found, overloads) = (of(&full), declared.iter().filter(|x| x.0 == name).count());
        if found.is_empty() {
            found = of(name);
            if overloads > 1 && !found.is_empty() {
                return Err(format!("{name} in the label file is one of {overloads} declarations: name the function {full} there"));
            }
        }
        match found.len() {
            0 => Err(format!("no {} in the label file", if overloads > 1 { &full } else { name })),
            n if n > 1 && d.kind != "replace" => Err(format!("{name} is at {n} addresses in the label file: only a GUEST_REPLACE takes the place of several")),
            _ => {
                used.extend(found.iter().map(|l| l.1));
                Ok(found)
            }
        }
    };
    let named = |name: &str, file: &str, labels: &[Label]| match labels::named(labels, name)?[..] {
        [l] => Ok((l.name.clone(), l.address)),
        [] => Err(format!("no {name} in the {file} file")),
        _ => Err(format!("{name} is at several addresses in the {file} file")),
    };
    let mut out: Vec<Decl> = Vec::new();
    for mut d in decls {
        let mut failed = |e: String| errs.push(format!("{}: {}: {e}", d.at, d.symbol));
        let name = name_of(&d);
        let mut own = vec![(name.clone().unwrap_or(d.label.clone()), 0)];
        if let (Some(name), Some(labels)) = (&name, labels) {
            own = lines(name, &d, labels).unwrap_or_else(|e| {
                failed(e);
                Vec::new()
            });
        }
        if let (Some(v), Some(vtables)) = (&mut d.virt, vtables) {
            for c in &mut v.classes {
                named(&c.0, "vtable", vtables).map_or_else(&mut failed, |l| *c = l);
            }
        }
        if let Some(labels) = labels {
            // (a function that a declaration only names: a GUEST_VIRTUAL_IS's, a GUEST_CODE's targets)
            let only_named = d.virt.iter_mut().filter_map(|v| v.default.as_mut()).filter(|_| name.is_none()).map(|x| (&mut x.0, &mut x.1));
            for (l, a) in only_named.chain(d.code.iter_mut().flatten().map(|t| (&mut t.0, &mut t.1))) {
                named(l, "label", labels).map_or_else(&mut failed, |x| (*l, *a) = x);
            }
        }
        if let (Some(x), Some(_)) = (d.virt.as_mut().and_then(|v| v.default.as_mut()), &name) {
            if let Some((l, a)) = own.pop() {
                (x.0, x.1) = (l, a);
            }
            out.push(d);
        } else {
            out.extend(own.into_iter().map(|(label, address)| Decl { label, address, ..d.clone() }));
        }
    }
    for (i, d) in out.iter().enumerate().filter(|(_, d)| d.address != 0) {
        if let Some(o) = out[..i].iter().find(|o| o.address == d.address) {
            errs.push(format!("{}: {} is a {} and a {} ({}): one declaration a function", d.at, d.label, o.kind, d.kind, o.at));
        }
    }
    for l in labels.into_iter().flatten().filter(|l| l.is_cpp() && !used.contains(&l.address)) {
        errs.push(format!("{} (f_{:08x}): a name of the label file that no declaration has: give the function a label", l.name, l.address));
    }
    if errs.is_empty() {
        Ok(out)
    } else {
        Err(errs.join("\n  "))
    }
}

// ---- the outputs

/// The first line of a declaration's definition: auto <symbol>(<parameters>) <qualifiers> -> <result> {
fn head(d: &Decl) -> String {
    let ti = |t: &str| format!("std::type_identity_t<{t}>");
    let mut params: Vec<String> = d.params.iter().enumerate().map(|(i, (t, _))| format!("{} a{i}", ti(t))).collect();
    if d.code.is_some() {
        params.insert(0, format!("{} code", ti(CODE)));
    }
    let quals = format!("{}{}", if d.method == Method::Const { " const" } else { "" }, if d.noexcept { " noexcept" } else { "" });
    format!("auto {}({}){quals} -> {} {{", d.symbol, params.join(", "), ti(d.result.as_ref().map_or("void", |r| r.0.as_str())))
}

/// An answered SDK function's definition: the answer, for libs' own calls of it (the game's never reach the host)
fn answer(d: &Decl) -> String {
    let v = d.sdk.as_ref().and_then(|s| s.value).unwrap_or(0);
    let ret = match &d.result {
        None => String::new(),
        Some((t, s)) => format!(" return std::bit_cast<std::type_identity_t<{t}>>(static_cast<std::uint{}_t>({v:#x}u)); ", s.size * 8),
    };
    format!("{}{ret}}}\n", head(d))
}

/// A supervisor call's entry, hos_svc_<number>: the registers as values, x0 and x1 returned, the results after them
/// written to pMore (runtime/patch.h SVC)
fn svc_entry(d: &Decl) -> String {
    let svc = d.svc.as_ref().unwrap();
    let ti = |t: &str| format!("std::type_identity_t<{t}>");
    let mut s = format!("// svc {}: {} -> x0..x{} ({})\n", d.label, if d.places.is_empty() { "no registers".into() } else { d.registers().join(", ") }, svc.outs.len(), d.at);
    let _ = writeln!(
        s,
        "extern \"C\" unsigned __int128 {}(uint64_t x0, uint64_t x1, uint64_t x2, uint64_t x3, uint64_t x4, uint64_t x5, uint64_t x6, uint64_t x7, uint64_t address, uint64_t* pMore) {{",
        d.entry()
    );
    let _ = writeln!(s, "    ::guest::SvcEntry entry({{x0, x1, x2, x3, x4, x5, x6, x7}}, pMore);");
    for (k, o) in svc.outs.iter().enumerate() {
        let _ = writeln!(s, "    engine::SvcOut<{}> out{};", o.1, k + 1);
    }
    let mut args: Vec<String> = Vec::new();
    for p in d.svc_places() {
        args.push(match p {
            Err(k) => format!("out{}", k + 1),
            Ok(k) => {
                let (Place::X(r) | Place::Words(r, _)) = d.places[k] else { unreachable!("refused by patch_error") };
                format!("entry.Get<{}>({r})", ti(&d.params[k].0))
            }
        });
    }
    if svc.address {
        args.push(format!("{SVC_ADDRESS}{{address}}"));
    }
    let call = format!("{}({})", d.symbol, args.join(", "));
    let _ = match &d.result {
        None => writeln!(s, "    {call};"),
        Some((t, _)) => writeln!(s, "    entry.Set<{}>(0, {call});", ti(t)),
    };
    for (k, o) in svc.outs.iter().enumerate() {
        let _ = writeln!(s, "    entry.Set<{}>({}, out{}.value);", ti(&o.1), k + 1, k + 1);
    }
    s.push_str("    return entry.Take();\n}\n");
    s
}

/// A declaration's definition in a program without the game (the libs tests: --stubs): a call stops it, a test's own
/// definition replaces it
pub fn stub(d: &Decl) -> String {
    // (weak: a test's own fake of the function wins)
    format!("[[gnu::weak]] {}\n    std::fprintf(stderr, \"a call of the game's code: %s\\n\", \"{}\");\n    std::abort();\n}}\n", head(d), d.symbol)
}

/// One declaration's definition
pub fn body(d: &Decl) -> String {
    if let (Some(v), "guest_virtual_is") = (&d.virt, d.kind.as_str()) {
        let (l, a, _) = v.default.as_ref().unwrap();
        let classes: Vec<&str> = v.classes.iter().map(|c| c.0.as_str()).collect();
        return format!(
            "// whether slot {:#x} holds {l} (a vtable of {}) ({})\nauto {}() const{} -> bool {{\n    return ::guest::VirtualCode(this, {:#x}) == reinterpret_cast<uint64_t>(&f_{a:08x});\n}}\n",
            v.slot,
            classes.join(", "),
            d.at,
            d.symbol,
            if d.noexcept { " noexcept" } else { "" },
            v.slot
        );
    }
    let regs = d.registers();
    let mut s = String::new();
    let _ = writeln!(
        s,
        "// {}: {}{} -> {}{} ({})",
        match &d.virt {
            Some(v) => format!(
                "slot {:#x} of {}{}",
                v.slot,
                if v.classes.is_empty() { "a class of no known vtable (GUEST_CLASS(), unchecked)".to_string() } else { v.classes.iter().map(|c| c.0.as_str()).collect::<Vec<_>>().join(", ") },
                v.default.as_ref().map_or(String::new(), |x| format!(" ({} by default: {})", x.0, x.2))
            ),
            None => d.label.clone(),
        },
        if regs.is_empty() { "no registers".into() } else { regs.join(", ") },
        if d.stack > 0 { format!(", {} bytes of stack", d.stack) } else { String::new() },
        d.result_regs,
        if d.indirect { " (in memory at x8)" } else { "" },
        d.at
    );
    let _ = writeln!(s, "{}", head(d));
    if let Some(v) = &d.virt {
        // (the code the object's own vtable holds in the slot; the game's devirtualized default runs libs' port of it)
        let _ = writeln!(s, "    const uint64_t code = ::guest::VirtualCode(this, {:#x});", v.slot);
        if let Some((_, a, port)) = &v.default {
            let args: Vec<String> = (0..d.params.len()).map(|i| format!("a{i}")).collect();
            let _ = writeln!(s, "    if (code == reinterpret_cast<uint64_t>(&f_{a:08x})) return this->{port}({});", args.join(", "));
        }
    }
    let (code, label) = if d.virt.is_some() {
        ("code".to_string(), &d.symbol)
    } else if d.code.is_some() {
        ("static_cast<uint64_t>(code)".to_string(), &d.symbol)
    } else {
        (format!("reinterpret_cast<uint64_t>(&f_{:08x})", d.address), &d.label)
    };
    s.push_str(&call(d, &code, label, "this"));
    s.push_str("}\n");
    s
}

/// The call of `code`, a guest function's pointer, with the arguments a0, a1, ... (and the object) where AAPCS64 places
/// them, and its result returned as the declaration's
fn call(d: &Decl, code: &str, label: &str, object: &str) -> String {
    let ti = |t: &str| format!("std::type_identity_t<{t}>");
    let mut x: Vec<String> = vec!["0".into(); 9];
    let mut v: Vec<String> = vec!["{}".into(); 8];
    let mut s = String::new();
    let _ = writeln!(s, "    const ::guest::CallScope call(\"{label}\", {code}, {});", d.stack);
    if d.method != Method::None {
        x[0] = format!("::guest::ToWhole({object})");
    }
    for (i, (p, (t, sh))) in d.places.iter().zip(&d.params).enumerate() {
        // (a reference is passed as the address of what it names)
        let value = if sh.kind == Kind::Int && t.contains('&') { format!("&a{i}") } else { format!("a{i}") };
        if matches!(sh.kind, Kind::Composite | Kind::Hfa) {
            let _ = writeln!(
                s,
                "    static_assert(sizeof(a{i}) == {} && alignof({t}) == {} && ::guest::IsPlain<{t}>, \"{}: parameter {} is not what the boundary was made for\");",
                sh.size,
                sh.align,
                d.label,
                i + 1
            );
        }
        match *p {
            Place::X(r) => x[r as usize] = format!("::guest::ToWhole({value})"),
            Place::V(r) => v[r as usize] = format!("::guest::ToFraction({value})"),
            Place::Hfa(r, c) => (0..c).for_each(|k| v[(r + k) as usize] = format!("::guest::Part<hos_v>({value}, {}, {})", k * sh.elem, sh.elem)),
            Place::Words(r, n) => (0..n).for_each(|k| x[(r + k) as usize] = format!("::guest::Part<uint64_t>({value}, {}, {})", k * 8, (sh.size - k * 8).min(8))),
            Place::CopyX(r) => {
                let _ = writeln!(s, "    {} copy{i} = a{i};", ti(t));
                x[r as usize] = format!("::guest::ToWhole(&copy{i})");
            }
            Place::CopyStack(o) => {
                let _ = writeln!(s, "    {} copy{i} = a{i};\n    ::guest::PutOnStack(call.GetSp(), {o}, &copy{i});", ti(t));
            }
            Place::Stack(o) => {
                let _ = writeln!(s, "    ::guest::PutOnStack(call.GetSp(), {o}, {value});");
            }
        }
    }
    // (the callee's type has the result as x86-64 returns it from the same registers; what it is read as)
    let (entry, read) = match &d.result {
        None => ("void".to_string(), None),
        Some((r, _)) if d.indirect => {
            let _ = writeln!(s, "    ::guest::ResultMemory<{r}> result;");
            x[8] = "::guest::ToWhole(result.Get())".into();
            ("void".into(), None)
        }
        Some((r, sh)) => match sh.kind {
            Kind::Int => ("uint64_t".into(), Some(format!("::guest::Whole<{}>", ti(r)))),
            Kind::Hfa if sh.count == 2 => (r.clone(), Some(String::new())),
            Kind::Fp | Kind::Hfa => ("hos_v".into(), Some(format!("::guest::Fraction<{}>", ti(r)))),
            Kind::Composite if sh.size > 8 => ("::guest::WordPair".into(), Some(format!("::guest::Words<{}>", ti(r)))),
            Kind::Composite => ("uint64_t".into(), Some(format!("::guest::Words<{}>", ti(r)))),
            Kind::Memory => unreachable!("refused by patch_error"),
        },
    };
    if let Some((r, sh)) = d.result.as_ref().filter(|r| matches!(r.1.kind, Kind::Composite | Kind::Hfa)) {
        let _ = writeln!(s, "    static_assert(sizeof({r}) == {} && ::guest::IsPlain<{r}>, \"{}: the result is not what the boundary was made for\");", sh.size, d.label);
    }
    let run = format!("::guest::Entry<{entry}>({code})({}, call.GetSp(), 0, {})", x.join(", "), v.join(", "));
    let _ = match read {
        Some(read) => writeln!(s, "    return {read}({run});"),
        None if d.indirect => writeln!(s, "    {run};\n    return result.Take();"),
        None => writeln!(s, "    {run};"),
    };
    s
}

/// A wrap's original (hos_original_<address>): the game's body (hos_orig_<address>) run as a call with the arguments the
/// wrap gives it, its object first
fn original(d: &Decl) -> String {
    let ti = |t: &str| format!("std::type_identity_t<{t}>");
    let mut ps: Vec<String> = d.object().map(|o| format!("{} self", ti(&o))).into_iter().collect();
    ps.extend(d.params.iter().enumerate().map(|(i, (t, _))| format!("{} a{i}", ti(t))));
    let mut s = String::new();
    let _ = writeln!(s, "// {}: the game's body, as the wrap calls it ({})", d.label, d.at);
    let _ = writeln!(s, "static auto hos_original_{:08x}({}) -> {} {{", d.address, ps.join(", "), ti(d.result.as_ref().map_or("void", |r| r.0.as_str())));
    s.push_str(&call(d, &format!("reinterpret_cast<uint64_t>(&hos_orig_{:08x})", d.address), &d.label, "self"));
    s.push_str("}\n");
    s
}

/// A twin build's result of a replaced function, as ounce::twin::ResultSpec: the register and the bytes of it the
/// result is ({0, 0}: none, or in memory at x8)
fn twin_result(d: &Decl) -> String {
    let (reg, bytes) = match &d.result {
        Some(_) if d.indirect => ("0", 0),
        Some((t, sh)) => match sh.kind {
            Kind::Memory => ("0", 0),
            Kind::Fp => ("'v'", sh.size),
            Kind::Hfa => ("'v'", sh.elem),
            Kind::Composite => ("'x'", sh.size),
            Kind::Int if t.contains('&') => ("'x'", 8),
            Kind::Int => ("'x'", sh.size),
        },
        None => ("0", 0),
    };
    format!("{{{reg}, {bytes}}}")
}

/// A patch's entry: the guest function that the lifted f_<address> tail-calls. In a
/// twin build (docs/twin.md) a replace entry is hos_port_<address>, and the entry runs it through ounce::Twin with the
/// game's body, hos_orig_<address>
pub fn patch_entry(d: &Decl, twin: bool) -> String {
    let twin = twin && d.kind == "replace";
    let ti = |t: &str| format!("std::type_identity_t<{t}>");
    let regs = d.registers();
    let mut s = if d.kind == "wrap" { original(d) + "\n" } else { String::new() };
    let _ = writeln!(
        s,
        "// {}: {}{} -> {}{} ({}{})",
        d.label,
        if regs.is_empty() { "no registers".into() } else { regs.join(", ") },
        if d.stack > 0 { format!(", {} bytes of stack at SP", d.stack) } else { String::new() },
        d.result_regs,
        if d.indirect { " (in memory at x8)" } else { "" },
        d.at,
        match d.kind.as_str() {
            "hook" => "; the game's function after it unless it replaces it",
            "wrap" => "; the game's function where the wrap calls its original",
            _ => "",
        }
    );
    // (a guest function itself, hos_guest.h: its parameters the call's registers x0-x8, sp, lr and v0-v7, its result the
    // first register of its kind)
    let r = entry_result(d);
    let _ = if twin {
        writeln!(s, "static HOS_GUEST_CC {r} hos_port_{:08x}(HOS_GUEST_PARAMS) {{", d.address)
    } else {
        writeln!(s, "extern \"C\" HOS_GUEST_CC {r} {}(HOS_GUEST_PARAMS) {{", d.entry())
    };
    let _ = writeln!(s, "    ::guest::NoteCall(sp, lr);");
    let mut args: Vec<String> = Vec::new();
    for (i, (p, (t, sh))) in d.places.iter().zip(&d.params).enumerate() {
        if matches!(sh.kind, Kind::Composite | Kind::Hfa) {
            let _ = writeln!(
                s,
                "    static_assert(sizeof({}) == {} && alignof({}) == {} && ::guest::IsPlain<std::remove_cvref_t<{t}>>, \"{}: parameter {} is not what the boundary was made for\");",
                ti(t), sh.size, ti(t), sh.align, d.label, i + 1
            );
        }
        args.push(match *p {
            Place::X(r) => format!("::guest::Whole<{}>(x{r})", ti(t)),
            Place::V(r) => format!("::guest::Fraction<{}>(v{r})", ti(t)),
            Place::Hfa(r, c) => {
                format!("::guest::Fractions<{}>({}, {})", ti(t), sh.elem, (r..r + c).map(|v| format!("v{v}")).collect::<Vec<_>>().join(", "))
            }
            Place::Words(r, _) if sh.size > 8 => format!("::guest::Words<{}>(x{r}, x{})", ti(t), r + 1),
            Place::Words(r, _) => format!("::guest::Words<{}>(x{r})", ti(t)),
            Place::CopyX(r) => format!("::guest::Whole<const {}&>(x{r})", ti(&format!("std::remove_cvref_t<{t}>"))),
            // (on the guest's stack at the call's SP: a whole number, a pointer or a reference as its register would
            // hold it, anything else its bytes; a large composite's copy by its address there)
            Place::Stack(o) if sh.kind == Kind::Int => format!("::guest::StackWhole<{}>(sp, {o})", ti(t)),
            Place::Stack(o) => format!("::guest::StackBytes<{}>(sp, {o})", ti(t)),
            Place::CopyStack(o) => format!("::guest::StackWhole<const {}&>(sp, {o})", ti(&format!("std::remove_cvref_t<{t}>"))),
        });
    }
    if d.caller.is_some() {
        args.push(format!("::guest::Whole<{RETURN_ADDRESS}>(lr)"));
    }
    let callee = match d.method {
        Method::None => d.symbol.clone(),
        m => {
            // (qualified: the function the declaration names, an overload by the arguments' exact types, a virtual
            // one not through the object's table)
            let class = d.symbol.rsplit_once("::").map_or("", |c| c.0);
            format!("::guest::Whole<{}{class}*>(x0)->{}", if m == Method::Const { "const " } else { "" }, d.symbol)
        }
    };
    // (the statement that returns a value as the entry's result)
    let give = |value: &str, (r, sh): &(String, Shape)| {
        if sh.kind == Kind::Memory {
            // (a class the C++ ABI returns in memory: made there)
            format!("::guest::MakeObject<{}>(x8, {value});", ti(r))
        } else if d.indirect {
            format!("::guest::FillMemory<{}>(x8, {value});", ti(r))
        } else if sh.kind == Kind::Fp {
            format!("return ::guest::ToFraction<{}>({value});", ti(r))
        } else if sh.kind == Kind::Composite {
            // (a composite of 8 bytes or fewer: its bytes in x0; a replacement's of 16 or fewer: in x0 and x1)
            format!("return ::guest::ToWords<{}>({value});", ti(r))
        } else if r.contains('&') {
            // (a reference is returned as the address of what it names)
            format!("return ::guest::ToWhole(&{value});")
        } else {
            format!("return ::guest::ToWhole<{}>({value});", ti(r))
        }
    };
    if d.kind == "hook" {
        if let Some(r) = &d.hook_result {
            let _ = writeln!(s, "    engine::HookResult<{}> result;", r.0);
            args.push("result".into());
        }
        // (the label ends with the hook: the game's body after it is a tail call, whose results are the game's own)
        let _ = writeln!(s, "    const engine::PatchResult done = [&] {{\n        const ::guest::IssuerScope issuer(\"{}\");\n        return {callee}({});\n    }}();", d.label, args.join(", "));
        match &d.hook_result {
            Some(r) => {
                let _ = writeln!(s, "    if (done == engine::PatchResult::Replace) {{\n        {}", give("result.value", r));
                s.push_str(if entry_result(d) == "void" { "        return;\n    }\n" } else { "    }\n" });
            }
            None => s.push_str("    if (done == engine::PatchResult::Replace) return;\n"),
        }
        let _ = writeln!(s, "    [[clang::musttail]] return hos_orig_{:08x}(HOS_GUEST_ARGS);\n}}", d.address);
        return s;
    }
    if d.kind != "sdk" && !twin {
        let _ = writeln!(s, "    const ::guest::IssuerScope issuer(\"{}\");", d.label);
    }
    if let Some(o) = &d.original {
        // (a wrap: its last argument runs the game's body; the declared original must be the function's own)
        let ps: Vec<String> = d.object().into_iter().chain(d.params.iter().map(|p| p.0.clone())).collect();
        let r = d.result.as_ref().map_or("void", |r| r.0.as_str());
        let _ = writeln!(
            s,
            "    static_assert(std::is_same_v<{o}, {ORIGINAL}<{r}({})>>, \"{}: the original is {ORIGINAL}<R(Args...)> of the function's own result and parameters, its object first\");",
            ps.join(", "),
            d.label
        );
        args.push(format!("{o}(&hos_original_{:08x})", d.address));
    }
    let call = format!("{callee}({})", args.join(", "));
    let _ = writeln!(s, "    {}\n}}", d.result.as_ref().map_or(format!("{call};"), |r| give(&call, r)));
    if twin {
        let _ = writeln!(s, "// {}: the twin's entry: the game's body against the port at a sampled call", d.label);
        let _ = writeln!(s, "extern \"C\" HOS_GUEST_CC {r} {}(HOS_GUEST_PARAMS) {{", d.entry());
        let _ = writeln!(s, "    static ounce::TwinSite s_Site{{\"{}\", {}, {}}};", d.label, twin_result(d), d.stack);
        let _ = writeln!(s, "    ounce::twin::Registers registers = {{{{x0, x1, x2, x3, x4, x5, x6, x7, x8}}, {{v0, v1, v2, v3, v4, v5, v6, v7}}, sp, lr, {{}}}};");
        let _ = writeln!(s, "    ounce::Twin(s_Site, registers, reinterpret_cast<uint64_t>(&hos_orig_{0:08x}), reinterpret_cast<uint64_t>(&hos_port_{0:08x}));", d.address);
        s.push_str(&if r == "void" { "}\n".to_string() } else { format!("    return ::guest::detail::FromBytes<{r}>(registers.result);\n}}\n") });
    }
    s
}

/// The C++ type of a patch entry's result: what a guest function's callers find in x0, in x0 and x1, or in v0
fn entry_result(d: &Decl) -> &'static str {
    match d.game_result() {
        None => "void",
        Some(_) if d.indirect => "void",
        Some((_, sh)) => match sh.kind {
            Kind::Memory => "void",
            Kind::Fp | Kind::Hfa => "hos_v",
            Kind::Composite if sh.size > 8 => "::guest::WordPair",
            Kind::Composite | Kind::Int => "uint64_t",
        },
    }
}

/// The bodies' file; stubs: a body that stops the program instead (a build without the game: the libs tests)
/// twin: a twin build's (docs/twin.md), whose replace entries run the game's body too
pub fn cpp(decls: &[Decl], stubs: bool, twin: bool) -> String {
    let mut heads: Vec<String> = decls.iter().map(|d| d.file.display().to_string()).collect();
    heads.sort();
    heads.dedup();
    if stubs {
        // (the libs tests: each declaration's body stops the program; the patches are libs' own functions)
        let mut s = String::from("// Written by ounce tool boundary --stubs (ounce/builder/src/boundary.rs): the libs tests have no game, so a call of\n// it stops them. Do not edit\n#include <bit>\n#include <cstdint>\n#include <cstdio>\n#include <cstdlib>\n#include <type_traits>\n\n");
        for h in &heads {
            let _ = writeln!(s, "#include \"{h}\"");
        }
        let mut sorted: Vec<&Decl> = decls.iter().filter(|d| !d.is_patch()).collect();
        sorted.sort_by(|a, b| (&a.symbol, &a.at).cmp(&(&b.symbol, &b.at)));
        for d in sorted {
            s.push('\n');
            s.push_str(&if d.kind == "answer" { answer(d) } else { stub(d) });
        }
        return s;
    }
    // (the lifted functions the calls run, and the game's own bodies of the hooked ones)
    let mut fns: Vec<String> = decls.iter().filter(|d| d.kind == "guest_call").map(|d| format!("void f_{:08x}()", d.address)).collect();
    fns.extend(decls.iter().filter_map(|d| d.virt.as_ref()?.default.as_ref().map(|x| format!("void f_{:08x}()", x.1))));
    fns.extend(decls.iter().filter(|d| d.kind == "wrap" || (twin && d.kind == "replace")).map(|d| format!("void hos_orig_{:08x}()", d.address)));
    // (a hook tail-calls the game's body, which its own type must equal)
    fns.extend(decls.iter().filter(|d| d.kind == "hook").map(|d| format!("HOS_GUEST_CC {} hos_orig_{:08x}(HOS_GUEST_PARAMS)", entry_result(d), d.address)));
    fns.sort();
    fns.dedup();
    let mut s = String::from(
        "// Written by ounce tool boundary (ounce/builder/src/boundary.rs) from the GUEST_CALL, GUEST_REPLACE, GUEST_HOOK and\n// GUEST_WRAP declarations: do not edit\n#include \"guest/guest_BoundaryCode.h\"\n\n#include <type_traits>\n\n",
    );
    if twin {
        s.push_str("// (a twin build's: docs/twin.md)\n#include \"ounce/ounce_Twin.h\"\n\n");
    }
    for h in &heads {
        let _ = writeln!(s, "#include \"{h}\"");
    }
    s.push('\n');
    for f in &fns {
        let _ = writeln!(s, "extern \"C\" {f};");
    }
    let mut sorted: Vec<&Decl> = decls.iter().collect();
    sorted.sort_by(|a, b| (a.is_patch(), &a.symbol, &a.at, a.address).cmp(&(b.is_patch(), &b.symbol, &b.at, b.address)));
    for d in sorted {
        s.push('\n');
        s.push_str(&match d.kind.as_str() {
            "svc" => svc_entry(d),
            "answer" => answer(d),
            _ if d.is_patch() => patch_entry(d, twin),
            _ => body(d),
        });
    }
    s
}

/// The inventory's header line
pub const INVENTORY_HEADER: &str = "kind\tlabel\taddress\tresult\tregisters\tstack\tsymbol\tsignature\tdeclared";

pub fn inventory(decls: &[Decl]) -> String {
    // (a virtual function: a row a vtable of its class, labelled <vtable>+0x<slot> at the vtable's address, and its
    // default's, which the body compares the slot with)
    let mut rows: Vec<(String, String, u64, &Decl)> = Vec::new();
    for d in decls {
        match &d.virt {
            None if d.code.is_some() => {
                // (a call through a code pointer: each known target, checked as a call; none, one row of no label)
                let ts = d.code.as_ref().unwrap();
                if ts.is_empty() {
                    rows.push(("code".into(), "-".into(), 0, d));
                }
                for (l, a) in ts {
                    rows.push(("code".into(), l.clone(), *a, d));
                }
            }
            None => rows.push((d.kind.clone(), d.row_label(), d.address, d)),
            Some(v) if d.kind == "guest_virtual_is" => {
                // (the function the slot is compared with: in a vtable of the class, and named)
                let (l, a, _) = v.default.as_ref().unwrap();
                for (c, x) in &v.classes {
                    rows.push(("virtual_is".into(), format!("{c}+{:#x}={l}", v.slot), *x, d));
                }
                rows.push(("name".into(), l.clone(), *a, d));
            }
            Some(v) => {
                // (a class of GUEST_CLASS(): one row of no vtable, -+0x<slot>, which nothing checks)
                if v.classes.is_empty() {
                    rows.push(("virtual".into(), format!("-+{:#x}", v.slot), 0, d));
                }
                for (l, a) in &v.classes {
                    rows.push(("virtual".into(), format!("{l}+{:#x}", v.slot), *a, d));
                }
                if let Some((l, a, _)) = &v.default {
                    rows.push(("virtual_default".into(), l.clone(), *a, d));
                }
            }
        }
    }
    rows.sort_by(|a, b| (&a.1, &a.3.symbol, &a.0, a.2).cmp(&(&b.1, &b.3.symbol, &b.0, b.2)));
    let mut s = format!("# The boundary between libs and the game, written by ounce tool boundary from the declarations (docs/boundary.md): do not edit\n{INVENTORY_HEADER}\n");
    for (kind, label, address, d) in rows {
        let mut regs = d.registers();
        if d.caller.is_some() && kind != "sdk" {
            regs.push("x30".into());   // (an SDK function's entry reads it in any case)
        }
        let _ = writeln!(
            s,
            "{}\t{}\t0x{:08x}\t{}{}\t{}\t{}\t{}\t{}\t{}",
            kind,
            label,
            address,
            // (a supervisor call's results: x0 up)
            match &d.svc {
                Some(s) if !s.outs.is_empty() => format!("x0_x{}", s.outs.len()),
                _ => d.result_regs.clone(),
            },
            if d.indirect { " x8" } else { "" },
            if regs.is_empty() { "-".into() } else { regs.join(",") },
            d.stack,
            d.symbol,
            d.signature(),
            d.at
        );
    }
    s
}

// ---- the scan

/// a shell command line's words (meson's compile_commands.json "command": quoting as POSIX sh)
fn shell_words(s: &str) -> Vec<String> {
    let (mut out, mut cur, mut any) = (Vec::new(), String::new(), false);
    let mut it = s.chars();
    while let Some(c) = it.next() {
        match c {
            '\'' => {
                any = true;
                for c in it.by_ref() {
                    if c == '\'' {
                        break;
                    }
                    cur.push(c);
                }
            }
            '"' => {
                any = true;
                while let Some(c) = it.next() {
                    match c {
                        '"' => break,
                        '\\' => cur.extend(it.next()),
                        c => cur.push(c),
                    }
                }
            }
            '\\' => {
                any = true;
                cur.extend(it.next());
            }
            c if c.is_whitespace() => {
                if any || !cur.is_empty() {
                    out.push(std::mem::take(&mut cur));
                }
                any = false;
            }
            c => cur.push(c),
        }
    }
    if any || !cur.is_empty() {
        out.push(cur);
    }
    out
}

/// The flags the build compiles source with (compile_commands.json), paths made absolute; without the input, the
/// output and the dependency file
pub fn compile_args(compdb: &Path, source: &Path) -> Result<Vec<String>, String> {
    let text = std::fs::read_to_string(compdb).map_err(|e| format!("{}: {e}", compdb.display()))?;
    let v: serde_json::Value = serde_json::from_str(&text).map_err(|e| format!("{}: {e}", compdb.display()))?;
    let want = source.canonicalize().map_err(|e| format!("{}: {e}", source.display()))?;
    for e in v.as_array().into_iter().flatten() {
        if entry_file(e).canonicalize().ok().as_deref() == Some(want.as_path()) {
            return Ok(entry_args(e, &want));
        }
    }
    Err(format!("{}: no entry for {}", compdb.display(), source.display()))
}

/// A compile database entry's source
fn entry_file(e: &serde_json::Value) -> PathBuf {
    PathBuf::from(e["directory"].as_str().unwrap_or(".")).join(e["file"].as_str().unwrap_or(""))
}

/// A compile database entry's flags, without its output, its depfile and its source (`want`, canonical), paths absolute
fn entry_args(e: &serde_json::Value, want: &Path) -> Vec<String> {
    let dir = PathBuf::from(e["directory"].as_str().unwrap_or("."));
    let args: Vec<String> = match e["arguments"].as_array() {
        Some(a) => a.iter().filter_map(|x| x.as_str().map(String::from)).collect(),
        None => shell_words(e["command"].as_str().unwrap_or("")),
    };
    let abs = |p: &str| dir.join(p).to_string_lossy().into_owned();
    let mut out = Vec::new();
    let mut it = args.into_iter().skip(1);
    while let Some(a) = it.next() {
        match a.as_str() {
            "-o" | "-MQ" | "-MF" | "-MT" => {
                it.next();
            }
            "-c" | "-MD" | "-MMD" => {}
            "-I" | "-isystem" => {
                let p = it.next().unwrap_or_default();
                out.extend([a.clone(), abs(&p)]);
            }
            // (a file of the build's, or a header on the search path)
            "-include" => {
                let p = it.next().unwrap_or_default();
                out.extend([a.clone(), if dir.join(&p).is_file() { abs(&p) } else { p }]);
            }
            a if a.starts_with("-fdiagnostics-color") => {}
            a if a.starts_with("-I") => out.push(format!("-I{}", abs(&a[2..]))),
            a if a.starts_with("-isystem") => out.push(format!("-isystem{}", abs(&a["-isystem".len()..]))),
            a if dir.join(a).canonicalize().ok().as_deref() == Some(want) => {}
            a => out.push(a.to_string()),
        }
    }
    out
}

/// what one source's parse may take (the memory gate)
const NEED_PARSE_MB: u64 = 400;

/// The C++ virtual calls of the sources under `folders` (relative to `root`) that the compile database compiles, each
/// parsed once in this process (src/boundary_shim.cpp, VirtualCalls), on every core: rows of file (relative to the
/// root), line, the object's class and the function (lint/virtuals.rs)
pub fn virtual_calls(compdb: &Path, root: &Path, folders: &[&str], resource_dir: &Path) -> Result<Vec<String>, String> {
    let text = std::fs::read_to_string(compdb).map_err(|e| format!("{}: {e}", compdb.display()))?;
    let v: serde_json::Value = serde_json::from_str(&text).map_err(|e| format!("{}: {e}", compdb.display()))?;
    let root = root.canonicalize().map_err(|e| format!("{}: {e}", root.display()))?;
    let dirs: Vec<PathBuf> = folders.iter().map(|f| root.join(f)).collect();
    let mut units: Vec<(PathBuf, Vec<String>)> = Vec::new();
    for e in v.as_array().into_iter().flatten() {
        let Ok(f) = entry_file(e).canonicalize() else { continue };
        if f.extension().is_none_or(|x| x != "cpp") || !dirs.iter().any(|d| f.starts_with(d)) || units.iter().any(|u| u.0 == f) {
            continue;
        }
        let args = entry_args(e, &f);
        units.push((f, args));
    }
    // (the game's patches are the builder's to compile, host.rs: they read libs as this file does)
    if let Some(flags) = units.iter().find(|u| u.0.ends_with("libs/src/engine/engine_System.cpp")).map(|u| u.1.clone()) {
        let patches = dirs.iter().flat_map(|d| crate::lint::walk(d, &["cpp"])).filter(|p| !p.starts_with(root.join("libs"))).map(|p| (p, flags.clone()));
        units.extend(patches.collect::<Vec<_>>());
    }
    let prefix = format!("{}/", root.display());
    let next = std::sync::atomic::AtomicUsize::new(0);
    let threads = std::thread::available_parallelism().map_or(4, |n| n.get());
    let gate = crate::gate::Gate::new();
    let results: Vec<Result<Vec<String>, String>> = std::thread::scope(|s| {
        let hs: Vec<_> = (0..threads)
            .map(|_| {
                s.spawn(|| {
                    let mut rows = Vec::new();
                    loop {
                        let i = next.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
                        let Some((f, flags)) = units.get(i) else { return Ok(rows) };
                        let mut a: Vec<String> = vec!["clang".into(), "-fsyntax-only".into(), "-xc++".into(), "-Wno-everything".into(), "-resource-dir".into(), resource_dir.display().to_string()];
                        a.extend(flags.iter().cloned());
                        a.push(f.display().to_string());
                        let c: Vec<CString> = a.iter().map(|s| CString::new(s.as_str()).unwrap()).collect();
                        let argv: Vec<*const c_char> = c.iter().map(|s| s.as_ptr()).collect();
                        let r = CString::new(prefix.as_str()).unwrap();
                        let mut err = std::ptr::null_mut();
                        let _lease = gate.enter(NEED_PARSE_MB);
                        let p = unsafe { hk_virtual_calls_scan(argv.as_ptr(), argv.len() as c_int, r.as_ptr(), &mut err) };
                        if p.is_null() {
                            let e = unsafe { CStr::from_ptr(err) }.to_string_lossy().into_owned();
                            unsafe { hk_free(err as *mut c_void) };
                            return Err(format!("{}: {e}", f.display()));
                        }
                        rows.extend(unsafe { CStr::from_ptr(p) }.to_string_lossy().lines().map(String::from));
                        unsafe { hk_free(p as *mut c_void) };
                    }
                })
            })
            .collect();
        hs.into_iter().map(|h| h.join().unwrap_or_else(|_| Err("a parse panicked".into()))).collect()
    });
    let mut rows = Vec::new();
    for r in results {
        rows.extend(r?);
    }
    rows.sort();
    rows.dedup();
    Ok(rows)
}

/// The headers under the folders that hold an annotation (by their text: any of the macros), but the macros' own, each with
/// its shard: the folder below the scanned one that holds it (libs/include/gsys/... is gsys), or the scanned folder's
/// name
fn annotated_headers(dirs: &[PathBuf]) -> Vec<(String, PathBuf)> {
    fn walk(d: &Path, out: &mut Vec<PathBuf>) {
        let Ok(rd) = std::fs::read_dir(d) else { return };
        let mut es: Vec<PathBuf> = rd.filter_map(|e| e.ok().map(|e| e.path())).collect();
        es.sort();
        for p in es {
            if p.is_dir() {
                walk(&p, out);
            } else if matches!(p.extension().and_then(|e| e.to_str()), Some("h" | "hpp"))
                && p.file_name().is_some_and(|n| n != "engine_Boundary.h")
                && std::fs::read_to_string(&p).is_ok_and(|t| ["GUEST_CALL(", "GUEST_REPLACE(", "GUEST_HOOK(", "GUEST_WRAP(", "GUEST_VIRTUAL(", "GUEST_VIRTUAL_DEFAULT(", "GUEST_VIRTUAL_IS(", "GUEST_CODE(", "GUEST_REPLACE_SDK(", "GUEST_ANSWER_SDK(", "GUEST_SVC("].iter().any(|a| t.contains(a)))
            {
                out.push(p);
            }
        }
    }
    let mut out = Vec::new();
    for d in dirs {
        let mut found = Vec::new();
        walk(d, &mut found);
        for p in found {
            let rel = p.strip_prefix(d).unwrap_or(&p);
            let shard = match rel.components().count() {
                1 => d.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default(),
                _ => rel.components().next().unwrap().as_os_str().to_string_lossy().into_owned(),
            };
            out.push((shard, p));
        }
    }
    out
}

/// clang's parse of the headers, in this process: the scan's lines
fn scan(args: &[String]) -> Result<String, String> {
    let a: Vec<CString> = std::iter::once("clang").chain(args.iter().map(String::as_str)).map(|s| CString::new(s).unwrap()).collect();
    let argv: Vec<*const c_char> = a.iter().map(|s| s.as_ptr()).collect();
    let mut err = std::ptr::null_mut();
    let p = unsafe { hk_boundary_scan(argv.as_ptr(), argv.len() as c_int, &mut err) };
    if p.is_null() {
        let e = unsafe { CStr::from_ptr(err) }.to_string_lossy().into_owned();
        unsafe { hk_free(err as *mut c_void) };
        return Err(e);
    }
    let s = unsafe { CStr::from_ptr(p) }.to_string_lossy().into_owned();
    unsafe { hk_free(p as *mut c_void) };
    Ok(s)
}

fn write_if_changed(p: &Path, text: &str) -> Result<(), String> {
    if std::fs::read_to_string(p).is_ok_and(|t| t == text) {
        return Ok(());
    }
    if let Some(d) = p.parent() {
        std::fs::create_dir_all(d).map_err(|e| format!("{}: {e}", d.display()))?;
    }
    let tmp = p.with_extension(format!("tmp{}", std::process::id()));
    std::fs::write(&tmp, text).map_err(|e| format!("{}: {e}", tmp.display()))?;
    std::fs::rename(&tmp, p).map_err(|e| format!("{}: {e}", p.display()))
}

pub const USAGE: &str = "tool boundary --compdb <compile_commands.json> --flags-of <source> --scan <dir>... --shards <name,...> --out-dir <dir> [--labels <labels.txt>] [--vtables <vtables.txt>] [--inventory <out.tsv>] [--depfile <out.d>] [--root <checkout>] [--stubs | --twin]";

/// `ounce tool boundary ...`: the headers are parsed a shard at a time (a translation unit each, as the bodies are
/// compiled), the bodies of shard <name> written to
/// <out-dir>/guest_calls_<name>.cpp (--twin: guest_calls_twin_<name>.cpp, a twin build's, docs/twin.md)
pub fn command(args: &[String], resource_dir: &Path) -> Result<(), String> {
    let (mut compdb, mut flags_of, mut scans, mut labels, mut out_dir, mut inv, mut depfile) = (None, None, Vec::new(), None, None, None, None);
    let mut vtables: Option<PathBuf> = None;
    let (mut stubs, mut twin) = (false, false);
    let (mut shards, mut root) = (Vec::<String>::new(), PathBuf::from("."));
    let mut it = args.iter();
    while let Some(a) = it.next() {
        let mut val = || it.next().map(PathBuf::from).ok_or_else(|| format!("{a} wants a value ({USAGE})"));
        match a.as_str() {
            "--compdb" => compdb = Some(val()?),
            "--flags-of" => flags_of = Some(val()?),
            "--scan" => scans.push(val()?),
            "--labels" => labels = Some(val()?),
            "--vtables" => vtables = Some(val()?),
            "--out-dir" => out_dir = Some(val()?),
            "--shards" => shards = val()?.to_string_lossy().split(',').filter(|s| !s.is_empty()).map(String::from).collect(),
            "--inventory" => inv = Some(val()?),
            "--depfile" => depfile = Some(val()?),
            "--root" => root = val()?,
            "--stubs" => stubs = true,
            "--twin" => twin = true,
            _ => return Err(format!("boundary: what is {a}? ({USAGE})")),
        }
    }
    let (Some(compdb), Some(flags_of), Some(out_dir)) = (compdb, flags_of, out_dir) else { return Err(USAGE.into()) };
    // (a twin build's files beside the normal build's: docs/twin.md)
    let prefix = if twin { "guest_calls_twin_" } else { "guest_calls_" };
    let root = root.canonicalize().map_err(|e| format!("{}: {e}", root.display()))?;
    let flags = compile_args(&compdb, &flags_of)?;
    let headers = annotated_headers(&scans);
    if let Some((s, h)) = headers.iter().find(|(s, _)| !shards.contains(s)) {
        return Err(format!("boundary: {} declares a GUEST_CALL or a patch in {s}, which is no shard of the build's (--shards {}): add it to the build's list", shown(h, &root), shards.join(",")));
    }
    let mut decls: Vec<Decl> = Vec::new();
    let mut deps_text = String::new();
    for shard in &shards {
        let unit = out_dir.join(format!("{prefix}{shard}.scan.cpp"));
        let deps = out_dir.join(format!("{prefix}{shard}.scan.d"));
        let mut text = String::new();
        for (_, h) in headers.iter().filter(|(s, _)| s == shard) {
            let _ = writeln!(text, "#include \"{}\"", h.canonicalize().unwrap_or(h.clone()).display());
        }
        write_if_changed(&unit, &text)?;
        let mut a: Vec<String> = vec!["-fsyntax-only".into(), "-xc++".into(), "-Wno-everything".into(), "-resource-dir".into(), resource_dir.display().to_string()];
        a.extend(flags.iter().cloned());
        a.extend(["-MD".into(), "-MF".into(), deps.display().to_string(), "-MT".into(), "x".into()]);
        a.push(unit.display().to_string());
        let lines = scan(&a).map_err(|e| format!("boundary: the shard {shard}: {e}"))?;
        let mut ds = parse_scan(&lines, &root).map_err(|e| format!("boundary:\n  {e}"))?;
        // (a shard's own headers' declarations: a header of another folder it includes is that folder's)
        let own: Vec<PathBuf> = headers.iter().filter(|(s, _)| s == shard).map(|(_, h)| h.canonicalize().unwrap_or(h.clone())).collect();
        ds.retain(|d| {
            let f = if d.file.is_absolute() { d.file.clone() } else { root.join(&d.file) };
            own.contains(&f.canonicalize().unwrap_or(f))
        });
        // (each shard's bodies in its own file: one function's body once)
        if let Some(d) = ds.iter().find(|d| decls.iter().any(|o| o.symbol == d.symbol && o.signature() == d.signature())) {
            return Err(format!("boundary: {} ({}) is declared in two shards", d.symbol, d.at));
        }
        decls.extend(ds.into_iter().map(|d| Decl { shard: shard.clone(), ..d }));
        let t = std::fs::read_to_string(&deps).unwrap_or_default();
        deps_text.push_str(t.split_once(':').map_or("", |x| x.1).replace("\\\n", " ").trim());
        deps_text.push(' ');
    }
    let table = labels.as_deref().map(labels::read).transpose()?;
    let vtable_table = vtables.as_deref().map(labels::read).transpose()?;
    let all = resolve(decls, table.as_deref(), vtable_table.as_deref()).map_err(|e| format!("boundary:\n  {e}"))?;
    // (written every run: an output older than a header it read would be run again each build)
    let mut first = None;
    for shard in &shards {
        let mine: Vec<Decl> = all.iter().filter(|d| &d.shard == shard).cloned().collect();
        let p = out_dir.join(format!("{prefix}{shard}.cpp"));
        std::fs::write(&p, cpp(&mine, stubs, twin)).map_err(|e| format!("{}: {e}", p.display()))?;
        first.get_or_insert(p);
    }
    // (the inventory too: an output of the step, which ounce build copies where the lift reads it, tables.rs)
    if let Some(p) = &inv {
        std::fs::write(p, inventory(&all)).map_err(|e| format!("{}: {e}", p.display()))?;
    }
    if let (Some(d), Some(first)) = (&depfile, &first) {
        // (the headers the parses read; the folders scanned (a header added to one), the labels and this program)
        fn dirs(d: &Path, out: &mut Vec<PathBuf>) {
            out.push(d.to_path_buf());
            if let Ok(rd) = std::fs::read_dir(d) {
                for e in rd.flatten() {
                    if e.path().is_dir() {
                        dirs(&e.path(), out);
                    }
                }
            }
        }
        let mut files: Vec<String> = deps_text.split_whitespace().filter(|f| !f.ends_with(".scan.cpp")).map(String::from).collect();
        let mut extra: Vec<PathBuf> = Vec::new();
        for s in &scans {
            dirs(s, &mut extra);
        }
        extra.extend(labels.iter().cloned());
        extra.extend(vtables.iter().cloned());
        extra.extend(std::env::current_exe().ok());
        files.extend(extra.iter().map(|e| e.display().to_string().replace(' ', "\\ ")));
        files.sort();
        files.dedup();
        std::fs::write(d, format!("{}: {}\n", first.display(), files.join(" \\\n  "))).map_err(|e| format!("{}: {e}", d.display()))?;
    }
    println!("boundary: {} declarations in {} headers, {} shards", all.len(), headers.len(), shards.len());
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    fn regs(params: &[Shape], method: Method, result: Option<Shape>) -> (Vec<String>, String, u32) {
        let d = Decl::new("guest_call", "t", "t", String::new(), PathBuf::new(), method, params.iter().map(|s| (String::new(), *s)).collect(), result.map(|s| (String::new(), s)));
        let mut r = d.result_regs.clone();
        if d.indirect {
            r.push_str(" x8");
        }
        (d.registers(), r, d.stack)
    }

    #[test]
    fn whole_numbers_and_fractions_count_apart() {
        let (r, res, st) = regs(&[Shape::int(8), Shape::fp(4), Shape::int(4), Shape::fp(8), Shape::int(1)], Method::None, Some(Shape::int(4)));
        assert_eq!(r, ["x0", "s0", "w1", "d1", "w2"]);
        assert_eq!((res.as_str(), st), ("w0", 0));
        // (a member function: the object in x0)
        let (r, res, _) = regs(&[Shape::fp(4), Shape::fp(4)], Method::Const, Some(Shape::fp(4)));
        assert_eq!(r, ["x0", "s0", "s1"]);
        assert_eq!(res, "s0");
    }

    #[test]
    fn homogeneous_aggregates_take_consecutive_registers() {
        // (a 3-float vector in s0-s2, a float in s3, 4 doubles in d4-d7; the float after them on the stack)
        let (r, res, st) = regs(&[Shape::hfa(4, 3), Shape::fp(4), Shape::hfa(8, 4), Shape::fp(4)], Method::None, Some(Shape::hfa(4, 3)));
        assert_eq!(r, ["s0", "s1", "s2", "s3", "d4", "d5", "d6", "d7"]);
        assert_eq!((res.as_str(), st), ("s0_s2", 16));
        let (p, st) = place_arguments(&[Shape::hfa(4, 4), Shape::hfa(4, 4), Shape::fp(4)]);
        assert_eq!(p, [Place::Hfa(0, 4), Place::Hfa(4, 4), Place::Stack(0)]);
        assert_eq!(st, 16);
        // (C.3: once an aggregate went to the stack, no later floating-point argument takes a register)
        let (p, _) = place_arguments(&[Shape::hfa(4, 3), Shape::hfa(4, 3), Shape::hfa(4, 3), Shape::fp(4)]);
        assert_eq!(p, [Place::Hfa(0, 3), Place::Hfa(3, 3), Place::Stack(0), Place::Stack(16)]);
        assert_eq!(result_registers(Some(&Shape::hfa(8, 4))).0, "d0_d3");
    }

    #[test]
    fn large_composites_go_by_reference_and_return_through_x8() {
        // (24 bytes: a copy's address in x1; a 16-byte one in two registers, a 12-byte one rounds up to two)
        let (r, res, _) = regs(&[Shape::int(8), Shape::composite(24, 8), Shape::composite(16, 8), Shape::composite(12, 4)], Method::None, Some(Shape::composite(32, 8)));
        assert_eq!(r, ["x0", "x1", "x2", "x3", "x4", "x5", "x8"]);
        assert_eq!(res, "none x8");
        assert_eq!(result_registers(Some(&Shape::composite(16, 8))).0, "x0_x1");
        assert_eq!(result_registers(Some(&Shape::composite(8, 4))).0, "x0");
        // (a quad-word aligned one starts at an even register)
        let (p, _) = place_arguments(&[Shape::int(8), Shape::composite(16, 16)]);
        assert_eq!(p, [Place::X(0), Place::Words(2, 2)]);
    }

    #[test]
    fn arguments_past_the_registers_go_on_the_stack() {
        let mut ps = vec![Shape::int(8); 8];
        ps.extend([Shape::int(4), Shape::fp(8), Shape::composite(12, 4), Shape::composite(16, 16), Shape::composite(40, 8)]);
        let (p, st) = place_arguments(&ps);
        assert_eq!(&p[8..], [Place::Stack(0), Place::V(0), Place::Stack(8), Place::Stack(32), Place::CopyStack(48)]);
        assert_eq!(st, 64);
        // (a composite that does not fit the registers left takes none, and none after it does)
        let mut ps = vec![Shape::int(8); 7];
        ps.extend([Shape::composite(16, 8), Shape::int(8)]);
        let (p, _) = place_arguments(&ps);
        assert_eq!(&p[7..], [Place::Stack(0), Place::Stack(16)]);
        let mut fs = vec![Shape::fp(4); 9];
        fs.push(Shape::fp(8));
        let (p, st) = place_arguments(&fs);
        assert_eq!(&p[8..], [Place::Stack(0), Place::Stack(8)]);
        assert_eq!(st, 16);
    }

    #[test]
    fn scan_lines_and_labels() {
        let root = Path::new("/r");
        let text = "decl\thookshot.guest_call:\tgsys::Get\t/r/libs/include/a.h\t12\tconst\t0\t0\t0\nparam\tfloat\tfp\t4\t4\t0\t0\nparam\tagl::DrawHolder &\tint\t8\t8\t0\t0\nresult\tbool\tint\t1\t1\t0\t0\n";
        let d = parse_scan(text, root).unwrap();
        assert_eq!(d[0].at, "libs/include/a.h:12");
        assert_eq!(d[0].registers(), ["x0", "s0", "x1"]);
        assert_eq!(d[0].signature(), "bool(float, agl::DrawHolder &) const");
        let labels = labels::parse("# x\n80001000 gsys::Get  # note\n").unwrap();
        let d = resolve(d, Some(&labels), None).unwrap();
        assert_eq!(d[0].address, 0x8000_1000);
        assert!(inventory(&d).contains("guest_call\tgsys::Get\t0x80001000\tw0\tx0,s0,x1\t0\tgsys::Get\tbool(float, agl::DrawHolder &) const\tlibs/include/a.h:12"));
        let b = body(&d[0]);
        assert!(b.contains("auto gsys::Get(std::type_identity_t<float> a0, std::type_identity_t<agl::DrawHolder &> a1) const -> std::type_identity_t<bool> {"), "{b}");
        assert!(b.contains("const ::guest::CallScope call(\"gsys::Get\", reinterpret_cast<uint64_t>(&f_80001000), 0);\n    return ::guest::Whole<std::type_identity_t<bool>>(::guest::Entry<uint64_t>(reinterpret_cast<uint64_t>(&f_80001000))(::guest::ToWhole(this), ::guest::ToWhole(&a1), 0, 0, 0, 0, 0, 0, 0, call.GetSp(), 0, ::guest::ToFraction(a0), {}, {}, {}, {}, {}, {}, {}));"), "{b}");
        let e = parse_scan(&text.replace("const\t0", "virtual\t0"), root).unwrap_err();
        assert!(e.contains("a virtual function"), "{e}");
        let e = parse_scan(&text.replace("param\tfloat\tfp\t4\t4\t0\t0", "param\tlong double\trefused\tits size differs"), root).unwrap_err();
        assert!(e.contains("parameter 1: its size differs"), "{e}");
        assert_eq!(shell_words("clang++ -I'a b' \"-DX=\\\"y\\\"\" -c f.cpp"), ["clang++", "-Ia b", "-DX=\"y\"", "-c", "f.cpp"]);
    }

    #[test]
    fn a_function_is_its_declarations_name() {
        let root = Path::new("/r");
        let decl = |kind: &str, name: &str, param: &str| format!("decl\thookshot.{kind}:\t{name}\t/r/libs/include/a.h\t12\tconst\t0\t0\t0\nparam\t{param}\tint\t4\t4\t0\t0\nresult\tvoid\tvoid\t0\t0\t0\t0\n");
        let run = |decls: &str, file: &str| resolve(parse_scan(decls, root).unwrap(), Some(&labels::parse(file).unwrap()), None);
        let found = |decls: &str, file: &str| run(decls, file).unwrap().iter().map(|d| (d.label.clone(), d.address)).collect::<Vec<_>>();
        let one = decl("guest_call", "a::B::Get", "int");
        assert_eq!(found(&one, "80001000 a::B::Get\n80002000 other\n"), [("a::B::Get".to_string(), 0x80001000)]);
        // (no line has it)
        assert_eq!(run(&one, "80001000 a_get").unwrap_err(), "libs/include/a.h:12: a::B::Get: no a::B::Get in the label file");
        // (overloads: each by its parameters, never by the name alone)
        let two = one.clone() + &decl("guest_call", "a::B::Get", "unsigned int");
        assert_eq!(found(&two, "80001000 a::B::Get(unsigned int) const\n80002000 a::B::Get(int) const\n").iter().map(|x| x.1).collect::<Vec<_>>(), [0x80002000, 0x80001000]);
        let e = run(&two, "80001000 a::B::Get").unwrap_err();
        assert!(e.contains("a::B::Get in the label file is one of 2 declarations: name the function a::B::Get(int) const there"), "{e}");
        assert!(run(&two, "80001000 a::B::Get(int) const").unwrap_err().contains("no a::B::Get(unsigned int) const in the label file"));
        // (one function in the place of several: a replacement only)
        let several = "80001000 a::B::Get\n80002000 a::B::Get\n";
        assert_eq!(found(&decl("replace", "a::B::Get", "int"), several).len(), 2);
        assert!(run(&one, several).unwrap_err().contains("a::B::Get is at 2 addresses in the label file: only a GUEST_REPLACE takes the place of several"));
        // (one declaration of two kinds, a name nothing declares)
        assert!(run(&(one.clone() + &decl("replace", "a::B::Get", "int")), "80001000 a::B::Get").unwrap_err().contains("is a guest_call and a replace (libs/include/a.h:12): one declaration a function"));
        assert!(run(&one, "80001000 a::B::Get\n80002000 a::B::Gone").unwrap_err().contains("a::B::Gone (f_80002000): a name of the label file that no declaration has"));
    }

    #[test]
    fn virtual_functions_by_their_slots() {
        let root = Path::new("/r");
        let text = "decl\thookshot.guest_virtual:0x100\tgsys::Owner::GetModel\t/r/libs/include/a.h\t7\tconst\t0\t0\t0\nclass\tvt_owner, vt_other\nparam\tint\tint\t4\t4\t0\t0\nresult\tconst gsys::Model *\tint\t8\t8\t0\t0\n";
        let d = parse_scan(text, root).unwrap();
        assert_eq!(d[0].registers(), ["x0", "w1"]);
        let vt = labels::parse("84c81020 vt_owner\n84c81100 vt_other\n").unwrap();
        let d = resolve(d, None, Some(&vt)).unwrap();
        let b = body(&d[0]);
        assert!(b.starts_with("// slot 0x100 of vt_owner, vt_other: x0, w1 -> x0"), "{b}");
        assert!(b.contains("const uint64_t code = ::guest::VirtualCode(this, 0x100);\n    const ::guest::CallScope call(\"gsys::Owner::GetModel\", code, 0);"), "{b}");
        assert!(b.contains("return ::guest::Whole<std::type_identity_t<const gsys::Model *>>(::guest::Entry<uint64_t>(code)(::guest::ToWhole(this), ::guest::ToWhole(a0), 0,"), "{b}");
        let inv = inventory(&d);
        assert!(inv.contains("virtual\tvt_owner+0x100\t0x84c81020\tx0\tx0,w1\t0\tgsys::Owner::GetModel\tconst gsys::Model *(int) const\tlibs/include/a.h:7"), "{inv}");
        assert!(inv.contains("virtual\tvt_other+0x100\t0x84c81100\t"), "{inv}");
        // (devirtualized: libs' port when the slot holds the game's default)
        let dt = text.replace("guest_virtual:0x100", "guest_virtual:0x100:GetOwnModel");
        let own = labels::parse("80713fc0 gsys::Owner::GetOwnModel\n").unwrap();
        assert_eq!(resolve(parse_scan(&dt, root).unwrap(), None, None).unwrap()[0].virt.as_ref().unwrap().default.as_ref().unwrap().0, "gsys::Owner::GetOwnModel");
        let d = resolve(parse_scan(&dt, root).unwrap(), Some(&own), Some(&vt)).unwrap();
        assert!(body(&d[0]).contains("if (code == reinterpret_cast<uint64_t>(&f_80713fc0)) return this->GetOwnModel(a0);"));
        assert!(inventory(&d).contains("virtual_default\tgsys::Owner::GetOwnModel\t0x80713fc0\tx0\tx0,w1\t"));
        assert!(cpp(&d, false, false).contains("extern \"C\" void f_80713fc0();"));
        assert!(!cpp(&d, false, false).contains("f_0x100"));
        let st = cpp(&d, true, false);
        assert!(st.contains("[[gnu::weak]] auto gsys::Owner::GetModel(std::type_identity_t<int> a0) const -> std::type_identity_t<const gsys::Model *> {\n    std::fprintf(stderr, \"a call of the game's code: %s\\n\", \"gsys::Owner::GetModel\");\n    std::abort();"), "{st}");
        // (what a virtual function cannot be)
        let err = |t: &str| parse_scan(t, root).unwrap_err();
        assert!(err(&text.replace("class\tvt_owner, vt_other", "class\t-")).contains("without GUEST_CLASS"));
        assert!(err(&text.replace("0x100", "0x104")).contains("a multiple of 8"));
        assert!(err(&text.replace("\tconst\t", "\tvirtualconst\t")).contains("not static or C++ virtual"));
        assert!(err(&text.replace("\tconst\t", "\t-\t")).contains("not static or C++ virtual"));
        assert!(resolve(parse_scan(&dt, root).unwrap(), Some(&[]), Some(&vt)).unwrap_err().contains("no gsys::Owner::GetOwnModel in the label file"));
        assert!(resolve(parse_scan(text, root).unwrap(), None, Some(&vt[..1])).unwrap_err().contains("no vt_other in the vtable file"));
        // (GUEST_CLASS(): a class of no known vtable, its slot called as any other's, one row that nothing checks)
        let open = text.replace("class\tvt_owner, vt_other", "class\t");
        let d = parse_scan(&open, root).unwrap();
        let d = resolve(d, None, Some(&vt)).unwrap();
        let b = body(&d[0]);
        assert!(b.starts_with("// slot 0x100 of a class of no known vtable (GUEST_CLASS(), unchecked): x0, w1 -> x0"), "{b}");
        assert!(b.contains("const uint64_t code = ::guest::VirtualCode(this, 0x100);") && b.contains("::guest::Entry<uint64_t>(code)("), "{b}");
        let inv = inventory(&d);
        assert!(inv.contains("virtual\t-+0x100\t0x00000000\tx0\tx0,w1\t0\tgsys::Owner::GetModel\t"), "{inv}");
        assert_eq!(inv.matches("\nvirtual\t").count(), 1, "{inv}");
        assert!(err(&open.replace("guest_virtual:0x100", "guest_virtual:0x100:GetOwnModel")).contains("of a class of GUEST_CLASS()"));
        // (a class test: bool Name() const, the slot compared with the function)
        let is = "decl\thookshot.guest_virtual_is:0x18:owner_lock\tgsys::Owner::HasOwnLock\t/r/libs/include/a.h\t9\tconst\t0\t0\t0\nclass\tvt_owner\nresult\tbool\tint\t1\t1\t0\t0\n";
        let d = resolve(parse_scan(is, root).unwrap(), Some(&labels::parse("80713fc0 owner_lock\n").unwrap()), Some(&vt)).unwrap();
        assert!(body(&d[0]).contains("auto gsys::Owner::HasOwnLock() const -> bool {\n    return ::guest::VirtualCode(this, 0x18) == reinterpret_cast<uint64_t>(&f_80713fc0);"), "{}", body(&d[0]));
        let inv = inventory(&d);
        assert!(inv.contains("virtual_is\tvt_owner+0x18=owner_lock\t0x84c81020\t") && inv.contains("name\towner_lock\t0x80713fc0\t"), "{inv}");
        assert!(err(&is.replace("result\tbool", "param\tint\tint\t4\t4\t0\t0\nresult\tbool")).contains("bool Name() const"));
        // (a call through a code pointer: the code first, the arguments after it from x0; its known targets checked)
        let code = "decl\thookshot.guest_code:vfx_key_a, vfx_key_b\tnn::vfx::CallKey\t/r/libs/include/a.h\t11\t-\t0\t0\t0\nparam\tengine::GuestCode\tint\t8\t8\t0\t0\nparam\tvoid *\tint\t8\t8\t0\t0\nresult\tfloat\tfp\t4\t4\t0\t0\n";
        let d = parse_scan(code, root).unwrap();
        assert_eq!((d[0].registers(), d[0].result_regs.as_str()), (vec!["x0".to_string()], "s0"));
        let d = resolve(d, Some(&labels::parse("80001000 vfx_key_a\n80002000 vfx_key_b\n").unwrap()), None).unwrap();
        assert!(resolve(d.clone(), Some(&[]), None).unwrap_err().contains("no vfx_key_a in the label file"));
        let b = body(&d[0]);
        assert!(b.contains("auto nn::vfx::CallKey(std::type_identity_t<engine::GuestCode> code, std::type_identity_t<void *> a0) -> std::type_identity_t<float> {"), "{b}");
        assert!(b.contains("return ::guest::Fraction<std::type_identity_t<float>>(::guest::Entry<hos_v>(static_cast<uint64_t>(code))(::guest::ToWhole(a0), 0,"), "{b}");
        let inv = inventory(&d);
        assert!(inv.contains("code\tvfx_key_a\t0x80001000\ts0\tx0\t") && inv.contains("code\tvfx_key_b\t0x80002000\t"), "{inv}");
        assert!(inventory(&parse_scan(&code.replace("vfx_key_a, vfx_key_b", ""), root).unwrap()).contains("code\t-\t0x00000000\t"));
        assert!(err(&code.replace("engine::GuestCode", "unsigned long")).contains("first parameter is the code"));
    }

    #[test]
    fn patches_and_their_entries() {
        let root = Path::new("/r");
        // (a replacement: a member function, a reference, a bool result in w0)
        let text = "decl\thookshot.replace:\tgsys::Layer::Draw\t/r/libs/p.h\t3\tplain\t0\t0\t0\nparam\tagl::DrawHolder &\tint\t8\t8\t0\t0\nparam\tfloat\tfp\t4\t4\t0\t0\nresult\tbool\tint\t1\t1\t0\t0\n";
        let at = |text: &str, line: &str| resolve(parse_scan(text, root).unwrap(), Some(&labels::parse(line).unwrap()), None).unwrap();
        let d = at(text, "80001000 gsys::Layer::Draw");
        assert_eq!((d[0].registers(), d[0].result_regs.as_str(), d[0].entry()), (vec!["x0".to_string(), "x1".into(), "s0".into()], "w0", "hos_replace_80001000".to_string()));
        let e = patch_entry(&d[0], false);
        assert!(e.contains("extern \"C\" HOS_GUEST_CC uint64_t hos_replace_80001000(HOS_GUEST_PARAMS) {\n    ::guest::NoteCall(sp, lr);\n    const ::guest::IssuerScope issuer(\"gsys::Layer::Draw\");\n"), "{e}");
        assert!(e.contains("    return ::guest::ToWhole<std::type_identity_t<bool>>(::guest::Whole<gsys::Layer*>(x0)->gsys::Layer::Draw(::guest::Whole<std::type_identity_t<agl::DrawHolder &>>(x1), ::guest::Fraction<std::type_identity_t<float>>(v0)));\n}\n"), "{e}");
        assert!(inventory(&d).contains("replace\tgsys::Layer::Draw\t0x80001000\tw0\tx0,x1,s0\t0\tgsys::Layer::Draw\tbool(agl::DrawHolder &, float)\tlibs/p.h:3"));
        // (a twin build's (docs/twin.md): the port under another name, the entry runs it with the game's body; the
        // result's bytes: a bool's one in x0)
        let t = patch_entry(&d[0], true);
        assert!(t.contains("static HOS_GUEST_CC uint64_t hos_port_80001000(HOS_GUEST_PARAMS) {\n    ::guest::NoteCall(sp, lr);\n    return "), "{t}");
        assert!(t.contains("extern \"C\" HOS_GUEST_CC uint64_t hos_replace_80001000(HOS_GUEST_PARAMS) {\n    static ounce::TwinSite s_Site{\"gsys::Layer::Draw\", {'x', 1}, 0};\n") && t.contains("reinterpret_cast<uint64_t>(&hos_orig_80001000), reinterpret_cast<uint64_t>(&hos_port_80001000));\n    return ::guest::detail::FromBytes<uint64_t>(registers.result);\n}"), "{t}");
        let tc = cpp(&d, false, true);
        assert!(tc.contains("#include \"ounce/ounce_Twin.h\"") && tc.contains("extern \"C\" void hos_orig_80001000();"), "{tc}");
        assert!(!cpp(&d, false, false).contains("hos_orig_80001000") && !cpp(&d, false, false).contains("twin"));
        // (a hook: its result in an engine::HookResult<T>&, the game's body after it unless it replaced it)
        let hook = "decl\thookshot.hook:\tgame::View\t/r/libs/p.h\t4\t-\t0\t0\t0\nparam\tvoid *\tint\t8\t8\t0\t0\nhookresult\tint\tint\t4\t4\t0\t0\nresult\tengine::PatchResult\tint\t4\t4\t0\t0\n";
        let h = at(hook, "80002000 game::View");
        assert_eq!((h[0].registers(), h[0].result_regs.as_str(), h[0].signature()), (vec!["x0".to_string()], "w0", "engine::PatchResult(void *, engine::HookResult<int> &)".to_string()));
        let e = patch_entry(&h[0], false);
        assert!(e.contains("return game::View(::guest::Whole<std::type_identity_t<void *>>(x0), result);\n    }();\n    if (done == engine::PatchResult::Replace) {\n        return ::guest::ToWhole<std::type_identity_t<int>>(result.value);\n    }\n    [[clang::musttail]] return hos_orig_80002000(HOS_GUEST_ARGS);\n}"), "{e}");
        assert!(cpp(&h, false, false).contains("extern \"C\" HOS_GUEST_CC uint64_t hos_orig_80002000(HOS_GUEST_PARAMS);"));
        // (a hook of a function without a result: the game's result is none, not the hook's own)
        let v = parse_scan(&hook.replace("hookresult\tint\tint\t4\t4\t0\t0\n", ""), root).unwrap();
        assert_eq!((v[0].result_regs.as_str(), v[0].indirect), ("none", false));
        let err = |t: &str| parse_scan(t, root).unwrap_err();
        // (a virtual member function: replaced, called by its qualified name; a call of one is refused)
        let v = parse_scan(&text.replace("\tplain\t", "\tvirtualconst\t"), root).unwrap();
        assert!(patch_entry(&v[0], false).contains("::guest::Whole<const gsys::Layer*>(x0)->gsys::Layer::Draw("));
        assert!(err(&text.replace("\tplain\t", "\tvirtual\t").replace("replace:", "guest_call:")).contains("a virtual function"));
        // (what a patch cannot be)
        assert!(err(&hook.replace("engine::PatchResult", "int")).contains("a GUEST_HOOK returns engine::PatchResult"));
        assert!(err(&hook.replace("hook:", "replace:")).contains("engine::HookResult<T>& parameter is a GUEST_HOOK's"));
        let many = format!("decl\thookshot.replace:\tM\t/r/libs/p.h\t5\t-\t0\t0\t0\n{}result\tvoid\tvoid\t0\t0\t0\t0\n", "param\tunsigned long\tint\t8\t8\t0\t0\n".repeat(9));
        // (arguments past the registers: read at the call's SP, a whole number as its register would hold it, a float,
        // a composite its bytes, a large composite's copy by its address there; the twin's body gets the bytes)
        let m = parse_scan(&format!("{}param\tfloat\tfp\t4\t4\t0\t0\n{}param\tgsys::P\tcomposite\t12\t4\t0\t0\nparam\tgsys::B\tcomposite\t24\t8\t0\t0\nresult\tvoid\tvoid\t0\t0\t0\t0\n", many.trim_end_matches("result\tvoid\tvoid\t0\t0\t0\t0\n"), "param\tfloat\tfp\t4\t4\t0\t0\n".repeat(8)), root).unwrap();
        assert_eq!((m[0].stack, m[0].places[8], m[0].places[17], m[0].places[18], m[0].places[19]), (48, Place::Stack(0), Place::Stack(8), Place::Stack(16), Place::CopyStack(32)));
        let e = patch_entry(&m[0], false);
        assert!(e.contains("// M: x0, x1, x2, x3, x4, x5, x6, x7, s0, s1, s2, s3, s4, s5, s6, s7, 48 bytes of stack at SP -> none"), "{e}");
        assert!(e.contains("::guest::Whole<std::type_identity_t<unsigned long>>(x7), ::guest::StackWhole<std::type_identity_t<unsigned long>>(sp, 0), ::guest::Fraction<std::type_identity_t<float>>(v0)"), "{e}");
        assert!(e.contains("::guest::StackBytes<std::type_identity_t<float>>(sp, 8), ::guest::StackBytes<std::type_identity_t<gsys::P>>(sp, 16), ::guest::StackWhole<const std::type_identity_t<std::remove_cvref_t<gsys::B>>&>(sp, 32))"), "{e}");
        assert!(patch_entry(&m[0], true).contains("static ounce::TwinSite s_Site{\"M\", {0, 0}, 48};"));
        assert!(inventory(&m).contains("replace\tM\t0x00000000\tnone\tx0,x1,x2,x3,x4,x5,x6,x7,s0,s1,s2,s3,s4,s5,s6,s7\t48\t"), "{}", inventory(&m));
        assert!(err(&text.replace("result\tbool\tint\t1\t1\t0\t0", "result\tV\thfa\t12\t4\t4\t3")).contains("the result in s0_s2"));
    }
    #[test]
    fn a_patch_asks_who_calls_it() {
        let root = Path::new("/r");
        let caller = "param\tguest::ReturnAddress\tint\t8\t8\t0\t0\n";
        let text = format!("decl\thookshot.replace:\tguest::Sleep\t/r/libs/include/guest/c.h\t3\t-\t0\t0\t0\nparam\tlong\tint\t8\t8\t0\t0\n{caller}result\tvoid\tvoid\t0\t0\t0\t0\n");
        // (no argument of the game's: its register follows them in the inventory)
        let d = parse_scan(&text, root).unwrap();
        assert_eq!((d[0].registers(), d[0].params.len()), (vec!["x0".to_string()], 1));
        assert!(inventory(&d).contains("replace\tguest::Sleep\t0x00000000\tnone\tx0,x30\t0\tguest::Sleep\tvoid(long, guest::ReturnAddress)\t"), "{}", inventory(&d));
        let e = patch_entry(&d[0], false);
        assert!(e.contains("guest::Sleep(::guest::Whole<std::type_identity_t<long>>(x0), ::guest::Whole<guest::ReturnAddress>(lr));"), "{e}");
        // (the SDK's, whose entry reads x30 in any case)
        let sdk = parse_scan(&text.replace("replace:", "sdk:_Z5Sleepl").to_string(), root).unwrap();
        assert!(inventory(&sdk).contains("sdk\t_Z5Sleepl\t0x00000000\tnone\tx0\t"), "{}", inventory(&sdk));
        assert!(patch_entry(&sdk[0], false).contains("::guest::Whole<guest::ReturnAddress>(lr)"));
        let err = |t: &str| parse_scan(t, root).unwrap_err();
        assert!(err(&text.replace("replace:", "guest_call:")).contains("a guest::ReturnAddress parameter is a GUEST_REPLACE's"));
        assert!(err(&text.replace("param\tlong", &format!("{caller}param\tlong"))).contains("comes after the arguments, once"));
    }

    #[test]
    fn functions_of_the_sdk_by_their_symbols() {
        let root = Path::new("/r");
        let text = "decl\thookshot.sdk:\tnn::oe::SetName\t/r/libs/include/nn/oe.h\t3\t-\t0\t0\t0\nsymbol\t_ZN2nn2oe7SetNameEPKcm\tlp64\nparam\tconst char *\tint\t8\t8\t0\t0\nparam\tunsigned long\tint\t8\t8\t0\t0\nresult\tnn::Result\tcomposite\t4\t4\t0\t0\n";
        // (no label file has it: the lift finds the symbol)
        let d = resolve(parse_scan(text, root).unwrap(), Some(&[]), None).unwrap();
        let e = cpp(&d, false, true);
        assert!(e.contains("extern \"C\" HOS_GUEST_CC uint64_t imp__ZN2nn2oe7SetNameEPKcm(HOS_GUEST_PARAMS) {\n    ::guest::NoteCall(sp, lr);\n"), "{e}");
        assert!(e.contains("return ::guest::ToWords<std::type_identity_t<nn::Result>>(nn::oe::SetName(::guest::Whole<std::type_identity_t<const char *>>(x0), ::guest::Whole<std::type_identity_t<unsigned long>>(x1)));\n}\n"), "{e}");
        assert!(!e.contains("hos_orig_") && !e.contains("IssuerScope") && !e.contains("TwinSite"), "{e}");
        assert!(inventory(&d).contains("sdk\t_ZN2nn2oe7SetNameEPKcm\t0x00000000\tx0\tx0,x1\t0\tnn::oe::SetName\tnn::Result(const char *, unsigned long)\tlibs/include/nn/oe.h:3"), "{}", inventory(&d));
        let row = |args: &str| inventory(&parse_scan(&text.replace("sdk:", &format!("sdk:{args}")), root).unwrap()).lines().last().unwrap().split('\t').nth(1).unwrap().to_string();
        assert_eq!(row("sdk(19, 20)"), "_ZN2nn2oe7SetNameEPKcm sdk(19,20)");
        assert_eq!(row("_ZN2nn2oe5OtherEv"), "_ZN2nn2oe5OtherEv");
        // (an answer: no entry, its row the value; libs' own call of it gets it)
        let answer = text.replace("sdk:", "answer:0x1, \"nothing (yet) reads it\", sdk(22)");
        let d = parse_scan(&answer, root).unwrap();
        assert!(inventory(&d).contains("answer\t_ZN2nn2oe7SetNameEPKcm=0x1 sdk(22)\t"));
        for stubs in [false, true] {
            let c = cpp(&d, stubs, false);
            assert!(c.contains("-> std::type_identity_t<nn::Result> { return std::bit_cast<std::type_identity_t<nn::Result>>(static_cast<std::uint32_t>(0x1u)); }") && !c.contains("imp_"), "{c}");
        }
        let err = |t: &str| parse_scan(t, root).unwrap_err();
        assert!(err(&text.replace("sdk:", "sdk:sdk(20, 19)")).contains("sdk(min) or sdk(min, max)"));
        assert!(err(&text.replace("sdk:", "sdk:reads(x9)")).contains("a symbol, sdk(min[, max])"));
        assert!(err(&text.replace("sdk:", "answer:Zero, \"why\"")).contains("the value a number"));
        assert!(err(&text.replace("sdk:", "answer:0, 22")).contains("the reason as a string"));
        assert!(err(&answer.replace("result\tnn::Result\tcomposite\t4\t4\t0\t0", "result\tfloat\tfp\t4\t4\t0\t0")).contains("result is x0"));
        assert!(err(&answer.replace("result\tnn::Result\tcomposite\t4\t4\t0\t0", "result\tvoid\tvoid\t0\t0\t0\t0")).contains("its value is 0"));
        // (the console's symbol where long has 4 bytes: names, substitutions and operator[] stay)
        assert_eq!(console_symbol("_ZN2yx3axyEPKcyxNS0_2xyES0_"), "_ZN2yx3axyEPKcmlNS0_2xyES0_");
        assert_eq!(console_symbol("_ZN2nn1AixEy"), "_ZN2nn1AixEm");
        assert_eq!(console_symbol("xyz"), "xyz");
        let d = parse_scan(&text.replace("PKcm\tlp64", "PKcy\tllp64"), root).unwrap();
        assert_eq!(d[0].label, "_ZN2nn2oe7SetNameEPKcm");
    }

    #[test]
    fn supervisor_calls_as_the_consoles_wrappers() {
        let root = Path::new("/r");
        // (a result's own place is the wrapper's pointer: the handle is in w2)
        let text = "decl\thookshot.svc:0x0E\tguest::GetThreadCoreMask\t/r/libs/include/guest/svc.h\t3\t-\t0\t0\t0\nsvcout\tint\tint\t4\t4\t0\t0\nsvcout\tunsigned long\tint\t8\t8\t0\t0\nparam\tguest::Handle\tint\t4\t4\t0\t0\nparam\tengine::SvcAddress\tint\t8\t8\t0\t0\nresult\tunsigned int\tint\t4\t4\t0\t0\n";
        let d = resolve(parse_scan(text, root).unwrap(), Some(&[]), None).unwrap();
        let e = cpp(&d, false, true);
        assert!(e.contains("extern \"C\" unsigned __int128 hos_svc_0x0E(uint64_t x0,"), "{e}");
        assert!(e.contains("entry.Set<std::type_identity_t<unsigned int>>(0, guest::GetThreadCoreMask(out1, out2, entry.Get<std::type_identity_t<guest::Handle>>(2), engine::SvcAddress{address}));\n    entry.Set<std::type_identity_t<int>>(1, out1.value);\n    entry.Set<std::type_identity_t<unsigned long>>(2, out2.value);\n    return entry.Take();"), "{e}");
        let inv = inventory(&d);
        assert!(inv.contains("svc\t0x0E\t0x00000000\tx0_x2\tw2\t0\tguest::GetThreadCoreMask\tunsigned int(engine::SvcOut<int> &, engine::SvcOut<unsigned long> &, guest::Handle, engine::SvcAddress)\t"), "{inv}");
        let err = |t: &str| parse_scan(t, root).unwrap_err();
        assert!(err(&text.replace("0x0E", "0x0e")).contains("two upper-case hex digits"));
        assert!(err(&text.replace("svc:0x0E", "replace:")).contains("is a GUEST_SVC's"));
        assert!(err(&text.replace("unsigned int\tint\t4\t4\t0\t0", "void\tvoid\t0\t0\t0\t0")).contains("after its result in x0"));
        assert!(err(&text.replace("guest::Handle\tint", "guest::Handle\tfp")).contains("whole numbers"));
        assert!(err(&text.replace("svcout\tint\tint\t4", "svcout\tint\tcomposite\t12")).contains("is one register"));
    }

    #[test]
    fn wraps_and_results_in_memory() {
        let root = Path::new("/r");
        let err = |t: &str| parse_scan(t, root).unwrap_err();
        // (a wrap: a member function, its original last; the entry passes hos_original_<address>, which runs the game's
        // body as a call, the object first)
        let wrap = "decl\thookshot.wrap:\tgsys::Movie::Play\t/r/libs/p.h\t5\tplain\t0\t0\t0\nparam\tconst char *\tint\t8\t8\t0\t0\nparam\tfloat\tfp\t4\t4\t0\t0\noriginal\tengine::Original<bool (gsys::Movie *, const char *, float)>\nresult\tbool\tint\t1\t1\t0\t0\n";
        let w = resolve(parse_scan(wrap, root).unwrap(), Some(&labels::parse("80003000 gsys::Movie::Play").unwrap()), None).unwrap();
        assert_eq!((w[0].registers(), w[0].result_regs.as_str(), w[0].entry()), (vec!["x0".to_string(), "x1".into(), "s0".into()], "w0", "hos_wrap_80003000".to_string()));
        let e = patch_entry(&w[0], false);
        assert!(e.contains("static auto hos_original_80003000(std::type_identity_t<gsys::Movie *> self, std::type_identity_t<const char *> a0, std::type_identity_t<float> a1) -> std::type_identity_t<bool> {\n    const ::guest::CallScope call(\"gsys::Movie::Play\", reinterpret_cast<uint64_t>(&hos_orig_80003000), 0);\n    return ::guest::Whole<std::type_identity_t<bool>>(::guest::Entry<uint64_t>(reinterpret_cast<uint64_t>(&hos_orig_80003000))(::guest::ToWhole(self), ::guest::ToWhole(a0), 0, 0, 0, 0, 0, 0, 0, call.GetSp(), 0, ::guest::ToFraction(a1), {}, {}, {}, {}, {}, {}, {}));\n}"), "{e}");
        assert!(e.contains("static_assert(std::is_same_v<engine::Original<bool (gsys::Movie *, const char *, float)>, engine::Original<bool(gsys::Movie *, const char *, float)>>"), "{e}");
        assert!(e.contains("return ::guest::ToWhole<std::type_identity_t<bool>>(::guest::Whole<gsys::Movie*>(x0)->gsys::Movie::Play(::guest::Whole<std::type_identity_t<const char *>>(x1), ::guest::Fraction<std::type_identity_t<float>>(v0), engine::Original<bool (gsys::Movie *, const char *, float)>(&hos_original_80003000)));"), "{e}");
        assert!(inventory(&w).contains("wrap\tgsys::Movie::Play\t0x80003000\tw0\tx0,x1,s0\t0\tgsys::Movie::Play\tbool(const char *, float, engine::Original<bool (gsys::Movie *, const char *, float)>)\tlibs/p.h:5"));
        assert!(cpp(&w, false, false).contains("extern \"C\" void hos_orig_80003000();"));
        // (a wrap without its original, an original elsewhere, a parameter after it)
        assert!(err(&wrap.replace("original\tengine::Original<bool (gsys::Movie *, const char *, float)>\n", "")).contains("a GUEST_WRAP's last parameter is the game's function"));
        assert!(err(&wrap.replace("hookshot.wrap:", "hookshot.replace:")).contains("an engine::Original<F> parameter is a GUEST_WRAP's"));
        assert!(err(&wrap.replace("\nresult\tbool", "\nparam\tint\tint\t4\t4\t0\t0\nresult\tbool")).contains("a wrap's original comes last"));
        // (a composite of 8 bytes: one register, x0; a replacement's of 16 or fewer in two, x0 and x1; a hook's or a
        // wrap's in two is refused)
        let small = "decl\thookshot.replace:\tgsys::Choose\t/r/libs/p.h\t6\t-\t0\t0\t0\nparam\tint\tint\t4\t4\t0\t0\nresult\tgsys::Choice\tcomposite\t8\t4\t0\t0\n";
        let s = parse_scan(small, root).unwrap();
        assert_eq!(s[0].result_regs, "x0");
        assert!(patch_entry(&s[0], false).contains("return ::guest::ToWords<std::type_identity_t<gsys::Choice>>(gsys::Choose(::guest::Whole<std::type_identity_t<int>>(x0)));"));
        let pair = parse_scan(&small.replace("composite\t8\t4", "composite\t12\t4"), root).unwrap();
        assert_eq!(pair[0].result_regs, "x0_x1");
        assert!(patch_entry(&pair[0], false).contains("return ::guest::ToWords<std::type_identity_t<gsys::Choice>>(gsys::Choose("));
        assert!(err(&wrap.replace("result\tbool\tint\t1\t1", "result\tgsys::Choice\tcomposite\t12\t4")).contains("a patch's result is one register"));
        // (a class not trivially copyable: returned in memory at x8, made there; refused as a parameter, and as a call's
        // result)
        let kept = small.replace("composite\t8\t4", "memory\t10\t1");
        let k = parse_scan(&kept, root).unwrap();
        assert_eq!((k[0].result_regs.as_str(), k[0].indirect, k[0].registers()), ("none", true, vec!["w0".to_string(), "x8".into()]));
        assert!(patch_entry(&k[0], false).contains("::guest::MakeObject<std::type_identity_t<gsys::Choice>>(x8, gsys::Choose("));
        assert!(err(&kept.replace("hookshot.replace:", "hookshot.guest_call:")).contains("not trivially copyable"));
        assert!(err(&small.replace("param\tint\tint\t4\t4\t0\t0", "param\tgsys::Choice\tmemory\t10\t1\t0\t0")).contains("a class passed by a hidden reference"));
    }
}

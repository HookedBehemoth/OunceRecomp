//! Calls as compilers make them, C++ -> AArch64 -> LLVM IR -> x86-64: tests/abi's cases (written by hand, and functions of
//! random signatures) compiled by GCC and clang for AArch64, the callers and the callees by either, linked as a module of
//! the console's is laid out, lifted, compiled for the host and run by abi/host.cpp beside the same source as the host's
//! compiler makes it. The host's calls of lifted functions and its patches of them are the code that ounce tool boundary
//! writes (ounce_core::boundary) for declarations of the same types, given as its scan's lines. What the two write must be the same. Without a cross compiler on the PATH a program is left out, and
//! the test says so. ABI_KEEP=1 keeps the folders, ABI_SEED=<n> makes other signatures.

use ounce_core::boundary as generator;
use ounce_core::labels::Label;
use ounce_lift::gen;
use ounce_lift::image::Segment;
use ounce_lift::part::{lift_part, Worker};
use ounce_lift::session::Base;
use std::collections::{BTreeMap, HashSet};
use std::fmt::Write;
use std::path::{Path, PathBuf};
use std::process::Command;

const IMAGE: u64 = 0x8000_1000;
/// (-fno-ipa-ra: GCC keeps values in x0-x18 over a call of a function that it has seen not to write them, which is no
/// longer the ABI, and which clang does not do. -fno-section-anchors: a base it makes far below its constants can be a
/// function's address by chance, where the lift stops: build.rs, "not a code_ptrs.sites shape")
const GCC: &[&str] = &["aarch64-linux-gnu-g++", "-fno-ipa-ra", "-fno-section-anchors"];
const CLANG: &[&str] = &["clang++", "--target=aarch64-linux-gnu"];
/// (nothing of a C library; position-independent, as the console's modules are)
const CROSS: &[&str] = &[
    "-std=c++20", "-ffreestanding", "-fno-exceptions", "-fno-rtti", "-fno-stack-protector", "-fno-asynchronous-unwind-tables", "-fno-threadsafe-statics",
    "-mno-outline-atomics", "-ffp-contract=off", "-w", "-c",
];

fn has(program: &str) -> bool {
    Command::new(program).arg("--version").output().is_ok()
}

fn run(c: &mut Command) -> String {
    let out = c.output().unwrap_or_else(|e| panic!("{c:?}: {e}"));
    let said = String::from_utf8_lossy(&[out.stdout, out.stderr].concat()).into_owned();
    let said: String = said.chars().take(3000).collect();
    assert!(out.status.success(), "{}\n{said}\n({c:?})", out.status);
    said
}

// ---- the random signatures

struct Random(u64);
impl Random {
    fn below(&mut self, n: u64) -> u64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        (self.0 >> 11) % n
    }
    fn whole(&mut self) -> u64 {
        let bits = self.below(64);
        (self.below(1 << 32) << 32 | self.below(1 << 32)) >> bits
    }
    /// (exact in a float, so every compiler's literal is the same)
    fn fraction(&mut self) -> String {
        format!("{}", (self.below(1 << 20) as f64 - 524288.0) / 64.0)
    }
}

/// abi.h's types: a member's kind each (w a whole number, x a u128, f a fraction), and what the boundary's scan says of the type
/// (builder/src/boundary_shim.cpp: its class, size, alignment, and a homogeneous one's member and count; none: refused)
const TYPES: &[(&str, &str, &str)] = &[
    ("bool", "b", "int 1 1 0 0"),
    ("u8", "w", "int 1 1 0 0"),
    ("s8", "w", "int 1 1 0 0"),
    ("u16", "w", "int 2 2 0 0"),
    ("s16", "w", "int 2 2 0 0"),
    ("u32", "w", "int 4 4 0 0"),
    ("s32", "w", "int 4 4 0 0"),
    ("u64", "w", "int 8 8 0 0"),
    ("s64", "w", "int 8 8 0 0"),
    ("u128", "x", "composite 16 16 0 0"),
    ("f32", "f", "fp 4 4 0 0"),
    ("f64", "f", "fp 8 8 0 0"),
    ("v4f", "ffff", ""),
    ("v2u", "ww", ""),
    ("B1", "w", "composite 1 1 0 0"),
    ("B3", "www", "composite 3 1 0 0"),
    ("W2", "ww", "composite 8 4 0 0"),
    ("W3", "www", "composite 12 4 0 0"),
    ("X2", "ww", "composite 16 8 0 0"),
    ("Q1", "ww", "composite 16 8 0 0"),
    ("X3", "www", "composite 24 8 0 0"),
    ("F1", "f", "hfa 4 4 4 1"),
    ("F2", "ff", "hfa 8 4 4 2"),
    ("F3", "fff", "hfa 12 4 4 3"),
    ("F4", "ffff", "hfa 16 4 4 4"),
    ("D2", "ff", "hfa 16 8 8 2"),
    ("D3", "fff", "hfa 24 8 8 3"),
    ("D4", "ffff", "hfa 32 8 8 4"),
    ("V2", "ffffffff", ""),
    ("FU", "fw", "composite 8 4 0 0"),
    ("DU", "fw", "composite 16 8 0 0"),
    ("F5", "fffff", "composite 20 4 0 0"),
];
/// (a pointer and a reference, which the random signatures alone do not have: as `value` and the scan have them)
const POINTER: &str = "u64 *";
const REFERENCE: &str = "const X3 &";
/// those a variable argument can have (C promotes the narrow ones; no V2: GCC 15.2's -O2 reads one that va_arg takes from the
/// registers out of stack that it never wrote)
const VARIABLE: &[&str] = &["u32", "s32", "u64", "s64", "u128", "f64", "v4f", "v2u", "B3", "W2", "W3", "X2", "Q1", "X3", "F2", "F3", "F4", "D2", "D3", "D4", "DU", "F5"];

fn value(r: &mut Random, name: &str) -> String {
    match name {
        POINTER => return format!("&g_Words[{}]", r.below(4)),
        REFERENCE => return value(r, "X3"),
        _ => {}
    }
    let members = TYPES.iter().find(|t| t.0 == name).unwrap().1;
    let mut m: Vec<String> = members
        .chars()
        .map(|c| match c {
            'b' => ["false", "true"][r.below(2) as usize].into(),
            'x' => format!("(u128({:#x}ul) << 64 | {:#x}ul)", r.whole(), r.whole()),
            'f' => r.fraction(),
            _ => format!("{:#x}ul", r.whole()),
        })
        .collect();
    let scalar = members.len() == 1 && name.starts_with(|c: char| c.is_lowercase());
    if scalar {
        return format!("static_cast<{name}>({})", m[0]);
    }
    let of = |member: &str, m: &mut Vec<String>| m.iter_mut().for_each(|x| *x = format!("static_cast<{member}>({x})"));
    match name {
        "B1" | "B3" => of("u8", &mut m),
        "W2" | "W3" => of("u32", &mut m),
        "X2" => m[1] = format!("static_cast<u32>({})", m[1]),
        "FU" => m[1] = format!("static_cast<u32>({})", m[1]),
        _ => {}
    }
    match name {
        "V2" => format!("V2{{{{{}}}, {{{}}}}}", m[..4].join(", "), m[4..].join(", ")),
        "D4" => format!("D4{{{{{{{}}}}}}}", m.join("}, {")),
        _ => format!("{name}{{{}}}", m.join(", ")),
    }
}

/// functions of random signatures: (a header, the callees, the callers, the cases' names)
fn signatures(seed: u64, cases: usize, per_case: usize) -> (String, String, String, Vec<String>) {
    let mut r = Random(seed);
    let (mut head, mut callees, mut callers, mut names) =
        ("#pragma once\n#include <stdarg.h>\n#include \"abi.h\"\n".to_string(), "#include \"random.h\"\n".to_string(), "#include \"random.h\"\n".to_string(), Vec::new());
    for c in 0..cases {
        let mut body = String::new();
        for k in 0..per_case {
            let f = format!("R{c}_{k}");
            let any = |r: &mut Random| TYPES[r.below(TYPES.len() as u64) as usize].0;
            let result = if r.below(8) == 0 { "void" } else { any(&mut r) };
            // (the way it is called: by its name, by a pointer, by a function that ends in the call, with variable arguments)
            let way = r.below(5);
            let params: Vec<&str> = (0..r.below(13) + (way == 4) as u64).map(|_| any(&mut r)).collect();
            let list = params.iter().enumerate().map(|(i, t)| format!("{t} a{i}")).collect::<Vec<_>>().join(", ");
            let more: Vec<&str> = if way == 4 { (0..1 + r.below(8)).map(|_| VARIABLE[r.below(VARIABLE.len() as u64) as usize]).collect() } else { vec![] };
            let dots = if way == 4 { ", ..." } else { "" };
            writeln!(head, "{result} {f}({list}{dots});").unwrap();
            write!(callees, "NOINLINE {result} {f}({list}{dots}) {{\n    Put({}u);\n", 0x1000 + k).unwrap();
            for i in 0..params.len() {
                writeln!(callees, "    Put(a{i});").unwrap();
            }
            if way == 4 {
                writeln!(callees, "    va_list list;\n    va_start(list, a{});", params.len() - 1).unwrap();
                for t in &more {
                    writeln!(callees, "    Put(va_arg(list, {t}));").unwrap();
                }
                callees += "    va_end(list);\n";
            }
            if result != "void" {
                // (a parameter handed back as it came, where there is one of the type)
                let same = params.iter().position(|t| *t == result).filter(|_| r.below(2) == 0);
                let v = value(&mut r, result);
                writeln!(callees, "    return {};", same.map_or(v, |i| format!("a{i}"))).unwrap();
            }
            callees += "}\n";
            let args = params.iter().chain(&more).map(|t| value(&mut r, t)).collect::<Vec<_>>().join(", ");
            let types = params.join(", ");
            let callee = match way {
                1 => {
                    writeln!(head, "extern {result} (*const p{f})({types});").unwrap();
                    writeln!(callees, "{result} (*const p{f})({types}) = {f};").unwrap();
                    format!("p{f}")
                }
                2 => {
                    let names = (0..params.len()).map(|i| format!("a{i}")).collect::<Vec<_>>().join(", ");
                    writeln!(callers, "NOINLINE static {result} t{f}({list}) {{ return {f}({names}); }}").unwrap();
                    format!("t{f}")
                }
                _ => f,
            };
            let call = format!("{callee}({args})");
            writeln!(body, "    {};", if result == "void" { call } else { format!("Put({call})") }).unwrap();
        }
        writeln!(callers, "extern \"C\" void case_random{c}(const HostFunctions&) {{\n{body}}}").unwrap();
        names.push(format!("random{c}"));
    }
    (head, callees, callers, names)
}

// ---- the boundary: the bodies and entries that ounce tool boundary writes, against lifted code

/// signatures (the result, the parameters) with every way AAPCS64 passes and returns what the boundary has
const BOUNDARIES: &[(&str, &[&str])] = &[
    ("void", &["bool", "u8", "s8", "u16", "s16", "u32", "s32", "u64", "s64", "bool", "s8", "u16", "s32", "s64"]),
    ("bool", &["u64", POINTER, REFERENCE]),
    ("u8", &["f32", "u8", "f64", "s8"]),
    ("s8", &["s8"]),
    ("u16", &["u16", "u128", "u32"]),
    ("s16", &["s16", "Q1", "u8", "Q1", "u64"]),
    ("u32", &["B1", "B3", "W2", "W3", "FU"]),
    ("s32", &["X2", "DU", "X2", "u64", "X2", "u32"]),
    ("u64", &["X3", "F5", "X3"]),
    ("s64", &["u64", "u64", "u64", "u64", "u64", "u64", "u64", "u64", "X3", "Q1", "u8", "F5"]),
    ("u128", &["u32", "u64"]),
    (POINTER, &["u32", POINTER]),
    (REFERENCE, &[REFERENCE, "u32"]),
    ("f32", &["f32", "f64", "f32"]),
    ("f64", &["f64", "f64", "f64", "f64", "f64", "f64", "f64", "f64", "f32", "f64", "u32"]),
    ("B1", &["B1"]),
    ("B3", &["u32", "B3"]),
    ("W2", &["W2", "f32"]),
    ("FU", &["FU", "FU"]),
    ("W3", &["W3", "W3"]),
    ("X2", &["X2"]),
    ("DU", &["DU", "f64"]),
    ("Q1", &["u8", "Q1"]),
    ("X3", &["X3", "u32"]),
    ("F5", &["F5", "f32"]),
    ("F1", &["F1", "F2"]),
    ("D2", &["D2", "F3"]),
    ("u32", &["F4", "F3", "F2", "F1"]),
    ("f32", &["D4", "D3", "D2", "f64"]),
    ("void", &["F3", "u32", "D2", "B3", "F4", "X2"]),
    ("void", &[]),
    ("F2", &["F2"]),
    ("F4", &["F4"]),
    ("D3", &["D3"]),
    ("D4", &["D4"]),
];

/// the ways across: a call of a lifted function by its name and by its pointer, and the patches of one
const KINDS: &[&str] = &["guest_call", "guest_code", "replace", "wrap", "hook"];

/// whether C++ has a type of the function in the kind (docs/lifter-output.md, "From C++"; docs/boundary.md)
fn is_declared(kind: &str, result: &str) -> bool {
    match (kind, result) {
        (_, "F2" | "F3" | "F4" | "D3" | "D4") => false,
        ("guest_call" | "guest_code", _) => true,
        (_, "F1" | "D2") => false,
        ("replace", _) => true,
        (_, "u128" | "W3" | "X2" | "DU" | "Q1") => false,
        _ => true,
    }
}

/// what the boundary's cases add to a program: more of the callees and the callers, for the guest and for the host, and the
/// scan's lines of the declarations in boundary.h
#[derive(Default)]
struct Boundary {
    /// (the guest's and the host's own functions, of the same names)
    head: String,
    guest: String,
    native: String,
    callers: String,
    /// boundary.h, and the patches' functions with the host's calls of lifted code (HOST_SIDE)
    header: String,
    host: String,
    /// the same calls, of the host's own functions
    direct: String,
    scan: String,
    cases: Vec<String>,
    host_cases: Vec<String>,
    /// (a declaration, the function of the guest it names)
    labels: Vec<(String, String)>,
}

/// (the shape's columns of the scan; None: the boundary has no such parameter)
fn shape(ty: &str) -> Option<String> {
    let s = if ty == POINTER || ty == REFERENCE { "int 8 8 0 0" } else { TYPES.iter().find(|t| t.0 == ty).unwrap().2 };
    (!s.is_empty()).then(|| s.replace(' ', "\t"))
}

fn scan_of(kind: &str, symbol: &str, header: &Path, result: &str, params: &[&str]) -> String {
    let mut s = format!("decl\thookshot.{kind}:\t{symbol}\t{}\t1\t-\t0\t0\t0\n", header.display());
    let row = |what: &str, ty: &str| format!("{what}\t{ty}\t{}\n", if ty == "void" { "void\t0\t0\t0\t0".into() } else { shape(ty).unwrap() });
    if kind == "guest_code" {
        s += "param\tengine::GuestCode\tint\t8\t8\t0\t0\n";
    }
    params.iter().for_each(|p| s += &row("param", p));
    if kind == "wrap" {
        writeln!(s, "original\tengine::Original<{result} ({})>", params.join(", ")).unwrap();
    }
    if kind == "hook" {
        return s + "result\tengine::PatchResult\tint\t4\t4\t0\t0\n";
    }
    s + &row("result", result)
}

fn boundary(seed: u64, random: usize, header: &Path) -> Boundary {
    let mut r = Random(seed);
    let mut b = Boundary {
        header: "#pragma once\n#include \"abi.h\"\n#include \"engine/engine_Boundary.h\"\n".into(),
        host: "#include \"boundary.h\"\n#include \"boundary_functions.h\"\n#include \"lifted_names.h\"\n".into(),
        direct: "#include \"boundary_functions.h\"\n".into(),
        head: "#pragma once\n#include \"abi.h\"\n[[maybe_unused]] static u64 g_Words[4] = {11, 22, 33, 44};\n".into(),
        ..Boundary::default()
    };
    for f in [&mut b.guest, &mut b.native, &mut b.callers] {
        *f = "#include \"boundary_functions.h\"\n".into();
    }
    let known: Vec<&str> = TYPES.iter().filter(|t| !t.2.is_empty()).map(|t| t.0).chain([POINTER, REFERENCE]).collect();
    let mut signatures: Vec<(&str, Vec<&str>)> = BOUNDARIES.iter().map(|s| (s.0, s.1.to_vec())).collect();
    for _ in 0..random {
        let result = known[r.below(known.len() as u64) as usize];
        signatures.push((result, (0..r.below(14)).map(|_| known[r.below(known.len() as u64) as usize]).collect()));
    }
    for (i, (result, params)) in signatures.iter().enumerate() {
        let list = params.iter().enumerate().map(|(k, t)| format!("{t} a{k}")).collect::<Vec<_>>().join(", ");
        let after = |more: &str| if list.is_empty() { more.to_string() } else { format!("{list}, {more}") };
        let names = (0..params.len()).map(|k| format!("a{k}")).collect::<Vec<_>>().join(", ");
        let puts: String = (0..params.len()).map(|k| format!(" Put(a{k});")).collect();
        for (k, kind) in KINDS.iter().enumerate() {
            let f = format!("{}{i}", ["Call", "Code", "Port", "Wrap", "Hook"][k]);
            let there = is_declared(kind, result);
            let scan = scan_of(kind, &format!("boundary::{f}"), header, result, params);
            let parsed = generator::parse_scan(&scan, Path::new("/"));
            if *kind != "hook" {
                assert_eq!(parsed.is_ok(), there, "{kind} {result}({}): {:?}", params.join(", "), parsed.err());
            }
            // (a hook of a function whose result it can give: one that does, one that asks for it and does not, and one that does not ask)
            let way = if there && *kind == "hook" && *result != REFERENCE { i % 3 } else { 2 };
            if !there && *kind != "hook" {
                continue;
            }
            let given = |r: &mut Random| match *result {
                "void" => String::new(),
                // (what outlives the call)
                REFERENCE => format!(" static const X3 s_Given = {}; return s_Given;", value(r, "X3")),
                t => format!(" return {};", value(r, t)),
            };
            let (own, other) = (given(&mut r), given(&mut r));
            let args = params.iter().map(|t| value(&mut r, t)).collect::<Vec<_>>().join(", ");
            let body = format!("{{ Put({}u);{puts}{own} }}", 0x1000 + i);
            writeln!(b.head, "{result} {f}({list});").unwrap();
            let returned = |call: String| if *result == "void" { format!("{call};") } else { format!("Put({call});") };
            let mut decl = scan.clone();
            match *kind {
                "guest_call" => {
                    writeln!(b.guest, "NOINLINE {result} {f}({list}) {body}").unwrap();
                    writeln!(b.native, "NOINLINE {result} {f}({list}) {body}").unwrap();
                    writeln!(b.header, "namespace boundary {{ {result} {f}({list}); }}").unwrap();
                    writeln!(b.host, "void host_{f}() {{ {} }}", returned(format!("boundary::{f}({args})"))).unwrap();
                }
                "guest_code" => {
                    writeln!(b.guest, "NOINLINE {result} {f}({list}) {body}").unwrap();
                    writeln!(b.native, "NOINLINE {result} {f}({list}) {body}").unwrap();
                    let comma = if args.is_empty() { "" } else { ", " };
                    writeln!(b.header, "namespace boundary {{ {result} {f}(engine::GuestCode code{}{list}); }}", if list.is_empty() { "" } else { ", " }).unwrap();
                    writeln!(b.host, "void host_{f}() {{ {} }}", returned(format!("boundary::{f}(engine::GuestCode{{g_{f}}}{comma}{args})"))).unwrap();
                }
                "replace" => {
                    // (the game's body must not run)
                    writeln!(b.guest, "NOINLINE {result} {f}({list}) {{ Put(0xbadu);{other} }}").unwrap();
                    writeln!(b.native, "NOINLINE {result} {f}({list}) {body}").unwrap();
                    writeln!(b.header, "namespace boundary {{ {result} {f}({list}); }}").unwrap();
                    writeln!(b.host, "{result} boundary::{f}({list}) {body}").unwrap();
                }
                "wrap" => {
                    writeln!(b.guest, "NOINLINE {result} {f}({list}) {body}").unwrap();
                    writeln!(b.native, "NOINLINE {result} {f}({list}) {{ Put(0x2000u); Put({}u);{puts}{own} }}", 0x1000 + i).unwrap();
                    writeln!(b.header, "namespace boundary {{ {result} {f}({}); }}", after(&format!("engine::Original<{result}({})> original", params.join(", ")))).unwrap();
                    writeln!(b.host, "{result} boundary::{f}({}) {{ Put(0x2000u); return original({names}); }}", after(&format!("engine::Original<{result}({})> original", params.join(", ")))).unwrap();
                }
                _ => {
                    writeln!(b.guest, "NOINLINE {result} {f}({list}) {body}").unwrap();
                    let has_result = way < 2 && *result != "void";
                    if has_result {
                        decl = decl.replace("result\tengine::PatchResult", &format!("hookresult\t{result}\t{}\nresult\tengine::PatchResult", shape(result).unwrap()));
                    }
                    let all = if has_result { after(&format!("engine::HookResult<{result}>& result")) } else { list.clone() };
                    writeln!(b.header, "namespace boundary {{ engine::PatchResult {f}({all}); }}").unwrap();
                    let replaces = way == 0 && *result != REFERENCE;
                    if replaces {
                        let set = if has_result { format!(" result.value ={};", other.trim_start().trim_start_matches("return").trim_end_matches(';')) } else { String::new() };
                        writeln!(b.host, "engine::PatchResult boundary::{f}({all}) {{ Put(0x3001u);{puts}{set} return engine::PatchResult::Replace; }}").unwrap();
                        writeln!(b.native, "NOINLINE {result} {f}({list}) {{ Put(0x3001u);{puts}{other} }}").unwrap();
                    } else {
                        writeln!(b.host, "engine::PatchResult boundary::{f}({all}) {{ Put(0x3000u);{puts} return engine::PatchResult::Continue; }}").unwrap();
                        writeln!(b.native, "NOINLINE {result} {f}({list}) {{ Put(0x3000u);{puts} Put({}u);{puts}{own} }}", 0x1000 + i).unwrap();
                    }
                }
            }
            b.scan += &decl;
            if kind.starts_with("guest") {
                writeln!(b.direct, "void direct_{f}() {{ {} }}", returned(format!("{f}({args})"))).unwrap();
                b.host_cases.push(f.clone());
            } else {
                // (called by its name, by its pointer and by a function that ends in the call: all reach the patch)
                writeln!(b.callers, "NOINLINE static {result} t{f}({list}) {{ return {f}({names}); }}").unwrap();
                writeln!(b.callers, "static {result} (*volatile p{f})({}) = {f};", params.join(", ")).unwrap();
                let calls: String = [f.clone(), format!("p{f}"), format!("t{f}")].map(|g| format!("    {}\n", returned(format!("{g}({args})")))).concat();
                writeln!(b.callers, "extern \"C\" void case_{f}(const HostFunctions&) {{\n{calls}}}").unwrap();
                b.cases.push(f.clone());
            }
            b.labels.push((format!("boundary::{f}"), f));
        }
    }
    // (virtual functions of an object the lifted code made: its own table, and through a base a thunk of it)
    let class = |slot: &str, name: &str| format!("decl\thookshot.guest_virtual:{slot}\tboundary::{name}\t{}\t1\tconst\t0\t0\t0\nclass\t\n", header.display());
    b.scan += &(class("0x0", "ShapeView::Area") + "param\tu32\tint\t4\t4\t0\t0\nresult\tu64\tint\t8\t8\t0\t0\n");
    b.scan += &(class("0x0", "SecondView::Second") + "param\tu64\tint\t8\t8\t0\t0\nresult\tX3\tcomposite\t24\t8\t0\t0\n");
    for f in ["MakeBox", "SecondOf"] {
        b.scan += &scan_of("guest_call", &format!("boundary::{f}"), header, POINTER, &[POINTER]);
        writeln!(b.header, "namespace boundary {{ u64* {f}(u64* p); }}").unwrap();
        b.labels.push((format!("boundary::{f}"), f.into()));
    }
    b.header += "namespace boundary {\nstruct ShapeView { const void* pTable; u64 Area(u32 scale) const; };\nstruct SecondView { const void* pTable; X3 Second(u64 a) const; };\n}\n";
    b.host += "void host_Virtual() {\n    alignas(16) u64 memory[16];\n    u64* pBox = boundary::MakeBox(memory);\n    Put(reinterpret_cast<const boundary::ShapeView*>(pBox)->Area(3));\n    Put(reinterpret_cast<const boundary::SecondView*>(boundary::SecondOf(pBox))->Second(40));\n}\n";
    b.direct += "#include \"cases.h\"\nvoid direct_Virtual() {\n    alignas(16) u64 memory[16];\n    void* pBox = MakeBox(memory);\n    Put(static_cast<Shape*>(pBox)->Area(3));\n    Put(static_cast<Base2*>(SecondOf(pBox))->Second(40));\n}\n";
    b.host_cases.push("Virtual".into());
    b
}

// ---- the guest program

/// a linked program: its memory from IMAGE, its segments, its functions (entry, name), its objects and its relocated slots
struct Program {
    mem: Vec<u8>,
    segments: Vec<Segment>,
    functions: Vec<(u64, String)>,
    objects: BTreeMap<String, u64>,
    slots: Vec<u64>,
}

/// the ELF file's sections as they lie in memory, the relative relocations applied as the console's loader does
fn read(elf: &[u8]) -> Program {
    let n = |at: usize, size: usize| elf[at..at + size].iter().rev().fold(0u64, |v, b| v << 8 | *b as u64);
    let text = |at: usize| String::from_utf8(elf[at..].iter().copied().take_while(|b| *b != 0).collect()).unwrap();
    let (table, count, strings) = (n(0x28, 8) as usize, n(0x3C, 2) as usize, n(0x3E, 2) as usize);
    let section = |i: usize| {
        let s = table + i * 0x40;
        (n(s, 4) as usize, n(s + 4, 4), n(s + 8, 8), n(s + 0x10, 8), n(s + 0x18, 8) as usize, n(s + 0x20, 8) as usize, n(s + 0x28, 4) as usize)
    };
    let page = |a: u64| (a + 0xFFF) & !0xFFF;
    let named: Vec<(String, _)> = (0..count).map(|i| (text(section(strings).4 + section(i).0), section(i))).collect();
    let end = named.iter().filter(|s| s.1 .2 & 2 != 0).map(|s| s.1 .3 + s.1 .5 as u64).max().unwrap();
    let mut mem = vec![0u8; (page(end) - IMAGE) as usize];
    let (mut functions, mut objects, mut slots) = (BTreeMap::new(), BTreeMap::new(), Vec::new());
    for (_, s) in &named {
        let (_, kind, flags, addr, at, size, link) = *s;
        if flags & 2 != 0 && kind != 8 {
            let to = (addr - IMAGE) as usize;
            mem[to..to + size].copy_from_slice(&elf[at..at + size]);
        }
        if kind == 2 {
            for y in (at..at + size).step_by(24) {
                let (name, value) = (text(section(link).4 + n(y, 4) as usize), n(y + 8, 8));
                match elf[y + 4] & 15 {
                    2 if n(y + 6, 2) != 0 => drop(functions.insert(value, name)),
                    1 => drop(objects.insert(name, value)),
                    _ => {}
                }
            }
        }
    }
    for (_, s) in named.iter().filter(|s| s.1 .1 == 4 && s.1 .2 & 2 != 0) {
        for r in (s.4..s.4 + s.5).step_by(24) {
            let slot = n(r, 8);
            assert_eq!(n(r + 8, 8), 1027, "a relocation at {slot:#x} that is not relative");
            mem[(slot - IMAGE) as usize..][..8].copy_from_slice(&elf[r + 16..r + 24]);
            slots.push(slot);
        }
    }
    let of = |name: &str| named.iter().find(|s| s.0 == name).unwrap_or_else(|| panic!("no {name}")).1;
    let (code, data) = (of(".text"), of(".data"));
    let bounds = [code.3, page(code.3 + code.5 as u64), data.3, page(end)];
    let segments = [".text", ".rodata", ".data"].iter().zip(bounds.windows(2)).map(|(n, b)| Segment { name: n.to_string(), addr: b[0], size: b[1] - b[0] }).collect();
    Program { mem, segments, functions: functions.into_iter().collect(), objects, slots }
}

struct Build<'a> {
    callers: &'a [&'a str],
    callees: &'a [&'a str],
    flags: &'a [&'a str],
    host: &'a str,
}

/// what every program of a test shares: its sources, its cases and their names, and the host's side of it compiled
struct Sources {
    dir: PathBuf,
    root: PathBuf,
    callers: Vec<PathBuf>,
    callees: Vec<PathBuf>,
    cases: Vec<String>,
    native: Vec<PathBuf>,
    boundary: Boundary,
}

fn sources(name: &str, seed: u64) -> Sources {
    let here = Path::new(env!("CARGO_MANIFEST_DIR"));
    let dir = std::env::temp_dir().join(format!("ounce_lift_abi_{name}_{}", std::process::id()));
    let _ = std::fs::remove_dir_all(&dir);
    std::fs::create_dir_all(&dir).unwrap();
    let abi = here.join("tests/abi");
    let (head, callees, callers, random) = signatures(seed, 12, 32);
    for (file, text) in [("random.h", head), ("random_callees.cpp", callees), ("random_callers.cpp", callers)] {
        std::fs::write(dir.join(file), text).unwrap();
    }
    let b = boundary(seed ^ 0x5555, 24, &dir.join("boundary.h"));
    let files = [
        ("boundary_functions.h", &b.head),
        ("boundary_guest.cpp", &b.guest),
        ("boundary_native.cpp", &b.native),
        ("boundary_callers.cpp", &b.callers),
        ("boundary_direct.cpp", &b.direct),
        ("boundary.h", &b.header),
        ("boundary_host.cpp", &b.host),
    ];
    for (file, text) in files {
        std::fs::write(dir.join(file), text).unwrap();
    }
    let written = std::fs::read_to_string(abi.join("callers.cpp")).unwrap();
    let mut cases: Vec<String> = written.lines().filter_map(|l| Some(l.strip_prefix("CASE(")?.split_once(')')?.0.to_string())).collect();
    cases.extend(random);
    cases.extend(b.cases.iter().cloned());
    let mut s = Sources {
        root: here.join("../.."),
        callers: vec![abi.join("callers.cpp"), dir.join("random_callers.cpp"), dir.join("boundary_callers.cpp")],
        callees: vec![abi.join("callees.cpp"), dir.join("random_callees.cpp"), dir.join("boundary_guest.cpp")],
        cases,
        native: Vec::new(),
        boundary: b,
        dir,
    };
    let own = [s.dir.join("boundary_native.cpp"), s.dir.join("boundary_direct.cpp")];
    for (i, f) in s.callers.iter().chain(s.callees.iter().filter(|f| !f.ends_with("boundary_guest.cpp"))).chain(&own).enumerate() {
        let o = s.dir.join(format!("native{i}.o"));
        run(Command::new("clang++").args(["-std=c++20", "-O1", "-fPIE", "-ffp-contract=off", "-w", "-c", "-I"]).arg(&abi).arg("-I").arg(&s.dir).arg(f).arg("-o").arg(&o));
        s.native.push(o);
    }
    s
}

/// the program as b's compilers make it, lifted and run against the host's own; panics where they differ
fn check(s: &Sources, name: &str, b: &Build) {
    let dir = s.dir.join(name);
    std::fs::create_dir_all(&dir).unwrap();
    let abi = Path::new(env!("CARGO_MANIFEST_DIR")).join("tests/abi");
    let mut objects = Vec::new();
    let runtime = [abi.join("runtime.cpp")];
    for (compiler, files) in [(b.callers, &s.callers[..]), (b.callees, &s.callees[..]), (b.callees, &runtime[..])] {
        for f in files {
            let o = dir.join(format!("guest{}.o", objects.len()));
            run(Command::new(compiler[0]).args(&compiler[1..]).args(CROSS).args(b.flags).arg("-I").arg(&abi).arg("-I").arg(&s.dir).arg(f).arg("-o").arg(&o));
            objects.push(o);
        }
    }
    let elf = dir.join("guest.elf");
    run(Command::new("aarch64-linux-gnu-ld").args(["-pie", "--no-dynamic-linker", "-z", "norelro", "-e", "0", "-T"]).arg(abi.join("image.ld")).args(&objects).arg("-o").arg(&elf));
    let p = read(&std::fs::read(&elf).unwrap());

    let entry = |mangled: &str| p.functions.iter().find(|f| f.1 == mangled || (mangled.starts_with("_Z") && f.1.starts_with(mangled))).unwrap_or_else(|| panic!("{name}: no {mangled}")).0;
    let guest_entry = |f: &str| entry(&format!("_Z{}{f}", f.len()));
    // (the generator's files, as ounce tool boundary writes them with the label file's addresses)
    let labels: Vec<Label> = s.boundary.labels.iter().filter(|l| !l.1.starts_with("Code")).map(|l| Label { address: guest_entry(&l.1), name: l.0.clone(), note: String::new() }).collect();
    let decls = generator::parse_scan(&s.boundary.scan, Path::new("/")).and_then(|d| generator::resolve(d, Some(&labels), None)).unwrap_or_else(|e| panic!("{name}: {e}"));
    std::fs::write(dir.join("guest_calls.cpp"), generator::cpp(&decls, false, false)).unwrap();
    let inventory = [("boundary.tsv".to_string(), generator::inventory(&decls))];

    let base = Base::synthetic_image(IMAGE, p.mem.clone(), p.segments, p.functions.iter().map(|f| f.0).collect(), &p.functions, p.slots, &inventory, &s.root).unwrap();
    let pa = base.patches(&base.ps).unwrap();
    let targets: HashSet<u64> = pa.parts.code_targets.iter().copied().collect();
    let mut files: Vec<PathBuf> = Vec::new();
    let mut write = |name: String, bytes: Vec<u8>| {
        files.push(dir.join(name));
        std::fs::write(files.last().unwrap(), bytes).unwrap();
    };
    for (i, part) in pa.parts.parts.iter().enumerate() {
        let mut w = Worker::default();
        let l = lift_part(&mut w, &pa.meta, base.img.base, &targets, &pa.callees, part, false, &pa.names.fns, &[]);
        assert!(l.skipped.is_empty(), "{name}: {:?}", l.skipped);
        write(format!("guest{i}.ll"), [&l.head[..], &w.body[..]].concat());
    }
    // (as pipeline.rs writes them)
    let functions: Vec<u64> = base.plan.bodies.iter().map(|b| b.entry).collect();
    let formed: Vec<u64> = pa.parts.parts.iter().flat_map(|p| p.functions.iter().flat_map(|f| f.code_sites.iter().map(|s| s.1))).collect();
    let code = gen::code_fns(&base.img, &base.facts, &functions, &formed);
    write("table.ll".into(), gen::table_ll(&code).into_bytes());
    write("code_slots.ll".into(), gen::code_slots_ll(&base.img, &base.facts, &functions, &code).into_bytes());
    write("data_slots.ll".into(), gen::data_slots_ll(&base.img, &base.facts, &functions).into_bytes());

    let mut h = format!(
        "#pragma once\n#include <cstdint>\n#include \"cases.h\"\nconstexpr uint64_t kImageBase = {IMAGE:#x}, kImageSize = {:#x}, kGuestOut = {:#x};\n",
        p.mem.len(),
        p.objects["g_pOut"]
    );
    for f in ["SumAll", "SumFractions", "Untouched", "TailLarge", "Scale"] {
        let e = guest_entry(f);
        writeln!(h, "extern \"C\" void f_{e:08x}();\ninline const uint64_t g_{f} = reinterpret_cast<uint64_t>(&f_{e:08x});").unwrap();
    }
    let mut table = String::from("struct Case { const char* pName; uint64_t lifted; void (*pNative)(const HostFunctions&); };\ninline const Case kCases[] = {\n");
    for c in &s.cases {
        let e = entry(&format!("case_{c}"));
        writeln!(h, "extern \"C\" void f_{e:08x}();\nextern \"C\" void case_{c}(const HostFunctions&);").unwrap();
        writeln!(table, "    {{\"{c}\", reinterpret_cast<uint64_t>(&f_{e:08x}), case_{c}}},").unwrap();
    }
    table += "};\nstruct HostCase { const char* pName; void (*pLifted)(); void (*pNative)(); };\ninline const HostCase kHostCases[] = {\n";
    let mut lifted_names = String::from("#pragma once\n#include <cstdint>\n");
    for c in &s.boundary.host_cases {
        writeln!(h, "void host_{c}();\nvoid direct_{c}();").unwrap();
        writeln!(table, "    {{\"{c}\", host_{c}, direct_{c}}},").unwrap();
        if c.starts_with("Code") {
            let e = guest_entry(c);
            writeln!(lifted_names, "extern \"C\" void f_{e:08x}();\ninline const uint64_t g_{c} = reinterpret_cast<uint64_t>(&f_{e:08x});").unwrap();
        }
    }
    std::fs::write(dir.join("cases_table.h"), h + &table + "};\n").unwrap();
    std::fs::write(dir.join("lifted_names.h"), lifted_names).unwrap();
    std::fs::write(dir.join("image.bin"), &p.mem).unwrap();

    let guest = s.root.join("libs/src/guest");
    let exe = dir.join("abi");
    // (the host's side of the boundary: the generated code, the patches' functions and the calls)
    let mut generated = Vec::new();
    for f in [dir.join("guest_calls.cpp"), s.dir.join("boundary_host.cpp")] {
        let o = dir.join(format!("host{}.o", generated.len()));
        let mut c = Command::new("clang++");
        c.args([b.host, "-march=x86-64-v3", "-ffp-contract=off", "-std=c++2b", "-fno-exceptions", "-fno-rtti", "-fPIE", "-DHOST_SIDE", "-w", "-c"]);
        for i in [&abi, &dir, &s.dir, &s.root.join("libs/include")] {
            c.arg("-I").arg(i);
        }
        run(c.arg(f).arg("-o").arg(&o));
        generated.push(o);
    }
    let mut c = Command::new("clang++");
    // (x86-64-v3: what ounce build compiles the lifted code for)
    c.args([b.host, "-march=x86-64-v3", "-ffp-contract=off", "-std=c++2b", "-Wno-override-module", "-fno-exceptions", "-fno-rtti", "-ftls-model=initial-exec", "-pie", "-fPIE"]);
    for i in [&abi, &dir, &s.root.join("libs/include"), &guest, &s.root.join("third_party/a64-kit/rt")] {
        c.arg("-I").arg(i);
    }
    c.arg(abi.join("host.cpp")).arg(guest.join("guest_CodePointers.cpp")).arg(guest.join("guest_Call.cpp")).args(&files).args(&generated).args(&s.native).arg("-o").arg(&exe);
    run(&mut c);
    let said = run(Command::new(&exe).arg(dir.join("image.bin")));
    assert!(said.contains(&format!("{} cases", s.cases.len() + s.boundary.host_cases.len())), "{name}: {said}");
}

fn check_all(test: &str, seed: u64, builds: &[(&str, Build)]) {
    // (ABI_SEED=<n>: other signatures)
    let seed = std::env::var("ABI_SEED").map_or(seed, |s| seed.wrapping_add(s.parse::<u64>().expect("ABI_SEED").wrapping_mul(0x1234_5678_9ABC_DEF1)));
    if let Some(p) = ["clang++", "aarch64-linux-gnu-ld"].iter().find(|p| !has(p)) {
        eprintln!("no {p}: the lifted code is not run");
        return;
    }
    let s = sources(test, seed);
    let gcc = has(GCC[0]);
    let failed: Vec<String> = std::thread::scope(|scope| {
        let runs: Vec<_> = builds
            .iter()
            .filter(|(name, b)| {
                let left_out = !gcc && (b.callers == GCC || b.callees == GCC);
                if left_out {
                    eprintln!("no {}: {name} is left out", GCC[0]);
                }
                !left_out
            })
            .map(|(name, b)| (name, scope.spawn(|| check(&s, name, b))))
            .collect();
        runs.into_iter()
            .filter_map(|(name, r)| r.join().err().map(|e| format!("== {name}: {}", e.downcast_ref::<String>().cloned().unwrap_or_else(|| "panicked".into()))))
            .collect()
    });
    assert!(failed.is_empty(), "{} of {} programs ({}):\n{}", failed.len(), builds.len(), s.dir.display(), failed.join("\n"));
    if std::env::var_os("ABI_KEEP").is_none() {
        std::fs::remove_dir_all(&s.dir).unwrap();
    }
}

#[test]
fn one_compiler() {
    check_all(
        "one",
        0x9E37_79B9_7F4A_7C15,
        &[
            ("gcc_O0", Build { callers: GCC, callees: GCC, flags: &["-O0", "-fPIC"], host: "-O1" }),
            ("gcc_O2", Build { callers: GCC, callees: GCC, flags: &["-O2", "-fPIE"], host: "-O2" }),
            ("clang_O0", Build { callers: CLANG, callees: CLANG, flags: &["-O0", "-fPIE"], host: "-O2" }),
            ("clang_O2", Build { callers: CLANG, callees: CLANG, flags: &["-O2", "-fPIC"], host: "-O0" }),
        ],
    );
}

#[test]
fn two_compilers() {
    check_all(
        "two",
        0xD1B5_4A32_D192_ED03,
        &[
            ("gcc_calls_clang_O1", Build { callers: GCC, callees: CLANG, flags: &["-O1", "-fPIE"], host: "-O1" }),
            ("clang_calls_gcc_O1", Build { callers: CLANG, callees: GCC, flags: &["-O1", "-fPIC"], host: "-O0" }),
            ("gcc_calls_clang_O3", Build { callers: GCC, callees: CLANG, flags: &["-O3", "-fPIC", "-fomit-frame-pointer"], host: "-O3" }),
            ("clang_calls_gcc_Os", Build { callers: CLANG, callees: GCC, flags: &["-Os", "-fPIE"], host: "-O2" }),
        ],
    );
}

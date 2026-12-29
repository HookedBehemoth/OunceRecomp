//! Calls as compilers make them, C++ -> AArch64 -> LLVM IR -> x86-64: tests/abi's cases (written by hand, and functions of
//! random signatures) compiled by GCC and clang for AArch64, the callers and the callees by either, linked as a module of
//! the console's is laid out, lifted, compiled for the host and run by abi/host.cpp beside the same source as the host's
//! compiler makes it. What the two write must be the same. Without a cross compiler on the PATH a program is left out, and
//! the test says so. ABI_KEEP=1 keeps the folders, ABI_SEED=<n> makes other signatures.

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

/// abi.h's types: a member's kind each (w a whole number, x a u128, f a fraction)
const TYPES: &[(&str, &str)] = &[
    ("bool", "b"), ("u8", "w"), ("s8", "w"), ("u16", "w"), ("s16", "w"), ("u32", "w"), ("s32", "w"), ("u64", "w"), ("s64", "w"), ("u128", "x"), ("f32", "f"),
    ("f64", "f"), ("v4f", "ffff"), ("v2u", "ww"), ("B1", "w"), ("B3", "www"), ("W2", "ww"), ("W3", "www"), ("X2", "ww"), ("Q1", "ww"), ("X3", "www"),
    ("F1", "f"), ("F2", "ff"), ("F3", "fff"), ("F4", "ffff"), ("D2", "ff"), ("D3", "fff"), ("D4", "ffff"), ("V2", "ffffffff"), ("FU", "fw"), ("DU", "fw"),
    ("F5", "fffff"),
];
/// those a variable argument can have (C promotes the narrow ones; no V2: GCC 15.2's -O2 reads one that va_arg takes from the
/// registers out of stack that it never wrote)
const VARIABLE: &[&str] = &["u32", "s32", "u64", "s64", "u128", "f64", "v4f", "v2u", "B3", "W2", "W3", "X2", "Q1", "X3", "F2", "F3", "F4", "D2", "D3", "D4", "DU", "F5"];

fn value(r: &mut Random, name: &str) -> String {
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
    let written = std::fs::read_to_string(abi.join("callers.cpp")).unwrap();
    let mut cases: Vec<String> = written.lines().filter_map(|l| Some(l.strip_prefix("CASE(")?.split_once(')')?.0.to_string())).collect();
    cases.extend(random);
    let mut s = Sources {
        root: here.join("../.."),
        callers: vec![abi.join("callers.cpp"), dir.join("random_callers.cpp")],
        callees: vec![abi.join("callees.cpp"), dir.join("random_callees.cpp")],
        cases,
        native: Vec::new(),
        dir,
    };
    for (i, f) in s.callers.iter().chain(&s.callees).enumerate() {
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

    let base = Base::synthetic_image(IMAGE, p.mem.clone(), p.segments, p.functions.iter().map(|f| f.0).collect(), &p.functions, p.slots, &[], &s.root).unwrap();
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

    let entry = |mangled: &str| p.functions.iter().find(|f| f.1 == mangled || (mangled.starts_with("_Z") && f.1.starts_with(mangled))).unwrap_or_else(|| panic!("{name}: no {mangled}")).0;
    let mut h = format!(
        "#pragma once\n#include <cstdint>\n#include \"cases.h\"\nconstexpr uint64_t kImageBase = {IMAGE:#x}, kImageSize = {:#x}, kGuestOut = {:#x};\n",
        p.mem.len(),
        p.objects["g_pOut"]
    );
    for f in ["SumAll", "SumFractions", "Untouched", "TailLarge", "Scale"] {
        let e = entry(&format!("_Z{}{f}", f.len()));
        writeln!(h, "extern \"C\" void f_{e:08x}();\ninline const uint64_t g_{f} = reinterpret_cast<uint64_t>(&f_{e:08x});").unwrap();
    }
    let mut table = String::from("struct Case { const char* pName; uint64_t lifted; void (*pNative)(const HostFunctions&); };\ninline const Case kCases[] = {\n");
    for c in &s.cases {
        let e = entry(&format!("case_{c}"));
        writeln!(h, "extern \"C\" void f_{e:08x}();\nextern \"C\" void case_{c}(const HostFunctions&);").unwrap();
        writeln!(table, "    {{\"{c}\", reinterpret_cast<uint64_t>(&f_{e:08x}), case_{c}}},").unwrap();
    }
    std::fs::write(dir.join("cases_table.h"), h + &table + "};\n").unwrap();
    std::fs::write(dir.join("image.bin"), &p.mem).unwrap();

    let guest = s.root.join("libs/src/guest");
    let exe = dir.join("abi");
    let mut c = Command::new("clang++");
    // (x86-64-v3: what ounce build compiles the lifted code for)
    c.args([b.host, "-march=x86-64-v3", "-ffp-contract=off", "-std=c++2b", "-Wno-override-module", "-fno-exceptions", "-fno-rtti", "-ftls-model=initial-exec", "-pie", "-fPIE"]);
    for i in [&abi, &dir, &s.root.join("libs/include"), &guest, &s.root.join("third_party/a64-kit/rt")] {
        c.arg("-I").arg(i);
    }
    c.arg(abi.join("host.cpp")).arg(guest.join("guest_CodePointers.cpp")).args(&files).args(&s.native).arg("-o").arg(&exe);
    run(&mut c);
    let said = run(Command::new(&exe).arg(dir.join("image.bin")));
    assert!(said.contains(&format!("{} cases", s.cases.len())), "{name}: {said}");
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

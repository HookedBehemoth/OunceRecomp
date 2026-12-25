//! `ounce nvn <game> [--section <letter>] [--write] [--why <label>]`: which game functions still call NVN, and which of
//! them did so in the tests (docs/graphics/seam/nvn-ownership.md). The plain command and `--section` only read the table
//! (docs/graphics/seam/nvn-ownership.tsv): each section's totals, or one section's rows. `--write` and `--why` count: Read from the tools/re export of the game (work/re/oot/export: the image,
//! the lift's function bodies, PLT stubs and symbols) and libs' side of the boundary, then joined with the coverage
//! runs' call sites (libs/src/ounce/ounce_Coverage.cpp's nvn_calls.tsv, `ounce coverage <game>`).
//!
//! - **The procs.** The game looks every NVN function up by its name and keeps it in a slot (nvn_procs_load): a
//!   function that loads a name string's address and stores the result of the call after it to a fixed address
//!   (tools/re's find_procs, the same walk).
//! - **Who calls one.** Each function's instructions in address order, with the values ADRP, ADR, ADD, MOV and LDR give
//!   a register: a load from a slot (directly, or through the GOT's word that holds the slot's address) is a call of
//!   that proc; so is a BL to a PLT stub of an NVN symbol. A function whose only use is a load it never calls counts
//!   too, as the first count did.
//! - **What is libs'.** A function libs replaces (a replace row of the inventory, work/<game>/boundary.tsv, a PATCH_FUNC of
//!   games/<game>/patches without orig) never runs as the game's, nor does a cut (docs/graphics/seam/nvn-cuts.tsv).
//!   What may run is what is reached from the roots (what libs calls or hooks, functions nothing names, tables no code
//!   names) by calls (BL, a B to an entry), addresses taken (ADRP+ADD, ADR) and the tables of code pointers that the
//!   functions reached name, directly or through a structure that points into them.
//! - **What ran.** A coverage run counts each proc call's guest return address. The function that holds the call
//!   (the address before it) called NVN in that test. A return address in no listed function is named in the summary.
//!
//! The table's section and libs evidence columns are people's: they are kept by address from the file it rewrites
//! (a new row's are "?" and "-"). `--write` writes the table and nothing else.

use crate::commands::game_args;
use crate::fail;
use crate::lint::ports::{export_dir, read_labels};
use ounce_core::layout::Kind;
use std::collections::{BTreeMap, BTreeSet, HashMap, HashSet};
use std::fmt::Write as _;
use std::path::{Path, PathBuf};

const TABLE: &str = "docs/graphics/seam/nvn-ownership.tsv";
/// (the section of a row the first count, read by hand at 06e9a3835, found reached only from libs' code, through tables
/// and listeners libs answers itself that this walk cannot follow; kept as libs' while no coverage run sees it call)
const FIRST_COUNT: &str = "libs (first count)";
const HEADER: &str = "# Game functions that call NVN, written by ounce nvn --write (docs/graphics/seam/nvn-ownership.md): section and libs evidence are kept by address, the rest is computed\n";
const COLUMNS: [&str; 11] = [
    "address", "name", "nvn procs (without nvn)", "instructions", "caller count", "callers (* = replaced by libs)",
    "pointers to it", "owner", "section", "tests where it called NVN", "libs evidence",
];
/// The sections of docs/graphics/seam/nvn-ownership.md: the letter, the table's section column, what it covers
const SECTIONS: [(char, &str, &str); 25] = [
    ('A', "submit", "submit, waits, command memory"),
    ('B', "present", "present, window, display buffers"),
    ('C', "resolution", "resolution and GPU timing"),
    ('D', "views", "view, environment and light blocks"),
    ('E', "foliage", "foliage and the GPU cull lists"),
    ('F', "terrain", "terrain"),
    ('G', "effects", "effects (Vfx3)"),
    ('H', "cull", "CPU cull and occlusion queries"),
    ('I', "models", "models, skeletons, instances"),
    ('J', "shape lists", "shape lists recorded ahead"),
    ('K', "mesh data", "vertex and index data"),
    ('L', "block helpers", "uniform and storage block helpers"),
    ('M', "pools", "memory pools and heaps"),
    ('N', "descriptors", "descriptor pools, texture views, samplers"),
    ('O', "programs", "shader programs"),
    ('P', "textures", "textures: load, streaming, texel writes"),
    ('Q', "water and sky", "water, fluid, fog and sky"),
    ('R', "probes", "light probes and bake records"),
    ('S', "shadows", "local shadows"),
    ('T', "2d", "2D: layouts, text, HUD"),
    ('U', "leftover draws", "leftover draws and draw helpers"),
    ('V', "upscaler", "upscaler network (NDSR)"),
    ('W', "movie", "movie drawing"),
    ('X', "captures", "save picture and captures"),
    ('Y', "boot", "device, queues, boot"),
];

/// A row of the table as written: its columns by name
struct TableRow(HashMap<String, String>);

impl TableRow {
    fn get(&self, c: &str) -> &str {
        self.0.get(c).map_or("-", String::as_str)
    }
    fn size(&self) -> u64 {
        self.get("instructions").parse().unwrap_or(0)
    }
    /// called NVN in a coverage run
    fn ran(&self) -> bool {
        !matches!(self.get("tests where it called NVN"), "-" | "not run" | "")
    }
}

fn read_table(text: &str) -> Vec<TableRow> {
    let mut lines = text.lines().filter(|l| !l.starts_with('#'));
    let Some(header) = lines.next() else { return Vec::new() };
    let cols: Vec<&str> = header.split('\t').collect();
    lines.map(|l| TableRow(cols.iter().zip(l.split('\t')).map(|(c, v)| (c.to_string(), v.to_string())).collect())).collect()
}

/// (functions, instructions, of them called NVN in a test: functions, instructions)
fn totals<'a>(rows: impl Iterator<Item = &'a TableRow>) -> (usize, u64, usize, u64) {
    rows.fold((0, 0, 0, 0), |(n, s, rn, rs), r| if r.ran() { (n + 1, s + r.size(), rn + 1, rs + r.size()) } else { (n + 1, s + r.size(), rn, rs) })
}

/// Each section's totals, from the table: the rows libs' by the first count are apart
fn totals_report(text: &str, from: &str) -> String {
    let rows = read_table(text);
    let mut out = format!("nvn: section: functions / instructions left; of them called NVN in a test ({from})\n");
    let line = |out: &mut String, name: &str, t: (usize, u64, usize, u64)| {
        writeln!(out, "  {name:<60} {:>4} / {:>7}; ran {:>3} / {:>7}", t.0, t.1, t.2, t.3).unwrap();
    };
    for (letter, section, what) in SECTIONS {
        line(&mut out, &format!("{letter}. {what} ({section})"), totals(rows.iter().filter(|r| r.get("section") == section)));
    }
    let known: HashSet<&str> = SECTIONS.iter().map(|s| s.1).chain([FIRST_COUNT]).collect();
    let mut other: BTreeSet<&str> = rows.iter().map(|r| r.get("section")).filter(|s| !known.contains(s)).collect();
    for s in std::mem::take(&mut other) {
        line(&mut out, &format!("{s} (no section of the page)"), totals(rows.iter().filter(|r| r.get("section") == s)));
    }
    line(&mut out, "all left", totals(rows.iter().filter(|r| r.get("section") != FIRST_COUNT)));
    line(&mut out, FIRST_COUNT, totals(rows.iter().filter(|r| r.get("section") == FIRST_COUNT)));
    out
}

/// One section's rows, from the table, largest first, and its totals. `which`: its letter or its section column
fn section_report(text: &str, which: &str) -> Result<String, String> {
    let (letter, section, what) = SECTIONS
        .iter()
        .find(|s| which.eq_ignore_ascii_case(&s.0.to_string()) || which == s.1)
        .copied()
        .ok_or_else(|| format!("nvn: --section {which}? (a letter A..Y of docs/graphics/seam/nvn-ownership.md)"))?;
    let rows = read_table(text);
    let mut rows: Vec<&TableRow> = rows.iter().filter(|r| r.get("section") == section).collect();
    rows.sort_by(|a, b| b.size().cmp(&a.size()).then_with(|| a.get("address").cmp(b.get("address"))));
    let t = totals(rows.iter().copied());
    let mut out = String::new();
    writeln!(out, "nvn: {letter}. {what} (section {section:?}): {} functions / {} instructions left; {} / {} called NVN in a test", t.0, t.1, t.2, t.3).unwrap();
    for r in rows {
        writeln!(out, "{} {} ({} instructions): {}", r.get("name"), r.get("address"), r.size(), r.get("owner")).unwrap();
        writeln!(out, "  callers (* libs'): {}", r.get("callers (* = replaced by libs)")).unwrap();
        writeln!(out, "  tests: {}", r.get("tests where it called NVN")).unwrap();
        if r.get("libs evidence") != "-" {
            writeln!(out, "  note: {}", r.get("libs evidence")).unwrap();
        }
    }
    Ok(out)
}

/// The export of tools/re (ounce-lift re-export): the image from its base, the code ranges, the function bodies as runs
/// of consecutive instructions, the PLT stubs and the symbols
struct Export {
    base: u64,
    mem: Vec<u8>,
    code: Vec<(u64, u64)>,
    entries: Vec<u64>,
    /// (each function's runs: offs[k]..offs[k + 1] of runs)
    offs: Vec<usize>,
    runs: Vec<(u64, u64)>,
    /// (the runs by start: start, length, function index)
    by_start: Vec<(u64, u64, u32)>,
    plt: HashMap<u64, u64>,
    /// (the BRs of jump tables)
    jt: HashSet<u64>,
    symbols: HashMap<u64, (String, String)>,
}

fn read_export(dir: &Path) -> Export {
    let read = |n: &str| std::fs::read(dir.join(n)).unwrap_or_else(|e| fail(format!("{}: {e}", dir.join(n).display())));
    let text = |n: &str| String::from_utf8_lossy(&read(n)).into_owned();
    let hexval = |s: &str| u64::from_str_radix(s.trim_start_matches("0x"), 16).unwrap_or_else(|_| fail(format!("{}: {s:?}", dir.display())));
    let (mut base, mut code) = (0, Vec::new());
    for line in text("meta.tsv").lines() {
        let f: Vec<&str> = line.split('\t').collect();
        match f.as_slice() {
            ["base", a] => base = hexval(a),
            ["module", _, _, _, lo, hi] => code.push((hexval(lo), hexval(hi))),
            _ => {}
        }
    }
    let funcs = read("funcs.bin");
    let word = |k: usize| u64::from_le_bytes(funcs[8 * k..8 * k + 8].try_into().unwrap());
    let n = word(0) as usize;
    let entries: Vec<u64> = (1..=n).map(word).collect();
    let offs: Vec<usize> = (0..=n).map(|k| word(1 + n + k) as usize).collect();
    let first = 2 + 2 * n;
    let runs: Vec<(u64, u64)> = (0..offs[n]).map(|k| (word(first + 2 * k), word(first + 2 * k + 1))).collect();
    let mut by_start = Vec::with_capacity(runs.len());
    for f in 0..n {
        for &(s, l) in &runs[offs[f]..offs[f + 1]] {
            by_start.push((s, l, f as u32));
        }
    }
    by_start.sort_unstable();
    let mut plt = HashMap::new();
    for line in text("plt.tsv").lines() {
        let f: Vec<&str> = line.split('\t').collect();
        if f.len() >= 2 {
            plt.insert(hexval(f[0]), hexval(f[1]));
        }
    }
    let jt: HashSet<u64> = text("jt.tsv").lines().filter_map(|l| l.split('\t').next()).map(hexval).collect();
    let mut symbols = HashMap::new();
    for line in text("names.tsv").lines() {
        let f: Vec<&str> = line.split('\t').collect();
        if f.len() == 3 {
            symbols.entry(hexval(f[0])).or_insert_with(|| (f[1].to_string(), f[2].to_string()));
        }
    }
    Export { base, mem: read("image.bin"), code, entries, offs, runs, by_start, plt, jt, symbols }
}

impl Export {
    fn u32(&self, a: u64) -> u32 {
        let o = a.wrapping_sub(self.base) as usize;
        self.mem.get(o..o + 4).map_or(0, |b| u32::from_le_bytes(b.try_into().unwrap()))
    }
    fn u64(&self, a: u64) -> u64 {
        let o = a.wrapping_sub(self.base) as usize;
        self.mem.get(o..o + 8).map_or(0, |b| u64::from_le_bytes(b.try_into().unwrap()))
    }
    fn in_image(&self, a: u64) -> bool {
        a >= self.base && a - self.base < self.mem.len() as u64
    }
    fn in_code(&self, a: u64) -> bool {
        self.code.iter().any(|&(lo, hi)| lo <= a && a < hi)
    }
    /// the instructions of function k, in address order
    fn body(&self, k: usize) -> impl Iterator<Item = u64> + '_ {
        self.runs[self.offs[k]..self.offs[k + 1]].iter().flat_map(|&(s, n)| (0..n).map(move |i| s + 4 * i))
    }
    fn size(&self, k: usize) -> u64 {
        self.runs[self.offs[k]..self.offs[k + 1]].iter().map(|r| r.1).sum()
    }
    /// the functions whose body holds pc
    fn functions_of(&self, pc: u64) -> Vec<usize> {
        let i = self.by_start.partition_point(|r| r.0 <= pc);
        let mut out = Vec::new();
        for &(s, n, f) in self.by_start[i.saturating_sub(64)..i].iter().rev() {
            if s <= pc && pc < s + 4 * n {
                out.push(f as usize);
            }
        }
        out.sort_unstable();
        out.dedup();
        out
    }
}

// -- the instructions the walk reads (A64)

fn sext(v: u64, bits: u32) -> i64 {
    ((v << (64 - bits)) as i64) >> (64 - bits)
}
fn adrp(x: u32, pc: u64) -> Option<u64> {
    ((x & 0x9F00_0000) == 0x9000_0000).then(|| {
        let imm = sext((((x as u64 >> 5) & 0x7FFFF) << 2) | ((x as u64 >> 29) & 3), 21);
        (pc & !0xFFF).wrapping_add((imm << 12) as u64)
    })
}
fn adr(x: u32, pc: u64) -> Option<u64> {
    ((x & 0x9F00_0000) == 0x1000_0000).then(|| {
        let imm = sext((((x as u64 >> 5) & 0x7FFFF) << 2) | ((x as u64 >> 29) & 3), 21);
        pc.wrapping_add(imm as u64)
    })
}
/// a BL's or a B's target
fn branch(x: u32, pc: u64) -> u64 {
    pc.wrapping_add((sext((x & 0x03FF_FFFF) as u64, 26) * 4) as u64)
}
fn is_bl(x: u32) -> bool {
    (x & 0xFC00_0000) == 0x9400_0000
}
fn is_b(x: u32) -> bool {
    (x & 0xFC00_0000) == 0x1400_0000
}
fn is_blr(x: u32) -> bool {
    (x & 0xFFFF_FC1F) == 0xD63F_0000
}

#[derive(Clone, Copy, PartialEq)]
enum Val {
    /// an address
    Addr(u64),
    /// a proc's pointer, by its slot
    Proc(u64),
}

/// What one walk of a function found: the procs it loads (by slot), the slots it stores a proc to (a loader: the name
/// it was looked up by), and the function entries an ADRP+ADD or ADR makes (a pointer)
#[derive(Default)]
struct Walk {
    loads: BTreeSet<u64>,
    stores: Vec<(u64, u64)>,
    refs: Vec<u64>,
    /// (the addresses outside the code it makes: ADD, ADR, a GOT word's load)
    named: Vec<u64>,
}

/// The walk of tools/re's find_procs: the registers' values in address order. `names`: the proc names'
/// addresses (a call with one in x0 or x1 makes x0 that proc, by the name's address); `slots`: the slots
fn walk(ex: &Export, k: usize, names: &HashSet<u64>, slots: &HashMap<u64, String>, entries: &HashSet<u64>) -> Walk {
    let mut w = Walk::default();
    let mut val: [Option<Val>; 32] = [None; 32];
    for q in ex.body(k) {
        let x = ex.u32(q);
        let (rd, rn) = ((x & 31) as usize, ((x >> 5) & 31) as usize);
        if let Some(a) = adrp(x, q) {
            val[rd] = Some(Val::Addr(a));
        } else if let Some(a) = adr(x, q) {
            val[rd] = Some(Val::Addr(a));
            if entries.contains(&a) {
                w.refs.push(a);
            } else if !ex.in_code(a) {
                w.named.push(a);
            }
        } else if (x & 0xFF80_0000) == 0x9100_0000 {
            // ADD x, imm
            let v = val[rn];
            val[rd] = None;
            if let Some(Val::Addr(a)) = v {
                let a = a.wrapping_add(((x as u64 >> 10) & 0xFFF) << (12 * ((x >> 22) & 1)));
                val[rd] = Some(Val::Addr(a));
                if entries.contains(&a) {
                    w.refs.push(a);
                } else if !ex.in_code(a) {
                    w.named.push(a);
                }
            }
        } else if (x & 0xFFE0_FFE0) == 0xAA00_03E0 {
            // MOV x, x
            let v = val[((x >> 16) & 31) as usize];
            val[rd] = v;
        } else if (x & 0xFFC0_0000) == 0xF940_0000 {
            // LDR x, [xn, imm]
            let v = val[rn];
            val[rd] = None;
            if let Some(Val::Addr(b)) = v {
                let p = b.wrapping_add(((x as u64 >> 10) & 0xFFF) * 8);
                if slots.contains_key(&p) {
                    w.loads.insert(p);
                    val[rd] = Some(Val::Proc(p));
                } else {
                    w.named.push(p);
                    let t = ex.u64(p);
                    if ex.in_image(t) {
                        val[rd] = Some(Val::Addr(t));
                        if !ex.in_code(t) {
                            w.named.push(t);
                        }
                    }
                }
            }
        } else if (x & 0xFFC0_0000) == 0xA940_0000 {
            // LDP x, x, [xn, imm]
            let rt2 = ((x >> 10) & 31) as usize;
            let v = val[rn];
            val[rd] = None;
            val[rt2] = None;
            if let Some(Val::Addr(b)) = v {
                let p = b.wrapping_add((sext(((x >> 15) & 0x7F) as u64, 7) * 8) as u64);
                for (r, p) in [(rd, p), (rt2, p + 8)] {
                    if slots.contains_key(&p) {
                        w.loads.insert(p);
                        val[r] = Some(Val::Proc(p));
                    }
                }
            }
        } else if (x & 0xFFC0_0000) == 0xF900_0000 {
            // STR x, [xn, imm]
            if let (Some(Val::Proc(name)), Some(Val::Addr(b))) = (val[rd], val[rn]) {
                w.stores.push((b.wrapping_add(((x as u64 >> 10) & 0xFFF) * 8), name));
            }
        } else if is_bl(x) || is_blr(x) {
            // (a lookup by name: the name's address in x1 or x0 makes x0 that proc, keyed by the name's address)
            let name = [val[1], val[0]].into_iter().find_map(|v| match v {
                Some(Val::Addr(a)) if names.contains(&a) => Some(a),
                _ => None,
            });
            for v in val.iter_mut().take(19) {
                *v = None;
            }
            val[30] = None;
            if let Some(a) = name {
                val[0] = Some(Val::Proc(a));
            }
        } else if (x >> 25) & 5 == 4 && (x >> 22) & 1 == 0 {
            // (another store: no register written)
        } else if (x >> 26) & 7 == 5 {
            // (a branch)
        } else {
            val[rd] = None;
        }
    }
    w
}

/// An NVN symbol's proc name (nvnFoo, or a C++ one _Z<len>nvnFoo...)
fn nvn_symbol(sym: &str) -> Option<&str> {
    ounce_lift::eden::nvn_proc_name(sym)
}

/// libs' side, from the boundary's inventory (work/<game>/boundary.tsv, tables.rs) and the patches: the functions
/// replaced, hooked or wrapped, and called
pub(crate) struct LibsSide {
    replaced: HashSet<u64>,
    hooked: HashSet<u64>,
    called: HashSet<u64>,
}

fn libs_side(repo: &Path, game: &str) -> LibsSide {
    let dir = repo.join("games").join(game);
    let inventory = crate::tables::boundary(&ounce_core::layout::Layout::new(repo.to_path_buf(), game));
    let text = std::fs::read_to_string(&inventory).unwrap_or_else(|e| fail(format!("{}: {e}", inventory.display())));
    let mut s = LibsSide { replaced: HashSet::new(), hooked: HashSet::new(), called: HashSet::new() };
    for line in text.lines().filter(|l| !l.starts_with('#')) {
        let f: Vec<&str> = line.split('\t').collect();
        let Some(a) = f.get(2).and_then(|a| u64::from_str_radix(a.trim_start_matches("0x"), 16).ok()).filter(|&a| a != 0) else { continue };
        match f[0] {
            "replace" => s.replaced.insert(a),
            "hook" | "wrap" => s.hooked.insert(a),
            "guest_call" | "code" | "virtual_default" => s.called.insert(a),
            _ => false,
        };
    }
    // (a PATCH_FUNC that takes orig runs the game's body as it chooses: a wrap)
    let func = regex::Regex::new(r"(?m)^\s*PATCH_FUNC\(\s*0x([0-9a-fA-F]+)([^{;]*)\{").unwrap();
    let orig = regex::Regex::new(r"\borig\b").unwrap();
    let patches = dir.join("patches");
    for e in std::fs::read_dir(&patches).unwrap_or_else(|e| fail(format!("{}: {e}", patches.display()))).flatten() {
        let p = e.path();
        if p.extension().is_some_and(|x| x == "c" || x == "cpp") {
            let t = std::fs::read_to_string(&p).unwrap_or_default();
            for c in func.captures_iter(&t) {
                let a = u64::from_str_radix(&c[1], 16).unwrap();
                if orig.is_match(&c[2]) { s.hooked.insert(a) } else { s.replaced.insert(a) };
            }
        }
    }
    s
}

/// The functions that name the data word at a: code names a structure by its start, so the nearest address that code
/// names in the run of image addresses a ends (from 16 bytes before it); when no code names one, the words that point into that run, as deep as
/// depth (a table of tables). None: nothing names it that the walk sees (a structure it cannot follow)
fn data_namers(ex: &Export, words: &[(u64, u64)], named: &[(u64, u32)], a: u64, depth: u32) -> Option<Vec<usize>> {
    let mut start = a;
    while start > a.saturating_sub(8 * 512) && ex.in_image(ex.u64(start - 8)) {
        start -= 8;
    }
    // (the nearest address code names at or before a in that run: the start of the structure that holds a)
    let i = named.partition_point(|e| e.0 <= a);
    if let Some(&(n, _)) = named[..i].last().filter(|e| e.0 + 16 >= start) {
        let j = named.partition_point(|e| e.0 < n);
        return Some(named[j..].iter().take_while(|e| e.0 == n).map(|e| e.1 as usize).collect());
    }
    if depth == 0 {
        return None;
    }
    let i = words.partition_point(|w| w.0 < start);
    let mut out = Vec::new();
    for &(_, w) in words[i..].iter().take_while(|w| w.0 <= a) {
        out.extend(data_namers(ex, words, named, w, depth - 1)?);
    }
    (!out.is_empty()).then_some(out)
}

/// The cuts: functions the game still names that libs keeps from running, where no replace row says so (a
/// listener's slot libs answers itself): docs/graphics/seam/nvn-cuts.tsv, "<address>\t<label>\t<why>" a line
const CUTS: &str = "docs/graphics/seam/nvn-cuts.tsv";
fn read_cuts(repo: &Path) -> BTreeMap<u64, String> {
    let text = std::fs::read_to_string(repo.join(CUTS)).unwrap_or_else(|e| fail(format!("{CUTS}: {e}")));
    let mut out = BTreeMap::new();
    for line in text.lines().filter(|l| !l.starts_with('#') && !l.trim().is_empty()) {
        let f: Vec<&str> = line.split('\t').collect();
        let a = u64::from_str_radix(f[0].trim_start_matches("0x"), 16).unwrap_or_else(|_| fail(format!("{CUTS}: {line:?}")));
        out.insert(a, f.get(1).copied().unwrap_or("").to_string());
    }
    out
}

/// A row of the table
struct Row {
    entry: u64,
    name: String,
    procs: BTreeSet<String>,
    size: u64,
    callers: Vec<(String, bool)>,
    pointers: usize,
    owner: &'static str,
    section: String,
    tests: BTreeSet<String>,
    evidence: String,
}

/// The coverage runs' call sites: (test, return address, proc, calls)
fn read_sites(layout: &ounce_core::layout::Layout) -> Vec<(String, u64, String, u64)> {
    let mut out = Vec::new();
    let runs = layout.run_dir("x").parent().map(Path::to_path_buf).unwrap_or_default();
    let Ok(dirs) = std::fs::read_dir(&runs) else { return out };
    let mut dirs: Vec<PathBuf> = dirs.flatten().map(|e| e.path()).collect();
    dirs.sort();
    for d in dirs {
        let Some(test) = d.file_name().and_then(|n| n.to_str()).and_then(|n| n.strip_prefix("coverage-")).map(str::to_string) else { continue };
        let Ok(text) = std::fs::read_to_string(d.join("nvn_calls.tsv")) else { continue };
        for line in text.lines().filter(|l| !l.starts_with('#')) {
            let f: Vec<&str> = line.split('\t').collect();
            if let [lr, proc, calls] = f.as_slice() {
                if let (Ok(lr), Ok(calls)) = (u64::from_str_radix(lr, 16), calls.parse()) {
                    out.push((test.clone(), lr, proc.to_string(), calls));
                }
            }
        }
    }
    out
}

pub fn command(args: &[String]) {
    let (mut layout, game, rest) = game_args("nvn", args);
    layout.kind = Kind::Coverage;
    let (mut write, mut why, mut section) = (false, Vec::<String>::new(), None::<String>);
    let mut rest = rest.iter();
    while let Some(a) = rest.next() {
        match a.as_str() {
            "--write" => write = true,
            "--why" => why.push(rest.next().cloned().unwrap_or_else(|| fail("nvn: --why <label or address>"))),
            "--section" => section = Some(rest.next().cloned().unwrap_or_else(|| fail("nvn: --section <letter>"))),
            _ => fail(format!("nvn: what is {a}? (ounce help)")),
        }
    }
    let repo = ounce_core::games::root().unwrap_or_else(|e| fail(e));
    // (the plain command and --section read the table; --write and --why count)
    if !write && why.is_empty() {
        let text = std::fs::read_to_string(repo.join(TABLE)).unwrap_or_else(|e| fail(format!("{TABLE}: {e}")));
        match section {
            Some(s) => print!("{}", section_report(&text, &s).unwrap_or_else(|e| fail(e))),
            None => print!("{}", totals_report(&text, TABLE)),
        }
        return;
    }
    if section.is_some() {
        fail("nvn: --section reads the table; give it without --write or --why");
    }
    let Some(dir) = export_dir(&repo) else { fail("nvn: no tools/re export of the game (work/re/oot/export of the main checkout, or $OUNCE_WORK): run tools/re/re --game oot export") };
    let ex = read_export(&dir);
    let n = ex.entries.len();
    let index: HashMap<u64, usize> = ex.entries.iter().enumerate().map(|(k, &e)| (e, k)).collect();
    let entries: HashSet<u64> = ex.entries.iter().copied().collect();
    let (_, labels) = read_labels(&repo);
    let label_of: HashMap<u64, String> = labels.iter().map(|(l, &a)| (a, l.clone())).collect();
    let name_of = |a: u64| -> String {
        label_of.get(&a).cloned().or_else(|| ex.symbols.get(&a).map(|s| s.1.clone())).unwrap_or_else(|| format!("f_{a:08x}"))
    };

    // (the procs: the names in the image, the loaders that look them up, the slots they fill)
    let pat = regex::bytes::Regex::new(r"\x00(nvn[A-Z][A-Za-z0-9_]{2,80})\x00").unwrap();
    let mut proc_names: HashMap<u64, String> = HashMap::new();
    let mut at = 0;
    while let Some(m) = pat.captures_at(&ex.mem, at) {
        let g = m.get(1).unwrap();
        proc_names.insert(ex.base + g.start() as u64, String::from_utf8_lossy(g.as_bytes()).into_owned());
        at = g.end();
    }
    let pages: HashSet<u64> = proc_names.keys().map(|a| a & !0xFFF).collect();
    let name_set: HashSet<u64> = proc_names.keys().copied().collect();
    let mut loaders = BTreeSet::new();
    for &(lo, hi) in &ex.code {
        let mut q = lo;
        while q < hi {
            let x = ex.u32(q);
            if let Some(page) = adrp(x, q).filter(|p| pages.contains(p)) {
                let rd = x & 31;
                for j in 1..8 {
                    let y = ex.u32(q + 4 * j);
                    if (y & 0xFF80_0000) == 0x9100_0000 && (y >> 5) & 31 == rd {
                        if proc_names.contains_key(&(page + ((y as u64 >> 10) & 0xFFF))) {
                            loaders.extend(ex.functions_of(q));
                        }
                        break;
                    }
                }
            }
            q += 4;
        }
    }
    let none = HashMap::new();
    let mut slots: HashMap<u64, String> = HashMap::new();
    for &k in &loaders {
        for (slot, name) in walk(&ex, k, &name_set, &none, &entries).stores {
            if let Some(p) = proc_names.get(&name) {
                slots.insert(slot, p.clone());
            }
        }
    }

    // (every function: the procs it loads or calls by a PLT stub, its callers, the pointers made in its code, the
    // data it names)
    let mut procs: Vec<BTreeSet<String>> = vec![BTreeSet::new(); n];
    let mut callers: Vec<BTreeSet<usize>> = vec![BTreeSet::new(); n];
    let mut code_refs: Vec<Vec<usize>> = vec![Vec::new(); n];
    let mut tails: Vec<Vec<usize>> = vec![Vec::new(); n];
    let mut named: Vec<(u64, u32)> = Vec::new();
    for k in 0..n {
        let w = walk(&ex, k, &name_set, &slots, &entries);
        for s in &w.loads {
            procs[k].insert(slots[s].clone());
        }
        for r in w.refs {
            if let Some(&t) = index.get(&r) {
                code_refs[t].push(k);
            }
        }
        named.extend(w.named.iter().map(|&a| (a, k as u32)));
        for q in ex.body(k) {
            let x = ex.u32(q);
            if !(is_bl(x) || is_b(x)) {
                continue;
            }
            let t = branch(x, q);
            let callee = ex.plt.get(&t).copied().unwrap_or(t);
            if is_bl(x) {
                if let Some(p) = ex.symbols.get(&callee).and_then(|s| nvn_symbol(&s.0)) {
                    procs[k].insert(p.to_string());
                }
            }
            if let Some(&c) = index.get(&t) {
                if c != k && (is_bl(x) || ex.entries[c] == t) {
                    callers[c].insert(k);
                    if !is_bl(x) {
                        tails[k].push(c);
                    }
                }
            }
        }
    }
    named.sort_unstable();
    named.dedup();
    let namers = |lo: u64, hi: u64| -> Vec<usize> {
        let i = named.partition_point(|e| e.0 < lo);
        named[i..].iter().take_while(|e| e.0 < hi).map(|e| e.1 as usize).collect()
    };

    // (the image's data: runs of words that each hold a code address (tables: vtables, callbacks), and the words
    // elsewhere that point into one. A table counts while code that runs names it, or a word names it that such code
    // names, or one that no code names (a structure the walk cannot follow): the rule of the first count)
    let mut tables: Vec<(u64, u64)> = Vec::new();
    let mut ptr_words: Vec<Vec<(u64, usize)>> = vec![Vec::new(); n];
    let mut data_words: Vec<(u64, u64)> = Vec::new();
    {
        let mut o = 0;
        let mut run: Option<u64> = None;
        while o + 8 <= ex.mem.len() {
            let a = ex.base + o as u64;
            let v = u64::from_le_bytes(ex.mem[o..o + 8].try_into().unwrap());
            let code = !ex.in_code(a) && ex.in_code(v);
            match (code, run) {
                (true, None) => run = Some(a),
                (false, Some(s)) => {
                    tables.push((s, a));
                    run = None;
                }
                _ => {}
            }
            if code {
                if let Some(&k) = index.get(&v) {
                    ptr_words[k].push((a, tables.len()));
                }
            } else if !ex.in_code(a) && ex.in_image(v) && !ex.in_code(v) && v != 0 {
                data_words.push((v, a));
            }
            o += 8;
        }
        if let Some(s) = run {
            tables.push((s, ex.base + ex.mem.len() as u64));
        }
    }
    data_words.sort_unstable();
    // (a table's namers: the functions that name an address in it (a vtable from 16 bytes before), or a word that
    // points into it; always: a word no code names points into it)
    let mut table_namers: Vec<Vec<usize>> = Vec::with_capacity(tables.len());
    let mut table_always = vec![false; tables.len()];
    for (t, &(s, e)) in tables.iter().enumerate() {
        let lo = s.saturating_sub(16);
        let mut fs = namers(lo, e);
        let i = data_words.partition_point(|w| w.0 < lo);
        for &(_, a) in data_words[i..].iter().take_while(|w| w.0 < e) {
            match data_namers(&ex, &data_words, &named, a, 3) {
                Some(by) => fs.extend(by),
                None => table_always[t] = true,
            }
        }
        fs.sort_unstable();
        fs.dedup();
        // (no code and no word names it: inside a larger structure (a table of {code, adjustment} pairs) that the
        // walk cannot follow)
        if fs.is_empty() {
            table_always[t] = true;
        }
        table_namers.push(fs);
    }

    // (what never runs as the game's: replaced, cut (`TABLE`'s cuts file), or reached only from what never
    // runs, to a fixed point)
    let libs = libs_side(&repo, &game.name);
    let cuts = read_cuts(&repo);
    let off: Vec<bool> = ex.entries.iter().map(|e| libs.replaced.contains(e) || cuts.contains_key(e)).collect();
    // (what may run as the game's: reached from a root by calls, addresses taken and tables named. The roots: what libs
    // calls or hooks, the functions nothing names (something the walk cannot see may), and the tables no code names)
    let mut callees: Vec<Vec<usize>> = vec![Vec::new(); n];
    let mut takes: Vec<Vec<usize>> = vec![Vec::new(); n];
    for k in 0..n {
        for &c in &callers[k] {
            callees[c].push(k);
        }
        for &c in &code_refs[k] {
            takes[c].push(k);
        }
    }
    let mut names_tables: Vec<Vec<usize>> = vec![Vec::new(); n];
    for (t, fs) in table_namers.iter().enumerate() {
        for &f in fs {
            names_tables[f].push(t);
        }
    }
    let mut in_table: Vec<Vec<usize>> = vec![Vec::new(); tables.len()];
    for (k, ws) in ptr_words.iter().enumerate() {
        for &(_, t) in ws {
            in_table[t].push(k);
        }
    }
    let mut live = vec![false; n];
    let mut live_table = vec![false; tables.len()];
    let mut stack: Vec<usize> = (0..n)
        .filter(|&k| {
            let e = ex.entries[k];
            libs.called.contains(&e) || libs.hooked.contains(&e) || (callers[k].is_empty() && code_refs[k].is_empty() && ptr_words[k].is_empty())
        })
        .collect();
    for t in 0..tables.len() {
        if table_always[t] {
            live_table[t] = true;
            stack.extend(&in_table[t]);
        }
    }
    while let Some(k) = stack.pop() {
        if off[k] || live[k] {
            continue;
        }
        live[k] = true;
        stack.extend(&callees[k]);
        stack.extend(&takes[k]);
        for &t in &names_tables[k] {
            if !live_table[t] {
                live_table[t] = true;
                stack.extend(&in_table[t]);
            }
        }
    }
    let gone: Vec<bool> = live.iter().map(|l| !l).collect();
    for w in &why {
        let a = labels.get(w).copied().or_else(|| u64::from_str_radix(w.trim_start_matches("0x").trim_start_matches("f_"), 16).ok()).unwrap_or_else(|| fail(format!("nvn: --why {w}?")));
        let Some(&k) = index.get(&a) else { fail(format!("nvn: {w} is no function entry")) };
        println!("why {} ({a:#x}): gone {}, procs {:?}", name_of(a), gone[k], procs[k]);
        for &c in &callers[k] {
            println!("  caller {} gone {}", name_of(ex.entries[c]), gone[c]);
        }
        for &c in &code_refs[k] {
            println!("  code ref in {} gone {}", name_of(ex.entries[c]), gone[c]);
        }
        for &(p, t) in &ptr_words[k] {
            let ns: Vec<String> = table_namers[t].iter().take(8).map(|&f| format!("{}{}", name_of(ex.entries[f]), if gone[f] { "*" } else { "" })).collect();
            println!("  word {p:#x} in table {:#x}..{:#x} live {} always {} named by {}", tables[t].0, tables[t].1, live_table[t], table_always[t], ns.join(" "));
            let (s, e) = tables[t];
            let i = data_words.partition_point(|w| w.0 < s.saturating_sub(16));
            for &(v, a) in data_words[i..].iter().take_while(|w| w.0 < e) {
                let by = data_namers(&ex, &data_words, &named, a, 3);
                println!("    pointed to ({v:#x}) by the word at {a:#x}: {}", by.map_or("nothing the walk sees".into(), |b| b.iter().map(|&f| name_of(ex.entries[f])).collect::<Vec<_>>().join(" ")));
            }
        }
    }
    let data_refs: Vec<usize> = (0..n).map(|k| ptr_words[k].iter().filter(|&&(_, t)| live_table[t]).count()).collect();

    // (the coverage runs' call sites, by function)
    let sites = read_sites(&layout);
    let mut tests_run: BTreeSet<String> = BTreeSet::new();
    let mut seen: HashMap<usize, BTreeSet<String>> = HashMap::new();
    let (mut libs_calls, mut lost): (u64, BTreeMap<u64, (BTreeSet<String>, u64)>) = (0, BTreeMap::new());
    // (functions the walk found no proc in that made calls: their procs)
    let mut found: BTreeMap<usize, BTreeSet<String>> = BTreeMap::new();
    for (test, lr, proc, calls) in &sites {
        tests_run.insert(test.clone());
        // (0: libs' calls (a context of their own); an address outside the game's code: the host's)
        if !ex.in_code(*lr) {
            libs_calls += calls;
            continue;
        }
        // (who made the call: a BLR there is the function's own call; a BL there called a function that jumps to the
        // proc (a BR, its return address the BL's), maybe through a few tail calls: the one of them with a BR)
        let site = lr.wrapping_sub(4);
        let x = ex.u32(site);
        let mut fs = Vec::new();
        if is_bl(x) {
            let t = branch(x, site);
            if let Some(&k) = index.get(&ex.plt.get(&t).copied().unwrap_or(t)) {
                let (mut level, mut chain) = (vec![k], Vec::new());
                for _ in 0..4 {
                    chain.extend(&level);
                    level = level.iter().flat_map(|&f| tails[f].iter().copied()).filter(|f| !chain.contains(f)).collect();
                }
                let jumps: Vec<usize> = chain.iter().copied().filter(|&f| ex.body(f).any(|q| (ex.u32(q) & 0xFFFF_FC1F) == 0xD61F_0000 && !ex.jt.contains(&q))).collect();
                fs = if jumps.is_empty() { vec![k] } else { jumps };
            }
        }
        if fs.is_empty() {
            fs = ex.functions_of(site);
        }
        for &k in &fs {
            if procs[k].is_empty() && !gone[k] {
                found.entry(k).or_default().insert(proc.clone());
            }
        }
        if fs.iter().all(|&k| gone[k]) {
            let e = lost.entry(*lr).or_default();
            e.0.insert(format!("{proc} ({test})"));
            e.1 += calls;
        }
        for k in fs {
            seen.entry(k).or_default().insert(test.clone());
        }
    }

    // (the table: kept columns by address)
    let table = repo.join(TABLE);
    let old = std::fs::read_to_string(&table).unwrap_or_default();
    let mut kept: HashMap<u64, (String, String)> = HashMap::new();
    for line in old.lines().filter(|l| !l.starts_with('#') && !l.starts_with("address")) {
        let f: Vec<&str> = line.split('\t').collect();
        if let Ok(a) = u64::from_str_radix(f[0], 16) {
            let col = |name: &str, old_at: usize| -> String {
                let hdr: Vec<&str> = old.lines().find(|l| l.starts_with("address")).unwrap_or("").split('\t').collect();
                let at = hdr.iter().position(|h| *h == name).unwrap_or(old_at);
                f.get(at).map_or("-".into(), |s| s.to_string())
            };
            kept.insert(a, (col("section", 8), col("libs evidence", 9)));
        }
    }
    let mut rows = Vec::new();
    for (&k, ps) in &found {
        procs[k] = ps.iter().map(|p| format!("{p}(run)")).collect();
    }
    for k in 0..n {
        if procs[k].is_empty() || gone[k] {
            continue;
        }
        let e = ex.entries[k];
        let cs: Vec<(String, bool)> = callers[k].iter().map(|&c| (name_of(ex.entries[c]), gone[c])).collect();
        let (section, evidence) = kept.get(&e).cloned().unwrap_or_else(|| ("?".into(), "-".into()));
        let ours = callers[k].iter().filter(|&&c| gone[c]).count();
        let owner = if section == FIRST_COUNT {
            FIRST_COUNT
        } else if libs.hooked.contains(&e) {
            "game, hooked by libs"
        } else if libs.called.contains(&e) {
            "game, called by libs"
        } else if ours > 0 {
            "partly"
        } else if evidence != "-" {
            "libs, not connected"
        } else {
            "game"
        };
        rows.push(Row {
            entry: e,
            name: name_of(e),
            procs: procs[k].iter().map(|p| p.trim_start_matches("nvn").to_string()).collect(),
            size: ex.size(k),
            callers: cs,
            pointers: data_refs[k] + code_refs[k].iter().filter(|&&c| !gone[c]).count(),
            owner,
            section,
            tests: seen.get(&k).cloned().unwrap_or_default(),
            evidence,
        });
    }

    // (the summary)
    let mut out = String::new();
    let total: u64 = rows.iter().map(|r| r.size).sum();
    let (fc_n, fc_size) = rows.iter().filter(|r| r.owner == FIRST_COUNT).fold((0, 0), |(n, s), r| (n + 1, s + r.size));
    let ran = rows.iter().filter(|r| !r.tests.is_empty());
    let (ran_n, ran_size) = ran.fold((0, 0), |(n, s), r| (n + 1, s + r.size));
    writeln!(out, "nvn: {} proc slots, {} loaders; {} game functions call NVN ({total} instructions), {fc_n} of them ({fc_size}) libs' by the first count; {} replaced or reached only from replaced code are left out",
        slots.len(), loaders.len(), rows.len(), (0..n).filter(|&k| !procs[k].is_empty() && gone[k]).count()).unwrap();
    if tests_run.is_empty() {
        writeln!(out, "nvn: no coverage runs (ounce coverage {} --exclusive): which of them run is not known", game.name).unwrap();
    } else {
        writeln!(out, "nvn: the coverage runs of {}: {ran_n} of them called NVN ({ran_size} instructions); libs' and the host's calls {libs_calls}", tests_run.iter().cloned().collect::<Vec<_>>().join(", ")).unwrap();
    }
    let mut by_owner: BTreeMap<&str, (usize, u64)> = BTreeMap::new();
    for r in &rows {
        let e = by_owner.entry(r.owner).or_default();
        e.0 += 1;
        e.1 += r.size;
    }
    for (o, (c, s)) in &by_owner {
        writeln!(out, "  owner {o}: {c} / {s}").unwrap();
    }
    for (lr, (what, calls)) in &lost {
        let f = ex.functions_of(lr.wrapping_sub(4));
        let names: Vec<String> = f.iter().map(|&k| format!("{} ({})", name_of(ex.entries[k]), if gone[k] { "left out as libs', but it ran" } else { "?" })).collect();
        writeln!(out, "  ran, though libs' (a cut or a replace is wrong): {lr:#x} in {}: {} calls of {}", if names.is_empty() { "no function".into() } else { names.join(", ") }, calls, what.iter().cloned().collect::<Vec<_>>().join(", ")).unwrap();
    }
    for r in rows.iter().filter(|r| r.owner == FIRST_COUNT && !r.tests.is_empty()) {
        writeln!(out, "  libs' by the first count, but it called NVN in {}: {} (give it a section)", r.tests.iter().cloned().collect::<Vec<_>>().join(" "), r.name).unwrap();
    }
    for (&k, ps) in &found {
        writeln!(out, "  found at run time only (the walk saw no proc): {} ({})", name_of(ex.entries[k]), ps.iter().cloned().collect::<Vec<_>>().join(" ")).unwrap();
    }
    print!("{out}");
    {
        let mut t = String::from(HEADER);
        t += &COLUMNS.join("\t");
        t.push('\n');
        for r in &rows {
            let mut cs: Vec<String> = r.callers.iter().take(6).map(|(c, g)| format!("{c}{}", if *g { "*" } else { "" })).collect();
            if r.callers.len() > 6 {
                cs.push(format!("+{}", r.callers.len() - 6));
            }
            let cs = if cs.is_empty() { "-".to_string() } else { cs.join("; ") };
            let tests = if tests_run.is_empty() { "not run".to_string() } else if r.tests.is_empty() { "-".to_string() } else { r.tests.iter().cloned().collect::<Vec<_>>().join(" ") };
            writeln!(t, "{:08x}\t{}\t{}\t{}\t{}\t{cs}\t{}\t{}\t{}\t{tests}\t{}", r.entry, r.name, r.procs.iter().cloned().collect::<Vec<_>>().join(" "), r.size, r.callers.len(), r.pointers, r.owner, r.section, r.evidence).unwrap();
        }
        print!("{}", totals_report(&t, if write { TABLE } else { "this count, not written" }));
        if write && t != old {
            std::fs::write(&table, t).unwrap_or_else(|e| fail(format!("{}: {e}", table.display())));
            println!("nvn: wrote {TABLE}");
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn decodes_the_walks_instructions() {
        // adrp x8, #0x84ca3000 at 0x800a9400 (d0025fc1 is x1's; 0x90000008 | immlo/immhi of +0x4ca3 pages)
        assert_eq!(adrp(0xd0025fc1, 0x800a9400), Some(0x84ca3000));
        assert_eq!(adrp(0x91000000, 0), None);
        // bl #0x800acfa0 at 0x800a8a28; b #0x800a8f80 at 0x800a93d8 (backwards)
        assert!(is_bl(0x9400115e));
        assert_eq!(branch(0x9400115e, 0x800a8a28), 0x800acfa0);
        assert!(is_b(0x17fffeea));
        assert_eq!(branch(0x17fffeea, 0x800a93d8), 0x800a8f80);
        assert!(is_blr(0xd63f0100));
        assert_eq!(sext(0x7F, 7), -1);
    }

    #[test]
    fn sections_come_from_the_table() {
        let t = format!(
            "{HEADER}{}\n\
             80000000\tf_a\tBufferMap\t100\t1\tg*\t0\tpartly\tcull\tkokiri\t-\n\
             80000100\tf_b\tBufferMap\t50\t0\t-\t0\tgame\tcull\t-\ttest x\n\
             80000200\tf_c\tBufferMap\t7\t0\t-\t0\tlibs (first count)\tlibs (first count)\t-\t-\n\
             80000300\tf_d\tBufferMap\t9\t0\t-\t0\tgame\t?\t-\t-\n",
            COLUMNS.join("\t")
        );
        let s = section_report(&t, "h").unwrap();
        assert!(s.starts_with("nvn: H. CPU cull and occlusion queries (section \"cull\"): 2 functions / 150 instructions left; 1 / 100"), "{s}");
        assert!(s.find("f_a").unwrap() < s.find("f_b").unwrap() && s.contains("  note: test x\n"), "{s}");
        assert_eq!(section_report(&t, "cull").unwrap(), s);
        assert!(section_report(&t, "Z").is_err());
        let all = totals_report(&t, TABLE);
        assert!(all.lines().any(|l| l.contains("H. CPU cull") && l.ends_with("2 /     150; ran   1 /     100")), "{all}");
        assert!(all.lines().any(|l| l.starts_with("  ? (no section") && l.contains("1 /       9")), "{all}");
        assert!(all.lines().any(|l| l.starts_with("  all left") && l.contains("3 /     159")), "{all}");
    }
}

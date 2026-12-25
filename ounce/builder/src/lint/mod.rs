//! `ounce lint`: the checks of libs' and hrhost's sources that no compiler makes, and the lists that keep the
//! boundary between libs and the game written down (docs/boundary.md, docs/ports.md). Each error is a line on stderr;
//! the exit code is 1 when there is one, else "lint: ok".
//! - libs' own rules (this file): no raw guest addresses (0x8xxxxxxx) or A64 shim names in libs' sources, nvn_Procs.h
//!   only in gfx_NvnBackend.cpp, the GPU through nn::gfx, no heavy standard header in a header of libs/include, the
//!   round-ups to an alignment through nn::util's (util_BitUtil.h) alone, no raw number made an NVN format, flag,
//!   target or other NVN enum's value (a cast of a literal, a literal in an integer named for one);
//! - the image's names (this file): one IMAGE_DATA an address in games/oot/patches/image_symbols.h;
//! - the C++ virtual calls (virtuals.rs): each on a class whose objects libs alone makes, tools/lint/host-virtuals.tsv;
//! - the untyped names (untyped.rs): per libs file, the unk-named identifiers, void * parameters and loose prefixed
//!   constants may not grow past tools/lint/untyped.tsv (--write-counts raises a row only with --accept-untyped);
//! - the deviations (deviations.rs): games/oot/deviations.tsv, the DEVIATION tags, and the stub bodies;
//! - the boundary's counts (census.rs): none may grow past tools/boundary/counts.tsv; the banned mechanisms;
//! - the ports map (ports.rs): the labels cited, the addresses cited (the map itself, work/oot/ports.tsv, is the build's);
//! - the settings classes, libs/settings, against the image (`re settings check`);
//! - the vtables (vtables.rs): games/oot/vtables.txt, vtable_facts.tsv and the classes' sizes against the image;
//! - the unchecked slots (slots.rs): each GUEST_VIRTUAL of a GUEST_CLASS() cites a game call's ldr of its slot,
//!   tools/boundary/unchecked-slots.tsv.
//!
//! `ounce lint [--repo <checkout>] [--write-stubs] [--write-counts [--accept-untyped]] [--census]`
//!
//! The counts and the ports map read the boundary's inventory, work/oot/boundary.tsv, which tables.rs makes current
//! first (from libs' declarations; no build needed).

pub(crate) mod census;
mod deviations;
pub(crate) mod ports;
mod slots;
mod untyped;
mod virtuals;
mod vtables;

use crate::fail;
use std::path::{Path, PathBuf};

/// A regex compiled once.
macro_rules! re {
    ($s:expr) => {{
        static R: std::sync::OnceLock<regex::Regex> = std::sync::OnceLock::new();
        R.get_or_init(|| regex::Regex::new($s).unwrap())
    }};
}
pub(crate) use re;

/// The sources' suffixes the boundary's tools read.
pub(crate) const SUFFIXES: [&str; 4] = ["h", "hpp", "c", "cpp"];

/// The files under base (recursively) with one of the suffixes, in the order of their paths' parts.
pub(crate) fn walk(base: &Path, suffixes: &[&str]) -> Vec<PathBuf> {
    fn go(dir: &Path, out: &mut Vec<PathBuf>) {
        let Ok(rd) = std::fs::read_dir(dir) else { return };
        for e in rd.flatten() {
            let p = e.path();
            if p.is_dir() {
                go(&p, out);
            } else if p.is_file() {
                out.push(p);
            }
        }
    }
    let mut out = Vec::new();
    go(base, &mut out);
    out.retain(|p| p.extension().and_then(|e| e.to_str()).is_some_and(|e| suffixes.contains(&e)));
    out.sort_by(|a, b| a.components().cmp(b.components()));
    out
}

/// path relative to base, with '/'
pub(crate) fn rel(path: &Path, base: &Path) -> String {
    let r = path.strip_prefix(base).unwrap_or(path);
    r.components().map(|c| c.as_os_str().to_string_lossy()).collect::<Vec<_>>().join("/")
}

/// a file's text; bytes that are no UTF-8 replaced
pub(crate) fn read_lossy(path: &Path) -> String {
    match std::fs::read(path) {
        Ok(b) => String::from_utf8(b).unwrap_or_else(|e| String::from_utf8_lossy(e.as_bytes()).into_owned()),
        Err(e) => fail(format!("{}: {e}", path.display())),
    }
}

/// a file's text, which must be UTF-8
pub(crate) fn read_utf8(path: &Path) -> String {
    match std::fs::read(path) {
        Ok(b) => String::from_utf8(b).unwrap_or_else(|_| fail(format!("{}: not UTF-8", path.display()))),
        Err(e) => fail(format!("{}: {e}", path.display())),
    }
}

/// The lines of a text as Python's str.splitlines() cuts them: at \n, \r\n, \r, \v, \f, \x1c-\x1e, \x85, U+2028 and
/// U+2029, with no empty line after a last line break.
pub(crate) fn splitlines(s: &str) -> Vec<&str> {
    let mut out = Vec::new();
    let mut start = 0;
    let mut it = s.char_indices().peekable();
    while let Some((i, c)) = it.next() {
        let brk = matches!(c, '\n' | '\r' | '\x0b' | '\x0c' | '\x1c' | '\x1d' | '\x1e' | '\u{85}' | '\u{2028}' | '\u{2029}');
        if brk {
            out.push(&s[start..i]);
            let mut next = i + c.len_utf8();
            if c == '\r' && it.peek().is_some_and(|&(_, d)| d == '\n') {
                it.next();
                next += 1;
            }
            start = next;
        }
    }
    if start < s.len() {
        out.push(&s[start..]);
    }
    out
}

/// Python's repr of a string ('...', or "..." when it holds a ' and no ")
pub(crate) fn py_repr(s: &str) -> String {
    let q = if s.contains('\'') && !s.contains('"') { '"' } else { '\'' };
    let mut out = String::new();
    out.push(q);
    for c in s.chars() {
        match c {
            '\\' => out.push_str("\\\\"),
            '\n' => out.push_str("\\n"),
            '\r' => out.push_str("\\r"),
            '\t' => out.push_str("\\t"),
            c if c == q => {
                out.push('\\');
                out.push(c);
            }
            c if (c as u32) < 0x20 || c as u32 == 0x7f => out.push_str(&format!("\\x{:02x}", c as u32)),
            c => out.push(c),
        }
    }
    out.push(q);
    out
}

/// a number written in hex, with or without 0x (Python's int(s, 16))
pub(crate) fn hex(s: &str) -> Option<u64> {
    let t = s.trim();
    let t = t.strip_prefix("0x").or_else(|| t.strip_prefix("0X")).unwrap_or(t);
    u64::from_str_radix(&t.replace('_', ""), 16).ok()
}

struct Rule {
    name: &'static str,
    re: &'static regex::Regex,
    msg: &'static str,
}

// The round-ups to an alignment: nn::util's family (util_BitUtil.h) and the allocation of a rounded size
// (mem_AlignedAllocate.h, engine_Calls.h's heap_new one), no other
const ALIGN_ALLOWED: [&str; 3] = ["include/nn/util/util_BitUtil.h", "include/nn/mem/mem_AlignedAllocate.h", "include/engine/engine_Calls.h"];
// The one place each conversion lives: NN_OFFSETOF (nn/types.h); a node's or member's address to its object's (sead's
// lists, nn::util::ContainerOf; util_BinaryFormat.h's header is found from its relocation table by the table's own offset);
// a member function's object and code (sead::MemberFunction)
const OFFSETOF_ALLOWED: [&str; 1] = ["include/nn/types.h"];
const MEMBER_OFFSET_ALLOWED: [&str; 3] = ["include/sead/sead_OffsetList.h", "include/nn/util/util_ContainerOf.h", "include/nn/util/util_BinaryFormat.h"];
const MEMBER_CALL_ALLOWED: [&str; 1] = ["include/sead/sead_MemberFunction.h"];
const LIST_WALK_ALLOWED: [&str; 1] = ["include/sead/sead_OffsetList.h"];
const NVN_PROCS_ALLOWED: [&str; 2] = ["src/gfx/gfx_NvnBackend.cpp", "include/nvn/nvn_Procs.h"];
const NVN_BACKEND_ALLOWED: [&str; 2] = ["src/gfx/gfx_NvnBackend.cpp", "include/nn/gfx/gfx_NvnBackend.h"];
// The standard headers that a header under include/ does not read: thousands of lines each, which every translation
// unit including that header reads too. nn/util/util_MinMax.h, nn/util/util_Math.h and nn/os/os_Atomic.h stand in for
// the first four; a .cpp that needs the rest reads them itself. The headers that still read one, until it moves into
// their .cpp files:
const HEAVY_STD_ALLOWED: [(&str, &[&str]); 13] = [
    ("include/agl/agl_DynamicTexturePlaces.h", &["mutex", "vector"]),
    ("include/gsys/gsys_VfxModuleFactory.h", &["string_view"]),
    ("include/nn/vfx/vfx_DrawModule.h", &["string_view"]),
    ("include/nn/vfx/vfx_EmitterInit.h", &["string_view"]),
    ("include/nn/vfx/vfx_GpuHeap.h", &["vector"]),
    ("include/nn/vfx/vfx_ModuleFactory.h", &["string_view"]),
    ("include/nn/vfx/vfx_Renderer.h", &["string_view"]),
    ("include/nn/vfx/vfx_Resource.h", &["string_view"]),
    ("include/nn/vfx/vfx_ResourceFile.h", &["string_view", "unordered_map", "vector"]),
    ("include/nn/vfx/vfx_System.h", &["string_view"]),
    ("include/nn/vfx/vfx_TemporaryBuffer.h", &["string_view"]),
    ("include/nn/vfx/vfx_ValueSource.h", &["string_view"]),
    ("include/ounce/ounce_Twin.h", &["atomic"]),   // (read by a twin build's generated entries alone)
];

/// The NVN enums' names libs writes: nvn_Enum.h's enum classes (as nvn::X) and gfx_NvnObject.h's aliases of them (as
/// nn::gfx::NvnX), from the checkout's headers
fn nvn_enum_names(root: &Path) -> (Vec<String>, Vec<String>) {
    let read = |rel: &str| std::fs::read_to_string(root.join(rel)).unwrap_or_default();
    let enums = re!(r"(?m)^\s*enum\s+class\s+(\w+)").captures_iter(&read("include/nvn/nvn_Enum.h")).map(|c| c[1].to_string()).collect();
    let aliases = re!(r"(?m)^\s*using\s+(\w+)\s*=\s*(?:::)?nvn::\w+\s*;")
        .captures_iter(&read("include/nn/gfx/gfx_NvnObject.h"))
        .map(|c| c[1].to_string())
        .collect();
    (enums, aliases)
}

/// The raw numbers made NVN values (nvn-raw-number): an integer literal cast to an NVN enum (static_cast, a functional
/// or C cast; through nvn::X, nn::gfx::NvnX or a file's own alias of one), and a number other than 0 stored in, or
/// compared with, an integer that holds an NVN format, flags, target or swizzle (its name says so: nvnFormat,
/// pNvnFormats[i], nvnFlags). Each is the enum's named value (nn::util::ToUnderlying of it for integer storage); a
/// bit NVN's header has no name for gets one there. One line's text, comments taken out
struct NvnRawNumbers {
    cast: regex::Regex,
    storage: &'static regex::Regex,
}

impl NvnRawNumbers {
    const LIT: &'static str = r"(?:0[xX][0-9a-fA-F]+|[0-9]+)[uUlL]*";

    /// the rule for a file, which may name the enums through aliases of its own (using T = nn::gfx::NvnX;)
    fn with(enums: &[String], aliases: &[String], local: &[String]) -> NvnRawNumbers {
        let mut types = Vec::new();
        if !enums.is_empty() {
            types.push(format!(r"(?:::)?nvn::(?:{})", enums.join("|")));
        }
        if !aliases.is_empty() {
            types.push(format!(r"(?:(?:::)?nn::gfx::)?(?:{})", aliases.join("|")));
        }
        types.extend(local.iter().cloned());
        let t = if types.is_empty() { r"\b\B".to_string() } else { format!(r"(?:{})", types.join("|")) };
        let lit = Self::LIT;
        let cast = regex::Regex::new(&format!(
            r"static_cast\s*<\s*{t}\s*>\s*\(\s*({lit})\s*\)|(?:^|[^\w:]){t}\s*[({{]\s*({lit})\s*[)}}]|\(\s*{t}\s*\)\s*({lit})\b"
        ))
        .unwrap();
        let storage = re!(r"(?i)\b\w*nvn\w*(?:format|flags|target|swizzle)\w*\s*(?:\[[^\]]*\]\s*)?(?:==|!=|\|=|&=|=)\s*((?:0[xX][0-9a-fA-F]+|[0-9]+)[uUlL]*)");
        NvnRawNumbers { cast, storage }
    }

    /// the file's own aliases of an NVN enum
    fn local_aliases(text: &str, enums: &[String], aliases: &[String]) -> Vec<String> {
        re!(r"(?m)^\s*using\s+(\w+)\s*=\s*(?:(?:::)?nn::gfx::|(?:::)?nvn::)(\w+)\s*;")
            .captures_iter(text)
            .filter(|c| enums.iter().chain(aliases).any(|n| *n == c[2]))
            .map(|c| c[1].to_string())
            .collect()
    }

    /// the line's raw numbers
    fn find(&self, code: &str) -> Vec<String> {
        let mut out: Vec<String> = self
            .cast
            .captures_iter(code)
            .filter_map(|c| c.iter().skip(1).flatten().next().map(|m| format!("{} cast to an NVN enum", m.as_str())))
            .collect();
        for c in self.storage.captures_iter(code) {
            let n = &c[1];
            if n.trim_start_matches(['0', 'x', 'X']).trim_end_matches(['u', 'U', 'l', 'L']).is_empty() {
                continue;   // (0: none, the default)
            }
            out.push(format!("{n} stored as an NVN value"));
        }
        out
    }
}

/// libs' `host`, `guest` and `vk`: the PC's own code, what runs the game on it, and the renderer, with no function of the game's
/// behind them (docs/libs-cpp-plan.md), so the rules
/// that ask for one (an empty body's citation, a deviation's tag, a label beside a symbol) pass it by, and so do those
/// that send to a header of nn:: (util_BitUtil.h, os_Atomic.h, NN_OFFSETOF), as they include nothing above them
pub(crate) fn is_below_nn(rel: &str) -> bool {
    let rel = rel.strip_prefix("libs/").unwrap_or(rel);
    ["include/host/", "src/host/", "include/guest/", "src/guest/", "include/vk/", "src/vk/"].iter().any(|d| rel.starts_with(d))
}

/// libs' own rules on libs/include and libs/src (paths relative to libs/)
fn lint_sources(root: &Path) -> Vec<String> {
    let rules = [
        Rule {
            name: "no-a64-shims",
            re: re!(r"\b(fcvtzs|frecpe|frsqrte|frecps|frsqrts)\w*|\ba64::|\ba64_(arith|fused)\b"),
            msg: "AArch64 shim not allowed",
        },
        Rule { name: "no-port-hooks", re: re!(r"\b\w+(Hooks|Delegate)\b|Integration Hooks"), msg: "porting hook/delegate artefact not allowed" },
        Rule {
            name: "no-offsetof-pragma",
            re: re!(r#"diagnostic\s+ignored\s+"-Winvalid-offsetof""#),
            msg: "-Wno-invalid-offsetof is a build flag (libs/meson.build), not a per-header pragma",
        },
    ];
    let raw_addr = re!(r"\b0x8[0-9a-fA-F]{7}\b");
    let nvn_procs = re!(r#"#include\s+"nvn/nvn_Procs\.h""#);
    let nvn_backend = re!(r#"#include\s+"nn/gfx/gfx_NvnBackend\.h""#);
    let nvn_any = re!(r#"#include\s+"nvn/|\bnvn::"#);
    // (a function of its own that rounds: a return type, then its name, at the line's start; a statement has an =, a
    // return or a qualifier before such a name)
    let align_fn = re!(r"^\s*(?:template\s*<[^>]*>\s*)?(?:[A-Za-z_][\w:<>,]*[\s*&]+)+?((?:Align|RoundUp)\w*)\s*\(");
    // (x + a - 1) & ~(a - 1), & (0 - a), & -a, & (~a + 1), and (x + 7) & ~7 of a constant
    let align_open = re!(r"\+\s*[\w.>:*]+(?:<[^>]*>)?\s*-\s*1u?(?:ll|ull|l)?\s*\)\s*&\s*(?:~|\(\s*0u?\s*-|-\s*\w|\(\s*~\w+\s*\+\s*1)|\+\s*(?:0x[0-9a-fA-F]*[fF]|[137])u?(?:ll|ull|l)?\s*\)\s*&\s*~");
    let offsetof = re!(r"(?:^|[^\w])(?:__builtin_offsetof|offsetof)\s*\(");
    // (a pointer made bytes, less a member's offset; or anything less a node offset)
    let member_offset = re!(r"(?:(?:u8|char)\s*(?:const\s*)?\*|uintptr_t)\s*>\s*\([^;]*\)\s*-\s*(?:static_cast<[^>]+>\()?(?:NN_OFFSETOF\b|\w*[Oo]ffset\w*\b|k[A-Z]\w*\b|0x[0-9a-fA-F]+\b)|-\s*(?:\w+(?:\.|->))*\w*[Nn]odeOffset\b");
    // (a member function pointer's adjustment read, or a virtual function's code read from the object's table inline)
    let member_call = re!(r"\badjustment\s*(?:>>|&)\s*1\b|\*\s*(?:reinterpret|static)_cast<[^<>;]*\*\s*const\s*\*>\(\s*[\w>.-]+\s*\)\s*(?:\+|\[)");
    // (a list's head read to walk it)
    let list_walk = re!(r"\bhead\.(?:next|prev)\b");
    let heavy_std = re!(r"#\s*include\s*<(algorithm|atomic|bitset|cmath|math\.h|deque|functional|iterator|list|map|memory|mutex|set|string|string_view|unordered_map|vector)>");
    let (nvn_enums, nvn_aliases) = nvn_enum_names(root);
    let mut errors = Vec::new();
    for base in ["include", "src"] {
        for path in walk(&root.join(base), &["h", "hpp", "cpp"]) {
            let rel = rel(&path, root);
            // (these rules are for code in the place of the game's; the renderer has none, and holds NVN's headers until
            // the NVN layer is gone: docs/libs-vulkan-plan.md)
            if rel.starts_with("include/vk/") || rel.starts_with("src/vk/") {
                continue;
            }
            let parts: Vec<&str> = rel.split('/').collect();
            let in_gfx_or_nvn = matches!(parts.get(1), Some(&("gfx" | "nvn" | "ounce"))) || parts.starts_with(&["include", "nn", "gfx"]);
            let allowed_std = HEAVY_STD_ALLOWED.iter().find(|(p, _)| *p == rel).map_or(&[][..], |(_, s)| *s);
            let text = read_utf8(&path);
            let nvn_raw = NvnRawNumbers::with(&nvn_enums, &nvn_aliases, &NvnRawNumbers::local_aliases(&text, &nvn_enums, &nvn_aliases));
            for (n, line) in splitlines(&text).into_iter().enumerate() {
                let lineno = n + 1;
                for what in nvn_raw.find(line.split("//").next().unwrap_or("")) {
                    errors.push(format!("{rel}:{lineno}: [nvn-raw-number] {what}: name it with the NVN enum's value (nvn_Enum.h; nn::util::ToUnderlying for integer storage)"));
                }
                for r in &rules {
                    if r.re.is_match(line) {
                        errors.push(format!("{rel}:{lineno}: [{}] {}", r.name, r.msg));
                    }
                }
                for m in raw_addr.find_iter(line) {
                    if m.as_str().to_lowercase() != "0x80000000" {
                        errors.push(format!("{rel}:{lineno}: [no-raw-addr] raw guest address {}", m.as_str()));
                    }
                }
                let code = line.split("//").next().unwrap_or("");
                if !OFFSETOF_ALLOWED.contains(&rel.as_str()) && !is_below_nn(&rel) && offsetof.is_match(code) {
                    errors.push(format!("{rel}:{lineno}: [nn-offsetof] NN_OFFSETOF (nn/types.h), not offsetof or __builtin_offsetof"));
                }
                if !MEMBER_OFFSET_ALLOWED.contains(&rel.as_str()) && member_offset.is_match(code) {
                    errors.push(format!(
                        "{rel}:{lineno}: [no-member-offset-arith] a pointer less a member's offset: the list's node-to-item conversion (sead::OffsetList::itemOf, its iterators) or nn::util::ContainerOf"
                    ));
                }
                if !MEMBER_CALL_ALLOWED.contains(&rel.as_str()) && member_call.is_match(code) {
                    errors.push(format!(
                        "{rel}:{lineno}: [no-inline-member-call] a member function pointer read by hand: sead::MemberFunction (IsNull, GetThis, GetCode)"
                    ));
                }
                if !LIST_WALK_ALLOWED.contains(&rel.as_str()) && list_walk.is_match(code) {
                    errors.push(format!(
                        "{rel}:{lineno}: [no-hand-list-walk] a list walked by its head: sead's list types' iterators and helpers (front, next, nth, reversed, robust, clear)"
                    ));
                }
                if !NVN_PROCS_ALLOWED.contains(&rel.as_str()) && nvn_procs.is_match(line) {
                    errors.push(format!("{rel}:{lineno}: [no-direct-nvn-procs] route GPU calls through nn::gfx instead of nvn_Procs.h"));
                }
                if !NVN_BACKEND_ALLOWED.contains(&rel.as_str()) && nvn_backend.is_match(line) {
                    errors.push(format!("{rel}:{lineno}: [no-nvn-backend-in-callers] use backend-agnostic nn::gfx::CommandBuffer"));
                }
                if !ALIGN_ALLOWED.contains(&rel.as_str()) && !is_below_nn(&rel) {
                    let code = line.split("//").next().unwrap_or("");
                    if let Some(c) = align_fn.captures(code) {
                        // (an allocator's aligned allocation is no round-up)
                        if !code.trim_start().starts_with("return") && !c[1].starts_with("AlignedAlloc") {
                            errors.push(format!("{rel}:{lineno}: [align-in-bitutil] {}: round with nn::util::AlignUp, AlignDown, AlignUpSaturated or AlignUpToMultiple (util_BitUtil.h), not a function of its own", &c[1]));
                        }
                    }
                    if align_open.is_match(code) {
                        errors.push(format!("{rel}:{lineno}: [align-in-bitutil] an open-coded round-up: nn::util::AlignUp (util_BitUtil.h), in the value's type"));
                    }
                }
                if !in_gfx_or_nvn && nvn_any.is_match(line) {
                    errors.push(format!("{rel}:{lineno}: [no-nvn-outside-gfx] use nn::gfx instead of nvn"));
                }
                if parts[0] == "include" {
                    if let Some(c) = heavy_std.captures(line) {
                        let h = &c[1];
                        if !allowed_std.contains(&h) && !is_below_nn(&rel) {
                            errors.push(format!(
                                "{rel}:{lineno}: [no-heavy-std-in-headers] <{h}> in a header: every file that includes it reads it (util_MinMax.h, util_Math.h, os_Atomic.h; or include it in the .cpp)"
                            ));
                        }
                    }
                }
            }
        }
    }
    errors
}

const IMAGE_SYMBOLS: &str = "games/oot/patches/image_symbols.h";

/// The image's names: one IMAGE_DATA an address. A second IMAGE_DATA of an address is a second name of one object
/// (two names drift apart: two structs, two notes); its C++ names are IMAGE_ALIASes, which may be several.
fn image_names(repo: &Path) -> Vec<String> {
    let path = repo.join(IMAGE_SYMBOLS);
    if !path.exists() {
        return Vec::new();
    }
    let data = re!(r"^\s*IMAGE_DATA\(\s*(0x[0-9a-fA-F]+)\s*,.*,\s*(\w+)\s*\)");
    let mut first: std::collections::HashMap<u64, (String, usize)> = std::collections::HashMap::new();
    let mut errors = Vec::new();
    for (n, line) in splitlines(&read_utf8(&path)).into_iter().enumerate() {
        let Some(c) = data.captures(line) else { continue };
        let Some(addr) = hex(&c[1]) else { continue };
        match first.get(&addr) {
            Some((other, at)) => errors.push(format!(
                "{IMAGE_SYMBOLS}:{}: [one-image-name] {} is a second IMAGE_DATA at {addr:#x} ({other}, line {at}): one name an object; C++ names are IMAGE_ALIASes",
                n + 1,
                &c[2]
            )),
            None => {
                first.insert(addr, (c[2].to_string(), n + 1));
            }
        }
    }
    errors
}

/// The settings classes against the game's image, where tools/re has it (CI has none)
fn settings(repo: &Path) -> Vec<String> {
    if ports::export_dir(repo).is_none() {
        return Vec::new();
    }
    let run = std::process::Command::new(repo.join("tools/re/re")).args(["--game", "oot", "settings", "check"]).current_dir(repo).output();
    match run {
        Ok(out) if out.status.success() => Vec::new(),
        Ok(out) => String::from_utf8_lossy(&out.stderr).lines().map(str::to_string).collect(),
        Err(e) => vec![format!("tools/re/re settings check: {e}")],
    }
}

/// Every check's errors, in the order they are printed.
pub(crate) fn errors(repo: &Path, inventory: &str, write_stubs: bool) -> Vec<String> {
    let mut errors = lint_sources(&repo.join("libs"));
    errors.extend(image_names(repo));
    errors.extend(untyped::check(repo));
    let (calls, note) = virtuals::check(repo);
    if let Some(note) = note {
        eprintln!("{note}");
    }
    errors.extend(calls);
    errors.extend(deviations::check(repo, write_stubs));
    // (the boundary's counts against tools/boundary/counts.tsv: none may grow; the ports map's citations; the vtables
    // against the game's image, games/oot/vtable_facts.tsv: docs/ports.md)
    errors.extend(census::check(repo, inventory));
    errors.extend(ports::check(repo, inventory, None));
    errors.extend(vtables::check(repo, None));
    errors.extend(slots::check(repo, inventory));
    errors.extend(settings(repo));
    errors
}

/// The boundary's inventory's text, made current from libs' declarations (tables.rs; the lint is of oot's)
pub(crate) fn inventory(repo: &Path) -> String {
    let p = crate::tables::boundary(&ounce_core::layout::Layout::new(repo.to_path_buf(), "oot"));
    read_utf8(&p)
}

/// `ounce lint ...`
pub fn command(args: &[String]) {
    let (mut repo, mut write_stubs, mut write_counts, mut census, mut accept_untyped) = (None, false, false, false, false);
    let mut it = args.iter();
    while let Some(a) = it.next() {
        match a.as_str() {
            "--repo" => repo = Some(PathBuf::from(it.next().unwrap_or_else(|| fail("lint: --repo <checkout>")))),
            "--write-stubs" => write_stubs = true,
            "--write-counts" => write_counts = true,
            "--accept-untyped" => accept_untyped = true,
            "--census" => census = true,
            _ => fail(format!("lint: what is {a}? (ounce help)")),
        }
    }
    let repo = repo.unwrap_or_else(|| ounce_core::games::root().unwrap_or_else(|e| fail(e)));
    let repo = repo.canonicalize().unwrap_or_else(|e| fail(format!("{}: {e}", repo.display())));
    let inventory = inventory(&repo);
    if census {
        census::print(&repo, &inventory, write_counts);
        return;
    }
    if write_counts {
        census::write(&repo, &inventory);
        println!("written: tools/boundary/counts.tsv");
        let kept = untyped::write(&repo, accept_untyped);
        println!("written: tools/lint/untyped.tsv");
        for k in &kept {
            eprintln!("untyped.tsv: {k} (it grew: type it; --accept-untyped only when the file moved)");
        }
    }
    let errors = errors(&repo, &inventory, write_stubs);
    if !errors.is_empty() {
        for e in &errors {
            eprintln!("{e}");
        }
        std::process::exit(1);
    }
    println!("lint: ok");
}

/// a folder of its own under the system's temporary folder, removed when dropped (the tests' checkouts)
#[cfg(test)]
pub(crate) struct TempDir(pub PathBuf);

#[cfg(test)]
impl TempDir {
    pub fn new(what: &str) -> TempDir {
        use std::sync::atomic::{AtomicU32, Ordering};
        static N: AtomicU32 = AtomicU32::new(0);
        let d = std::env::temp_dir().join(format!("ounce-lint-{what}-{}-{}", std::process::id(), N.fetch_add(1, Ordering::Relaxed)));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        TempDir(d)
    }

    /// writes a file under it (folders made)
    pub fn put(&self, rel: &str, text: impl AsRef<[u8]>) {
        let p = self.0.join(rel);
        std::fs::create_dir_all(p.parent().unwrap()).unwrap();
        std::fs::write(p, text).unwrap();
    }
}

#[cfg(test)]
impl Drop for TempDir {
    fn drop(&mut self) {
        let _ = std::fs::remove_dir_all(&self.0);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn python_lines_and_repr() {
        assert_eq!(splitlines("a\nb\r\nc\rd\x0ce\n"), ["a", "b", "c", "d", "e"]);
        assert_eq!(splitlines("a\n\nb"), ["a", "", "b"]);
        assert!(splitlines("").is_empty());
        assert_eq!(py_repr("id\tkind"), r"'id\tkind'");
        assert_eq!(py_repr("it's"), "\"it's\"");
    }

    #[test]
    fn image_names_once() {
        let t = TempDir::new("image");
        t.put(
            IMAGE_SYMBOLS,
            "IMAGE_DATA(0x84000010, void *, hr_pA);\nIMAGE_ALIAS(0x84000010, gsys::s_pA);\nIMAGE_DATA(0x84000018, uint64_t, g_b);\nIMAGE_DATA(0x84000010, uint64_t, g_a);\n",
        );
        assert_eq!(
            image_names(&t.0),
            ["games/oot/patches/image_symbols.h:4: [one-image-name] g_a is a second IMAGE_DATA at 0x84000010 (hr_pA, line 1): one name an object; C++ names are IMAGE_ALIASes"]
        );
    }

    #[test]
    fn libs_rules() {
        let t = TempDir::new("rules");
        t.put("libs/src/a/a.cpp", "int x = 0x80123456; // 0x80000000 is fine\nauto y = a64::fcvtzs(1);\n#include \"nvn/nvn_Procs.h\"\n");
        t.put("libs/include/a/a.h", "#include <vector>\n#include <cstdint>\nstruct FooHooks;\n");
        t.put("libs/include/nn/vfx/vfx_GpuHeap.h", "#include <vector>\n#include <map>\n");
        let e = lint_sources(&t.0.join("libs"));
        assert_eq!(
            e,
            [
                "include/a/a.h:1: [no-heavy-std-in-headers] <vector> in a header: every file that includes it reads it (util_MinMax.h, util_Math.h, os_Atomic.h; or include it in the .cpp)",
                "include/a/a.h:3: [no-port-hooks] porting hook/delegate artefact not allowed",
                "include/nn/vfx/vfx_GpuHeap.h:2: [no-heavy-std-in-headers] <map> in a header: every file that includes it reads it (util_MinMax.h, util_Math.h, os_Atomic.h; or include it in the .cpp)",
                "src/a/a.cpp:1: [no-raw-addr] raw guest address 0x80123456",
                "src/a/a.cpp:2: [no-a64-shims] AArch64 shim not allowed",
                "src/a/a.cpp:3: [no-direct-nvn-procs] route GPU calls through nn::gfx instead of nvn_Procs.h",
                "src/a/a.cpp:3: [no-nvn-outside-gfx] use nn::gfx instead of nvn",
            ]
        );
    }

    #[test]
    fn nvn_raw_numbers() {
        let t = TempDir::new("nvnraw");
        t.put("libs/include/nvn/nvn_Enum.h", "namespace nvn {\nenum class Format : u32 {\n    None = 0,\n};\nenum class TextureFlags : u32 {};\n}\n");
        t.put("libs/include/nn/gfx/gfx_NvnObject.h", "namespace nn::gfx {\nusing NvnFormat = ::nvn::Format;\nusing NvnTextureFlags = ::nvn::TextureFlags;\n}\n");
        t.put(
            "libs/src/gfx/a.cpp",
            "using Flags = nn::gfx::NvnTextureFlags;
desc.format = static_cast<nn::gfx::NvnFormat>(0x29);
const auto f = Flags(8u) | Flags::None;   // static_cast<NvnFormat>(1) in a comment
SetFormat(&view, (::nvn::Format)3);
texture.shape.nvnFormat = 0x29;
if (pNvnFormats[i] != 0x25) return;
u16 nvnFormat = 0;
desc.format = static_cast<nn::gfx::NvnFormat>(shape.nvnFormat);
const u32 n = static_cast<u32>(nn::gfx::NvnFormat::None) + 4;
nn::gfx::NvnTextureFlags flags = nn::gfx::NvnTextureFlags{0};
",
        );
        let e = lint_sources(&t.0.join("libs"));
        let msg = "name it with the NVN enum's value (nvn_Enum.h; nn::util::ToUnderlying for integer storage)";
        assert_eq!(
            e,
            [
                format!("src/gfx/a.cpp:2: [nvn-raw-number] 0x29 cast to an NVN enum: {msg}"),
                format!("src/gfx/a.cpp:3: [nvn-raw-number] 8u cast to an NVN enum: {msg}"),
                format!("src/gfx/a.cpp:4: [nvn-raw-number] 3 cast to an NVN enum: {msg}"),
                format!("src/gfx/a.cpp:5: [nvn-raw-number] 0x29 stored as an NVN value: {msg}"),
                format!("src/gfx/a.cpp:6: [nvn-raw-number] 0x25 stored as an NVN value: {msg}"),
                format!("src/gfx/a.cpp:10: [nvn-raw-number] 0 cast to an NVN enum: {msg}"),
            ]
        );
    }

    #[test]
    fn list_and_offset_rules() {
        let t = TempDir::new("lists");
        t.put(
            "libs/src/a/c.cpp",
            "static_assert(offsetof(A, b) == 8);
static_assert(__builtin_offsetof(A, b) == 8);
static_assert(NN_OFFSETOF(A, b) == 8);
auto* p = reinterpret_cast<A*>(reinterpret_cast<u8*>(pNode) - NN_OFFSETOF(A, node));
auto* q = reinterpret_cast<A*>(reinterpret_cast<u8*>(pNode) - list.nodeOffset);
auto* r = reinterpret_cast<const A*>(pFirst - job.unitNodeOffset);
u8* s = static_cast<u8*>(pObject) + (adjustment >> 1);
u64 c = *reinterpret_cast<const u64*>(*reinterpret_cast<u8* const*>(pThis) + method);
for (sead::ListNode* n = list.head.next; n != &list.head; n = n->next) {}
u8* t = reinterpret_cast<u8*>(this) + 0x18;
",
        );
        t.put("libs/include/sead/sead_OffsetList.h", "T* itemOf(ListNode* node) { return reinterpret_cast<T*>(reinterpret_cast<u8*>(node) - offset); }\nListNode* n = head.next;\n");
        let e = lint_sources(&t.0.join("libs"));
        let names: Vec<String> = e.iter().map(|s| s.split(": ").next().unwrap().to_string() + " " + s.split('[').nth(1).unwrap().split(']').next().unwrap()).collect();
        assert_eq!(
            names,
            [
                "src/a/c.cpp:1 nn-offsetof",
                "src/a/c.cpp:2 nn-offsetof",
                "src/a/c.cpp:4 no-member-offset-arith",
                "src/a/c.cpp:5 no-member-offset-arith",
                "src/a/c.cpp:6 no-member-offset-arith",
                "src/a/c.cpp:7 no-inline-member-call",
                "src/a/c.cpp:8 no-inline-member-call",
                "src/a/c.cpp:9 no-hand-list-walk",
            ]
        );
    }

    #[test]
    fn align_rules() {
        let t = TempDir::new("align");
        t.put(
            "libs/src/a/b.cpp",
            "u64 AlignUp(u64 v, u64 a) { return v; }
const u64 e = (offset + size + kLine - 1) & ~(kLine - 1);
u32 m = (s + a - 1u) & (0u - a);
u64 c = (x + 7) & ~u64{7};
const u32 k = ((1u << (b + 1)) - 1u) & ~((1u << f) - 1u);
return nn::util::AlignUp(x, 8);
void* AlignedAlloc(u64 a, u64 s);
",
        );
        t.put("libs/include/nn/util/util_BitUtil.h", "constexpr T AlignUp(T x, usize align) { return (x + align - 1) & ~(align - 1); }
");
        let e = lint_sources(&t.0.join("libs"));
        let fn_msg = "round with nn::util::AlignUp, AlignDown, AlignUpSaturated or AlignUpToMultiple (util_BitUtil.h), not a function of its own";
        let open = "[align-in-bitutil] an open-coded round-up: nn::util::AlignUp (util_BitUtil.h), in the value's type";
        assert_eq!(
            e,
            [
                format!("src/a/b.cpp:1: [align-in-bitutil] AlignUp: {fn_msg}"),
                format!("src/a/b.cpp:2: {open}"),
                format!("src/a/b.cpp:3: {open}"),
                format!("src/a/b.cpp:4: {open}"),
            ]
        );
    }
}

//! The binary frames debug.dlist writes (libs/src/vk/vk_dlist.cpp write_frame; docs/dlist.md "The file"): "HSDLIST\0", then
//! records framed as the capture's (a u32 kind, a u32 payload size, the payload 8-byte aligned). The command records are
//! libs/src/vk/vk_packet.h's as the capture holds them (their layouts are asserted in vk_dlist.cpp); the rest are the file's
//! own (DLF_*). Read here as a Capture: the stream's records as items (an op and the words ounce dlist prints after it,
//! with the bytes the text only hashes: uniform blocks, pushed and updated constants) and the tables as records, which
//! Frame builds from directly; Capture::text is the text `ounce dlist text` prints, Capture::parse reads it back.

use std::fmt::Write as _;
use std::borrow::Cow;
use std::collections::HashMap;
use std::sync::Arc;

// (libs/src/vk/vk_lists.h CmdKind)
const CMD_SIGNAL_EVENT: u32 = 1;
const CMD_WAIT_EVENT: u32 = 2;
const CMD_BARRIER: u32 = 3;
const CMD_REPORT_COUNTER: u32 = 4;
const CMD_RESET_COUNTER: u32 = 5;
const CMD_SET_RENDER_ENABLE: u32 = 6;
const CMD_SET_RENDER_ENABLE_CONDITIONAL: u32 = 7;
const CMD_COPY_BUFFER_TO_BUFFER: u32 = 8;
const CMD_CLEAR_BUFFER: u32 = 9;
const CMD_UPDATE_UNIFORM_BUFFER: u32 = 10;
const CMD_SET_COPY_ROW_STRIDE: u32 = 11;
const CMD_COPY_BUFFER_TO_TEXTURE: u32 = 12;
const CMD_COPY_TEXTURE_TO_BUFFER: u32 = 13;
const CMD_COPY_TEXTURE_TO_TEXTURE: u32 = 14;
const CMD_CLEAR_COLOR: u32 = 15;
const CMD_CLEAR_DEPTH_STENCIL: u32 = 16;
const CMD_CLEAR_TEXTURE: u32 = 17;
const CMD_SET_RENDER_TARGETS: u32 = 18;
const CMD_SET_VIEWPORTS: u32 = 19;
const CMD_SET_SCISSOR: u32 = 20;
const CMD_SET_DEPTH_RANGE: u32 = 21;
const CMD_BIND_PROGRAM: u32 = 22;
const CMD_BIND_BLEND_STATE: u32 = 23;
const CMD_BIND_COLOR_STATE: u32 = 24;
const CMD_BIND_CHANNEL_MASK_STATE: u32 = 25;
const CMD_BIND_MULTISAMPLE_STATE: u32 = 26;
const CMD_BIND_POLYGON_STATE: u32 = 27;
const CMD_BIND_DEPTH_STENCIL_STATE: u32 = 28;
const CMD_SET_BLEND_COLOR: u32 = 29;
const CMD_SET_STENCIL: u32 = 30;
const CMD_SET_POLYGON_OFFSET_CLAMP: u32 = 31;
const CMD_SET_DEPTH_CLAMP: u32 = 32;
const CMD_SET_RASTERIZER_DISCARD: u32 = 33;
const CMD_SET_PRIMITIVE_RESTART: u32 = 34;
const CMD_BIND_VERTEX_ATTRIBS: u32 = 35;
const CMD_BIND_VERTEX_STREAMS: u32 = 36;
const CMD_BIND_VERTEX_BUFFERS: u32 = 37;
const CMD_BIND_UNIFORM_BUFFER: u32 = 38;
const CMD_BIND_STORAGE_BUFFER: u32 = 39;
const CMD_BIND_BUFFERS_DEFERRED: u32 = 40;
const CMD_BIND_TEXTURES: u32 = 41;
const CMD_BIND_SAMPLERS: u32 = 42;
const CMD_BIND_IMAGES: u32 = 43;
const CMD_PUSH_CONSTANTS: u32 = 46;
const CMD_DRAW_ARRAYS: u32 = 47;
const CMD_DRAW_ELEMENTS: u32 = 48;
const CMD_DRAW_INDIRECT: u32 = 49;
const CMD_DRAW_MESH: u32 = 50;
const CMD_DISPATCH_COMPUTE: u32 = 51;
const CMD_DISPATCH_COMPUTE_INDIRECT: u32 = 52;
// (libs/src/vk/vk_dlist.h: the capture's own)
const DL_ISSUER: u32 = 64;
const DL_PACKET: u32 = 65;
const DL_END: u32 = 66;
// (libs/src/vk/vk_dlist.cpp: the file's)
const DLF_FRAME: u32 = 96;
const DLF_SUB: u32 = 97;
const DLF_LIST: u32 = 98;
const DLF_SKIP: u32 = 99;
const DLF_UBO: u32 = 100;
const DLF_HANDLES: u32 = 101;
const DLF_TEXOBJ: u32 = 102;
const DLF_BLOB: u32 = 103;
const DLF_ISSUER: u32 = 104;
const DLF_OBJ: u32 = 105;
const DLF_POOLTEX: u32 = 106;
const DLF_PROG: u32 = 107;
const DLF_MEMORY: u32 = 108;
/// The versions read: 5, and those of the builds before it (ounce check's references): 4, without the memory the commands
/// read besides the uniform blocks; 3, whose program bind holds NVN's object; 2, whose fixed state is packed in NVN's
/// bits, and 1, whose lists and packets have 8 bytes more besides
const VERSION: u32 = 5;

const KINDS: [&str; 8] = ["packet", "load", "job", "layer", "gate", "compute", "head", "immediate"];
const PRIMS: [&str; 15] =
    ["points", "lines", "lineloop", "linestrip", "tris", "tristrip", "trifan", "quads", "quadstrip", "polygon", "linesadj", "linestripadj", "trisadj", "tristripadj", "patches"];

/// A frame read: its text (the lines ounce dlist parses) and, by line, the bytes a line hashes
/// A frame read: its present, the guest memory's host ranges, its records in order as items (a line of the text each)
/// and its tables (issuers, objects, the pool's textures, programs) in the file's order
pub struct Capture {
    /// The file's (0: read from text)
    pub version: u32,
    pub present: u64,
    pub mem: Option<Vec<(u64, u64)>>,
    pub items: Vec<Item>,
    pub tables: Vec<TableRec>,
    /// The indices, vertices, storage buffers and indirect arguments the commands read, by address
    pub memory: Vec<Memory>,
}

/// Why a range of memory has no bytes in the file (libs/src/vk/vk_dlist.h DlMemory::Missing)
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Missing {
    None,
    GpuOnly,
    Unreadable,
    FrameLimit,
}

/// A range of the GPU's addresses, and its bytes after the frame
pub struct Memory {
    pub addr: u64,
    pub size: u64,
    pub bytes: Option<Arc<[u8]>>,
    pub missing: Missing,
}

/// A record of the frame's stream: its op ("s", "l", "tex", "draw", ...), what follows it on its line, and the bytes
/// it carries (a uniform block's, a push's)
pub struct Item {
    pub op: Cow<'static, str>,
    pub rest: Option<String>,
    pub bytes: Vec<Arc<[u8]>>,
}

impl Item {
    pub fn rest(&self) -> &str {
        self.rest.as_deref().unwrap_or("")
    }

    fn of(line: &str, bytes: Vec<Arc<[u8]>>) -> Item {
        let (op, rest) = match line.split_once(' ') {
            Some((op, rest)) => (op, Some(rest.to_string())),
            None => (line, None),
        };
        Item { op: OPS.iter().find(|o| **o == op).map_or_else(|| Cow::Owned(op.to_string()), |o| Cow::Borrowed(*o)), rest, bytes }
    }
}

/// The ops the file's records read as
const OPS: &[&str] = &[
    "s", "l", "k", "e", "!", "-", "@", "sig", "wait", "bar", "rep", "rst", "ren", "cond", "cpbb", "clrb", "uub", "stride", "cpbt", "cptb", "cptt", "clr",
    "clrds", "clrt", "rt", "vp", "sc", "dr", "prog", "blend", "cstate", "chmask", "ms", "poly", "ds", "bc", "stencil", "pofs", "dclamp", "rdisc",
    "prestart", "va", "vs", "vb", "ubo", "ssbo", "dubo", "dssbo", "tex", "smp", "img", "pc", "draw", "drawx", "drawind", "mesh", "disp", "dispind",
];

/// A table entry
pub enum TableRec {
    /// The code that recorded commands: the boundary labels on its thread, the guest's and the host's return addresses
    Issuer { id: u32, libs: bool, labels: Vec<String>, frames: Vec<u64>, host: Vec<u64> },
    /// A texture object named by a command: what its `x` line says after its serial
    Obj { serial: u64, words: Vec<String> },
    PoolTex { id: u32, brief: String },
    /// A program: its stages' shader keys, and what its stages read (known: the renderer knew when it wrote them)
    Prog { serial: u64, key: String, known: bool, stages: Vec<StageUse> },
}

impl Capture {
    /// The text (docs/dlist.md, "The file"): a line an item, then the tables
    pub fn text(&self) -> String {
        let mut s = format!("dlist 1 present {}\n", self.present);
        if let Some(m) = &self.mem {
            let _ = writeln!(s, "mem {}", m.iter().map(|(b, n)| format!("{b:x}+{n:x}")).collect::<Vec<_>>().join(" "));
        }
        for i in &self.items {
            s.push_str(&i.op);
            if let Some(r) = &i.rest {
                s.push(' ');
                s.push_str(r);
            }
            s.push('\n');
        }
        for m in &self.memory {
            let what = match (&m.bytes, m.missing) {
                (Some(b), _) => format!("#{:08x}", fnv(b)),
                (None, Missing::GpuOnly) => "!gpu".into(),
                (None, Missing::FrameLimit) => "!limit".into(),
                (None, _) => "!unreadable".into(),
            };
            let _ = writeln!(s, "m {:x}+{} {what}", m.addr, m.size);
        }
        let hexes = |v: &[u64]| if v.is_empty() { "-".to_string() } else { v.iter().map(|a| format!("{a:x}")).collect::<Vec<_>>().join(",") };
        let mut uses = String::new();
        for t in &self.tables {
            match t {
                TableRec::Issuer { id, libs, labels, frames, host } => {
                    // (a name with parameters has spaces, which end a column: no-break ones)
                    let labels = if labels.is_empty() { "-".into() } else { labels.join(",").replace(' ', "\u{a0}") };
                    let _ = writeln!(s, "i {id} {} {labels} {} {}", if *libs { "libs" } else { "game" }, hexes(frames), hexes(host));
                }
                TableRec::Obj { serial, words } => {
                    let _ = writeln!(s, "x {serial} {}", words.join(" "));
                }
                TableRec::PoolTex { id, brief } => {
                    let _ = writeln!(s, "t {id} {brief}");
                }
                TableRec::Prog { serial, key, known, stages } => {
                    let _ = writeln!(s, "p {serial} {key}");
                    if !known {
                        let _ = writeln!(uses, "pu {serial} ?");
                    }
                    for x in stages {
                        let _ = writeln!(uses, "pu {serial} {}", x.text());
                    }
                }
            }
        }
        s + &uses
    }

    /// Read back from text() (a frame written as text by an older ounce)
    pub fn parse(text: &str) -> Capture {
        let mut c = Capture { version: 0, present: 0, mem: None, items: Vec::new(), tables: Vec::new(), memory: Vec::new() };
        let mut progs: HashMap<u64, usize> = HashMap::new();
        for l in text.lines() {
            let (op, rest) = l.split_once(' ').unwrap_or((l, ""));
            match op {
                "dlist" => c.present = rest.rsplit(' ').next().and_then(|p| p.parse().ok()).unwrap_or(0),
                "mem" => {
                    let range = |t: &str| t.split_once('+').and_then(|(b, s)| Some((u64::from_str_radix(b, 16).ok()?, u64::from_str_radix(s, 16).ok()?)));
                    c.mem = Some(rest.split(' ').filter_map(range).collect());
                }
                "m" => {}   // (its bytes are in the binary file alone)
                "i" => {
                    let w: Vec<&str> = rest.splitn(5, ' ').collect();
                    let Some(id) = w.first().and_then(|i| i.parse().ok()).filter(|_| w.len() >= 4) else { continue };
                    let hexes = |s: Option<&&str>| s.filter(|h| **h != "-").map(|h| h.split(',').filter_map(|a| u64::from_str_radix(a, 16).ok()).collect()).unwrap_or_default();
                    let labels = if w[2] == "-" { Vec::new() } else { ounce_core::labels::split(w[2]).into_iter().map(|l| l.replace('\u{a0}', " ")).collect() };
                    c.tables.push(TableRec::Issuer { id, libs: w[1] == "libs", labels, frames: hexes(w.get(3)), host: hexes(w.get(4)) });
                }
                "x" => {
                    if let Some((s, b)) = rest.split_once(' ').and_then(|(s, b)| Some((s.parse().ok()?, b))) {
                        c.tables.push(TableRec::Obj { serial: s, words: b.split(' ').map(String::from).collect() });
                    }
                }
                "t" => {
                    if let Some((id, b)) = rest.split_once(' ').and_then(|(i, b)| Some((i.parse().ok()?, b))) {
                        c.tables.push(TableRec::PoolTex { id, brief: b.to_string() });
                    }
                }
                "p" => {
                    if let Some((s, b)) = rest.split_once(' ').and_then(|(s, b)| Some((s.parse().ok()?, b))) {
                        progs.insert(s, c.tables.len());
                        c.tables.push(TableRec::Prog { serial: s, key: b.to_string(), known: true, stages: Vec::new() });
                    }
                }
                "pu" => {
                    let Some((s, b)) = rest.split_once(' ').and_then(|(s, b)| Some((s.parse::<u64>().ok()?, b))) else { continue };
                    let at = *progs.entry(s).or_insert_with(|| {
                        c.tables.push(TableRec::Prog { serial: s, key: String::new(), known: true, stages: Vec::new() });
                        c.tables.len() - 1
                    });
                    if let TableRec::Prog { known, stages, .. } = &mut c.tables[at] {
                        match StageUse::parse(b) {
                            Some(u) => stages.push(u),
                            None => *known = false,
                        }
                    }
                }
                _ => c.items.push(Item::of(l, Vec::new())),
            }
        }
        c
    }
}

struct Rd<'a>(&'a [u8]);
impl Rd<'_> {
    fn u32(&self, o: usize) -> u32 {
        self.0.get(o..o + 4).map_or(0, |b| u32::from_le_bytes(b.try_into().unwrap()))
    }
    fn i32(&self, o: usize) -> i32 {
        self.u32(o) as i32
    }
    fn u64(&self, o: usize) -> u64 {
        self.0.get(o..o + 8).map_or(0, |b| u64::from_le_bytes(b.try_into().unwrap()))
    }
    fn f32(&self, o: usize) -> f32 {
        f32::from_bits(self.u32(o))
    }
    fn u8(&self, o: usize) -> u8 {
        self.0.get(o).copied().unwrap_or(0)
    }
    fn u16(&self, o: usize) -> u16 {
        self.u8(o) as u16 | (self.u8(o + 1) as u16) << 8
    }
    fn tail(&self, o: usize) -> &[u8] {
        self.0.get(o..).unwrap_or(&[])
    }
}

pub fn fnv(b: &[u8]) -> u32 {
    b.iter().fold(2166136261u32, |h, &c| (h ^ c as u32).wrapping_mul(16777619))
}

/// C's %g (six significant digits, the exponent form outside 1e-4 .. 1e6, no trailing zeros)
pub fn g(v: f64) -> String {
    if v.is_nan() {
        return if v.is_sign_negative() { "-nan".into() } else { "nan".into() };
    }
    if v.is_infinite() {
        return if v < 0.0 { "-inf".into() } else { "inf".into() };
    }
    if v == 0.0 {
        return if v.is_sign_negative() { "-0".into() } else { "0".into() };
    }
    let e = format!("{v:.5e}");
    let (m, x) = e.split_once('e').unwrap();
    let x: i32 = x.parse().unwrap();
    let strip = |s: String| if s.contains('.') { s.trim_end_matches('0').trim_end_matches('.').to_string() } else { s };
    if !(-4..6).contains(&x) {
        format!("{}e{}{:02}", strip(m.to_string()), if x < 0 { '-' } else { '+' }, x.abs())
    } else {
        strip(format!("{v:.*}", (5 - x) as usize))
    }
}

/// C's %#x: 0 without the prefix
fn hx(v: u64) -> String {
    if v == 0 { "0".into() } else { format!("{v:#x}") }
}

/// A program's interface as the file's program table gives it (libs/src/vk/vk_dlist.h DlStageUse)
#[derive(Clone, Default, Debug)]
pub struct StageUse {
    pub stage: i32,
    pub tex: [u32; 4],
    pub samp: [u32; 4],
    pub img: u32,
    pub img_written: u32,
    pub ubo: u16,
    pub ssbo: u16,
    pub ssbo_written: u16,
    pub attrs: u16,
    pub ubo_used: [u32; 16],
    pub push_used: u32,
    pub tex_any: bool,
    /// a texture handle read from a game uniform block or a storage buffer (those bytes name the texture, no slot)
    pub tex_buf: bool,
    pub img_any: bool,
    pub global_read: bool,
    pub global_write: bool,
}

fn slots(m: &[u32], n: usize) -> Vec<usize> {
    (0..n).filter(|i| m[i / 32] >> (i % 32) & 1 != 0).collect()
}
fn list(v: &[usize]) -> String {
    if v.is_empty() { "-".into() } else { v.iter().map(|x| x.to_string()).collect::<Vec<_>>().join(",") }
}

impl StageUse {
    fn read(r: &Rd, o: usize) -> StageUse {
        let flags = r.u32(o + 4);
        let mut u = StageUse { stage: r.i32(o), ..Default::default() };
        for k in 0..4 {
            u.tex[k] = r.u32(o + 8 + 4 * k);
            u.samp[k] = r.u32(o + 24 + 4 * k);
        }
        u.img = r.u32(o + 40);
        u.img_written = r.u32(o + 44);
        u.ubo = r.u16(o + 48);
        u.ssbo = r.u16(o + 50);
        u.ssbo_written = r.u16(o + 52);
        u.attrs = r.u16(o + 54);
        for k in 0..16 {
            u.ubo_used[k] = r.u32(o + 56 + 4 * k);
        }
        u.push_used = r.u32(o + 120);
        u.tex_any = flags & 2 != 0;
        u.img_any = flags & 4 != 0;
        u.global_read = flags & 8 != 0;
        u.global_write = flags & 16 != 0;
        u.tex_buf = flags & 32 != 0;
        u
    }

    /// The text: "<stage> tex=<slots> smp= img= imgw= ubo=<slot>:<bytes>,... ssbo= ssbow= pc=<bytes> va=<attributes> any=tex,img
    /// texh=ubo global=r|rw"
    pub fn text(&self) -> String {
        let m16 = |m: u16| list(&(0..16).filter(|i| m >> i & 1 != 0).collect::<Vec<_>>());
        let ubo: Vec<String> = (0..16).filter(|i| self.ubo >> i & 1 != 0).map(|i| format!("{i}:{}", self.ubo_used[i])).collect();
        let mut s = format!(
            "{} tex={} smp={} img={} imgw={} ubo={} ssbo={} ssbow={} pc={} va={}",
            self.stage,
            list(&slots(&self.tex, 128)),
            list(&slots(&self.samp, 128)),
            list(&slots(&[self.img], 32)),
            list(&slots(&[self.img_written], 32)),
            if ubo.is_empty() { "-".into() } else { ubo.join(",") },
            m16(self.ssbo),
            m16(self.ssbo_written),
            self.push_used,
            m16(self.attrs)
        );
        let any: Vec<&str> = [(self.tex_any, "tex"), (self.img_any, "img")].iter().filter(|x| x.0).map(|x| x.1).collect();
        if !any.is_empty() {
            let _ = write!(s, " any={}", any.join(","));
        }
        if self.tex_buf {
            s.push_str(" texh=ubo");
        }
        if self.global_read || self.global_write {
            let _ = write!(s, " global={}{}", if self.global_read { "r" } else { "" }, if self.global_write { "w" } else { "" });
        }
        s
    }

    /// Read back from text()
    pub fn parse(s: &str) -> Option<StageUse> {
        let mut w = s.split(' ');
        let mut u = StageUse { stage: w.next()?.parse().ok()?, ..Default::default() };
        let nums = |v: &str| -> Vec<usize> { if v == "-" { Vec::new() } else { v.split(',').filter_map(|x| x.parse().ok()).collect() } };
        for f in w {
            let (k, v) = f.split_once('=')?;
            match k {
                "tex" | "smp" => {
                    let m = if k == "tex" { &mut u.tex } else { &mut u.samp };
                    for i in nums(v).into_iter().filter(|i| *i < 128) {
                        m[i / 32] |= 1 << (i % 32);
                    }
                }
                "img" => u.img = nums(v).into_iter().filter(|i| *i < 32).fold(0, |m, i| m | 1 << i),
                "imgw" => u.img_written = nums(v).into_iter().filter(|i| *i < 32).fold(0, |m, i| m | 1 << i),
                "ssbo" => u.ssbo = nums(v).into_iter().filter(|i| *i < 16).fold(0, |m, i| m | 1 << i),
                "ssbow" => u.ssbo_written = nums(v).into_iter().filter(|i| *i < 16).fold(0, |m, i| m | 1 << i),
                "va" => u.attrs = nums(v).into_iter().filter(|i| *i < 16).fold(0, |m, i| m | 1 << i),
                "ubo" if v != "-" => {
                    for e in v.split(',') {
                        let (i, n) = e.split_once(':')?;
                        let i: usize = i.parse().ok()?;
                        if i < 16 {
                            u.ubo |= 1 << i;
                            u.ubo_used[i] = n.parse().ok()?;
                        }
                    }
                }
                "pc" => u.push_used = v.parse().ok()?,
                "any" => {
                    u.tex_any = v.contains("tex");
                    u.img_any = v.contains("img");
                }
                "texh" => u.tex_buf = v == "ubo",
                "global" => {
                    u.global_read = v.contains('r');
                    u.global_write = v.contains('w');
                }
                _ => {}
            }
        }
        Some(u)
    }
}

struct Out {
    items: Vec<Item>,
}
impl Out {
    fn line(&mut self, s: &str) {
        self.items.push(Item::of(s, Vec::new()));
    }
    fn line_with(&mut self, s: &str, b: Vec<Arc<[u8]>>) {
        self.items.push(Item::of(s, b));
    }
}

/// The file's records: (kind, payload)
fn records(b: &[u8]) -> Result<Vec<(u32, &[u8])>, String> {
    if b.len() < 8 || &b[..7] != b"HSDLIST" {
        return Err("not a debug.dlist frame (HSDLIST)".into());
    }
    let mut out = Vec::new();
    let mut at = 8;
    while at + 8 <= b.len() {
        let kind = u32::from_le_bytes(b[at..at + 4].try_into().unwrap());
        let size = u32::from_le_bytes(b[at + 4..at + 8].try_into().unwrap()) as usize;
        let step = 8 + ((size + 7) & !7);
        if at + step > b.len() {
            return Err(format!("a record at {at} runs past the end"));
        }
        out.push((kind, &b[at + 8..at + 8 + size]));
        at += step;
    }
    Ok(out)
}

pub fn read(b: &[u8]) -> Result<Capture, String> {
    let recs = records(b)?;
    let mut blobs: Vec<Arc<[u8]>> = Vec::new();
    for (k, p) in &recs {
        if *k == DLF_BLOB {
            let i = Rd(p).u64(0) as usize;
            if blobs.len() <= i {
                blobs.resize(i + 1, Arc::from(&[][..]));
            }
            blobs[i] = Arc::from(&p[8..]);
        }
    }
    let mut hashes: Vec<Option<u32>> = vec![None; blobs.len()];
    let mut c = Capture { version: 0, present: 0, mem: None, items: Vec::new(), tables: Vec::new(), memory: Vec::new() };
    let mut o = Out { items: Vec::with_capacity(recs.len()) };
    let mut slot = [0u64; 9];
    let mut sub = 0usize;
    let mut version = VERSION;
    let mut i = 0;
    let next_is = |i: usize, k: u32| recs.get(i + 1).filter(|r| r.0 == k).map(|r| r.1);
    while i < recs.len() {
        let (kind, p) = recs[i];
        let r = Rd(p);
        match kind {
            DLF_FRAME => {
                version = r.u32(0);
                if !(1..=VERSION).contains(&version) {
                    return Err(format!("frame file version {} (ounce reads {VERSION}): rebuild ounce or capture again", r.u32(0)));
                }
                c.version = version;
                c.present = r.u64(8);
                // (the guest memory's host ranges, base+size: the static image, the heap, the regions, the system's)
                if p.len() >= 80 {
                    c.mem = Some((0..4).map(|i| (r.u64(16 + 16 * i), r.u64(24 + 16 * i))).collect());
                }
            }
            DLF_BLOB => {}
            DLF_MEMORY => c.memory.push(Memory {
                addr: r.u64(0),
                size: r.u64(8),
                bytes: blobs.get(r.u32(16) as usize).cloned(),
                missing: match r.u32(20) {
                    0 => Missing::None,
                    1 => Missing::GpuOnly,
                    3 => Missing::FrameLimit,
                    _ => Missing::Unreadable,
                },
            }),
            DLF_SUB => {
                o.line(&format!("s {sub} q{:x}", r.u64(0)));
                sub += 1;
            }
            DLF_LIST => {
                let (serial, k, load, captured) = (r.u32(0), r.u32(4), r.u32(8), r.u32(12));
                let mut s = format!("l {serial} {}", KINDS[k.min(7) as usize]);
                if k == 1 {
                    let _ = write!(s, "/{load}");
                }
                if k == 2 {
                    let _ = write!(s, " key={:x}", r.u64(if version == 1 { 24 } else { 16 }));
                }
                o.line(&s);
                if let Some(w) = next_is(i, DLF_SKIP) {
                    o.line(&format!("! {}", String::from_utf8_lossy(w)));
                    i += 1;
                }
                if captured == 0 {
                    o.line("- not captured");
                }
            }
            DLF_SKIP => o.line(&format!("! {}", String::from_utf8_lossy(p))),
            DL_ISSUER => o.line(&format!("@ {}", r.u32(0))),
            DL_PACKET => {
                o.line(&format!("k {} {}/{}", r.u32(0), KINDS[r.u32(4).min(7) as usize], r.u32(8)));
            }
            DL_END => o.line("e"),
            DLF_TEXOBJ => {
                let s = r.u64(0) as usize;
                if s < 9 {
                    slot[s] = r.u64(8);
                }
            }
            DLF_UBO | DLF_HANDLES => {}
            DLF_ISSUER => {
                let (id, libs, nl, nf, nh) = (r.u32(0), r.u32(4), r.u32(8) as usize, r.u32(12) as usize, r.u32(16) as usize);
                let labels: Vec<String> = r.tail(24 + 8 * (nf + nh)).split(|c| *c == 0).take(nl).map(|s| String::from_utf8_lossy(s).into_owned()).collect();
                let frames = (0..nf).map(|k| r.u64(24 + 8 * k)).collect();
                let host = (0..nh).map(|k| r.u64(24 + 8 * (nf + k))).collect();
                c.tables.push(TableRec::Issuer { id, libs: libs != 0, labels, frames, host });
            }
            DLF_OBJ => {
                let (w, h, d) = (r.u32(16), r.u32(20), r.u32(24));
                let size = if d > 1 { format!("{w}x{h}x{d}") } else { format!("{w}x{h}") };
                let words = vec![size, format!("f{}", hx(r.u32(28) as u64)), format!("t{}", r.i32(32)), format!("L{}", r.u32(36)), format!("s{}", r.i32(40)), format!("gpu={:x}", r.u64(8))];
                c.tables.push(TableRec::Obj { serial: r.u64(0), words });
            }
            DLF_POOLTEX => c.tables.push(TableRec::PoolTex { id: r.u32(0), brief: String::from_utf8_lossy(&p[8..]).into_owned() }),
            DLF_PROG => {
                let (serial, n) = (r.u64(0), r.u32(16) as usize);
                let key = String::from_utf8_lossy(r.tail(24 + 128 * n)).into_owned();
                // (as the text gives them: a uniform slot's bytes only where the stage reads the slot)
                let stages = (0..n).map(|k| {
                    let mut u = StageUse::read(&r, 24 + 128 * k);
                    for s in (0..16).filter(|s| u.ubo >> s & 1 == 0) {
                        u.ubo_used[s] = 0;
                    }
                    u
                });
                c.tables.push(TableRec::Prog { serial, key, known: r.u32(20) != 0, stages: stages.collect() });
            }
            k if k < DL_ISSUER => {
                // (the uniform blocks and deferred handles after it)
                let mut ubos: Vec<(u64, u64, Option<Arc<[u8]>>, u32)> = Vec::new();
                let mut handles: Option<&[u8]> = None;
                while let Some(&(nk, np)) = recs.get(i + 1) {
                    let nr = Rd(np);
                    match nk {
                        DLF_UBO => {
                            let at = nr.u32(16) as usize;
                            let b = blobs.get(at).cloned();
                            // (a block's hash worked out once: the commands that bind the same bytes share its blob)
                            let h = b.as_ref().map_or(0, |b| *hashes[at].get_or_insert_with(|| fnv(b)));
                            ubos.push((nr.u64(0), nr.u64(8), b, h));
                        }
                        DLF_HANDLES => handles = Some(np),
                        _ => break,
                    }
                    i += 1;
                }
                command(&mut o, version, k, &r, &slot, &ubos, handles);
                slot = [0; 9];
            }
            _ => {}
        }
        i += 1;
    }
    c.items = o.items;
    Ok(c)
}

/// A command record's line (libs/src/vk/vk_packet.h's layouts)
fn command(o: &mut Out, version: u32, kind: u32, r: &Rd, slot: &[u64; 9], ubos: &[(u64, u64, Option<Arc<[u8]>>, u32)], handles: Option<&[u8]>) {
    let obj = |s: usize| if slot[s] != 0 { format!("x{}", slot[s]) } else { "-".into() };
    let ubo_hash = |k: usize| ubos.get(k).map_or(0, |u| u.3);
    let ubo_bytes = || ubos.iter().filter_map(|u| u.2.clone()).collect::<Vec<_>>();
    let range = |at: usize| format!("{:x}+{}", r.u64(at), r.u64(at + 8));
    // (a fixed state's field: its byte, or its bits in a state packed as NVN's)
    let packed = version < 3;
    let field = |byte: usize, lo: u32, n: u32| if packed { ((if r.0.len() < 8 { r.u32(0) as u64 } else { r.u64(0) }) >> lo) & ((1 << n) - 1) } else { r.u8(byte) as u64 };
    let s = match kind {
        CMD_SIGNAL_EVENT | CMD_WAIT_EVENT => {
            format!("{} {:x} {} {}", if kind == CMD_SIGNAL_EVENT { "sig" } else { "wait" }, r.u64(0), r.u32(8), r.u32(12))
        }
        CMD_BARRIER => format!("bar {}", hx(r.u32(0) as u64)),
        CMD_REPORT_COUNTER => format!("rep {} {:x}", r.u64(0), r.u64(8)),
        CMD_RESET_COUNTER => format!("rst {}", r.u64(0)),
        CMD_SET_RENDER_ENABLE => format!("ren {}", r.i32(0)),
        CMD_SET_RENDER_ENABLE_CONDITIONAL => format!("cond {} {:x}", r.i32(0), r.u64(8)),
        CMD_COPY_BUFFER_TO_BUFFER => format!("cpbb {:x} {:x} {}", r.u64(0), r.u64(8), r.u64(16)),
        CMD_CLEAR_BUFFER => format!("clrb {:x} {} {}", r.u64(0), r.u64(8), hx(r.u32(16) as u64)),
        CMD_UPDATE_UNIFORM_BUFFER => {
            let n = (r.u64(8) as usize).min(r.0.len().saturating_sub(16));
            let b: Arc<[u8]> = Arc::from(&r.0[16..16 + n]);
            return o.line_with(&format!("uub {:x} {} #{:08x}", r.u64(0), r.u64(8), fnv(&b)), vec![b]);
        }
        CMD_SET_COPY_ROW_STRIDE => format!("stride {}", r.u64(0) as i64),
        CMD_COPY_BUFFER_TO_TEXTURE | CMD_COPY_TEXTURE_TO_BUFFER => {
            let g = |k: usize| r.i32(32 + 4 * k);
            let (a, b) = if kind == CMD_COPY_BUFFER_TO_TEXTURE { (format!("cpbt {:x}", r.u64(0)), obj(0)) } else { (format!("cptb {}", obj(0)), format!("{:x}", r.u64(0))) };
            format!("{a} {b} {},{},{} {}x{}x{}", g(0), g(1), g(2), g(3), g(4), g(5))
        }
        CMD_COPY_TEXTURE_TO_TEXTURE => format!("cptt {} {} {}x{} {}x{}", obj(0), obj(1), r.i32(48 + 12), r.i32(48 + 16), r.i32(72 + 12), r.i32(72 + 16)),
        CMD_CLEAR_COLOR => format!("clr {} {},{},{},{} m{}", r.i32(0), g(r.f32(8) as f64), g(r.f32(12) as f64), g(r.f32(16) as f64), g(r.f32(20) as f64), hx(r.i32(4) as u32 as u64)),
        CMD_CLEAR_DEPTH_STENCIL => format!("clrds {} m{} {} m{}", g(r.f32(0) as f64), r.i32(4), r.i32(8), hx(r.i32(12) as u32 as u64)),
        CMD_CLEAR_TEXTURE => format!("clrt {} {},{} {}x{} m{}", obj(0), r.i32(24), r.i32(28), r.i32(24 + 12), r.i32(24 + 16), hx(r.i32(64) as u32 as u64)),
        CMD_SET_RENDER_TARGETS => {
            let n = r.i32(0);
            let mut s = format!("rt {n}");
            let view = |at: usize| (r.u8(at) & 3 != 0).then(|| format!(":{}.{}", r.u8(at + 1), r.u16(at + 4)));
            for k in 0..n.clamp(0, 8) as usize {
                let set = r.u64(8 + 8 * k) != 0;
                let _ = write!(s, " c{k}={}", if set { obj(k) } else { "-".into() });
                if set && r.u8(200 + k) != 0 {
                    s.push_str(&view(72 + 16 * k).unwrap_or_default());
                }
            }
            let set = r.u64(208) != 0;
            let _ = write!(s, " d={}", if set { obj(8) } else { "-".into() });
            if set && r.u8(232) != 0 {
                s.push_str(&view(216).unwrap_or_default());
            }
            s
        }
        CMD_SET_VIEWPORTS => {
            let mut s = format!("vp {}", r.i32(0));
            for k in 0..r.i32(4).clamp(0, 16) as usize {
                let f = |j: usize| g(r.f32(8 + 16 * k + 4 * j) as f64);
                let _ = write!(s, " {},{},{},{}", f(0), f(1), f(2), f(3));
            }
            s
        }
        CMD_SET_SCISSOR => format!("sc {},{},{},{}", r.i32(0), r.i32(4), r.i32(8), r.i32(12)),
        CMD_SET_DEPTH_RANGE => format!("dr {},{}", g(r.f32(0) as f64), g(r.f32(4) as f64)),
        CMD_BIND_PROGRAM if version < 4 => format!("prog {} {}", if r.u8(116) != 0 { r.u64(104) } else { 0 }, hx(r.i32(112) as u32 as u64)),
        CMD_BIND_PROGRAM => format!("prog {} {}", r.u64(8), hx(r.i32(16) as u32 as u64)),
        CMD_BIND_BLEND_STATE => {
            let f = field;
            format!("blend {} {},{},{},{} {},{}", f(0, 0, 3), f(1, 3, 7), f(2, 10, 7), f(3, 17, 7), f(4, 24, 7), f(5, 31, 3), f(6, 34, 3))
        }
        CMD_BIND_COLOR_STATE => format!("cstate {} {}", hx(field(0, 0, 8)), field(1, 8, 4)),
        CMD_BIND_CHANNEL_MASK_STATE => format!("chmask {}", hx(r.u32(0) as u64)),
        CMD_BIND_MULTISAMPLE_STATE => format!("ms {} {} {}", r.u8(0), r.u8(1), r.u8(2)),
        CMD_BIND_POLYGON_STATE => {
            let f = field;
            format!("poly cull{} front{} mode{} ofs{}", f(0, 0, 2), f(1, 2, 1), f(2, 3, 2), f(3, 5, 3))
        }
        CMD_BIND_DEPTH_STENCIL_STATE => {
            let f = field;
            // (a face's test and operations: 4 bits each, two bytes a face)
            let face = |byte: usize, at: [u32; 4]| -> [u64; 4] {
                std::array::from_fn(|k| if packed { f(0, at[k], 4) } else { (r.u8(byte + k / 2) as u64 >> (4 * (k % 2))) & 15 })
            };
            let (front, back) = (face(4, [7, 15, 19, 23]), face(6, [11, 27, 31, 35]));
            format!(
                "ds t{} w{} f{} s{} {},{} {},{},{} {},{},{}",
                f(0, 0, 1), f(1, 1, 1), f(2, 2, 4), f(3, 6, 1), front[0], back[0], front[1], front[2], front[3], back[1], back[2], back[3]
            )
        }
        CMD_SET_BLEND_COLOR => format!("bc {},{},{},{}", g(r.f32(0) as f64), g(r.f32(4) as f64), g(r.f32(8) as f64), g(r.f32(12) as f64)),
        CMD_SET_STENCIL => format!("stencil {} {} {}", r.i32(0), r.i32(4), r.i32(8)),
        CMD_SET_POLYGON_OFFSET_CLAMP => format!("pofs {} {} {}", g(r.f32(0) as f64), g(r.f32(4) as f64), g(r.f32(8) as f64)),
        CMD_SET_DEPTH_CLAMP => format!("dclamp {}", r.i32(0)),
        CMD_SET_RASTERIZER_DISCARD => format!("rdisc {}", r.i32(0)),
        CMD_SET_PRIMITIVE_RESTART => format!("prestart {} {}", r.i32(0), r.i32(4)),
        CMD_BIND_VERTEX_ATTRIBS => {
            let mut s = format!("va {}", r.i32(0));
            for k in 0..r.i32(4).clamp(0, 16) as usize {
                let v = r.u32(8 + 4 * k);
                let (format, offset, stream) = if packed { (v & 0xff, (v >> 8) & 0x7ffff, v >> 27) } else { (v & 0xff, v >> 16, (v >> 8) & 0xff) };
                let _ = write!(s, " {format}:{offset}:{stream}");
            }
            s
        }
        CMD_BIND_VERTEX_STREAMS => {
            let mut s = format!("vs {}", r.i32(0));
            for k in 0..r.i32(4).clamp(0, 16) as usize {
                let _ = write!(s, " {}/{}", r.u32(8 + 8 * k), r.u32(12 + 8 * k));
            }
            s
        }
        CMD_BIND_VERTEX_BUFFERS => {
            let mut s = format!("vb {}", r.i32(0));
            for k in 0..r.i32(4).clamp(0, 16) as usize {
                let _ = write!(s, " {}", range(8 + 16 * k));
            }
            s
        }
        CMD_BIND_UNIFORM_BUFFER => {
            return o.line_with(&format!("ubo {} {} {:x}+{}#{:08x}", r.i32(0), r.i32(4), r.u64(8), r.u64(16), ubo_hash(0)), ubo_bytes());
        }
        CMD_BIND_STORAGE_BUFFER => format!("ssbo {} {} {:x}+{}", r.i32(0), r.i32(4), r.u64(8), r.u64(16)),
        CMD_BIND_BUFFERS_DEFERRED => {
            let ssbo = r.i32(0) != 0;
            let mut s = format!("{} {} {}", if ssbo { "dssbo" } else { "dubo" }, r.i32(4), r.i32(8));
            for k in 0..r.i32(12).clamp(0, 16) as usize {
                let _ = write!(s, " {}", range(24 + 16 * k));
                if !ssbo {
                    let _ = write!(s, "#{:08x}", ubo_hash(k));
                }
            }
            // (each block's bytes, in slot order; one unreadable is an empty one)
            let b = if ssbo { Vec::new() } else { ubos.iter().map(|u| u.2.clone().unwrap_or_else(|| Arc::from(&[][..]))).collect() };
            return o.line_with(&s, b);
        }
        CMD_BIND_TEXTURES | CMD_BIND_SAMPLERS | CMD_BIND_IMAGES => {
            let what = match kind {
                CMD_BIND_TEXTURES => "tex",
                CMD_BIND_SAMPLERS => "smp",
                _ => "img",
            };
            let deferred = r.u64(16) != 0;
            let mut s = format!("{what} {} {}", r.i32(0), r.i32(4));
            for k in 0..r.i32(8).clamp(0, 32) as usize {
                let v = match handles {
                    Some(h) if deferred => Rd(h).u64(8 * k),
                    _ => r.u64(24 + 8 * k),
                };
                let d = if deferred { "~" } else { "" };
                if v == 0 {
                    let _ = write!(s, " {d}0");
                } else if kind == CMD_BIND_SAMPLERS {
                    let _ = write!(s, " {d}{}", v & 0xfff);
                } else {
                    let _ = write!(s, " {d}{}/{}", v & 0xfffff, (v >> 20) & 0xfff);
                }
            }
            s
        }
        CMD_PUSH_CONSTANTS => {
            let n = (r.u32(8) as usize).min(r.0.len().saturating_sub(12));
            let b: Arc<[u8]> = Arc::from(&r.0[12..12 + n]);
            return o.line_with(&format!("pc {} {} {} #{:08x}", r.u32(0), r.u32(4), r.u32(8), fnv(&b)), vec![b]);
        }
        CMD_DRAW_ARRAYS => format!("draw {} {} {} i{} b{}", prim(r.i32(0)), r.i32(4), r.i32(8), r.i32(16), r.i32(12)),
        CMD_DRAW_ELEMENTS => format!("drawx {} u{} {} i{} v{} b{} ib={:x}", prim(r.i32(0)), r.i32(4), r.i32(8), r.i32(20), r.i32(12), r.i32(16), r.u64(24)),
        CMD_DRAW_INDIRECT => format!(
            "drawind {} {} u{} ib={:x} args={:x} count={:x} max{} stride{}",
            if r.i32(0) != 0 { "x" } else { "a" },
            prim(r.i32(4)),
            r.i32(8),
            r.u64(24),
            r.u64(32),
            r.u64(40),
            r.i32(12),
            r.i32(16)
        ),
        CMD_DRAW_MESH => format!("mesh {} {},{},{} args={:x} count={:x} max{} stride{}", r.i32(0), r.i32(4), r.i32(8), r.i32(12), r.u64(24), r.u64(32), r.i32(16), r.i32(20)),
        CMD_DISPATCH_COMPUTE => format!("disp {},{},{}", r.i32(0), r.i32(4), r.i32(8)),
        CMD_DISPATCH_COMPUTE_INDIRECT => format!("dispind {:x}", r.u64(0)),
        k => format!("op{k}"),
    };
    o.line(&s);
}

fn prim(p: i32) -> &'static str {
    PRIMS.get(p as usize).copied().unwrap_or("prim?")
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn g_is_cs_percent_g() {
        for (v, s) in [(0.0, "0"), (1.0, "1"), (0.5, "0.5"), (1280.0, "1280"), (1e6, "1e+06"), (123456.0, "123456"), (1234567.0, "1.23457e+06"), (0.0001, "0.0001"), (0.00001234, "1.234e-05"), (-2.5, "-2.5"), (0.333333333, "0.333333")] {
            assert_eq!(g(v), s, "{v}");
        }
    }

    fn rec(out: &mut Vec<u8>, kind: u32, p: &[u8]) {
        out.extend(kind.to_le_bytes());
        out.extend((p.len() as u32).to_le_bytes());
        out.extend(p);
        out.resize(out.len().next_multiple_of(8), 0);
    }

    /// A frame of one list: a uniform bind with its block's bytes, a texture object named by render targets, a draw the
    /// renderer did not run, the issuer and program tables
    #[test]
    fn a_frame_reads_as_its_text() {
        for version in 1..=VERSION {
            frame_reads(version);
        }
    }

    fn frame_reads(version: u32) {
        let mut b = b"HSDLIST\0".to_vec();
        rec(&mut b, DLF_FRAME, &[version.to_le_bytes(), 0u32.to_le_bytes(), 7u32.to_le_bytes(), 0u32.to_le_bytes()].concat());
        rec(&mut b, DLF_BLOB, &[0u64.to_le_bytes().to_vec(), vec![1, 2, 3, 4]].concat());
        if version >= 5 {
            rec(&mut b, DLF_MEMORY, &[0x2000u64.to_le_bytes(), 4u64.to_le_bytes(), 0u64.to_le_bytes()].concat());
            rec(&mut b, DLF_MEMORY, &[0x3000u64.to_le_bytes(), 8u64.to_le_bytes(), (u32::MAX as u64 | 1 << 32).to_le_bytes()].concat());
        }
        rec(&mut b, DLF_SUB, &0x10u64.to_le_bytes());
        let list = [5u32.to_le_bytes(), 2u32.to_le_bytes(), 0u32.to_le_bytes(), 1u32.to_le_bytes()].concat();
        rec(&mut b, DLF_LIST, &[list, if version == 1 { 0u64.to_le_bytes().to_vec() } else { vec![] }, 0x77u64.to_le_bytes().to_vec()].concat());
        rec(&mut b, DL_ISSUER, &3u32.to_le_bytes());
        rec(&mut b, DLF_TEXOBJ, &[0u64.to_le_bytes(), 42u64.to_le_bytes()].concat());
        let mut rt = vec![0u8; 240];
        rt[0] = 1;
        rt[8] = 0xff; // (a colour target)
        rec(&mut b, CMD_SET_RENDER_TARGETS, &rt);
        let ubo = [4i32.to_le_bytes(), 3i32.to_le_bytes()].concat();
        rec(&mut b, CMD_BIND_UNIFORM_BUFFER, &[ubo, 0x1000u64.to_le_bytes().to_vec(), 4u64.to_le_bytes().to_vec()].concat());
        rec(&mut b, DLF_UBO, &[0x1000u64.to_le_bytes(), 4u64.to_le_bytes(), 0u64.to_le_bytes()].concat());
        // (blend 2 with src alpha and one minus src alpha; a depth test greater or equal without writes, the back face's stencil
        // replaced when its depth test fails; an attribute of format 41 at 12 in stream 3)
        let (blend, ds, va) = if version < 3 {
            (2u64 | 5 << 3 | 6 << 10 | 2 << 17 | 1 << 24 | 1 << 31 | 5 << 34,
             1u64 | 7 << 2 | 1 << 6 | 8 << 7 | 5 << 11 | 1 << 15 | 1 << 19 | 1 << 23 | 1 << 27 | 3 << 31 | 2 << 35, 41u32 | 12 << 8 | 3 << 27)
        } else {
            (u64::from_le_bytes([2, 5, 6, 2, 1, 1, 5, 0]), u64::from_le_bytes([1, 0, 7, 1, 0x18, 0x11, 0x15, 0x23]), 41u32 | 3 << 8 | 12 << 16)
        };
        // (program 9 on every stage but compute)
        let mut bind = vec![0u8; if version < 4 { 120 } else { 24 }];
        let (serial, stages) = if version < 4 { (104, 112) } else { (8, 16) };
        bind[serial..serial + 8].copy_from_slice(&9u64.to_le_bytes());
        bind[stages..stages + 4].copy_from_slice(&0xdfu32.to_le_bytes());
        if version < 4 {
            bind[116] = 1;
        }
        rec(&mut b, CMD_BIND_PROGRAM, &bind);
        rec(&mut b, CMD_BIND_BLEND_STATE, &blend.to_le_bytes());
        rec(&mut b, CMD_BIND_DEPTH_STENCIL_STATE, &ds.to_le_bytes());
        rec(&mut b, CMD_BIND_VERTEX_ATTRIBS, &[0u32.to_le_bytes(), 1u32.to_le_bytes(), va.to_le_bytes()].concat());
        rec(&mut b, CMD_DRAW_ARRAYS, &[4i32, 0, 3, 0, 1].iter().flat_map(|v| v.to_le_bytes()).collect::<Vec<u8>>());
        rec(&mut b, DLF_SKIP, b"variant being translated");
        rec(&mut b, DL_END, &[]);
        let mut iss = [3u32, 1, 1, 0, 1, 0].iter().flat_map(|v| v.to_le_bytes()).collect::<Vec<u8>>();
        iss.extend(0x1234u64.to_le_bytes());
        iss.extend(b"gsys::Draw\0");
        rec(&mut b, DLF_ISSUER, &iss);
        let mut prog = [9u64.to_le_bytes(), 0u64.to_le_bytes()].concat();
        prog.extend([1u32.to_le_bytes(), 1u32.to_le_bytes()].concat());
        let mut u = vec![0u8; 128];
        u[0..4].copy_from_slice(&4i32.to_le_bytes());
        u[4] = 1 | 2;
        u[8] = 0b101;
        u[48] = 0b1000;
        u[56 + 12..56 + 16].copy_from_slice(&64u32.to_le_bytes());
        prog.extend(u);
        prog.extend(b"4:00ff");
        rec(&mut b, DLF_PROG, &prog);
        let c = read(&b).unwrap();
        let t = c.text();
        let memory = if version >= 5 { "m 2000+4 #5734a87d\nm 3000+8 !gpu\n" } else { "" };
        let want = "dlist 1 present 7\ns 0 q10\nl 5 job key=77\n@ 3\nrt 1 c0=x42 d=-\nubo 4 3 1000+4#5734a87d\nprog 9 0xdf\nblend 2 5,6,2,1 1,5\nds t1 w0 f7 s1 8,5 1,1,1 1,3,2\nva 0 41:12:3\ndraw tris 0 3 i1 b0\n! variant being translated\ne\n\
                    i 3 libs gsys::Draw - 1234\np 9 4:00ff\npu 9 4 tex=0,2 smp=- img=- imgw=- ubo=3:64 ssbo=- ssbow=- pc=0 va=- any=tex\n";
        assert_eq!(t.replacen(memory, "", 1), want);
        assert!(t.contains(memory));
        assert_eq!(Capture::parse(&t).text(), want);
        assert_eq!((&*c.items[4].op, &*c.items[4].bytes[0]), ("ubo", &[1u8, 2, 3, 4][..]));
        assert_eq!(fnv(&[1, 2, 3, 4]), 0x5734a87d);
        let u = StageUse::parse("4 tex=0,2 smp=- img=- imgw=- ubo=3:64 ssbo=- ssbow=- pc=0 va=- any=tex").unwrap();
        assert_eq!((u.tex[0], u.ubo, u.ubo_used[3], u.tex_any), (0b101, 0b1000, 64, true));
    }
}

//! The binary frames debug.dlist writes (renderer/vk_dlist.cpp write_frame; docs/dlist.md "The file"): "HSDLIST\0", then
//! records framed as the capture's (a u32 kind, a u32 payload size, the payload 8-byte aligned). The command records are
//! renderer/vk_packet.h's as the capture holds them (their layouts are asserted in vk_dlist.cpp); the rest are the file's
//! own (DLF_*). Read back here as the text lines ounce dlist prints and parses (one line a record), with the bytes the
//! text only hashes (uniform blocks, pushed and updated constants) beside their lines, and the programs' interfaces.

use std::fmt::Write as _;
use std::sync::Arc;

// (renderer/vk_lists.h CmdKind)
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
// (renderer/vk_dlist.h: the capture's own)
const DL_ISSUER: u32 = 64;
const DL_PACKET: u32 = 65;
const DL_END: u32 = 66;
// (renderer/vk_dlist.cpp: the file's)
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
const VERSION: u32 = 1;

const KINDS: [&str; 8] = ["packet", "load", "job", "layer", "gate", "compute", "head", "immediate"];
const PRIMS: [&str; 15] =
    ["points", "lines", "lineloop", "linestrip", "tris", "tristrip", "trifan", "quads", "quadstrip", "polygon", "linesadj", "linestripadj", "trisadj", "tristripadj", "patches"];

/// A frame read: its text (the lines ounce dlist parses) and, by line, the bytes a line hashes
pub struct Text {
    pub text: String,
    pub bytes: Vec<Vec<Arc<[u8]>>>,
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

/// A program's interface as the file's program table gives it (renderer/vk_dlist.h DlStageUse)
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
    text: String,
    bytes: Vec<Vec<Arc<[u8]>>>,
}
impl Out {
    fn line(&mut self, s: &str) {
        self.text.push_str(s);
        self.text.push('\n');
        self.bytes.push(Vec::new());
    }
    fn line_with(&mut self, s: &str, b: Vec<Arc<[u8]>>) {
        self.line(s);
        *self.bytes.last_mut().unwrap() = b;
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

pub fn read(b: &[u8]) -> Result<Text, String> {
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
    let mut o = Out { text: String::new(), bytes: Vec::new() };
    let mut slot = [0u64; 9];
    let (mut sub, mut tables) = (0usize, Vec::new());
    let mut i = 0;
    let next_is = |i: usize, k: u32| recs.get(i + 1).filter(|r| r.0 == k).map(|r| r.1);
    while i < recs.len() {
        let (kind, p) = recs[i];
        let r = Rd(p);
        match kind {
            DLF_FRAME => {
                if r.u32(0) != VERSION {
                    return Err(format!("frame file version {} (ounce reads {VERSION}): rebuild ounce or capture again", r.u32(0)));
                }
                o.line(&format!("dlist 1 present {}", r.u64(8)));
                // (the guest memory's host ranges, base+size: the static image, the heap, the regions, the system's)
                if p.len() >= 80 {
                    o.line(&format!("mem {}", (0..4).map(|i| format!("{:x}+{:x}", r.u64(16 + 16 * i), r.u64(24 + 16 * i))).collect::<Vec<_>>().join(" ")));
                }
            }
            DLF_BLOB => {}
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
                let _ = write!(s, " lr={:x}", r.u64(16));
                if k == 2 {
                    let _ = write!(s, " key={:x}", r.u64(24));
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
                o.line(&format!("k {} {}/{} lr={:x}", r.u32(0), KINDS[r.u32(4).min(7) as usize], r.u32(8), r.u64(16)));
            }
            DL_END => o.line("e"),
            DLF_TEXOBJ => {
                let s = r.u64(0) as usize;
                if s < 9 {
                    slot[s] = r.u64(8);
                }
            }
            DLF_UBO | DLF_HANDLES => {}
            DLF_ISSUER | DLF_OBJ | DLF_POOLTEX | DLF_PROG => tables.push((kind, p)),
            k if k < DL_ISSUER => {
                // (the uniform blocks and deferred handles after it)
                let mut ubos: Vec<(u64, u64, Option<Arc<[u8]>>)> = Vec::new();
                let mut handles: Option<&[u8]> = None;
                while let Some(&(nk, np)) = recs.get(i + 1) {
                    let nr = Rd(np);
                    match nk {
                        DLF_UBO => {
                            let b = blobs.get(nr.u32(16) as usize).cloned();
                            ubos.push((nr.u64(0), nr.u64(8), b));
                        }
                        DLF_HANDLES => handles = Some(np),
                        _ => break,
                    }
                    i += 1;
                }
                command(&mut o, k, &r, &slot, &ubos, handles);
                slot = [0; 9];
            }
            _ => {}
        }
        i += 1;
    }
    // (the tables: issuers, objects, the pool's textures, programs and their interfaces)
    let mut uses = Vec::new();
    for (kind, p) in tables {
        let r = Rd(p);
        match kind {
            DLF_ISSUER => {
                let (id, libs, nl, nf, nh) = (r.u32(0), r.u32(4), r.u32(8) as usize, r.u32(12) as usize, r.u32(16) as usize);
                let hexes = |at: usize, n: usize| if n == 0 { "-".to_string() } else { (0..n).map(|k| format!("{:x}", r.u64(at + 8 * k))).collect::<Vec<_>>().join(",") };
                let labels: Vec<String> = r.tail(24 + 8 * (nf + nh)).split(|c| *c == 0).take(nl).map(|s| String::from_utf8_lossy(s).into_owned()).collect();
                o.line(&format!(
                    "i {id} {} {} {} {}",
                    if libs != 0 { "libs" } else { "game" },
                    if labels.is_empty() { "-".into() } else { labels.join(",") },
                    hexes(24, nf),
                    hexes(24 + 8 * nf, nh)
                ));
            }
            DLF_OBJ => {
                let (w, h, d) = (r.u32(16), r.u32(20), r.u32(24));
                let mut s = format!("x {} {w}x{h}", r.u64(0));
                if d > 1 {
                    let _ = write!(s, "x{d}");
                }
                let _ = write!(s, " f{} t{} L{} s{} gpu={:x}", hx(r.u32(28) as u64), r.i32(32), r.u32(36), r.i32(40), r.u64(8));
                o.line(&s);
            }
            DLF_POOLTEX => o.line(&format!("t {} {}", r.u32(0), String::from_utf8_lossy(&p[8..]))),
            DLF_PROG => {
                let (serial, n) = (r.u64(0), r.u32(16) as usize);
                o.line(&format!("p {serial} {}", String::from_utf8_lossy(r.tail(24 + 128 * n))));
                if r.u32(20) == 0 {
                    uses.push(format!("pu {serial} ?"));
                }
                for k in 0..n {
                    uses.push(format!("pu {serial} {}", StageUse::read(&r, 24 + 128 * k).text()));
                }
            }
            _ => {}
        }
    }
    for u in uses {
        o.line(&u);
    }
    Ok(Text { text: o.text, bytes: o.bytes })
}

/// A command record's line (renderer/vk_packet.h's layouts)
fn command(o: &mut Out, kind: u32, r: &Rd, slot: &[u64; 9], ubos: &[(u64, u64, Option<Arc<[u8]>>)], handles: Option<&[u8]>) {
    let obj = |s: usize| if slot[s] != 0 { format!("x{}", slot[s]) } else { "-".into() };
    let ubo_hash = |k: usize| ubos.get(k).and_then(|u| u.2.as_ref()).map_or(0, |b| fnv(b));
    let ubo_bytes = || ubos.iter().filter_map(|u| u.2.clone()).collect::<Vec<_>>();
    let range = |at: usize| format!("{:x}+{}", r.u64(at), r.u64(at + 8));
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
        CMD_BIND_PROGRAM => format!("prog {} {}", if r.u8(116) != 0 { r.u64(104) } else { 0 }, hx(r.i32(112) as u32 as u64)),
        CMD_BIND_BLEND_STATE => {
            let v = r.u64(0);
            let f = |lo: u32, n: u32| (v >> lo) & ((1 << n) - 1);
            format!("blend {} {},{},{},{} {},{}", f(0, 3), f(3, 7), f(10, 7), f(17, 7), f(24, 7), f(31, 3), f(34, 3))
        }
        CMD_BIND_COLOR_STATE => {
            let v = r.u32(0) as u64;
            format!("cstate {} {} {}", hx(v & 0xff), (v >> 8) & 15, (v >> 12) & 15)
        }
        CMD_BIND_CHANNEL_MASK_STATE => format!("chmask {}", hx(r.u32(0) as u64)),
        CMD_BIND_MULTISAMPLE_STATE => format!("ms {} {} {}", r.u8(0), r.u8(1), r.u8(2)),
        CMD_BIND_POLYGON_STATE => {
            let v = r.u32(0);
            format!("poly cull{} front{} mode{} ofs{}", v & 3, (v >> 2) & 1, (v >> 3) & 3, (v >> 5) & 7)
        }
        CMD_BIND_DEPTH_STENCIL_STATE => {
            let v = r.u64(0);
            let f = |lo: u32, n: u32| (v >> lo) & ((1 << n) - 1);
            format!(
                "ds t{} w{} f{} s{} {},{} {},{},{} {},{},{}",
                f(0, 1), f(1, 1), f(2, 4), f(6, 1), f(7, 4), f(11, 4), f(15, 4), f(19, 4), f(23, 4), f(27, 4), f(31, 4), f(35, 4)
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
                let _ = write!(s, " {}:{}:{}", v & 0xff, (v >> 8) & 0x7ffff, v >> 27);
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
        let mut b = b"HSDLIST\0".to_vec();
        rec(&mut b, DLF_FRAME, &[1u32.to_le_bytes(), 0u32.to_le_bytes(), 7u32.to_le_bytes(), 0u32.to_le_bytes()].concat());
        rec(&mut b, DLF_BLOB, &[0u64.to_le_bytes().to_vec(), vec![1, 2, 3, 4]].concat());
        rec(&mut b, DLF_SUB, &0x10u64.to_le_bytes());
        let list = [5u32.to_le_bytes(), 2u32.to_le_bytes(), 0u32.to_le_bytes(), 1u32.to_le_bytes()].concat();
        rec(&mut b, DLF_LIST, &[list, 0xabu64.to_le_bytes().to_vec(), 0x77u64.to_le_bytes().to_vec()].concat());
        rec(&mut b, DL_ISSUER, &3u32.to_le_bytes());
        rec(&mut b, DLF_TEXOBJ, &[0u64.to_le_bytes(), 42u64.to_le_bytes()].concat());
        let mut rt = vec![0u8; 240];
        rt[0] = 1;
        rt[8] = 0xff; // (a colour target)
        rec(&mut b, CMD_SET_RENDER_TARGETS, &rt);
        let ubo = [4i32.to_le_bytes(), 3i32.to_le_bytes()].concat();
        rec(&mut b, CMD_BIND_UNIFORM_BUFFER, &[ubo, 0x1000u64.to_le_bytes().to_vec(), 4u64.to_le_bytes().to_vec()].concat());
        rec(&mut b, DLF_UBO, &[0x1000u64.to_le_bytes(), 4u64.to_le_bytes(), 0u64.to_le_bytes()].concat());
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
        let t = read(&b).unwrap();
        let want = "dlist 1 present 7\ns 0 q10\nl 5 job lr=ab key=77\n@ 3\nrt 1 c0=x42 d=-\nubo 4 3 1000+4#5734a87d\ndraw tris 0 3 i1 b0\n! variant being translated\ne\n\
                    i 3 libs gsys::Draw - 1234\np 9 4:00ff\npu 9 4 tex=0,2 smp=- img=- imgw=- ubo=3:64 ssbo=- ssbow=- pc=0 va=- any=tex\n";
        assert_eq!(t.text, want);
        assert_eq!(&*t.bytes[5][0], &[1, 2, 3, 4]);
        assert_eq!(fnv(&[1, 2, 3, 4]), 0x5734a87d);
        let u = StageUse::parse("4 tex=0,2 smp=- img=- imgw=- ubo=3:64 ssbo=- ssbow=- pc=0 va=- any=tex").unwrap();
        assert_eq!((u.tex[0], u.ubo, u.ubo_used[3], u.tex_any), (0b101, 0b1000, 64, true));
    }
}

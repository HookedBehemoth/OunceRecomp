//! ounce dlist show <frame> <n>: one command whole, from the file alone: its state, the uniform blocks, pushed constants and
//! storage buffers its stages read as numbers, and a draw's vertices by attribute (docs/dlist.md "Find a wrong draw").

use super::*;
use crate::dlist_bin::{g, Missing};

/// What is printed of a command
pub struct Want {
    /// rows of 16 bytes a buffer (0: all)
    pub rows: usize,
    /// vertices, in the order of the indices (0: all)
    pub vertices: usize,
    /// matrices of uniform blocks applied to the position in turn
    pub matrices: Vec<MatrixAt>,
    /// the attribute that is the position (None: the first the vertex stage loads)
    pub position: Option<usize>,
}

/// A matrix of rows in a uniform block of a stage: "<stage>:<slot>@<offset>[:3]" (:3: three rows, the fourth 0 0 0 1)
#[derive(Debug, PartialEq)]
pub struct MatrixAt {
    key: String,
    offset: usize,
    rows: usize,
}

impl MatrixAt {
    pub fn parse(s: &str) -> Option<MatrixAt> {
        let (block, at) = s.split_once('@')?;
        let (stage, slot) = block.split_once(':')?;
        let (at, rows) = match at.split_once(':') {
            Some((at, "3")) => (at, 3),
            Some((at, "4")) => (at, 4),
            Some(_) => return None,
            None => (at, 4),
        };
        let offset = match at.strip_prefix("0x") {
            Some(h) => usize::from_str_radix(h, 16).ok()?,
            None => at.parse().ok()?,
        };
        Some(MatrixAt { key: format!("ubo:{}:{}", stage.parse::<u32>().ok()?, slot.parse::<u32>().ok()?), offset, rows })
    }
}

fn u32_at(b: &[u8], o: usize) -> Option<u32> {
    Some(u32::from_le_bytes(b.get(o..o + 4)?.try_into().unwrap()))
}

/// A word as what it most likely is: a float of a usual size, a small integer, else hex
fn word(v: u32) -> String {
    let f = f32::from_bits(v);
    if f == 0.0 {
        if v == 0 { "0".into() } else { "-0".into() }
    } else if f.is_finite() && (1e-12..1e12).contains(&f.abs()) {
        g(f as f64)
    } else if v < 1 << 20 {
        format!("{v}u")
    } else {
        format!("{v:#x}")
    }
}

/// Bytes as rows of four words, runs of equal rows as one; at most `max` rows (0: all)
fn rows_text(b: &[u8], base: usize, max: usize) -> String {
    let mut s = String::new();
    let row = |i: usize| &b[i * 16..(i * 16 + 16).min(b.len())];
    let n = b.len().div_ceil(16);
    let (mut i, mut shown) = (0, 0);
    while i < n {
        if max != 0 && shown == max {
            let _ = writeln!(s, "    ... {} more bytes (--rows N, 0: all)", b.len() - i * 16);
            break;
        }
        let same = (i + 1..n).take_while(|&k| row(k) == row(i)).count();
        let words: Vec<String> = row(i).chunks(4).map(|w| if w.len() == 4 { word(u32::from_le_bytes(w.try_into().unwrap())) } else { format!("{w:02x?}") }).collect();
        let _ = writeln!(s, "    +{:#06x}  {}{}", base + i * 16, words.join("  "), if same > 0 { format!("   (the same to +{:#x})", base + (i + same) * 16 + 15) } else { String::new() });
        i += same + 1;
        shown += 1;
    }
    s
}

// ---- vertex attributes

#[derive(Clone, Copy, PartialEq)]
enum Number {
    Unorm,
    Snorm,
    Uint,
    Sint,
    Float,
}

/// A vertex format by nvn::Format's number: its channels, a channel's bits (10: 10, 10, 10 and 2 in a word; 11: r11g11b10f)
/// and how they read
fn format_of(n: u32) -> Option<(usize, u32, Number)> {
    use Number::*;
    const SMALL: [Number; 4] = [Unorm, Snorm, Uint, Sint];
    const HALF: [Number; 5] = [Float, Unorm, Snorm, Uint, Sint];
    const WHOLE: [Number; 3] = [Float, Uint, Sint];
    Some(match n {
        // (12 a channel count: 8 bits, 16 bits, 32 bits)
        0x01..=0x30 => {
            let (channels, k) = ((n as usize - 1) / 12 + 1, (n as usize - 1) % 12);
            match k {
                0..=3 => (channels, 8, SMALL[k]),
                4..=8 => (channels, 16, HALF[k - 4]),
                _ => (channels, 32, WHOLE[k - 9]),
            }
        }
        0x3d => (4, 10, Unorm),
        0x3e => (4, 10, Uint),
        0x3f => (3, 11, Float),
        // (integers read as floats: 8, 16 and 32 bits a channel count, unsigned and signed)
        0x51..=0x68 => {
            let k = n as usize - 0x51;
            (k / 6 + 1, 8 << (k % 6 / 2), if k % 2 == 0 { Uint } else { Sint })
        }
        0x69 => (4, 10, Snorm),
        0x6a | 0x6c => (4, 10, Sint),
        0x6b => (4, 10, Uint),
        _ => return None,
    })
}

/// A small float of `mantissa` bits under a 5-bit exponent
fn small_float(v: u32, mantissa: u32) -> f64 {
    let (m, e) = (v & ((1 << mantissa) - 1), v >> mantissa & 31);
    let frac = m as f64 / (1u32 << mantissa) as f64;
    match e {
        0 => frac * 2f64.powi(-14),
        31 if m == 0 => f64::INFINITY,
        31 => f64::NAN,
        _ => (1.0 + frac) * 2f64.powi(e as i32 - 15),
    }
}

fn number(raw: u32, bits: u32, how: Number) -> f64 {
    let signed = ((raw << (32 - bits)) as i32 >> (32 - bits)) as f64;
    match how {
        Number::Unorm => raw as f64 / ((1u64 << bits) - 1) as f64,
        Number::Snorm => (signed / ((1u64 << (bits - 1)) - 1) as f64).max(-1.0),
        Number::Uint => raw as f64,
        Number::Sint => signed,
        Number::Float if bits == 32 => f32::from_bits(raw) as f64,
        Number::Float => small_float(raw & 0x7fff, 10) * if raw >> 15 & 1 != 0 { -1.0 } else { 1.0 },
    }
}

/// An attribute's value at the start of b (None: past its end, or a format no attribute has)
fn attribute(b: &[u8], format: u32) -> Option<Vec<f64>> {
    let (channels, bits, how) = format_of(format)?;
    if bits == 10 || bits == 11 {
        let v = u32_at(b, 0)?;
        return Some(if bits == 11 {
            vec![small_float(v & 0x7ff, 6), small_float(v >> 11 & 0x7ff, 6), small_float(v >> 22, 5)]
        } else {
            [(0, 10), (10, 10), (20, 10), (30, 2)].iter().map(|&(at, n)| number(v >> at & ((1 << n) - 1), n, how)).collect()
        });
    }
    let size = bits as usize / 8;
    (0..channels).map(|c| Some(number(b.get(c * size..(c + 1) * size)?.iter().rev().fold(0, |v, &x| v << 8 | x as u32), bits, how))).collect()
}

fn values(v: &[f64]) -> String {
    format!("({})", v.iter().map(|x| g(*x)).collect::<Vec<_>>().join(", "))
}

struct Attribute {
    k: usize,
    format: u32,
    offset: u64,
    /// (its stream's address, bytes, stride and divisor)
    addr: u64,
    size: u64,
    stride: u64,
    divisor: u64,
    stream: usize,
}

/// A draw's vertices: how its indices are read, and the instances
struct Shape {
    indices: Option<(u64, usize)>,
    first: u64,
    count: u64,
    base: i64,
    instance: u64,
}

fn arg(w: &[&str], pre: &str) -> Option<i64> {
    w.iter().find_map(|x| x.strip_prefix(pre)?.parse().ok())
}
fn hex_word(w: &[&str], pre: &str) -> u64 {
    w.iter().find_map(|x| u64::from_str_radix(x.strip_prefix(pre)?, 16).ok()).unwrap_or(0)
}
/// "<address>+<size>" (hex, decimal)
fn range(v: &str) -> Option<(u64, u64)> {
    let (a, n) = v.split('#').next()?.split_once('+')?;
    Some((u64::from_str_radix(a, 16).ok()?, n.parse().ok()?))
}

impl Frame {
    /// The bytes the file has from an address on, at most n; else why there are none
    fn memory_at(&self, addr: u64, n: u64) -> Result<&[u8], String> {
        if self.version < 5 {
            return Err(format!("not in this file (version {}: from 5 on)", self.version));
        }
        let i = self.memory.partition_point(|m| m.addr <= addr);
        let Some(m) = i.checked_sub(1).map(|i| &self.memory[i]).filter(|m| addr - m.addr < m.size) else {
            return Err("not in the file (no command was found to read it)".into());
        };
        match (&m.bytes, m.missing) {
            (Some(b), _) => {
                let at = (addr - m.addr) as usize;
                Ok(&b[at.min(b.len())..b.len().min(at.saturating_add(n as usize))])
            }
            (None, Missing::GpuOnly) => Err("graphics memory only the GPU has".into()),
            (None, Missing::FrameLimit) => Err("not kept (past what is kept of a frame)".into()),
            (None, _) => Err("not readable at the capture".into()),
        }
    }

    /// The commands whose stages write a storage buffer that overlaps a range
    fn storage_writers(&self, addr: u64, size: u64) -> Vec<usize> {
        let mut out = Vec::new();
        for a in &self.actions {
            if !DRAWS.contains(&a.op.as_str()) && !a.op.starts_with("disp") {
                continue;
            }
            let compute = a.op.starts_with("disp");
            let Some(uses) = self.uses_of(a) else { continue };
            let hit = uses.iter().filter(|u| (u.stage == 5) == compute).any(|u| {
                (0..16).filter(|s| u.ssbo_written >> s & 1 != 0).any(|s| {
                    self.st(a).get(&format!("ssbo:{}:{s}", u.stage)).and_then(range).is_some_and(|(b, n)| b < addr + size && addr < b + n)
                })
            });
            if hit {
                out.push(a.n);
            }
        }
        out
    }

    fn attributes(&self, a: &Action) -> Vec<Attribute> {
        let loaded = self.uses_of(a).and_then(|v| v.iter().find(|u| u.stage == 0)).map_or(0xffff, |u| u.attrs);
        (0..16usize)
            .filter(|k| loaded >> k & 1 != 0)
            .filter_map(|k| {
                let st = self.st(a);
                let v: Vec<u64> = st.get(&format!("va:{k}"))?.split(':').filter_map(|x| x.parse().ok()).collect();
                let [format, offset, stream] = v[..] else { return None };
                if format == 0 {
                    return None;
                }
                let (stride, divisor) = st.get(&format!("vs:{stream}")).and_then(|v| v.split_once('/')).and_then(|(s, d)| Some((s.parse().ok()?, d.parse().ok()?))).unwrap_or((0, 0));
                let (addr, size) = st.get(&format!("vb:{stream}")).and_then(range).unwrap_or((0, 0));
                Some(Attribute { k, format: format as u32, offset, addr, size, stride, divisor, stream: stream as usize })
            })
            .collect()
    }

    /// The draws a command makes: one, or an indirect one's (each as its arguments say)
    fn shapes(&self, a: &Action, out: &mut String) -> Vec<Shape> {
        let w: Vec<&str> = a.args.split(' ').collect();
        let unit = |w: &[&str]| match arg(w, "u") {
            Some(0) => 1usize,
            Some(1) => 2,
            _ => 4,
        };
        let num = |k: usize| w.get(k).and_then(|x| x.parse::<i64>().ok()).unwrap_or(0);
        match a.op.as_str() {
            "draw" => vec![Shape { indices: None, first: num(1).max(0) as u64, count: num(2).max(0) as u64, base: 0, instance: arg(&w, "b").unwrap_or(0).max(0) as u64 }],
            "drawx" => vec![Shape { indices: Some((hex_word(&w, "ib="), unit(&w))), first: 0, count: num(2).max(0) as u64, base: arg(&w, "v").unwrap_or(0), instance: arg(&w, "b").unwrap_or(0).max(0) as u64 }],
            "drawind" => {
                let (at, indexed) = (hex_word(&w, "args="), w.first() == Some(&"x"));
                let n = if indexed { 5 } else { 4 };
                let stride = arg(&w, "stride").filter(|s| *s > 0).unwrap_or(4 * n as i64) as u64;
                let mut v = Vec::new();
                for i in 0..arg(&w, "max").unwrap_or(1).clamp(1, 256) as u64 {
                    let b = match self.memory_at(at + stride * i, 4 * n as u64) {
                        Ok(b) if b.len() == 4 * n => b,
                        Ok(_) => break,
                        Err(why) => {
                            let _ = writeln!(out, "  arguments {:x}: {why}", at + stride * i);
                            break;
                        }
                    };
                    let x: Vec<u32> = (0..n).map(|k| u32_at(b, 4 * k).unwrap()).collect();
                    if x[0] == 0 || x[1] == 0 {
                        continue;
                    }
                    let _ = writeln!(out, "  arguments {i}: count {} instances {} first {} base {}", x[0], x[1], x[2], x[3..].iter().map(|b| (*b as i32).to_string()).collect::<Vec<_>>().join(", instance "));
                    v.push(if indexed {
                        Shape { indices: Some((hex_word(&w, "ib="), unit(&w))), first: x[2] as u64, count: x[0] as u64, base: x[3] as i32 as i64, instance: x[4] as u64 }
                    } else {
                        Shape { indices: None, first: x[2] as u64, count: x[0] as u64, base: 0, instance: x[3] as u64 }
                    });
                }
                v
            }
            _ => Vec::new(),
        }
    }

    /// The indices of a draw in order (a strip's restart as None); an error names what is missing
    fn index_list(&self, a: &Action, s: &Shape) -> Result<Vec<Option<u32>>, String> {
        let Some((addr, unit)) = s.indices else { return Ok((s.first..s.first + s.count).map(|i| Some(i as u32)).collect()) };
        let bytes = s.count * unit as u64;
        let b = self.memory_at(addr + s.first * unit as u64, bytes)?;
        if (b.len() as u64) < bytes {
            return Err(format!("{} of {bytes} bytes of its indices kept", b.len()));
        }
        let none = if unit == 4 { u32::MAX } else { (1u32 << (8 * unit)) - 1 };
        let restart = self.st(a).get("prestart").is_some_and(|v| !v.starts_with("0 "));
        Ok(b.chunks(unit).map(|c| c.iter().rev().fold(0u32, |v, &x| v << 8 | x as u32)).map(|v| (!(restart && v == none)).then_some(v)).collect())
    }

    /// The matrices, each four rows; an error names the one that is not there
    fn matrices(&self, a: &Action, want: &[MatrixAt]) -> Result<Vec<[[f64; 4]; 4]>, String> {
        want.iter()
            .map(|m| {
                let b = self.bytes_of(a, &m.key).ok_or_else(|| format!("{}: no such block bound, or its bytes are not in the file", m.key))?;
                let mut x = [[0.0, 0.0, 0.0, 0.0], [0.0; 4], [0.0; 4], [0.0, 0.0, 0.0, 1.0]];
                for (r, row) in x.iter_mut().enumerate().take(m.rows) {
                    for (c, v) in row.iter_mut().enumerate() {
                        *v = f32::from_bits(u32_at(b, m.offset + 16 * r + 4 * c).ok_or_else(|| format!("{}: {} bytes, no matrix at {:#x}", m.key, b.len(), m.offset))?) as f64;
                    }
                }
                Ok(x)
            })
            .collect()
    }

    fn vertices_text(&self, a: &Action, want: &Want) -> String {
        let mut out = String::new();
        let attrs = self.attributes(a);
        for x in &attrs {
            let kind = format_of(x.format).map_or_else(|| format!("format {:#x}", x.format), |(n, bits, how)| {
                let how = match how {
                    Number::Unorm => "unorm",
                    Number::Snorm => "snorm",
                    Number::Uint => "uint",
                    Number::Sint => "sint",
                    Number::Float => "float",
                };
                if bits == 10 { format!("10_10_10_2 {how}") } else if bits == 11 { "11_11_10 float".into() } else { format!("{n}x{bits} {how}") }
            });
            let div = if x.divisor != 0 { format!(", a value for {} instance(s)", x.divisor) } else { String::new() };
            let _ = writeln!(out, "  a{} {kind} at +{} of stream {} ({:x}+{}, stride {}{div})", x.k, x.offset, x.stream, x.addr, x.size, x.stride);
        }
        let shapes = self.shapes(a, &mut out);
        let Some(s) = shapes.first() else { return out };
        if shapes.len() > 1 {
            let _ = writeln!(out, "  (the first of its {} draws)", shapes.len());
        }
        let list = match self.index_list(a, s) {
            Ok(l) => l,
            Err(why) => {
                let _ = writeln!(out, "  indices: {why}");
                return out;
            }
        };
        let used: std::collections::BTreeSet<u32> = list.iter().flatten().copied().collect();
        if let (Some(lo), Some(hi)) = (used.first(), used.last()) {
            let _ = writeln!(out, "  {} indices, {} vertices of {lo}..{hi}, base {}", list.len(), used.len(), s.base);
        }
        let value = |x: &Attribute, v: u32| -> Result<Vec<f64>, String> {
            let at = if x.divisor != 0 { s.instance as i64 } else { s.base + v as i64 };
            let from = u64::try_from(at).ok().map(|n| n * x.stride + x.offset).filter(|f| *f < x.size).ok_or("past its buffer")?;
            attribute(self.memory_at(x.addr + from, 16.min(x.size - from))?, x.format).ok_or_else(|| "past what is kept".into())
        };
        // (what each attribute spans over the draw)
        for x in &attrs {
            let mut span: Option<(Vec<f64>, Vec<f64>)> = None;
            let mut lost: Option<(String, usize)> = None;
            for v in &used {
                match value(x, *v) {
                    Ok(n) => match &mut span {
                        None => span = Some((n.clone(), n)),
                        Some((lo, hi)) => {
                            for c in 0..n.len() {
                                lo[c] = lo[c].min(n[c]);
                                hi[c] = hi[c].max(n[c]);
                            }
                        }
                    },
                    Err(why) => lost = Some((why, lost.map_or(0, |l| l.1) + 1)),
                }
            }
            if let Some((lo, hi)) = span {
                let _ = writeln!(out, "  a{} from {} to {}", x.k, values(&lo), values(&hi));
            }
            if let Some((why, n)) = lost {
                let _ = writeln!(out, "  a{}: {n} vertices without a value: {why}", x.k);
            }
        }
        let place = attrs.iter().find(|x| want.position.is_none_or(|k| k == x.k));
        let clip = match (self.matrices(a, &want.matrices), place) {
            (_, _) if want.matrices.is_empty() => None,
            (Ok(m), Some(x)) => Some((m, x)),
            (Err(why), _) => {
                let _ = writeln!(out, "  --matrix {why}");
                None
            }
            (_, None) => {
                let _ = writeln!(out, "  --position: the vertex stage loads no such attribute");
                None
            }
        };
        let viewport: Vec<f64> = self.st(a).get("vp").and_then(|v| v.split(' ').nth(1)).map(|v| v.split(',').filter_map(|x| x.parse().ok()).collect()).unwrap_or_default();
        let project = |v: u32| -> Option<[f64; 4]> {
            let (ms, x) = clip.as_ref()?;
            let n = value(x, v).ok()?;
            let mut p = [n[0], n.get(1).copied().unwrap_or(0.0), n.get(2).copied().unwrap_or(0.0), 1.0];
            for m in ms {
                p = std::array::from_fn(|r| (0..4).map(|c| m[r][c] * p[c]).sum());
            }
            Some(p)
        };
        if let Some((_, x)) = &clip {
            let behind = used.iter().filter_map(|v| project(*v)).filter(|p| p[3] <= 0.0).count();
            let _ = writeln!(out, "  a{} through the matrices given (the stage may do more): {behind} of {} vertices behind the camera", x.k, used.len());
        }
        let max = if want.vertices == 0 { list.len() } else { want.vertices };
        for (i, v) in list.iter().enumerate().take(max) {
            let Some(v) = v else {
                let _ = writeln!(out, "  [{i}] restart");
                continue;
            };
            let _ = write!(out, "  [{i}] v{v}");
            for x in &attrs {
                let _ = write!(out, "  a{}={}", x.k, value(x, *v).map_or_else(|why| format!("? {why}"), |n| values(&n)));
            }
            if let Some(p) = project(*v) {
                let _ = write!(out, "  clip={}", values(&p));
                if p[3] <= 0.0 {
                    out.push_str(" behind the camera");
                } else if let [x, y, w, h] = viewport[..] {
                    // (the picture's rows from the top: a viewport's y runs up)
                    let _ = write!(out, " at {},{}", g(x + (p[0] / p[3] + 1.0) / 2.0 * w), g(y + (1.0 - p[1] / p[3]) / 2.0 * h));
                }
            }
            out.push('\n');
        }
        if list.len() > max {
            let _ = writeln!(out, "  ... {} more (--vertices N, 0: all)", list.len() - max);
        }
        out
    }

    /// A command whole
    pub fn whole(&self, n: usize, want: &Want) -> Result<String, String> {
        let a = self.actions.get(n).ok_or_else(|| format!("no command #{n}: the frame has {}", self.actions.len()))?;
        let mut out = format!("{}\n", self.line(a));
        let reads = self.reads(a);
        let (draw, disp) = (DRAWS.contains(&a.op.as_str()), a.op.starts_with("disp"));
        // (a stage the command runs: a dispatch the compute one, a draw the others)
        let runs = |stage: &str| if disp { stage == "5" } else { stage != "5" };
        let mut blocks: Vec<String> = Vec::new();
        out.push_str("state\n");
        for (id, k, v) in self.st(a).iter() {
            let meta = self.table.meta(id);
            let mut parts = k.split(':');
            let (kind, stage) = (parts.next().unwrap_or(""), parts.next().unwrap_or(""));
            if meta.vertex.is_some() || !Self::stage_used(&reads, meta) || (meta.staged.is_some() && !((draw || disp) && runs(stage))) {
                continue;
            }
            match kind {
                "ubo" | "pc" | "ssbo" => blocks.push(k.to_string()),
                "tex" | "img" => {
                    let _ = writeln!(out, "  {k} = {v} {}", self.handle(v));
                }
                "rt" => {
                    let _ = writeln!(out, "  rt = {}", self.rt(v));
                }
                "prog" => {
                    let _ = writeln!(out, "  prog = {} ({v})", self.prog(a).0);
                }
                _ if draw || !meta.binding => {
                    let _ = writeln!(out, "  {k} = {v}");
                }
                _ => {}
            }
        }
        if self.uses_of(a).is_none() && (draw || disp) {
            out.push_str("  (what its program reads is not known: every slot bound is given)\n");
        }
        for k in &blocks {
            let v = self.st(a).get(k).unwrap_or("");
            if let Some(slot) = k.strip_prefix("ssbo:") {
                let Some((addr, size)) = range(v) else { continue };
                let written = slot.split_once(':').and_then(|(s, i)| Some((s.parse::<i32>().ok()?, i.parse::<u32>().ok()?))).is_some_and(|(s, i)| {
                    self.uses_of(a).is_some_and(|u| u.iter().any(|u| u.stage == s && u.ssbo_written >> i & 1 != 0))
                });
                let _ = writeln!(out, "storage buffer {slot} {addr:x}+{size}{}", if written { ", written by it" } else { "" });
                let by = self.storage_writers(addr, size);
                if !by.is_empty() {
                    let few: Vec<String> = by.iter().take(8).map(|n| format!("#{n}")).collect();
                    let _ = writeln!(out, "  (the GPU writes it in this frame: {}{}; the bytes are those after the frame)", few.join(" "), if by.len() > 8 { " ..." } else { "" });
                }
                match self.memory_at(addr, size) {
                    Ok(b) => {
                        if (b.len() as u64) < size {
                            let _ = writeln!(out, "  (cut: the first {} of {size} bytes are in the file)", b.len());
                        }
                        out.push_str(&rows_text(b, 0, want.rows));
                    }
                    Err(why) => {
                        let _ = writeln!(out, "  {why}");
                    }
                }
                continue;
            }
            let push = k.starts_with("pc:");
            let _ = write!(out, "{} {} {v}", if push { "pushed constants" } else { "uniform block" }, &k[k.find(':').unwrap() + 1..]);
            match self.used_bytes(a, k) {
                Some((b, r, base)) => {
                    let _ = writeln!(out, "{}", if r.len() < b.len() { format!(", {} bytes read", r.len()) } else { String::new() });
                    out.push_str(&rows_text(&b[r], base, want.rows));
                }
                None => out.push_str("\n  its bytes are not in the file\n"),
            }
        }
        let w: Vec<&str> = a.args.split(' ').collect();
        let at = match a.op.as_str() {
            "dispind" => u64::from_str_radix(w[0], 16).unwrap_or(0),
            "mesh" => hex_word(&w, "args="),
            _ => 0,
        };
        if at != 0 {
            let what = match self.memory_at(at, 12) {
                Ok(b) if b.len() == 12 => b.chunks(4).map(|c| u32_at(c, 0).unwrap().to_string()).collect::<Vec<_>>().join(", "),
                Ok(_) => "cut".into(),
                Err(why) => why,
            };
            let _ = writeln!(out, "indirect arguments {at:x}: {what}");
        }
        if draw && a.op != "mesh" {
            out.push_str("vertices\n");
            out.push_str(&self.vertices_text(a, want));
        }
        Ok(out)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn attributes_read_by_their_format() {
        assert_eq!(attribute(&[0, 0x3c, 0, 0xc0, 0, 0, 1, 0], 0x29).unwrap(), [1.0, -2.0, 0.0, 2f64.powi(-24)]);
        assert_eq!(attribute(&[255, 0, 255, 0], 0x25).unwrap(), [1.0, 0.0, 1.0, 0.0]);
        assert_eq!(attribute(&1.5f32.to_le_bytes(), 0x0a).unwrap(), [1.5]);
        // (10, 10, 10, 2 signed: the greatest, the least held at -1, zero)
        assert_eq!(attribute(&(511u32 | 512 << 10 | 1 << 30).to_le_bytes(), 0x69).unwrap(), [1.0, -1.0, 0.0, 1.0]);
        assert_eq!(attribute(&[254, 3], 0x58).unwrap(), [-2.0, 3.0]);
        assert_eq!((format_of(0x22), format_of(0x30)).0.map(|f| (f.0, f.1)), Some((3, 32)));
        assert!(attribute(&[0, 0], 0x0a).is_none() && format_of(0x35).is_none());
    }

    #[test]
    fn a_draw_reads_its_vertices_through_its_indices() {
        // (two attributes in a stream of 12 bytes a vertex: a position of three halves and one more, a colour)
        let text = "dlist 1 present 5\ns 0 q1\nl 1 layer\nvp 0 0,0,100,50\nubo 0 0 5000+64#00000000\nva 0 41:0:0 37:8:0\nvs 0 12/0\nvb 0 2000+48\nprog 9 0x3\n\
                    drawx tris u1 3 i1 v1 b0 ib=1000\ne\np 9 0:aa\npu 9 0 tex=- smp=- img=- imgw=- ubo=0:64 ssbo=- ssbow=- pc=0 va=0,1\n";
        let mut c = dlist_bin::Capture::parse(text);
        // (the block: x and y as they are, w = z)
        let m: Vec<u8> = [1f32, 0., 0., 0., 0., 1., 0., 0., 0., 0., 1., 0., 0., 0., 1., 0.].iter().flat_map(|v| v.to_le_bytes()).collect();
        let at = c.items.iter().position(|i| i.op == "ubo").unwrap();
        c.items[at].bytes = vec![Arc::from(m)];
        let mut f = Frame::of(Path::new("t"), &c, None);
        let half = |v: [u16; 4]| v.iter().flat_map(|h| h.to_le_bytes()).collect::<Vec<u8>>();
        // (kept from vertex 1 on, as the capture keeps what the indices reach: 1, 2 and 0 from the base 1)
        let mut b = [half([0, 0, 0x3c00, 0x3c00]), vec![255, 0, 0, 255]].concat();
        b.extend([half([0x3c00, 0, 0x4000, 0x3c00]), vec![0, 255, 0, 255]].concat());
        b.extend([half([0, 0x3c00, 0xbc00, 0x3c00]), vec![0, 0, 255, 255]].concat());
        let mem = |addr: u64, b: Vec<u8>| dlist_bin::Memory { addr, size: b.len() as u64, bytes: Some(Arc::from(b)), missing: Missing::None };
        f.memory = vec![mem(0x1000, vec![1, 0, 2, 0, 0, 0]), mem(0x200c, b)];
        let want = Want { rows: 0, vertices: 2, matrices: vec![MatrixAt::parse("0:0@0").unwrap()], position: None };
        f.version = 4;
        assert!(f.whole(0, &want).unwrap().contains("indices: not in this file"));
        f.version = 5;
        let t = f.whole(0, &want).unwrap();
        for s in [
            "3 indices, 3 vertices of 0..2, base 1",
            "a0 from (0, 0, -1, 1) to (1, 1, 2, 1)",
            "1 of 3 vertices behind the camera",
            "[0] v1  a0=(1, 0, 2, 1)  a1=(0, 1, 0, 1)  clip=(1, 0, 2, 2) at 75,25",
            "[1] v2  a0=(0, 1, -1, 1)  a1=(0, 0, 1, 1)  clip=(0, 1, -1, -1) behind the camera",
            "... 1 more",
        ] {
            assert!(t.contains(s), "{s} in\n{t}");
        }
        assert!(f.whole(1, &want).is_err());
    }

    #[test]
    fn a_matrix_is_named_by_its_block_and_offset() {
        assert_eq!(MatrixAt::parse("0:1@0x30:3"), Some(MatrixAt { key: "ubo:0:1".into(), offset: 0x30, rows: 3 }));
        assert_eq!(MatrixAt::parse("0:0@48"), Some(MatrixAt { key: "ubo:0:0".into(), offset: 48, rows: 4 }));
        assert!(MatrixAt::parse("0@4").is_none() && MatrixAt::parse("0:0@4:2").is_none());
    }

    #[test]
    fn equal_rows_are_one_line() {
        let mut b = vec![0u8; 48];
        b.extend(1f32.to_le_bytes());
        assert_eq!(rows_text(&b, 0, 0), "    +0x0000  0  0  0  0   (the same to +0x2f)\n    +0x0030  1\n");
        assert!(rows_text(&b, 0, 1).ends_with("... 4 more bytes (--rows N, 0: all)\n"));
    }
}

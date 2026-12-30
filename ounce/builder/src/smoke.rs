//! The smoke test's verdict (`ounce test`): did anything blow up in one run? About ten lines, never the log.
//!
//! Against the test's golden folder (the data folder's `<game>/golden/<test>/`: golden.json, known.txt) it checks:
//! - a crash: the runtime's CRASH: report or a FATAL: line in log.txt (the run's crash.txt, crash.rs, is printed), and a
//!   run that did not run to its end (run.out: it exited or a signal ended it before its last present),
//!   and one that hung or was given up before its last present (`stall (presents)`). How long a run took is no part of
//!   the verdict;
//! - fatal signs in log.txt (device lost, Vulkan errors, traps) and a run that stopped presenting;
//! - pictures from present `skip` through `last` (Span): a 64-bit DCT perceptual hash of each screenshot against the
//!   golden runs' shots near the same present (Hamming distance; two near-black shots are equal, one black and one not
//!   a failure), and its colours in a 16 x 9 thumbnail, which catch a missing layer the hash does not (Kokiri's grass);
//! - rough numbers: steady fps and replay times from the renderer's log lines, peak RSS, the least free and the most
//!   shared memory; shown beside the golden run's;
//! - the frame cost, which a frame-rate cap hides: CPU ms a frame in all, the busiest thread group's and the
//!   renderer's sender's (the runtime's `cpu:` line), the GPU's busy ms a frame (`gputime:`, the timestamps
//!   debug.gputime takes; every test runs with it). They follow the PC's load, so they are only shown: two builds' are
//!   compared by runs side by side (`ounce test --repeat <n> --against <build>`);
//! - OoT's glyph uploads a frame (`assets: glyphs`), a count: more than a test's `max_glyph_up` fails;
//! - counts against the golden runs': the renderer's draws a frame ("draws a frame: <n> drawn", every 600 presents;
//!   off by DRAWS_LOW / DRAWS_HIGH of the golden runs' range fails) and libs' vfx totals ("vfx count: <what> <n>",
//!   logged at each power of ten, so only the power of ten is compared: none where the golden runs have some, or more
//!   than one power of ten outside their range, fails);
//! - how many draws waited for their program is only told;
//! - a scenario (input.scenario, libs/src/ounce/ounce_Scenario.h): its "scenario: FAIL" lines (an assert that did not hold, a game
//!   command refused) and a run whose scenario did not reach its end ("scenario: done") fail;
//! - warning and error groups: log lines that look like one, normalised (numbers and addresses masked), less the known
//!   ones (known.txt: one normalised line each, or `re:<regex>`; `#` comments). New ones are listed; new error-like
//!   ones fail.
//!
//! `record` adds the run to the golden set instead (its hashes, its numbers and counts, the build from the log's runtime
//! line, and its warning groups as known); a run that crashed, ended early or whose scenario failed is not recorded. The
//! hash and the normalised lines are made exactly as the Python verdict before it made them, so older golden sets hold.

use regex::Regex;
use serde_json::{json, Map, Value};
use std::collections::{BTreeMap, HashMap};
use std::path::Path;

/// of 64 bits
const HASH_BAD: u32 = 12;
/// the mean luminance below which a shot counts as black
const DARK: f64 = 8.0;
/// The colour thumbnail's cells (16 x 9: 80-pixel squares at 1280 x 720). A cell is off when a channel of its mean
/// differs from the golden shot's by more than CELL_BAD, and a shot is bad when CELLS_BAD cells (or the test's cells_bad) are off against every
/// golden run. The hash misses a layer that changes colour but not shape: Kokiri's grass gone moves 14 to 17 cells,
/// golden runs of the same scene at most 4.
const THUMB_W: usize = 16;
const THUMB_H: usize = 9;
const CELL_BAD: u8 = 12;
pub const CELLS_BAD: usize = 8;
/// A single-present glitch (shots/flicker.txt, the flicker_from setting): a present whose brightness jumps against the
/// present before it and comes back at the one after, by more than GLITCH_FRAME of the whole frame's mean, or by more
/// than GLITCH_CELL grey levels in GLITCH_CELLS of the 16 x 9 cells. A layer drawn one present and missing the next
/// (vegetation culled from an unwritten list) does this; motion and fades move one way.
const GLITCH_FRAME: f64 = 0.015;
const GLITCH_CELL: i32 = 12;
const GLITCH_CELLS: usize = 4;
/// draws a frame below DRAWS_LOW of the golden runs' least, or above DRAWS_HIGH of their most, fail (Link stands still:
/// golden runs of one scene differ by a few per cent; a layer gone is more)
const DRAWS_LOW: f64 = 0.8;
const DRAWS_HIGH: f64 = 1.25;

struct Patterns {
    crash: Regex,
    fatal: Regex,
    warn: Regex,
    errish: Regex,
    lead: Regex,
    hex: Regex,
    long_hex: Regex,
    num: Regex,
    presents: Regex,
    replay: Regex,
    cpu: Regex,
    sender: Regex,
    gpu: Regex,
    glyphs: Regex,
    vfx: Regex,
    draws: Regex,
    waited: Regex,
    build: Regex,
}

impl Patterns {
    fn new() -> Patterns {
        let r = |s: &str| Regex::new(s).unwrap();
        Patterns {
            crash: r(r"\] (?:CRASH|FATAL): "),
            fatal: r(r"(?i)device lost|DEVICE_LOST|VK_ERROR_|segmentation fault|SIGSEGV|SIGABRT|a64_trap|unhandled exception|stack overflow|terminate called|Assertion .* failed"),
            warn: r(r"(?i)\b(warn(ing)?|error|fail(ed|s|ure)?|assert|abort|unhandled|unimplemented|stub(bed)?|timeout|timed out|invalid|mismatch(es)?|stale|lost)\b"),
            errish: r(r"(?i)\b(error|assert|abort|unhandled|lost)\b"),
            lead: r(r"^\[[^\]]*\]\s*"),
            hex: r(r"0x[0-9a-fA-F]+"),
            long_hex: r(r"\b[0-9a-f]{8,}\b"),
            num: r(r"\d+(\.\d+)?"),
            presents: r(r"vk: (\d+) presents, ([\d.]+) fps"),
            replay: r(r"replay time \(ms\): submit ([\d.]+).*?draw ([\d.]+)"),
            cpu: r(r"cpu: \d+ presents: ([\d.]+) ms a frame in all(?:, [\d.]+ ready without a core)?; by thread group: ([^,]+?) ([\d.]+)(?:,| \(|$)"),
            sender: r(r"direct sender ([\d.]+)"),
            gpu: r(r"gputime: \d+ GPU frames: busy ([\d.]+) ms a frame"),
            glyphs: r(r"assets: glyphs over the last (\d+) presents: \d+ cells, (\d+) uploads"),
            vfx: r(r"\] vfx count: (.+) (\d+)$"),
            draws: r(r"\] direct: draws a frame: ([\d.]+) drawn"),
            waited: r(r"draws that waited for their variant (\d+ \([^)]*\))"),
            build: r(r"\] runtime (\S+)"),
        }
    }

    /// a log line as its group: the leading [time] gone, addresses and numbers masked, at most 200 characters
    fn norm(&self, line: &str) -> String {
        let l = self.lead.replace(line, "");
        let l = self.hex.replace_all(&l, "#");
        let l = self.long_hex.replace_all(&l, "#");
        let l = self.num.replace_all(&l, "N");
        l.chars().take(200).collect()
    }
}

fn clip(s: &str) -> String {
    s.trim().chars().take(200).collect()
}

/// PIL's 8-bit resampling coefficients for one axis (Resample.c: precompute_coeffs, normalize_coeffs_8bpc), Lanczos 3
fn coeffs(in_size: usize, out_size: usize) -> Vec<(usize, Vec<i64>)> {
    fn sinc(x: f64) -> f64 {
        if x == 0.0 { 1.0 } else { (x * std::f64::consts::PI).sin() / (x * std::f64::consts::PI) }
    }
    let lanczos = |x: f64| if (-3.0..3.0).contains(&x) { sinc(x) * sinc(x / 3.0) } else { 0.0 };
    let scale = in_size as f64 / out_size as f64;
    let fscale = scale.max(1.0);
    let support = 3.0 * fscale;
    (0..out_size)
        .map(|xx| {
            let center = (xx as f64 + 0.5) * scale;
            let xmin = ((center - support + 0.5) as i64).max(0) as usize;
            let xmax = ((center + support + 0.5) as i64).min(in_size as i64) as usize;
            let k: Vec<f64> = (xmin..xmax).map(|x| lanczos((x as f64 - center + 0.5) / fscale)).collect();
            let ww: f64 = k.iter().sum();
            let k = k.iter().map(|&w| {
                let w = if ww != 0.0 { w / ww } else { w };
                let f = w * (1u64 << 22) as f64;
                (if w < 0.0 { -0.5 + f } else { 0.5 + f }) as i64
            });
            (xmin, k.collect())
        })
        .collect()
}

fn clip8(v: i64) -> u8 {
    if v >= 255 << 22 {
        255
    } else if v <= 0 {
        0
    } else {
        (v >> 22) as u8
    }
}

/// PIL's `resize((w, h), LANCZOS)` of an 8-bit grey picture: horizontally, then vertically, rounded to 8 bits between
fn resize(px: &[u8], w: usize, h: usize, ow: usize, oh: usize) -> Vec<u8> {
    let (cx, cy) = (coeffs(w, ow), coeffs(h, oh));
    let mut tmp = vec![0u8; ow * h];
    for y in 0..h {
        for (xx, (xmin, k)) in cx.iter().enumerate() {
            let s = k.iter().enumerate().fold(1i64 << 21, |s, (i, &c)| s + px[y * w + xmin + i] as i64 * c);
            tmp[y * ow + xx] = clip8(s);
        }
    }
    let mut out = vec![0u8; ow * oh];
    for (yy, (ymin, k)) in cy.iter().enumerate() {
        for x in 0..ow {
            let s = k.iter().enumerate().fold(1i64 << 21, |s, (i, &c)| s + tmp[(ymin + i) * ow + x] as i64 * c);
            out[yy * ow + x] = clip8(s);
        }
    }
    out
}

/// A PNG as 8-bit RGB pixels, with its size.
fn rgb(path: &Path) -> Result<(Vec<[u8; 3]>, usize, usize), String> {
    let f = std::fs::File::open(path).map_err(|e| e.to_string())?;
    let mut d = png::Decoder::new(std::io::BufReader::new(f));
    d.set_transformations(png::Transformations::EXPAND | png::Transformations::STRIP_16);
    let mut r = d.read_info().map_err(|e| e.to_string())?;
    let mut buf = vec![0; r.output_buffer_size().ok_or("too large")?];
    let info = r.next_frame(&mut buf).map_err(|e| e.to_string())?;
    let (w, h) = (info.width as usize, info.height as usize);
    let n = match info.color_type {
        png::ColorType::Grayscale => 1,
        png::ColorType::GrayscaleAlpha => 2,
        png::ColorType::Rgb => 3,
        png::ColorType::Rgba => 4,
        c => return Err(format!("{c:?} pictures")),
    };
    let px = buf[..info.buffer_size()]
        .chunks_exact(info.line_size)
        .flat_map(|row| row[..w * n].chunks_exact(n))
        .map(|p| if n < 3 { [p[0]; 3] } else { [p[0], p[1], p[2]] })
        .collect();
    Ok((px, w, h))
}

/// RGB pixels as 8-bit grey (PIL's convert("L"): ITU-R 601-2 in 16-bit fixed point).
fn grey(px: &[[u8; 3]]) -> Vec<u8> {
    px.iter().map(|p| ((p[0] as u32 * 19595 + p[1] as u32 * 38470 + p[2] as u32 * 7471 + 0x8000) >> 16) as u8).collect()
}

/// The shot's colours in THUMB_W x THUMB_H cells, each its pixels' mean, as hex (RGB per cell, rows from the top).
fn thumb(px: &[[u8; 3]], w: usize, h: usize) -> String {
    let mut out = String::with_capacity(THUMB_W * THUMB_H * 6);
    for cy in 0..THUMB_H {
        let (y0, y1) = (cy * h / THUMB_H, ((cy + 1) * h / THUMB_H).max(cy * h / THUMB_H + 1));
        for cx in 0..THUMB_W {
            let (x0, x1) = (cx * w / THUMB_W, ((cx + 1) * w / THUMB_W).max(cx * w / THUMB_W + 1));
            let mut sum = [0u64; 3];
            for y in y0..y1.min(h) {
                for p in &px[y * w + x0..y * w + x1.min(w)] {
                    for c in 0..3 {
                        sum[c] += p[c] as u64;
                    }
                }
            }
            let n = ((y1.min(h) - y0) * (x1.min(w) - x0)).max(1) as u64;
            for v in sum {
                out.push_str(&format!("{:02x}", (v + n / 2) / n));
            }
        }
    }
    out
}

/// How many cells of two thumbnails differ by more than CELL_BAD in a channel (None: one is not a thumbnail).
fn cells_off(a: &str, b: &str) -> Option<usize> {
    let dec = |s: &str| -> Option<Vec<u8>> {
        (s.len() == THUMB_W * THUMB_H * 6).then_some(())?;
        (0..s.len()).step_by(2).map(|i| u8::from_str_radix(&s[i..i + 2], 16).ok()).collect()
    };
    let (a, b) = (dec(a)?, dec(b)?);
    Some(a.chunks_exact(3).zip(b.chunks_exact(3)).filter(|(x, y)| x.iter().zip(y.iter()).any(|(p, q)| p.abs_diff(*q) > CELL_BAD)).count())
}

/// The shot's perceptual hash (the 8x8 low frequencies of a 32x32 DCT, each above their median or not) and its mean.
fn hash_of(px: &[u8], w: usize, h: usize) -> (u64, f64) {
    let a: Vec<f64> = resize(px, w, h, 32, 32).into_iter().map(f64::from).collect();
    let c = |k: usize, n: usize| (std::f64::consts::PI * (2 * n + 1) as f64 * k as f64 / 64.0).cos();
    // (C a C^T, its top left 8x8)
    let mut ca = [[0f64; 32]; 8];
    for (k, row) in ca.iter_mut().enumerate() {
        for (j, v) in row.iter_mut().enumerate() {
            *v = (0..32).map(|n| c(k, n) * a[n * 32 + j]).sum();
        }
    }
    let mut d = [0f64; 64];
    for k in 0..8 {
        for l in 0..8 {
            d[k * 8 + l] = (0..32).map(|j| ca[k][j] * c(l, j)).sum();
        }
    }
    let mut rest = d[1..].to_vec();
    rest.sort_by(f64::total_cmp);
    let med = rest[rest.len() / 2];
    let hash = d.iter().fold(0u64, |h, &v| (h << 1) | (v > med) as u64);
    (hash, a.iter().sum::<f64>() / a.len() as f64)
}

/// A shot's signature: its hash and mean (None: unreadable), and its colour thumbnail.
type Shot = (Option<u64>, f64, String);

/// present -> its shot's signature
fn shots(run: &Path) -> BTreeMap<u64, Shot> {
    shot_files(run, "vk_").into_iter().filter_map(|(n, s)| Some((n.parse().ok()?, s))).collect()
}

/// The shots the run's scenario asked for, by name (its `shot` commands)
fn named_shots(run: &Path) -> BTreeMap<String, Shot> {
    shot_files(run, "shot_")
}

fn shot_files(run: &Path, start: &str) -> BTreeMap<String, Shot> {
    let mut out = BTreeMap::new();
    for e in std::fs::read_dir(run.join("shots")).into_iter().flatten().flatten() {
        let name = e.file_name().to_string_lossy().into_owned();
        let Some(n) = name.strip_prefix(start).and_then(|r| r.strip_suffix(".png")) else { continue };
        let sig = match rgb(&e.path()) {
            Ok((px, w, h)) => {
                let (hash, mean) = hash_of(&grey(&px), w, h);
                (Some(hash), mean, thumb(&px, w, h))
            }
            Err(_) => (None, 0.0, String::new()),
        };
        out.insert(n.to_string(), sig);
    }
    out
}

/// The shots a scenario asked for against the golden runs' of the same names, and whether one is bad or missing
fn compare_named(named: &BTreeMap<String, Shot>, golden: &[BTreeMap<String, Shot>], cells_bad: usize) -> (Vec<String>, bool) {
    if golden.is_empty() {
        return (vec!["pictures: no golden run has the scenario's shots (ounce test <game> --golden records one)".into()], true);
    }
    let (mut compared, mut bad) = (0, Vec::new());
    let (mut worst, mut cworst) = ((0, "-"), (0, "-"));
    for (name, shot) in named {
        let known: Vec<&Shot> = golden.iter().filter_map(|g| g.get(name)).collect();
        let d = compare_shot(shot, &known, cells_bad);
        let Some(distance) = d.distance else {
            bad.push(format!("  shot {name}: no golden run has it"));
            continue;
        };
        compared += 1;
        if distance < 98 && distance >= worst.0 {
            worst = (distance, name);
        }
        if let Some(cells) = d.cells.filter(|c| *c >= cworst.0) {
            cworst = (cells, name);
        }
        bad.extend(d.bad.into_iter().map(|w| format!("  shot {name}: {w}")));
    }
    let wanted: std::collections::BTreeSet<&String> = golden.iter().flat_map(|g| g.keys()).collect();
    bad.extend(wanted.into_iter().filter(|n| !named.contains_key(*n)).map(|n| format!("  shot {n}: missing")));
    let mut out = vec![
        format!("pictures: {compared} of the scenario's compared against {} golden run(s), worst distance {} (shot {}), {} bad", golden.len(), worst.0, worst.1, bad.len()),
        format!("colours: {compared} compared, worst {} of {} cells off (shot {}); bad from {cells_bad}", cworst.0, THUMB_W * THUMB_H, cworst.1),
    ];
    let failed = !bad.is_empty();
    out.extend(bad);
    (out, failed)
}

/// How a shot differs from the golden ones it may look like: the cells off, the hash's distance (None: no golden shot) and
/// what makes it bad
struct Difference {
    cells: Option<usize>,
    distance: Option<u32>,
    bad: Vec<String>,
}

fn compare_shot(shot: &Shot, golden: &[&Shot], cells_bad: usize) -> Difference {
    let (h, m, t) = shot;
    let mut bad = Vec::new();
    let cells = golden.iter().filter_map(|g| cells_off(t, &g.2)).min();
    if let Some(off) = cells.filter(|off| *off >= cells_bad) {
        bad.push(format!("colours: {off} of {} cells off", THUMB_W * THUMB_H));
    }
    let mut best: Option<(u32, Option<String>)> = None;
    for (gh, gm, _) in golden {
        let why = match (h, gh) {
            (None, _) | (_, None) => (99, Some("unreadable".to_string())),
            _ if *m < DARK && *gm < DARK => (0, None),
            _ if (*m < DARK) != (*gm < DARK) => (98, Some(format!("black vs not (mean {m:.0} vs {gm:.0})"))),
            (Some(a), Some(b)) => {
                let d = (a ^ b).count_ones();
                (d, (d > HASH_BAD).then(|| format!("hash distance {d}")))
            }
        };
        if best.as_ref().is_none_or(|b| why.0 < b.0) {
            best = Some(why);
        }
    }
    let distance = best.as_ref().map(|b| b.0);
    bad.extend(best.and_then(|b| b.1));
    Difference { cells, distance, bad }
}

/// The presents from each `warp` of the run's scenario until Link is in play, with the warp's line: its loads
fn loads(run: &Path) -> Vec<(u64, u64)> {
    let (mut out, mut warp) = (Vec::new(), None);
    for l in lines(&run.join("log.txt")) {
        if let Some((line, rest)) = l.split_once("] scenario: line ").and_then(|(_, t)| t.split_once(" at present ")) {
            let Some((present, command)) = rest.split_once(": ") else { continue };
            if let (true, Ok(line), Ok(present)) = (command.starts_with("warp "), line.parse::<u64>(), present.parse::<u64>()) {
                warp = Some((line, present));
            }
        } else if let Some((_, t)) = l.split_once("] player: in play (present ") {
            let present: Option<u64> = t.strip_suffix(')').and_then(|n| n.parse().ok());
            if let (Some((line, from)), Some(present)) = (warp, present) {
                if present > from {
                    out.push((line, present - from));
                    warp = None;
                }
            }
        }
    }
    out
}

/// A load that takes so much longer than the golden runs' longest is slower, not only another run's
const LOAD_SLOWER: f64 = 1.1;

/// The run's loads against the golden runs' (None: neither has any), and whether one is slower
fn compare_loads(now: &[(u64, u64)], gruns: &[Value]) -> Option<(Vec<String>, bool)> {
    let golden: Vec<Vec<(u64, u64)>> = gruns.iter().filter_map(|r| serde_json::from_value(r.get("loads")?.clone()).ok()).collect();
    if now.is_empty() || golden.is_empty() {
        return None;
    }
    let (mut changed, mut slower) = (Vec::new(), Vec::new());
    for (i, (line, n)) in now.iter().enumerate() {
        let known: Vec<u64> = golden.iter().filter_map(|g| g.get(i)).filter(|g| g.0 == *line).map(|g| g.1).collect();
        let (Some(least), Some(most)) = (known.iter().min(), known.iter().max()) else { continue };
        if *n as f64 > *most as f64 * LOAD_SLOWER {
            slower.push(format!("  LOAD line {line}: {n} presents (golden {least}-{most})"));
        } else if n < least || n > most {
            changed.push(format!("line {line}: {n} (golden {least}-{most})"));
        }
    }
    let total: u64 = now.iter().map(|l| l.1).sum();
    let mut out = vec![format!(
        "loads: {} of {total} presents, {} slower{}",
        now.len(),
        slower.len(),
        if changed.is_empty() { String::new() } else { format!("; not as in any golden run: {}", changed.join(", ")) }
    )];
    let failed = !slower.is_empty();
    out.extend(slower);
    Some((out, failed))
}

/// The run's single-present glitches (see GLITCH_FRAME): (presents mapped, the glitches' presents). None: no map.
fn glitches(run: &Path) -> Option<(usize, Vec<u64>)> {
    let maps: BTreeMap<u64, Vec<i32>> = lines(&run.join("shots/flicker.txt"))
        .iter()
        .filter_map(|l| {
            let v: Vec<i64> = l.split_whitespace().map(|w| w.parse().ok()).collect::<Option<_>>()?;
            (v.len() == 1 + THUMB_W * THUMB_H).then(|| (v[0] as u64, v[1..].iter().map(|&x| x as i32).collect()))
        })
        .collect();
    if maps.is_empty() {
        return None;
    }
    Some((maps.len(), glitch_presents(&maps)))
}

/// The presents of `maps` (present -> its cells' grey) that jump against both neighbours and come back.
fn glitch_presents(maps: &BTreeMap<u64, Vec<i32>>) -> Vec<u64> {
    // (how far x moved from a to b and back to c: 0 unless the two moves go opposite ways)
    let back = |a: f64, b: f64, c: f64| if (b - a) * (c - b) < 0.0 { (b - a).abs().min((c - b).abs()) } else { 0.0 };
    let mean = |m: &[i32]| m.iter().map(|&x| x as f64).sum::<f64>() / m.len() as f64;
    maps.iter()
        .filter_map(|(&p, m)| {
            let (a, c) = (maps.get(&p.checked_sub(1)?)?, maps.get(&(p + 1))?);
            let frame = back(mean(a), mean(m), mean(c)) > GLITCH_FRAME * mean(m).max(1.0);
            let cells = (0..m.len()).filter(|&i| back(a[i] as f64, m[i] as f64, c[i] as f64) > GLITCH_CELL as f64).count();
            (frame || cells >= GLITCH_CELLS).then_some(p)
        })
        .collect()
}

fn lines(path: &Path) -> Vec<String> {
    let raw = std::fs::read(path).unwrap_or_default();
    String::from_utf8_lossy(&raw).lines().map(String::from).collect()
}

/// the median of the last four, to two places (the steady state)
fn tail(v: &[f64]) -> Value {
    if v.is_empty() {
        return Value::Null;
    }
    let mut t = v[v.len().saturating_sub(4)..].to_vec();
    t.sort_by(f64::total_cmp);
    let m = if t.len() % 2 == 1 { t[t.len() / 2] } else { (t[t.len() / 2 - 1] + t[t.len() / 2]) / 2.0 };
    json!((m * 100.0).round() / 100.0)
}

const COLS: [&str; 12] =
    ["presents", "fps", "submit_ms", "draw_ms", "rss_mb", "min_avail_mb", "max_shmem_mb", "cpu_ms", "cpu_top_ms", "sender_ms", "gpu_ms", "glyph_up"];

/// `upto`: only the log's lines before this present count (golden_presents)
fn numbers(p: &Patterns, run: &Path, upto: Option<u64>) -> Map<String, Value> {
    let (mut fps, mut submit, mut draw, mut presents) = (Vec::new(), Vec::new(), Vec::new(), 0u64);
    let (mut cpu, mut top, mut sender, mut gpu, mut glyph) = (Vec::new(), Vec::new(), Vec::new(), Vec::new(), Vec::new());
    for l in lines(&run.join("log.txt")) {
        if upto.is_some_and(|u| line_present(&l).is_some_and(|n| n >= u)) {
            continue;
        }
        if let Some(c) = p.cpu.captures(&l) {
            cpu.push(c[1].parse().unwrap_or(0.0));
            top.push(c[3].parse().unwrap_or(0.0));
            sender.push(p.sender.captures(&l).and_then(|s| s[1].parse().ok()).unwrap_or(0.0));
        }
        if let Some(c) = p.gpu.captures(&l) {
            gpu.push(c[1].parse().unwrap_or(0.0));
        }
        if let Some(c) = p.glyphs.captures(&l) {
            let n: f64 = c[1].parse().unwrap_or(0.0);
            if n > 0.0 {
                glyph.push(c[2].parse::<f64>().unwrap_or(0.0) / n);
            }
        }
        if let Some(c) = p.presents.captures(&l) {
            presents = c[1].parse().unwrap_or(0);
            fps.push(c[2].parse().unwrap_or(0.0));
        }
        if let Some(c) = p.replay.captures(&l) {
            submit.push(c[1].parse().unwrap_or(0.0));
            draw.push(c[2].parse().unwrap_or(0.0));
        }
    }
    let col = |file: &str, k: usize| -> Vec<u64> {
        lines(&run.join(file)).iter().filter_map(|l| l.split_whitespace().nth(k)?.parse().ok()).collect()
    };
    let rss = col("timeline.txt", 2).into_iter().max().unwrap_or(0);
    let avail = col("mem.txt", 0).into_iter().min();
    let shm = col("mem.txt", 1).into_iter().max().unwrap_or(0);
    let vals = [
        json!(presents),
        tail(&fps),
        tail(&submit),
        tail(&draw),
        json!(rss),
        avail.map_or(Value::Null, |a| json!(a)),
        json!(shm),
        tail(&cpu),
        tail(&top),
        tail(&sender),
        tail(&gpu),
        tail(&glyph),
    ];
    COLS.iter().map(|c| c.to_string()).zip(vals).collect()
}

/// The log's lines that count: warning groups (group -> count, group -> its first line), the first fatal lines, and the
/// crash's (CRASH: and FATAL: lines: the what, and the count)
struct Groups {
    g: HashMap<String, u64>,
    ex: HashMap<String, String>,
    fatal: Vec<String>,
    crash: Vec<String>,
    crash_lines: usize,
}

fn groups(p: &Patterns, run: &Path) -> Groups {
    let (mut g, mut ex, mut fatal, mut crash, mut crash_lines) = (HashMap::new(), HashMap::new(), Vec::new(), Vec::new(), 0);
    for l in lines(&run.join("log.txt")) {
        if p.crash.is_match(&l) {
            crash_lines += 1;
            // (the FATAL: line and the report's first, which says what)
            if crash.len() < 2 && !l.contains("CRASH: host backtrace") {
                crash.push(clip(&l));
            }
            continue;
        }
        if fatal.len() < 5 && p.fatal.is_match(&l) {
            fatal.push(clip(&l));
        }
        if p.warn.is_match(&l) {
            let k = p.norm(&l);
            *g.entry(k.clone()).or_insert(0) += 1;
            ex.entry(k).or_insert_with(|| clip(&l));
        }
    }
    Groups { g, ex, fatal, crash, crash_lines }
}

/// The present the run's shots count from (shots_from=in_play|scenario: the renderer's line), None for a run without
/// an anchor
fn anchor_present(run: &Path) -> Option<u64> {
    lines(&run.join("log.txt")).iter().find_map(|l| l.split_once("] direct: shots counted from present ")?.1.split(',').next()?.parse().ok())
}

/// The run's counts: "draws" (draws a frame: the median of the last four lines before `upto`, golden_presents; in an
/// anchored run, of those after the shots' anchor, so that a scene still streaming in after a slower load does not
/// count) and "vfx <what>" (the last total logged: a power of ten reached; a run that ends sooner than the golden runs
/// may miss their last, within the power of ten the comparison allows)
fn counts(p: &Patterns, run: &Path, upto: Option<u64>) -> Map<String, Value> {
    let (mut draws, mut vfx) = (Vec::new(), BTreeMap::new());
    let anchor = anchor_present(run);
    let counted = |n: Option<u64>| match anchor {
        Some(a) => n.is_some_and(|n| n >= a),
        None => upto.is_none_or(|u| n.is_none_or(|n| n < u)),
    };
    for l in lines(&run.join("log.txt")) {
        if let Some(c) = p.draws.captures(&l).filter(|_| counted(line_present(&l))) {
            draws.push(c[1].parse().unwrap_or(0.0));
        }
        if let Some(c) = p.vfx.captures(&l) {
            let n: u64 = c[2].parse().unwrap_or(0);
            let e = vfx.entry(format!("vfx {}", &c[1])).or_insert(0u64);
            *e = (*e).max(n);
        }
    }
    let mut out = Map::new();
    if !draws.is_empty() {
        out.insert("draws".into(), tail(&draws));
    }
    for (k, v) in vfx {
        out.insert(k, json!(v));
    }
    out
}

/// A count's power of ten (None: zero)
fn decade(v: u64) -> Option<i32> {
    (v > 0).then(|| (v as f64).log10().floor() as i32)
}

/// The run's counts against the golden runs' (those that have counts): the line, and what is off
fn compare_counts(c: &Map<String, Value>, gruns: &[Value]) -> (String, Vec<String>) {
    let gc: Vec<&Map<String, Value>> = gruns.iter().filter_map(|r| r.get("counts").and_then(Value::as_object)).collect();
    let show = |k: &str, v: Option<&Value>| format!("{} {}", k.strip_prefix("vfx ").unwrap_or(k), v.map_or("-".to_string(), |v| v.to_string()));
    if gc.is_empty() {
        let now: Vec<String> = c.iter().map(|(k, v)| show(k, Some(v))).collect();
        return (format!("counts: {}; no golden run has counts (ounce test <game> --name <test> --golden records one)", now.join(", ")), Vec::new());
    }
    let mut keys: Vec<String> = c.keys().chain(gc.iter().flat_map(|g| g.keys())).cloned().collect();
    keys.sort_by_key(|k| (k != "draws", k.clone()));
    keys.dedup();
    let (mut shown, mut bad) = (Vec::new(), Vec::new());
    for k in &keys {
        if k == "draws" {
            let g: Vec<f64> = gc.iter().filter_map(|g| g.get("draws").and_then(Value::as_f64)).collect();
            let (lo, hi) = (g.iter().copied().fold(f64::INFINITY, f64::min), g.iter().copied().fold(0.0, f64::max));
            let v = c.get("draws").and_then(Value::as_f64);
            shown.push(format!("draws {} a frame (golden {})", v.map_or("-".into(), |v| v.to_string()), if g.is_empty() { "-".into() } else { format!("{lo}-{hi}") }));
            match v {
                None if !g.is_empty() => bad.push("draws: no 'draws a frame' line (the run did not reach present 600?)".to_string()),
                Some(v) if !g.is_empty() && v < lo * DRAWS_LOW => bad.push(format!("draws {v} a frame, below {DRAWS_LOW} of the golden least {lo}")),
                Some(v) if !g.is_empty() && v > hi * DRAWS_HIGH => bad.push(format!("draws {v} a frame, above {DRAWS_HIGH} of the golden most {hi}")),
                _ => {}
            }
            continue;
        }
        // (a golden run with counts and without this one never logged it: none)
        let g: Vec<u64> = gc.iter().map(|g| g.get(k).and_then(Value::as_u64).unwrap_or(0)).collect();
        let (gmin, gmax) = (*g.iter().min().unwrap(), *g.iter().max().unwrap());
        let v = c.get(k).and_then(Value::as_u64).unwrap_or(0);
        let name = k.strip_prefix("vfx ").unwrap_or(k);
        shown.push(format!("{name} {v} (golden {})", if gmin == gmax { gmin.to_string() } else { format!("{gmin}-{gmax}") }));
        match (decade(v), decade(gmin), decade(gmax)) {
            (None, Some(_), _) => bad.push(format!("{name}: none, every golden run has at least {gmin}")),
            (Some(d), Some(lo), _) if d < lo - 1 => bad.push(format!("{name}: {v}, more than a power of ten below the golden least {gmin}")),
            (Some(d), _, Some(hi)) if d > hi + 1 => bad.push(format!("{name}: {v}, more than a power of ten above the golden most {gmax}")),
            _ => {}
        }
    }
    (format!("counts: {}", shown.join(", ")), bad)
}

struct Known {
    exact: std::collections::HashSet<String>,
    res: Vec<Regex>,
}

impl Known {
    fn load(gd: &Path) -> Known {
        let mut k = Known { exact: Default::default(), res: Vec::new() };
        for l in lines(&gd.join("known.txt")) {
            if l.is_empty() || l.starts_with('#') {
                continue;
            }
            match l.strip_prefix("re:") {
                Some(r) => match Regex::new(r) {
                    Ok(r) => k.res.push(r),
                    Err(e) => eprintln!("known.txt: {r}: {e}"),
                },
                None => {
                    k.exact.insert(l);
                }
            }
        }
        k
    }

    fn has(&self, g: &str) -> bool {
        self.exact.contains(g) || self.res.iter().any(|r| r.is_match(g))
    }
}

/// golden.json's runs (an old file holding one run is that run)
fn golden_runs(gd: &Path) -> Vec<Value> {
    let Ok(text) = std::fs::read_to_string(gd.join("golden.json")) else { return Vec::new() };
    let Ok(v) = serde_json::from_str::<Value>(&text) else { return Vec::new() };
    match v.get("runs") {
        Some(Value::Array(r)) => r.clone(),
        _ if v.get("shots").is_some() => vec![v],
        _ => Vec::new(),
    }
}

/// The golden runs' peak RSS (MB), the most of them; None without golden runs that have one.
pub fn golden_peak_rss_mb(gd: &Path) -> Option<u64> {
    golden_runs(gd).iter().filter_map(|r| r.get("numbers")?.get("rss_mb")?.as_u64()).filter(|&m| m > 0).max()
}

/// The golden runs' last counts line: the most presents they logged ("vk: <n> presents", every 600). A run's numbers
/// and counts are read from its lines up to it, the lines both have (a run that goes on adds none to its medians), and
/// a test's run goes on to it (commands.rs test_stop)
pub fn golden_presents(gd: &Path) -> Option<u64> {
    golden_runs(gd).iter().filter_map(|r| r.get("numbers")?.get("presents")?.as_u64()).filter(|&n| n > 0).max()
}

/// A log line's present ("[hos <seconds> p<present> <thread>] ...")
fn line_present(l: &str) -> Option<u64> {
    l.strip_prefix("[hos ")?.split(' ').nth(1)?.strip_prefix('p')?.parse().ok()
}

fn show(v: Option<&Value>) -> String {
    match v {
        None | Some(Value::Null) => "-".into(),
        Some(v) => v.to_string(),
    }
}

/// Which shots a verdict compares: those from present `skip` through `last` (None: the run's last), each against the
/// golden runs' shots (from `skip` on) within `window` presents of its own. How many presents a run reaches varies
/// (its anchor does), and `last` keeps the compared shots the same in
/// every run. Present N is not the same game
/// time in two runs (the load's length varies), so a scene that moves while the player stands still (OoT's Navi) needs
/// a window. `max_glyph_up`: the most glyph uploads a frame the test allows; `cells_bad`: the cells off that make a shot bad.
#[derive(Clone, Copy)]
pub struct Span {
    pub skip: u64,
    pub last: Option<u64>,
    pub window: u64,
    pub max_glyph_up: Option<f64>,
    pub cells_bad: usize,
}

impl Default for Span {
    fn default() -> Span {
        Span { skip: 0, last: None, window: 0, max_glyph_up: None, cells_bad: CELLS_BAD }
    }
}

/// `record`: the run joins the golden set (`reset`: the set starts anew with it). Returns the verdict's lines and
/// whether it passed.
/// a run's scenario (libs/src/ounce/ounce_Scenario.h's log lines): None without one; else what the verdict prints, and whether it
/// failed: a FAIL line, or no "done" line (the scenario did not reach its end: the last step begun is named)
fn scenario(run: &Path) -> Option<(Vec<String>, bool)> {
    let (mut seen, mut fails, mut done, mut last) = (false, Vec::new(), None, None);
    for l in lines(&run.join("log.txt")) {
        let Some((_, t)) = l.split_once("] scenario: ") else { continue };
        seen = true;
        if t.starts_with("FAIL ") {
            fails.push(t.to_string());
        } else if t.starts_with("done ") {
            done = Some(t.to_string());
        } else if t.starts_with("line ") && t.contains(" at present ") {
            last = Some(t.to_string());
        }
    }
    if !seen {
        return None;
    }
    let mut out = Vec::new();
    match &done {
        Some(d) if fails.is_empty() => out.push(format!("scenario: {d}")),
        Some(d) => out.push(format!("SCENARIO: {d}:
  {}", fails.join("
  "))),
        None => {
            out.push(format!("SCENARIO: did not reach its end; the last step begun: {}", last.as_deref().unwrap_or("none")));
            if !fails.is_empty() {
                out.push(format!("  {}", fails.join("
  ")));
            }
        }
    }
    Some((out, done.is_none() || !fails.is_empty()))
}

pub fn verdict(run: &Path, gd: &Path, span: Span, record: bool, reset: bool) -> Result<(Vec<String>, bool), String> {
    let p = Patterns::new();
    std::fs::create_dir_all(gd).map_err(|e| format!("{}: {e}", gd.display()))?;
    // (the lines both the run and the golden runs have)
    let upto = if reset { None } else { golden_presents(gd) };
    let num = numbers(&p, run, upto);
    let cnt = counts(&p, run, upto);
    let sh = shots(run);
    let named = named_shots(run);
    let took = loads(run);
    let Groups { g, ex, fatal, crash, crash_lines } = groups(&p, run);
    let build = lines(&run.join("log.txt")).iter().find_map(|l| p.build.captures(l).map(|c| c[1].to_string()));
    // (how the run ended, from run.out: a test's run must run to its last present)
    let status = lines(&run.join("run.out")).pop();
    let early = status.as_deref().filter(|s| !s.contains("stopped after") && !s.contains("ran to present") && !s.contains(", before present "));
    let short = status.as_deref().filter(|s| s.contains(", before present "));
    let mut out = Vec::new();
    let scen = scenario(run);
    let log = lines(&run.join("log.txt"));
    if record {
        if let Some((l, true)) = &scen {
            out.push(format!("golden NOT recorded: the run's scenario failed: {}", l.join(" ")));
            return Ok((out, false));
        }
        if !crash.is_empty() || early.is_some() || short.is_some() {
            let why = match (crash.first(), early.or(short)) {
                (Some(c), _) => format!("crashed: {c}"),
                (None, e) => format!("ended early ({})", e.unwrap_or("")),
            };
            out.push(format!("golden NOT recorded: the run {why}"));
            return Ok((out, false));
        }
        if reset {
            // (the set starts anew, its known warning groups too; the old files kept beside them)
            for f in ["golden.json", "known.txt"] {
                if gd.join(f).is_file() {
                    let _ = std::fs::rename(gd.join(f), gd.join(format!("{f}.before-reset")));
                }
            }
        }
        let mut runs = if reset { Vec::new() } else { golden_runs(gd) };
        let shots: Map<String, Value> = sh.iter().map(|(k, (h, m, t))| (k.to_string(), json!([h, m, t]))).collect();
        let mut r = json!({ "numbers": num, "counts": cnt, "shots": shots });
        if !named.is_empty() {
            r["named"] = json!(named);
        }
        if !took.is_empty() {
            r["loads"] = json!(took);
        }
        if let Some(b) = &build {
            r["build"] = json!(b);
        }
        let flicker = glitches(run).map(|(_, g)| g.len());
        if let Some(f) = flicker {
            r["flicker"] = json!(f);
        }
        runs.push(r);
        let n = runs.len();
        let text = serde_json::to_string_pretty(&json!({ "runs": runs })).map_err(|e| e.to_string())?;
        std::fs::write(gd.join("golden.json"), text).map_err(|e| format!("{}: {e}", gd.display()))?;
        let known = Known::load(gd);
        let mut add = format!("# from golden run {}\n", run.file_name().unwrap_or_default().to_string_lossy());
        let mut new: Vec<&String> = g.keys().filter(|k| !known.has(k)).collect();
        new.sort();
        for k in new {
            add.push_str(k);
            add.push('\n');
        }
        use std::io::Write;
        std::fs::OpenOptions::new().create(true).append(true).open(gd.join("known.txt")).and_then(|mut f| f.write_all(add.as_bytes())).map_err(|e| e.to_string())?;
        out.push(format!(
            "golden recorded ({n} golden run(s) now): {} shots, {}{} warning groups as known; {}",
            sh.len() + named.len(),
            flicker.map_or(String::new(), |f| format!("{f} single-present glitches, ")),
            g.len(),
            Value::Object(num)
        ));
        if !fatal.is_empty() {
            out.push(format!("NOTE: the golden run has fatal lines:\n  {}", fatal.join("\n  ")));
        }
        return Ok((out, true));
    }
    let gruns = golden_runs(gd);
    let mut fails: Vec<&str> = Vec::new();
    out.push(format!("run: {}", status.clone().unwrap_or_else(|| run.file_name().unwrap_or_default().to_string_lossy().into_owned())));
    if let Some(e) = early {
        fails.push("exit");
        out.push(format!("EXIT: the run did not run to its end ({e})"));
    }
    if let Some(s) = short {
        fails.push("stall (presents)");
        out.push(format!("STALL: the run did not reach its last present ({s})"));
    }
    if !crash.is_empty() {
        fails.push("crash");
        out.push(format!("CRASH ({crash_lines} lines of crash report in the log):\n  {}", crash.join("\n  ")));
        if let Some(s) = crate::crash::summary(run) {
            out.push(format!("  {}: {}", run.join("crash.txt").display(), s.iter().skip(1).map(|l| format!("\n    {l}")).collect::<String>()));
        }
    }
    if let Some((l, failed)) = &scen {
        out.extend(l.iter().cloned());
        if *failed {
            fails.push("scenario");
        }
    }
    if !fatal.is_empty() {
        fails.push("fatal");
        out.push(format!("FATAL ({} shown):\n  {}", fatal.len(), fatal.join("\n  ")));
    }
    let set_of = |r: &Value| -> HashMap<u64, Shot> {
        r.get("shots").and_then(Value::as_object).into_iter().flatten().filter_map(|(k, v)| {
            let t = v.get(2).and_then(Value::as_str).unwrap_or_default().to_string();
            Some((k.parse().ok()?, (v.get(0).and_then(Value::as_u64), v.get(1).and_then(Value::as_f64).unwrap_or(0.0), t)))
        }).collect()
    };
    let gnamed: Vec<BTreeMap<String, Shot>> = gruns.iter().filter_map(|r| serde_json::from_value(r.get("named")?.clone()).ok()).collect();
    if !named.is_empty() || !gnamed.is_empty() {
        let (lines, failed) = compare_named(&named, &gnamed, span.cells_bad);
        out.extend(lines);
        if failed {
            fails.push("pictures");
        }
    } else if !gruns.is_empty() {
        // (several golden runs, and the golden shots within span.window presents: a shot passes when it is close to
        // any of them, so a scene's own motion is in the set)
        let gsets: Vec<_> = gruns.iter().map(set_of).collect();
        let in_span = |p: u64| p >= span.skip && span.last.is_none_or(|l| p <= l);
        let expected: std::collections::BTreeSet<u64> = gsets.iter().flat_map(|g| g.keys().copied()).filter(|p| in_span(*p)).collect();
        let common: Vec<u64> = sh.keys().copied().filter(|p| in_span(*p)).collect();
        let past = sh.keys().filter(|p| span.last.is_some_and(|l| **p > l)).count();
        let near = |pr: u64| gsets.iter().flat_map(|g| g.iter()).filter(move |(gp, _)| **gp >= span.skip && gp.abs_diff(pr) <= span.window).map(|(_, s)| s);
        let (mut bad, mut worst, mut alone) = (Vec::new(), (0u32, None::<u64>), 0usize);
        // (the colours: shots compared, the worst shot's cells off and its present; golden runs older than the
        // thumbnails have none)
        let (mut ccount, mut cworst) = (0usize, (0usize, None::<u64>));
        for &pr in &common {
            let golden: Vec<&Shot> = near(pr).collect();
            let d = compare_shot(&sh[&pr], &golden, span.cells_bad);
            if let Some(off) = d.cells {
                ccount += 1;
                if cworst.1.is_none() || off > cworst.0 {
                    cworst = (off, Some(pr));
                }
            }
            // (no golden shot near it: not compared, and said so)
            let Some(distance) = d.distance else {
                alone += 1;
                continue;
            };
            if distance < 98 && (worst.1.is_none() || distance > worst.0) {
                worst = (distance, Some(pr));
            }
            bad.extend(d.bad.into_iter().map(|w| (pr, w)));
        }
        bad.sort();
        let missing = expected.iter().filter(|p| !sh.contains_key(p)).count();
        let mut notes = String::new();
        if missing > 0 {
            notes.push_str(&format!(", {missing} golden shots missing"));
        }
        if alone > 0 {
            notes.push_str(&format!(", {alone} without a golden shot near them (not compared)"));
        }
        if past > 0 {
            notes.push_str(&format!(", {past} after present {} (not compared)", span.last.unwrap_or(0)));
        }
        // (shots_from=in_play|scenario: the renderer's line names the present the shots count from)
        if let Some(a) = anchor_present(run) {
            let scenario = lines(&run.join("log.txt")).iter().any(|l| l.contains("] direct: shots counted from present ") && l.contains("shots_from=scenario"));
            notes.push_str(&format!(", presents counted from {a} ({})", if scenario { "the scenario's anchor" } else { "Link in play" }));
        }
        out.push(format!(
            "pictures: {} compared against {} golden run(s), worst distance {} (present {}), {} bad{notes}",
            common.len() - alone,
            gsets.len(),
            worst.0,
            worst.1.map_or("-".into(), |p| p.to_string()),
            bad.len(),
        ));
        out.push(match cworst.1 {
            Some(p) => format!("colours: {ccount} compared, worst {} of {} cells off (present {p}); bad from {}", cworst.0, THUMB_W * THUMB_H, span.cells_bad),
            None => "colours: no golden run has thumbnails (ounce test <game> --golden records one)".into(),
        });
        for (pr, why) in bad.iter().take(6) {
            out.push(format!("  present {pr}: {why}"));
        }
        if !bad.is_empty() {
            fails.push("pictures");
        }
        if missing > 0 && missing > expected.len() / 4 {
            fails.push("stall (few shots)");
        }
    } else {
        out.push("pictures: no golden run (ounce test <game> --golden records one)".into());
    }
    if let Some((lines, failed)) = compare_loads(&took, &gruns) {
        out.extend(lines);
        if failed {
            fails.push("loads");
        }
    }
    if let Some((n, g)) = glitches(run) {
        let most = gruns.iter().filter_map(|r| r.get("flicker").and_then(Value::as_u64)).max();
        let at: Vec<String> = g.iter().take(8).map(u64::to_string).collect();
        out.push(format!(
            "flicker: {} single-present glitches in {n} presents{} (golden at most {}){}",
            g.len(),
            if at.is_empty() { String::new() } else { format!(" at {}", at.join(", ")) },
            most.map_or("-".into(), |m| m.to_string()),
            if most.is_none() { "; no golden run has a count" } else { "" }
        ));
        if most.is_some_and(|m| g.len() as u64 > m) {
            fails.push("flicker");
        }
    }
    let gn = gruns.last().and_then(|r| r.get("numbers")).and_then(Value::as_object);
    out.push(format!(
        "numbers:  {}",
        COLS.iter().map(|c| format!("{c} {}{}", show(num.get(*c)), gn.map_or(String::new(), |g| format!(" (golden {})", show(g.get(*c)))))).collect::<Vec<_>>().join("  ")
    ));
    let (cline, cbad) = compare_counts(&cnt, &gruns);
    out.push(cline);
    for b in &cbad {
        out.push(format!("  COUNT {b}"));
    }
    if !cbad.is_empty() {
        fails.push("counts");
    }
    // (the builds the golden runs were recorded with: the log's runtime line)
    let gb: Vec<&str> = gruns.iter().filter_map(|r| r.get("build").and_then(Value::as_str)).collect();
    out.push(format!(
        "golden: {} run(s), {}; this run {}",
        gruns.len(),
        if gb.is_empty() { "of unknown builds (recorded before the build stamp)".to_string() } else { format!("of {}", gb.join(", ")) },
        build.as_deref().unwrap_or("-")
    ));
    if let (Some(v), Some(m)) = (num.get("glyph_up").and_then(Value::as_f64), span.max_glyph_up) {
        if v > m {
            out.push(format!("GLYPHS: {v} uploads a frame, at most {m}"));
            fails.push("glyph uploads");
        }
    }
    if let Some(c) = log.iter().rev().find_map(|l| p.waited.captures(l)) {
        out.push(format!("programs: draws that waited for theirs: {}", &c[1]));
    }
    let gp = gn.and_then(|g| g.get("presents")).and_then(Value::as_u64).unwrap_or(0);
    if gp > 0 && short.is_none() && (num["presents"].as_u64().unwrap_or(0) as f64) < 0.6 * gp as f64 {
        fails.push("stall (presents)");
    }
    let known = Known::load(gd);
    let mut new: Vec<(u64, &String)> = g.iter().filter(|(k, _)| !known.has(k)).map(|(k, &n)| (n, k)).collect();
    new.sort_by(|a, b| b.cmp(a));
    let newerr = new.iter().filter(|x| p.errish.is_match(x.1)).count();
    out.push(format!("log: {} warning/error groups, {} known, {} new ({newerr} error-like)", g.len(), g.len() - new.len(), new.len()));
    for (n, k) in new.iter().take(12) {
        out.push(format!("  {n:5} x {}", ex[*k]));
    }
    if newerr > 0 {
        fails.push("new errors");
    }
    out.extend(validation(run));
    let pass = fails.is_empty();
    out.push(format!("VERDICT: {}", if pass { "PASS".to_string() } else { format!("FAIL ({})", fails.join(", ")) }));
    Ok((out, pass))
}

/// The numbers a run's one line gives, and their units
pub const BRIEF: [(&str, &str); 4] = [("fps", ""), ("cpu_ms", " ms"), ("gpu_ms", " ms"), ("rss_mb", " MB")];

/// A number of a verdict's `numbers:` line
pub fn number(lines: &[String], key: &str) -> Option<f64> {
    let l = lines.iter().find_map(|l| l.strip_prefix("numbers:"))?;
    l.split("  ").find_map(|c| c.trim().strip_prefix(key)?.strip_prefix(' '))?.split(' ').next()?.parse().ok()
}

/// A verdict's last line
pub fn last_line(lines: &[String]) -> &str {
    lines.last().map_or("", String::as_str)
}

/// A verdict in one line: the numbers, the worst picture's colours, and the validation layer's messages when it was on
pub fn brief(lines: &[String]) -> String {
    let mut out: Vec<String> = BRIEF.iter().filter_map(|(k, u)| Some(format!("{k} {}{u}", number(lines, k)?))).collect();
    if let Some(c) = lines.iter().find_map(|l| l.strip_prefix("colours: ")?.split_once("worst ")?.1.split_once(" cells off")) {
        out.push(format!("{} cells off", c.0));
    }
    if let Some(v) = lines.iter().find(|l| l.starts_with("validation: ")) {
        out.push(v.clone());
    }
    out.join(", ")
}

/// The validation layer's messages in a run's log, each kind once (None: the layer was not on)
fn validation(run: &Path) -> Option<String> {
    let log = lines(&run.join("log.txt"));
    if !log.iter().any(|l| l.contains("validation: the layer is on")) {
        return None;
    }
    let kinds: std::collections::BTreeSet<String> = log
        .iter()
        .filter_map(|l| {
            let mut w = l.split_once("validation: first ")?.1.split_whitespace();
            Some(format!("{} {}", w.next()?, w.next()?))
        })
        .collect();
    Some(if kinds.is_empty() { "validation: no message".into() } else { format!("validation: {}", kinds.into_iter().collect::<Vec<_>>().join(", ")) })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn lines_are_grouped_as_smoke_py_grouped_them() {
        let p = Patterns::new();
        assert_eq!(p.norm("[12.5] vk: warning at 0xdeadBEEF, 3 of 4.5 (cafebabe12)"), "vk: warning at #, N of N (#)");
        assert!(p.warn.is_match("a Stub here") && !p.warn.is_match("stubborn"));
        assert!(p.fatal.is_match("Assertion `x' failed"));
        assert!(p.crash.is_match("[hos 1 p2 t] CRASH: abort") && p.crash.is_match("[hos t] FATAL: x") && !p.crash.is_match("[hos t] guest backtrace: lr 0x1"));
    }

    #[test]
    fn thumbnails_count_the_cells_off() {
        let (w, h) = (64, 36);
        let a = vec![[40u8, 90, 30]; w * h];
        let mut b = a.clone();
        for y in 0..h / 3 {
            for x in 0..w {
                b[y * w + x] = [40, 90 + CELL_BAD + 1, 30];
            }
        }
        let (ta, tb) = (thumb(&a, w, h), thumb(&b, w, h));
        assert_eq!(cells_off(&ta, &ta), Some(0));
        assert_eq!(cells_off(&ta, &tb), Some(THUMB_W * 3));
        assert_eq!(cells_off(&ta, ""), None);
    }

    /// a run folder with flat shots: (present, colour)
    fn run_of(dir: &Path, shots: &[(u64, [u8; 3])]) {
        std::fs::create_dir_all(dir.join("shots")).unwrap();
        for &(p, c) in shots {
            let f = std::fs::File::create(dir.join(format!("shots/vk_{p:06}.png"))).unwrap();
            let mut e = png::Encoder::new(std::io::BufWriter::new(f), 32, 18);
            e.set_color(png::ColorType::Rgb);
            e.write_header().unwrap().write_image_data(&c.repeat(32 * 18)).unwrap();
        }
    }

    #[test]
    fn shots_are_compared_within_the_span_and_the_window() {
        let tmp = std::env::temp_dir().join(format!("ounce-smoke-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&tmp);
        let (a, b, c) = ([40, 90, 30], [90, 40, 30], [200, 200, 200]);
        let gd = tmp.join("golden");
        run_of(&tmp.join("g"), &[(120, c), (240, a), (360, b), (480, a)]);
        verdict(&tmp.join("g"), &gd, Span { skip: 200, last: None, window: 0, ..Default::default() }, true, false).unwrap();
        // (the scene's motion a present later than in the golden run, and one run longer than the other)
        run_of(&tmp.join("r1"), &[(120, a), (240, b), (360, a), (480, b), (600, c)]);
        run_of(&tmp.join("r2"), &[(120, a), (240, b), (360, a), (480, b)]);
        let span = Span { skip: 200, last: Some(480), window: 120, ..Default::default() };
        let (l1, ok1) = verdict(&tmp.join("r1"), &gd, span, false, false).unwrap();
        let (l2, ok2) = verdict(&tmp.join("r2"), &gd, span, false, false).unwrap();
        assert!(ok1 && ok2, "{l1:?} {l2:?}");
        assert!(l1[1].starts_with("pictures: 3 compared") && l1[1].ends_with(", 1 after present 480 (not compared)"), "{l1:?}");
        assert!(l2[1].starts_with("pictures: 3 compared") && l2[1].ends_with("0 bad"), "{l2:?}");
        // (shots_from=in_play|scenario: the line names the present the shots count from)
        let anchored = "[hos 10.4 p383 Presentation Thread] direct: shots counted from present 383, the first after the shots' anchor (shots_from=in_play)\n";
        std::fs::write(tmp.join("r2/log.txt"), anchored).unwrap();
        let (l4, _) = verdict(&tmp.join("r2"), &gd, span, false, false).unwrap();
        assert!(l4[1].ends_with("0 bad, presents counted from 383 (Link in play)"), "{l4:?}");
        std::fs::write(tmp.join("r2/log.txt"), anchored.replace("383", "3600").replace("=in_play", "=scenario")).unwrap();
        let (l5, _) = verdict(&tmp.join("r2"), &gd, span, false, false).unwrap();
        assert!(l5[1].ends_with("0 bad, presents counted from 3600 (the scenario's anchor)"), "{l5:?}");
        // (without the window, the same present only: the moved scene is bad)
        let (l3, ok3) = verdict(&tmp.join("r1"), &gd, Span { window: 0, ..span }, false, false).unwrap();
        // (their colours: a flat picture's hash is the rounding of the C library's cos)
        assert!(!ok3 && l3.iter().filter(|l| l.ends_with(" cells off") && l.starts_with("  present ")).count() == 3, "{l3:?}");
        let _ = std::fs::remove_dir_all(&tmp);
    }

    /// a scenario's shots are compared by name whatever present they came at; a load a little longer is told, a slow one fails
    #[test]
    fn a_scenarios_shots_and_loads_are_compared() {
        let tmp = std::env::temp_dir().join(format!("ounce-named-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&tmp);
        let (a, b) = ([40, 90, 30], [200, 40, 30]);
        let run = |dir: &str, shots: &[(&str, [u8; 3])], load: u64| {
            let d = tmp.join(dir);
            run_of(&d, &[(1, a)]);
            for (n, c) in shots {
                run_of(&d, &[(2, *c)]);
                std::fs::rename(d.join("shots/vk_000002.png"), d.join(format!("shots/shot_{n}.png"))).unwrap();
            }
            let end = 100 + load;
            std::fs::write(d.join("log.txt"), format!("[hos 0.9 p90 T] player: in play (present 90)\n[hos 1.0 p100 T] scenario: line 3 at present 100: warp A B\n[hos 1.0 p101 T] player: an event plays (present 101)\n[hos 2.0 p{end} T] player: in play (present {end})\n[hos 3.0 p{end} T] scenario: done at present {end}: 0 asserts held, 0 failed\n")).unwrap();
            d
        };
        let gd = tmp.join("golden");
        verdict(&run("g", &[("x", a), ("y", b)], 174), &gd, Span::default(), true, false).unwrap();
        let (l, ok) = verdict(&run("later", &[("x", a), ("y", b)], 177), &gd, Span::default(), false, false).unwrap();
        assert!(ok && l.iter().any(|l| l.contains("line 3: 177 (golden 174-174)")), "{l:?}");
        let (l, ok) = verdict(&run("slow", &[("x", a), ("y", b)], 220), &gd, Span::default(), false, false).unwrap();
        assert!(!ok && l.last().unwrap().contains("loads"), "{l:?}");
        let (l, ok) = verdict(&run("other", &[("x", b), ("y", b)], 174), &gd, Span::default(), false, false).unwrap();
        assert!(!ok && l.iter().any(|l| l.starts_with("  shot x: ")), "{l:?}");
        let (l, ok) = verdict(&run("less", &[("x", a)], 174), &gd, Span::default(), false, false).unwrap();
        assert!(!ok && l.iter().any(|l| l == "  shot y: missing"), "{l:?}");
        let _ = std::fs::remove_dir_all(&tmp);
    }

    /// two of a shot's cells off: bad for a test that allows one, not for the default's 8 or a looser one
    #[test]
    fn a_test_has_its_own_limit_of_cells() {
        let tmp = std::env::temp_dir().join(format!("ounce-cells-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&tmp);
        let gd = tmp.join("golden");
        run_of(&tmp.join("g"), &[(120, [40, 90, 30])]);
        verdict(&tmp.join("g"), &gd, Span::default(), true, false).unwrap();
        run_of(&tmp.join("r"), &[(120, [40, 90, 30])]);
        let mut px = [40u8, 90, 30].repeat(32 * 18);
        for y in 0..2 {
            for x in 0..4 {
                px[(y * 32 + x) * 3 + 1] = 90 + 2 * CELL_BAD;
            }
        }
        let mut e = png::Encoder::new(std::fs::File::create(tmp.join("r/shots/vk_000120.png")).unwrap(), 32, 18);
        e.set_color(png::ColorType::Rgb);
        e.write_header().unwrap().write_image_data(&px).unwrap();
        let colours = |cells_bad: usize| {
            let (l, _) = verdict(&tmp.join("r"), &gd, Span { cells_bad, ..Default::default() }, false, false).unwrap();
            (l.iter().find(|l| l.starts_with("colours:")).unwrap().clone(), l.iter().any(|l| l.contains("colours: 2 of 144")))
        };
        assert!(colours(1).1 && colours(2).1, "{:?}", colours(1));
        assert!(!colours(3).1 && !colours(CELLS_BAD).1 && colours(3).0.ends_with("worst 2 of 144 cells off (present 120); bad from 3"), "{:?}", colours(3));
        let _ = std::fs::remove_dir_all(&tmp);
    }

    #[test]
    fn a_glitch_jumps_against_both_neighbours_and_comes_back() {
        let flat = |v: i32| vec![v; THUMB_W * THUMB_H];
        let mut ivy = flat(60);
        ivy[..GLITCH_CELLS].fill(30);
        // (a fade one way, then one present without the ivy's cells, then one darker as a whole)
        let maps: BTreeMap<u64, Vec<i32>> =
            [(1, flat(60)), (2, flat(62)), (3, flat(64)), (4, flat(64)), (5, ivy), (6, flat(64)), (7, flat(64)), (8, flat(50)), (9, flat(64)), (10, flat(64)), (12, flat(10))].into_iter().collect();
        assert_eq!(glitch_presents(&maps), vec![5, 8]);
    }

    /// a run folder with a log and how it ended
    fn logged_run(dir: &Path, log: &str, how: &str) {
        std::fs::create_dir_all(dir).unwrap();
        std::fs::write(dir.join("log.txt"), log).unwrap();
        std::fs::write(dir.join("run.out"), format!("{how}\n")).unwrap();
    }

    #[test]
    fn a_crash_or_an_early_end_fails_and_is_never_golden() {
        let tmp = std::env::temp_dir().join(format!("ounce-smoke-crash-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&tmp);
        let gd = tmp.join("golden");
        let fine = "[hos 1.0 p10 host] runtime v1-2-gabc (source x)\n";
        let crashed = "[hos 1.0 p10 host] runtime v1-2-gabc (source x)\n\
                       [hos 9.1 p500 Presentation Thread] CRASH: access violation (write 0x10) at game+0x1234\n\
                       [hos 9.1 p500 Presentation Thread] CRASH: host backtrace: game+0x10 game+0x1234\n";
        let fatal = "[hos 9.1 p500 sead::MainThread] FATAL: frame spine: vfx: an unknown thing (lr 0x1 sp 0x2)\n";
        logged_run(&tmp.join("ok"), fine, "run 'ok': 40 s, stopped after 40 s, peak RSS 1 MB");
        logged_run(&tmp.join("crash"), crashed, "run 'crash': 40 s, stopped after 40 s, peak RSS 1 MB");
        logged_run(&tmp.join("fatal"), fatal, "run 'fatal': 9 s, exited with 3, peak RSS 1 MB");
        logged_run(&tmp.join("abort"), fine, "run 'abort': 9 s, ended by signal: 6 (SIGABRT), peak RSS 1 MB");
        let span = Span::default();
        for bad in ["crash", "fatal", "abort"] {
            let (l, ok) = verdict(&tmp.join(bad), &gd, span, true, false).unwrap();
            assert!(!ok && l[0].starts_with("golden NOT recorded"), "{bad}: {l:?}");
        }
        assert!(!gd.join("golden.json").exists());
        let (l, ok) = verdict(&tmp.join("ok"), &gd, span, true, false).unwrap();
        assert!(ok, "{l:?}");
        let (l, ok) = verdict(&tmp.join("ok"), &gd, span, false, false).unwrap();
        assert!(ok && l.iter().any(|x| x.starts_with("golden: 1 run(s), of v1-2-gabc")), "{l:?}");
        let (l, ok) = verdict(&tmp.join("crash"), &gd, span, false, false).unwrap();
        assert!(!ok && l.last().unwrap().contains("crash") && !l.last().unwrap().contains("exit"), "{l:?}");
        let (l, ok) = verdict(&tmp.join("fatal"), &gd, span, false, false).unwrap();
        assert!(!ok && l.last().unwrap() == "VERDICT: FAIL (exit, crash)", "{l:?}");
        let (l, ok) = verdict(&tmp.join("abort"), &gd, span, false, false).unwrap();
        assert!(!ok && l.last().unwrap() == "VERDICT: FAIL (exit)", "{l:?}");
        // (a run to its last present: reaching it is running to its end, however long it took; a hang before it is a stall)
        logged_run(&tmp.join("ran"), fine, "run 'ran': 2100 s, ran to present 2340, peak RSS 1 MB");
        logged_run(&tmp.join("short"), fine, "run 'short': 260 s, hung: no present and no file read for 180 s after present 900, before present 2340, peak RSS 1 MB");
        let (l, ok) = verdict(&tmp.join("ran"), &gd, span, false, false).unwrap();
        assert!(ok, "{l:?}");
        let (l, ok) = verdict(&tmp.join("short"), &gd, span, false, false).unwrap();
        assert!(!ok && l.last().unwrap() == "VERDICT: FAIL (stall (presents))" && l.iter().any(|x| x.starts_with("STALL:")), "{l:?}");
        let (l, ok) = verdict(&tmp.join("short"), &gd, span, true, false).unwrap();
        assert!(!ok && l[0].starts_with("golden NOT recorded: the run ended early"), "{l:?}");
        // (a draw that waited for its program is only told)
        let waited = format!("{fine}[hos 9 p600 Presentation Thread] direct: programs: 3; draws that waited for their variant 12 (30.5 ms in all, the longest 9.1 ms)\n");
        logged_run(&tmp.join("waited"), &waited, "run 'waited': 40 s, ran to present 2340, peak RSS 1 MB");
        let (l, ok) = verdict(&tmp.join("waited"), &gd, span, false, false).unwrap();
        assert!(ok && l.iter().any(|x| x == "programs: draws that waited for theirs: 12 (30.5 ms in all, the longest 9.1 ms)"), "{l:?}");
        let _ = std::fs::remove_dir_all(&tmp);
    }

    #[test]
    fn counts_are_held_to_the_golden_runs() {
        let tmp = std::env::temp_dir().join(format!("ounce-smoke-counts-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&tmp);
        let gd = tmp.join("golden");
        let log = |draws: &[f64], vfx: &[(&str, u64)]| {
            let mut s = String::new();
            for d in draws {
                s.push_str(&format!("[hos 1 p600 Presentation Thread] direct: draws a frame: {d} drawn (0.7 ms in the draw path)\n"));
            }
            for (k, v) in vfx {
                s.push_str(&format!("[hos 2 p700 ModuleSystemWorker1] vfx count: {k} {v}\n"));
            }
            s
        };
        let stop = "run 't': 40 s, stopped after 40 s, peak RSS 1 MB";
        logged_run(&tmp.join("g1"), &log(&[300.0, 700.0, 702.0], &[("particles drawn", 10000014), ("emitter sets drawn", 10000)]), stop);
        logged_run(&tmp.join("g2"), &log(&[310.0, 690.0, 695.0], &[("particles drawn", 1000335), ("emitter sets drawn", 10000)]), stop);
        let span = Span::default();
        verdict(&tmp.join("g1"), &gd, span, true, false).unwrap();
        verdict(&tmp.join("g2"), &gd, span, true, false).unwrap();
        let check = |name: &str, draws: &[f64], vfx: &[(&str, u64)]| {
            logged_run(&tmp.join(name), &log(draws, vfx), stop);
            verdict(&tmp.join(name), &gd, span, false, false).unwrap()
        };
        let (l, ok) = check("same", &[305.0, 698.0, 699.0], &[("particles drawn", 1000001), ("emitter sets drawn", 10000)]);
        assert!(ok, "{l:?}");
        // (a power of ten slower is still within one of the golden least)
        let (l, ok) = check("slower", &[305.0, 698.0, 699.0], &[("particles drawn", 100000), ("emitter sets drawn", 1000)]);
        assert!(ok, "{l:?}");
        let (l, ok) = check("none", &[305.0, 698.0, 699.0], &[("emitter sets drawn", 10000)]);
        assert!(!ok && l.iter().any(|x| x.contains("COUNT particles drawn: none")), "{l:?}");
        let (l, ok) = check("few", &[305.0, 698.0, 699.0], &[("particles drawn", 10000), ("emitter sets drawn", 10000)]);
        assert!(!ok && l.iter().any(|x| x.contains("below the golden least")), "{l:?}");
        let (l, ok) = check("layer gone", &[300.0, 450.0, 452.0], &[("particles drawn", 1000001), ("emitter sets drawn", 10000)]);
        assert!(!ok && l.iter().any(|x| x.contains("COUNT draws 450 a frame, below")), "{l:?}");
        // (an anchored run: only the lines after its anchor, not a scene still streaming in before it)
        let anchored = |draws: &str| format!("[hos 1 p500 Presentation Thread] direct: shots counted from present 700, the first after the shots' anchor (shots_from=scenario)\n{draws}");
        let lines = "[hos 1 p600 Presentation Thread] direct: draws a frame: 200 drawn (0.7 ms)\n[hos 1 p1200 Presentation Thread] direct: draws a frame: 300 drawn (0.7 ms)\n[hos 1 p1800 Presentation Thread] direct: draws a frame: 700 drawn (0.7 ms)\n";
        logged_run(&tmp.join("anchored"), &anchored(lines), stop);
        assert_eq!(counts(&Patterns::new(), &tmp.join("anchored"), None).get("draws").and_then(Value::as_f64), Some(500.0));
        // (golden runs from before the counts: shown, not compared)
        let old = tmp.join("old");
        std::fs::create_dir_all(&old).unwrap();
        std::fs::write(old.join("golden.json"), r#"{"runs": [{"numbers": {}, "shots": {}}]}"#).unwrap();
        logged_run(&tmp.join("o"), &log(&[1.0], &[]), stop);
        let (l, ok) = verdict(&tmp.join("o"), &old, span, false, false).unwrap();
        assert!(ok && l.iter().any(|x| x.contains("no golden run has counts")), "{l:?}");
        let _ = std::fs::remove_dir_all(&tmp);
    }

    #[test]
    fn scenarios_fail_on_a_fail_line_and_an_unfinished_end() {
        let tmp = std::env::temp_dir().join(format!("ounce-smoke-scenario-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&tmp);
        let gd = tmp.join("golden");
        let stop = "run 't': 40 s, stopped after 40 s, peak RSS 1 MB";
        let start = "[hos 3 p0 sead::MainThread] scenario: s.txt: 3 commands\n[hos 3 p0 sead::MainThread] scenario: line 1 at present 0: wait_until in_play\n";
        let done = "[hos 9 p500 W] scenario: done at present 500: 1 asserts held, 0 failed\n";
        let fail = "[hos 9 p480 W] scenario: FAIL line 3: particles[Wpn_Sword_Slash] = 0, wanted > 0 (present 480)\n";
        logged_run(&tmp.join("g"), &format!("{start}{done}"), stop);
        verdict(&tmp.join("g"), &gd, Span::default(), true, false).unwrap();
        let check = |name: &str, log: String| {
            logged_run(&tmp.join(name), &log, stop);
            verdict(&tmp.join(name), &gd, Span::default(), false, false).unwrap()
        };
        let (l, ok) = check("ok", format!("{start}{done}"));
        assert!(ok && l.iter().any(|x| x.starts_with("scenario: done")), "{l:?}");
        let (l, ok) = check("failed", format!("{start}{fail}{done}"));
        assert!(!ok && l.iter().any(|x| x.contains("Wpn_Sword_Slash")), "{l:?}");
        let (l, ok) = check("unfinished", start.to_string());
        assert!(!ok && l.iter().any(|x| x.contains("did not reach its end; the last step begun: line 1")), "{l:?}");
        // (a failed scenario is no golden run)
        logged_run(&tmp.join("g2"), &format!("{start}{fail}{done}"), stop);
        let (l, ok) = verdict(&tmp.join("g2"), &gd, Span::default(), true, false).unwrap();
        assert!(!ok && l[0].contains("golden NOT recorded"), "{l:?}");
        let _ = std::fs::remove_dir_all(&tmp);
    }

    #[test]
    fn resampling_keeps_a_flat_picture_flat() {
        let px = vec![77u8; 640 * 360];
        assert!(resize(&px, 640, 360, 32, 32).iter().all(|&v| v == 77));
    }

    #[test]
    fn a_verdict_in_one_line() {
        let v = |l: &[&str]| l.iter().map(|s| s.to_string()).collect::<Vec<_>>();
        let l = v(&["colours: 5 compared, worst 8 of 144 cells off (present 1800); bad from 8", "numbers:  presents 1800 (golden 1800)  fps 132.1 (golden 59.8)  rss_mb 4375 (golden 5811)  cpu_ms 39.17 (golden -)  gpu_ms - (golden -)", "validation: error VUID-a", "VERDICT: PASS"]);
        assert_eq!(brief(&l), "fps 132.1, cpu_ms 39.17 ms, rss_mb 4375 MB, 8 of 144 cells off, validation: error VUID-a");
        assert_eq!(last_line(&l), "VERDICT: PASS");
        assert_eq!(brief(&v(&["VERDICT: FAIL (exit)"])), "");
    }

    #[test]
    fn validation_messages_are_named_once() {
        let d = std::env::temp_dir().join(format!("ounce-validation-{}", std::process::id()));
        std::fs::create_dir_all(&d).unwrap();
        let log = |t: &str| std::fs::write(d.join("log.txt"), t).unwrap();
        log("[1] nothing\n");
        assert_eq!(validation(&d), None);
        log("[1] validation: the layer is on: x\n");
        assert_eq!(validation(&d).unwrap(), "validation: no message");
        log("[1] validation: the layer is on: x\n[2] validation: first error VUID-a (types 1)\n[3] validation: first error VUID-a (types 1)\n[3] validation: first warning W-b (types 1)\n");
        assert_eq!(validation(&d).unwrap(), "validation: error VUID-a, warning W-b");
        std::fs::remove_dir_all(&d).unwrap();
    }
}

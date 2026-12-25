//! crash.txt: a run's crash report made readable. The runtime writes CRASH: lines into log.txt when a fault, an abort()
//! or hos_fatal ends the game (libs/src/host/host_Crash.cpp and libs/src/guest/guest_Crash.cpp: what and where, the host stack as module+offset, the thread,
//! its guest registers and x29 chain), one report at a time. After the run ounce writes them into the run folder's
//! crash.txt:
//! - host frames through llvm-symbolizer: function, then file:line (paths from the checkout's root: libs/, runtime/,
//!   libs/src/vk/ ...), inlined frames under the frame they are inlined into; the report's own frames left out;
//! - guest addresses (the lr chain, code pointers in registers) as the lifted function holding them (the executable's
//!   f_<address> symbols), its label and note from games/<game>/labels.txt, and whether a patch replaces it
//!   (PATCH_FUNC in games/<game>/patches);
//! - the thread, its registers and the memory the report dumped, as the log has them.
//!
//! The file opens with a summary (its lines up to the first empty one) that `ounce test`'s verdict prints.

use ounce_core::games::Game;
use ounce_core::layout::Layout;
use regex::Regex;
use std::collections::{BTreeMap, HashMap, HashSet};
use std::io::Write;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};

/// how many host frames the summary names
const SUMMARY_FRAMES: usize = 8;

/// One line of the crash in the log, without its "[hos ...] " stamp, and the thread the stamp names.
struct Line {
    thread: String,
    text: String,
}

fn stamped(line: &str) -> Option<(String, &str)> {
    let rest = line.strip_prefix("[hos ")?;
    let (stamp, text) = rest.split_once("] ")?;
    // ("<seconds> p<present> <thread name>", or "<thread name>" without log.time)
    let mut w = stamp.splitn(3, ' ');
    let (a, b, c) = (w.next().unwrap_or(""), w.next(), w.next());
    let thread = match (b, c) {
        (Some(p), Some(name)) if p.starts_with('p') && a.parse::<f64>().is_ok() => name.to_string(),
        _ => stamp.to_string(),
    };
    Some((thread, text))
}

/// The run's crash lines: the FATAL: lines and the CRASH: report (the runtime writes one a run)
fn crash_lines(log: &str) -> (Vec<Line>, Vec<Line>) {
    let (mut fatal, mut crash) = (Vec::new(), Vec::new());
    for l in log.lines() {
        let Some((thread, text)) = stamped(l) else { continue };
        if let Some(t) = text.strip_prefix("FATAL: ") {
            fatal.push(Line { thread, text: t.to_string() });
        } else if let Some(t) = text.strip_prefix("CRASH: ") {
            crash.push(Line { thread, text: t.to_string() });
        }
    }
    (fatal, crash)
}

/// "<module>+0x<offset>" -> (module, offset)
fn module_offset(w: &str) -> Option<(String, u64)> {
    let (m, off) = w.rsplit_once('+')?;
    Some((m.to_string(), u64::from_str_radix(off.strip_prefix("0x")?, 16).ok()?))
}

/// The ELF's load bias for symbolizing: a position-independent executable's offsets are its addresses; a fixed one's
/// (ET_EXEC) are from its first segment
fn elf_base(path: &Path) -> u64 {
    let mut b = vec![0u8; 1 << 16];
    let n = std::fs::File::open(path).and_then(|mut f| std::io::Read::read(&mut f, &mut b)).unwrap_or(0);
    b.truncate(n);
    if b.len() < 64 || &b[..4] != b"\x7fELF" || b[4] != 2 || u16::from_le_bytes([b[16], b[17]]) != 2 {
        return 0;
    }
    let (phoff, phentsize, phnum) = (
        u64::from_le_bytes(b[32..40].try_into().unwrap()) as usize,
        u16::from_le_bytes([b[54], b[55]]) as usize,
        u16::from_le_bytes([b[56], b[57]]) as usize,
    );
    (0..phnum)
        .filter_map(|i| {
            let p = b.get(phoff + i * phentsize..phoff + i * phentsize + 56)?;
            (u32::from_le_bytes(p[0..4].try_into().unwrap()) == 1).then(|| u64::from_le_bytes(p[16..24].try_into().unwrap()))
        })
        .min()
        .unwrap_or(0)
}

/// The file a module name of the backtrace is: the game's executable, else a system library
fn module_file(name: &str, exe: &Path) -> Option<PathBuf> {
    if exe.file_name().is_some_and(|f| f.to_string_lossy() == name) {
        return Some(exe.to_path_buf());
    }
    if !name.contains(".so") || name.contains('/') {
        return None;
    }
    ["/usr/lib", "/usr/lib64", "/lib/x86_64-linux-gnu", "/usr/lib/x86_64-linux-gnu"].iter().map(|d| Path::new(d).join(name)).find(|p| p.is_file())
}

/// A path without its "x/.." steps, from the checkout's root when it is inside it
fn tidy(path: &str, root: &str) -> String {
    let mut parts: Vec<&str> = Vec::new();
    for p in path.split('/') {
        match p {
            ".." if parts.last().is_some_and(|l| !l.is_empty() && *l != "..") => {
                parts.pop();
            }
            "." => {}
            _ => parts.push(p),
        }
    }
    let p = parts.join("/");
    p.strip_prefix(root).map(String::from).unwrap_or(p)
}

/// A host frame symbolized: (function, file:line) for it and each frame inlined into it, innermost first
type Frames = Vec<(String, Option<String>)>;

/// llvm-symbolizer on addresses of one object (None: it did not run)
fn symbolize(obj: &Path, addrs: &[u64], root: &Path) -> Option<Vec<Frames>> {
    let tool = ["llvm-symbolizer", "/usr/lib/llvm21/bin/llvm-symbolizer"].into_iter().find(|t| {
        Command::new(t).arg("--version").stdout(Stdio::null()).stderr(Stdio::null()).status().is_ok_and(|s| s.success())
    })?;
    let mut child = Command::new(tool)
        .arg(format!("--obj={}", obj.display()))
        .args(["--output-style=JSON", "--inlines", "--demangle", "--functions=linkage"])
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::null())
        .spawn()
        .ok()?;
    {
        let mut si = child.stdin.take()?;
        for a in addrs {
            let _ = writeln!(si, "{a:#x}");
        }
    }
    let out = child.wait_with_output().ok()?;
    let root = format!("{}/", root.display());
    let rows: Vec<Frames> = String::from_utf8_lossy(&out.stdout)
        .lines()
        .filter(|l| !l.trim().is_empty())
        .map(|l| {
            let v: serde_json::Value = serde_json::from_str(l).unwrap_or_default();
            v.get("Symbol")
                .and_then(|s| s.as_array())
                .map(|syms| {
                    syms.iter()
                        .map(|s| {
                            let f = s.get("FunctionName").and_then(|x| x.as_str()).unwrap_or("").to_string();
                            let file = s.get("FileName").and_then(|x| x.as_str()).unwrap_or("");
                            let line = s.get("Line").and_then(|x| x.as_u64()).unwrap_or(0);
                            let at = (!file.is_empty() && line > 0).then(|| format!("{}:{line}", tidy(file, &root)));
                            (if f.is_empty() { "?".to_string() } else { f }, at)
                        })
                        .collect()
                })
                .unwrap_or_default()
        })
        .collect();
    (rows.len() == addrs.len()).then_some(rows)
}

/// The lifted game's functions: guest address -> its symbol (f_<address>, or <label>.f_<address>), from nm
pub(crate) fn guest_functions(exe: &Path) -> BTreeMap<u64, String> {
    let re = Regex::new(r"^(?:[a-z0-9_]+\.)?f_([0-9a-f]{8})$").unwrap();
    let Ok(out) = Command::new("nm").args(["--defined-only", "-j"]).arg(exe).output() else { return BTreeMap::new() };
    String::from_utf8_lossy(&out.stdout)
        .lines()
        .filter_map(|l| {
            let c = re.captures(l.trim())?;
            Some((u64::from_str_radix(&c[1], 16).ok()?, l.trim().to_string()))
        })
        .collect()
}

/// labels.txt: address -> (label, note)
pub(crate) fn labels(path: &Path) -> HashMap<u64, (String, String)> {
    let text = std::fs::read_to_string(path).unwrap_or_default();
    text.lines()
        .filter_map(|l| {
            let (body, note) = l.split_once('#').map_or((l, ""), |(b, n)| (b, n.trim()));
            let mut w = body.split_whitespace();
            let (a, name) = (w.next()?, w.next()?);
            Some((u64::from_str_radix(a, 16).ok()?, (name.to_string(), note.to_string())))
        })
        .collect()
}

/// The guest functions the game's patches replace whole (PATCH_FUNC)
fn replaced(dir: &Path) -> HashSet<u64> {
    let re = Regex::new(r"PATCH_FUNC\(\s*0x([0-9a-fA-F]{8})").unwrap();
    let mut out = HashSet::new();
    for e in std::fs::read_dir(dir).into_iter().flatten().flatten() {
        if e.path().extension().is_some_and(|x| x == "c" || x == "cpp") {
            for c in re.captures_iter(&std::fs::read_to_string(e.path()).unwrap_or_default()) {
                if let Ok(a) = u64::from_str_radix(&c[1], 16) {
                    out.insert(a);
                }
            }
        }
    }
    out
}

struct Guest {
    functions: BTreeMap<u64, String>,
    labels: HashMap<u64, (String, String)>,
    replaced: HashSet<u64>,
}

impl Guest {
    /// A guest code address: the lifted function holding it (a return address looked up one instruction before),
    /// its label and note, and whether a patch replaces it
    fn name(&self, a: u64, ret: bool) -> String {
        if a == 0 {
            return "0 (the chain's end)".into();
        }
        let at = if ret { a.saturating_sub(4) } else { a };
        let Some((&start, sym)) = self.functions.range(..=at).next_back() else { return format!("{a:#x} (no lifted function)") };
        let mut s = format!("{a:#x}  {}+{:#x}", sym.rsplit('.').next().unwrap_or(sym), a - start);
        if let Some((label, note)) = self.labels.get(&start) {
            s.push_str(&format!("  {label}"));
            if !note.is_empty() {
                s.push_str(&format!("  # {note}"));
            }
        }
        if self.replaced.contains(&start) {
            s.push_str("  [replaced by a PATCH_FUNC]");
        }
        s
    }
}

/// the report's own frames (the fault's handler, hos_fatal): left out of the frames shown
fn machinery(f: &str) -> bool {
    ["host::CaptureBacktrace", "host::(anonymous namespace)::LogBacktrace", "host::WriteCrashReport", "host::ReportCrash", "host::ReportFatal",
     "host::Fatal", "host::(anonymous namespace)::OnSignal", "hos_fatal", "hos_fatal_lr",
     "(anonymous namespace)::Fatal", "__restore_rt"]
        .iter()
        .any(|m| f == *m || f.starts_with(&format!("{m}(")))
        || f.starts_with("host::FaultHandlers::")
}

/// The host backtrace's words as (module, offset): module names may hold spaces ("Ocarina of Time+0x10" is three words)
fn backtrace_frames(text: &str) -> Vec<(String, u64)> {
    let (mut out, mut acc) = (Vec::new(), String::new());
    for w in text.split(' ').filter(|w| !w.is_empty()) {
        if !acc.is_empty() {
            acc.push(' ');
        }
        acc.push_str(w);
        if let Some(mo) = module_offset(&acc) {
            out.push(mo);
            acc.clear();
        }
    }
    out
}

/// Writes the run's crash.txt when its log has a crash report or a FATAL: line, or `how` (the run's end, run.rs) is
/// neither a stop, its last present nor exit 0. Returns its path.
pub fn write(layout: &Layout, game: &Game, run: &Path, how: Option<&str>) -> Option<PathBuf> {
    let log = String::from_utf8_lossy(&std::fs::read(run.join("log.txt")).unwrap_or_default()).into_owned();
    let (fatal, crash) = crash_lines(&log);
    let ended = how.filter(|h| !h.contains("stopped after") && !h.contains("ran to present") && !h.contains("exited with 0"));
    let out = run.join("crash.txt");
    let _ = std::fs::remove_file(&out);
    if fatal.is_empty() && crash.is_empty() && ended.is_none() {
        return None;
    }
    let exe = layout.game_dir().join(&game.exe);
    let (mut summary, mut body): (Vec<String>, Vec<String>) = (Vec::new(), Vec::new());
    let what = crash.first().map(|l| l.text.clone()).or_else(|| fatal.first().map(|l| format!("FATAL: {}", l.text)));
    summary.push(format!("crash: {}", what.as_deref().unwrap_or("no crash report in the log (killed from outside, or a crash before the runtime's handler)")));
    for f in &fatal {
        summary.push(format!("FATAL: {}", f.text));
    }
    if let Some(h) = how {
        summary.push(format!("the run: {h}"));
    }
    let thread = crash.iter().find_map(|l| l.text.strip_prefix("thread ").map(String::from)).or_else(|| crash.first().map(|l| format!("{} (from the log)", l.thread)));
    if let Some(t) = &thread {
        summary.push(format!("thread: {t}"));
    }
    if let Some(e) = crash.iter().find_map(|l| l.text.strip_prefix("end of the report (")) {
        summary.push(e.trim_end_matches(')').to_string());
    }

    // (host frames)
    let fault_at = crash.first().and_then(|l| l.text.rsplit_once(" at ")).and_then(|(_, w)| module_offset(w));
    let frames = crash.iter().find_map(|l| l.text.strip_prefix("host backtrace:")).map(backtrace_frames).unwrap_or_default();
    let mut by_module: HashMap<String, Vec<usize>> = HashMap::new();
    for (i, (m, _)) in frames.iter().enumerate() {
        by_module.entry(m.clone()).or_default().push(i);
    }
    let mut sym: Vec<Option<Frames>> = vec![None; frames.len()];
    for (m, idx) in &by_module {
        let Some(file) = module_file(m, &exe) else { continue };
        let base = elf_base(&file);
        // (a return address is looked up one byte back, inside its call; the faulting pc as it is)
        let addrs: Vec<u64> = idx.iter().map(|&i| base + frames[i].1 - u64::from(fault_at.as_ref() != Some(&frames[i]))).collect();
        if let Some(rows) = symbolize(&file, &addrs, &layout.root) {
            for (k, &i) in idx.iter().enumerate() {
                sym[i] = Some(rows[k].clone());
            }
        }
    }
    // (the frames shown start at the faulting pc when the backtrace has it (past the handler and the signal's
    // trampoline), else past the report's own frames: hos_fatal's)
    let skip = match frames.iter().take(16).position(|f| fault_at.as_ref() == Some(f)) {
        Some(i) => i,
        None => (0..frames.len().min(16)).filter(|&i| sym[i].as_ref().is_some_and(|f| f.iter().any(|(n, _)| machinery(n)))).max().map_or(0, |i| i + 1),
    };
    let shown = |i: usize| -> Vec<String> {
        let (m, off) = &frames[i];
        match &sym[i] {
            Some(f) if !f.is_empty() => f
                .iter()
                .enumerate()
                .map(|(k, (name, at))| {
                    let at = at.as_deref().unwrap_or("?");
                    if k == 0 { format!("  #{:<2} {name}  {at}  [{m}+{off:#x}]", i - skip) } else { format!("        inlined: {name}  {at}") }
                })
                .collect(),
            _ => vec![format!("  #{:<2} {m}+{off:#x}", i - skip)],
        }
    };
    if !frames.is_empty() {
        let none = sym.iter().all(Option::is_none);
        summary.push(format!("host frames{}:", if none { " (not symbolized: llvm-symbolizer missing, or the build is gone)" } else { "" }));
        for i in skip..frames.len().min(skip + SUMMARY_FRAMES) {
            summary.push(shown(i)[0].clone());
        }
        body.push(format!("host frames, innermost first ({skip} of the report's own left out):"));
        for i in skip..frames.len() {
            body.extend(shown(i));
        }
        body.push(String::new());
    }

    // (guest addresses)
    let guest = Guest {
        functions: if exe.is_file() { guest_functions(&exe) } else { BTreeMap::new() },
        labels: labels(&layout.root.join("games").join(&game.name).join("labels.txt")),
        replaced: replaced(&layout.root.join("games").join(&game.name).join("patches")),
    };
    let hex = |w: &str| u64::from_str_radix(w.trim_start_matches("0x"), 16).ok();
    if let Some(bt) = crash.iter().find_map(|l| l.text.strip_prefix("guest backtrace: lr ")) {
        body.push("guest frames (the lr, then the x29 chain):".into());
        for (i, a) in bt.split_whitespace().filter_map(hex).enumerate() {
            let line = format!("  #{i:<2} {}", guest.name(a, true));
            if i < 3 && a != 0 {
                summary.push(format!("guest {}", line.trim_start()));
            }
            body.push(line);
        }
        body.push(String::new());
    }
    let pointers: Vec<String> = crash
        .iter()
        .filter_map(|l| {
            let (reg, f) = l.text.trim().split_once(" is the code pointer of f_")?;
            Some(format!("  {reg}: {}", guest.name(hex(f)?, false)))
        })
        .collect();
    if !pointers.is_empty() {
        body.push("code pointers in the registers:".into());
        body.extend(pointers);
        body.push(String::new());
    }
    let regs: Vec<&str> = crash.iter().map(|l| l.text.as_str()).filter(|t| t.starts_with("  x") && !t.contains("code pointer")).collect();
    if !regs.is_empty() {
        body.push("registers (the guest's, as of its last call out of lifted code):".into());
        body.extend(regs.iter().map(|r| format!("  {}", r.trim())));
        body.push(String::new());
    }
    let mem: Vec<&str> = crash.iter().map(|l| l.text.as_str()).filter(|t| t.starts_with('[')).collect();
    if !mem.is_empty() {
        body.push("memory the registers point to:".into());
        body.extend(mem.iter().map(|r| format!("  {r}")));
        body.push(String::new());
    }
    if crash.is_empty() {
        body.push("the log's last lines:".into());
        let tail: Vec<&str> = log.lines().rev().take(20).collect();
        body.extend(tail.into_iter().rev().map(|l| format!("  {l}")));
        body.push(String::new());
    }
    body.push(format!("the log: {}", run.join("log.txt").display()));
    std::fs::write(&out, format!("{}\n\n{}\n", summary.join("\n"), body.join("\n"))).ok()?;
    Some(out)
}

/// The summary of a run's crash.txt (its lines up to the first empty one), when it has one
pub fn summary(run: &Path) -> Option<Vec<String>> {
    let text = std::fs::read_to_string(run.join("crash.txt")).ok()?;
    Some(text.lines().take_while(|l| !l.is_empty()).map(String::from).collect())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn crash_lines_and_backtrace_words() {
        let log = "[hos 7.1 p200 Presentation Thread] debug.crash: segv\n\
                   [hos 7.1 p200 Presentation Thread] CRASH: access violation (write 0x10) at Ocarina of Time+0xa54f4bf\n\
                   [hos 7.1 p200 Presentation Thread] CRASH: host backtrace: Ocarina of Time+0x10 libc.so.6+0x44e70 Ocarina of Time+0xa54f4bf\n\
                   [hos Worker] FATAL: something (lr 0x1)\n";
        let (fatal, crash) = crash_lines(log);
        assert_eq!(fatal.len(), 1);
        assert_eq!(fatal[0].thread, "Worker");
        assert_eq!(crash.len(), 2);
        assert_eq!(crash[0].thread, "Presentation Thread");
        let bt = backtrace_frames(crash[1].text.strip_prefix("host backtrace:").unwrap());
        assert_eq!(bt, vec![("Ocarina of Time".into(), 0x10), ("libc.so.6".into(), 0x44e70), ("Ocarina of Time".into(), 0xa54f4bf)]);
        assert_eq!(tidy("/r/work/renderer/../../libs/src/a.cpp", "/r/"), "libs/src/a.cpp");
        assert_eq!(tidy("/usr/src/glibc/signal/../sysdeps/raise.c", "/r/"), "/usr/src/glibc/sysdeps/raise.c");
        assert!(machinery("host::ReportCrash(host::Fault const&, unsigned long)") && machinery("hos_fatal") && machinery("host::FaultHandlers::AskLast(host::Fault const&) const") && !machinery("engine::Fatal(char const*)"));
    }

    #[test]
    fn guest_names() {
        let g = Guest {
            functions: [(0x80000100, "f_80000100".into()), (0x80000200, "draw_it.f_80000200".into())].into_iter().collect(),
            labels: [(0x80000200, ("draw_it".into(), "a note".into()))].into_iter().collect(),
            replaced: [0x80000200].into_iter().collect(),
        };
        assert_eq!(g.name(0x80000110, true), "0x80000110  f_80000100+0x10");
        assert_eq!(g.name(0x80000204, true), "0x80000204  f_80000200+0x4  draw_it  # a note  [replaced by a PATCH_FUNC]");
        assert_eq!(g.name(0, true), "0 (the chain's end)");
    }
}

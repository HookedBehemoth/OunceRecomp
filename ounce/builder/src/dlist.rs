//! ounce dlist show|find|diff: the frames debug.dlist wrote (docs/dlist.md), read back as a tree (submission, command
//! list, pass, issuer, command), searched, and two of them aligned (Myers) to name the first command that differs.

use crate::fail;
use ounce_core::games::{self, Game};
use ounce_core::layout::Layout;
use std::collections::{BTreeMap, HashMap};
use std::fmt::Write as _;
use std::path::{Path, PathBuf};
use std::rc::Rc;

pub const HELP: &str = "ounce dlist <show|find|diff> ... (docs/dlist.md)
  <frame>: a frame file (dlist/<present>.txt), a run folder or its dlist/ (its first frame; <folder>@<present> names one),
           or <game>/<run> for work/<game>/runs/<run>
  show <frame> [--depth N] [--state]     the tree: 1 submissions, 2 command lists, 3 passes (render targets),
                                         4 issuers, 5 commands (default 3); --state: state commands too
  find <frame> [--prog S] [--tex S] [--issuer S] [--rt S] [--op S] [--region x,y[,w,h]] [--skipped] [--max N]
                                         the commands that match all of them, one line each (S: a substring);
                                         --skipped: those the renderer did not run (`!not run: <why>`)
  diff <frame> [<frame>] [--max N] [--ignore ubo,pc,...]
                                         two frames aligned: the commands only in one (-, +) and those changed (~),
                                         the first named with its issuer; one folder alone: its first two frames;
                                         --ignore: state kinds not compared (ubo: the uniform blocks' bytes);
                                         a command one frame ran and the other did not is changed (not-run)";

/// An issuer: the game's or libs' code that recorded the commands after it
struct Issuer {
    libs: bool,
    labels: Vec<String>,
    frames: Vec<u64>,
    host: Vec<u64>,
}

/// Names for an issuer's addresses: the guest's (the lifted function and label) and the host's (the executable's symbols)
pub struct Names {
    guest: Box<dyn Fn(u64) -> String>,
    host: BTreeMap<u64, String>,
}

/// The NVN procs', the renderer's and the capture's own frames: not who issued the command
fn plumbing(f: &str) -> bool {
    // (runtime/nvn_native.c's helpers (draw_idx, ...) and libs' nn::gfx, a thin layer over the procs, too: the function
    // past them names the issuer, where "draw_idx<nn::gfx::" named most of a frame's draws alike)
    const P: &[&str] = &[
        "hsd::", "gpu_", "hr_nvn", "nvn", "Nvn", "call_", "dlist", "renderer_", "rx_", "backtrace", "hos_", "{anon}::call", "std::", "__", "draw_idx",
        "draw_indirect", "draw_mesh", "push_const", "bind_bufs_deferred", "clear_tex", "watch_", "nn::gfx::",
    ];
    P.iter().any(|p| f.starts_with(p))
}

/// One command that does work (a draw, a dispatch, a clear, a copy), with the state it ran with
struct Action {
    n: usize,
    op: String,
    args: String,
    sub: usize,
    list: String,
    pass: usize,
    issuer: Option<u32>,
    state: Rc<BTreeMap<String, String>>,
    /// Why the renderer did not run it (the file's `!` line after it, or after the list or packet that holds it)
    skip: Option<String>,
}

#[derive(Clone, Copy, PartialEq)]
enum Kind {
    Frame,
    Sub,
    List,
    Packet,
    Pass,
    Issuer,
    Action,
    State,
}

struct Node {
    kind: Kind,
    head: String,
    kids: Vec<usize>,
    parent: usize,
    draws: u32,
    disp: u32,
    other: u32,
    skipped: u32,
    first: usize,
    last: usize,
}

pub struct Frame {
    pub path: PathBuf,
    present: u64,
    issuers: HashMap<u32, Issuer>,
    objs: HashMap<u64, String>,
    texs: HashMap<u32, String>,
    progs: HashMap<u64, String>,
    actions: Vec<Action>,
    nodes: Vec<Node>,
    names: Option<Names>,
}

const ACTIONS: &[&str] = &["draw", "drawx", "drawind", "mesh", "disp", "dispind", "clr", "clrds", "clrt", "clrb", "cpbb", "cpbt", "cptb", "cptt", "uub"];
const DRAWS: &[&str] = &["draw", "drawx", "drawind", "mesh"];

fn is_hexish(s: &str) -> bool {
    s.len() >= 7 && s.bytes().all(|b| b.is_ascii_hexdigit())
}

impl Frame {
    pub fn read(path: &Path, names: Option<Names>) -> Frame {
        let text = std::fs::read_to_string(path).unwrap_or_else(|e| fail(format!("{}: {e}", path.display())));
        Frame::parse(path, &text, names)
    }

    pub fn parse(path: &Path, text: &str, names: Option<Names>) -> Frame {
        let mut f = Frame {
            path: path.to_path_buf(),
            present: 0,
            issuers: HashMap::new(),
            objs: HashMap::new(),
            texs: HashMap::new(),
            progs: HashMap::new(),
            actions: Vec::new(),
            nodes: Vec::new(),
            names,
        };
        // (the tables come last: a first pass reads them)
        for l in text.lines() {
            let (op, rest) = l.split_once(' ').unwrap_or((l, ""));
            match op {
                "dlist" => f.present = rest.rsplit(' ').next().and_then(|p| p.parse().ok()).unwrap_or(0),
                "i" => {
                    let w: Vec<&str> = rest.splitn(5, ' ').collect();
                    if w.len() >= 4 {
                        let Ok(id) = w[0].parse() else { continue };
                        let labels = if w[2] == "-" { Vec::new() } else { w[2].split(',').map(String::from).collect() };
                        let frames = if w[3] == "-" { Vec::new() } else { w[3].split(',').filter_map(|a| u64::from_str_radix(a, 16).ok()).collect() };
                        let host = w.get(4).filter(|h| **h != "-").map(|h| h.split(',').filter_map(|a| u64::from_str_radix(a, 16).ok()).collect()).unwrap_or_default();
                        f.issuers.insert(id, Issuer { libs: w[1] == "libs", labels, frames, host });
                    }
                }
                "x" => {
                    if let Some((s, b)) = rest.split_once(' ') {
                        let b: Vec<&str> = b.split(' ').filter(|w| !w.starts_with("gpu=") && !w.starts_with("L") && *w != "s0" && *w != "s1").collect();
                        if let Ok(s) = s.parse() {
                            f.objs.insert(s, b.join(":"));
                        }
                    }
                }
                "t" => {
                    if let Some((id, b)) = rest.split_once(' ') {
                        if let Ok(id) = id.parse() {
                            f.texs.insert(id, b.to_string());
                        }
                    }
                }
                "p" => {
                    if let Some((s, b)) = rest.split_once(' ') {
                        if let Ok(s) = s.parse() {
                            f.progs.insert(s, b.to_string());
                        }
                    }
                }
                _ => {}
            }
        }
        f.build(text);
        f
    }

    fn node(&mut self, kind: Kind, head: String, parent: usize) -> usize {
        let i = self.nodes.len();
        self.nodes.push(Node { kind, head, kids: Vec::new(), parent, draws: 0, disp: 0, other: 0, skipped: 0, first: usize::MAX, last: 0 });
        if i != parent {
            self.nodes[parent].kids.push(i);
        }
        i
    }

    fn build(&mut self, text: &str) {
        struct Level {
            node: usize,
            pass_node: Option<(usize, usize)>,  // (node, pass number)
            issuer_node: Option<(usize, Option<u32>)>,
            issuer: Option<u32>,
            path: String,
            skip: Option<String>,   // (the list or packet, or one it is in, was not run: why)
        }
        let root = self.node(Kind::Frame, String::new(), 0);
        let mut stack: Vec<Level> = Vec::new();
        let (mut sub, mut sub_node, mut pass, mut lists, mut uncaptured) = (0usize, root, 0usize, 0usize, 0usize);
        // (shared by the commands while it does not change)
        let mut state: Rc<BTreeMap<String, String>> = Rc::new(BTreeMap::new());
        let mut text_lines = text.lines();
        text_lines.next();
        // (what a `!` line is about: the action, or the list or packet, of the line before it)
        enum Prev {
            None,
            Action(usize, usize),
            Open,
        }
        let mut prev = Prev::None;
        for l in text_lines {
            let (op, rest) = l.split_once(' ').unwrap_or((l, ""));
            let was = std::mem::replace(&mut prev, Prev::None);
            match op {
                "!" => match was {
                    Prev::Action(n, node) => {
                        // (one in a list not run is counted already)
                        let counted = self.actions[n].skip.replace(rest.to_string()).is_some();
                        let _ = write!(self.nodes[node].head, " !{rest}");
                        let mut at = node;
                        while !counted {
                            self.nodes[at].skipped += 1;
                            if at == root {
                                break;
                            }
                            at = self.nodes[at].parent;
                        }
                    }
                    Prev::Open => {
                        if let Some(lv) = stack.last_mut() {
                            let _ = write!(self.nodes[lv.node].head, " !{rest}");
                            lv.skip.get_or_insert_with(|| format!("in a list not run: {rest}"));
                        }
                    }
                    Prev::None => {}
                },
                "s" => {
                    stack.clear();
                    sub = rest.split(' ').next().and_then(|s| s.parse().ok()).unwrap_or(sub);
                    sub_node = self.node(Kind::Sub, format!("s{sub} {}", rest.split_once(' ').map_or("", |x| x.1)), root);
                }
                "l" | "k" => {
                    let serial = rest.split(' ').next().unwrap_or("?").to_string();
                    let parent = match stack.last() {
                        Some(lv) => lv.issuer_node.map(|x| x.0).or(lv.pass_node.map(|x| x.0)).unwrap_or(lv.node),
                        None => sub_node,
                    };
                    let path = match stack.last() {
                        Some(lv) => format!("{}>{op}{serial}", lv.path),
                        None => format!("{op}{serial}"),
                    };
                    let kind = if op == "l" { Kind::List } else { Kind::Packet };
                    if op == "l" {
                        lists += 1;
                    }
                    let node = self.node(kind, format!("{op}{serial} {}", rest.split_once(' ').map_or("", |x| x.1)), parent);
                    let issuer = if op == "k" { stack.last().and_then(|lv| lv.issuer) } else { None };
                    let skip = stack.last().and_then(|lv| lv.skip.clone());
                    stack.push(Level { node, pass_node: None, issuer_node: None, issuer, path, skip });
                    prev = Prev::Open;
                }
                "e" => {
                    stack.pop();
                }
                "-" => {
                    uncaptured += 1;
                    if let Some(lv) = stack.last() {
                        self.nodes[lv.node].head.push_str(" not-captured");
                    }
                }
                "@" => {
                    if let Some(lv) = stack.last_mut() {
                        lv.issuer = rest.trim().parse().ok();
                    }
                }
                "i" | "x" | "t" | "p" => {}
                _ => {
                    let Some(lv) = stack.last_mut() else { continue };
                    let action = ACTIONS.contains(&op);
                    if op == "rt" {
                        pass += 1;
                        Rc::make_mut(&mut state).insert("rt".into(), rest.to_string());
                    } else if !action {
                        note_state(Rc::make_mut(&mut state), op, rest);
                    }
                    if !action && op != "rt" && !SHOW_STATE.with(|s| *s.borrow()) {
                        continue;
                    }
                    // (the pass and issuer groups this command falls in, made when they change)
                    let node_of_level = lv.node;
                    if op == "rt" || lv.pass_node.map(|x| x.1) != Some(pass) {
                        let head = format!("p{pass} {}", state.get("rt").map(|r| self.rt(r)).unwrap_or_else(|| "rt?".into()));
                        let i = {
                            let n = self.nodes.len();
                            self.nodes.push(Node { kind: Kind::Pass, head, kids: Vec::new(), parent: node_of_level, draws: 0, disp: 0, other: 0, skipped: 0, first: usize::MAX, last: 0 });
                            self.nodes[node_of_level].kids.push(n);
                            n
                        };
                        lv.pass_node = Some((i, pass));
                        lv.issuer_node = None;
                    }
                    if op == "rt" {
                        continue;
                    }
                    if lv.issuer_node.map(|x| x.1) != Some(lv.issuer) {
                        let head = match lv.issuer {
                            Some(id) => format!("@{id} {}", self.issuer_text(id)),
                            None => "@? (no issuer)".to_string(),
                        };
                        let p = lv.pass_node.unwrap().0;
                        let n = self.nodes.len();
                        self.nodes.push(Node { kind: Kind::Issuer, head, kids: Vec::new(), parent: p, draws: 0, disp: 0, other: 0, skipped: 0, first: usize::MAX, last: 0 });
                        self.nodes[p].kids.push(n);
                        lv.issuer_node = Some((n, lv.issuer));
                    }
                    let parent = lv.issuer_node.unwrap().0;
                    if action {
                        let n = self.actions.len();
                        let skip = lv.skip.clone();
                        let skipped = skip.is_some() as u32;
                        let a = Action { n, op: op.to_string(), args: rest.to_string(), sub, list: lv.path.clone(), pass, issuer: lv.issuer, state: Rc::clone(&state), skip };
                        let head = format!("#{n} {}", self.action_text(&a, false));
                        self.actions.push(a);
                        let k = self.nodes.len();
                        self.nodes.push(Node { kind: Kind::Action, head, kids: Vec::new(), parent, draws: 0, disp: 0, other: 0, skipped: 0, first: n, last: n });
                        self.nodes[parent].kids.push(k);
                        prev = Prev::Action(n, k);
                        // (the counts of each node above it)
                        let (d, c) = (DRAWS.contains(&op) as u32, op.starts_with("disp") as u32);
                        let mut at = parent;
                        loop {
                            let nd = &mut self.nodes[at];
                            nd.draws += d;
                            nd.disp += c;
                            nd.other += 1 - d - c;
                            nd.skipped += skipped;
                            nd.first = nd.first.min(n);
                            nd.last = nd.last.max(n);
                            if at == root {
                                break;
                            }
                            at = nd.parent;
                        }
                    } else {
                        let k = self.nodes.len();
                        self.nodes.push(Node { kind: Kind::State, head: format!(". {op} {rest}"), kids: Vec::new(), parent, draws: 0, disp: 0, other: 0, skipped: 0, first: usize::MAX, last: 0 });
                        self.nodes[parent].kids.push(k);
                    }
                }
            }
        }
        let subs = self.nodes[root].kids.len();
        self.nodes[root].head = format!("frame {} subs={subs} lists={lists} not-captured={uncaptured} issuers={}", self.present, self.issuers.len());
    }

    /// A render-target set with its objects' sizes and formats
    fn rt(&self, r: &str) -> String {
        r.split(' ')
            .skip(1)
            .map(|w| match w.split_once('=') {
                Some((k, v)) => format!("{k}={}", self.obj(v)),
                None => w.to_string(),
            })
            .collect::<Vec<_>>()
            .join(" ")
    }

    fn obj(&self, v: &str) -> String {
        let (o, view) = v.split_once(':').map_or((v, ""), |(a, b)| (a, b));
        let s = o.strip_prefix('x').and_then(|s| s.parse::<u64>().ok()).and_then(|s| self.objs.get(&s));
        match (s, view) {
            (Some(s), "") => s.clone(),
            (Some(s), v) => format!("{s}@{v}"),
            (None, _) => v.to_string(),
        }
    }

    /// The host functions that issued it, innermost first: the first two past the NVN procs and the renderer
    fn host_fns(&self, i: &Issuer) -> Vec<String> {
        let Some(n) = &self.names else { return Vec::new() };
        let mut out: Vec<String> = Vec::new();
        for a in &i.host {
            let Some((_, f)) = n.host.range(..a.saturating_sub(1).max(1)).next_back() else { continue };
            if plumbing(f) || out.last() == Some(f) {
                continue;
            }
            out.push(f.clone());
            if out.len() == 2 {
                break;
            }
        }
        out
    }

    fn issuer_text(&self, id: u32) -> String {
        let Some(i) = self.issuers.get(&id) else { return "?".into() };
        let mut s = format!("{} ", if i.libs { "libs" } else { "game" });
        if i.labels.is_empty() {
            s.push('-');
        }
        s.push_str(&i.labels.join("<"));
        let fns = self.host_fns(i);
        if !fns.is_empty() {
            let _ = write!(s, " in {}", fns.join("<"));
        }
        for (k, a) in i.frames.iter().enumerate() {
            let name = self.names.as_ref().map(|n| (n.guest)(*a)).unwrap_or_else(|| format!("{a:x}"));
            let _ = write!(s, "{}{name}", if k == 0 { " from " } else { "<" });
        }
        s
    }

    fn issuer_key(&self, id: Option<u32>) -> String {
        match id.and_then(|i| self.issuers.get(&i)) {
            // (the guest's frames outside the labels and the host's functions differ with the worker thread that ran it)
            Some(i) => {
                let fns = self.host_fns(i);
                if fns.is_empty() && i.labels.is_empty() {
                    format!("{}:{:x?}", i.libs, i.frames.first())
                } else {
                    format!("{}:{}:{}", i.libs, i.labels.join("<"), fns.join("<"))
                }
            }
            None => "-".into(),
        }
    }

    fn prog(&self, a: &Action) -> (String, u32) {
        let Some(p) = a.state.get("prog") else { return ("-".into(), 0) };
        let (serial, stages) = p.split_once(' ').unwrap_or((p, "0"));
        let stages = u32::from_str_radix(stages.trim_start_matches("0x"), 16).unwrap_or(0);
        let serial: u64 = serial.parse().unwrap_or(0);
        (self.progs.get(&serial).cloned().unwrap_or_else(|| format!("serial{serial}")), stages)
    }

    /// Whether a state key of a stage ("tex:<stage>:<slot>", "ubo:...", "pc:...") is one the program has
    fn stage_used(&self, a: &Action, key: &str) -> bool {
        const STAGED: &[&str] = &["tex", "smp", "img", "ubo", "ssbo", "pc"];
        let mut w = key.split(':');
        let (Some(kind), Some(stage)) = (w.next(), w.next().and_then(|s| s.parse::<u32>().ok())) else { return true };
        let stages = self.prog(a).1;
        !STAGED.contains(&kind) || stages == 0 || stages & (1 << stage) != 0
    }

    /// The textures bound for the program's stages: "<stage>:<slot>=<name>"
    fn textures(&self, a: &Action, full: bool) -> Vec<(String, String)> {
        a.state
            .iter()
            .filter_map(|(k, v)| {
                let r = k.strip_prefix("tex:")?;
                if !self.stage_used(a, k) {
                    return None;
                }
                let id: u32 = v.trim_start_matches('~').split('/').next()?.parse().ok()?;
                if id == 0 && !v.contains('/') {
                    return None;
                }
                let b = self.texs.get(&id).cloned().unwrap_or_else(|| format!("id{id}"));
                let name = if full { b } else { b.split_once('\'').map(|(_, n)| format!("'{}", n)).unwrap_or(b) };
                Some((r.to_string(), name))
            })
            .collect()
    }

    fn action_text(&self, a: &Action, wide: bool) -> String {
        let mut s = format!("{} {}", a.op, a.args);
        if DRAWS.contains(&a.op.as_str()) || a.op.starts_with("disp") {
            let (p, _) = self.prog(a);
            let _ = write!(s, " prog={}", p.replace(' ', ","));
            let t = self.textures(a, false);
            if !t.is_empty() {
                let _ = write!(s, " tex={}", t.iter().map(|(k, v)| format!("{k}={v}")).collect::<Vec<_>>().join(","));
            }
            if wide {
                if let Some(r) = a.state.get("rt") {
                    let _ = write!(s, " rt={}", self.rt(r).replace(' ', ","));
                }
            }
        } else {
            s = self.normal_args(&s);
        }
        s
    }

    fn line(&self, a: &Action) -> String {
        let iss = a.issuer.map(|i| format!("@{i} {}", self.issuer_text(i))).unwrap_or_else(|| "@?".into());
        let skip = a.skip.as_ref().map(|s| format!(" !not run: {s}")).unwrap_or_default();
        format!("#{} s{} {} p{} {}{skip} | {iss}", a.n, a.sub, a.list, a.pass, self.action_text(a, true))
    }

    /// Arguments without addresses (they differ between frames and runs), objects named by their size and format
    fn normal_args(&self, s: &str) -> String {
        s.split(' ')
            .map(|w| {
                if let Some(x) = w.strip_prefix('x').filter(|x| x.parse::<u64>().is_ok()) {
                    return self.objs.get(&x.parse().unwrap()).cloned().unwrap_or_else(|| w.to_string());
                }
                if let Some((k, v)) = w.split_once('=') {
                    if is_hexish(v) || v == "0" {
                        return format!("{k}=*");
                    }
                }
                if let Some((a, n)) = w.split_once('+') {
                    if a.bytes().all(|b| b.is_ascii_hexdigit()) && !a.is_empty() {
                        return format!("+{n}");
                    }
                }
                if is_hexish(w) {
                    return "*".into();
                }
                w.to_string()
            })
            .collect::<Vec<_>>()
            .join(" ")
    }

    /// What aligns two frames' commands: the command, its primitive, program, render targets and issuer
    fn key(&self, a: &Action) -> String {
        let prim = if DRAWS.contains(&a.op.as_str()) { a.args.split(' ').next().unwrap_or("") } else { "" };
        format!("{} {prim} | {} | {} | {}", a.op, self.prog(a).0, a.state.get("rt").map(|r| self.rt(r)).unwrap_or_default(), self.issuer_key(a.issuer))
    }

    /// What is compared once aligned: its arguments and state, addresses left out
    /// A texture or image handle ("<id>/<sampler>", "~" deferred) by the texture's description
    fn handle(&self, v: &str) -> String {
        match v.trim_start_matches('~').split('/').next().and_then(|i| i.parse::<u32>().ok()) {
            Some(0) | None => v.to_string(),
            Some(id) => self.texs.get(&id).cloned().unwrap_or_else(|| format!("id{id}")),
        }
    }

    fn detail(&self, a: &Action, ignore: &[String]) -> BTreeMap<String, String> {
        let mut d = BTreeMap::new();
        d.insert("args".to_string(), self.normal_args(&a.args));
        if let Some(s) = &a.skip {
            d.insert("not-run".to_string(), s.clone());
        }
        let tex: HashMap<String, String> = self.textures(a, true).into_iter().collect();
        for (k, v) in a.state.iter() {
            if k == "prog" || k == "rt" || !self.stage_used(a, k) || ignore.iter().any(|p| k.starts_with(p.as_str())) {
                continue;
            }
            if k.starts_with("img:") {
                d.insert(k.clone(), self.handle(v));
                continue;
            }
            if let Some(r) = k.strip_prefix("tex:") {
                if let Some(t) = tex.get(r) {
                    d.insert(k.clone(), t.clone());
                }
                continue;
            }
            d.insert(k.clone(), self.normal_args(v));
        }
        d
    }

    /// The draw's screen rectangle: its first viewport within the scissor
    fn region(&self, a: &Action) -> Option<[f64; 4]> {
        let vp = a.state.get("vp")?;
        let r: Vec<f64> = vp.split(' ').nth(1)?.split(',').filter_map(|v| v.parse().ok()).collect();
        if r.len() < 4 {
            return None;
        }
        let (mut x0, mut y0, mut x1, mut y1) = (r[0], r[1], r[0] + r[2], r[1] + r[3]);
        if let Some(sc) = a.state.get("sc") {
            let s: Vec<f64> = sc.split(',').filter_map(|v| v.parse().ok()).collect();
            if s.len() == 4 {
                x0 = x0.max(s[0]);
                y0 = y0.max(s[1]);
                x1 = x1.min(s[0] + s[2]);
                y1 = y1.min(s[1] + s[3]);
            }
        }
        Some([x0, y0, x1, y1])
    }
}

thread_local! {
    static SHOW_STATE: std::cell::RefCell<bool> = const { std::cell::RefCell::new(false) };
}

/// The state a command sets, as keys the draws carry
fn note_state(state: &mut BTreeMap<String, String>, op: &str, rest: &str) {
    let w: Vec<&str> = rest.split(' ').collect();
    match op {
        "tex" | "smp" | "img" if w.len() >= 2 => {
            let first: usize = w[1].parse().unwrap_or(0);
            for (k, v) in w[2..].iter().enumerate() {
                state.insert(format!("{op}:{}:{}", w[0], first + k), v.to_string());
            }
        }
        "ubo" | "ssbo" if w.len() >= 3 => {
            state.insert(format!("{op}:{}:{}", w[0], w[1]), w[2].to_string());
        }
        "dubo" | "dssbo" if w.len() >= 2 => {
            let first: usize = w[1].parse().unwrap_or(0);
            let kind = if op == "dubo" { "ubo" } else { "ssbo" };
            for (k, v) in w[2..].iter().enumerate() {
                state.insert(format!("{kind}:{}:{}", w[0], first + k), v.to_string());
            }
        }
        "vb" | "va" | "vs" if !w.is_empty() => {
            let first: usize = w[0].parse().unwrap_or(0);
            for (k, v) in w[1..].iter().enumerate() {
                state.insert(format!("{op}:{}", first + k), v.to_string());
            }
        }
        "pc" if w.len() >= 2 => {
            state.insert(format!("pc:{}:{}", w[0], w[1]), w[2..].join(" "));
        }
        "blend" if !w.is_empty() => {
            state.insert(format!("blend:{}", w[0]), w[1..].join(" "));
        }
        "stencil" if w.len() >= 2 => {
            state.insert(format!("stencil:{}:{}", w[0], w[1]), w[2..].join(" "));
        }
        "vp" => {
            state.insert("vp".into(), rest.to_string());
        }
        "sig" | "wait" | "bar" | "rep" | "rst" | "stride" => {}
        _ => {
            state.insert(op.to_string(), rest.to_string());
        }
    }
}

/// The frame files a name gives: a file, a folder (or its dlist/), with @<present> to pick one
fn frames_of(arg: &str) -> (Vec<PathBuf>, Option<u64>) {
    let (p, at) = match arg.rsplit_once('@') {
        Some((p, n)) if n.parse::<u64>().is_ok() => (p, n.parse().ok()),
        _ => (arg, None),
    };
    let mut path = PathBuf::from(p);
    if !path.exists() {
        path = resolve(p).unwrap_or_else(|| fail(format!("{p}: no such file or run")));
    }
    if path.is_file() {
        return (vec![path], at);
    }
    let dir = if path.join("dlist").is_dir() { path.join("dlist") } else { path.clone() };
    let mut files: Vec<(u64, PathBuf)> = std::fs::read_dir(&dir)
        .unwrap_or_else(|e| fail(format!("{}: {e}", dir.display())))
        .filter_map(|e| {
            let p = e.ok()?.path();
            let n = p.file_stem()?.to_str()?.parse::<u64>().ok()?;
            (p.extension()? == "txt").then_some((n, p))
        })
        .collect();
    files.sort();
    if files.is_empty() {
        fail(format!("{}: no frames (dlist/<present>.txt; a run with --set debug.dlist=<present>[+frames] writes them)", dir.display()));
    }
    if let Some(n) = at {
        let Some(i) = files.iter().position(|f| f.0 == n) else {
            fail(format!("{}: no frame {n} (it has {})", dir.display(), files.iter().map(|f| f.0.to_string()).collect::<Vec<_>>().join(", ")))
        };
        files.drain(..i);
    }
    (files.into_iter().map(|f| f.1).collect(), at)
}

fn show(f: &Frame, depth: usize) {
    fn walk(f: &Frame, i: usize, level: usize, depth: usize, out: &mut String) {
        let n = &f.nodes[i];
        let _ = write!(out, "{}{}", "  ".repeat(level), n.head);
        if !matches!(n.kind, Kind::Action | Kind::State) {
            let _ = write!(out, " draws={} disp={} other={}", n.draws, n.disp, n.other);
            if n.skipped != 0 {
                let _ = write!(out, " not-run={}", n.skipped);
            }
            if n.first != usize::MAX {
                let _ = write!(out, " #{}-#{}", n.first, n.last);
            }
        }
        out.push('\n');
        if level < depth {
            for &k in &n.kids {
                walk(f, k, level + 1, depth, out);
            }
        }
    }
    let mut out = String::new();
    walk(f, 0, 0, depth, &mut out);
    print!("{out}");
}

/// <game>/<run>: the run's folder in the game's work folder
fn resolve(arg: &str) -> Option<PathBuf> {
    let (game, run) = arg.split_once('/')?;
    let root = games::root().ok()?;
    let dir = Layout::new(root, game).run_dir(run);
    dir.is_dir().then_some(dir)
}

/// The issuers' return addresses named: the lifted function each is in (labels.txt's name, or f_<address>) and the
/// offset, when the frame is in a run folder of a game's build (work/<game>/runs/<run>/dlist/)
fn namer(frame: &Path) -> Option<Names> {
    let abs = std::fs::canonicalize(frame).ok()?;
    let runs = abs.ancestors().find(|a| a.file_name().is_some_and(|n| n == "runs"))?;
    let work = runs.parent()?;
    let folder = work.file_name()?.to_str()?;
    let name = folder.trim_end_matches("-twin").trim_end_matches("-coverage");
    let root = games::root().ok()?;
    let game = Game::load(&root, name).ok()?;
    let exe = work.join("game").join(&game.exe);
    let funcs = crate::crash::guest_functions(&exe);
    if funcs.is_empty() {
        return None;
    }
    let labels = crate::crash::labels(&root.join("games").join(name).join("labels.txt"));
    let guest = Box::new(move |a: u64| match funcs.range(..=a).next_back() {
        Some((f, sym)) => {
            let n = labels.get(f).map(|l| l.0.clone()).unwrap_or_else(|| sym.clone());
            format!("{n}+{:#x}", a - f)
        }
        None => format!("{a:x}"),
    });
    Some(Names { guest, host: host_symbols(&exe) })
}

/// The executable's functions: address -> demangled name (nm), for the issuers' host frames
fn host_symbols(exe: &Path) -> BTreeMap<u64, String> {
    let Ok(out) = std::process::Command::new("nm").args(["--defined-only", "-C"]).arg(exe).output() else { return BTreeMap::new() };
    String::from_utf8_lossy(&out.stdout)
        .lines()
        .filter_map(|l| {
            let mut w = l.splitn(3, ' ');
            let (a, t, n) = (w.next()?, w.next()?, w.next()?);
            if !matches!(t, "t" | "T" | "W" | "w") || n.starts_with("f_") || n.contains(".f_") {
                return None;
            }
            // (the arguments of a C++ name dropped: shorter lines; an anonymous namespace kept as {anon})
            let n = n.replace("(anonymous namespace)", "{anon}");
            let n = match n.find('(') {
                Some(p) if !n.starts_with('(') => &n[..p],
                _ => &n[..],
            };
            Some((u64::from_str_radix(a, 16).ok()?, n.to_string()))
        })
        .collect()
}

pub fn command(argv: &[String]) {
    let Some(cmd) = argv.first() else { fail(HELP) };
    let mut pos: Vec<&String> = Vec::new();
    let mut opts: HashMap<String, String> = HashMap::new();
    let mut it = argv[1..].iter();
    while let Some(a) = it.next() {
        match a.as_str() {
            "--state" | "--skipped" => {
                opts.insert(a[2..].to_string(), String::new());
            }
            s if s.starts_with("--") => {
                let v = it.next().unwrap_or_else(|| fail(format!("{a} wants a value")));
                opts.insert(s[2..].to_string(), v.clone());
            }
            _ => pos.push(a),
        }
    }
    let num = |k: &str, d: usize| opts.get(k).map(|v| v.parse().unwrap_or_else(|_| fail(format!("--{k} N")))).unwrap_or(d);
    SHOW_STATE.with(|s| *s.borrow_mut() = opts.contains_key("state"));
    let load = |p: &Path| Frame::read(p, namer(p));
    match cmd.as_str() {
        "show" => {
            let [a] = pos[..] else { fail(HELP) };
            let (files, _) = frames_of(a);
            let f = load(&files[0]);
            println!("{}", f.path.display());
            show(&f, num("depth", 3));
        }
        "find" => {
            let [a] = pos[..] else { fail(HELP) };
            let (files, _) = frames_of(a);
            let f = load(&files[0]);
            let region: Option<Vec<f64>> = opts.get("region").map(|r| r.split(',').map(|v| v.parse().unwrap_or_else(|_| fail("--region x,y[,w,h]"))).collect());
            let max = num("max", 200);
            let (mut shown, mut total) = (0, 0);
            for a in &f.actions {
                let has = |k: &str, hay: &str| opts.get(k).is_none_or(|s| hay.contains(s.as_str()));
                if !has("op", &a.op) || !has("prog", &f.prog(a).0) || (opts.contains_key("skipped") && a.skip.is_none()) {
                    continue;
                }
                if opts.contains_key("tex") && !f.textures(a, true).iter().any(|(_, t)| has("tex", t)) {
                    continue;
                }
                if !has("issuer", &a.issuer.map(|i| f.issuer_text(i)).unwrap_or_default()) || !has("rt", &a.state.get("rt").map(|r| f.rt(r)).unwrap_or_default()) {
                    continue;
                }
                if let Some(r) = &region {
                    let (x0, y0) = (r[0], r.get(1).copied().unwrap_or(0.0));
                    let (x1, y1) = (x0 + r.get(2).copied().unwrap_or(1.0), y0 + r.get(3).copied().unwrap_or(1.0));
                    let Some(b) = f.region(a).filter(|_| DRAWS.contains(&a.op.as_str())) else { continue };
                    if b[0] >= x1 || b[2] <= x0 || b[1] >= y1 || b[3] <= y0 {
                        continue;
                    }
                }
                total += 1;
                if shown < max {
                    shown += 1;
                    println!("{}", f.line(a));
                }
            }
            println!("found {total} of {} commands in {}{}", f.actions.len(), f.path.display(), if total > shown { format!(" ({shown} shown: --max N)") } else { String::new() });
        }
        "diff" => {
            let (fa, fb) = match pos[..] {
                [a] => {
                    let (files, _) = frames_of(a);
                    if files.len() < 2 {
                        fail(format!("{a}: one frame only; name two"));
                    }
                    (files[0].clone(), files[1].clone())
                }
                [a, b] => (frames_of(a).0.swap_remove(0), frames_of(b).0.swap_remove(0)),
                _ => fail(HELP),
            };
            let ignore: Vec<String> = opts.get("ignore").map(|s| s.split(',').map(|p| format!("{p}:")).collect()).unwrap_or_default();
            diff(&load(&fa), &load(&fb), num("max", 40), &ignore);
        }
        _ => fail(HELP),
    }
}

/// The edits the alignment may take before it gives up: its trace is at most (MAX_EDITS + 1)^2 i32s (16.8 MB), its
/// time (a + b) * MAX_EDITS steps
const MAX_EDITS: i32 = 2048;

/// Myers' alignment of two sequences of keys (the shortest edit script): (index in a, index in b) of each pair kept, in
/// order; None when they differ in more than MAX_EDITS
fn myers(a: &[u64], b: &[u64]) -> Option<Vec<(usize, usize)>> {
    let (n, m) = (i32::try_from(a.len()).ok()?, i32::try_from(b.len()).ok()?);
    if (n - m).abs() > MAX_EDITS {
        return None;
    }
    let off = MAX_EDITS + 1;
    let at = |k: i32| (off + k) as usize;
    let mut v = vec![0i32; 2 * MAX_EDITS as usize + 3];
    // (row d at d * d: v before step d, k in -d .. d)
    let mut trace: Vec<i32> = Vec::new();
    let mut found = None;
    'steps: for d in 0..=MAX_EDITS {
        trace.extend((-d..=d).map(|k| v[at(k)]));
        for k in (-d..=d).step_by(2) {
            let mut x = if k == -d || (k != d && v[at(k - 1)] < v[at(k + 1)]) { v[at(k + 1)] } else { v[at(k - 1)] + 1 };
            let mut y = x - k;
            while x < n && y < m && a[x as usize] == b[y as usize] {
                x += 1;
                y += 1;
            }
            v[at(k)] = x;
            if x >= n && y >= m {
                found = Some(d);
                break 'steps;
            }
        }
    }
    let found = found?;
    // (back from the end: each step's start read from the v before it, the snake after it kept)
    let mut pairs = Vec::new();
    let (mut x, mut y) = (n, m);
    for d in (1..=found).rev() {
        let row = (d * d) as usize;
        let t = |k: i32| trace[row + (k + d) as usize];
        let k = x - y;
        let prev = if k == -d || (k != d && t(k - 1) < t(k + 1)) { k + 1 } else { k - 1 };
        let (px, py) = (t(prev), t(prev) - prev);
        while x > px && y > py {
            x -= 1;
            y -= 1;
            pairs.push((x as usize, y as usize));
        }
        if x == px {
            y -= 1;
        } else {
            x -= 1;
        }
    }
    while x > 0 && y > 0 {
        x -= 1;
        y -= 1;
        pairs.push((x as usize, y as usize));
    }
    pairs.reverse();
    Some(pairs)
}

fn hash(s: &str) -> u64 {
    use std::hash::{Hash, Hasher};
    let mut h = std::collections::hash_map::DefaultHasher::new();
    s.hash(&mut h);
    h.finish()
}

enum Edit {
    Del(usize),
    Ins(usize),
    Change(usize, usize, Vec<String>),
}

fn diff(fa: &Frame, fb: &Frame, max: usize, ignore: &[String]) {
    let ka: Vec<u64> = fa.actions.iter().map(|a| hash(&fa.key(a))).collect();
    let kb: Vec<u64> = fb.actions.iter().map(|a| hash(&fb.key(a))).collect();
    // (the same start and end aligned first: Myers on the middle)
    let pre = ka.iter().zip(&kb).take_while(|(x, y)| x == y).count();
    let suf = ka[pre..].iter().rev().zip(kb[pre..].iter().rev()).take_while(|(x, y)| x == y).count();
    let Some(mid) = myers(&ka[pre..ka.len() - suf], &kb[pre..kb.len() - suf]) else {
        // (too different to align: the first command that differs, and where)
        println!("diff A={} (present {}) B={} (present {})", fa.path.display(), fa.present, fb.path.display(), fb.present);
        println!("A {} commands, B {}: they differ in more than {MAX_EDITS} commands after their first {pre} alike; not aligned", fa.actions.len(), fb.actions.len());
        if let Some(a) = fa.actions.get(pre) {
            println!("first: A{}", fa.line(a));
            let rt = a.state.get("rt").map(|r| fa.rt(r)).unwrap_or_default();
            println!("first pass: p{} {rt} (ounce dlist show <frame> --depth 3: the passes, to diff a part with find)", a.pass);
        }
        if let Some(b) = fb.actions.get(pre) {
            println!("first: B{}", fb.line(b));
        }
        return;
    };
    let mut pairs: Vec<(usize, usize)> = (0..pre).map(|i| (i, i)).collect();
    pairs.extend(mid.into_iter().map(|(x, y)| (x + pre, y + pre)));
    pairs.extend((0..suf).map(|i| (ka.len() - suf + i, kb.len() - suf + i)));
    let mut edits = Vec::new();
    let (mut x, mut y) = (0, 0);
    // (a state difference is named at the first command it reaches, not again at each after it)
    let mut seen: HashMap<String, String> = HashMap::new();
    for &(px, py) in pairs.iter().chain(std::iter::once(&(ka.len(), kb.len()))) {
        while x < px {
            edits.push(Edit::Del(x));
            x += 1;
        }
        while y < py {
            edits.push(Edit::Ins(y));
            y += 1;
        }
        if px < ka.len() {
            let (da, db) = (fa.detail(&fa.actions[px], ignore), fb.detail(&fb.actions[py], ignore));
            let mut what = Vec::new();
            for k in da.keys().chain(db.keys().filter(|k| !da.contains_key(*k))) {
                let (va, vb) = (da.get(k), db.get(k));
                if va != vb {
                    let w = format!("{k} {}>{}", va.map_or("-", |s| s), vb.map_or("-", |s| s));
                    if k == "args" || seen.get(k.as_str()) != Some(&w) {
                        seen.insert(k.clone(), w.clone());
                        what.push(w);
                    }
                } else {
                    seen.remove(k.as_str());
                }
            }
            if !what.is_empty() {
                edits.push(Edit::Change(px, py, what));
            }
            x = px + 1;
            y = py + 1;
        }
    }
    let (dels, ins, chg) = edits.iter().fold((0, 0, 0), |c, e| match e {
        Edit::Del(_) => (c.0 + 1, c.1, c.2),
        Edit::Ins(_) => (c.0, c.1 + 1, c.2),
        Edit::Change(..) => (c.0, c.1, c.2 + 1),
    });
    println!("diff A={} (present {}) B={} (present {})", fa.path.display(), fa.present, fb.path.display(), fb.present);
    let not_run = |f: &Frame| match f.actions.iter().filter(|a| a.skip.is_some()).count() {
        0 => String::new(),
        n => format!(" ({n} not run)"),
    };
    println!("A {} commands{}, B {}{}: {dels} only in A (-), {ins} only in B (+), {chg} changed (~)", fa.actions.len(), not_run(fa), fb.actions.len(), not_run(fb));
    if edits.is_empty() {
        println!("same");
        return;
    }
    let line = |e: &Edit| match e {
        Edit::Del(i) => format!("- A{}", fa.line(&fa.actions[*i])),
        Edit::Ins(i) => format!("+ B{}", fb.line(&fb.actions[*i])),
        Edit::Change(i, j, w) => format!("~ A#{i} B{}: {}", fb.line(&fb.actions[*j]), w.join("; ")),
    };
    let issuer = |e: &Edit| match e {
        Edit::Del(i) => fa.actions[*i].issuer.map(|k| fa.issuer_text(k)),
        Edit::Ins(i) | Edit::Change(_, i, _) => fb.actions[*i].issuer.map(|k| fb.issuer_text(k)),
    }
    .unwrap_or_else(|| "?".into());
    println!("first: {}", line(&edits[0]));
    println!("first issuer: {}", issuer(&edits[0]));
    let mut by: BTreeMap<String, usize> = BTreeMap::new();
    for e in &edits {
        *by.entry(issuer(e)).or_default() += 1;
    }
    let mut by: Vec<(String, usize)> = by.into_iter().collect();
    by.sort_by(|a, b| b.1.cmp(&a.1));
    for (i, n) in by.iter().take(10) {
        println!("by issuer: {n} {i}");
    }
    for e in edits.iter().take(max) {
        println!("{}", line(e));
    }
    if edits.len() > max {
        println!("... {} more (--max N)", edits.len() - max);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn lcs(a: &[u64], b: &[u64]) -> usize {
        let mut t = vec![vec![0usize; b.len() + 1]; a.len() + 1];
        for i in 0..a.len() {
            for j in 0..b.len() {
                t[i + 1][j + 1] = if a[i] == b[j] { t[i][j] + 1 } else { t[i][j + 1].max(t[i + 1][j]) };
            }
        }
        t[a.len()][b.len()]
    }

    #[test]
    fn myers_is_a_longest_common_subsequence() {
        let mut seed = 12345u64;
        let mut next = || {
            seed ^= seed << 13;
            seed ^= seed >> 7;
            seed ^= seed << 17;
            seed
        };
        for _ in 0..300 {
            let (n, m, alphabet) = (next() % 40, next() % 40, 1 + next() % 5);
            let a: Vec<u64> = (0..n).map(|_| next() % alphabet).collect();
            let b: Vec<u64> = (0..m).map(|_| next() % alphabet).collect();
            let p = myers(&a, &b).unwrap();
            assert_eq!(p.len(), lcs(&a, &b), "{a:?} {b:?}");
            assert!(p.windows(2).all(|w| w[0].0 < w[1].0 && w[0].1 < w[1].1));
            assert!(p.iter().all(|&(x, y)| a[x] == b[y]));
        }
    }

    /// Two large, very different frames: given up, in bounded time (the trace is at most (MAX_EDITS + 1)^2 i32s)
    #[test]
    fn myers_gives_up_on_very_different_inputs() {
        let t = std::time::Instant::now();
        let a: Vec<u64> = (0..200_000).collect();
        let b: Vec<u64> = (1_000_000..1_200_000).collect();
        assert!(myers(&a, &b).is_none());
        let c: Vec<u64> = (0..300_000).collect();
        assert!(myers(&a, &c).is_none());
        assert!(t.elapsed().as_secs() < 10, "{:?}", t.elapsed());
    }

    /// The renderer's `!` lines: on the command before them, or on every command of the list they follow; found, counted
    /// up the tree and compared
    #[test]
    fn not_run_commands_are_read_and_compared() {
        let a = "dlist 1 present 1\ns 0 q1\nl 1 job lr=0 key=0\nrt 1 c0=- d=-\ndraw tris 0 3 i1 b0\n! variant being translated\ndraw tris 0 6 i1 b0\nl 2 job lr=0 key=0\n! not executed: not ended at the call\ndisp 1,1,1\ne\ne\n";
        let fa = Frame::parse(Path::new("a"), a, None);
        let skips: Vec<Option<&str>> = fa.actions.iter().map(|x| x.skip.as_deref()).collect();
        assert_eq!(skips, [Some("variant being translated"), None, Some("in a list not run: not executed: not ended at the call")]);
        assert_eq!(fa.nodes[0].skipped, 2);
        assert!(fa.line(&fa.actions[0]).contains("!not run: variant being translated"));
        let b = a.replace("! variant being translated\n", "");
        let fb = Frame::parse(Path::new("b"), &b, None);
        assert_eq!(fb.nodes[0].skipped, 1);
        let (da, db) = (fa.detail(&fa.actions[0], &[]), fb.detail(&fb.actions[0], &[]));
        assert_eq!(da.get("not-run").map(String::as_str), Some("variant being translated"));
        assert!(!db.contains_key("not-run"));
    }

    #[test]
    fn myers_aligns_large_similar_inputs() {
        let a: Vec<u64> = (0..100_000).collect();
        let mut b = a.clone();
        b.remove(50_000);
        b.insert(70_000, 7);
        b[90_000] = 9;
        let p = myers(&a, &b).unwrap();
        assert_eq!(p.len(), 100_000 - 2);
    }
}

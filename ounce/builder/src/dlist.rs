//! ounce dlist show|find|diff: the frames debug.dlist wrote (docs/dlist.md), read back as a tree (submission, command
//! list, pass, issuer, command), searched, and two of them aligned (Myers) to name the first command that differs.

use crate::dlist_bin::{self, Item, StageUse, TableRec};
#[path = "dlist_state.rs"]
mod dlist_state;
#[path = "dlist_syms.rs"]
mod dlist_syms;
#[path = "dlist_draw.rs"]
mod dlist_draw;
use dlist_state::{KeyMeta, Row, Staged, Table, View};
use crate::fail;
use ounce_core::games::{self, Game};
use ounce_core::layout::Layout;
use std::collections::{BTreeMap, HashMap, HashSet};
use std::fmt::Write as _;
use std::path::{Path, PathBuf};
use std::sync::Arc;

pub const HELP: &str = "ounce dlist <show|find|diff> ... (docs/dlist.md)
  <frame>: a frame file (dlist/<present>.txt), a run folder or its dlist/ (its first frame; <folder>@<present> names one),
           or <game>/<run> for work/<game>/runs/<run>
  show <frame> [--depth N] [--state]     the tree: 1 submissions, 2 command lists, 3 passes (render targets),
                                         4 issuers, 5 commands (default 3); --state: state commands too
  show <frame> <n> [--rows N] [--vertices N] [--matrix M[,M...]] [--position K]
                                         command #n whole: its state, the uniform blocks, pushed constants and storage
                                         buffers its stages read as numbers (32 rows of 16 bytes each; 0: all), and a
                                         draw's vertices by attribute (16; 0: all); --matrix <stage>:<slot>@<offset>[:3]:
                                         a matrix of a uniform block (its rows, 4 or 3), applied to attribute K (the
                                         first) in turn: the clip position and the pixel, as if the stage did no more
  find <frame> [--prog S] [--tex S] [--issuer S] [--rt S] [--op S] [--region x,y[,w,h]] [--skipped] [--max N]
                                         the commands that match all of them, one line each (S: a substring);
                                         --skipped: those the renderer did not run (`!not run: <why>`)
  diff <frame> [<frame>] [--max N] [--ignore ubo,pc,...] [--ordered] [--loose] [--leaked] [--rules] [--words]
       [--no-issuers]
                                         two frames aligned: the commands only in one (-, +) and those changed (~),
                                         the first named with its issuer; one folder alone: its first two frames;
                                         each frame's commands in a canonical order first (those that commute sorted
                                         by content); --ordered: as recorded; only the slots each program reads are
                                         compared, a uniform block by the bytes it reads (the words that differ named);
                                         state a command has from a list that is not its own or one it is in
                                         (whatever a worker recorded before) is not compared; --leaked: it is;
                                         --loose: opaque draws tested against depth commute too (equal depths
                                         on one pixel assumed absent);
                                         --no-issuers: commands align whoever issued them (a change that moves
                                         calls, or how the compiler inlines them, and nothing else);
                                         --ignore: state kinds not compared (ubo: the uniform blocks' bytes);
                                         a command one frame ran and the other did not is changed (not-run);
                                         --rules: the ignore rules explain the words they name (docs/dlist.md
                                         \"Ignore rules\"; the words each explained counted); --words: every run of
                                         differing words, not the first four
  diff --frames <run A> <run B> [...]    every frame of two runs paired (the pairing that matches the most frames'
                                         command counts: the environment cube's cycle), a line each and a total
  diff --pairs N <run A> <run B> [...]   the first N frames of two runs, frame k with frame k, each diffed whole
                                         after a line `pair k: <A's frame> <B's frame>` (ounce check's comparison)
  order <frame> [--at N] [--loose]       the canonical order's segments (commands, those that must keep their order);
                                         --at: command #N's accesses and what it must keep its order with, and why
  text <frame>                           the frame as text lines (one a record: docs/dlist.md \"The file\")";

/// An issuer: the game's or libs' code that recorded the commands after it
struct Issuer {
    libs: bool,
    labels: Vec<String>,
    frames: Vec<u64>,
    host: Vec<u64>,
}

/// Names for an issuer's addresses: the guest's (the lifted function and label) and the host's (the executable's symbols)
pub struct Names {
    guest: Box<dyn Fn(u64) -> String + Send + Sync>,
    host: HostNames,
}

/// The host's functions: from the executable's ELF symbol table, or nm's listing of another kind of file
enum HostNames {
    Elf(dlist_syms::Host),
    Nm(BTreeMap<u64, String>),
}

impl HostNames {
    /// The function the last address below this one is in
    fn below(&self, a: u64) -> Option<String> {
        match self {
            HostNames::Elf(h) => h.below(a),
            HostNames::Nm(m) => m.range(..a).next_back().map(|x| x.1.clone()),
        }
    }
}

/// The NVN procs', the renderer's and the capture's own frames: not who issued the command
fn plumbing(f: &str) -> bool {
    // (runtime/nvn_native.c's helpers (draw_idx, ...) and libs' nn::gfx, a thin layer over the procs, too: the function
    // past them names the issuer, where "draw_idx<nn::gfx::" named most of a frame's draws alike)
    const P: &[&str] = &[
        "hsd::", "vk::", "gpu_", "hr_nvn", "nvn", "Nvn", "call_", "dlist", "renderer_", "rx_", "backtrace", "hos_", "{anon}::call", "std::", "__", "draw_idx",
        "draw_indirect", "draw_mesh", "push_const", "bind_bufs_deferred", "clear_tex", "watch_", "nn::gfx::",
    ];
    P.iter().any(|p| f.starts_with(p))
}

/// Host functions renamed since stored captures were made: (the old name's prefix, the new one's). An issuer's alignment
/// key takes the new name, so that a command the same code issues under its old name aligns with it; the issuer's text
/// keeps the name its build gave it. A row stays while a stored capture (ounce check's references) has the old name
const ISSUER_ALIASES: &[(&str, &str)] = &[
    // (LightExposure was the scene's SceneShadingAnalyzer under another name: its passes AddCube, SumA, SumB and SumC)
    ("gsys::LightExposure::", "gsys::SceneShadingAnalyzer::"),
    // (the boundary's code moved to guest: the frame of a patch's entry)
    ("hrhost::Issued", "guest::Issued"),
    // (Draw called it, and takes its place)
    ("gsys::SmaaRenderer::DrawCompute", "gsys::SmaaRenderer::Draw"),
];

/// A host function's name as an issuer's key has it: its current name when ISSUER_ALIASES renames it
fn issuer_alias(f: &str) -> String {
    ISSUER_ALIASES.iter().find_map(|(old, new)| f.strip_prefix(old).map(|rest| format!("{new}{rest}"))).unwrap_or_else(|| f.to_string())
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
    /// (a row of the frame's table: each key's value)
    state: Arc<[u32]>,
    /// The bytes of the state's uniform blocks and pushed constants (by state key), as the submission left them
    bytes: Arc<[u32]>,
    /// The list (path) that set each state key last: one not this command's list or a list it is in is state left by
    /// whatever list ran before it, not compared (a worker's job list follows whichever the worker recorded last)
    owner: Arc<[u32]>,
    /// Its segment: commands between two barriers, clears, render-target changes, events or submissions (the
    /// canonical order sorts within one)
    seg: usize,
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
    version: u32,
    /// The memory the commands read besides the uniform blocks, by address
    memory: Vec<dlist_bin::Memory>,
    /// The guest memory's host ranges in the run (the file's `mem` line: base and size each)
    mem: Vec<(u64, u64)>,
    issuers: HashMap<u32, Issuer>,
    objs: HashMap<u64, String>,
    texs: HashMap<u32, String>,
    progs: HashMap<u64, String>,
    /// What each program's stages read (the file's `pu` lines; None: not known when written)
    uses: HashMap<u64, Option<Vec<StageUse>>>,
    actions: Vec<Action>,
    nodes: Vec<Node>,
    names: Option<Arc<Names>>,
    /// The state's keys, values, list paths and bytes
    table: Table,
    /// (each command's detail, for the ignored kinds it was worked out for)
    details: std::cell::RefCell<(Vec<String>, Vec<Option<Arc<BTreeMap<String, String>>>>)>,
    /// (the canonical order, for the ignored kinds and --loose it was worked out for)
    orders: std::cell::RefCell<Option<(Vec<String>, bool, Vec<usize>)>>,
}

/// What a command's program reads: its stages' interfaces (the file's `pu` lines) and its stage bits
struct Reads<'a> {
    uses: Option<&'a [StageUse]>,
    stages: u32,
}

const ACTIONS: &[&str] = &["draw", "drawx", "drawind", "mesh", "disp", "dispind", "clr", "clrds", "clrt", "clrb", "cpbb", "cpbt", "cptb", "cptt", "uub"];
const DRAWS: &[&str] = &["draw", "drawx", "drawind", "mesh"];

fn is_hexish(s: &str) -> bool {
    s.len() >= 7 && s.bytes().all(|b| b.is_ascii_hexdigit())
}

impl Frame {
    pub fn read(path: &Path, names: Option<Arc<Names>>) -> Frame {
        let mut c = read_capture(path);
        let memory = std::mem::take(&mut c.memory);
        Frame { memory, ..Frame::of(path, &c, names) }
    }

    #[cfg(test)]
    pub fn parse(path: &Path, text: &str, names: Option<Arc<Names>>) -> Frame {
        Frame::of(path, &dlist_bin::Capture::parse(text), names)
    }

    /// The frame a capture holds: its tables, then its stream as the tree and the commands with their state
    fn of(path: &Path, c: &dlist_bin::Capture, names: Option<Arc<Names>>) -> Frame {
        let mut f = Frame {
            path: path.to_path_buf(),
            present: c.present,
            version: c.version,
            memory: Vec::new(),
            mem: c.mem.clone().unwrap_or_default(),
            issuers: HashMap::new(),
            objs: HashMap::new(),
            texs: HashMap::new(),
            progs: HashMap::new(),
            uses: HashMap::new(),
            actions: Vec::new(),
            nodes: Vec::new(),
            names,
            table: Table::new(),
            details: Default::default(),
            orders: Default::default(),
        };
        for t in &c.tables {
            match t {
                TableRec::Issuer { id, libs, labels, frames, host } => {
                    f.issuers.insert(*id, Issuer { libs: *libs, labels: labels.clone(), frames: frames.clone(), host: host.clone() });
                }
                TableRec::Obj { serial, words } => {
                    let w: Vec<&str> = words.iter().map(String::as_str).filter(|w| !w.starts_with("gpu=") && !w.starts_with('L') && *w != "s0" && *w != "s1").collect();
                    f.objs.insert(*serial, w.join(":"));
                }
                TableRec::PoolTex { id, brief } => {
                    f.texs.insert(*id, brief.clone());
                }
                TableRec::Prog { serial, key, known, stages } => {
                    f.progs.insert(*serial, key.clone());
                    // (a program whose interface the file does not give has none: pu ?; one with no stage line, none either)
                    if !known || !stages.is_empty() {
                        let e = f.uses.entry(*serial).or_insert_with(|| Some(Vec::new()));
                        match (known, e.as_mut()) {
                            (true, Some(v)) => v.extend(stages.iter().cloned()),
                            _ => *e = None,
                        }
                    }
                }
            }
        }
        f.build(&c.items);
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

    fn build(&mut self, items: &[Item]) {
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
        // (kept as they change, and shared by the commands while they do not: a copy made at a command after a change)
        let (mut state, mut bytes, mut owner) = (Row::default(), Row::default(), Row::default());
        let (mut seg, mut seg_rt) = (0usize, String::new());
        // (what a `!` line is about: the action, or the list or packet, of the line before it)
        enum Prev {
            None,
            Action(usize, usize),
            Open,
        }
        let mut prev = Prev::None;
        for it in items {
            let (op, rest) = (&*it.op, it.rest());
            let was = std::mem::replace(&mut prev, Prev::None);
            // (the segments: a barrier, an event, a submission or a clear ends one; render targets
            // that are other objects than before too)
            match op {
                "bar" | "sig" | "wait" | "s" => seg += 1,
                "clr" | "clrds" | "clrt" | "clrb" => seg += 1,
                "rt" if rest != seg_rt => {
                    seg += 1;
                    seg_rt = rest.to_string();
                }
                _ => {}
            }
            let lb = it.bytes.as_slice();
            match op {
                "ubo" | "pc" if !lb.is_empty() => {
                    let w: Vec<&str> = rest.split(' ').collect();
                    if w.len() >= 2 {
                        let (k, b) = (self.table.key(&format!("{op}:{}:{}", w[0], w[1])), self.table.blob(lb[0].clone()));
                        bytes.set(k, b);
                    }
                }
                "dubo" => {
                    let w: Vec<&str> = rest.split(' ').collect();
                    let first: usize = w.get(1).and_then(|s| s.parse().ok()).unwrap_or(0);
                    for (k, b) in lb.iter().enumerate() {
                        let (k, b) = (self.table.key(&format!("ubo:{}:{}", w[0], first + k)), self.table.blob(b.clone()));
                        bytes.set(k, b);
                    }
                }
                _ => {}
            }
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
                _ => {
                    let Some(lv) = stack.last_mut() else { continue };
                    let action = ACTIONS.contains(&op);
                    if op == "rt" {
                        pass += 1;
                        let (k, v) = (self.table.key("rt"), self.table.val(rest));
                        state.set(k, v);
                    } else if !action {
                        // (the list that set each key whose value changed is its owner now)
                        let mut t = Tracked { table: &mut self.table, row: &mut state, before: Vec::new() };
                        note_state(&mut t, op, rest);
                        let mut path = None;
                        for (k, was) in t.before {
                            let now = state.get(k);
                            if now != 0 && now != was {
                                let p = *path.get_or_insert_with(|| self.table.list(&lv.path));
                                owner.set(k, p);
                            }
                        }
                    }
                    if !action && op != "rt" && !SHOW_STATE.with(|s| *s.borrow()) {
                        continue;
                    }
                    // (the pass and issuer groups this command falls in, made when they change)
                    let node_of_level = lv.node;
                    if op == "rt" || lv.pass_node.map(|x| x.1) != Some(pass) {
                        let rt = self.table.id("rt").map(|k| state.get(k)).filter(|v| *v != 0);
                        let head = format!("p{pass} {}", rt.map(|v| self.rt(self.table.value(v))).unwrap_or_else(|| "rt?".into()));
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
                        let a = Action {
                            n,
                            op: op.to_string(),
                            args: rest.to_string(),
                            sub,
                            list: lv.path.clone(),
                            pass,
                            issuer: lv.issuer,
                            state: state.shared(),
                            bytes: bytes.shared(),
                            owner: owner.shared(),
                            seg,
                            skip,
                        };
                        if op.starts_with("clr") {
                            seg += 1;
                        }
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
            let Some(f) = n.host.below(a.saturating_sub(1).max(1)) else { continue };
            if plumbing(&f) || out.last() == Some(&f) {
                continue;
            }
            out.push(f);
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
        if NO_ISSUERS.with(|n| n.get()) {
            return "-".into();
        }
        match id.and_then(|i| self.issuers.get(&i)) {
            // (the guest's frames outside the labels and the host's functions differ with the worker thread that ran it; the
            // labels with the code that called the host's functions: a boundary entry the game crosses in one build is
            // a call within libs in a build where its caller is libs' too (the frame loop's: every command of its thread))
            Some(i) => {
                let fns = self.host_fns(i);
                match (fns.is_empty(), i.labels.is_empty()) {
                    (true, true) => format!("{}:{:x?}", i.libs, i.frames.first()),
                    (true, false) => format!("{}:{}:", i.libs, i.labels.join("<")),
                    (false, _) => format!("{}::{}", i.libs, fns.iter().map(|f| issuer_alias(f)).collect::<Vec<_>>().join("<")),
                }
            }
            None => "-".into(),
        }
    }

    /// A command's state
    fn st<'a>(&'a self, a: &'a Action) -> View<'a> {
        self.table.view(&a.state)
    }

    /// The bytes of a uniform block or push of a command's state
    fn bytes_of(&self, a: &Action, key: &str) -> Option<&Arc<[u8]>> {
        match a.bytes.get(self.table.id(key)? as usize).copied().unwrap_or(0) {
            0 => None,
            b => Some(self.table.bytes(b)),
        }
    }

    fn prog(&self, a: &Action) -> (String, u32) {
        let Some(p) = self.st(a).get("prog") else { return ("-".into(), 0) };
        let (serial, stages) = p.split_once(' ').unwrap_or((p, "0"));
        let stages = u32::from_str_radix(stages.trim_start_matches("0x"), 16).unwrap_or(0);
        let serial: u64 = serial.parse().unwrap_or(0);
        (self.progs.get(&serial).cloned().unwrap_or_else(|| format!("serial{serial}")), stages)
    }

    /// What the bound program's stages read, when the file says
    fn uses_of(&self, a: &Action) -> Option<&Vec<StageUse>> {
        let p = self.st(a).get("prog")?;
        let serial: u64 = p.split(' ').next()?.parse().ok()?;
        self.uses.get(&serial)?.as_ref()
    }

    /// What a command's program reads, looked up once for the state keys asked about (stage_used)
    fn reads(&self, a: &Action) -> Reads<'_> {
        let stages = self.st(a).get("prog").map_or(0, |p| {
            let (_, stages) = p.split_once(' ').unwrap_or((p, "0"));
            u32::from_str_radix(stages.trim_start_matches("0x"), 16).unwrap_or(0)
        });
        Reads { uses: self.uses_of(a).map(Vec::as_slice), stages }
    }

    /// Whether a state key of a stage ("tex:<stage>:<slot>", "ubo:...", "pc:<stage>:<offset>") is one the program reads:
    /// by its interface where the file has it, else any slot of a stage it has
    fn stage_used(r: &Reads, key: &KeyMeta) -> bool {
        let Some((kind, stage)) = key.staged else { return true };
        let slot = key.slot;
        if let Some(uses) = r.uses {
            let Some(u) = uses.iter().find(|u| u.stage == stage as i32) else { return false };
            let bit = |m: &[u32]| slot < 32 * m.len() && m[slot / 32] >> (slot % 32) & 1 != 0;
            return match kind {
                Staged::Tex => u.tex_any || bit(&u.tex),
                Staged::Smp => u.tex_any || bit(&u.samp),
                Staged::Img => u.img_any || bit(&[u.img]),
                Staged::Ubo => slot < 16 && u.ubo >> slot & 1 != 0,
                Staged::Ssbo => slot < 16 && u.ssbo >> slot & 1 != 0,
                Staged::Pc => (slot as u32) < u.push_used,
            };
        }
        // (NVN's stage bits: vertex 1, fragment 2, geometry 4, tessellation 8 and 16, compute 32)
        r.stages == 0 || r.stages & (1 << stage) != 0
    }

    /// Whether a vertex input key ("va:<attribute>", "vs:<stream>", "vb:<stream>") is one the draw reads: none for a mesh
    /// draw; the attributes its vertex stage loads and their streams, where the file says
    fn vertex_input_used(&self, a: &Action, key: &KeyMeta) -> bool {
        let Some((kind, i)) = key.vertex else { return true };
        if a.op == "mesh" {
            return false;
        }
        let Some(attrs) = self.uses_of(a).and_then(|v| v.iter().find(|u| u.stage == 0)).map(|u| u.attrs) else { return true };
        let Some(i) = i else { return true };
        if kind == b'a' {
            return i < 16 && attrs >> i & 1 != 0;
        }
        // (a stream: one a loaded attribute reads, "va:<k>" = "<format>:<offset>:<stream>")
        (0..16).filter(|k| attrs >> k & 1 != 0).any(|k| self.st(a).get(&format!("va:{k}")).and_then(|v| v.rsplit(':').next()).and_then(|s| s.parse::<u32>().ok()) == Some(i))
    }

    /// The bytes of a uniform block or pushed constants the program reads (the state key's), and where they start in the
    /// block (a push's offset)
    fn used_bytes(&self, a: &Action, key: &str) -> Option<(Arc<[u8]>, std::ops::Range<usize>, usize)> {
        let b = self.bytes_of(a, key)?.clone();
        let mut w = key.split(':');
        let (kind, stage, slot) = (w.next()?, w.next()?.parse::<i32>().ok()?, w.next()?.parse::<usize>().ok()?);
        let u = self.uses_of(a).and_then(|v| v.iter().find(|u| u.stage == stage));
        let n = b.len();
        match kind {
            "ubo" => {
                let used = u.map_or(0, |u| u.ubo_used[slot.min(15)] as usize);
                Some((b, 0..if used == 0 { n } else { used.min(n) }, 0))
            }
            _ => {
                let end = u.map_or(n, |u| (u.push_used as usize).saturating_sub(slot).min(n));
                Some((b, 0..end, slot))
            }
        }
    }

    /// The textures bound for the program's stages: "<stage>:<slot>=<name>"
    fn textures(&self, a: &Action, full: bool) -> Vec<(String, String)> {
        let reads = self.reads(a);
        self.st(a)
            .prefixed("tex:")
            .filter_map(|(id, k, v)| {
                let r = k.strip_prefix("tex:")?;
                if !Self::stage_used(&reads, self.table.meta(id)) {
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
                if let Some(r) = self.st(a).get("rt") {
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
        let draw = DRAWS.contains(&a.op.as_str());
        let prim = if draw { a.args.split(' ').next().unwrap_or("") } else { "" };
        // (a program for the work that runs one, render targets for what draws or clears them)
        let prog = if draw || a.op.starts_with("disp") { self.prog(a).0 } else { String::new() };
        let rt = if draw || a.op == "clr" || a.op == "clrds" { self.st(a).get("rt").map(|r| self.rt(r)).unwrap_or_default() } else { String::new() };
        format!("{} {prim} | {prog} | {rt} | {}", a.op, self.issuer_key(a.issuer))
    }

    /// What is compared once aligned: its arguments and state, addresses left out
    /// A texture or image handle ("<id>/<sampler>", "~" deferred) by the texture's description
    fn handle(&self, v: &str) -> String {
        match v.trim_start_matches('~').split('/').next().and_then(|i| i.parse::<u32>().ok()) {
            Some(0) | None => v.to_string(),
            Some(id) => self.texs.get(&id).cloned().unwrap_or_else(|| format!("id{id}")),
        }
    }

    /// What is compared of a command once aligned (detail_of), worked out once a command for one set of ignored kinds
    fn detail(&self, a: &Action, ignore: &[String]) -> Arc<BTreeMap<String, String>> {
        let mut memo = self.details.borrow_mut();
        if memo.0 != ignore || memo.1.len() != self.actions.len() {
            *memo = (ignore.to_vec(), vec![None; self.actions.len()]);
        }
        if let Some(d) = &memo.1[a.n] {
            return Arc::clone(d);
        }
        let d = Arc::new(self.detail_of(a, ignore));
        memo.1[a.n] = Some(Arc::clone(&d));
        d
    }

    fn detail_of(&self, a: &Action, ignore: &[String]) -> BTreeMap<String, String> {
        let mut d = BTreeMap::new();
        let reads = self.reads(a);
        d.insert("args".to_string(), self.normal_args(&a.args));
        if let Some(s) = &a.skip {
            d.insert("not-run".to_string(), s.clone());
        }
        let tex: HashMap<String, String> = self.textures(a, true).into_iter().collect();
        let (draw, disp) = (DRAWS.contains(&a.op.as_str()), a.op.starts_with("disp"));
        for (id, k, v) in self.st(a).iter() {
            let meta = self.table.meta(id);
            if k == "prog" || k == "rt" || !Self::stage_used(&reads, meta) || ignore.iter().any(|p| k.starts_with(p.as_str())) {
                continue;
            }
            // (what each command uses of the state: a draw all of it, a dispatch its stage's bindings, a clear the
            // scissor; a copy none)
            if !draw && !(disp && meta.binding) && !(a.op.starts_with("clr") && k == "sc") {
                continue;
            }
            if draw && !self.vertex_input_used(a, meta) {
                continue;
            }
            // (state left by another list: kept as "~<key>", so the pair leaves it out when either side has it so)
            let owner = match a.owner.get(id as usize).copied().unwrap_or(0) {
                0 => None,
                o => Some(self.table.list_path(o)),
            };
            let leaked = !LEAKED.with(|l| l.get()) && !owner.is_some_and(|o| a.list == o || a.list.starts_with(&format!("{o}>")));
            let k = &if leaked { format!("~{k}") } else { k.to_string() };
            let k0 = k.trim_start_matches('~');
            if k0.starts_with("img:") {
                d.insert(k.clone(), self.handle(v));
                continue;
            }
            if let Some(r) = k0.strip_prefix("tex:") {
                if let Some(t) = tex.get(r) {
                    d.insert(k.clone(), t.clone());
                }
                continue;
            }
            if let Some((b, r, _)) = self.used_bytes(a, k0) {
                // (the bytes it reads: "+<size> #<hash>", or "<size> #<hash>" pushed)
                let size = v.split(['+', '#', ' ']).nth(if k0.starts_with("ubo") { 1 } else { 0 }).unwrap_or("");
                let pre = if k0.starts_with("ubo") { "+" } else { "" };
                // (a word a renaming rule names is left out of the hash: compare checks it is renamed consistently)
                let mut m = b[r.clone()].to_vec();
                for (_, off) in rename_sites(k0, b.len()).into_iter().filter(|&(_, off)| r.contains(&off) && off + 4 <= r.end) {
                    m[off - r.start..off - r.start + 4].fill(0);
                }
                let hashed = dlist_bin::fnv(&m);
                d.insert(k.clone(), format!("{pre}{size} #{hashed:08x}"));
                continue;
            }
            d.insert(k.clone(), self.normal_args(v));
        }
        d
    }

    /// The draw's screen rectangle: its first viewport within the scissor
    fn region(&self, a: &Action) -> Option<[f64; 4]> {
        let vp = self.st(a).get("vp")?;
        let r: Vec<f64> = vp.split(' ').nth(1)?.split(',').filter_map(|v| v.parse().ok()).collect();
        if r.len() < 4 {
            return None;
        }
        let (mut x0, mut y0, mut x1, mut y1) = (r[0], r[1], r[0] + r[2], r[1] + r[3]);
        if let Some(sc) = self.st(a).get("sc") {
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
    /// --no-issuers: commands align whoever issued them
    static NO_ISSUERS: std::cell::Cell<bool> = const { std::cell::Cell::new(false) };
}

/// The command's switches, which each thread that reads or orders a frame takes as its own (thread-locals)
#[derive(Clone, Copy)]
struct Flags {
    state: bool,
    loose: bool,
    leaked: bool,
    rules: bool,
    words: bool,
    no_issuers: bool,
}

impl Flags {
    fn get() -> Flags {
        Flags {
            state: SHOW_STATE.with(|s| *s.borrow()),
            loose: LOOSE.with(|l| l.get()),
            leaked: LEAKED.with(|l| l.get()),
            rules: RULES_ON.with(|r| r.get()),
            words: ALL_WORDS.with(|a| a.get()),
            no_issuers: NO_ISSUERS.with(|n| n.get()),
        }
    }

    fn set(self) {
        SHOW_STATE.with(|s| *s.borrow_mut() = self.state);
        LOOSE.with(|l| l.set(self.loose));
        LEAKED.with(|l| l.set(self.leaked));
        RULES_ON.with(|r| r.set(self.rules));
        ALL_WORDS.with(|a| a.set(self.words));
        NO_ISSUERS.with(|n| n.set(self.no_issuers));
    }
}

/// Frames read (with the names given, or their run's), and put in canonical order, on as many threads as the PC has
fn loaded(frames: &[(PathBuf, Option<Option<Arc<Names>>>)], ignore: &[String], canonical: bool) -> Vec<Frame> {
    let flags = Flags::get();
    let threads = std::thread::available_parallelism().map_or(1, |n| n.get()).clamp(1, frames.len().max(1));
    let per = frames.len().div_ceil(threads).max(1);
    std::thread::scope(|s| {
        let work: Vec<_> = frames
            .chunks(per)
            .map(|part| {
                s.spawn(move || {
                    flags.set();
                    part.iter()
                        .map(|(p, names)| {
                            // (the run's names, when not given, read beside the frame)
                            let f = match names {
                                Some(n) => Frame::read(p, n.clone()),
                                None => std::thread::scope(|s| {
                                    let n = s.spawn(|| namer(p).map(Arc::new));
                                    let c = read_capture(p);
                                    Frame::of(p, &c, n.join().unwrap_or_else(|_| fail("dlist: a thread naming issuers failed")))
                                }),
                            };
                            if canonical {
                                f.order(ignore);
                            }
                            f
                        })
                        .collect::<Vec<_>>()
                })
            })
            .collect();
        work.into_iter().flat_map(|w| w.join().unwrap_or_else(|_| fail("dlist: a thread reading frames failed"))).collect()
    })
}

/// What note_state writes to: the state row, and the value each key it touched had before (to name the keys that
/// changed)
struct Tracked<'a> {
    table: &'a mut Table,
    row: &'a mut Row,
    before: Vec<(u32, u32)>,
}

impl Tracked<'_> {
    fn touch(&mut self, k: u32) {
        if !self.before.iter().any(|x| x.0 == k) {
            self.before.push((k, self.row.get(k)));
        }
    }

    fn insert(&mut self, k: String, v: String) {
        let (k, v) = (self.table.key(&k), self.table.val(&v));
        self.touch(k);
        self.row.set(k, v);
    }

    fn remove(&mut self, k: &str) {
        if let Some(k) = self.table.id(k).filter(|&k| self.row.get(k) != 0) {
            self.touch(k);
            self.row.set(k, 0);
        }
    }

    fn remove_prefix(&mut self, pre: &str) {
        let keys: Vec<u32> = self.row.present().filter(|&k| self.table.name(k).starts_with(pre)).collect();
        for k in keys {
            self.touch(k);
            self.row.set(k, 0);
        }
    }
}

/// The state a command sets, as keys the draws carry
fn note_state(state: &mut Tracked, op: &str, rest: &str) {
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
            // (attributes and streams are bound as a whole: those past the bind are off)
            if op != "vb" {
                state.remove_prefix(&format!("{op}:"));
            }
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
        // (a render condition holds for the draws until rendering is enabled again. A list begins enabled, so that is no
        // state: else the draw after the first condition had it and the one before had not, whichever two they were)
        "ren" => {
            state.remove("cond");
            state.remove("ren");
            if rest != "1" {
                state.insert(op.to_string(), rest.to_string());
            }
        }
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
            matches!(p.extension()?.to_str()?, "bin" | "txt").then_some((n, p))
        })
        .collect();
    // (a frame written both ways: its binary file)
    files.sort_by(|a, b| a.0.cmp(&b.0).then_with(|| (a.1.extension() != Some("bin".as_ref())).cmp(&(b.1.extension() != Some("bin".as_ref())))));
    files.dedup_by_key(|f| f.0);
    if files.is_empty() {
        fail(format!("{}: no frames (dlist/<present>.bin; a run with --set debug.dlist=<present>[+frames] writes them)", dir.display()));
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

/// A frame file read: a binary frame (dlist_bin), or one written as text
fn read_capture(path: &Path) -> dlist_bin::Capture {
    let b = std::fs::read(path).unwrap_or_else(|e| fail(format!("{}: {e}", path.display())));
    if b.starts_with(b"HSDLIST") {
        return dlist_bin::read(&b).unwrap_or_else(|e| fail(format!("{}: {e}", path.display())));
    }
    dlist_bin::Capture::parse(&String::from_utf8_lossy(&b))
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
    let syms = dlist_syms::Syms::read(&exe);
    // (the function at or below a guest address, and its symbol)
    let at: Box<dyn Fn(u64) -> Option<(u64, String)> + Send + Sync> = match &syms {
        Some(s) => {
            let funcs = s.guest_functions();
            if funcs.is_empty() {
                return None;
            }
            Box::new(move |a| funcs.at(a))
        }
        None => {
            let funcs = crate::crash::guest_functions(&exe);
            if funcs.is_empty() {
                return None;
            }
            Box::new(move |a| funcs.range(..=a).next_back().map(|(f, s)| (*f, s.clone())))
        }
    };
    let labels = crate::crash::labels(&root.join("games").join(name).join("labels.txt"));
    let guest = Box::new(move |a: u64| match at(a) {
        Some((f, sym)) => {
            let n = labels.get(&f).map(|l| l.0.clone()).unwrap_or(sym);
            format!("{n}+{:#x}", a - f)
        }
        None => format!("{a:x}"),
    });
    let host = match syms {
        Some(s) => HostNames::Elf(s.host()),
        None => HostNames::Nm(host_symbols_nm(&exe)),
    };
    Some(Names { guest, host })
}

/// The executable's functions: address -> demangled name (nm), for the issuers' host frames of a file that is not ELF
fn host_symbols_nm(exe: &Path) -> BTreeMap<u64, String> {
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
            "--state" | "--skipped" | "--ordered" | "--loose" | "--leaked" | "--frames" | "--rules" | "--words" | "--no-issuers" => {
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
    let has = |k: &str| opts.contains_key(k);
    Flags { state: has("state"), loose: has("loose"), leaked: has("leaked"), rules: has("rules"), words: has("words"), no_issuers: has("no-issuers") }.set();
    let load = |p: &Path| Frame::read(p, namer(p).map(Arc::new));
    match cmd.as_str() {
        "show" => {
            let (a, n) = match pos[..] {
                [a] => (a, None),
                [a, n] => (a, Some(n.trim_start_matches('#').parse::<usize>().unwrap_or_else(|_| fail("show <frame> <n>: a command's number")))),
                _ => fail(HELP),
            };
            let (files, _) = frames_of(a);
            let f = load(&files[0]);
            println!("{}", f.path.display());
            if let Some(n) = n {
                let matrices = opts.get("matrix").map_or(Vec::new(), |v| {
                    v.split(',').map(|m| dlist_draw::MatrixAt::parse(m).unwrap_or_else(|| fail("--matrix <stage>:<slot>@<offset>[:3][,...]"))).collect()
                });
                let want = dlist_draw::Want { rows: num("rows", 32), vertices: num("vertices", 16), matrices, position: opts.contains_key("position").then(|| num("position", 0)) };
                print!("{}", f.whole(n, &want).unwrap_or_else(|e| fail(e)));
                return;
            }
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
                if !has("issuer", &a.issuer.map(|i| f.issuer_text(i)).unwrap_or_default()) || !has("rt", &f.st(a).get("rt").map(|r| f.rt(r)).unwrap_or_default()) {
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
            let canonical = !opts.contains_key("ordered");
            let ignore: Vec<String> = opts.get("ignore").map(|s| s.split(',').map(|p| format!("{p}:")).collect()).unwrap_or_default();
            if let Some(n) = opts.get("pairs") {
                let n: usize = n.parse().unwrap_or_else(|_| fail("diff --pairs N <run A> <run B>"));
                let [a, b] = pos[..] else { fail("diff --pairs N <run A> <run B>") };
                let (na, nb) = (frames_of(a).0, frames_of(b).0);
                if na.len().min(nb.len()) < n {
                    fail(format!("diff --pairs {n}: {} and {} frames", na.len(), nb.len()));
                }
                // (all frames read, named and put in order at once, on threads)
                let list: Vec<(PathBuf, Option<Option<Arc<Names>>>)> = na.iter().zip(&nb).take(n).flat_map(|(x, y)| [(x.clone(), None), (y.clone(), None)]).collect();
                let frames = loaded(&list, &ignore, canonical);
                for (k, p) in frames.chunks(2).enumerate() {
                    println!("pair {k}: {} {}", p[0].path.display(), p[1].path.display());
                    diff(&p[0], &p[1], num("max", 40), &ignore, canonical);
                }
                return;
            }
            if opts.contains_key("frames") {
                let [a, b] = pos[..] else { fail("diff --frames <run A> <run B>") };
                let (na, nb) = (frames_of(a).0, frames_of(b).0);
                diff_frames(&na, &nb, &ignore, !opts.contains_key("ordered"));
                return;
            }
            // (the two frames read, named and put in order at once)
            let [a, b] = loaded(&[(fa, None), (fb, None)], &ignore, canonical).try_into().unwrap_or_else(|_| unreachable!());
            diff(&a, &b, num("max", 40), &ignore, canonical);
        }
        "order" => {
            let [a] = pos[..] else { fail(HELP) };
            let (files, _) = frames_of(a);
            order_report(&load(&files[0]), opts.get("at").map(|v| v.trim_start_matches('#').parse().unwrap_or_else(|_| fail("--at N"))));
        }
        "text" => {
            let [a] = pos[..] else { fail(HELP) };
            let (files, _) = frames_of(a);
            print!("{}", read_capture(&files[0]).text());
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

fn diff(fa: &Frame, fb: &Frame, max: usize, ignore: &[String], canonical: bool) {
    RENAMED.with(|m| m.borrow_mut().clear());
    FRAME_SHIFTS.with(|m| m.borrow_mut().clear());
    // (the commands in the order compared: canonical, or as recorded)
    let (oa, ob) = if canonical { (fa.order(ignore), fb.order(ignore)) } else { ((0..fa.actions.len()).collect(), (0..fb.actions.len()).collect()) };
    let (va, vb): (Vec<&Action>, Vec<&Action>) = (oa.iter().map(|&i| &fa.actions[i]).collect(), ob.iter().map(|&i| &fb.actions[i]).collect());
    let ka: Vec<u64> = va.iter().map(|a| hash(&fa.key(a))).collect();
    let kb: Vec<u64> = vb.iter().map(|a| hash(&fb.key(a))).collect();
    // (the same start and end aligned first: Myers on the middle)
    let pre = ka.iter().zip(&kb).take_while(|(x, y)| x == y).count();
    let suf = ka[pre..].iter().rev().zip(kb[pre..].iter().rev()).take_while(|(x, y)| x == y).count();
    let Some(mid) = myers(&ka[pre..ka.len() - suf], &kb[pre..kb.len() - suf]) else {
        // (too different to align: the first command that differs, and where)
        println!("diff A={} (present {}) B={} (present {})", fa.path.display(), fa.present, fb.path.display(), fb.present);
        println!("A {} commands, B {}: they differ in more than {MAX_EDITS} commands after their first {pre} alike; not aligned", fa.actions.len(), fb.actions.len());
        if let Some(a) = va.get(pre) {
            println!("first: A{}", fa.line(a));
            let rt = fa.st(a).get("rt").map(|r| fa.rt(r)).unwrap_or_default();
            println!("first pass: p{} {rt} (ounce dlist show <frame> --depth 3: the passes, to diff a part with find)", a.pass);
        }
        if let Some(b) = vb.get(pre) {
            println!("first: B{}", fb.line(b));
        }
        return;
    };
    let mut pairs: Vec<(usize, usize)> = (0..pre).map(|i| (i, i)).collect();
    pairs.extend(mid.into_iter().map(|(x, y)| (x + pre, y + pre)));
    pairs.extend((0..suf).map(|i| (ka.len() - suf + i, kb.len() - suf + i)));
    if canonical {
        swap_pairs(fa, &va, fb, &vb, &ka, &mut pairs, ignore);
    }
    // (a command the canonical order put elsewhere in its segment, its bytes differing: compared with its like)
    let moved: HashMap<usize, usize> = if canonical {
        let (sa, sb): (Vec<usize>, Vec<usize>) = (va.iter().map(|a| a.seg).collect(), vb.iter().map(|a| a.seg).collect());
        let mut moved = moved_pairs(&ka, &kb, &sa, &sb, &pairs);
        order_pairs(fa, &va, fb, &vb, &ka, &kb, &mut pairs, &mut moved, ignore);
        moved.into_iter().collect()
    } else {
        HashMap::new()
    };
    let moved_b: HashSet<usize> = moved.values().copied().collect();
    // (rule swap pairs some crosswise: B's commands paired are not inserted wherever the walk meets them)
    let paired_b: HashSet<usize> = pairs.iter().map(|p| p.1).collect();
    let mut edits = Vec::new();
    let (mut x, mut y) = (0, 0);
    // (a state difference is named at the first command it reaches, not again at each after it)
    let mut seen: HashMap<String, String> = HashMap::new();
    for &(px, py) in pairs.iter().chain(std::iter::once(&(ka.len(), kb.len()))) {
        while x < px {
            match moved.get(&x) {
                Some(&my) => {
                    let what: Vec<String> = compare(fa, va[x], fb, vb[my], ignore).into_iter().filter_map(|(_, w)| w).collect();
                    if !what.is_empty() {
                        edits.push(Edit::Change(x, my, what));
                    }
                }
                None => edits.push(Edit::Del(x)),
            }
            x += 1;
        }
        while y < py {
            if !moved_b.contains(&y) && !paired_b.contains(&y) {
                edits.push(Edit::Ins(y));
            }
            y += 1;
        }
        if px < ka.len() {
            let (aa, ab) = (va[px], vb[py]);
            let mut what = Vec::new();
            for (k, w) in compare(fa, aa, fb, ab, ignore) {
                match w {
                    Some(w) if k == "args" || seen.get(k.as_str()) != Some(&w) => {
                        seen.insert(k, w.clone());
                        what.push(w);
                    }
                    Some(_) => {}
                    None => {
                        seen.remove(k.as_str());
                    }
                }
            }
            if !what.is_empty() {
                edits.push(Edit::Change(px, py, what));
            }
            x = px + 1;
            y = y.max(py + 1);
        }
    }
    let (dels, ins, chg) = edits.iter().fold((0, 0, 0), |c, e| match e {
        Edit::Del(_) => (c.0 + 1, c.1, c.2),
        Edit::Ins(_) => (c.0, c.1 + 1, c.2),
        Edit::Change(..) => (c.0, c.1, c.2 + 1),
    });
    println!(
        "diff A={} (present {}) B={} (present {}){}",
        fa.path.display(),
        fa.present,
        fb.path.display(),
        fb.present,
        if canonical { " in canonical order" } else { "" }
    );
    let not_run = |f: &Frame| match f.actions.iter().filter(|a| a.skip.is_some()).count() {
        0 => String::new(),
        n => format!(" ({n} not run)"),
    };
    println!("A {} commands{}, B {}{}: {dels} only in A (-), {ins} only in B (+), {chg} changed (~)", fa.actions.len(), not_run(fa), fb.actions.len(), not_run(fb));
    if let Some(r) = rules_report() {
        println!("{r}");
    }
    if edits.is_empty() {
        println!("same");
        return;
    }
    let line = |e: &Edit| match e {
        Edit::Del(i) => format!("- A{}", fa.line(va[*i])),
        Edit::Ins(i) => format!("+ B{}", fb.line(vb[*i])),
        Edit::Change(i, j, w) => format!("~ A#{} B{}: {}", va[*i].n, fb.line(vb[*j]), w.join("; ")),
    };
    let issuer = |e: &Edit| match e {
        Edit::Del(i) => va[*i].issuer.map(|k| fa.issuer_text(k)),
        Edit::Ins(i) | Edit::Change(_, i, _) => vb[*i].issuer.map(|k| fb.issuer_text(k)),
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

/// A pair alike as compare finds it, the rules' state left as it was
fn alike(fa: &Frame, a: &Action, fb: &Frame, b: &Action, ignore: &[String]) -> bool {
    let saved = (RENAMED.with(|m| m.borrow().clone()), FRAME_SHIFTS.with(|m| m.borrow().clone()), EXPLAINED.with(|e| e.borrow().clone()));
    let same = compare(fa, a, fb, b, ignore).iter().all(|(_, w)| w.is_none());
    RENAMED.with(|m| *m.borrow_mut() = saved.0);
    FRAME_SHIFTS.with(|m| *m.borrow_mut() = saved.1);
    EXPLAINED.with(|e| *e.borrow_mut() = saved.2);
    same
}

/// What a command touches as `--loose` has it (opaque draws tested against depth commute)
fn loose_accesses(f: &Frame, a: &Action) -> Vec<Access> {
    LOOSE.with(|l| {
        let was = l.replace(true);
        let out = f.accesses(a);
        l.set(was);
        out
    })
}

/// Rule `order`: draws that only traded places. A draw whose partner differs, or that has none, takes the draw of the
/// other frame that is alike, of its key and in the segment its own matches. It must commute, as `--loose` has it, with
/// every command it changed places with, in both frames; when one of a segment's does not, that segment's stay as they
/// were. Two opaque draws at one depth on one pixel would show their order all the same: the rule cannot see it, the picture
/// tests (ounce test) do. What is left over keeps being a difference: of one key, in order, compared with each other, else in one frame
/// only. `moved`: the pairs moved_pairs made
#[allow(clippy::too_many_arguments)]
fn order_pairs(fa: &Frame, va: &[&Action], fb: &Frame, vb: &[&Action], ka: &[u64], kb: &[u64], pairs: &mut Vec<(usize, usize)>, moved: &mut Vec<(usize, usize)>, ignore: &[String]) {
    if !RULES_ON.with(|r| r.get()) {
        return;
    }
    let mut to: BTreeMap<usize, usize> = pairs.iter().chain(moved.iter()).copied().collect();
    let mut segs: HashMap<usize, usize> = HashMap::new();
    for &(x, y) in pairs.iter() {
        segs.entry(va[x].seg).or_insert(vb[y].seg);
    }
    let is_draw = |a: &Action| DRAWS.contains(&a.op.as_str());
    // (the draws of each segment of A that differ or have no partner, and of the segment of B it matches)
    let mut open: BTreeMap<usize, (Vec<usize>, Vec<usize>)> = BTreeMap::new();
    let same: HashSet<usize> = to.iter().filter(|&(&x, &y)| alike(fa, va[x], fb, vb[y], ignore)).map(|(&x, _)| x).collect();
    let same_b: HashSet<usize> = same.iter().map(|x| to[x]).collect();
    for x in (0..va.len()).filter(|x| is_draw(va[*x]) && !same.contains(x)) {
        open.entry(va[x].seg).or_default().0.push(x);
    }
    for (sa, (_, ys)) in open.iter_mut() {
        if let Some(sb) = segs.get(sa) {
            ys.extend((0..vb.len()).filter(|y| vb[*y].seg == *sb && is_draw(vb[*y]) && !same_b.contains(y)));
        }
    }
    let mut count = 0;
    for (xs, mut ys) in open.into_values() {
        let mut found = Vec::new();
        let mut rest = Vec::new();
        for &x in &xs {
            match ys.iter().position(|&y| ka[x] == kb[y] && alike(fa, va[x], fb, vb[y], ignore)) {
                Some(i) => found.push((x, ys.remove(i))),
                None => rest.push(x),
            }
        }
        if found.is_empty() {
            continue;
        }
        let mut then = to.clone();
        // (a partner outside the segments goes free with the draws that lose theirs)
        for x in &xs {
            then.remove(x);
        }
        let taken: HashSet<usize> = found.iter().map(|p| p.1).collect();
        then.retain(|_, y| !taken.contains(y));
        then.extend(found.iter().copied());
        let used: HashSet<usize> = then.values().copied().collect();
        ys.retain(|y| !used.contains(y));
        for x in rest {
            if let Some(i) = ys.iter().position(|&y| ka[x] == kb[y]) {
                then.insert(x, ys.remove(i));
            }
        }
        let commutes = found.iter().all(|&(x, y)| {
            let (ax, by) = (loose_accesses(fa, va[x]), loose_accesses(fb, vb[y]));
            then.iter().filter(|&(&i, &j)| (i < x) != (j < y) && i != x).all(|(&i, &j)| !conflict(&ax, &loose_accesses(fa, va[i])) && !conflict(&by, &loose_accesses(fb, vb[j])))
        });
        if commutes {
            count += found.len();
            to = then;
        }
    }
    if count == 0 {
        return;
    }
    EXPLAINED.with(|e| *e.borrow_mut().entry("order").or_default() += count);
    pairs.retain_mut(|p| to.remove(&p.0).map(|y| p.1 = y).is_some());
    *moved = to.into_iter().collect();
}

/// Rule `swap`: aligned pairs that differ, in a run of one key in one segment, whose commands match crosswise: each
/// frame's commands of the run commute as `--loose` lets them (opaque draws tested against depth, no two at one depth on
/// a pixel), so the job workers' order of them leaves the picture alike. The pairs are taken crosswise, matched by
/// their content (the canonical order's: the key, the arguments, the used state); the count is the commands re-paired
fn swap_pairs(fa: &Frame, va: &[&Action], fb: &Frame, vb: &[&Action], ka: &[u64], pairs: &mut [(usize, usize)], ignore: &[String]) -> usize {
    if !RULES_ON.with(|r| r.get()) {
        return 0;
    }
    let alike = |a: &Action, b: &Action| alike(fa, a, fb, b, ignore);
    let commute = |f: &Frame, run: &[&Action]| {
        let acc: Vec<Vec<Access>> = run.iter().map(|a| loose_accesses(f, a)).collect();
        (0..acc.len()).all(|j| (0..j).all(|i| !conflict(&acc[i], &acc[j])))
    };
    let mut swapped = 0;
    let mut lo = 0;
    while lo < pairs.len() {
        let (x0, y0) = pairs[lo];
        let mut hi = lo + 1;
        while hi < pairs.len() && pairs[hi] == (x0 + hi - lo, y0 + hi - lo) && ka[pairs[hi].0] == ka[x0] && va[pairs[hi].0].seg == va[x0].seg && vb[pairs[hi].1].seg == vb[y0].seg {
            hi += 1;
        }
        if hi - lo >= 2 {
            let (ra, rb): (Vec<&Action>, Vec<&Action>) = (pairs[lo..hi].iter().map(|p| va[p.0]).collect(), pairs[lo..hi].iter().map(|p| vb[p.1]).collect());
            if (0..ra.len()).any(|i| !alike(ra[i], rb[i])) && commute(fa, &ra) && commute(fb, &rb) {
                let mut used = vec![false; rb.len()];
                let mut to = Vec::with_capacity(ra.len());
                for a in &ra {
                    let Some(j) = (0..rb.len()).find(|&j| !used[j] && alike(a, rb[j])) else { break };
                    used[j] = true;
                    to.push(j);
                }
                if to.len() == ra.len() {
                    for (i, &j) in to.iter().enumerate() {
                        swapped += usize::from(j != i);
                        pairs[lo + i].1 = y0 + j;
                    }
                }
            }
        }
        lo = hi;
    }
    if swapped > 0 {
        EXPLAINED.with(|e| *e.borrow_mut().entry("swap").or_default() += swapped);
    }
    swapped
}

/// The commands Myers left unaligned that are one command placed apart: A's and B's of one key in segments the aligned
/// pairs match, taken in order (the canonical order sorts a segment's commuting commands by their content, so one whose
/// uniform bytes differ lands elsewhere in it, and its like in the other frame is then only in one)
fn moved_pairs(ka: &[u64], kb: &[u64], sa: &[usize], sb: &[usize], pairs: &[(usize, usize)]) -> Vec<(usize, usize)> {
    let mut segs: HashMap<usize, usize> = HashMap::new();
    for &(x, y) in pairs {
        segs.entry(sa[x]).or_insert(sb[y]);
    }
    let (in_a, in_b): (HashSet<usize>, HashSet<usize>) = (pairs.iter().map(|p| p.0).collect(), pairs.iter().map(|p| p.1).collect());
    let mut free: HashMap<(u64, usize), std::collections::VecDeque<usize>> = HashMap::new();
    for y in (0..kb.len()).filter(|y| !in_b.contains(y)) {
        free.entry((kb[y], sb[y])).or_default().push_back(y);
    }
    (0..ka.len())
        .filter(|x| !in_a.contains(x))
        .filter_map(|x| Some((x, free.get_mut(&(ka[x], *segs.get(&sa[x])?))?.pop_front()?)))
        .collect()
}

/// The differences of two frames: (only in A, only in B, changed)
fn diff_counts(fa: &Frame, fb: &Frame, ignore: &[String], canonical: bool) -> Option<(usize, usize, usize)> {
    RENAMED.with(|m| m.borrow_mut().clear());
    FRAME_SHIFTS.with(|m| m.borrow_mut().clear());
    let (oa, ob) = if canonical { (fa.order(ignore), fb.order(ignore)) } else { ((0..fa.actions.len()).collect(), (0..fb.actions.len()).collect()) };
    let ka: Vec<u64> = oa.iter().map(|&i| hash(&fa.key(&fa.actions[i]))).collect();
    let kb: Vec<u64> = ob.iter().map(|&i| hash(&fb.key(&fb.actions[i]))).collect();
    let mut pairs = myers(&ka, &kb)?;
    if canonical {
        let (va, vb): (Vec<&Action>, Vec<&Action>) = (oa.iter().map(|&i| &fa.actions[i]).collect(), ob.iter().map(|&i| &fb.actions[i]).collect());
        swap_pairs(fa, &va, fb, &vb, &ka, &mut pairs, ignore);
        let (sa, sb): (Vec<usize>, Vec<usize>) = (oa.iter().map(|&i| fa.actions[i].seg).collect(), ob.iter().map(|&i| fb.actions[i].seg).collect());
        let mut moved = moved_pairs(&ka, &kb, &sa, &sb, &pairs);
        order_pairs(fa, &va, fb, &vb, &ka, &kb, &mut pairs, &mut moved, ignore);
        pairs.extend(moved);
    }
    let changed = pairs
        .iter()
        .filter(|&&(x, y)| compare(fa, &fa.actions[oa[x]], fb, &fb.actions[ob[y]], ignore).iter().any(|(_, w)| w.is_some()))
        .count();
    Some((ka.len() - pairs.len(), kb.len() - pairs.len(), changed))
}

/// Two runs' frames paired, a line each: the offset whose pairs' command counts are nearest
fn diff_frames(na: &[PathBuf], nb: &[PathBuf], ignore: &[String], canonical: bool) {
    // (the issuers named, once a run: their host functions align the commands, not the worker's return addresses)
    let names = |ps: &[PathBuf]| ps.first().and_then(|p| namer(p)).map(Arc::new);
    let (xa, xb) = std::thread::scope(|s| {
        let a = s.spawn(|| names(na));
        (a.join().unwrap(), names(nb))
    });
    let named = |ps: &[PathBuf], x: &Option<Arc<Names>>| ps.iter().map(|p| (p.clone(), Some(x.clone()))).collect::<Vec<_>>();
    let mut fa = loaded(&[named(na, &xa), named(nb, &xb)].concat(), ignore, canonical);
    let fb = fa.split_off(na.len());
    // (the counts differ by a few where particles do: the offset whose paired counts are nearest, per pair, wins; then
    // the most pairs, then the smallest offset)
    let best = (-8i64..=8)
        .filter_map(|k| {
            let d: Vec<u64> = (0..fa.len() as i64)
                .filter_map(|i| fb.get((i + k) as usize).filter(|_| i + k >= 0).map(|b| b.actions.len().abs_diff(fa[i as usize].actions.len()) as u64))
                .collect();
            (!d.is_empty()).then(|| (d.iter().sum::<u64>() * 1000 / d.len() as u64, std::cmp::Reverse(d.len()), k.abs(), k))
        })
        .min()
        .map_or(0, |x| x.3);
    let (mut equal, mut total) = (0, 0);
    for (i, a) in fa.iter().enumerate() {
        let j = i as i64 + best;
        let Some(b) = (j >= 0).then(|| fb.get(j as usize)).flatten() else { continue };
        total += 1;
        match diff_counts(a, b, ignore, canonical) {
            Some((0, 0, 0)) => {
                equal += 1;
                println!("A@{} B@{}: same ({} commands)", a.present, b.present, a.actions.len());
            }
            Some((d, n, c)) => println!("A@{} B@{}: {d} only in A, {n} only in B, {c} changed (of {} and {})", a.present, b.present, a.actions.len(), b.actions.len()),
            None => println!("A@{} B@{}: more than {MAX_EDITS} commands differ", a.present, b.present),
        }
    }
    println!("frames: {equal} of {total} the same (B offset {best})");
    if let Some(r) = rules_report() {
        println!("{r}");
    }
}

/// What two aligned commands' compared state holds, key by key (the state either side has from another list left
/// out): None where alike, else "<key> <a>><b>" and, for a uniform block or push, the words that differ (those an
/// ignore rule explains left out: a key whose words the rules all explain is alike)
fn compare(fa: &Frame, aa: &Action, fb: &Frame, ab: &Action, ignore: &[String]) -> Vec<(String, Option<String>)> {
    let (da, db) = (fa.detail(aa, ignore), fb.detail(ab, ignore));
    let mut out = Vec::new();
    for k in da.keys().chain(db.keys().filter(|k| !da.contains_key(*k))) {
        let lk = format!("~{k}");
        if k.starts_with('~') || da.contains_key(&lk) || db.contains_key(&lk) {
            continue;
        }
        let (xa, xb) = (da.get(k), db.get(k));
        // (a word a renaming rule names: A's and B's value one pair of the frame's renaming, which must stay a bijection)
        let renamed: Vec<_> = match (fa.used_bytes(aa, k), fb.used_bytes(ab, k)) {
            (Some(x), Some(y)) if y.0.len() == x.0.len() => rename_sites(k, x.0.len())
                .into_iter()
                .filter_map(|(rule, off)| {
                    let word = |b: &(Arc<[u8]>, std::ops::Range<usize>, usize)| {
                        (b.1.contains(&off) && off + 4 <= b.1.end).then(|| u32::from_le_bytes(b.0[off..off + 4].try_into().unwrap()))
                    };
                    let (wa, wb) = (word(&x)?, word(&y)?);
                    Some((rule, off, wa, wb, rename(rule, wa, wb)))
                })
                .collect(),
            _ => Vec::new(),
        };
        if xa == xb && renamed.iter().all(|r| r.4.is_ok()) {
            for (rule, ..) in renamed.iter().filter(|r| r.2 != r.3) {
                EXPLAINED.with(|e| *e.borrow_mut().entry(*rule).or_default() += 1);
            }
            out.push((k.clone(), None));
            continue;
        }
        // (a uniform block's or push's bytes: the words that differ, as floats; those a rule explains left out)
        let mut words = String::new();
        if let (Some(x), Some(y)) = (fa.used_bytes(aa, k), fb.used_bytes(ab, k)) {
            let size = fa.bytes_of(aa, k).map_or(0, |b| b.len());
            let site = WordSite { key: k, size, issuer: aa.issuer.map(|i| fa.issuer_text(i)).unwrap_or_default() };
            let left: Vec<Word> = word_pairs(&x.0[x.1.clone()], &y.0[y.1.clone()], x.2)
                .into_iter()
                .filter(|w| match renamed.iter().find(|r| r.1 == w.off && r.4.is_ok()).map(|r| r.0).or_else(|| rule_of(&site, w)).or_else(|| address_rule(fa, &x.0, fb, &y.0, w.off)).or_else(|| turf_stack_rule(site.size, &fa.mem, &x.0, &y.0, w.off)) {
                    Some(r) => {
                        EXPLAINED.with(|e| *e.borrow_mut().entry(r).or_default() += 1);
                        false
                    }
                    None => true,
                })
                .collect();
            if left.is_empty() {
                out.push((k.clone(), None));
                continue;
            }
            words = words_text(&left, if ALL_WORDS.with(|a| a.get()) { usize::MAX } else { 4 });
        }
        for (rule, off, wa, wb, was) in &renamed {
            if let Err(was) = was {
                let _ = write!(words, "; {rule} @{off:#x}: {wa:#x}>{wb:#x} breaks the renaming ({was})");
            }
        }
        out.push((k.clone(), Some(format!("{k} {}>{}{words}", xa.map_or("-", |s| s), xb.map_or("-", |s| s)))));
    }
    out
}

/// A word of a uniform block or push that differs: its byte offset in the block, and A's and B's word (None: past the
/// end of that side's bytes)
struct Word {
    off: usize,
    a: Option<u32>,
    b: Option<u32>,
}

/// Where a word is: the state key ("ubo:<stage>:<slot>", "pc:<stage>:<offset>"), the block's size, the command's issuer
struct WordSite<'a> {
    key: &'a str,
    size: usize,
    #[allow(dead_code)]
    issuer: String,
}

fn word_pairs(a: &[u8], b: &[u8], base: usize) -> Vec<Word> {
    let word = |s: &[u8], i: usize| s.get(4 * i..4 * i + 4).map(|w| u32::from_le_bytes(w.try_into().unwrap()));
    (0..a.len().max(b.len()).div_ceil(4)).filter(|&i| word(a, i) != word(b, i)).map(|i| Word { off: base + 4 * i, a: word(a, i), b: word(b, i) }).collect()
}

/// Rule `turf-stack`'s words: the turf block's size, the 8-byte words' offsets
const TURF_STACK: (usize, [usize; 2]) = (5120, [0x40, 0x48]);

/// Rule `frames`'s words, the game's frame counters: (the uniform block's size, the word's offset, what it counts)
pub const FRAMES: &[(usize, usize, &str)] = &[
    (13568, 0x428, "the camera block's m15: agl's frame counter"),
    (14848, 0x1c4, "the fog block's frame (gsys' scene frames)"),
    (960, 0x338, "the depth block's frame (gsys' view frames)"),
];

/// The renaming rules (docs/dlist.md, "Ignore rules"): a word that only numbers things in the order they were made,
/// compared up to one renaming of its values over the whole frame (a bijection between A's values and B's): the uniform
/// slot (ANY_SLOT: any), the block's size, the word's offset in it, the stride of its like words after it to the
/// block's end (0: none)
pub const RENAMES: &[(&str, usize, usize, usize, usize, &str)] = &[(
    "serial",
    1,
    256,
    0x4c,
    0,
    "the shape block's Serial (nn::g3d's shape member 6): each model unit and instance numbered as made \
     (gsys::SceneList::instanceSerial), in the order the loading threads made them",
), (
    "rowid",
    1,
    256,
    0xe0,
    0,
    "the shape block's Id row (row 6 of its instance rows: shape_block_lod_seed_write, from its list entry's +0x18): a \
     number each placed instance gets as it is registered, in the order the loading threads register them",
), (
    "index",
    1,
    256,
    0x38,
    0,
    "the shape block's Index (gsys::WriteShapeBlockDefaults' member 2: an instance's index among its kind's \
     instances): a place each instance of the instanced models is given as it is made, in the order the loading \
     threads make them",
), (
    "volume",
    ANY_SLOT,
    128,
    0x60,
    0,
    "the water volume block's index (gsys::WaterVolumeBlock +0x60, a float: the volume's slot, +0x40 for a model's): \
     the slot each volume takes as its actor or model registers it, in the order the loading threads register them",
), (
    "bindless",
    1,
    384,
    0,
    4,
    "the foliage's UboBindless (gsys::FoliageBindlessData, every word: the GPU addresses of the scene's placement \
     blocks and draw lists, 16 bytes each): where the storage blocks were allocated, in the order the loading threads \
     made them; the commands' own bindings of them are compared without their addresses",
)];
/// (a renaming rule's block at whatever slot its programs bind it: the water volume block's programs take it at 0 to 3)
const ANY_SLOT: usize = usize::MAX;

/// The renaming rules of a uniform block's words, when the rules are on: (each one's name, its word's offset)
fn rename_sites(key: &str, size: usize) -> Vec<(&'static str, usize)> {
    let slot: Option<usize> = key.strip_prefix("ubo:").and_then(|k| k.split(':').nth(1)?.parse().ok());
    match slot {
        Some(slot) if RULES_ON.with(|r| r.get()) => RENAMES
            .iter()
            .filter(|r| (r.1 == slot || r.1 == ANY_SLOT) && r.2 == size)
            .flat_map(|r| (r.3..size).step_by(if r.4 == 0 { size } else { r.4 }).map(move |off| (r.0, off)))
            .collect(),
        _ => Vec::new(),
    }
}

/// A's value a renamed to B's b by a rule: Ok while the frame's renaming stays a bijection, else what a or b was paired with
fn rename(rule: &'static str, a: u32, b: u32) -> Result<(), String> {
    RENAMED.with(|m| {
        let mut m = m.borrow_mut();
        let (ab, ba) = m.entry(rule).or_default();
        match (ab.get(&a).copied(), ba.get(&b).copied()) {
            (Some(x), _) if x != b => Err(format!("A's {a:#x} is B's {x:#x} elsewhere")),
            (_, Some(y)) if y != a => Err(format!("B's {b:#x} is A's {y:#x} elsewhere")),
            _ => {
                ab.insert(a, b);
                ba.insert(b, a);
                Ok(())
            }
        }
    })
}

/// The rule that explains a differing word, when the rules are on (--rules)
fn rule_of(site: &WordSite, w: &Word) -> Option<&'static str> {
    if !RULES_ON.with(|r| r.get()) {
        return None;
    }
    let _ = (site.key, site.size);
    let (a, b) = (w.a?, w.b?);
    if a < 1 << 24 && b < 1 << 24 && FRAMES.iter().any(|f| f.0 == site.size && f.1 == w.off) {
        let d = i64::from(b) - i64::from(a);
        if FRAME_SHIFTS.with(|m| *m.borrow_mut().entry((site.size, w.off)).or_insert(d) == d) {
            return Some("frames");
        }
    }
    None
}

/// Rule `address` for the word at off: the 8-byte word holding it is, in A and in B, an address in the same range of
/// the guest memory's host mapping at the same offset there (the system maps the ranges elsewhere each run)
fn address_rule(fa: &Frame, a: &[u8], fb: &Frame, b: &[u8], off: usize) -> Option<&'static str> {
    if !RULES_ON.with(|r| r.get()) {
        return None;
    }
    let at = off & !7;
    let word = |s: &[u8]| s.get(at..at + 8).map(|w| u64::from_le_bytes(w.try_into().unwrap()));
    let (va, vb) = (word(a)?, word(b)?);
    let place = |mem: &[(u64, u64)], v: u64| mem.iter().position(|&(base, size)| size != 0 && v >= base && v - base < size).map(|i| (i, v - mem[i].0));
    (place(&fa.mem, va)? == place(&fb.mem, vb)?).then_some("address")
}

/// Rule `turf-stack` for the word at off of a block of the size: the word is in TURF_STACK's 16 bytes, which are 0 in B,
/// and A's first 8-byte word there is an address in a range of A's guest memory's host mapping (the game's stack bytes,
/// whatever its second word holds, against libs' port)
fn turf_stack_rule(size: usize, mem_a: &[(u64, u64)], a: &[u8], b: &[u8], off: usize) -> Option<&'static str> {
    if !RULES_ON.with(|r| r.get()) {
        return None;
    }
    let (block, [first, second]) = TURF_STACK;
    if size != block || !(first..second + 8).contains(&off) {
        return None;
    }
    let word = |s: &[u8], at: usize| s.get(at..at + 8).map(|w| u64::from_le_bytes(w.try_into().unwrap()));
    let va = word(a, first)?;
    let mapped = mem_a.iter().any(|&(base, size)| size != 0 && va >= base && va - base < size);
    (mapped && word(b, first)? == 0 && word(b, second)? == 0).then_some("turf-stack")
}

/// The words as runs of floats: " @0x40: 1,0.5>1,0.75; @0x80: ..." (at most `max` runs, each up to 4 words shown)
fn words_text(words: &[Word], max: usize) -> String {
    let show = |w: Option<u32>| match w {
        None => "-".to_string(),
        Some(w) => {
            let f = f32::from_bits(w);
            // (a word that is no ordinary float, an integer or a pattern: hex)
            // (--words: each float to the last bit, the shortest text that reads back as it)
            if !(f.is_finite() && (f == 0.0 || (1e-12..1e12).contains(&f.abs()))) {
                format!("{w:#x}")
            } else if ALL_WORDS.with(|a| a.get()) {
                format!("{f}")
            } else {
                dlist_bin::g(f as f64)
            }
        }
    };
    let mut runs: Vec<&[Word]> = Vec::new();
    let mut lo = 0;
    for i in 1..=words.len() {
        if i == words.len() || words[i].off != words[i - 1].off + 4 {
            runs.push(&words[lo..i]);
            lo = i;
        }
    }
    let mut s = String::new();
    for (k, run) in runs.iter().enumerate() {
        if k == max {
            let _ = write!(s, "; {} more runs", runs.len() - max);
            break;
        }
        let shown = &run[..run.len().min(4)];
        let side = |a: bool| shown.iter().map(|w| show(if a { w.a } else { w.b })).collect::<Vec<_>>().join(",");
        let more = if run.len() > 4 { format!(" (+{} words)", run.len() - 4) } else { String::new() };
        let _ = write!(s, "{}@{:#x}: {}>{}{more}", if k == 0 { " " } else { "; " }, run[0].off, side(true), side(false));
    }
    s
}

thread_local! {
    /// --rules: the ignore rules explain the words they name
    static RULES_ON: std::cell::Cell<bool> = const { std::cell::Cell::new(false) };
    /// --words: every run of differing words, not the first four
    static ALL_WORDS: std::cell::Cell<bool> = const { std::cell::Cell::new(false) };
    /// the words each rule explained since the last report
    static EXPLAINED: std::cell::RefCell<BTreeMap<&'static str, usize>> = const { std::cell::RefCell::new(BTreeMap::new()) };
    /// each renaming rule's pairs in the frames compared: A's value to B's and back
    static RENAMED: std::cell::RefCell<HashMap<&'static str, (HashMap<u32, u32>, HashMap<u32, u32>)>> = std::cell::RefCell::new(HashMap::new());
    /// (rule frames: each counter word's B - A over the frame pair, (block size, offset) to it)
    static FRAME_SHIFTS: std::cell::RefCell<HashMap<(usize, usize), i64>> = std::cell::RefCell::new(HashMap::new());
}

/// "rules: frames 412 words, ..." (the words each rule explained since the last call), or nothing
fn rules_report() -> Option<String> {
    let e = EXPLAINED.with(|e| std::mem::take(&mut *e.borrow_mut()));
    RULES_ON.with(|r| r.get()).then(|| format!("rules: {}", if e.is_empty() { "none applied".into() } else { e.iter().map(|(r, n)| format!("{r} {n} {}", match *r { "swap" => "commands", "order" => "draws", _ => "words" })).collect::<Vec<_>>().join(", ") }))
}

// ---- the canonical order: within a segment, commands that commute sorted by content (docs/dlist.md "Order") ----

/// How a command touches a resource; two writes of one commuting kind commute
#[derive(Clone, Copy, PartialEq, Debug)]
enum Use {
    Read,
    Write,
    DepthMin,
    DepthMax,
    BlendAdd,
    BlendMin,
    BlendMax,
    StencilWrap,
    /// (--loose) colour written where the depth test passes, the depth not written
    Tested,
}

/// A resource: a texture object (its serial, view, aspect: 0 colour, 1 depth, 2 stencil, 255 all), a pool texture by id
/// (u32::MAX: any), or memory by address
#[derive(Clone, PartialEq, Debug)]
enum Res {
    Obj(u64, String, u8),
    Tex(u32),
    Mem(u64, u64),
}

#[derive(Debug)]
struct Access(Res, Use);

fn overlap(a: &Res, b: &Res) -> bool {
    match (a, b) {
        (Res::Obj(s, v, x), Res::Obj(t, w, y)) => s == t && (v == w || v == "*" || w == "*") && (x == y || *x == 255 || *y == 255),
        (Res::Tex(i), Res::Tex(j)) => i == j || *i == u32::MAX || *j == u32::MAX,
        (Res::Mem(a0, a1), Res::Mem(b0, b1)) => a0 < b1 && b0 < a1,
        _ => false,
    }
}

/// Two commands must keep their order: they touch one resource and one writes it, unless both write it alike in a
/// way that commutes (depth-only tests of one direction, additive, min or max blending, wrapping stencil counts)
fn conflict(x: &[Access], y: &[Access]) -> bool {
    x.iter().any(|p| {
        y.iter().any(|q| {
            overlap(&p.0, &q.0) && !(p.1 == Use::Read && q.1 == Use::Read) && !(p.1 == q.1 && !matches!(p.1, Use::Read | Use::Write))
        })
    })
}

thread_local! {
    /// --leaked: state left by another list compared too
    static LEAKED: std::cell::Cell<bool> = const { std::cell::Cell::new(false) };
    /// --loose: opaque draws tested against depth commute too (no two at the same depth on one pixel assumed)
    static LOOSE: std::cell::Cell<bool> = const { std::cell::Cell::new(false) };
}

/// "x12:0.3" -> (12, "0.3"); "-" -> None
fn obj_ref(v: &str) -> Option<(u64, String)> {
    let (o, view) = v.split_once(':').unwrap_or((v, ""));
    Some((o.strip_prefix('x')?.parse().ok()?, view.to_string()))
}

/// "<addr>+<size>[#hash]" -> the range
fn mem_range(v: &str) -> Option<Res> {
    let (a, s) = v.split_once('+')?;
    let s = s.split('#').next()?;
    let (a, s) = (u64::from_str_radix(a, 16).ok()?, s.parse::<u64>().ok()?);
    (a != 0).then(|| Res::Mem(a, a + s.max(1)))
}

fn hex_arg(args: &str, key: &str) -> Option<u64> {
    args.split(' ').find_map(|w| w.strip_prefix(key)).and_then(|v| u64::from_str_radix(v, 16).ok()).filter(|v| *v != 0)
}

impl Frame {
    /// What a command reads and writes, from its state and arguments
    fn accesses(&self, a: &Action) -> Vec<Access> {
        let st = self.st(a);
        let mut out = Vec::new();
        let words: Vec<&str> = a.args.split(' ').collect();
        let draw = DRAWS.contains(&a.op.as_str());
        let num = |s: Option<&str>, d: u64| s.and_then(|v| v.split(' ').next()).and_then(|v| u64::from_str_radix(v.trim_start_matches("0x"), 16).ok()).unwrap_or(d);
        // (render targets: "N c0=x1 c1=- d=x2")
        let rt: Vec<(String, Option<(u64, String)>)> = st
            .get("rt")
            .map(|r| r.split(' ').skip(1).filter_map(|w| w.split_once('=')).map(|(k, v)| (k.to_string(), obj_ref(v))).collect())
            .unwrap_or_default();
        let target = |k: &str| rt.iter().find(|t| t.0 == k).and_then(|t| t.1.clone());
        if draw {
            let discard = st.get("rdisc").is_some_and(|v| v == "1");
            let mask = num(st.get("chmask"), 0xffff_ffff);
            let blend_en = num(st.get("cstate"), 0);
            let mut colour = false;
            for i in 0..8 {
                let Some((s, view)) = target(&format!("c{i}")) else { continue };
                if discard || (mask >> (4 * i)) & 15 == 0 {
                    continue;
                }
                colour = true;
                // ("blend <target> <src_rgb>,<dst_rgb>,<src_a>,<dst_a> <eq_rgb>,<eq_a>": ONE is 2; ADD 1, MIN 4, MAX 5)
                let how = st.get(&format!("blend:{i}")).filter(|_| blend_en >> i & 1 != 0).map(|b| {
                    let v: Vec<u64> = b.split([' ', ',']).filter_map(|x| x.parse().ok()).collect();
                    match v[..] {
                        [2, 2, 2, 2, 1, 1] => Use::BlendAdd,
                        [_, _, _, _, 4, 4] => Use::BlendMin,
                        [_, _, _, _, 5, 5] => Use::BlendMax,
                        _ => Use::Write,
                    }
                });
                out.push(Access(Res::Obj(s, view, 0), how.unwrap_or(Use::Write)));
            }
            // ("ds t<test> w<write> f<func> s<stencil> <func f>,<func b> <fail>,<zfail>,<zpass> <fail>,<zfail>,<zpass>")
            if let (Some((s, view)), false) = (target("d"), discard) {
                let ds: Vec<u64> = st.get("ds").map(|d| d.split([' ', ',']).filter_map(|w| w.trim_start_matches(['t', 'w', 'f', 's']).parse().ok()).collect()).unwrap_or_default();
                let ds = if ds.len() == 12 { ds } else { vec![0, 1, 2, 0, 8, 8, 1, 1, 1, 1, 1, 1] };
                if ds[0] != 0 {
                    // (depth only: no colour written, the nearest (or farthest) depth kept whatever the order)
                    let loose = LOOSE.with(|l| l.get()) && matches!(ds[2], 2 | 3 | 4 | 5 | 7);
                    let how = match (ds[1] != 0, colour || loose, ds[2]) {
                        (false, _, _) => Use::Read,
                        (true, false, 2 | 4) => Use::DepthMin,
                        (true, false, 5 | 7) => Use::DepthMax,
                        _ => Use::Write,
                    };
                    out.push(Access(Res::Obj(s, view.clone(), 1), how));
                    if loose && ds[1] == 0 && ds[2] != 8 {
                        for x in out.iter_mut().filter(|x| matches!(x.0, Res::Obj(_, _, 0)) && x.1 == Use::Write) {
                            x.1 = Use::Tested;
                        }
                    }
                    if loose && ds[1] != 0 {
                        // (its colour writes then are as the depth test decides: one kind of write, commuting)
                        for x in out.iter_mut().filter(|x| matches!(x.0, Res::Obj(_, _, 0)) && x.1 == Use::Write) {
                            x.1 = if matches!(ds[2], 2 | 4) { Use::DepthMin } else { Use::DepthMax };
                        }
                        out.last_mut().unwrap().1 = if matches!(ds[2], 2 | 4) { Use::DepthMin } else { Use::DepthMax };
                    }
                }
                if ds[3] != 0 {
                    // (KEEP 1, INCR_WRAP 7, DECR_WRAP 8; ALWAYS 8)
                    let ops = &ds[6..12];
                    let (writes, reads) = (ops.iter().any(|o| *o != 1), ds[4] != 8 || ds[5] != 8);
                    let how = if writes && !reads && ops.iter().all(|o| matches!(o, 1 | 7 | 8)) {
                        Some(Use::StencilWrap)
                    } else if writes {
                        Some(Use::Write)
                    } else if reads {
                        Some(Use::Read)
                    } else {
                        None
                    };
                    if let Some(how) = how {
                        out.push(Access(Res::Obj(s, view, 2), how));
                    }
                }
            }
            for (_, _, v) in st.prefixed("vb:") {
                out.extend(mem_range(v).map(|r| Access(r, Use::Read)));
            }
            // (a render condition: the query result it reads)
            if let Some(x) = st.get("cond").and_then(|c| c.split(' ').nth(1)).and_then(|v| u64::from_str_radix(v, 16).ok()) {
                out.push(Access(Res::Mem(x, x + 16), Use::Read));
            }
            for key in ["ib=", "args=", "count="] {
                if let Some(x) = hex_arg(&a.args, key) {
                    out.push(Access(Res::Mem(x, x + 16), Use::Read));
                }
            }
        }
        if draw || a.op.starts_with("disp") {
            let reads = self.reads(a);
            let uses = self.uses_of(a);
            for (id, k, v) in st.iter() {
                let kind = k.split(':').next().unwrap_or("");
                if !matches!(kind, "tex" | "img" | "ssbo" | "ubo") || !Self::stage_used(&reads, self.table.meta(id)) {
                    continue;
                }
                let stage: i32 = k.split(':').nth(1).and_then(|s| s.parse().ok()).unwrap_or(-1);
                let slot: usize = k.split(':').nth(2).and_then(|s| s.parse().ok()).unwrap_or(0);
                let u = uses.and_then(|v| v.iter().find(|u| u.stage == stage));
                let id = || v.trim_start_matches('~').split('/').next().and_then(|i| i.parse::<u32>().ok()).filter(|i| *i != 0);
                match kind {
                    "tex" => out.extend(id().map(|i| Access(Res::Tex(i), Use::Read))),
                    "img" => {
                        let w = u.is_none_or(|u| u.img_any || (slot < 32 && u.img_written >> slot & 1 != 0));
                        out.extend(id().map(|i| Access(Res::Tex(i), if w { Use::Write } else { Use::Read })));
                    }
                    "ssbo" => {
                        let w = u.is_none_or(|u| slot < 16 && u.ssbo_written >> slot & 1 != 0);
                        out.extend(mem_range(v).map(|r| Access(r, if w { Use::Write } else { Use::Read })));
                    }
                    _ => out.extend(mem_range(v).map(|r| Access(r, Use::Read))),
                }
            }
            if let Some(uses) = uses {
                // (memory by pointers from game buffers: anywhere; an image by a handle from one: any texture)
                if uses.iter().any(|u| u.global_write) {
                    out.push(Access(Res::Mem(0, u64::MAX), Use::Write));
                } else if uses.iter().any(|u| u.global_read) {
                    out.push(Access(Res::Mem(0, u64::MAX), Use::Read));
                }
                if uses.iter().any(|u| u.img_any) {
                    out.push(Access(Res::Tex(u32::MAX), Use::Write));
                }
            } else {
                // (a program the file does not describe: it may write anything)
                out.push(Access(Res::Mem(0, u64::MAX), Use::Write));
                out.push(Access(Res::Tex(u32::MAX), Use::Write));
            }
            if a.op == "dispind" {
                if let Some(x) = words.first().and_then(|w| u64::from_str_radix(w, 16).ok()) {
                    out.push(Access(Res::Mem(x, x + 12), Use::Read));
                }
            }
        }
        let addr = |i: usize| words.get(i).and_then(|w| u64::from_str_radix(w, 16).ok()).unwrap_or(0);
        let size = |i: usize| words.get(i).and_then(|w| w.parse::<u64>().ok()).unwrap_or(1).max(1);
        let whole = |v: &str| obj_ref(v).map(|(s, _)| Res::Obj(s, "*".into(), 255));
        match a.op.as_str() {
            "cpbb" => {
                out.push(Access(Res::Mem(addr(0), addr(0) + size(2)), Use::Read));
                out.push(Access(Res::Mem(addr(1), addr(1) + size(2)), Use::Write));
            }
            "clrb" | "uub" => out.push(Access(Res::Mem(addr(0), addr(0) + size(1)), Use::Write)),
            "cpbt" => {
                out.push(Access(Res::Mem(addr(0), u64::MAX), Use::Read));
                out.extend(words.get(1).and_then(|w| whole(w)).map(|r| Access(r, Use::Write)));
            }
            "cptb" => {
                out.extend(words.first().and_then(|w| whole(w)).map(|r| Access(r, Use::Read)));
                out.push(Access(Res::Mem(addr(1), u64::MAX), Use::Write));
            }
            "cptt" => {
                out.extend(words.first().and_then(|w| whole(w)).map(|r| Access(r, Use::Read)));
                out.extend(words.get(1).and_then(|w| whole(w)).map(|r| Access(r, Use::Write)));
            }
            "clrt" => out.extend(words.first().and_then(|w| whole(w)).map(|r| Access(r, Use::Write))),
            "clr" => {
                if let Some((s, view)) = target(&format!("c{}", words.first().unwrap_or(&"0"))) {
                    out.push(Access(Res::Obj(s, view, 0), Use::Write));
                }
            }
            "clrds" => {
                if let Some((s, view)) = target("d") {
                    out.push(Access(Res::Obj(s, view, 255), Use::Write));
                }
            }
            _ => {}
        }
        out
    }

    /// The commands in canonical order: segment by segment, each a topological order of its commands' conflicts
    /// (conflict), the ready command least by its content first (what aligns it, then its compared state); so two
    /// frames that issue the same commands in an order that does not matter list them alike
    fn order(&self, ignore: &[String]) -> Vec<usize> {
        let loose = LOOSE.with(|l| l.get());
        let mut memo = self.orders.borrow_mut();
        match &*memo {
            Some((i, l, o)) if i == ignore && *l == loose => o.clone(),
            _ => {
                let o = self.order_of(ignore);
                *memo = Some((ignore.to_vec(), loose, o.clone()));
                o
            }
        }
    }

    fn order_of(&self, ignore: &[String]) -> Vec<usize> {
        use std::cmp::Reverse;
        use std::collections::BinaryHeap;
        let mut out = Vec::with_capacity(self.actions.len());
        let mut at = 0;
        while at < self.actions.len() {
            let seg = self.actions[at].seg;
            let end = at + self.actions[at..].iter().take_while(|a| a.seg == seg).count();
            let part = &self.actions[at..end];
            let acc: Vec<Vec<Access>> = part.iter().map(|a| self.accesses(a)).collect();
            let prio: Vec<(u64, u64)> = part
                .iter()
                .map(|a| {
                    let d = self.detail(a, ignore);
                    let d: Vec<(&String, &String)> = d.iter().filter(|(k, _)| !k.starts_with('~')).collect();
                    (hash(&format!("{}|{}", self.key(a), self.normal_args(&a.args))), hash(&format!("{d:?}")))
                })
                .collect();
            let n = part.len();
            let mut succ: Vec<Vec<usize>> = vec![Vec::new(); n];
            let mut indeg = vec![0usize; n];
            for j in 0..n {
                for i in 0..j {
                    if conflict(&acc[i], &acc[j]) {
                        succ[i].push(j);
                        indeg[j] += 1;
                    }
                }
            }
            let mut ready: BinaryHeap<Reverse<(u64, u64, usize)>> = (0..n).filter(|&i| indeg[i] == 0).map(|i| Reverse((prio[i].0, prio[i].1, i))).collect();
            while let Some(Reverse((_, _, i))) = ready.pop() {
                out.push(at + i);
                for &j in &succ[i] {
                    indeg[j] -= 1;
                    if indeg[j] == 0 {
                        ready.push(Reverse((prio[j].0, prio[j].1, j)));
                    }
                }
            }
            at = end;
        }
        out
    }
}

/// The segments and their conflicts (ounce dlist order)
fn order_report(f: &Frame, at: Option<usize>) {
    let mut i = 0;
    while i < f.actions.len() {
        let seg = f.actions[i].seg;
        let end = i + f.actions[i..].iter().take_while(|a| a.seg == seg).count();
        let acc: Vec<Vec<Access>> = f.actions[i..end].iter().map(|a| f.accesses(a)).collect();
        let edges: usize = (0..acc.len()).map(|j| (0..j).filter(|&k| conflict(&acc[k], &acc[j])).count()).sum();
        let a = &f.actions[i];
        println!("segment {seg} #{}-#{} p{}: {} commands, {edges} pairs keep their order", i, end - 1, a.pass, end - i);
        if let Some(n) = at.filter(|n| (i..end).contains(n)) {
            let me = &acc[n - i];
            println!("#{n} {}", f.line(&f.actions[n]));
            for x in me {
                println!("  {:?} {:?}", x.1, x.0);
            }
            for (k, other) in acc.iter().enumerate() {
                if k + i == n {
                    continue;
                }
                let why: Vec<String> = me
                    .iter()
                    .flat_map(|p| other.iter().filter(move |q| conflict(std::slice::from_ref(p), std::slice::from_ref(q))).map(move |q| format!("{:?} {:?} / {:?}", p.0, p.1, q.1)))
                    .collect();
                if !why.is_empty() {
                    println!("  with #{}: {}", k + i, why.join("; "));
                }
            }
        }
        i = end;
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

    #[test]
    fn renamed_issuers_align_by_their_current_names() {
        assert_eq!(issuer_alias("gsys::LightExposure::SumA"), "gsys::SceneShadingAnalyzer::SumA");
        assert_eq!(issuer_alias("gsys::LightExposure::AddCube"), issuer_alias("gsys::SceneShadingAnalyzer::AddCube"));
        assert_eq!(issuer_alias("gsys::LightExposureParam::Get"), "gsys::LightExposureParam::Get", "a prefix of the class, not of a name");
        assert_eq!(issuer_alias("gsys::ColorCopyPass::DrawExposureSums"), "gsys::ColorCopyPass::DrawExposureSums");
        assert_eq!(issuer_alias("hrhost::Issued"), "guest::Issued");
    }

    /// Two large, very different frames: given up, in bounded time (the trace is at most (MAX_EDITS + 1)^2 i32s)
    #[test]
    fn a_renaming_stays_a_bijection() {
        RENAMED.with(|m| m.borrow_mut().clear());
    FRAME_SHIFTS.with(|m| m.borrow_mut().clear());
        assert!(rename("serial", 1, 7).is_ok() && rename("serial", 2, 8).is_ok() && rename("serial", 1, 7).is_ok());
        assert!(rename("serial", 1, 8).is_err(), "A's 1 is B's 7 already");
        assert!(rename("serial", 3, 7).is_err(), "B's 7 is A's 1 already");
        assert!(rename("serial", 3, 3).is_ok());
    }

    #[test]
    fn moved_pairs_pair_one_key_in_matched_segments() {
        // (A: x p q, B: p q x', segment 0 throughout; x and x' one key: paired; y only in A, in a segment B does not have)
        let (ka, kb) = ([7, 1, 2, 9], [1, 2, 7]);
        let (sa, sb) = ([0, 0, 0, 1], [0, 0, 0]);
        assert_eq!(moved_pairs(&ka, &kb, &sa, &sb, &[(1, 0), (2, 1)]), vec![(0, 2)]);
    }

    /// Draws of program 9 around one of program 8, each with its count and its block's hash, under the depth state `ds`
    fn ordered_frame(first: (u32, u32), last: (u32, u32), ds: &str) -> Frame {
        let draw = |p: u32, (n, h): (u32, u32)| format!("prog {p} 1\nubo 0 0 1000+4#{h:x}\ndraw tris 0 {n} i1 b0\n");
        let text = format!(
            "dlist 1 present 1\ns 0 q1\nl 1 job key=0\nrt 1 c0=x42:0.0 d=x43:0.0\nds {ds} s0 8,8 1,1,1 1,1,1\n{}{}{}e\np 8 0:aa\np 9 0:bb\n\
             pu 8 0 tex=- smp=- img=- imgw=- ubo=0:4 ssbo=- ssbow=- pc=0 va=-\npu 9 0 tex=- smp=- img=- imgw=- ubo=0:4 ssbo=- ssbow=- pc=0 va=-\n",
            draw(9, first),
            draw(8, (5, 5)),
            draw(9, last)
        );
        Frame::parse(Path::new("f"), &text, None)
    }

    /// Rule order: two draws that traded places round a third are no difference and are counted; a changed word in one of
    /// them, or a draw whose place decides the picture, is still one, and so is any trade without --rules
    #[test]
    fn order_takes_only_draws_that_trade_places_and_commute() {
        const DEPTH: &str = "t1 w1 f2";
        const NO_DEPTH: &str = "t0 w0 f8";
        let (p, q, changed) = ((3, 1), (6, 2), (3, 7));
        let count = |a: &Frame, b: &Frame| {
            rules_report();
            let d = diff_counts(a, b, &[], true).unwrap();
            (d, EXPLAINED.with(|e| e.borrow().get("order").copied().unwrap_or(0)))
        };
        let a = ordered_frame(p, q, DEPTH);
        assert_eq!(count(&a, &ordered_frame(q, p, DEPTH)), ((0, 0, 2), 0));
        RULES_ON.with(|r| r.set(true));
        let traded = count(&a, &ordered_frame(q, p, DEPTH));
        let word = count(&a, &ordered_frame(q, changed, DEPTH));
        let decides = count(&ordered_frame(p, q, NO_DEPTH), &ordered_frame(q, p, NO_DEPTH));
        rules_report();
        RULES_ON.with(|r| r.set(false));
        assert_eq!(traded, ((0, 0, 0), 2));
        assert_eq!(word, ((0, 0, 1), 1));
        assert_eq!(decides, ((0, 0, 2), 0));
    }

    /// Rendering enabled again after a condition is how a list begins: a draw after it has the state of the draw before it,
    /// so two that trade places around it are no difference; rendering off is a state
    #[test]
    fn rendering_enabled_again_is_the_state_a_list_begins_with() {
        let text = "dlist 1 present 1\ns 0 q1\nl 1 job key=0\nrt 1 c0=x42:0.0 d=-\ndraw tris 0 3 i1 b0\ncond 1 a0\nren 1\ndraw tris 0 4 i1 b0\n\
                    cond 1 b0\ndraw tris 0 5 i1 b0\nren 0\ndraw tris 0 6 i1 b0\ne\n";
        let f = Frame::parse(Path::new("f"), text, None);
        let of = |i: usize, k: &str| f.st(&f.actions[i]).get(k).map(str::to_string);
        assert_eq!((of(0, "ren"), of(0, "cond")), (None, None));
        assert_eq!((of(1, "ren"), of(1, "cond")), (None, None));
        assert_eq!((of(2, "ren"), of(2, "cond").as_deref()), (None, Some("1 b0")));
        assert_eq!((of(3, "ren").as_deref(), of(3, "cond")), (Some("0"), None));
    }

    #[test]
    fn rename_sites_cover_a_strided_rule_to_the_blocks_end() {
        RULES_ON.with(|r| r.set(true));
        let bindless: Vec<usize> = rename_sites("ubo:5:1", 384).into_iter().filter(|s| s.0 == "bindless").map(|s| s.1).collect();
        assert_eq!(bindless, (0..384).step_by(4).collect::<Vec<_>>());
        assert_eq!(rename_sites("ubo:0:1", 256), vec![("serial", 0x4c), ("rowid", 0xe0), ("index", 0x38)]);
        RULES_ON.with(|r| r.set(false));
        assert!(rename_sites("ubo:5:1", 384).is_empty());
    }

    #[test]
    fn turf_stack_takes_the_games_stack_address_against_libs_zero() {
        RULES_ON.with(|r| r.set(true));
        let mem = [(0x7f00_0000_0000u64, 0x1_0000_0000u64)];
        let mut a = vec![0u8; 5120];
        let b = vec![0u8; 5120];
        a[0x40..0x48].copy_from_slice(&0x7f00_1234_5678u64.to_le_bytes());
        a[0x48..0x50].copy_from_slice(&0x5555_0000_0065u64.to_le_bytes());
        for off in [0x40, 0x44, 0x48, 0x4c] {
            assert_eq!(turf_stack_rule(5120, &mem, &a, &b, off), Some("turf-stack"), "{off:#x}");
        }
        assert_eq!(turf_stack_rule(4096, &mem, &a, &b, 0x40), None, "another block");
        let mut other = a.clone();
        other[0x50..0x58].copy_from_slice(&0x7f00_1234_5678u64.to_le_bytes());
        assert_eq!(turf_stack_rule(5120, &mem, &other, &b, 0x50), None, "another word");
        let mut unmapped = a.clone();
        unmapped[0x40..0x48].copy_from_slice(&0x1234u64.to_le_bytes());
        assert_eq!(turf_stack_rule(5120, &mem, &unmapped, &b, 0x48), None, "the first word no address in A");
        let mut nonzero = b.clone();
        nonzero[0x4c] = 1;
        assert_eq!(turf_stack_rule(5120, &mem, &a, &nonzero, 0x40), None, "not 0 in B");
        RULES_ON.with(|r| r.set(false));
        assert_eq!(turf_stack_rule(5120, &mem, &a, &b, 0x40), None, "rules off");
    }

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
        let a = "dlist 1 present 1\ns 0 q1\nl 1 job key=0\nrt 1 c0=- d=-\ndraw tris 0 3 i1 b0\n! variant being translated\ndraw tris 0 6 i1 b0\nl 2 job key=0\n! not executed: not ended at the call\ndisp 1,1,1\ne\ne\n";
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

    /// Frames read from their records, and from the text they print with the bytes beside its lines (as ounce read
    /// them before it read the records itself): the same text, commands, details and canonical order.
    /// OUNCE_DLIST_FRAMES: frame files, by spaces
    #[test]
    #[ignore]
    fn frames_read_as_the_text_they_print() {
        let paths = std::env::var("OUNCE_DLIST_FRAMES").expect("OUNCE_DLIST_FRAMES: frame files");
        for p in paths.split(' ').filter(|p| !p.is_empty()).map(Path::new) {
            let c = read_capture(p);
            let text = c.text();
            let mut t = dlist_bin::Capture::parse(&text);
            assert_eq!(t.text(), text, "{}", p.display());
            assert_eq!(t.items.len(), c.items.len(), "{}", p.display());
            for (i, j) in t.items.iter_mut().zip(&c.items) {
                i.bytes = j.bytes.clone();
            }
            let (fa, fb) = (Frame::of(p, &c, None), Frame::of(p, &t, None));
            assert_eq!(fa.actions.len(), fb.actions.len(), "{}", p.display());
            for (a, b) in fa.actions.iter().zip(&fb.actions) {
                assert_eq!(fa.line(a), fb.line(b), "{}", p.display());
                assert_eq!(fa.detail(a, &[]), fb.detail(b, &[]), "{}: {}", p.display(), fa.line(a));
            }
            assert_eq!(fa.order(&[]), fb.order(&[]), "{}", p.display());
        }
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

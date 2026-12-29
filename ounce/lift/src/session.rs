//! The lift's stages as values the lift and the patch tools share: the base (the scan of the host's declarations,
//! the image from the dump's exefs, the discovery and the plan) and, for a set of declarations, the patches as the lift
//! reads them (rows resolved to their functions, the replaced functions, the HLE'd functions' facts: `Patches`).

use crate::discover::Discovery;
use crate::eden::{self, Facts};
use crate::callees::Callees;
use crate::export::{Meta, MetaRedirect};
use crate::game::Game;
use crate::image::Image;
use crate::nso::Nso;
use crate::patch::{self, Horizon, PatchSet, Row, Where};
use crate::plan::{self, Plan};
use ounce_core::labels::identifier;
use std::collections::{BTreeMap, BTreeSet, HashMap, HashSet};
use std::path::{Path, PathBuf};

/// where the inputs are
#[derive(Clone)]
pub struct Opts {
    /// the game's folder (games/<game>); no default
    pub game: PathBuf,
    pub root: PathBuf,
    pub exefs: Option<PathBuf>,
    /// the exefs already in memory (a builder's dump); before `exefs`
    pub exefs_files: Option<std::sync::Arc<crate::exefs::Exefs>>,
    pub max_func: usize,
    /// the entries whose f_<entry> calls hos_statecmp_enter and hos_statecmp_leave around the function, whatever it is
    /// (its lifted body, or the tail call of a patch's entry): a statecmp build's (ounce build --statecmp,
    /// libs/src/ounce/ounce_StateCompare.cpp)
    pub wrap: Vec<u64>,
}

impl Default for Opts {
    fn default() -> Opts {
        Opts { game: PathBuf::new(), root: PathBuf::from("."), exefs: None, exefs_files: None, max_func: 0, wrap: Vec::new() }
    }
}

/// the game's exefs: the dump the user's config names for it (ounce_core::config)
pub fn dump_exefs(game: &Game) -> Result<PathBuf, String> {
    Ok(ounce_core::config::Config::load()?.dump(&game.name)?.join("exefs"))
}

/// the C texts of the game (the runtime's and the patches': Game::sources; then its image header, Game::image_symbols,
/// and the boundary's inventory, Game::boundary), as the scan reads them
pub fn host_texts(root: &Path, game: &Game) -> Result<Vec<(String, String)>, String> {
    let mut texts = Vec::new();
    for p in game.sources(root)? {
        let b = crate::input::read(&p).map_err(|e| format!("patch declarations: {}: {e}", p.display()))?;
        texts.push((crate::game::shown(root, &p), String::from_utf8_lossy(&b).into_owned()));
    }
    if let Some(p) = &game.image_symbols {
        let b = crate::input::read(p).map_err(|e| format!("patch declarations: {}: {e}", p.display()))?;
        texts.push((crate::game::shown(root, p), String::from_utf8_lossy(&b).into_owned()));
    }
    // (the inventory's declared column is in the lift's errors only: its key leaves it out, input::View)
    if let Some(p) = &game.boundary {
        let b = crate::input::read_inventory(p).map_err(|e| format!("patch declarations: {}: {e} (the boundary's inventory: ounce build writes it, docs/boundary.md)", p.display()))?;
        texts.push((crate::game::shown(root, p), String::from_utf8_lossy(&b).into_owned()));
    }
    Ok(texts)
}

/// what does not depend on which declarations are read beyond the host's own: the image is built for the host's
/// HLE set
pub struct Base {
    pub game: Game,
    pub opts: Opts,
    /// exefs/main.npdm (gen's image description)
    pub npdm: Vec<u8>,
    /// the host's declarations
    pub ps: PatchSet,
    pub horizon: Horizon,
    /// the symbols the host replaces (HLE, PATCH_ANSWER)
    pub implemented: BTreeSet<String>,
    pub hle: BTreeSet<String>,
    pub stubbed: BTreeSet<String>,
    /// the image's SDK version, and how many declarations of other SDKs the scan's set left out
    pub sdk: ((u32, u32, u32), usize),
    /// the image, the word patches applied
    pub img: Image,
    /// {pc: the game's word} of the word patches applied to img
    pub original: BTreeMap<u64, u32>,
    pub facts: Facts,
    /// the image's entries and those ADR / ADRP+ADD form outside unwind-covered code
    pub entries: Vec<u64>,
    pub plan: Plan,
    /// {address: label} of the game's label file (GUEST_FN and IMAGE_FN names)
    pub labels: BTreeMap<u64, String>,
    /// discovery counts for the lift's report: (functions, jump tables, on their index, PLT stubs, setjmp owners,
    /// rounds)
    pub found: (usize, usize, usize, usize, usize, usize),
    pub times: Times,
}

#[derive(Default, Clone, Copy)]
pub struct Times {
    pub scan: f64,
    pub load: f64,
    pub build: f64,
    pub image: f64,
    pub discovery: f64,
}

impl Base {
    /// the scan, the image, the discovery and the plan
    pub fn new(o: &Opts) -> Result<Base, String> {
        let t0 = std::time::Instant::now();
        if o.game.as_os_str().is_empty() {
            return Err("no game: pass --game games/<game>".into());
        }
        let game = Game::load(&o.game)?;
        let mut ps = patch::scan_texts(&host_texts(&o.root, &game)?)?;
        let horizon = Horizon::load(&o.root)?;
        let mut times = Times { scan: t0.elapsed().as_secs_f64(), ..Times::default() };
        let read;
        let exefs: &crate::exefs::Exefs = match (&o.exefs_files, &o.exefs) {
            (Some(f), _) => f,
            (None, Some(e)) => {
                read = crate::exefs::Exefs::read_dir(e)?;
                &read
            }
            (None, None) => {
                read = crate::exefs::Exefs::read_dir(&dump_exefs(&game)?)?;
                &read
            }
        };
        game.check_exefs(exefs)?;
        let npdm = exefs.get("main.npdm")?.to_vec();
        let mods: Vec<Nso> = crate::nso::load_exefs(exefs)?;
        let sdk = eden::sdk_version(&mods)?;
        let sdk = (sdk, ps.for_sdk(sdk.0));
        let implemented: BTreeSet<String> = ps.hle_symbols();
        let (hle, stubbed) = eden::hle_set(&mods, &implemented, &horizon.os_namespaces)?;
        times.load = t0.elapsed().as_secs_f64() - times.scan;
        let (mut img, facts) = eden::build(mods, &hle, &stubbed)?;
        let original = patch::apply_words(&mut img, &ps.words)?;
        times.build = t0.elapsed().as_secs_f64() - times.load - times.scan;
        let spans = img.fde_spans(&facts.eh_frame_hdr);
        let mut entries = facts.entries.clone();
        let have: HashSet<u64> = entries.iter().copied().collect();
        entries.extend(img.code_address_refs(&spans).into_iter().filter(|&e| img.in_code(e) && !have.contains(&e)));
        times.image = t0.elapsed().as_secs_f64();
        let hot: HashSet<u64> = game.hot_list()?.into_iter().collect();
        let labels = game.labels()?;
        let parts = Inputs { game, npdm, ps, horizon, implemented, hle, stubbed, sdk, img, original, facts, entries, hot, labels };
        Ok(Base::of(parts, o, times))
    }

    /// the discovery and the plan over the inputs
    fn of(i: Inputs, o: &Opts, mut times: Times) -> Base {
        let td = std::time::Instant::now();
        let (plan, found) = {
            let mut d = Discovery::new(&i.img, &i.entries, &i.facts.names, &i.horizon.setjmp_names, i.facts.eh_starts.clone());
            d.discover(o.max_func);
            times.discovery = td.elapsed().as_secs_f64();
            let found = (d.funcs.len(), d.jt.len(), d.jt_index.len(), d.plt.len(), d.setjmp_owner.len(), d.rounds as usize + 1);
            let mut plan = Plan::new(&d, &i.img, &i.hot);
            plan.longjmp = i.facts.names.iter().filter(|(_, n)| i.horizon.longjmp_names.contains(n)).map(|(a, _)| *a).collect();
            plan.longjmp.sort_unstable();
            plan.longjmp.dedup();
            plan.setjmp = i.facts.names.iter().filter(|(_, n)| i.horizon.setjmp_names.contains(n)).map(|(a, _)| *a).collect();
            plan.setjmp.sort_unstable();
            plan.setjmp.dedup();
            (plan, found)
        };
        let Inputs { game, npdm, ps, horizon, implemented, hle, stubbed, sdk, img, original, facts, entries, labels, .. } = i;
        Base { game, opts: o.clone(), npdm, ps, horizon, implemented, hle, stubbed, sdk, img, original, facts, entries, plan, labels, found, times }
    }

    /// a base of synthetic code: (entry, words) functions in one module, the declarations of texts, no hooks (the
    /// tools' tests)
    pub fn synthetic(code: &[(u64, Vec<u32>)], texts: &[(String, String)], root: &Path) -> Result<Base, String> {
        Base::synthetic_named(code, &[], texts, root)
    }

    /// synthetic, with the symbols of some of its functions (setjmp and longjmp are known by theirs)
    pub fn synthetic_named(code: &[(u64, Vec<u32>)], names: &[(u64, String)], texts: &[(String, String)], root: &Path) -> Result<Base, String> {
        use crate::image::Segment;
        let lo = code.iter().map(|c| c.0).min().ok_or("no code")? & !0xFFF;
        let hi = code.iter().map(|c| c.0 + 4 * c.1.len() as u64).max().unwrap();
        let hi = (hi + 0xFFF) & !0xFFF;
        let mut mem = vec![0u8; (hi - lo) as usize];
        for (e, ws) in code {
            for (k, w) in ws.iter().enumerate() {
                let at = (e - lo) as usize + 4 * k;
                mem[at..at + 4].copy_from_slice(&w.to_le_bytes());
            }
        }
        let segments = vec![Segment { name: ".text".into(), addr: lo, size: hi - lo }];
        Base::synthetic_image(lo, mem, segments, code.iter().map(|c| c.0).collect(), names, Vec::new(), texts, root)
    }
    /// The same of a linked program (tests/abi.rs): its memory from `lo`, its segments (.text the first), its functions'
    /// entries and the slots a relocation fills
    #[allow(clippy::too_many_arguments)]
    pub fn synthetic_image(
        lo: u64,
        mem: Vec<u8>,
        segments: Vec<crate::image::Segment>,
        mut entries: Vec<u64>,
        names: &[(u64, String)],
        reloc_slots: Vec<u64>,
        texts: &[(String, String)],
        root: &Path,
    ) -> Result<Base, String> {
        use crate::image::Module;
        let hi = lo + mem.len() as u64;
        let code = vec![(segments[0].addr, segments[0].addr + segments[0].size)];
        let module = Module { name: "main".into(), base: lo, size: hi - lo, build_id: String::new(), init: 0, fini: 0, segments, bss: [0, 0] };
        let ps = patch::scan_texts(texts)?;
        let mut img = Image { base: lo, end: hi, mem, modules: vec![module], hooks: Vec::new(), code };
        let original = patch::apply_words(&mut img, &ps.words)?;
        entries.sort_unstable();
        let facts = Facts {
            entries: entries.clone(),
            eh_starts: Vec::new(),
            eh_frame_hdr: Vec::new(),
            names: names.to_vec(),
            init_arrays: Vec::new(),
            exports: Vec::new(),
            unresolved: Vec::new(),
            reloc_slots,
        };
        let game = Game {
            name: "synthetic".into(),
            labels: PathBuf::new(),
            hot: PathBuf::new(),
            identity: crate::game::Identity { build_id: String::new(), main_sha256: String::new() },
            exe: String::new(),
            title: String::new(),
            icon: None,
            patches: Vec::new(),
            image_symbols: None,
            boundary: None,
            local_continuations: Vec::new(),
            assets: Default::default(),
        };
        let horizon = Horizon::load(root)?;
        let implemented = ps.hle_symbols();
        let inputs = Inputs {
            game,
            npdm: Vec::new(),
            ps,
            horizon,
            implemented,
            hle: BTreeSet::new(),
            stubbed: BTreeSet::new(),
            sdk: ((0, 0, 0), 0),
            img,
            original,
            facts,
            entries,
            hot: HashSet::new(),
            labels: BTreeMap::new(),
        };
        let o = Opts { root: root.to_path_buf(), ..Opts::default() };
        Ok(Base::of(inputs, &o, Times::default()))
    }

    /// the lifted function at e: (pcs, words)
    pub fn body(&self, e: u64) -> Option<&plan::PBody> {
        self.plan.bodies.binary_search_by_key(&e, |b| b.entry).ok().map(|k| &self.plan.bodies[k])
    }

    /// the lifted functions whose body holds pc, by entry
    pub fn containing(&self, pc: u64) -> Vec<u64> {
        self.plan
            .bodies
            .iter()
            .filter(|b| !b.pcs.is_empty() && b.pcs[0] <= pc && pc <= b.pcs[b.pcs.len() - 1] && b.pcs.binary_search(&pc).is_ok())
            .map(|b| b.entry)
            .collect()
    }

    /// whether a lifted function starts there
    fn is_entry(&self, a: u64) -> bool {
        self.body(a).is_some_and(|b| b.pcs.first() == Some(&a))
    }

    /// [(where, what is wrong)] of the declarations of ps against the plan: every row's site and checks, every
    /// replaced function (the lift stops on the first)
    pub fn errors(&self, ps: &PatchSet) -> Result<Vec<(Where, String)>, String> {
        let mut out = Vec::new();
        let rows = patch::rows(&ps.sites)?;
        let entry_set: HashSet<u64> = self.plan.entries.iter().copied().collect();
        let mut resolved: Vec<Row> = Vec::new();
        for mut r in rows {
            let hits = self.containing(r.pc);
            if hits.len() != 1 {
                let what = if hits.is_empty() {
                    "no lifted function".to_string()
                } else {
                    "more than one function: ".to_string() + &hits.iter().map(|h| format!("f_{h:08x}")).collect::<Vec<_>>().join(", ")
                };
                out.push((r.at.clone(), format!("{:#x} is in {what}", r.pc)));
                continue;
            }
            r.func = hits[0];
            out.extend(self.row_errors(&r, &entry_set)?.into_iter().map(|m| (r.at.clone(), m)));
            resolved.push(r);
        }
        let (found, ferrs) = patch::func_errors(ps, &|a| self.is_entry(a));
        out.extend(ferrs);
        out.extend(site_errors(&resolved, &found));
        out.extend(self.word_errors(ps, &found));
        out.extend(self.image_names(ps).1);
        out.extend(self.redirect_errors(ps));
        Ok(out)
    }

    /// the PATCH_REDIRECTs against the image: the range in its writable data (not .text or .rodata), each slot a
    /// relocated word that holds the range's address
    pub fn redirect_errors(&self, ps: &PatchSet) -> Vec<(Where, String)> {
        let slots: HashSet<u64> = self.facts.reloc_slots.iter().copied().collect();
        let mut out = Vec::new();
        for r in &ps.redirects {
            if self.img.read(r.addr, r.size).is_none() || self.img.read_only(r.addr, r.size) {
                out.push((r.at.clone(), format!("PATCH_REDIRECT of {:#x}: {} bytes there are not the image's writable data", r.addr, r.size)));
            }
            for &s in &r.slots {
                let word = self.img.read(s, 8).map(|b| u64::from_le_bytes(b.try_into().unwrap()));
                if !slots.contains(&s) || word != Some(r.addr) {
                    let held = word.map_or("nothing".to_string(), |w| format!("{w:#x}"));
                    out.push((r.at.clone(), format!("PATCH_REDIRECT of {:#x}: the slot {s:#x} is no relocated word holding it (it holds {held})", r.addr)));
                }
            }
        }
        out
    }

    /// ps without the declarations Base::errors finds wrong: what the tools analyse while some are being written
    pub fn usable(&self, ps: &PatchSet) -> Result<PatchSet, String> {
        let bad: Vec<Where> = self.errors(ps)?.into_iter().map(|e| e.0).collect();
        let mut ps = ps.clone();
        ps.sites.retain(|d| !bad.contains(&d.at));
        ps.funcs.retain(|d| !bad.contains(&d.at));
        Ok(ps)
    }

    /// one resolved row's errors (probes.errors with the jump tables, and the entries for a before row)
    pub fn row_errors(&self, r: &Row, entry_set: &HashSet<u64>) -> Result<Vec<String>, String> {
        let b = self.body(r.func).ok_or_else(|| format!("{:#x}: no lifted function", r.func))?;
        let (jt, ents) = match (r.value, r.mode.as_str()) {
            (false, "before") => (Some(&self.plan.jt), Some(entry_set)),
            (false, "instead") => (Some(&self.plan.jt), None),
            _ => (None, None),
        };
        patch::errors(r, &b.pcs, &b.words, self.original.get(&r.pc).copied(), jt, ents)
    }

    /// the word patches' errors against the plan: each in one lifted function, a skip's target in the same one, and
    /// that function's body run (no GUEST_REPLACE replaces it). A set other than the one this base's image
    /// was patched with is an error too: a word patch needs a new base
    fn word_errors(&self, ps: &PatchSet, funcs: &BTreeMap<u64, &patch::Func>) -> Vec<(Where, String)> {
        let mut out = Vec::new();
        for w in &ps.words {
            if !self.ps.words.iter().any(|a| a.pc == w.pc && a.new == w.new) {
                out.push((w.at.clone(), format!("{} at {:#x}: not in the image this lift was built with", w.kind, w.pc)));
                continue;
            }
            let hits = self.containing(w.pc);
            if hits.len() != 1 {
                out.push((w.at.clone(), format!("{} at {:#x}: in {} lifted functions, not one", w.kind, w.pc, hits.len())));
                continue;
            }
            let f = hits[0];
            if let Some(to) = w.to.filter(|&t| !self.containing(t).contains(&f)) {
                out.push((w.at.clone(), format!("PATCH_SKIP at {:#x}: {to:#x} is not in its function f_{f:08x}", w.pc)));
            }
            if let Some(p) = funcs.get(&f).filter(|p| !p.orig) {
                out.push((w.at.clone(), format!("{} at {:#x}: f_{f:08x} is replaced by {} at {}:{} without orig: its body never runs", w.kind, w.pc, p.kind, p.at.0, p.at.1)));
            }
        }
        out
    }

    /// the patches of ps as the lift reads them; the first error stops (Base::errors lists them all)
    pub fn patches(&self, ps: &PatchSet) -> Result<Patches, String> {
        let answer_list = ps.answers();
        let answers: Vec<(u64, String, u64)> =
            self.img.hooks.iter().filter_map(|h| answer_list.iter().find(|a| a.0 == h.sym).map(|a| (h.addr, h.sym.clone(), a.1))).collect();
        let mut rows = patch::rows(&ps.sites)?;
        {
            let bodies: Vec<(u64, &[u64])> = self.plan.bodies.iter().map(|b| (b.entry, &b.pcs[..])).collect();
            patch::resolve(&mut rows, &bodies)?;
            let entry_set: HashSet<u64> = self.plan.entries.iter().copied().collect();
            for r in &rows {
                if let Some(e) = self.row_errors(r, &entry_set)?.first() {
                    return patch::fail(&r.at, e);
                }
            }
        }
        let found = patch::check_funcs(ps, &|a| self.is_entry(a))?;
        if let Some((w, m)) = site_errors(&rows, &found).first() {
            return patch::fail(w, m);
        }
        if let Some((w, m)) = self.word_errors(ps, &found).first() {
            return patch::fail(w, m);
        }
        let (names, errs) = self.image_names(ps);
        if let Some((w, m)) = errs.first() {
            return patch::fail(w, m);
        }
        if let Some((w, m)) = self.redirect_errors(ps).first() {
            return patch::fail(w, m);
        }
        let (values, at_rows) = patch::meta_rows(&rows);
        let h = &self.horizon;
        let meta = Meta {
            format: 5,
            commit: String::new(),
            verify: false,
            answers: answer_list.clone(),
            image_sha256: String::new(),
            hle_symbols: ps.hle_symbols().into_iter().collect(),
            os_namespaces: h.os_namespaces.clone(),
            setjmp_names: h.setjmp_names.clone(),
            part_insns: plan::PART_INSNS,
            values,
            rows: at_rows,
            func_names: patch::func_names(&found),
            redirects: ps.redirects.iter().map(|r| MetaRedirect { addr: r.addr, size: r.size, cell: r.cell.clone(), slots: r.slots.clone() }).collect(),
        };
        let continuations: HashMap<u64, u32> = self.game.local_continuations.iter().copied().collect();
        let mut parts = plan::parts(&self.plan, &meta, &self.img, &continuations);
        let funcs: Vec<u64> = found.keys().copied().collect();
        let svcs: Vec<(u32, u32, u32)> = ps.svcs.values().map(|s| (s.number, s.inputs, s.results)).collect();
        let merges = crate::merge::find(&parts.parts);
        for (c, n) in parts.census.iter_mut().zip(crate::merge::apply(&mut parts.parts, &merges)) {
            c.0 += n;
        }
        let callees = Callees {
            plt: self.plan.plt.iter().map(|p| (p.0, p.1)).collect(),
            entries: self.plan.entries.clone(),
            answers: answers.iter().map(|a| (a.0, a.2)).collect(),
            svcs,
        };
        Ok(Patches { meta, parts, answers, rows, funcs, callees, names })
    }

    /// the image header's names, the typed calls and the vtables against the image, the plan and the labels: (what the
    /// lift defines and checks, the errors). A data name lies in the image (its alignment is the compiler's check); a
    /// function's name (IMAGE_FN, GUEST_FN) is a lifted function's entry, and the label file's where that has one, as an
    /// identifier (IMAGE_FN: f_<name>)
    pub fn image_names(&self, ps: &PatchSet) -> (ImageNames, Vec<(Where, String)>) {
        let mut n = ImageNames::default();
        let mut errs: Vec<(Where, String)> = Vec::new();
        let lifted = |a: u64| self.body(a).is_some();
        for d in &ps.data {
            if d.addr < self.img.base || d.addr >= self.img.end {
                errs.push((d.at.clone(), format!("IMAGE_DATA {} at {:#x}: outside the image [{:#x}, {:#x})", d.name, d.addr, self.img.base, self.img.end)));
                continue;
            }
            // (an untyped alias of a function's entry is its bytes, not its code: what the game calls through it, or
            // compares with the code it holds, is the lifted function's host pointer; a typed IMAGE_DATA there is a
            // table of data that only shares the address)
            if d.ty.is_empty() && lifted(d.addr) {
                let label = self.labels.get(&d.addr).map_or_else(|| format!("{:08x}", d.addr), |l| identifier(l));
                errs.push((d.at.clone(), format!("IMAGE_ALIAS {} at {:#x}: a lifted function's entry; its code is IMAGE_FN({:#x}, f_{label}), read as CODE_PTR(f_{label}) (engine::addresses)", d.name, d.addr, d.addr)));
                continue;
            }
            n.data.push((d.name.clone(), d.addr - self.img.base));
        }
        for f in &ps.image_fns {
            if !lifted(f.addr) {
                errs.push((f.at.clone(), format!("IMAGE_FN {} at {:#x}: no lifted function's entry", f.name, f.addr)));
            } else if let Some(l) = self.labels.get(&f.addr).map(|l| identifier(l)).filter(|l| f.name.strip_prefix("f_") != Some(l)) {
                errs.push((f.at.clone(), format!("IMAGE_FN {} at {:#x}: the label file names it f_{l}", f.name, f.addr)));
            } else {
                n.fns.entry(f.addr).or_default().push(f.name.clone());
            }
        }
        for g in ps.guest_fns.iter().filter(|g| g.addr.is_some()) {
            let a = g.addr.unwrap();
            if !lifted(a) {
                errs.push((g.at.clone(), format!("GUEST_FN {} at {a:#x}: no lifted function's entry", g.name)));
            } else if let Some(l) = self.labels.get(&a).map(|l| identifier(l)).filter(|l| *l != g.name) {
                errs.push((g.at.clone(), format!("GUEST_FN {} at {a:#x}: the label file names it {l}", g.name)));
            } else {
                let alias = format!("hos_guest_0x{a:08x}");
                let names = n.fns.entry(a).or_default();
                if !names.contains(&alias) {
                    names.push(alias);
                }
            }
        }
        for g in &ps.game_fns {
            let a = g.addr.unwrap();
            let what = format!("{} {} (f_{a:08x})", g.kind, g.name);
            if !lifted(a) {
                errs.push((g.at.clone(), format!("{what}: no lifted function's entry")));
            }
        }
        if !ps.virtual_slots.is_empty() || !ps.slot_holds.is_empty() {
            // (what no class owns, which counts for no derivation: an HLE'd entry, libc++abi's pure virtual stand-in)
            let hooked: HashSet<u64> = self.img.hooks.iter().map(|h| h.addr)
                .chain(self.labels.iter().filter(|(_, l)| l.as_str() == "std_cxa_pure_virtual").map(|(a, _)| *a))
                .collect();
            let tables = self.image_vtables();
            // (the relocated words and the HLE'd entries, once: a vtable is read a slot at a time)
            let slots: HashSet<u64> = self.facts.reloc_slots.iter().copied().collect();
            let img_hooks: HashSet<u64> = self.img.hooks.iter().map(|h| h.addr).collect();
            // (each class's vtable and the image's vtables derived from it, once a class: many slots name one class)
            let mut classes: HashMap<u64, (Vec<u64>, Vec<usize>)> = HashMap::new();
            let mut class = |vt: u64| -> (Vec<u64>, Vec<usize>) {
                classes
                    .entry(vt)
                    .or_insert_with(|| {
                        let own = self.vtable_at(vt, &slots, &img_hooks);
                        let derived = tables.iter().enumerate().filter(|(_, (at, t))| *at != vt && derives(t, &own, &hooked)).map(|(i, _)| i).collect();
                        (own, derived)
                    })
                    .clone()
            };
            // (a class test: the function in that slot of the class's vtable or of one derived from it)
            for (g, slot, held) in &ps.slot_holds {
                let (vt, k) = (g.addr.unwrap(), (*slot / 8) as usize);
                let (own, derived) = class(vt);
                let what = format!("GUEST_VIRTUAL_IS {} ({vt:#x} + {slot:#x})", g.name);
                if k >= own.len() {
                    errs.push((g.at.clone(), format!("{what}: outside the vtable, {:#x} bytes of code pointers", 8 * own.len())));
                } else if own[k] != *held && !derived.iter().map(|&i| &tables[i].1).any(|t| t.len() > k && t[k] == *held) {
                    errs.push((g.at.clone(), format!("{what}: neither the vtable nor one derived from it holds {held:#x} there")));
                }
            }
            for (g, slot) in &ps.virtual_slots {
                let (vt, k) = (g.addr.unwrap(), (*slot / 8) as usize);
                let what = format!("GUEST_VIRTUAL {} ({vt:#x} + {slot:#x})", g.name);
                // (the named vtable: its code pointers from its address on)
                let (own, derived_tables) = class(vt);
                if k >= own.len() {
                    errs.push((g.at.clone(), format!("{what}: outside the vtable, {:#x} bytes of code pointers", 8 * own.len())));
                    continue;
                }
                // (an abstract class's slot holds libc++abi's stand-in, which aborts: no function a call reaches)
                let pure = |f: u64| self.labels.get(&f).is_some_and(|l| l == "std_cxa_pure_virtual");
                let derived: Vec<u64> = derived_tables.iter().map(|&i| &tables[i].1).filter(|t| t.len() > k).map(|t| t[k]).collect();
                if !derived.iter().chain([&own[k]]).any(|&f| lifted(f) && !pure(f)) {
                    errs.push((g.at.clone(), format!("{what}: holds {:#x} and {} derived vtables none either: no lifted function", own[k], derived.len())));
                }
            }
        }
        (n, errs)
    }

    /// the code pointers of a vtable from its address on: relocated words that each hold a lifted function's entry or an
    /// HLE'd one (a pure virtual function's stand-in)
    fn vtable_at(&self, at: u64, slots: &HashSet<u64>, hooked: &HashSet<u64>) -> Vec<u64> {
        let word = |a: u64| self.img.read(a, 8).map(|b| u64::from_le_bytes(b.try_into().unwrap()));
        let mut out = Vec::new();
        while let Some(w) = slots.contains(&(at + 8 * out.len() as u64)).then(|| word(at + 8 * out.len() as u64)).flatten() {
            if self.body(w).is_none() && !hooked.contains(&w) {
                break;
            }
            out.push(w);
        }
        out
    }

    /// the image's vtables: each run of relocated words that hold a function's entry (lifted or HLE'd), by its first
    /// word's address. A primary vtable's offset to the top and its type word break the runs apart (Itanium C++ ABI 2.5.2),
    /// and so does an address the code forms: a table of functions the code names (a cull template's entries) placed
    /// right after a vtable starts a run of its own
    fn image_vtables(&self) -> Vec<(u64, Vec<u64>)> {
        let hooked: HashSet<u64> = self.img.hooks.iter().map(|h| h.addr).collect();
        let named: HashSet<u64> = self.img.data_address_refs().into_iter().collect();
        let mut slots = self.facts.reloc_slots.clone();
        slots.sort_unstable();
        slots.dedup();
        let mut out: Vec<(u64, Vec<u64>)> = Vec::new();
        let mut last = 0u64;
        for a in slots {
            let Some(w) = self.img.read(a, 8).map(|b| u64::from_le_bytes(b.try_into().unwrap())) else { continue };
            if self.body(w).is_none() && !hooked.contains(&w) {
                continue;
            }
            match out.last_mut() {
                Some((_, t)) if last + 8 == a && !named.contains(&a) => t.push(w),
                _ => out.push((a, vec![w])),
            }
            last = a;
        }
        out
    }
}

/// a set of declarations as the lift reads them
pub struct Patches {
    pub meta: Meta,
    pub parts: plan::Parts,
    /// (address, symbol, value) of the answered functions
    pub answers: Vec<(u64, String, u64)>,
    /// the rows, each resolved to its function
    pub rows: Vec<Row>,
    /// the replaced functions' entries
    pub funcs: Vec<u64>,
    /// what the lift knows of a call's target
    pub callees: Callees,
    /// the image header's names and the typed calls
    pub names: ImageNames,
}

/// what the lift defines for the image header and the typed calls
#[derive(Default, Debug, Clone)]
pub struct ImageNames {
    /// (name, offset in the image): hos_image.ll's aliases
    pub data: Vec<(String, u64)>,
    /// {entry: names}: aliases of f_<entry> in its partition (IMAGE_FN's f_<label>, GUEST_FN's hos_guest_0x<entry>)
    pub fns: BTreeMap<u64, Vec<String>>,
}

/// whether vtable t is one derived from base (as the image's vtables show it, without the class hierarchy): at least as
/// long, and the same function in at least two of base's slots and in at least half of them (a derived class overrides
/// some and inherits the rest; an HLE'd entry, a pure virtual function's stand-in, counts for neither)
pub fn derives(t: &[u64], base: &[u64], hooked: &HashSet<u64>) -> bool {
    if t.len() < base.len() {
        return false;
    }
    let own = base.iter().filter(|f| !hooked.contains(f)).count();
    let same = base.iter().zip(t).filter(|(b, w)| b == w && !hooked.contains(b)).count();
    same >= 2 && 2 * same >= own
}

/// what the discovery and the plan are made from
struct Inputs {
    game: Game,
    npdm: Vec<u8>,
    ps: PatchSet,
    horizon: Horizon,
    implemented: BTreeSet<String>,
    hle: BTreeSet<String>,
    stubbed: BTreeSet<String>,
    sdk: ((u32, u32, u32), usize),
    img: Image,
    original: BTreeMap<u64, u32>,
    facts: Facts,
    entries: Vec<u64>,
    hot: HashSet<u64>,
    labels: BTreeMap<u64, String>,
}

/// the sites (PATCH_AT, the probes) in a function replaced without orig (libs' GUEST_REPLACE, through the
/// boundary's inventory): its body never runs, nor the site's patch with it. The replacement asks for what the patch
/// did at the same place instead (a host call, as gsys::SystemTask::Prepare asks for the render target pool's size)
fn site_errors(rows: &[Row], funcs: &BTreeMap<u64, &patch::Func>) -> Vec<(Where, String)> {
    rows.iter()
        .filter_map(|r| {
            let p = funcs.get(&r.func).filter(|p| !p.orig)?;
            Some((r.at.clone(), format!("{:#x}: f_{:08x} is replaced by {} at {}:{} without orig: its body never runs, nor this patch (the replacement asks for it at the same place)", r.pc, r.func, p.kind, p.at.0, p.at.1)))
        })
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    /// mov w0, #0x100; ret
    const F: u64 = 0x8000_1000;

    fn base(texts: &[(&str, &str)]) -> Base {
        let root = PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../..");
        let texts: Vec<(String, String)> = texts.iter().map(|(a, b)| (a.to_string(), b.to_string())).collect();
        let mut b = Base::synthetic(&[(F, vec![0x5280_2000, 0xd65f_03c0])], &texts, &root).unwrap();
        b.labels.insert(F, "t_get".into());
        b
    }

    #[test]
    fn image_names_against_the_image_and_the_labels() {
        let b = base(&[
            ("g/i.h", "IMAGE_DATA(0x80001004, uint32_t, g_w);\nIMAGE_FN(0x80001000, f_t_get);\nIMAGE_DATA(0x80001000, const uint64_t, t_vtbl);"),
            ("g/p.c", "GUEST_FN(0x80001000, w0, t_get);"),
        ]);
        let (n, errs) = b.image_names(&b.ps);
        assert_eq!(n.data, vec![("g_w".to_string(), 4), ("t_vtbl".to_string(), 0)]);
        assert_eq!(n.fns[&F], vec!["f_t_get".to_string(), "hos_guest_0x80001000".to_string()]);
        assert!(errs.is_empty(), "{errs:?}");
        let b = base(&[("g/i.h", "IMAGE_DATA(0x90000000, uint32_t, g_w);\nIMAGE_FN(0x80001000, f_other);\nIMAGE_FN(0x80001004, f_mid);"), ("g/p.c", "GUEST_FN(0x80001000, w0, other);")]);
        let errs: Vec<String> = b.image_names(&b.ps).1.into_iter().map(|e| e.1).collect();
        assert!(errs[0].contains("outside the image"), "{errs:?}");
        assert!(errs[1].contains("the label file names it f_t_get"), "{errs:?}");
        assert!(errs[2].contains("no lifted function's entry"), "{errs:?}");
        assert!(errs[3].contains("GUEST_FN other at 0x80001000: the label file names it t_get"), "{errs:?}");
        // (an untyped alias of a function's entry is an error; of data inside the image, or typed at the entry, not)
        let b = base(&[("g/i.h", "IMAGE_ALIAS(0x80001000, s_code);\nIMAGE_ALIAS(0x80001004, s_mid);\nIMAGE_DATA(0x80001000, const uint64_t, t_vtbl);")]);
        let (n, errs) = b.image_names(&b.ps);
        let errs: Vec<String> = errs.into_iter().map(|e| e.1).collect();
        assert!(errs.len() == 1 && errs[0].contains("IMAGE_ALIAS s_code at 0x80001000: a lifted function's entry") && errs[0].contains("IMAGE_FN(0x80001000, f_t_get)"), "{errs:?}");
        assert_eq!(n.data, vec![("s_mid".to_string(), 4), ("t_vtbl".to_string(), 0)]);
    }

    #[test]
    fn a_typed_call_is_of_a_lifted_function() {
        let inv = "kind\tlabel\taddress\tresult\tregisters\tstack\tsymbol\tsignature\tdeclared\nguest_call\tt_get\t0x80001000\tx0\tx0\t0\tT::Get\tvoid *(void *)\tt.h:1\n";
        let b = base(&[("g/boundary.tsv", inv)]);
        let (n, errs) = b.image_names(&b.ps);
        assert!(errs.is_empty() && n.fns.is_empty(), "{errs:?} {:?}", n.fns);
        // (a function the image header names too)
        let named = base(&[("g/i.h", "IMAGE_FN(0x80001000, f_t_get);"), ("g/boundary.tsv", inv)]);
        assert_eq!(named.image_names(&named.ps).0.fns[&F], vec!["f_t_get".to_string()]);
        let errs = base(&[("g/boundary.tsv", &inv.replace("0x80001000", "0x80001004"))]);
        assert!(errs.image_names(&errs.ps).1[0].1.contains("GUEST_CALL t_get (f_80001004): no lifted function's entry"));
    }

    #[test]
    fn virtual_slots_in_the_vtable_and_those_derived_from_it() {
        // (functions F1..F4; vtables V = [F1, F2, F3], W derived from it = [F1, F2, F4, F1] (slot 0x10 overridden), U
        // unrelated = [F3, F4], each word relocated)
        let f = |k: u64| 0x8000_1000 + 0x10 * k;
        let words = |fs: &[u64]| fs.iter().flat_map(|a| [*a as u32, (*a >> 32) as u32]).collect::<Vec<u32>>();
        let (v, w, u) = (0x8000_3000u64, 0x8000_3040u64, 0x8000_3080u64);
        let mut code: Vec<(u64, Vec<u32>)> = (0..4).map(|k| (f(k), vec![0xd65f_03c0])).collect();
        code.extend([(v, words(&[f(0), f(1), f(2)])), (w, words(&[f(0), f(1), f(3), f(0)])), (u, words(&[f(2), f(3)]))]);
        let row = |slot: &str| format!("kind\tlabel\taddress\tresult\tregisters\tstack\tsymbol\tsignature\tdeclared\nvirtual\tvt_v+{slot}\t0x80003000\tnone\tx0\t0\tT::Run\tvoid()\tt.h:1\n");
        let make = |inv: &str| {
            let root = PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../..");
            let mut b = Base::synthetic(&code, &[("g/boundary.tsv".into(), inv.to_string())], &root).unwrap();
            b.facts.reloc_slots = [(v, 3), (w, 4), (u, 2)].iter().flat_map(|(a, n)| (0..*n).map(move |i| a + 8 * i)).collect();
            b
        };
        let b = make(&row("0x10"));
        let (n, errs) = b.image_names(&b.ps);
        assert!(errs.is_empty(), "{errs:?}");
        assert!(n.fns.is_empty());
        // (a slot past the class's vtable: the grass crash's +0x800 where the function was +0x100)
        let b = make(&row("0x800"));
        let errs = b.image_names(&b.ps).1;
        assert!(errs.len() == 1 && errs[0].1.contains("vt_v+0x800 (0x80003000 + 0x800): outside the vtable, 0x18 bytes of code pointers"), "{errs:?}");
        // (the derived vtables: at least as long, two and half of the base's functions in the same slots)
        let none = HashSet::new();
        assert!(derives(&[1, 2, 4, 1], &[1, 2, 3], &none) && !derives(&[3, 4], &[1, 2, 3], &none) && !derives(&[1, 5, 6], &[1, 2, 3], &none));
        assert!(!derives(&[1, 2], &[1, 2, 3], &none));
        // (an abstract class's: its pure virtual stand-ins in the same slots make no derivation)
        let pure = HashSet::from([9]);
        assert!(!derives(&[7, 8, 9, 9, 9], &[1, 2, 9, 9, 9], &pure) && derives(&[1, 2, 9, 9, 9], &[1, 2, 9, 9, 9], &pure));
        // (a class test: the slot of a derived vtable holds the function; another function in no vtable of the class)
        let is = |held: &str| format!("kind\tlabel\taddress\tresult\tregisters\tstack\tsymbol\tsignature\tdeclared\nvirtual_is\tvt_v+0x10=t_held\t0x80003000\tw0\tx0\t0\tT::IsHeld\tbool() const\tt.h:2\nname\tt_held\t{held}\tw0\tx0\t0\tT::IsHeld\tbool() const\tt.h:2\n");
        let b = make(&is("0x80001030"));
        let (n, errs) = b.image_names(&b.ps);
        assert!(errs.is_empty() && n.fns.is_empty(), "{errs:?} {:?}", n.fns);
        let b = make(&is("0x80001000"));
        let errs = b.image_names(&b.ps).1;
        assert!(errs.len() == 1 && errs[0].1.contains("neither the vtable nor one derived from it holds 0x80001000 there"), "{errs:?}");
    }
}

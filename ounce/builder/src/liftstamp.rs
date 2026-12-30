//! The whole lift's stamp: `ounce build` lifts the game again only when something the lift reads changed. A lift
//! that ran records every file it read (ounce_lift::input) and what each held; the build writes them, with the modules
//! it compiled and the files it wrote, to the object folder's `lift.stamp`. The next build reuses those modules while
//!
//! - the key of what is not a file is the same: the stamp's format, the compiler (LLVM's version, the recipes), the
//!   lift's options (the game, the checkout, the exefs folder, the wrapped entries, ...) and the environment variables
//!   the lift reads;
//! - every file read holds what it held: the game description, the patches and the runtime's sources, the image header
//!   and the boundary's inventory, the hot list, the labels, the Horizon facts, the dump's exefs modules (and those that
//!   were not there are still not there), and this program's own executable and LLVM libraries, which hold the lifter
//!   and the compile's recipes. A file whose size, times and inode are the ones recorded is taken as unchanged (its
//!   change time moves with every write); another is read and its SHA-1 compared;
//! - every file the lift and the compile wrote (the objects, image.bin, the RE tools' files) is the one written.
//!
//! The first thing that differs is named, and the build lifts. The stamp is removed before a lift and written only after
//! one that succeeded, and only when no input changed while the lift ran. Remove it to make the next build lift.

use ounce_lift::input::{Ident, View};
use sha1::{Digest, Sha1};
use std::path::{Path, PathBuf};

const HEAD: &str = "ounce lift stamp 1";

/// A module the lift made: its object's name, its IR's size (the link's order) and its object cache key
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Module {
    pub name: String,
    pub ir: usize,
    pub key: String,
}

/// the key of what is not a file: the parts' names and values, each a line
pub fn fixed(parts: &[(&str, String)]) -> String {
    let mut h = Sha1::new();
    h.update(HEAD.as_bytes());
    for (n, v) in parts {
        h.update((n.len() as u64).to_le_bytes());
        h.update(n.as_bytes());
        h.update((v.len() as u64).to_le_bytes());
        h.update(v.as_bytes());
    }
    hex(&h.finalize())
}

fn hex(b: &[u8]) -> String {
    b.iter().map(|x| format!("{x:02x}")).collect()
}

/// a file's SHA-1, read in pieces
fn sha1_of(p: &Path) -> std::io::Result<String> {
    use std::io::Read;
    let mut f = std::fs::File::open(p)?;
    let mut h = Sha1::new();
    let mut buf = vec![0u8; 1 << 20];
    loop {
        let n = f.read(&mut buf)?;
        if n == 0 {
            break;
        }
        h.update(&buf[..n]);
    }
    Ok(hex(&h.finalize()))
}

/// the files of this process that hold the lifter and the compile: its executable (the running one: /proc/self/exe
/// on Linux, which a rebuild that replaces the file does not change), and the LLVM libraries it maps
pub fn process_files() -> Vec<PathBuf> {
    let mut out = Vec::new();
    #[cfg(target_os = "linux")]
    {
        out.push(PathBuf::from("/proc/self/exe"));
        let maps = std::fs::read_to_string("/proc/self/maps").unwrap_or_default();
        let mut libs: Vec<PathBuf> = maps
            .lines()
            .filter_map(|l| l.split_whitespace().nth(5))
            .filter(|p| p.starts_with('/') && (p.contains("libLLVM") || p.contains("libclang-cpp") || p.contains("liblld")))
            .map(PathBuf::from)
            .collect();
        libs.sort();
        libs.dedup();
        out.extend(libs);
    }
    #[cfg(not(target_os = "linux"))]
    out.extend(std::env::current_exe().ok());
    out
}

/// the key of a file's contents as the lift read it (View): the SHA-1 of its bytes, or of the inventory without its
/// declared column, `nodecl:` before it
fn key_of(p: &Path, view: View) -> std::io::Result<String> {
    match view {
        View::Whole => sha1_of(p),
        View::WithoutDeclared => Ok(format!("{NODECL}{}", hex(&Sha1::digest(view.bytes(&std::fs::read(p)?))))),
    }
}

const NODECL: &str = "nodecl:";

/// the View a stamp's key was made with
fn view_of(key: &str) -> View {
    if key.starts_with(NODECL) { View::WithoutDeclared } else { View::Whole }
}

fn ident_text(i: &Ident) -> String {
    format!("{}\t{}\t{}\t{}\t{}", i.len, i.mtime_ns, i.ctime_ns, i.ino, i.dev)
}

fn parse_ident(f: &[&str]) -> Option<Ident> {
    Some(Ident { len: f[0].parse().ok()?, mtime_ns: f[1].parse().ok()?, ctime_ns: f[2].parse().ok()?, ino: f[3].parse().ok()?, dev: f[4].parse().ok()? })
}

fn shown(p: &Path) -> String {
    p.display().to_string()
}

/// The contents' hashes of the files a stamp records, by path, with the Ident each had: what `write` need not read again
/// (the stamp of the last lift, read before it is removed for the next one)
pub type Known = std::collections::HashMap<PathBuf, (Ident, String)>;

/// The files a stamp records with their Idents and hashes (none when there is no stamp, or it is of another format)
pub fn known(stamp: &Path) -> Known {
    let mut out = Known::new();
    let Ok(text) = std::fs::read_to_string(stamp) else { return out };
    let mut lines = text.lines();
    if lines.next() != Some(HEAD) {
        return out;
    }
    for l in lines {
        let f: Vec<&str> = l.split('\t').collect();
        if f[0] == "in" && f.len() == 8 {
            if let Some(i) = parse_ident(&f[1..6]) {
                out.insert(PathBuf::from(f[7]), (i, f[6].to_string()));
            }
        }
    }
    out
}

/// What the last lift's stamp says it wrote: each file's Ident (the objects among them), and its modules
#[derive(Default)]
pub struct Last {
    pub outs: std::collections::HashMap<PathBuf, Ident>,
    pub modules: Vec<Module>,
}

/// The last stamp's files written and modules (nothing when there is no stamp, or it is of another format)
pub fn last(stamp: &Path) -> Last {
    let mut out = Last::default();
    let Ok(text) = std::fs::read_to_string(stamp) else { return out };
    let mut lines = text.lines();
    if lines.next() != Some(HEAD) {
        return out;
    }
    for l in lines {
        let f: Vec<&str> = l.split('\t').collect();
        match (f[0], f.len()) {
            ("out", 7) => {
                if let Some(i) = parse_ident(&f[1..6]) {
                    out.outs.insert(PathBuf::from(f[6]), i);
                }
            }
            ("mod", 4) => {
                if let Ok(ir) = f[1].parse() {
                    out.modules.push(Module { name: f[3].to_string(), ir, key: f[2].to_string() });
                }
            }
            _ => {}
        }
    }
    out
}

impl Last {
    /// whether `p` is still the object of `name` the last lift wrote, of the cache key `key`
    pub fn holds(&self, p: &Path, name: &str, key: &str) -> bool {
        let same = Ident::of(p).is_some_and(|i| i.telling() && self.outs.get(p) == Some(&i));
        same && self.modules.iter().any(|m| m.name == name && m.key == key)
    }
}

/// The lifter's identity for reuse.rs: the SHA-1 of this executable, the last stamp's when its Ident is the same
pub fn identity(known: &Known) -> String {
    let Some(p) = process_files().into_iter().next() else { return String::new() };
    match (Ident::of(&p), known.get(&p)) {
        (Some(i), Some((k, h))) if i == *k && i.telling() => h.clone(),
        _ => sha1_of(&p).unwrap_or_default(),
    }
}

/// Writes the stamp of a lift that succeeded: `fixed`, the files it read (with the Ident each had when it was read,
/// ounce_lift::input::take, and the process's files), the files it wrote and its modules. Err (and no stamp) when a
/// file read changed since it was read, or a file written is not there. A file whose Ident is the one `known` (the last
/// stamp's) has, and says enough (Ident::telling), keeps that stamp's hash unread, as `check` takes it unread: the
/// executable, its LLVM libraries and the exefs after a lift of a changed declaration
pub fn write(stamp: &Path, fixed: &str, read: &[ounce_lift::input::Read], wrote: &[PathBuf], modules: &[Module], known: &Known) -> Result<(), String> {
    let bad = |p: &Path| p.to_string_lossy().contains(['\t', '\n']);
    if let Some(p) = read.iter().map(|r| &r.0).chain(wrote).find(|p| bad(p)) {
        return Err(format!("{}: a path with a tab or a newline", shown(p)));
    }
    // (the contents, read now, in parallel: then the file's Ident must still be the one of the lift's read)
    let hashed: Vec<Result<Option<String>, String>> = std::thread::scope(|s| {
        let n = std::thread::available_parallelism().map_or(4, |n| n.get()).min(8);
        let chunks: Vec<_> = read.chunks(read.len().div_ceil(n).max(1)).map(|c| {
            s.spawn(move || {
                c.iter()
                    .map(|(p, before, view)| match before {
                        None if Ident::of(p).is_none() => Ok(None),
                        None => Err(format!("{} was made while the lift ran", shown(p))),
                        Some(b) => {
                            let h = match known.get(p) {
                                Some((i, h)) if i == b && b.telling() && view_of(h) == *view => h.clone(),
                                _ => key_of(p, *view).map_err(|e| format!("{}: {e}", shown(p)))?,
                            };
                            if Ident::of(p).as_ref() != Some(b) {
                                return Err(format!("{} changed while the lift ran", shown(p)));
                            }
                            Ok(Some(h))
                        }
                    })
                    .collect::<Vec<_>>()
            })
        }).collect();
        chunks.into_iter().flat_map(|h| h.join().unwrap()).collect()
    });
    let mut s = format!("{HEAD}\nfixed\t{fixed}\n");
    for ((p, before, _), h) in read.iter().zip(hashed) {
        match (before, h?) {
            (Some(i), Some(h)) => s.push_str(&format!("in\t{}\t{h}\t{}\n", ident_text(i), shown(p))),
            _ => s.push_str(&format!("in\t-\t{}\n", shown(p))),
        }
    }
    for p in wrote {
        let i = Ident::of(p).ok_or_else(|| format!("{}: not written", shown(p)))?;
        s.push_str(&format!("out\t{}\t{}\n", ident_text(&i), shown(p)));
    }
    for m in modules {
        if m.name.contains(['\t', '\n']) {
            return Err(format!("a module named {:?}", m.name));
        }
        s.push_str(&format!("mod\t{}\t{}\t{}\n", m.ir, m.key, m.name));
    }
    let tmp = stamp.with_extension("stamp.tmp");
    std::fs::write(&tmp, s).and_then(|_| std::fs::rename(&tmp, stamp)).map_err(|e| format!("{}: {e}", shown(stamp)))
}

/// The modules of the last lift when nothing it reads changed since (and the files it wrote are the ones it wrote);
/// Err: what differs, the first found. A file whose Ident moved but whose contents are the same is taken, and its new
/// Ident written into the stamp, so that the next build need not read it again
pub fn check(stamp: &Path, fixed: &str) -> Result<Vec<Module>, String> {
    let text = std::fs::read_to_string(stamp).map_err(|_| "no stamp of the last lift".to_string())?;
    let mut lines = text.lines();
    if lines.next() != Some(HEAD) {
        return Err("the stamp is of another format".into());
    }
    let mut modules = Vec::new();
    let (mut seen_fixed, mut moved) = (false, false);
    let mut out = String::new();
    out.push_str(HEAD);
    out.push('\n');
    for l in lines {
        let f: Vec<&str> = l.split('\t').collect();
        let broken = || format!("the stamp's line {l:?} is broken");
        match (f[0], f.len()) {
            ("fixed", 2) => {
                if f[1] != fixed {
                    return Err("the lift's options, the compiler or the environment changed".into());
                }
                seen_fixed = true;
            }
            ("in", 3) if f[1] == "-" => {
                if Ident::of(Path::new(f[2])).is_some() {
                    return Err(format!("{} is there now", f[2]));
                }
            }
            ("in", 8) => {
                let (was, p) = (parse_ident(&f[1..6]).ok_or_else(broken)?, Path::new(f[7]));
                let now = Ident::of(p).ok_or_else(|| format!("{} is gone", f[7]))?;
                if now != was || !now.telling() {
                    if key_of(p, view_of(f[6])).map_err(|e| format!("{}: {e}", f[7]))? != f[6] {
                        return Err(format!("{} changed", f[7]));
                    }
                    if now != was {
                        moved = true;
                        out.push_str(&format!("in\t{}\t{}\t{}\n", ident_text(&now), f[6], f[7]));
                        continue;
                    }
                }
            }
            ("out", 7) => {
                let was = parse_ident(&f[1..6]).ok_or_else(broken)?;
                if Ident::of(Path::new(f[6])) != Some(was) {
                    return Err(format!("{}, which the last lift wrote, is not the file it wrote", f[6]));
                }
            }
            ("mod", 4) => modules.push(Module { name: f[3].to_string(), ir: f[1].parse().map_err(|_| broken())?, key: f[2].to_string() }),
            _ => return Err(broken()),
        }
        out.push_str(l);
        out.push('\n');
    }
    if !seen_fixed || modules.is_empty() {
        return Err("the stamp is incomplete".into());
    }
    if moved {
        let tmp = stamp.with_extension("stamp.tmp");
        let _ = std::fs::write(&tmp, out).and_then(|_| std::fs::rename(&tmp, stamp));
    }
    Ok(modules)
}

#[cfg(test)]
mod tests {
    use super::*;

    struct Dir(PathBuf);
    impl Drop for Dir {
        fn drop(&mut self) {
            let _ = std::fs::remove_dir_all(&self.0);
        }
    }

    /// the tests that record reads (ounce_lift::input's recording is the process's) run one at a time
    static SERIAL: std::sync::Mutex<()> = std::sync::Mutex::new(());

    fn dir(name: &str) -> Dir {
        let d = std::env::temp_dir().join(format!("ounce-liftstamp-{name}-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        Dir(d)
    }

    /// a lift of `inputs` recorded as ounce_lift::input records it (missing ones included), its stamp written
    fn lift(d: &Path, inputs: &[PathBuf], fixed_key: &str) -> Vec<Module> {
        ounce_lift::input::record();
        for p in inputs {
            let _ = ounce_lift::input::read(p);
        }
        let read = ounce_lift::input::take();
        let wrote = vec![d.join("lift_0.o"), d.join("image.bin")];
        for w in &wrote {
            std::fs::write(w, b"object").unwrap();
        }
        let modules = vec![Module { name: "lift_0".into(), ir: 42, key: "ab".repeat(20) }];
        write(&d.join("lift.stamp"), fixed_key, &read, &wrote, &modules, &Known::new()).unwrap();
        modules
    }

    fn rewrite(p: &Path, data: &[u8]) {
        // (a new file in its place, as an editor or git writes one; a write within the same tick of the clock is
        // still seen: the inode or the size moves, else the contents are compared)
        let tmp = p.with_extension("new");
        std::fs::write(&tmp, data).unwrap();
        std::fs::rename(&tmp, p).unwrap();
    }

    /// Each input changed makes the next build lift: every file the lift read, its contents changed in place or
    /// replaced, removed; one that was not there, made; the options' key; a file the lift wrote, changed. A file
    /// rewritten with the same contents (a checkout, a touch) does not, and its new Ident is written into the stamp
    #[test]
    fn each_input_changed_lifts_again() {
        let _serial = SERIAL.lock().unwrap_or_else(|e| e.into_inner());
        let d = dir("each");
        let d = d.0.as_path();
        let names = ["game.toml", "boundary.tsv", "patch.c", "labels.txt", "hot_funcs.bin", "main", "exe"];
        let inputs: Vec<PathBuf> = names.iter().map(|n| d.join(n)).chain([d.join("subsdk9")]).collect();
        let fresh = |inputs: &[PathBuf]| {
            for (k, p) in inputs.iter().enumerate().filter(|(_, p)| !p.ends_with("subsdk9")) {
                std::fs::write(p, format!("contents {k}")).unwrap();
            }
            let _ = std::fs::remove_file(d.join("subsdk9"));
        };
        fresh(&inputs);
        let modules = lift(d, &inputs, "k");
        let stamp = d.join("lift.stamp");
        assert_eq!(check(&stamp, "k"), Ok(modules.clone()), "nothing changed");
        assert!(check(&stamp, "other").unwrap_err().contains("options"));
        for p in inputs.iter().filter(|p| !p.ends_with("subsdk9")) {
            // (in place, the same size; after a tick of the file system's clock, which a write within the same tick
            // of the stat before it would not move on a kernel without fine-grained timestamps: make's and Ninja's
            // limit too)
            let was = std::fs::read(p).unwrap();
            std::thread::sleep(std::time::Duration::from_millis(20));
            let mut changed = was.clone();
            *changed.last_mut().unwrap() ^= 1;
            std::fs::write(p, &changed).unwrap();
            let e = check(&stamp, "k").unwrap_err();
            assert!(e.contains(&format!("{} changed", p.display())), "{e}");
            std::thread::sleep(std::time::Duration::from_millis(20));
            std::fs::write(p, &was).unwrap();
            assert_eq!(check(&stamp, "k"), Ok(modules.clone()), "{}: the same contents again", p.display());
            // (replaced)
            rewrite(p, b"another file");
            assert!(check(&stamp, "k").unwrap_err().contains("changed"));
            rewrite(p, &was);
            assert_eq!(check(&stamp, "k"), Ok(modules.clone()));
            std::fs::remove_file(p).unwrap();
            assert!(check(&stamp, "k").unwrap_err().contains("is gone"));
            std::fs::write(p, &was).unwrap();
            assert_eq!(check(&stamp, "k"), Ok(modules.clone()));
        }
        std::fs::write(d.join("subsdk9"), b"a module more").unwrap();
        assert!(check(&stamp, "k").unwrap_err().contains("subsdk9 is there now"));
        std::fs::remove_file(d.join("subsdk9")).unwrap();
        assert_eq!(check(&stamp, "k"), Ok(modules.clone()));
        // (an output changed, or gone)
        std::fs::write(d.join("lift_0.o"), b"other").unwrap();
        assert!(check(&stamp, "k").unwrap_err().contains("lift_0.o, which the last lift wrote"));
        lift(d, &inputs, "k");
        std::fs::remove_file(d.join("image.bin")).unwrap();
        assert!(check(&stamp, "k").unwrap_err().contains("image.bin"));
        // (the stamp gone, or of another format)
        lift(d, &inputs, "k");
        std::fs::write(&stamp, std::fs::read_to_string(&stamp).unwrap().replace(HEAD, "ounce lift stamp 0")).unwrap();
        assert!(check(&stamp, "k").is_err());
        std::fs::remove_file(&stamp).unwrap();
        assert!(check(&stamp, "k").unwrap_err().contains("no stamp"));
    }

    /// A file the lift read that changed before its stamp was written (while the lift ran) leaves no stamp
    #[test]
    fn a_change_during_the_lift_leaves_no_stamp() {
        let _serial = SERIAL.lock().unwrap_or_else(|e| e.into_inner());
        let d = dir("during");
        let d = d.0.as_path();
        let p = d.join("boundary.tsv");
        std::fs::write(&p, b"one").unwrap();
        ounce_lift::input::record();
        let _ = ounce_lift::input::read(&p);
        let read = ounce_lift::input::take();
        // (a file's time is the clock's last tick, up to 16 ms ago on Windows, whose Ident has nothing else)
        std::thread::sleep(std::time::Duration::from_millis(20));
        rewrite(&p, b"two");
        std::fs::write(d.join("lift_0.o"), b"o").unwrap();
        let m = [Module { name: "lift_0".into(), ir: 1, key: "k".into() }];
        let e = write(&d.join("lift.stamp"), "k", &read, &[d.join("lift_0.o")], &m, &Known::new()).unwrap_err();
        assert!(e.contains("changed while the lift ran"), "{e}");
        assert!(!d.join("lift.stamp").exists());
    }

    /// A file the last stamp recorded whose Ident is the same keeps that stamp's hash unread; one whose Ident moved
    /// is read again (its hash in the stamp is the contents'), and a stamp of other Idents gives nothing
    #[test]
    #[cfg(unix)]   // (elsewhere no Ident is telling: every file is read again)
    fn the_last_stamps_hashes_of_unmoved_files_are_kept() {
        let _serial = SERIAL.lock().unwrap_or_else(|e| e.into_inner());
        let d = dir("known");
        let d = d.0.as_path();
        let (a, b) = (d.join("a.tsv"), d.join("b.tsv"));
        std::fs::write(&a, b"one").unwrap();
        std::fs::write(&b, b"two").unwrap();
        ounce_lift::input::record();
        let _ = ounce_lift::input::read(&a);
        let _ = ounce_lift::input::read(&b);
        let read = ounce_lift::input::take();
        std::fs::write(d.join("lift_0.o"), b"o").unwrap();
        let m = [Module { name: "lift_0".into(), ir: 1, key: "k".into() }];
        let stamp = d.join("lift.stamp");
        write(&stamp, "k", &read, &[d.join("lift_0.o")], &m, &Known::new()).unwrap();
        let mut k = known(&stamp);
        assert_eq!(k.len(), 2);
        assert_eq!(k[&a].1, sha1_of(&a).unwrap());
        // (a's hash made up in the last stamp: kept while its Ident is the same; b's Ident moved: read again)
        k.get_mut(&a).unwrap().1 = "made up".into();
        k.get_mut(&b).unwrap().0.mtime_ns += 1;
        k.get_mut(&b).unwrap().1 = "made up too".into();
        write(&stamp, "k", &read, &[d.join("lift_0.o")], &m, &k).unwrap();
        let k2 = known(&stamp);
        assert_eq!(k2[&a].1, "made up");
        assert_eq!(k2[&b].1, sha1_of(&b).unwrap());
        assert!(known(&d.join("none")).is_empty());
    }

    /// The boundary's inventory is keyed without its declared column: a declaration that moved (its header's lines)
    /// makes no lift, any other column changed does
    #[test]
    fn the_inventorys_declared_column_is_no_input() {
        let _serial = SERIAL.lock().unwrap_or_else(|e| e.into_inner());
        let d = dir("inventory");
        let d = d.0.as_path();
        let p = d.join("boundary.tsv");
        let row = |label: &str, line: u32| format!("# x\nkind\tlabel\taddress\tdeclared\nreplace\t{label}\t0x80001000\tlibs/a.h:{line}\n");
        std::fs::write(&p, row("a", 3)).unwrap();
        ounce_lift::input::record();
        let _ = ounce_lift::input::read_inventory(&p);
        let read = ounce_lift::input::take();
        std::fs::write(d.join("lift_0.o"), b"o").unwrap();
        let m = [Module { name: "lift_0".into(), ir: 1, key: "k".into() }];
        let stamp = d.join("lift.stamp");
        write(&stamp, "k", &read, &[d.join("lift_0.o")], &m, &Known::new()).unwrap();
        assert!(known(&stamp)[&p].1.starts_with(NODECL));
        rewrite(&p, row("a", 4).as_bytes());
        assert_eq!(check(&stamp, "k"), Ok(m.to_vec()), "only the declared column moved");
        rewrite(&p, row("b", 4).as_bytes());
        assert!(check(&stamp, "k").unwrap_err().contains("boundary.tsv changed"));
        rewrite(&p, row("a", 3).replace("0x80001000", "0x80001004").as_bytes());
        assert!(check(&stamp, "k").unwrap_err().contains("boundary.tsv changed"));
    }

    /// The stamp of the build's own lift records the files of the game's description and the process's: the
    /// executable and its LLVM libraries
    #[test]
    fn the_process_files_are_inputs() {
        let f = process_files();
        assert!(!f.is_empty() && f.iter().all(|p| Ident::of(p).is_some()), "{f:?}");
        #[cfg(target_os = "linux")]
        assert_eq!(f[0], PathBuf::from("/proc/self/exe"));
    }
}

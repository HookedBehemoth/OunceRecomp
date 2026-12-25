//! Equality of two ELF64 relocatable objects as linker input: their allocated sections (name, type, flags,
//! alignment, bytes), their symbols other than FILE and SECTION ones (name, type, binding, visibility, section,
//! value, size) and their relocations (section, offset, type, target, addend). The file symbol and `.comment` are
//! left out, so an object compiled from IR can be compared with clang's of the C it replaces.
//!
//! `--libs [<commit>]`: libs' and hrhost's objects of this checkout compared with the commit's (default HEAD), for a
//! change that must leave the code alone (a rename, a named constant, a comment): allocated sections and their
//! relocations only, so debug information and its line numbers do not count. The commit is checked out and built once,
//! in the main checkout's work/objeq/<commit>/ (`git worktree remove --force` deletes it).

use crate::fail;
use crate::statecmp::{git, main_checkout, reference_checkout};
use std::collections::BTreeSet;
use std::path::Path;
use std::process::Command;

#[derive(Default)]
struct Parts {
    sections: Vec<String>,
    symbols: Vec<String>,
    relocs: Vec<String>,
    /// each allocated section's content: its line in `sections` and its relocations, both without names
    code: Vec<(String, String)>,
}

fn u16_(d: &[u8], o: usize) -> usize {
    u16::from_le_bytes(d[o..o + 2].try_into().unwrap()) as usize
}
fn u32_(d: &[u8], o: usize) -> u64 {
    u32::from_le_bytes(d[o..o + 4].try_into().unwrap()) as u64
}
fn u64_(d: &[u8], o: usize) -> u64 {
    u64::from_le_bytes(d[o..o + 8].try_into().unwrap())
}

fn parts(d: &[u8]) -> Result<Parts, String> {
    if d.len() < 64 || &d[..4] != b"\x7fELF" || d[4] != 2 || d[5] != 1 || u16_(d, 16) != 1 {
        return Err("not a little-endian ELF64 relocatable object".into());
    }
    let (shoff, shn, shstr) = (u64_(d, 0x28) as usize, u16_(d, 0x3c), u16_(d, 0x3e));
    // (name, type, flags, offset, size, link, info, align, entsize)
    let sh: Vec<(u64, u64, u64, usize, usize, usize, u64, u64)> = (0..shn)
        .map(|i| {
            let o = shoff + 64 * i;
            (u32_(d, o), u32_(d, o + 4), u64_(d, o + 8), u64_(d, o + 24) as usize, u64_(d, o + 32) as usize, u32_(d, o + 40) as usize,
             u32_(d, o + 44), u64_(d, o + 48))
        })
        .collect();
    let cstr = |at: usize| -> String {
        let end = d[at..].iter().position(|&b| b == 0).map_or(d.len(), |n| at + n);
        String::from_utf8_lossy(&d[at..end]).into_owned()
    };
    let names: Vec<String> = sh.iter().map(|s| cstr(sh[shstr].3 + s.0 as usize)).collect();
    let mut p = Parts::default();
    let symtab = sh.iter().position(|s| s.1 == 2).ok_or("no symbol table")?;
    let (so, sn, strtab) = (sh[symtab].3, sh[symtab].4 / 24, sh[symtab].5);
    let mut targets = Vec::with_capacity(sn);
    for k in 0..sn {
        let o = so + 24 * k;
        let (name, info, other, shndx) = (u32_(d, o) as usize, d[o + 4], d[o + 5], u16_(d, o + 6));
        let n = if name != 0 { cstr(sh[strtab].3 + name) } else { String::new() };
        let sec = if shndx > 0 && shndx < 0xff00 { names[shndx].clone() } else { format!("#{shndx:x}") };
        let t = info & 15;
        targets.push(if t == 3 { format!("section {sec}") } else { n.clone() });
        if t != 3 && t != 4 {
            p.symbols.push(format!("{n} type {t} bind {} vis {} in {sec} at {:#x} size {}", info >> 4, other & 3, u64_(d, o + 8), u64_(d, o + 16)));
        }
    }
    let mut code: Vec<Option<(String, Vec<String>)>> = vec![None; shn];
    for (i, s) in sh.iter().enumerate() {
        if s.2 & 2 != 0 {
            let bytes = if s.1 == 8 {
                format!("{} zero bytes", s.4)
            } else {
                use sha1::Digest;
                format!("{} bytes sha1 {:x}", s.4, sha1::Sha1::digest(&d[s.3..s.3 + s.4]))
            };
            code[i] = Some((format!("type {} flags {:#x} align {} {bytes}", s.1, s.2, s.7), Vec::new()));
            p.sections.push(format!("{} type {} flags {:#x} align {} {bytes}", names[i], s.1, s.2, s.7));
        }
        if s.1 == 4 {
            for k in 0..s.4 / 24 {
                let o = s.3 + 24 * k;
                let info = u64_(d, o + 8);
                let target = targets.get((info >> 32) as usize).cloned().unwrap_or_default();
                if let Some((_, relocs)) = &mut code[s.6 as usize] {
                    relocs.push(format!("+{:#x} type {} {:+}", u64_(d, o), info & 0xffff_ffff, u64_(d, o + 16) as i64));
                }
                p.relocs.push(format!("{} +{:#x} type {} -> {target} {:+}", names[s.6 as usize], u64_(d, o), info & 0xffff_ffff, u64_(d, o + 16) as i64));
            }
        }
    }
    for (i, c) in code.into_iter().enumerate() {
        if let Some((what, mut relocs)) = c {
            relocs.sort_unstable();
            p.code.push((names[i].clone(), format!("{what} {}", relocs.join(" "))));
        }
    }
    for v in [&mut p.sections, &mut p.symbols, &mut p.relocs] {
        v.sort_unstable();
    }
    Ok(p)
}

/// One line per part (sections, symbols, relocations): the counts and equal, or the first entry of each side that
/// the other lacks. Ok(true) when all three are equal.
pub fn compare(a: &[u8], b: &[u8]) -> Result<(bool, Vec<String>), String> {
    let (pa, pb) = (parts(a)?, parts(b)?);
    let mut lines = Vec::new();
    let mut same = true;
    for (what, x, y) in [("sections", &pa.sections, &pb.sections), ("symbols", &pa.symbols, &pb.symbols), ("relocations", &pa.relocs, &pb.relocs)] {
        if x == y {
            lines.push(format!("{what}: {} equal", x.len()));
            continue;
        }
        same = false;
        let (sx, sy): (BTreeSet<&String>, BTreeSet<&String>) = (x.iter().collect(), y.iter().collect());
        let cut = |s: &str| s.chars().take(160).collect::<String>();
        let only_a = x.iter().find(|e| !sy.contains(e)).map_or("-".into(), |e| cut(e));
        let only_b = y.iter().find(|e| !sx.contains(e)).map_or("-".into(), |e| cut(e));
        lines.push(format!("{what}: {} vs {}, DIFFER\n  only in the first: {only_a}\n  only in the second: {only_b}", x.len(), y.len()));
    }
    Ok((same, lines))
}

/// How an object of libs compares with the reference's
#[derive(Debug, PartialEq)]
enum Same {
    /// the allocated sections, their relocations and the relocations' targets
    All,
    /// the same but for names: these sections or targets are named otherwise (a renamed function or type)
    ButNames(Vec<String>),
    /// these sections' bytes or relocations differ
    No(Vec<String>),
}

fn compare_code(a: &[u8], b: &[u8]) -> Result<Same, String> {
    let (pa, pb) = (parts(a)?, parts(b)?);
    // (the entries of x that y lacks, each as often as it lacks it)
    let lacks = |x: &[(String, String)], y: &[(String, String)]| -> Vec<String> {
        let mut rest: Vec<&String> = y.iter().map(|(_, c)| c).collect();
        let mut out = Vec::new();
        for (name, c) in x {
            match rest.iter().position(|r| *r == c) {
                Some(k) => drop(rest.swap_remove(k)),
                None => out.push(name.clone()),
            }
        }
        out
    };
    let mut differ = lacks(&pb.code, &pa.code);
    differ.extend(lacks(&pa.code, &pb.code).into_iter().filter(|n| !pb.code.iter().any(|(m, _)| m == n)).map(|n| format!("{n} (only in the reference)")));
    if !differ.is_empty() {
        return Ok(Same::No(differ));
    }
    let allocated: BTreeSet<&String> = pa.code.iter().chain(&pb.code).map(|(n, _)| n).collect();
    let named = |p: &Parts| -> BTreeSet<String> {
        let relocs = p.relocs.iter().filter(|r| r.split(" +0x").next().is_some_and(|n| allocated.contains(&n.to_string())));
        p.sections.iter().chain(relocs).cloned().collect()
    };
    let (na, nb) = (named(&pa), named(&pb));
    let names: Vec<String> = nb.difference(&na).cloned().collect();
    Ok(if names.is_empty() && na == nb { Same::All } else { Same::ButNames(names) })
}

/// The libraries whose objects are compared: Meson's targets in build/zoo, `<target>.p/` their objects
const LIBS: [&str; 2] = ["libs/libnn.a", "hrhost/libhrhost.a"];

fn build_libs(root: &Path) {
    let zoo = root.join("build/zoo");
    if !zoo.join("build.ninja").is_file() {
        run(Command::new("meson").current_dir(root).args(["setup", "build/zoo", "--native-file", "renderer/meson/clang.ini"]));
    }
    run(Command::new("ninja").arg("-C").arg(&zoo).args(LIBS));
}

fn run(c: &mut Command) {
    let o = c.output().unwrap_or_else(|e| fail(format!("{:?}: {e}", c.get_program())));
    if !o.status.success() {
        let text = String::from_utf8_lossy(&o.stdout);
        let lines: Vec<&str> = text.lines().filter(|l| !l.starts_with('[')).take(60).collect();
        fail(format!("{c:?} failed\n{}\n{}", lines.join("\n"), String::from_utf8_lossy(&o.stderr)));
    }
}

fn objects(root: &Path, lib: &str) -> BTreeSet<String> {
    let dir = root.join("build/zoo").join(format!("{lib}.p"));
    let files = std::fs::read_dir(&dir).unwrap_or_else(|e| fail(format!("{}: {e}", dir.display())));
    files.flatten().map(|f| f.file_name().to_string_lossy().into_owned()).filter(|n| n.ends_with(".o")).collect()
}

/// `objeq --libs [<commit>]`: true when every object's code is the same (names may differ, and are listed)
pub fn libs(commit: Option<&str>) -> bool {
    let root = ounce_core::games::root().unwrap_or_else(|e| fail(e));
    let id = git(&root, &["rev-parse", "--verify", "--short=12", &format!("{}^{{commit}}", commit.unwrap_or("HEAD"))]).unwrap_or_else(|e| fail(e));
    let reference = main_checkout(&root).join("work/objeq").join(&id);
    std::fs::create_dir_all(reference.parent().unwrap()).unwrap_or_else(|e| fail(e));
    reference_checkout(&root, &reference, &id).unwrap_or_else(|e| fail(e));
    build_libs(&reference);
    build_libs(&root);
    let (mut equal, mut names, mut code) = (0, 0, 0);
    for lib in LIBS {
        let (a, b) = (objects(&reference, lib), objects(&root, lib));
        for f in a.symmetric_difference(&b) {
            code += 1;
            println!("{f}: only in {}", if a.contains(f) { id.as_str() } else { "this checkout" });
        }
        for f in a.intersection(&b) {
            let read = |root: &Path| {
                let p = root.join("build/zoo").join(format!("{lib}.p")).join(f);
                std::fs::read(&p).unwrap_or_else(|e| fail(format!("{}: {e}", p.display())))
            };
            let list = |v: &[String]| -> String {
                let more = if v.len() > 6 { format!("\n    and {} more", v.len() - 6) } else { String::new() };
                v.iter().take(6).map(|l| format!("\n    {}", l.chars().take(200).collect::<String>())).collect::<String>() + &more
            };
            match compare_code(&read(&reference), &read(&root)).unwrap_or_else(|e| fail(format!("{f}: {e}"))) {
                Same::All => equal += 1,
                Same::ButNames(v) => {
                    names += 1;
                    println!("{f}: the same code, other names{}", list(&v));
                }
                Same::No(v) => {
                    code += 1;
                    println!("{f}: DIFFERS{}", list(&v));
                }
            }
        }
    }
    println!("OBJEQ: {} ({equal} objects equal, {names} but for names, {code} differ from {id})", if code == 0 { "PASS" } else { "FAIL" });
    code == 0
}

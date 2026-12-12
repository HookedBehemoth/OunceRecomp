//! The weak check of the game's link: libs has weak versions of engine functions that the rest of the link should
//! define. Where nothing does, the linker uses the weak one without a word. This fails when the link kept one (an input
//! section of libs' in a member the link extracted that it did not drop as unused: its report, `--why-extract` and
//! `--print-gc-sections`, link.rs) that allowed.txt (hrhost/weak_allowed.txt) does not list, and when allowed.txt lists one that it no longer
//! keeps. Run on the game's executable, which links libs statically, after its link (ounce build: commands.rs). The weak
//! bodies that remain are deviations: games/oot/deviations.tsv, kind weak-default.
//!
//! The undefined check goes the other way round, on the linked executable: a weak reference of libs' that nothing in the
//! link defines (`__attribute__((weak)) extern`, an engine global the image header's IMAGE_ALIAS should name) is 0 at
//! run time, without a word from the linker. One the link keeps (an undefined weak symbol in the linked file's symbol
//! table) always fails. One in code the link drops (--gc-sections, or an archive member it never pulls in) fails unless
//! undefined_allowed.txt (hrhost/weak_undefined_allowed.txt) lists it: a port not yet wired into the game. A name that
//! list holds and the link now defines, or libs no longer refers to, fails too, so the list only shrinks.
//!
//! The symbols, groups and sections are read from the ELF files themselves (an archive's members, a thin archive's
//! files), the names demangled by c++filt.

use std::collections::{BTreeMap, BTreeSet, HashMap, HashSet};
use std::path::Path;
use std::process::{Command, Stdio};

const STB_WEAK: u8 = 2;
const SHN_UNDEF: u16 = 0;
const SHN_ABS: u16 = 0xfff1;
const SHT_SYMTAB: u32 = 2;
const SHT_DYNSYM: u32 = 11;
const SHT_GROUP: u32 = 17;

/// One symbol of an ELF file: its name, binding (STB_*) and section index (SHN_UNDEF, SHN_ABS, ...)
struct Sym {
    name: String,
    bind: u8,
    shndx: u16,
}

/// What the check reads of an ELF file: its sections' names, the members of its groups (COMDAT: inline functions and
/// templates, weak by their nature) and its symbols (.symtab and .dynsym; those without a name left out)
struct Elf {
    sections: Vec<String>,
    grouped: HashSet<usize>,
    symbols: Vec<Sym>,
}

fn rd<const N: usize>(b: &[u8], o: usize) -> Result<[u8; N], String> {
    b.get(o..o + N).and_then(|s| s.try_into().ok()).ok_or_else(|| "a truncated ELF file".to_string())
}
fn u16_at(b: &[u8], o: usize) -> Result<u16, String> {
    Ok(u16::from_le_bytes(rd(b, o)?))
}
fn u32_at(b: &[u8], o: usize) -> Result<u32, String> {
    Ok(u32::from_le_bytes(rd(b, o)?))
}
fn u64_at(b: &[u8], o: usize) -> Result<usize, String> {
    Ok(u64::from_le_bytes(rd(b, o)?) as usize)
}

/// a NUL-terminated name at `o` of a string table
fn name_at(strtab: &[u8], o: usize) -> String {
    let s = strtab.get(o..).unwrap_or(&[]);
    String::from_utf8_lossy(&s[..s.iter().position(|&c| c == 0).unwrap_or(s.len())]).into_owned()
}

/// An ELF64 little-endian file read by ranges (`at(offset, size)`): an object in memory, or an executable read from its
/// file a section at a time
fn parse_elf(at: &dyn Fn(usize, usize) -> Result<Vec<u8>, String>) -> Result<Elf, String> {
    let h = at(0, 64)?;
    if &h[..4] != b"\x7fELF" || h[4] != 2 || h[5] != 1 {
        return Err("not a little-endian ELF64 file".into());
    }
    let (shoff, shentsize, shnum, shstrndx) = (u64_at(&h, 0x28)?, u16_at(&h, 0x3a)? as usize, u16_at(&h, 0x3c)? as usize, u16_at(&h, 0x3e)? as usize);
    let sh = at(shoff, shnum * shentsize)?;
    let field = |k: usize, o: usize| u64_at(&sh, k * shentsize + o);
    let typ = |k: usize| u32_at(&sh, k * shentsize + 4);
    let body = |k: usize| -> Result<Vec<u8>, String> { at(field(k, 0x18)?, field(k, 0x20)?) };
    let shstr = if shstrndx < shnum { body(shstrndx)? } else { Vec::new() };
    let mut sections = Vec::with_capacity(shnum);
    for k in 0..shnum {
        sections.push(name_at(&shstr, u32_at(&sh, k * shentsize)? as usize));
    }
    let (mut grouped, mut symbols) = (HashSet::new(), Vec::new());
    for k in 0..shnum {
        match typ(k)? {
            SHT_GROUP => {
                // (a flag word, then the members' section indices)
                let g = body(k)?;
                for w in g.chunks_exact(4).skip(1) {
                    grouped.insert(u32::from_le_bytes(w.try_into().unwrap()) as usize);
                }
            }
            SHT_SYMTAB | SHT_DYNSYM => {
                let link = u32_at(&sh, k * shentsize + 0x28)? as usize;
                let (syms, strs) = (body(k)?, if link < shnum { body(link)? } else { Vec::new() });
                for s in syms.chunks_exact(24) {
                    let name = name_at(&strs, u32_at(s, 0)? as usize);
                    if !name.is_empty() {
                        symbols.push(Sym { name, bind: s[4] >> 4, shndx: u16_at(s, 6)? });
                    }
                }
            }
            _ => {}
        }
    }
    Ok(Elf { sections, grouped, symbols })
}

fn elf_in_memory(data: &[u8]) -> Result<Elf, String> {
    parse_elf(&|o, n| data.get(o..o + n).map(<[u8]>::to_vec).ok_or_else(|| "a truncated ELF file".to_string()))
}

/// An ELF file read from its file: the headers and the sections the check reads, not the code
fn elf_file(path: &Path) -> Result<Elf, String> {
    use std::os::unix::fs::FileExt;
    let f = std::fs::File::open(path).map_err(|e| format!("{}: {e}", path.display()))?;
    parse_elf(&|o, n| {
        let mut b = vec![0u8; n];
        f.read_exact_at(&mut b, o as u64).map_err(|e| format!("{}: {e}", path.display()))?;
        Ok(b)
    })
    .map_err(|e| format!("{}: {e}", path.display()))
}

/// The members of an archive (`!<arch>`, or a thin one, `!<thin>`, whose members are files beside it): (name, ELF)
fn archive(path: &Path) -> Result<Vec<(String, Elf)>, String> {
    let err = |e: String| format!("{}: {e}", path.display());
    let data = std::fs::read(path).map_err(|e| err(e.to_string()))?;
    let thin = data.starts_with(b"!<thin>\n");
    if !thin && !data.starts_with(b"!<arch>\n") {
        return Err(err("not an archive".into()));
    }
    let dir = path.parent().unwrap_or(Path::new("."));
    let (mut at, mut long) = (8usize, &[][..]);
    let mut members = Vec::new();
    while at + 60 <= data.len() {
        let hdr = &data[at..at + 60];
        let raw = String::from_utf8_lossy(&hdr[..16]).trim_end().to_string();
        let size: usize = String::from_utf8_lossy(&hdr[48..58]).trim().parse().map_err(|_| err(format!("a bad member header at {at}")))?;
        let start = at + 60;
        // (a thin archive holds the symbol table and the long names; its members' bytes are in their files)
        let stored = !thin || raw == "/" || raw == "//" || raw == "/SYM64/";
        let next = start + if stored { size + (size & 1) } else { 0 };
        if raw == "//" {
            long = &data[start..(start + size).min(data.len())];
        } else if raw != "/" && raw != "/SYM64/" {
            let name = match raw.strip_prefix('/') {
                Some(off) => {
                    let o: usize = off.parse().map_err(|_| err(format!("a bad member name {raw:?}")))?;
                    let s = long.get(o..).unwrap_or(&[]);
                    let end = s.windows(2).position(|w| w == b"/\n").unwrap_or(s.len());
                    String::from_utf8_lossy(&s[..end]).into_owned()
                }
                None => raw.trim_end_matches('/').to_string(),
            };
            let elf = if thin {
                let p = dir.join(&name);
                let b = std::fs::read(&p).map_err(|e| format!("{}: {e}", p.display()))?;
                elf_in_memory(&b)
            } else {
                elf_in_memory(&data[start..(start + size).min(data.len())])
            };
            members.push((name.clone(), elf.map_err(|e| err(format!("{name}: {e}")))?));
        }
        at = next;
    }
    Ok(members)
}

/// a member's or an object's base name: what the link's report names it by (the last part of its path)
fn base_of(name: &str) -> String {
    name.rsplit(['/', '\\']).next().unwrap_or(name).to_string()
}

/// The names an archive refers to weakly and does not define itself
fn weak_undefined(members: &[(String, Elf)]) -> BTreeSet<String> {
    let (mut weak, mut defined) = (BTreeSet::new(), HashSet::new());
    for (_, e) in members {
        for s in &e.symbols {
            if s.shndx != SHN_UNDEF {
                defined.insert(s.name.as_str());
            } else if s.bind == STB_WEAK {
                weak.insert(s.name.clone());
            }
        }
    }
    weak.into_iter().filter(|n| !defined.contains(n.as_str())).collect()
}

/// (defined, undefined) names of a linked file's symbol tables (.symtab, local ones included, and .dynsym)
fn linked_symbols(path: &Path) -> Result<(HashSet<String>, HashSet<String>), String> {
    let (mut defined, mut undefined) = (HashSet::new(), HashSet::new());
    for s in elf_file(path)?.symbols {
        if s.shndx == SHN_UNDEF { &mut undefined } else { &mut defined }.insert(s.name);
    }
    let undefined = undefined.into_iter().filter(|n| !defined.contains(n)).collect();
    Ok((defined, undefined))
}

/// the names demangled by c++filt (a name it does not know stays as it is)
fn demangle(names: &[&String]) -> Result<HashMap<String, String>, String> {
    use std::io::Write;
    let mut child = Command::new("c++filt").stdin(Stdio::piped()).stdout(Stdio::piped()).spawn().map_err(|e| format!("c++filt: {e}"))?;
    let input = names.iter().map(|s| s.as_str()).collect::<Vec<_>>().join("\n");
    let mut stdin = child.stdin.take().unwrap();
    let writer = std::thread::spawn(move || stdin.write_all(input.as_bytes()));
    let out = child.wait_with_output().map_err(|e| format!("c++filt: {e}"))?;
    let _ = writer.join();
    if !out.status.success() {
        return Err("c++filt failed".into());
    }
    let text = String::from_utf8_lossy(&out.stdout);
    Ok(names.iter().map(|n| n.to_string()).zip(text.lines().map(String::from)).collect())
}

fn shown<'a>(names: &'a HashMap<String, String>, n: &'a str) -> &'a str {
    names.get(n).map_or(n, String::as_str)
}

/// (member's base name, section) of each input section of the archive `lib` (its file name: libnn.a) that the link
/// kept: the members its --why-extract file (`extracted`: reference, extracted, symbol) says it extracted
/// (`<path>/libnn.a(<member>)`), without the sections its --print-gc-sections file (`gc`) says it dropped (`removing
/// unused section <path>/libnn.a(<member>):(<section>)`). Ok also: whether any member was extracted
fn kept_sections(gc: &Path, extracted: &Path, lib: &str, members: &[(String, Elf)]) -> Result<(HashSet<(String, String)>, bool), String> {
    let read = |p: &Path| std::fs::read_to_string(p).map_err(|e| format!("{}: {e}", p.display()));
    let tag = format!("{lib}(");
    let member = |s: &str| -> Option<String> { Some(base_of(s.split_once(&tag)?.1.split(')').next()?)) };
    let loaded: HashSet<String> = read(extracted)?.lines().skip(1).filter_map(|l| member(l.split('\t').nth(1)?)).collect();
    let mut dropped = HashSet::new();
    for l in read(gc)?.lines() {
        let rest = l.strip_prefix("removing unused section ").unwrap_or(l);
        if let (Some(m), Some(sec)) = (member(rest), rest.rsplit_once(":(").map(|x| x.1.trim_end_matches(')'))) {
            dropped.insert((m, sec.to_string()));
        }
    }
    let mut kept = HashSet::new();
    for (name, e) in members {
        let m = base_of(name);
        if loaded.contains(&m) {
            kept.extend(e.sections.iter().map(|s| (m.clone(), s.clone())).filter(|k| !dropped.contains(k)));
        }
    }
    Ok((kept, !loaded.is_empty()))
}

/// the names an allowed list holds (the first word of each line that is not empty or a comment)
fn allowed_names(path: &Path) -> Result<BTreeSet<String>, String> {
    let text = std::fs::read_to_string(path).map_err(|e| format!("{}: {e}", path.display()))?;
    Ok(text.lines().filter(|l| !l.trim().is_empty() && !l.starts_with('#')).filter_map(|l| l.split_whitespace().next()).map(String::from).collect())
}

fn base_name(p: &Path) -> String {
    p.file_name().map_or_else(|| p.display().to_string(), |n| n.to_string_lossy().into_owned())
}

/// the undefined check's errors: libs' weak references that the linked file does not define
fn undefined_errors(members: &[(String, Elf)], linked: &Path, allowed_path: &Path) -> Result<Vec<String>, String> {
    let (defined, undefined) = linked_symbols(linked)?;
    if defined.is_empty() {
        return Ok(vec![format!("{} has no symbol table to check libs' weak references against", linked.display())]);
    }
    let missing: BTreeSet<String> = weak_undefined(members).into_iter().filter(|n| !defined.contains(n)).collect();
    let allowed = allowed_names(allowed_path)?;
    let all: BTreeSet<&String> = missing.iter().chain(&allowed).collect();
    let names = demangle(&all.into_iter().collect::<Vec<_>>())?;
    let mut errors = Vec::new();
    for n in missing.iter().filter(|n| undefined.contains(*n)) {
        errors.push(format!("libs' weak reference is linked, and nothing defines it (it is 0 at run time): {}  ({n})", shown(&names, n)));
    }
    for n in missing.iter().filter(|n| !undefined.contains(*n) && !allowed.contains(*n)) {
        errors.push(format!(
            "libs refers weakly to what nothing in the link defines: {}  ({n}): define it (the image header's IMAGE_ALIAS) or drop the reference",
            shown(&names, n)
        ));
    }
    let base = base_name(allowed_path);
    for n in allowed.iter().filter(|n| !missing.contains(*n)) {
        errors.push(format!("listed in {base}, but defined in the link or no longer referred to: {}  ({n})", shown(&names, n)));
    }
    Ok(errors)
}

/// The check of libs' archive (libs) against the link's report (`report`: its --print-gc-sections and --why-extract
/// files), with its allowed list; undefined: the linked file and its allowed list. Ok: the lines that say it passed; Err: the
/// lines that say why not, each beginning with name.
pub fn check(libs: &Path, report: (&Path, &Path), allowed_path: &Path, name: &str, undefined: Option<(&Path, &Path)>) -> Result<Vec<String>, Vec<String>> {
    let fail = |e: String| vec![format!("{name}: {e}")];
    let members = archive(libs).map_err(fail)?;
    // (each weak symbol's places: (member, section) where it is defined, outside a group)
    let mut weak: BTreeMap<String, HashSet<(String, String)>> = BTreeMap::new();
    for (m, e) in &members {
        for s in e.symbols.iter().filter(|s| s.bind == STB_WEAK && s.shndx != SHN_UNDEF && s.shndx != SHN_ABS && (s.shndx as usize) < e.sections.len()) {
            if !e.grouped.contains(&(s.shndx as usize)) {
                weak.entry(s.name.clone()).or_default().insert((base_of(m), e.sections[s.shndx as usize].clone()));
            }
        }
    }
    let lib = base_of(&libs.to_string_lossy());
    let (present, any) = kept_sections(report.0, report.1, &lib, &members).map_err(fail)?;
    let shared: Vec<&String> = weak.iter().filter(|(n, places)| !places.iter().any(|(_, s)| s.ends_with(&format!(".{n}")))).map(|(n, _)| n).collect();
    let used: BTreeSet<&String> = weak.iter().filter(|(_, places)| places.iter().any(|p| present.contains(p))).map(|(n, _)| n).collect();
    let allowed = allowed_names(allowed_path).map_err(fail)?;
    let all: BTreeSet<&String> = used.iter().copied().chain(&allowed).chain(shared.iter().copied()).collect();
    let known = demangle(&all.into_iter().collect::<Vec<_>>()).map_err(fail)?;
    let mut errors = Vec::new();
    if weak.is_empty() {
        errors.push("no weak function found in libs: is the archive the right one?".to_string());
    }
    if !any || !present.iter().any(|(_, s)| s.starts_with(".text")) {
        errors.push(format!("{} and {} name no section of {lib} the link kept: are they the link's --print-gc-sections and --why-extract?", report.0.display(), report.1.display()));
    }
    for n in &shared {
        errors.push(format!("not in a section of its own (-ffunction-sections), so this check cannot see it: {}", shown(&known, n)));
    }
    for n in used.iter().filter(|n| !allowed.contains(**n)) {
        errors.push(format!("libs' weak version is used: {}  ({n})", shown(&known, n)));
    }
    for n in allowed.iter().filter(|n| !used.contains(n)) {
        errors.push(format!("listed in {}, but no longer used: {}  ({n})", base_name(allowed_path), shown(&known, n)));
    }
    if let Some((linked, undefined_allowed)) = undefined {
        errors.extend(undefined_errors(&members, linked, undefined_allowed).map_err(fail)?);
    }
    if !errors.is_empty() {
        return Err(errors.into_iter().map(|e| format!("{name}: {e}")).collect());
    }
    let mut ok = vec![format!("{name}: no weak body of libs' is linked beyond {}'s {}", base_name(allowed_path), allowed.len())];
    if let Some((_, undefined_allowed)) = undefined {
        ok.push(format!("{name}: every weak reference of libs' is defined, but {}'s unlinked ones", base_name(undefined_allowed)));
    }
    Ok(ok)
}

#[cfg(test)]
mod tests {
    use super::*;

    // libs' stand-in: a weak body the link keeps (listed in allowed.txt, as the first check wants one), and weak references
    const LIB: &str = "
namespace ns {
__attribute__((weak)) extern int* const s_live;
__attribute__((weak)) extern int* const s_dead;
__attribute__((weak)) extern int* const s_defined;
__attribute__((weak)) int Body() { return 1; }
}
int Live() { return *ns::s_live + *ns::s_defined + ns::Body(); }
int Dead() { return *ns::s_dead; }
";
    const MAIN: &str = "
namespace ns { extern int* const s_defined; int g; int* const s_defined = &g; }
int Live();
int main() { return Live(); }
";

    fn run(cmd: &mut Command) {
        let out = cmd.output().unwrap_or_else(|e| panic!("{cmd:?}: {e}"));
        assert!(out.status.success(), "{cmd:?}:\n{}{}", String::from_utf8_lossy(&out.stdout), String::from_utf8_lossy(&out.stderr));
    }

    /// Game-free: the check on a small archive and executable linked as the game's is (lld, --gc-sections): a weak
    /// reference that the link keeps and nothing defines fails, listed or not; one in dropped code fails unless the list
    /// holds it; a listed name that the link defines fails; a defined one passes.
    #[test]
    fn weak_references() {
        let d = std::env::temp_dir().join(format!("ounce-weak-check-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        let cxx = std::env::var("CXX").ok().filter(|s| !s.is_empty()).unwrap_or_else(|| "clang++".into());
        std::fs::write(d.join("lib.cpp"), LIB).unwrap();
        std::fs::write(d.join("main.cpp"), MAIN).unwrap();
        for n in ["lib", "main"] {
            run(Command::new(&cxx).args(["-O1", "-ffunction-sections", "-fdata-sections", "-c"]).arg(d.join(format!("{n}.cpp"))).arg("-o").arg(d.join(format!("{n}.o"))));
        }
        let ar = if Command::new("llvm-ar").arg("--version").output().is_ok() { "llvm-ar" } else { "ar" };
        std::fs::write(d.join("weak_allowed.txt"), "_ZN2ns4BodyEv\n").unwrap();
        // (an archive, and a thin one as Meson makes libs': its members are the objects beside it)
        for (lib, flags) in [("libx.a", "rcs"), ("libt.a", "rcsT")] {
            run(Command::new(ar).arg(flags).arg(d.join(lib)).arg(d.join("lib.o")));
            let (gc, extracted) = (d.join(format!("{lib}.gc")), d.join(format!("{lib}.extracted")));
            let out = Command::new(&cxx)
                .args(["-fuse-ld=lld", "-Wl,--gc-sections"])
                .arg(format!("-Wl,--print-gc-sections={}", gc.display()))
                .arg(format!("-Wl,--why-extract={}", extracted.display()))
                .arg(d.join("main.o"))
                .arg(d.join(lib))
                .arg("-o")
                .arg(d.join("x"))
                .output()
                .unwrap();
            assert!(out.status.success(), "{}", String::from_utf8_lossy(&out.stderr));
            let check_with = |listed: &[&str]| {
                std::fs::write(d.join("undefined.txt"), listed.iter().map(|n| format!("{n}  # test\n")).collect::<String>()).unwrap();
                let r = check(&d.join(lib), (&gc, &extracted), &d.join("weak_allowed.txt"), "x", Some((&d.join("x"), &d.join("undefined.txt"))));
                match r {
                    Ok(l) => (true, l.join("\n")),
                    Err(l) => (false, l.join("\n")),
                }
            };
            let (live, dead, defined) = ("_ZN2ns6s_liveE", "_ZN2ns6s_deadE", "_ZN2ns9s_definedE");
            let (ok, out) = check_with(&[]);
            assert!(!ok && out.contains("0 at run time): ns::s_live"), "a kept weak reference to nothing passed:\n{out}");
            assert!(out.contains("nothing in the link defines: ns::s_dead"), "a dropped weak reference to nothing, unlisted, passed:\n{out}");
            assert!(!out.contains("s_defined"), "a weak reference the link defines failed:\n{out}");
            let (ok, out) = check_with(&[live, dead]);
            assert!(!ok && out.contains("0 at run time): ns::s_live"), "listing a kept weak reference made it pass:\n{out}");
            assert!(!out.contains("ns::s_dead"), "a listed dropped weak reference failed:\n{out}");
            let (_, out) = check_with(&[dead, defined]);
            assert!(out.contains("defined in the link or no longer referred to: ns::s_defined"), "a listed defined name passed:\n{out}");
            // (the weak body the link keeps is the listed one; unlisted, it fails; a report without the archive fails)
            std::fs::write(d.join("weak_allowed.txt"), "").unwrap();
            let (ok, out) = check_with(&[dead]);
            assert!(!ok && out.contains("libs' weak version is used: ns::Body()"), "{out}");
            std::fs::write(d.join("weak_allowed.txt"), "_ZN2ns4BodyEv\n").unwrap();
            std::fs::write(&extracted, "reference\textracted\tsymbol\n").unwrap();
            let (ok, out) = check_with(&[dead]);
            assert!(!ok && out.contains("name no section"), "{out}");
        }
        let _ = std::fs::remove_dir_all(&d);
    }
}

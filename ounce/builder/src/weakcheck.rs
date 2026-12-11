//! The weak check of the game's link: libs has weak versions of engine functions that the rest of the link should
//! define. Where nothing does, the linker uses the weak one without a word. This fails when the link (read from its map,
//! made with --gc-sections) kept one that allowed.txt (hrhost/weak_allowed.txt) does not list, and when allowed.txt
//! lists one that it no longer keeps. Run on the game's executable, which links libs statically, after its link (ounce
//! build: commands.rs). The weak bodies that remain are deviations: games/oot/deviations.tsv, kind weak-default.
//!
//! The undefined check goes the other way round, on the linked executable: a weak reference of libs' that nothing in the
//! link defines (`__attribute__((weak)) extern`, an engine global the image header's IMAGE_ALIAS should name) is 0 at
//! run time, without a word from the linker. One the link keeps (an undefined weak symbol in the linked file's symbol
//! table) always fails. One in code the link drops (--gc-sections, or an archive member it never pulls in) fails unless
//! undefined_allowed.txt (hrhost/weak_undefined_allowed.txt) lists it: a port not yet wired into the game. A name that
//! list holds and the link now defines, or libs no longer refers to, fails too, so the list only shrinks.
//!
//! The symbols, groups and sections come from readelf -W, the names from c++filt.

use std::collections::{BTreeMap, BTreeSet, HashMap, HashSet};
use std::path::Path;
use std::process::{Command, Stdio};

const ELF_WEAK: &str = "WEAK";

fn readelf(flag: &str, path: &Path) -> Result<String, String> {
    let out = Command::new("readelf").arg(flag).arg(path).output().map_err(|e| format!("readelf: {e}"))?;
    if !out.status.success() {
        return Err(format!("readelf {flag} {}: {}", path.display(), String::from_utf8_lossy(&out.stderr).trim()));
    }
    Ok(String::from_utf8_lossy(&out.stdout).into_owned())
}

/// a symbol table line's fields when it is one ("12: ..." with at least 8 fields)
fn symbol_fields(line: &str) -> Option<Vec<&str>> {
    let f: Vec<&str> = line.split_whitespace().collect();
    // (the first field but its last character: the symbol's number)
    let first = f.first()?;
    let num = &first[..first.len() - first.chars().next_back()?.len_utf8()];
    (f.len() >= 8 && !num.is_empty() && num.chars().all(|c| c.is_ascii_digit())).then_some(f)
}

/// (object, section index, binding, visibility, name) of each symbol defined in an ELF file or archive
fn symbols(path: &Path) -> Result<Vec<[String; 5]>, String> {
    let mut obj = path.display().to_string();
    let mut out = Vec::new();
    for line in readelf("-sW", path)?.lines() {
        if let Some(o) = line.strip_prefix("File: ") {
            obj = o.to_string();
        }
        if let Some(f) = symbol_fields(line) {
            if f[6] != "UND" && f[6] != "ABS" {
                out.push([obj.clone(), f[6].into(), f[4].into(), f[5].into(), f[7].into()]);
            }
        }
    }
    Ok(out)
}

/// The (object, section index) pairs inside a COMDAT group: inline functions and templates, weak by their nature
fn grouped(path: &Path) -> Result<HashSet<(String, String)>, String> {
    let (mut obj, mut inside) = (path.display().to_string(), false);
    let mut out = HashSet::new();
    for line in readelf("-gW", path)?.lines() {
        if let Some(o) = line.strip_prefix("File: ") {
            obj = o.to_string();
            inside = false;
        } else if line.contains("group section") {
            inside = true;
        }
        let f: Vec<&str> = line.split_whitespace().collect();
        if inside && f.len() == 3 && f[0] == "[" && f[1].ends_with(']') {
            out.insert((obj.clone(), f[1][..f[1].len() - 1].to_string()));
        } else if inside && f.len() == 2 && f[0].starts_with('[') && f[0].len() >= 2 {
            let n = &f[0][1..f[0].len() - 1];
            if !n.is_empty() && n.chars().all(|c| c.is_ascii_digit()) {
                out.insert((obj.clone(), n.to_string()));
            }
        }
    }
    Ok(out)
}

/// The names an ELF file or archive refers to weakly and does not define itself
fn weak_undefined(path: &Path) -> Result<BTreeSet<String>, String> {
    let (mut weak, mut defined) = (BTreeSet::new(), HashSet::new());
    for line in readelf("-sW", path)?.lines() {
        if let Some(f) = symbol_fields(line) {
            if f[6] != "UND" {
                defined.insert(f[7].to_string());
            } else if f[4] == ELF_WEAK {
                weak.insert(f[7].to_string());
            }
        }
    }
    Ok(weak.into_iter().filter(|n| !defined.contains(n)).collect())
}

/// (defined, undefined) names of a linked file's symbol table (.symtab: local ones included)
fn linked_symbols(path: &Path) -> Result<(HashSet<String>, HashSet<String>), String> {
    let (mut defined, mut undefined) = (HashSet::new(), HashSet::new());
    for line in readelf("-sW", path)?.lines() {
        if let Some(f) = symbol_fields(line) {
            if f[6] == "UND" { &mut undefined } else { &mut defined }.insert(f[7].to_string());
        }
    }
    let undefined = undefined.into_iter().filter(|n| !defined.contains(n)).collect();
    Ok((defined, undefined))
}

/// (object, section index) -> name
fn section_names(path: &Path) -> Result<HashMap<(String, String), String>, String> {
    let mut obj = path.display().to_string();
    let mut out = HashMap::new();
    let re = regex::Regex::new(r"^\s*\[\s*(\d+)\] (\S+)").unwrap();
    for line in readelf("-SW", path)?.lines() {
        if let Some(o) = line.strip_prefix("File: ") {
            obj = o.to_string();
        }
        if let Some(c) = re.captures(line) {
            out.insert((obj.clone(), c[1].to_string()), c[2].to_string());
        }
    }
    Ok(out)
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

/// (object's name, section) of each input section in the link map. (The linked file's own symbols do not tell: the
/// link makes them local)
fn linked_sections(path: &Path) -> Result<HashSet<(String, String)>, String> {
    let bytes = std::fs::read(path).map_err(|e| format!("{}: {e}", path.display()))?;
    let text = String::from_utf8_lossy(&bytes);
    let re = regex::Regex::new(r" \S*?([^/\s(]+\.o)\)?:\((\.\S+)\)$").unwrap();
    Ok(text.split_inclusive('\n').filter_map(|l| re.captures(l.trim_end())).map(|c| (c[1].to_string(), c[2].to_string())).collect())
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
fn undefined_errors(libs: &Path, linked: &Path, allowed_path: &Path) -> Result<Vec<String>, String> {
    let (defined, undefined) = linked_symbols(linked)?;
    if defined.is_empty() {
        return Ok(vec![format!("{} has no symbol table to check libs' weak references against", linked.display())]);
    }
    let missing: BTreeSet<String> = weak_undefined(libs)?.into_iter().filter(|n| !defined.contains(n)).collect();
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

/// The check of libs' archive (libs) against the link's map, with its allowed list; undefined: the linked file and its
/// allowed list. Ok: the lines that say it passed; Err: the lines that say why not, each beginning with name.
pub fn check(libs: &Path, link_map: &Path, allowed_path: &Path, name: &str, undefined: Option<(&Path, &Path)>) -> Result<Vec<String>, Vec<String>> {
    let fail = |e: String| vec![format!("{name}: {e}")];
    let (inline, names) = (grouped(libs).map_err(fail)?, section_names(libs).map_err(fail)?);
    let mut weak: BTreeMap<String, HashSet<(String, String)>> = BTreeMap::new();
    let split = regex::Regex::new(r"[/(\[]").unwrap();
    for [obj, section, binding, _visibility, n] in symbols(libs).map_err(fail)? {
        if binding == ELF_WEAK && !inline.contains(&(obj.clone(), section.clone())) {
            let base = split.split(obj.trim_end_matches([')', ']'])).last().unwrap_or("").to_string();
            let sec = names.get(&(obj.clone(), section.clone())).cloned().unwrap_or_default();
            weak.entry(n).or_default().insert((base, sec));
        }
    }
    let present = linked_sections(link_map).map_err(fail)?;
    let shared: Vec<&String> = weak.iter().filter(|(n, places)| !places.iter().any(|(_, s)| s.ends_with(&format!(".{n}")))).map(|(n, _)| n).collect();
    let used: BTreeSet<&String> = weak.iter().filter(|(_, places)| places.iter().any(|p| present.contains(p))).map(|(n, _)| n).collect();
    let allowed = allowed_names(allowed_path).map_err(fail)?;
    let all: BTreeSet<&String> = used.iter().copied().chain(&allowed).chain(shared.iter().copied()).collect();
    let known = demangle(&all.into_iter().collect::<Vec<_>>()).map_err(fail)?;
    let mut errors = Vec::new();
    if weak.is_empty() {
        errors.push("no weak function found in libs: is the archive the right one?".to_string());
    }
    if !present.iter().any(|(_, s)| s.starts_with(".text")) {
        errors.push(format!("no section read from {}", link_map.display()));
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
        errors.extend(undefined_errors(libs, linked, undefined_allowed).map_err(fail)?);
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
        run(Command::new(ar).arg("rcs").arg(d.join("libx.a")).arg(d.join("lib.o")));
        run(Command::new(&cxx)
            .args(["-fuse-ld=lld", "-Wl,--gc-sections"])
            .arg(format!("-Wl,-Map={}", d.join("x.map").display()))
            .arg(d.join("main.o"))
            .arg(d.join("libx.a"))
            .arg("-o")
            .arg(d.join("x")));
        std::fs::write(d.join("weak_allowed.txt"), "_ZN2ns4BodyEv\n").unwrap();
        let check_with = |listed: &[&str]| {
            std::fs::write(d.join("undefined.txt"), listed.iter().map(|n| format!("{n}  # test\n")).collect::<String>()).unwrap();
            let r = check(&d.join("libx.a"), &d.join("x.map"), &d.join("weak_allowed.txt"), "x", Some((&d.join("x"), &d.join("undefined.txt"))));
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
        let _ = std::fs::remove_dir_all(&d);
    }
}

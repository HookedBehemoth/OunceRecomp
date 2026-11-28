//! The build's checks of what it uses: the renderer's undefined symbols against the executable's exports and the
//! sysroot's libraries, before the compiles. The link checks the same (no --allow-shlib-undefined, link.rs); this says
//! it at the start of the build, with what to do about it.

use std::collections::HashSet;
use std::path::Path;

/// A symbol of an ELF64 file's dynamic symbol table
struct Sym {
    name: String,
    defined: bool,
    weak: bool,
    /// its version's name: the needed one of an undefined symbol (GLIBC_2.34), the defined one of a definition
    version: Option<String>,
}

/// The dynamic symbols of an ELF64 file, and the libraries it names (DT_NEEDED)
fn dynsyms(d: &[u8]) -> Result<(Vec<Sym>, Vec<String>), String> {
    if d.len() < 64 || &d[..4] != b"\x7fELF" || d[4] != 2 {
        return Err("not an ELF64 file".into());
    }
    let u16_ = |o: usize| u16::from_le_bytes(d[o..o + 2].try_into().unwrap()) as usize;
    let u32_ = |o: usize| u32::from_le_bytes(d[o..o + 4].try_into().unwrap()) as usize;
    let u64_ = |o: usize| u64::from_le_bytes(d[o..o + 8].try_into().unwrap()) as usize;
    let (shoff, shn) = (u64_(0x28), u16_(0x3c));
    let sh = |i: usize, f: usize| shoff + 64 * i + f;
    let find = |t: usize| (0..shn).find(|&i| u32_(sh(i, 4)) == t);
    let str_at = |tab: usize, at: usize| {
        let at = tab + at;
        let end = d[at..].iter().position(|&b| b == 0).map_or(d.len(), |n| at + n);
        String::from_utf8_lossy(&d[at..end]).into_owned()
    };
    let strtab = |i: usize| u64_(sh(u32_(sh(i, 40)), 24));
    // (the version indexes' names: SHT_GNU_verneed's auxiliary entries (vna_other) and SHT_GNU_verdef's (vd_ndx))
    let mut names = std::collections::HashMap::<usize, String>::new();
    if let Some(i) = find(0x6fff_fffe) {
        let (tab, mut o, n) = (strtab(i), u64_(sh(i, 24)), u32_(sh(i, 44)));
        for _ in 0..n {
            let mut a = o + u32_(o + 8);
            for _ in 0..u16_(o + 2) {
                names.insert(u16_(a + 6), str_at(tab, u32_(a + 8)));
                a += u32_(a + 12);
            }
            o += u32_(o + 12);
        }
    }
    if let Some(i) = find(0x6fff_fffd) {
        let (tab, mut o, n) = (strtab(i), u64_(sh(i, 24)), u32_(sh(i, 44)));
        for _ in 0..n {
            names.insert(u16_(o + 4), str_at(tab, u32_(o + u32_(o + 12))));
            o += u32_(o + 16);
        }
    }
    let mut needed = Vec::new();
    if let Some(i) = find(6) {
        let (tab, off, size) = (strtab(i), u64_(sh(i, 24)), u64_(sh(i, 32)));
        for k in 0..size / 16 {
            if u64_(off + 16 * k) == 1 {
                needed.push(str_at(tab, u64_(off + 16 * k + 8)));
            }
        }
    }
    let Some(ds) = find(11) else { return Ok((Vec::new(), needed)) };
    let (off, size, tab) = (u64_(sh(ds, 24)), u64_(sh(ds, 32)), strtab(ds));
    let versym = find(0x6fff_ffff).map(|i| u64_(sh(i, 24)));
    let mut out = Vec::new();
    for k in 1..size / 24 {
        let o = off + 24 * k;
        let (name, info, shndx) = (u32_(o), d[o + 4], u16_(o + 6));
        let ver = versym.map_or(0, |v| u16_(v + 2 * k) & 0x7fff);
        out.push(Sym {
            name: str_at(tab, name),
            defined: shndx != 0,
            weak: info >> 4 == 2,
            version: if ver > 1 { names.get(&ver).cloned() } else { None },
        });
    }
    Ok((out, needed))
}

/// The renderer is a needed library of the executable, bound by the loader before main: each symbol it leaves
/// undefined, but the weak, must be one the executable exports (`exports`) when it has no version, or one of its
/// needed libraries' in the sysroot, of that version (memcpy@GLIBC_2.14), when it has one. The names of the others, or
/// Ok.
pub fn renderer_symbols(so: &Path, exports: &[String], sysroot: &Path) -> Result<(), String> {
    let read = |p: &Path| std::fs::read(p).map_err(|e| format!("{}: {e}", p.display()));
    let (lib, needed) = dynsyms(&read(so)?)?;
    let exported: HashSet<&str> = exports.iter().map(String::as_str).collect();
    let mut have = HashSet::<(String, String)>::new();
    let mut missing_libs = Vec::new();
    for n in &needed {
        let dirs = ["lib/x86_64-linux-gnu", crate::sysroot::LIB, crate::sysroot::GCC];
        let Some(f) = dirs.iter().map(|d| sysroot.join(d).join(n)).find(|p| p.is_file()) else {
            missing_libs.push(n.clone());
            continue;
        };
        for s in dynsyms(&read(&f)?)?.0 {
            if let (true, Some(v)) = (s.defined, s.version) {
                have.insert((s.name, v));
            }
        }
    }
    let mut calls = Vec::new();
    let mut libc = Vec::new();
    for s in lib.iter().filter(|s| !s.defined && !s.weak && !s.name.is_empty()) {
        match &s.version {
            None if !exported.contains(s.name.as_str()) => calls.push(s.name.clone()),
            Some(v) if !have.contains(&(s.name.clone(), v.clone())) => libc.push(format!("{}@{v}", s.name)),
            _ => {}
        }
    }
    if calls.is_empty() && libc.is_empty() && missing_libs.is_empty() {
        return Ok(());
    }
    let list = |v: &[String]| format!("{}{}", v.iter().take(20).cloned().collect::<Vec<_>>().join(" "), if v.len() > 20 { " ..." } else { "" });
    let mut m = format!("{} would not load with the game:", so.display());
    if !calls.is_empty() {
        m += &format!(
            "\n  {} symbol(s) the executable does not export: {}\n  a call into the executable wants its row in renderer/api/host_exports.h; a host function wants \
             __attribute__((weak)); one of our own globals wants an extern at namespace scope, not inside an anonymous namespace",
            calls.len(),
            list(&calls)
        );
    }
    if !missing_libs.is_empty() {
        m += &format!("\n  libraries the sysroot {} does not have: {}", sysroot.display(), list(&missing_libs));
    }
    if !libc.is_empty() {
        m += &format!(
            "\n  {} symbol version(s) newer than the sysroot's (glibc {}.{}): {}\n  the renderer was built against the system's libraries, not the sysroot \
             (work/renderer's ounce-options.txt; the build says why above)",
            libc.len(),
            crate::sysroot::GLIBC.0,
            crate::sysroot::GLIBC.1,
            list(&libc)
        );
    }
    Err(m)
}

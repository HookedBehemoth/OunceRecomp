//! The game executable's symbols for ounce dlist's issuer names, as `nm --defined-only` lists them (its symbol classes,
//! its order: the names by the locale's collation, as nm sorts them) and `nm -C` demangles them (libstdc++'s
//! demangler, the same code as binutils'), read from the ELF symbol table in this process: nm takes a second for each
//! of the two frames a diff reads, the table a few milliseconds. Only the names an issuer reaches are demangled.

use std::collections::HashMap;
use std::path::Path;
use std::sync::{Arc, Mutex};

/// A symbol nm lists: its value, its name (an offset in the string table), nm's class letter, and what its name says:
/// the guest function it is (`f_<address>`, `<label>.f_<address>`), or another lifted function's name that demangling
/// leaves as it is
struct Sym {
    value: u64,
    name: u32,
    class: u8,
    guest: Option<u32>,
    lifted: bool,
}

pub struct Syms {
    syms: Vec<Sym>,
    strtab: Arc<[u8]>,
}

fn u16_at(d: &[u8], at: usize) -> Option<u16> {
    Some(u16::from_le_bytes(d.get(at..at + 2)?.try_into().ok()?))
}
fn u32_at(d: &[u8], at: usize) -> Option<u32> {
    Some(u32::from_le_bytes(d.get(at..at + 4)?.try_into().ok()?))
}
fn u64_at(d: &[u8], at: usize) -> Option<u64> {
    Some(u64::from_le_bytes(d.get(at..at + 8)?.try_into().ok()?))
}

#[cfg(unix)]
fn read_at(f: &std::fs::File, off: u64, len: usize) -> Option<Vec<u8>> {
    use std::os::unix::fs::FileExt;
    let mut b = vec![0u8; len];
    f.read_exact_at(&mut b, off).ok()?;
    Some(b)
}

#[cfg(not(unix))]
fn read_at(f: &std::fs::File, off: u64, len: usize) -> Option<Vec<u8>> {
    use std::io::{Read, Seek, SeekFrom};
    let mut f = f;
    f.seek(SeekFrom::Start(off)).ok()?;
    let mut b = vec![0u8; len];
    f.read_exact(&mut b).ok()?;
    Some(b)
}

/// The class letter binutils gives a section's symbols by the section's name (bfd's coff_section_type: a prefix
/// followed by one of ".$0123456789" or the name's end), else by its flags (decode_section_type)
fn section_class(name: &[u8], flags: u64, ty: u32) -> u8 {
    const BY_NAME: &[(&[u8], u8)] = &[
        (b".bss", b'b'),
        (b".code", b't'),
        (b".data", b'd'),
        (b"*DEBUG*", b'N'),
        (b".debug", b'N'),
        (b".drectve", b'i'),
        (b".edata", b'e'),
        (b".fini", b't'),
        (b".idata", b'i'),
        (b".init", b't'),
        (b".pdata", b'p'),
        (b".rdata", b'r'),
        (b".rodata", b'r'),
        (b".sbss", b's'),
        (b".scommon", b'c'),
        (b".sdata", b'g'),
        (b".text", b't'),
        (b"vars", b'd'),
        (b"zerovars", b'b'),
    ];
    for (p, c) in BY_NAME {
        if name.starts_with(p) && matches!(name.get(p.len()), None | Some(b'.' | b'$' | b'0'..=b'9')) {
            return *c;
        }
    }
    // (SHF_WRITE 1, SHF_ALLOC 2, SHF_EXECINSTR 4; SHT_NOBITS 8: no contents)
    let (alloc, write, exec, contents) = (flags & 2 != 0, flags & 1 != 0, flags & 4 != 0, ty != 8);
    if exec {
        return b't';
    }
    if alloc && contents {
        return if write { b'd' } else { b'r' };
    }
    if alloc && !contents {
        return b'b';
    }
    if !alloc && contents && name.starts_with(b".debug") {
        return b'N';
    }
    if contents && !write {
        return b'n';
    }
    b'?'
}

impl Syms {
    /// The symbols of a 64-bit little-endian ELF file; None for anything else
    pub fn read(path: &Path) -> Option<Syms> {
        let f = std::fs::File::open(path).ok()?;
        let h = read_at(&f, 0, 64)?;
        if h.get(..6)? != b"\x7fELF\x02\x01" {
            return None;
        }
        let (shoff, shentsize, shnum, shstrndx) = (u64_at(&h, 0x28)?, u16_at(&h, 0x3a)? as usize, u16_at(&h, 0x3c)? as usize, u16_at(&h, 0x3e)? as usize);
        let sh = read_at(&f, shoff, shentsize * shnum)?;
        // (sh_name, sh_type, sh_flags, sh_offset, sh_size, sh_link)
        let secs: Vec<(u32, u32, u64, u64, u64, u32)> = (0..shnum)
            .map(|k| {
                let o = k * shentsize;
                Some((u32_at(&sh, o)?, u32_at(&sh, o + 4)?, u64_at(&sh, o + 8)?, u64_at(&sh, o + 0x18)?, u64_at(&sh, o + 0x20)?, u32_at(&sh, o + 0x28)?))
            })
            .collect::<Option<_>>()?;
        let shstr = secs.get(shstrndx).and_then(|s| read_at(&f, s.3, s.4 as usize)).unwrap_or_default();
        let sec_name = |s: &(u32, u32, u64, u64, u64, u32)| {
            let t = shstr.get(s.0 as usize..).unwrap_or(&[]);
            &t[..t.iter().position(|&b| b == 0).unwrap_or(t.len())]
        };
        let classes: Vec<u8> = secs.iter().map(|s| section_class(sec_name(s), s.2, s.1)).collect();
        // (SHT_SYMTAB: nm reads the static table)
        let st = secs.iter().find(|s| s.1 == 2)?;
        let tab = read_at(&f, st.3, st.4 as usize)?;
        let strs = secs.get(st.5 as usize)?;
        let strtab = read_at(&f, strs.3, strs.4 as usize)?;
        let mut syms = Vec::with_capacity(tab.len() / 24);
        for e in tab.chunks_exact(24).skip(1) {
            let (name, info, shndx, value) = (u32_at(e, 0)?, e[4], u16_at(e, 6)?, u64_at(e, 8)?);
            let (bind, ty) = (info >> 4, info & 0xf);
            // (bfd's classes, bfd_decode_symclass; sections and files are debugging symbols nm leaves out, as it does
            // the undefined with --defined-only)
            if matches!(ty, 3 | 4) || shndx == 0 {
                continue;
            }
            let class = if shndx == 0xfff2 {
                b'C'
            } else if ty == 10 {
                b'i'
            } else if bind == 2 {
                if ty == 1 { b'V' } else { b'W' }
            } else if bind == 10 {
                b'u'
            } else if bind > 1 {
                b'?'
            } else {
                let c = if shndx == 0xfff1 { b'a' } else { classes.get(shndx as usize).copied().unwrap_or(b'a') };
                if bind == 1 { c.to_ascii_uppercase() } else { c }
            };
            let (guest, lifted) = read_name(strtab.get(name as usize..).unwrap_or(&[]));
            syms.push(Sym { value, name, class, guest, lifted });
        }
        Some(Syms { syms, strtab: strtab.into() })
    }

    /// The lifted game's functions, as crash::guest_functions reads them from nm: guest address -> its symbol
    /// (f_<address>, or <label>.f_<address>)
    pub fn guest_functions(&self) -> Guest {
        let mut by: Vec<(u64, u32)> = self.syms.iter().filter_map(|s| Some((u64::from(s.guest?), s.name))).collect();
        by.sort_unstable();
        // (nm lists the names in collation order, and of one address's names the last stays)
        let name = |o: u32| String::from_utf8_lossy(cstr(&self.strtab, o)).into_owned();
        by.dedup_by(|later, kept| {
            if later.0 != kept.0 {
                return false;
            }
            if collate(&name(later.1), &name(kept.1)) == std::cmp::Ordering::Greater {
                kept.1 = later.1;
            }
            true
        });
        Guest { by, strtab: Arc::clone(&self.strtab) }
    }

    /// The host functions (nm's classes t, T, W and w), named lazily
    pub fn host(self) -> Host {
        // (a name demangling leaves as it is and that names a lifted function (f_) is left out now: the most of them)
        let mut by: Vec<(u64, u32)> = self.syms.iter().filter(|s| matches!(s.class, b't' | b'T' | b'W' | b'w') && !s.lifted).map(|s| (s.value, s.name)).collect();
        by.sort_unstable();
        // (an address's names in nm's order: by collation)
        let mut lo = 0;
        while lo < by.len() {
            let hi = lo + by[lo..].iter().take_while(|x| x.0 == by[lo].0).count();
            if hi - lo > 1 {
                let name = |o: u32| String::from_utf8_lossy(cstr(&self.strtab, o)).into_owned();
                by[lo..hi].sort_by(|a, b| collate(&name(a.1), &name(b.1)));
            }
            lo = hi;
        }
        Host { by, strtab: self.strtab, named: Mutex::new(HashMap::new()) }
    }
}

fn cstr(t: &[u8], o: u32) -> &[u8] {
    let t = t.get(o as usize..).unwrap_or(&[]);
    &t[..t.iter().position(|&b| b == 0).unwrap_or(t.len())]
}

/// The lifted game's functions by guest address (their symbols named when asked)
pub struct Guest {
    by: Vec<(u64, u32)>,
    strtab: Arc<[u8]>,
}

impl Guest {
    pub fn is_empty(&self) -> bool {
        self.by.is_empty()
    }

    /// The function at or below a guest address and its symbol, as BTreeMap::range(..=a).next_back() finds it
    pub fn at(&self, a: u64) -> Option<(u64, String)> {
        let i = self.by.partition_point(|x| x.0 <= a).checked_sub(1)?;
        let (f, o) = self.by[i];
        Some((f, String::from_utf8_lossy(cstr(&self.strtab, o)).into_owned()))
    }

    #[cfg(test)]
    fn map(&self) -> std::collections::BTreeMap<u64, String> {
        self.by.iter().map(|&(f, o)| (f, String::from_utf8_lossy(cstr(&self.strtab, o)).into_owned())).collect()
    }
}

/// What a name (NUL-ended) says, read in one pass: the guest address of a name of the form crash::guest_functions
/// takes (^(?:[a-z0-9_]+\.)?f_([0-9a-f]{8})$), and whether it names a lifted function as nm -C prints it (it starts
/// with f_ or holds .f_, and is no name demangling changes: _Z..., _GLOBAL_... after any leading dots)
fn read_name(t: &[u8]) -> (Option<u32>, bool) {
    let (mut len, mut dot, mut dot_f, mut label) = (0, None, false, true);
    while let Some(&b) = t.get(len) {
        match b {
            0 => break,
            b'.' => {
                dot_f |= t.get(len + 1) == Some(&b'f') && t.get(len + 2) == Some(&b'_');
                label &= dot.is_none();
                dot = Some(len);
            }
            b'a'..=b'z' | b'0'..=b'9' | b'_' => {}
            _ => label &= dot.is_some(),
        }
        len += 1;
    }
    let n = &t[..len];
    let body = &n[n.iter().position(|&b| b != b'.' && b != b'$').unwrap_or(len)..];
    let lifted = !body.starts_with(b"_Z") && !body.starts_with(b"_GLOBAL_") && (n.starts_with(b"f_") || dot_f);
    // (the label before the one dot: [a-z0-9_]+; the rest f_ and 8 lower-case hex digits)
    let tail = match dot {
        Some(p) if p > 0 && label => &n[p + 1..],
        Some(_) => return (None, lifted),
        None => n,
    };
    let guest = match tail {
        [b'f', b'_', hex @ ..] if hex.len() == 8 && hex.iter().all(|b| matches!(b, b'0'..=b'9' | b'a'..=b'f')) => {
            Some(hex.iter().fold(0u32, |v, &b| v << 4 | (if b <= b'9' { b - b'0' } else { b - b'a' + 10 }) as u32))
        }
        _ => None,
    };
    (guest, lifted)
}

/// The executable's host functions by address: the name nm -C gives the function an address is in, as
/// dlist's issuers show it (no arguments, an anonymous namespace as {anon})
pub struct Host {
    /// (address, name) of each function symbol, by address, an address's names in nm's order
    by: Vec<(u64, u32)>,
    strtab: Arc<[u8]>,
    /// (each address's name once looked up: None where nm's listing leaves it out)
    named: Mutex<HashMap<u64, Option<String>>>,
}

impl Host {
    /// The function below an address, as BTreeMap::range(..below).next_back() over nm -C's listing finds it (each
    /// address's last name in nm's order, those named f_ (the lifted game's) left out)
    pub fn below(&self, below: u64) -> Option<String> {
        let mut hi = self.by.partition_point(|x| x.0 < below);
        while hi > 0 {
            let at = self.by[hi - 1].0;
            let lo = self.by[..hi].partition_point(|x| x.0 < at);
            if let Some(n) = self.named(at, lo, hi) {
                return Some(n);
            }
            hi = lo;
        }
        None
    }

    fn named(&self, at: u64, lo: usize, hi: usize) -> Option<String> {
        if let Some(n) = self.named.lock().unwrap().get(&at) {
            return n.clone();
        }
        let n = self.by[lo..hi].iter().rev().find_map(|&(_, o)| {
            let n = demangle(&String::from_utf8_lossy(cstr(&self.strtab, o)));
            if n.starts_with("f_") || n.contains(".f_") {
                return None;
            }
            let n = n.replace("(anonymous namespace)", "{anon}");
            Some(match n.find('(') {
                Some(p) if !n.starts_with('(') => n[..p].to_string(),
                _ => n,
            })
        });
        self.named.lock().unwrap().insert(at, n.clone());
        n
    }
}

/// nm's order of two names: the locale's collation (LC_COLLATE, as nm sets it from the environment)
#[cfg(unix)]
fn collate(a: &str, b: &str) -> std::cmp::Ordering {
    use std::ffi::CString;
    static LOCALE: std::sync::Once = std::sync::Once::new();
    LOCALE.call_once(|| unsafe {
        libc::setlocale(libc::LC_COLLATE, c"".as_ptr());
    });
    match (CString::new(a), CString::new(b)) {
        (Ok(x), Ok(y)) => unsafe { libc::strcoll(x.as_ptr(), y.as_ptr()) }.cmp(&0),
        _ => a.cmp(b),
    }
}

#[cfg(not(unix))]
fn collate(a: &str, b: &str) -> std::cmp::Ordering {
    a.cmp(b)
}

#[cfg(unix)]
extern "C" {
    fn __cxa_demangle(mangled: *const std::ffi::c_char, out: *mut std::ffi::c_char, len: *mut usize, status: *mut i32) -> *mut std::ffi::c_char;
}

/// A name as nm -C prints it (binutils' bfd_demangle: leading dots kept aside, a version after '@' too; an Itanium
/// name demangled, anything else as it is)
pub fn demangle(name: &str) -> String {
    let body = name.trim_start_matches(['.', '$']);
    let pre = &name[..name.len() - body.len()];
    let (body, suf) = body.find('@').map_or((body, ""), |p| (&body[..p], &body[p..]));
    let d = if let Some(rest) = body.strip_prefix("_GLOBAL_").filter(|r| matches!(r.as_bytes(), [b'.' | b'_' | b'$', b'D' | b'I', b'_', ..])) {
        let what = if rest.as_bytes()[1] == b'I' { "global constructors keyed to " } else { "global destructors keyed to " };
        let r = &rest[3..];
        Some(format!("{what}{}", if r.starts_with("_Z") { cxa_demangle(r).unwrap_or_else(|| r.to_string()) } else { r.to_string() }))
    } else if body.starts_with("_Z") {
        cxa_demangle(body)
    } else {
        None
    };
    match d {
        Some(d) => format!("{pre}{d}{suf}"),
        None => name.to_string(),
    }
}

#[cfg(not(unix))]
fn cxa_demangle(_: &str) -> Option<String> {
    None
}

#[cfg(unix)]
fn cxa_demangle(s: &str) -> Option<String> {
    let c = std::ffi::CString::new(s).ok()?;
    let mut status = 0i32;
    let p = unsafe { __cxa_demangle(c.as_ptr(), std::ptr::null_mut(), std::ptr::null_mut(), &mut status) };
    if p.is_null() || status != 0 {
        return None;
    }
    let out = unsafe { std::ffi::CStr::from_ptr(p) }.to_string_lossy().into_owned();
    unsafe { libc::free(p.cast()) };
    Some(out)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn guest_names_are_read_as_the_lifter_writes_them() {
        let guest = |n: &str| read_name(format!("{n}\0rest").as_bytes()).0;
        assert_eq!(guest("f_8001a2b0"), Some(0x8001a2b0));
        assert_eq!(guest("actor_update.f_8001a2b0"), Some(0x8001a2b0));
        assert_eq!(guest("Actor.f_8001a2b0"), None);
        assert_eq!(guest(".f_8001a2b0"), None);
        assert_eq!(guest("f_8001A2B0"), None);
        assert_eq!(guest("f_8001a2b"), None);
        assert_eq!(guest("f_8001a2b01"), None);
        assert_eq!(guest("a.b.f_8001a2b0"), None);
        assert_eq!(guest("a-b.f_8001a2b0"), None);
        let lifted = |n: &str| read_name(format!("{n}\0").as_bytes()).1;
        assert!(lifted("f_8001a2b0") && lifted("actor_update.f_8001a2b0") && lifted("x.f_1"));
        assert!(!lifted("_Z3f_av") && !lifted(".._Z3foo.f_1") && !lifted("draw") && !lifted("af_1"));
    }

    #[test]
    fn names_demangle_as_nm_prints_them() {
        assert_eq!(demangle("main"), "main");
        assert_eq!(demangle("_ZN3hsd3EnvC2Ev"), "hsd::Env::Env()");
        assert_eq!(demangle("_ZN12_GLOBAL__N_14drawEv"), "(anonymous namespace)::draw()");
        assert_eq!(demangle("_Z3foov.cold"), "foo() [clone .cold]");
        assert_eq!(demangle("_Z3foov@GLIBC_2.2"), "foo()@GLIBC_2.2");
        assert_eq!(demangle("_Znotmangled"), "_Znotmangled");
    }

    /// Every name nm -C gives the host functions of OUNCE_DLIST_EXE, and the guest's of nm, read alike here
    #[test]
    #[ignore]
    fn the_symbols_match_nm() {
        let Some(exe) = std::env::var_os("OUNCE_DLIST_EXE") else { return };
        let exe = Path::new(&exe);
        let syms = Syms::read(exe).expect("an ELF file");
        assert_eq!(syms.guest_functions().map(), crate::crash::guest_functions(exe));
        let nm = crate::dlist::host_symbols_nm(exe);
        // (every symbol's address and nm's, and the one after each)
        let mut addrs: Vec<u64> = syms.syms.iter().map(|s| s.value).chain(nm.keys().copied()).collect();
        addrs.sort_unstable();
        addrs.dedup();
        let host = syms.host();
        let mut bad = 0;
        for a in addrs {
            let (mine, theirs) = (host.below(a + 1), nm.range(..a + 1).next_back().map(|x| x.1.clone()));
            if mine != theirs || host.below(a) != nm.range(..a).next_back().map(|x| x.1.clone()) {
                bad += 1;
                if bad < 20 {
                    eprintln!("{a:x}: {mine:?} against nm's {theirs:?}");
                }
            }
        }
        assert_eq!(bad, 0);
    }
}

//! The game's link: lld in this process (src/lld_shim.cpp), with the command line clang's driver gives ld.lld for
//! `clang --sysroot=<the build's sysroot> -fuse-ld=lld -o <exe> ...` (a PIE against its glibc, libgcc's start and end
//! files).

use std::ffi::{c_char, c_int, c_void, CStr, CString};
use std::path::{Path, PathBuf};

extern "C" {
    fn hk_lld_link(argv: *const *const c_char, argc: c_int, msg: *mut *mut c_char) -> c_int;
    fn hk_free(p: *mut c_void);
}

/// ld.lld with these arguments (without the driver's name): lld's messages, or Err(them) on a failure
pub fn lld(args: &[String]) -> Result<String, String> {
    lld_main("ld.lld", args)
}

/// lld-link (lld's COFF driver) with these arguments: as `lld`
pub fn lld_coff(args: &[String]) -> Result<String, String> {
    lld_main("lld-link", args)
}

/// lld in this process, the driver `driver` names
fn lld_main(driver: &str, args: &[String]) -> Result<String, String> {
    let a: Vec<CString> = std::iter::once(driver).chain(args.iter().map(String::as_str)).map(|s| CString::new(s).unwrap()).collect();
    let argv: Vec<*const c_char> = a.iter().map(|s| s.as_ptr()).collect();
    let mut msg = std::ptr::null_mut();
    let code = unsafe { hk_lld_link(argv.as_ptr(), argv.len() as c_int, &mut msg) };
    let text = if msg.is_null() { String::new() } else { unsafe { CStr::from_ptr(msg) }.to_string_lossy().into_owned() };
    if !msg.is_null() {
        unsafe { hk_free(msg as *mut c_void) };
    }
    if code == 0 { Ok(text) } else { Err(text) }
}

/// The start files and the libraries' link names: the build's sysroot (sysroot.rs), glibc's in its LIB, GCC's in its
/// GCC folder
pub struct Sysroot {
    pub root: PathBuf,
}

impl Sysroot {
    fn crt(&self, f: &str) -> PathBuf {
        self.root.join(crate::sysroot::LIB).join(f)
    }
    fn gcc(&self, f: &str) -> PathBuf {
        self.root.join(crate::sysroot::GCC).join(f)
    }
}

/// The game description's link order (`hot_order.bin`: "HOTO", u32 count, count u32 guest addresses, little-endian)
/// as lld's symbol-ordering file `hot_order.txt` in `dir`, one f_<address> per line; its path
pub fn order_file(bin: &Path, dir: &Path) -> Result<PathBuf, String> {
    let d = std::fs::read(bin).map_err(|e| format!("{}: {e}", bin.display()))?;
    let n = if d.len() >= 8 && &d[..4] == b"HOTO" { u32::from_le_bytes(d[4..8].try_into().unwrap()) as usize } else { usize::MAX };
    if n == usize::MAX || d.len() != 8 + 4 * n {
        return Err(format!("{} is not a link order (\"HOTO\", u32 count, count u32 addresses)", bin.display()));
    }
    let text: String = d[8..].chunks_exact(4).map(|c| format!("f_{:08x}\n", u32::from_le_bytes(c.try_into().unwrap()))).collect();
    let p = dir.join("hot_order.txt");
    // (written when it changed: the link's stamp keys on the file, linkstamp.rs)
    if std::fs::read(&p).ok().as_deref() != Some(text.as_bytes()) {
        std::fs::write(&p, text).map_err(|e| format!("{}: {e}", p.display()))?;
    }
    Ok(p)
}


/// What goes into the executable
pub struct Exe<'a> {
    pub out: &'a Path,
    /// the link map beside it (Windows: it names the functions; ounce tool link --map)
    pub map: Option<&'a Path>,
    /// the objects, in the link's order
    pub objects: &'a [PathBuf],
    /// --symbol-ordering-file (order_file's)
    pub order: Option<&'a Path>,
    /// libraries after the objects: static archives' paths, or -l names
    pub libs: &'a [String],
}

/// the game's link line, as clang's driver expands `clang -fuse-ld=lld` for ld.lld
pub fn exe_args(x: &Exe, s: &Sysroot) -> Vec<String> {
    let p = |p: &Path| p.to_string_lossy().into_owned();
    let mut a: Vec<String> = ["--hash-style=gnu", "--build-id", "--eh-frame-hdr", "-m", "elf_x86_64", "-pie", "-dynamic-linker",
                              "/lib64/ld-linux-x86-64.so.2", "-o"]
        .iter()
        .map(|s| s.to_string())
        .collect();
    a.push(p(x.out));
    a.push(format!("--sysroot={}", p(&s.root)));
    a.push(p(&s.crt("Scrt1.o")));
    a.push(p(&s.crt("crti.o")));
    a.push(p(&s.gcc("crtbeginS.o")));
    // (the driver's -L folders for a Debian sysroot; libc.so's script names /lib/... inside --sysroot)
    for d in [crate::sysroot::GCC, crate::sysroot::LIB, "lib/x86_64-linux-gnu", "usr/lib"] {
        a.push(format!("-L{}", p(&s.root.join(d))));
    }
    if let Some(m) = x.map {
        a.push(format!("-Map={}", p(m)));
    }
    a.push("--gc-sections".into());
    a.extend(x.objects.iter().map(|o| p(o)));
    if let Some(o) = x.order {
        a.push(format!("--symbol-ordering-file={}", p(o)));
        a.push("--no-warn-symbol-ordering".into());
    }
    a.extend(x.libs.iter().cloned());
    for l in ["-lpthread", "-ldl", "-lm", "-lgcc", "--as-needed", "-lgcc_s", "--no-as-needed", "-lc", "-lgcc", "--as-needed", "-lgcc_s", "--no-as-needed"] {
        a.push(l.into());
    }
    a.push(p(&s.gcc("crtendS.o")));
    a.push(p(&s.crt("crtn.o")));
    a
}

/// A C++ name of MSVC's (`?name@inner@outer@@<type>`) as the image header has it (`outer::inner::name`, whose symbol the
/// image's object defines without a type, as the game's ABI names it: lift's patch.rs `image_symbol`); None: a template's or an operator's
fn image_name(msvc: &str) -> Option<String> {
    let mut rest = msvc.strip_prefix('?')?;
    let mut parts: Vec<&str> = Vec::new();
    while !rest.starts_with('@') {
        let first = rest.chars().next()?;
        if first == '?' {
            return None;
        }
        if let Some(back) = first.to_digit(10) {
            // (a name said before, by its place)
            parts.push(parts.get(back as usize).copied()?);
            rest = &rest[1..];
        } else {
            let (part, after) = rest.split_once('@')?;
            parts.push(part);
            rest = after;
        }
    }
    match &parts[..] {
        [] => None,
        [one] => Some(one.to_string()),
        _ => Some(format!("_ZN{}E", parts.iter().rev().map(|p| format!("{}{p}", p.len())).collect::<String>())),
    }
}

/// Windows: `/alternatename`s that give libs' and the patches' C++ names of the image (IMAGE_ALIAS, IMAGE_DATA) to the
/// image object's symbols. MSVC's name of a variable has its type, which the image header does not say, so the names
/// are taken from the objects: each undefined one whose name without the type the image's object defines. llvm-nm reads
/// them (LLVM's, beside clang).
fn image_alternates(x: &Exe) -> Vec<String> {
    let named = |p: &Path, f: fn(&str) -> bool| p.file_name().is_some_and(|n| f(&n.to_string_lossy()));
    let nm = |files: Vec<String>, flag: &str| -> Vec<String> {
        if files.is_empty() {
            return Vec::new();
        }
        let out = std::process::Command::new("llvm-nm").args(["--no-demangle", "-g", "-j", flag]).args(&files).output();
        let out = out.unwrap_or_else(|e| crate::fail(format!("llvm-nm (LLVM's, beside clang: the link reads the objects' names with it): {e}")));
        if !out.status.success() {
            crate::fail(format!("llvm-nm failed:\n{}", String::from_utf8_lossy(&out.stderr)));
        }
        String::from_utf8_lossy(&out.stdout).lines().map(|l| l.trim().to_string()).collect()
    };
    let image: Vec<String> = x.objects.iter().filter(|o| named(o, |n| n == "hos_image.o")).map(|o| o.to_string_lossy().into_owned()).collect();
    let defined: std::collections::HashSet<String> = nm(image, "--defined-only").into_iter().collect();
    let mut users: Vec<String> = x.objects.iter().filter(|o| named(o, |n| n.starts_with("host_"))).map(|o| o.to_string_lossy().into_owned()).collect();
    users.extend(x.libs.iter().filter(|l| l.ends_with(".a") && Path::new(l).is_file()).cloned());
    let mut wanted: Vec<String> = nm(users, "--undefined-only").into_iter().filter(|n| n.starts_with('?')).collect();
    wanted.sort();
    wanted.dedup();
    wanted.iter().filter_map(|w| image_name(w).filter(|n| defined.contains(n)).map(|n| format!("/alternatename:{w}={n}"))).collect()
}

/// The Windows link line, for lld-link (lld's COFF driver; argv[0] "lld-link", `lld_coff`): a console program against
/// the static C runtime (libcmt, which the host's objects name) and MSVC's and the SDK's libraries (windows.rs). The
/// renderer is one of the static libraries (`libs`), as on Linux. /OPT:NOICF: identical lifted functions keep their own addresses (code pointers are compared).
/// The guest window's fixed address (A64_HOST_BASE) is reserved at start, so the image stays relocatable (ASLR).
/// /force:unresolved: libs declare functions and names of the game that nothing live uses (not ported); lld's ELF driver
/// asks only for what is left after --gc-sections, lld-link for everything before /opt:ref, so here they are warnings.
pub fn exe_args_windows(x: &Exe, lib_dirs: &[PathBuf]) -> Vec<String> {
    let p = |p: &Path| p.to_string_lossy().into_owned();
    let mut a: Vec<String> = ["/nologo", "/machine:x64", "/subsystem:console", "/stack:8388608", "/opt:ref", "/opt:noicf", "/incremental:no",
                              "/manifest:no", "/noimplib", "/debug:none", "/force:unresolved"]
        .iter()
        .map(|s| s.to_string())
        .collect();
    a.push(format!("/out:{}", p(x.out)));
    for d in lib_dirs {
        a.push(format!("/libpath:{}", p(d)));
    }
    if let Some(m) = x.map {
        a.push(format!("/map:{}", p(m)));
    }
    a.extend(x.objects.iter().map(|o| p(o)));
    if let Some(o) = x.order {
        // (4037: a name the order file lists that is not a function of its own here)
        a.push(format!("/order:@{}", p(o)));
        a.push("/ignore:4037".into());
    }
    a.extend(x.libs.iter().cloned());
    a.extend(image_alternates(x));
    // (clang's own functions, which its code calls for what the CPU has no instruction for: 128-bit division)
    a.push(p(&crate::resource_dir().join("lib/windows/clang_rt.builtins-x86_64.lib")));
    for l in ["libcmt.lib", "oldnames.lib", "kernel32.lib", "user32.lib", "advapi32.lib", "shell32.lib", "ole32.lib", "synchronization.lib",
              "winmm.lib", "psapi.lib", "uuid.lib"] {
        a.push(l.into());
    }
    a
}

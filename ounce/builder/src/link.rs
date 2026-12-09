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
    std::fs::write(&p, text).map_err(|e| format!("{}: {e}", p.display()))?;
    Ok(p)
}

/// What goes into the executable
pub struct Exe<'a> {
    pub out: &'a Path,
    /// the link map beside it (crash offsets -> functions)
    pub map: Option<&'a Path>,
    /// the objects, in the link's order
    pub objects: &'a [PathBuf],
    /// --symbol-ordering-file (order_file's)
    pub order: Option<&'a Path>,
    /// libraries after the objects: static archives' paths, or -l names
    pub libs: &'a [String],
    /// the renderer the executable links (ounce_renderer.so, found beside it at run time; on Windows its import
    /// library, ounce_renderer.lib beside ounce_renderer.dll), and the functions it calls in the executable
    /// (`host_exports`): the executable exports exactly those
    pub renderer: Option<&'a Path>,
    pub exports: &'a [String],
}

/// The functions the renderer calls in the executable: the rows of renderer/api/host_exports.h's MKWVK_HOST_EXPORTS
/// (`X(return type, name, (parameters), (arguments))`), the one list both links take (the executable's exports, the
/// renderer's imports)
pub fn host_exports(root: &Path) -> Result<Vec<String>, String> {
    x_rows(&root.join("renderer/api/host_exports.h"), "MKWVK_HOST_EXPORTS")
}

/// What the executable exports beyond the renderer's rows: what hookshot_hrhost.so calls in it (hrhost/hr_host.h's
/// HR_HOST_EXE_IMPORTS rows) and the image's names (the game's image header, IMAGE_DATA and IMAGE_FN, and the functions
/// of the boundary's inventory), which the module takes as weak references the loader binds when the executable opens it
pub fn module_exports(root: &Path, image_symbols: Option<&Path>, boundary: Option<&Path>) -> Result<Vec<String>, String> {
    let mut v = x_rows(&root.join("hrhost/hr_host.h"), "HR_HOST_EXE_IMPORTS")?;
    let mut texts = Vec::new();
    for h in image_symbols.iter().chain(boundary.iter()) {
        texts.push((h.to_string_lossy().into_owned(), std::fs::read_to_string(h).map_err(|e| format!("{}: {e}", h.display()))?));
    }
    let ps = ounce_lift::patch::scan_texts(&texts)?;
    v.extend(ps.data.iter().map(|d| d.name.clone()).chain(ps.image_fns.iter().map(|f| f.name.clone())));
    v.sort();
    v.dedup();
    Ok(v)
}

/// the names of an X-macro list `#define <list>(X)` of rows `X(return type, name, ...)`, one a line
fn x_rows(p: &Path, list: &str) -> Result<Vec<String>, String> {
    let text = std::fs::read_to_string(p).map_err(|e| format!("{}: {e}", p.display()))?;
    let start = text.find(&format!("#define {list}(X)")).ok_or_else(|| format!("{}: no {list}(X)", p.display()))?;
    let mut names = Vec::new();
    for line in text[start..].lines().skip(1) {
        let l = line.trim();
        let Some(rest) = l.strip_prefix("X(") else { break };
        let name = rest.split(',').nth(1).map(str::trim).filter(|n| !n.is_empty() && n.chars().all(|c| c.is_ascii_alphanumeric() || c == '_'));
        names.push(name.ok_or_else(|| format!("{}: a row that is not X(type, name, (...), (...)): {l}", p.display()))?.to_string());
    }
    if names.is_empty() {
        return Err(format!("{}: {list} has no rows", p.display()));
    }
    Ok(names)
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
    // (--export-dynamic-symbol: what ounce_renderer.so calls in the executable, host_exports.h's rows; the renderer is a
    // needed library found beside the executable, $ORIGIN, so the loader binds both directions before main)
    a.push("--gc-sections".into());
    for e in x.exports {
        a.push(format!("--export-dynamic-symbol={e}"));
    }
    a.extend(x.objects.iter().map(|o| p(o)));
    if let Some(r) = x.renderer {
        // (by its folder and file name, -l:: the needed entry is the library's soname, or that name when it has none,
        // never the build's path)
        a.push(format!("-L{}", p(r.parent().unwrap_or(Path::new(".")))));
        a.push(format!("-l:{}", r.file_name().map_or(String::new(), |n| n.to_string_lossy().into_owned())));
        a.push("--enable-new-dtags".into());
        a.push("-rpath=$ORIGIN".into());
        // (no --allow-shlib-undefined: the renderer is built against the same sysroot (commands.rs), so lld resolves each
        // of its references, its calls into the executable and its versioned C library symbols, or fails the link)
    }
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

/// The Windows link line, for lld-link (lld's COFF driver; argv[0] "lld-link", `lld_coff`): a console program against
/// the static C runtime (libcmt, which the host's objects name) and MSVC's and the SDK's libraries (windows.rs). The
/// executable exports what the renderer calls (host_exports.h's rows, /EXPORT each; the renderer imports them from an
/// import library of the same list, renderer/meson.build) and links the renderer's import library, its DLL delay-loaded
/// so a missing one is our message (runtime/os/os_win.c's delay-load hook), not the loader's. /OPT:NOICF: identical lifted functions keep their own addresses (code pointers are compared).
/// The guest window's fixed address (A64_HOST_BASE) is reserved at start, so the image stays relocatable (ASLR).
pub fn exe_args_windows(x: &Exe, lib_dirs: &[PathBuf]) -> Vec<String> {
    let p = |p: &Path| p.to_string_lossy().into_owned();
    let mut a: Vec<String> = ["/nologo", "/machine:x64", "/subsystem:console", "/stack:8388608", "/opt:ref", "/opt:noicf", "/incremental:no",
                              "/manifest:no", "/noimplib", "/debug:none"]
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
    for e in x.exports {
        a.push(format!("/export:{e}"));
    }
    if let Some(r) = x.renderer {
        a.push(p(r));
        a.push("/delayload:ounce_renderer.dll".into());
        a.push("delayimp.lib".into());
    }
    a.extend(x.libs.iter().cloned());
    for l in ["libcmt.lib", "oldnames.lib", "kernel32.lib", "user32.lib", "advapi32.lib", "shell32.lib", "ole32.lib", "synchronization.lib",
              "winmm.lib", "psapi.lib", "uuid.lib"] {
        a.push(l.into());
    }
    a
}

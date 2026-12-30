//! `ounce tool boundary`: the scan of libs' declarations by clang's libraries in this process (src/boundary_shim.cpp), and the
//! files of what ounce_core::boundary makes of them, the bodies, the patches' entries and the inventory (docs/boundary.md).

use std::ffi::{c_char, c_int, c_void, CStr, CString};
use std::fmt::Write as _;
use std::path::{Path, PathBuf};

use ounce_core::boundary::{cpp, inventory, parse_scan, resolve, shown, Decl};
use ounce_core::labels;
use ounce_core::sys::canonical;

extern "C" {
    fn hk_boundary_scan(argv: *const *const c_char, argc: c_int, err: *mut *mut c_char) -> *mut c_char;
    fn hk_virtual_calls_scan(argv: *const *const c_char, argc: c_int, root: *const c_char, err: *mut *mut c_char) -> *mut c_char;
    fn hk_free(p: *mut c_void);
}

// ---- the scan

/// a command line's words as Windows splits it (Ninja's compile_commands.json there): a backslash is itself but before a
/// quote, where two are one and an odd one makes the quote a character
#[cfg_attr(not(windows), allow(dead_code))]
fn windows_words(s: &str) -> Vec<String> {
    let (mut out, mut cur, mut any, mut quoted) = (Vec::new(), String::new(), false, false);
    let mut it = s.chars().peekable();
    while let Some(c) = it.next() {
        match c {
            '\\' => {
                let mut n = 1;
                while it.next_if_eq(&'\\').is_some() {
                    n += 1;
                }
                let before_quote = it.peek() == Some(&'"');
                cur.extend(std::iter::repeat_n('\\', if before_quote { n / 2 } else { n }));
                if before_quote && n % 2 == 1 {
                    cur.extend(it.next());
                }
            }
            '"' => {
                any = true;
                quoted = !quoted;
            }
            c if c.is_whitespace() && !quoted => {
                if any || !cur.is_empty() {
                    out.push(std::mem::take(&mut cur));
                }
                any = false;
            }
            c => cur.push(c),
        }
    }
    if any || !cur.is_empty() {
        out.push(cur);
    }
    out
}

/// a shell command line's words (meson's compile_commands.json "command": quoting as POSIX sh)
#[cfg_attr(windows, allow(dead_code))]
fn shell_words(s: &str) -> Vec<String> {
    let (mut out, mut cur, mut any) = (Vec::new(), String::new(), false);
    let mut it = s.chars();
    while let Some(c) = it.next() {
        match c {
            '\'' => {
                any = true;
                for c in it.by_ref() {
                    if c == '\'' {
                        break;
                    }
                    cur.push(c);
                }
            }
            '"' => {
                any = true;
                while let Some(c) = it.next() {
                    match c {
                        '"' => break,
                        '\\' => cur.extend(it.next()),
                        c => cur.push(c),
                    }
                }
            }
            '\\' => {
                any = true;
                cur.extend(it.next());
            }
            c if c.is_whitespace() => {
                if any || !cur.is_empty() {
                    out.push(std::mem::take(&mut cur));
                }
                any = false;
            }
            c => cur.push(c),
        }
    }
    if any || !cur.is_empty() {
        out.push(cur);
    }
    out
}

/// The flags the build compiles source with (compile_commands.json), paths made absolute; without the input, the
/// output and the dependency file
pub fn compile_args(compdb: &Path, source: &Path) -> Result<Vec<String>, String> {
    let text = std::fs::read_to_string(compdb).map_err(|e| format!("{}: {e}", compdb.display()))?;
    let v: serde_json::Value = serde_json::from_str(&text).map_err(|e| format!("{}: {e}", compdb.display()))?;
    let want = canonical(source).map_err(|e| format!("{}: {e}", source.display()))?;
    for e in v.as_array().into_iter().flatten() {
        if canonical(&entry_file(e)).ok().as_deref() == Some(want.as_path()) {
            return Ok(entry_args(e, &want));
        }
    }
    Err(format!("{}: no entry for {}", compdb.display(), source.display()))
}

/// A compile database entry's source
fn entry_file(e: &serde_json::Value) -> PathBuf {
    PathBuf::from(e["directory"].as_str().unwrap_or(".")).join(e["file"].as_str().unwrap_or(""))
}

/// A compile database entry's flags, without its output, its depfile and its source (`want`, canonical), paths absolute
fn entry_args(e: &serde_json::Value, want: &Path) -> Vec<String> {
    let dir = PathBuf::from(e["directory"].as_str().unwrap_or("."));
    let args: Vec<String> = match e["arguments"].as_array() {
        Some(a) => a.iter().filter_map(|x| x.as_str().map(String::from)).collect(),
        None => {
            let command = e["command"].as_str().unwrap_or("");
            if cfg!(windows) { windows_words(command) } else { shell_words(command) }
        }
    };
    let abs = |p: &str| dir.join(p).to_string_lossy().into_owned();
    let mut out = Vec::new();
    let mut it = args.into_iter().skip(1);
    while let Some(a) = it.next() {
        match a.as_str() {
            "-o" | "-MQ" | "-MF" | "-MT" => {
                it.next();
            }
            "-c" | "-MD" | "-MMD" => {}
            "-I" | "-isystem" => {
                let p = it.next().unwrap_or_default();
                out.extend([a.clone(), abs(&p)]);
            }
            // (a file of the build's, or a header on the search path)
            "-include" => {
                let p = it.next().unwrap_or_default();
                out.extend([a.clone(), if dir.join(&p).is_file() { abs(&p) } else { p }]);
            }
            a if a.starts_with("-fdiagnostics-color") => {}
            a if a.starts_with("-I") => out.push(format!("-I{}", abs(&a[2..]))),
            a if a.starts_with("-isystem") => out.push(format!("-isystem{}", abs(&a["-isystem".len()..]))),
            a if canonical(&dir.join(a)).ok().as_deref() == Some(want) => {}
            a => out.push(a.to_string()),
        }
    }
    out
}

/// what one source's parse may take (the memory gate)
const NEED_PARSE_MB: u64 = 400;

/// The C++ virtual calls of the sources under `folders` (relative to `root`) that the compile database compiles, each
/// parsed once in this process (src/boundary_shim.cpp, VirtualCalls), on every core: rows of file (relative to the
/// root), line, the object's class and the function (lint/virtuals.rs)
pub fn virtual_calls(compdb: &Path, root: &Path, folders: &[&str], resource_dir: &Path) -> Result<Vec<String>, String> {
    let text = std::fs::read_to_string(compdb).map_err(|e| format!("{}: {e}", compdb.display()))?;
    let v: serde_json::Value = serde_json::from_str(&text).map_err(|e| format!("{}: {e}", compdb.display()))?;
    let root = canonical(&root).map_err(|e| format!("{}: {e}", root.display()))?;
    let dirs: Vec<PathBuf> = folders.iter().map(|f| root.join(f)).collect();
    let mut units: Vec<(PathBuf, Vec<String>)> = Vec::new();
    for e in v.as_array().into_iter().flatten() {
        let Ok(f) = canonical(&entry_file(e)) else { continue };
        if f.extension().is_none_or(|x| x != "cpp") || !dirs.iter().any(|d| f.starts_with(d)) || units.iter().any(|u| u.0 == f) {
            continue;
        }
        let args = entry_args(e, &f);
        units.push((f, args));
    }
    // (the game's patches are the builder's to compile, host.rs: they read libs as this file does)
    if let Some(flags) = units.iter().find(|u| u.0.ends_with("libs/src/engine/engine_System.cpp")).map(|u| u.1.clone()) {
        let patches = dirs.iter().flat_map(|d| crate::lint::walk(d, &["cpp"])).filter(|p| !p.starts_with(root.join("libs"))).map(|p| (p, flags.clone()));
        units.extend(patches.collect::<Vec<_>>());
    }
    // (as the shim writes a file's path: / between its folders)
    let prefix = format!("{}/", if cfg!(windows) { root.display().to_string().replace('\\', "/") } else { root.display().to_string() });
    let next = std::sync::atomic::AtomicUsize::new(0);
    let threads = std::thread::available_parallelism().map_or(4, |n| n.get());
    let gate = crate::gate::Gate::new();
    let results: Vec<Result<Vec<String>, String>> = std::thread::scope(|s| {
        let hs: Vec<_> = (0..threads)
            .map(|_| {
                s.spawn(|| {
                    let mut rows = Vec::new();
                    loop {
                        let i = next.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
                        let Some((f, flags)) = units.get(i) else { return Ok(rows) };
                        let mut a: Vec<String> = vec!["clang".into(), "-fsyntax-only".into(), "-xc++".into(), "-Wno-everything".into(), "-resource-dir".into(), resource_dir.display().to_string()];
                        a.extend(flags.iter().cloned());
                        a.push(f.display().to_string());
                        let c: Vec<CString> = a.iter().map(|s| CString::new(s.as_str()).unwrap()).collect();
                        let argv: Vec<*const c_char> = c.iter().map(|s| s.as_ptr()).collect();
                        let r = CString::new(prefix.as_str()).unwrap();
                        let mut err = std::ptr::null_mut();
                        let _lease = gate.enter(NEED_PARSE_MB);
                        let p = unsafe { hk_virtual_calls_scan(argv.as_ptr(), argv.len() as c_int, r.as_ptr(), &mut err) };
                        if p.is_null() {
                            let e = unsafe { CStr::from_ptr(err) }.to_string_lossy().into_owned();
                            unsafe { hk_free(err as *mut c_void) };
                            return Err(format!("{}: {e}", f.display()));
                        }
                        rows.extend(unsafe { CStr::from_ptr(p) }.to_string_lossy().lines().map(String::from));
                        unsafe { hk_free(p as *mut c_void) };
                    }
                })
            })
            .collect();
        hs.into_iter().map(|h| h.join().unwrap_or_else(|_| Err("a parse panicked".into()))).collect()
    });
    let mut rows = Vec::new();
    for r in results {
        rows.extend(r?);
    }
    rows.sort();
    rows.dedup();
    Ok(rows)
}

/// The headers under the folders that hold an annotation (by their text: any of the macros), but the macros' own, each with
/// its shard: the folder below the scanned one that holds it (libs/include/gsys/... is gsys), or the scanned folder's
/// name
fn annotated_headers(dirs: &[PathBuf]) -> Vec<(String, PathBuf)> {
    fn walk(d: &Path, out: &mut Vec<PathBuf>) {
        let Ok(rd) = std::fs::read_dir(d) else { return };
        let mut es: Vec<PathBuf> = rd.filter_map(|e| e.ok().map(|e| e.path())).collect();
        es.sort();
        for p in es {
            if p.is_dir() {
                walk(&p, out);
            } else if matches!(p.extension().and_then(|e| e.to_str()), Some("h" | "hpp"))
                && p.file_name().is_some_and(|n| n != "engine_Boundary.h")
                && std::fs::read_to_string(&p).is_ok_and(|t| ["GUEST_CALL(", "GUEST_REPLACE(", "GUEST_HOOK(", "GUEST_WRAP(", "GUEST_VIRTUAL(", "GUEST_VIRTUAL_DEFAULT(", "GUEST_VIRTUAL_IS(", "GUEST_CODE(", "GUEST_REPLACE_SDK(", "GUEST_ANSWER_SDK(", "GUEST_SVC("].iter().any(|a| t.contains(a)))
            {
                out.push(p);
            }
        }
    }
    let mut out = Vec::new();
    for d in dirs {
        let mut found = Vec::new();
        walk(d, &mut found);
        for p in found {
            let rel = p.strip_prefix(d).unwrap_or(&p);
            let shard = match rel.components().count() {
                1 => d.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default(),
                _ => rel.components().next().unwrap().as_os_str().to_string_lossy().into_owned(),
            };
            out.push((shard, p));
        }
    }
    out
}

/// clang's parse of the headers, in this process: the scan's lines
fn scan(args: &[String]) -> Result<String, String> {
    let a: Vec<CString> = std::iter::once("clang").chain(args.iter().map(String::as_str)).map(|s| CString::new(s).unwrap()).collect();
    let argv: Vec<*const c_char> = a.iter().map(|s| s.as_ptr()).collect();
    let mut err = std::ptr::null_mut();
    let p = unsafe { hk_boundary_scan(argv.as_ptr(), argv.len() as c_int, &mut err) };
    if p.is_null() {
        let e = unsafe { CStr::from_ptr(err) }.to_string_lossy().into_owned();
        unsafe { hk_free(err as *mut c_void) };
        return Err(e);
    }
    let s = unsafe { CStr::from_ptr(p) }.to_string_lossy().into_owned();
    unsafe { hk_free(p as *mut c_void) };
    Ok(s)
}

fn write_if_changed(p: &Path, text: &str) -> Result<(), String> {
    if std::fs::read_to_string(p).is_ok_and(|t| t == text) {
        return Ok(());
    }
    if let Some(d) = p.parent() {
        std::fs::create_dir_all(d).map_err(|e| format!("{}: {e}", d.display()))?;
    }
    let tmp = p.with_extension(format!("tmp{}", std::process::id()));
    std::fs::write(&tmp, text).map_err(|e| format!("{}: {e}", tmp.display()))?;
    std::fs::rename(&tmp, p).map_err(|e| format!("{}: {e}", p.display()))
}

pub const USAGE: &str = "tool boundary --compdb <compile_commands.json> --flags-of <source> --scan <dir>... --shards <name,...> --out-dir <dir> [--labels <labels.txt>] [--vtables <vtables.txt>] [--inventory <out.tsv>] [--depfile <out.d>] [--root <checkout>] [--stubs | --twin]";

/// `ounce tool boundary ...`: the headers are parsed a shard at a time (a translation unit each, as the bodies are
/// compiled), the bodies of shard <name> written to
/// <out-dir>/guest_calls_<name>.cpp (--twin: guest_calls_twin_<name>.cpp, a twin build's, docs/twin.md)
pub fn command(args: &[String], resource_dir: &Path) -> Result<(), String> {
    let (mut compdb, mut flags_of, mut scans, mut labels, mut out_dir, mut inv, mut depfile) = (None, None, Vec::new(), None, None, None, None);
    let mut vtables: Option<PathBuf> = None;
    let (mut stubs, mut twin) = (false, false);
    let (mut shards, mut root) = (Vec::<String>::new(), PathBuf::from("."));
    let mut it = args.iter();
    while let Some(a) = it.next() {
        let mut val = || it.next().map(PathBuf::from).ok_or_else(|| format!("{a} wants a value ({USAGE})"));
        match a.as_str() {
            "--compdb" => compdb = Some(val()?),
            "--flags-of" => flags_of = Some(val()?),
            "--scan" => scans.push(val()?),
            "--labels" => labels = Some(val()?),
            "--vtables" => vtables = Some(val()?),
            "--out-dir" => out_dir = Some(val()?),
            "--shards" => shards = val()?.to_string_lossy().split(',').filter(|s| !s.is_empty()).map(String::from).collect(),
            "--inventory" => inv = Some(val()?),
            "--depfile" => depfile = Some(val()?),
            "--root" => root = val()?,
            "--stubs" => stubs = true,
            "--twin" => twin = true,
            _ => return Err(format!("boundary: what is {a}? ({USAGE})")),
        }
    }
    let (Some(compdb), Some(flags_of), Some(out_dir)) = (compdb, flags_of, out_dir) else { return Err(USAGE.into()) };
    // (a twin build's files beside the normal build's: docs/twin.md)
    let prefix = if twin { "guest_calls_twin_" } else { "guest_calls_" };
    let root = canonical(&root).map_err(|e| format!("{}: {e}", root.display()))?;
    let flags = compile_args(&compdb, &flags_of)?;
    let headers = annotated_headers(&scans);
    if let Some((s, h)) = headers.iter().find(|(s, _)| !shards.contains(s)) {
        return Err(format!("boundary: {} declares a GUEST_CALL or a patch in {s}, which is no shard of the build's (--shards {}): add it to the build's list", shown(h, &root), shards.join(",")));
    }
    let mut decls: Vec<Decl> = Vec::new();
    let mut deps_read: Vec<String> = Vec::new();
    for shard in &shards {
        let unit = out_dir.join(format!("{prefix}{shard}.scan.cpp"));
        let deps = out_dir.join(format!("{prefix}{shard}.scan.d"));
        let mut text = String::new();
        for (_, h) in headers.iter().filter(|(s, _)| s == shard) {
            let _ = writeln!(text, "#include \"{}\"", canonical(h).unwrap_or(h.clone()).display());
        }
        write_if_changed(&unit, &text)?;
        let mut a: Vec<String> = vec!["-fsyntax-only".into(), "-xc++".into(), "-Wno-everything".into(), "-resource-dir".into(), resource_dir.display().to_string()];
        a.extend(flags.iter().cloned());
        a.extend(["-MD".into(), "-MF".into(), deps.display().to_string(), "-MT".into(), "x".into()]);
        a.push(unit.display().to_string());
        let lines = scan(&a).map_err(|e| format!("boundary: the shard {shard}: {e}"))?;
        let mut ds = parse_scan(&lines, &root).map_err(|e| format!("boundary:\n  {e}"))?;
        // (a shard's own headers' declarations: a header of another folder it includes is that folder's)
        let own: Vec<PathBuf> = headers.iter().filter(|(s, _)| s == shard).map(|(_, h)| canonical(h).unwrap_or(h.clone())).collect();
        ds.retain(|d| {
            let f = if d.file.is_absolute() { d.file.clone() } else { root.join(&d.file) };
            own.contains(&canonical(&f).unwrap_or(f))
        });
        // (each shard's bodies in its own file: one function's body once)
        if let Some(d) = ds.iter().find(|d| decls.iter().any(|o| o.symbol == d.symbol && o.signature() == d.signature())) {
            return Err(format!("boundary: {} ({}) is declared in two shards", d.symbol, d.at));
        }
        decls.extend(ds.into_iter().map(|d| Decl { shard: shard.clone(), ..d }));
        let t = std::fs::read_to_string(&deps).unwrap_or_default();
        deps_read.extend(crate::host::make_words(&t).into_iter().skip(1));
    }
    let table = labels.as_deref().map(labels::read).transpose()?;
    let vtable_table = vtables.as_deref().map(labels::read).transpose()?;
    let all = resolve(decls, table.as_deref(), vtable_table.as_deref()).map_err(|e| format!("boundary:\n  {e}"))?;
    // (written every run: an output older than a header it read would be run again each build)
    let mut first = None;
    for shard in &shards {
        let mine: Vec<Decl> = all.iter().filter(|d| &d.shard == shard).cloned().collect();
        let p = out_dir.join(format!("{prefix}{shard}.cpp"));
        std::fs::write(&p, cpp(&mine, stubs, twin)).map_err(|e| format!("{}: {e}", p.display()))?;
        first.get_or_insert(p);
    }
    // (the inventory too: an output of the step, which ounce build copies where the lift reads it, tables.rs)
    if let Some(p) = &inv {
        std::fs::write(p, inventory(&all)).map_err(|e| format!("{}: {e}", p.display()))?;
    }
    if let (Some(d), Some(first)) = (&depfile, &first) {
        // (the headers the parses read; the folders scanned (a header added to one), the labels and this program)
        fn dirs(d: &Path, out: &mut Vec<PathBuf>) {
            out.push(d.to_path_buf());
            if let Ok(rd) = std::fs::read_dir(d) {
                for e in rd.flatten() {
                    if e.path().is_dir() {
                        dirs(&e.path(), out);
                    }
                }
            }
        }
        let mut files: Vec<String> = deps_read.iter().filter(|f| !f.ends_with(".scan.cpp")).map(|f| f.replace(' ', "\\ ")).collect();
        let mut extra: Vec<PathBuf> = Vec::new();
        for s in &scans {
            dirs(s, &mut extra);
        }
        extra.extend(labels.iter().cloned());
        extra.extend(vtables.iter().cloned());
        extra.extend(std::env::current_exe().ok());
        files.extend(extra.iter().map(|e| e.display().to_string().replace(' ', "\\ ")));
        files.sort();
        files.dedup();
        std::fs::write(d, format!("{}: {}\n", first.display(), files.join(" \\\n  "))).map_err(|e| format!("{}: {e}", d.display()))?;
    }
    println!("boundary: {} declarations in {} headers, {} shards", all.len(), headers.len(), shards.len());
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_command_lines_words() {
        assert_eq!(shell_words("clang++ -I'a b' \"-DX=\\\"y\\\"\" -c f.cpp"), ["clang++", "-Ia b", "-DX=\"y\"", "-c", "f.cpp"]);
        assert_eq!(windows_words(r#"clang++ "-I..\a b" "-DX=\"y\"" "C:\d\\" -c ..\f.cpp"#), ["clang++", r"-I..\a b", "-DX=\"y\"", r"C:\d\", "-c", r"..\f.cpp"]);
    }
}

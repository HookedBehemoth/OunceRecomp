//! The link's stamp: a build whose link would read the same files with the same arguments, after which the executable
//! and the image the last build installed are still there as installed (and the link's reports beside), skips the
//! link, the labels and the installs: `ounce build` with nothing changed is then the checks of the steps before it.
//!
//! The key: this program (lld runs in it: its executable's Ident), every argument, and each file an argument names
//! (an object, a library, the order file: its Ident) but what the link writes (`-o`, the reports), and the files the
//! build reads after the link (the labels). The stamp then holds the Idents of the files installed and of the reports.

use ounce_lift::input::Ident;
use sha1::{Digest, Sha1};
use std::path::{Path, PathBuf};

const HEAD: &str = "ounce link stamp 1";

/// the options whose value is a file the link writes
const WRITES: &[&str] = &["--print-gc-sections=", "--why-extract=", "-Map=", "--Map=", "/OUT:", "/MAP:"];

fn ident_text(i: Option<Ident>) -> String {
    i.map_or("-".into(), |i| format!("{} {} {} {} {}", i.len, i.mtime_ns, i.ctime_ns, i.ino, i.dev))
}

/// The key of a link of `args`, followed by `also` (files the build reads after it)
pub fn key(args: &[String], also: &[PathBuf]) -> String {
    let mut h = Sha1::new();
    h.update(HEAD.as_bytes());
    let exe = crate::liftstamp::process_files().into_iter().next();
    h.update(ident_text(exe.as_deref().and_then(Ident::of)).as_bytes());
    let mut after_o = false;
    for a in args {
        h.update((a.len() as u64).to_le_bytes());
        h.update(a.as_bytes());
        let input = !after_o && !WRITES.iter().any(|w| a.starts_with(w));
        after_o = a == "-o";
        let named = a.split_once('=').map_or(a.as_str(), |(_, v)| v);
        if input && !named.is_empty() {
            let p = Path::new(named);
            if p.is_absolute() || p.exists() {
                h.update(ident_text(Ident::of(p)).as_bytes());
            }
        }
    }
    for p in also {
        h.update(p.to_string_lossy().as_bytes());
        h.update(ident_text(Ident::of(p)).as_bytes());
    }
    h.finalize().iter().map(|b| format!("{b:02x}")).collect()
}

/// Whether the last build's link was of `key` and the files it made (`made`: installed, the reports) are as it left
/// them (each there, its Ident the same and telling)
pub fn current(stamp: &Path, key: &str, made: &[PathBuf]) -> bool {
    let Ok(text) = std::fs::read_to_string(stamp) else { return false };
    let mut lines = text.lines();
    if lines.next() != Some(HEAD) || lines.next() != Some(key) {
        return false;
    }
    let want: Vec<String> = made.iter().map(|p| format!("{}\t{}", ident_text(Ident::of(p).filter(|i| i.telling())), p.display())).collect();
    let have: Vec<&str> = lines.collect();
    want.len() == have.len() && want.iter().zip(&have).all(|(w, h)| w == h && !w.starts_with('-'))
}

/// Writes the stamp of a link of `key` whose files are made (installed)
pub fn write(stamp: &Path, key: &str, made: &[PathBuf]) -> Result<(), String> {
    let mut s = format!("{HEAD}\n{key}\n");
    for p in made {
        s.push_str(&format!("{}\t{}\n", ident_text(Ident::of(p)), p.display()));
    }
    let tmp = stamp.with_extension("stamp.tmp");
    std::fs::write(&tmp, s).and_then(|_| std::fs::rename(&tmp, stamp)).map_err(|e| format!("{}: {e}", stamp.display()))
}

// (elsewhere no Ident is telling: every build links)
#[cfg(all(test, unix))]
mod tests {
    use super::*;

    /// Each input changed makes the next build link: an argument, an object or library an argument names (changed,
    /// replaced, removed), a file read after the link; and each file made changed or gone. A report or the output the
    /// link writes is no input
    #[test]
    fn each_input_changed_links_again() {
        let d = std::env::temp_dir().join(format!("ounce-linkstamp-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        let (obj, lib, labels, exe, report) = (d.join("a.o"), d.join("libx.a"), d.join("labels.txt"), d.join("game"), d.join("link-gc.txt"));
        for p in [&obj, &lib, &labels, &exe, &report] {
            std::fs::write(p, b"x").unwrap();
        }
        let s = |p: &Path| p.to_string_lossy().into_owned();
        let args = vec!["-o".to_string(), s(&d.join("game.new")), s(&obj), s(&lib), format!("--print-gc-sections={}", s(&report)), "--gc-sections".into()];
        let also = vec![labels.clone()];
        let made = vec![exe.clone(), report.clone()];
        let stamp = d.join("link.stamp");
        let k = key(&args, &also);
        assert!(!current(&stamp, &k, &made), "no stamp");
        write(&stamp, &k, &made).unwrap();
        assert!(current(&stamp, &key(&args, &also), &made), "nothing changed");
        // (the output and a report written again: no input)
        std::fs::write(d.join("game.new"), b"new").unwrap();
        assert_eq!(key(&args, &also), k);
        let rewrite = |p: &Path, data: &[u8]| {
            let tmp = p.with_extension("tmp");
            std::fs::write(&tmp, data).unwrap();
            std::fs::rename(&tmp, p).unwrap();
        };
        for p in [&obj, &lib, &labels] {
            let was = std::fs::read(p).unwrap();
            rewrite(p, b"y");
            assert_ne!(key(&args, &also), k, "{} changed", p.display());
            std::fs::remove_file(p).unwrap();
            assert_ne!(key(&args, &also), k, "{} gone", p.display());
            std::fs::write(p, &was).unwrap();
        }
        let k = key(&args, &also);
        write(&stamp, &k, &made).unwrap();
        let mut other = args.clone();
        other.push("--icf=all".into());
        assert!(!current(&stamp, &key(&other, &also), &made), "an argument more");
        for p in &made {
            rewrite(p, b"z");
            assert!(!current(&stamp, &k, &made), "{} changed", p.display());
            write(&stamp, &k, &made).unwrap();
            std::fs::remove_file(p).unwrap();
            assert!(!current(&stamp, &k, &made), "{} gone", p.display());
            std::fs::write(p, b"x").unwrap();
            write(&stamp, &k, &made).unwrap();
        }
        assert!(current(&stamp, &k, &made));
        let _ = std::fs::remove_dir_all(&d);
    }
}

//! The files the lift reads, each read through here: `ounce build` keys the whole lift on them (their paths, and what
//! each held when it was read) and reuses the last lift's objects while none changed (ounce/builder/src/liftstamp.rs).
//! A read of the lift's that does not come through here is an input that key misses, and a change to it a stale
//! build that looks fine: `every_read_comes_through_here` below holds the crate's sources to it.

use std::path::{Path, PathBuf};
use std::sync::Mutex;

/// What says a file is still the one read, without reading it: its size, its times (the change time, ctime, moves
/// with every write and cannot be set back) and its inode. Off Unix only the size and the modification time: a
/// caller then compares the contents
#[derive(Clone, Copy, PartialEq, Eq, Debug, Default)]
pub struct Ident {
    pub len: u64,
    pub mtime_ns: i128,
    pub ctime_ns: i128,
    pub ino: u64,
    pub dev: u64,
}

impl Ident {
    /// the file's, None when there is none (or it is no file)
    pub fn of(p: &Path) -> Option<Ident> {
        let m = std::fs::metadata(p).ok().filter(|m| m.is_file())?;
        #[cfg(unix)]
        {
            use std::os::unix::fs::MetadataExt;
            let ns = |s: i64, n: i64| s as i128 * 1_000_000_000 + n as i128;
            Some(Ident { len: m.len(), mtime_ns: ns(m.mtime(), m.mtime_nsec()), ctime_ns: ns(m.ctime(), m.ctime_nsec()), ino: m.ino(), dev: m.dev() })
        }
        #[cfg(not(unix))]
        {
            let mtime_ns = m.modified().ok().and_then(|t| t.duration_since(std::time::UNIX_EPOCH).ok()).map_or(0, |d| d.as_nanos() as i128);
            Some(Ident { len: m.len(), mtime_ns, ..Ident::default() })
        }
    }

    /// whether it says enough that an equal one is the same contents (Unix: the change time and the inode)
    pub fn telling(&self) -> bool {
        cfg!(unix) && self.ino != 0
    }
}

/// the reads while a recording is on: (path, the file's Ident just before it was read; None: there was no file)
static RECORD: Mutex<Option<Vec<(PathBuf, Option<Ident>)>>> = Mutex::new(None);

/// Starts recording the reads (a recording going on starts again)
pub fn record() {
    *RECORD.lock().unwrap() = Some(Vec::new());
}

/// Ends the recording: every file read since `record`, once each, in the order of the first read (with the Ident of
/// that first read)
pub fn take() -> Vec<(PathBuf, Option<Ident>)> {
    let all = RECORD.lock().unwrap().take().unwrap_or_default();
    let mut seen = std::collections::HashSet::new();
    all.into_iter().filter(|(p, _)| seen.insert(p.clone())).collect()
}

fn note(p: &Path) {
    if let Some(r) = RECORD.lock().unwrap().as_mut() {
        r.push((p.to_path_buf(), Ident::of(p)));
    }
}

/// std::fs::read, recorded (a file that is not there too: making it changes the input)
pub fn read(p: &Path) -> std::io::Result<Vec<u8>> {
    note(p);
    std::fs::read(p)
}

/// std::fs::read_to_string, recorded
pub fn read_to_string(p: &Path) -> std::io::Result<String> {
    note(p);
    std::fs::read_to_string(p)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn repo() -> PathBuf {
        Path::new(env!("CARGO_MANIFEST_DIR")).join("../..")
    }

    /// the crate's sources without their test modules (`#[cfg(test)] mod ... { ... }`)
    fn without_tests(text: &str) -> String {
        let mut out = String::new();
        let mut rest = text;
        while let Some(k) = rest.find("#[cfg(test)]") {
            out.push_str(&rest[..k]);
            let after = &rest[k..];
            let Some(open) = after.find('{') else { return out };
            // (an attribute on one item: up to the brace that closes the item's first one)
            let mut depth = 0usize;
            let mut end = after.len();
            for (i, c) in after[open..].char_indices() {
                match c {
                    '{' => depth += 1,
                    '}' => {
                        depth -= 1;
                        if depth == 0 {
                            end = open + i + 1;
                            break;
                        }
                    }
                    _ => {}
                }
            }
            rest = &after[end..];
        }
        out.push_str(rest);
        out
    }

    /// Every file read of the lift's code comes through read and read_to_string: none of std's readers elsewhere in the
    /// crate, but in the command-line tools (main.rs, tools.rs: not the lift's) and the pipeline's own /proc/self usage
    #[test]
    fn every_read_comes_through_here() {
        let src = repo().join("ounce/lift/src");
        let mut files = Vec::new();
        let mut dirs = vec![src.clone()];
        while let Some(d) = dirs.pop() {
            for e in std::fs::read_dir(&d).unwrap().flatten() {
                let p = e.path();
                if p.is_dir() {
                    dirs.push(p);
                } else if p.extension().is_some_and(|x| x == "rs") {
                    files.push(p);
                }
            }
        }
        assert!(files.len() > 20, "{files:?}");
        let readers = ["std::fs::read", " fs::read", "(fs::read", "use std::fs", "File::open(", "OpenOptions::new(", "memmap", "fs::metadata("];
        let mut bad = Vec::new();
        for f in &files {
            let rel = f.strip_prefix(&src).unwrap().to_string_lossy().replace('\\', "/");
            if ["input.rs", "main.rs", "tools.rs"].contains(&rel.as_str()) {
                continue;
            }
            let text = without_tests(&std::fs::read_to_string(f).unwrap());
            for (n, line) in text.lines().enumerate() {
                let code = line.split("//").next().unwrap();
                for r in readers {
                    // (the pipeline's own usage: /proc/self/stat and status)
                    if code.contains(r) && !code.contains("\"/proc/self/") {
                        bad.push(format!("{rel}:{}: {}", n + 1, line.trim()));
                    }
                }
            }
        }
        assert!(bad.is_empty(), "reads the lift's key does not see (read through crate::input):\n{}", bad.join("\n"));
    }

    /// The lift's inputs of the game's own description are recorded: game.toml, the runtime's source list, every source,
    /// the image header, the boundary's inventory, the Horizon facts, the hot list, the labels, and the exefs's files
    /// (those that are not there too)
    #[test]
    fn the_game_inputs_are_recorded() {
        let root = repo();
        let exefs = std::env::temp_dir().join(format!("ounce-input-exefs-{}", std::process::id()));
        std::fs::create_dir_all(&exefs).unwrap();
        std::fs::write(exefs.join("main"), b"NSO0").unwrap();
        std::fs::write(exefs.join("main.npdm"), b"META").unwrap();
        record();
        let game = crate::game::Game::load(&root.join("games/oot")).unwrap();
        crate::session::host_texts(&root, &game).unwrap();
        crate::patch::Horizon::load(&root).unwrap();
        game.hot_list().unwrap();
        game.labels().unwrap();
        crate::exefs::Exefs::read_dir(&exefs).unwrap();
        let got = take();
        let has = |p: &Path| got.iter().any(|(q, _)| q == p);
        let mut want = vec![root.join("games/oot/game.toml"), root.join("runtime/sources.txt"), root.join("ounce/lift/data/horizon.toml")];
        want.extend(game.sources(&root).unwrap());
        want.extend(game.image_symbols.iter().chain(&game.boundary).cloned());
        want.extend([game.hot.clone(), game.labels.clone(), exefs.join("main"), exefs.join("main.npdm")]);
        want.extend(crate::nso::MODULE_ORDER.iter().map(|m| exefs.join(m)));
        for w in &want {
            assert!(has(w), "{} is not recorded: {:?}", w.display(), got.iter().map(|g| &g.0).collect::<Vec<_>>());
        }
        assert!(got.iter().any(|(p, i)| p == &exefs.join("main") && i.is_some_and(|i| i.len == 4)));
        assert!(got.iter().any(|(p, i)| p.ends_with("subsdk9") && i.is_none()), "a module that is not there is recorded as missing");
        assert!(take().is_empty(), "the recording ended");
        let _ = std::fs::remove_dir_all(&exefs);
    }
}

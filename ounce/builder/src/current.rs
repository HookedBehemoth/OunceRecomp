//! Whether a checkout's build is current, without a build: `ounce check` then needs not wait for the whole machine, which
//! `ounce build` takes also when there is nothing to do.
//!
//! A build that succeeded leaves a stamp (`work/<game>/build.current`): the commit, each file that differs from it with
//! its contents' hash, the files that are not git's, this ounce, and the executable that it installed. Any of them
//! changed, or no stamp: not current, and the build looks for itself.

use crate::statecmp::git;
use ounce_core::games::Game;
use ounce_core::layout::Layout;
use std::fmt::Write as _;
use std::path::{Path, PathBuf};

fn stamp_path(layout: &Layout) -> PathBuf {
    layout.work().join("build.current")
}

/// FNV-1a, 64 bit
fn hash(bytes: &[u8]) -> u64 {
    bytes.iter().fold(0xcbf2_9ce4_8422_2325, |h, &b| (h ^ u64::from(b)).wrapping_mul(0x100_0000_01b3))
}

/// A file's size and time, which a build that writes it changes
fn file_state(path: &Path) -> Option<String> {
    let m = std::fs::metadata(path).ok()?;
    let t = m.modified().ok()?.duration_since(std::time::UNIX_EPOCH).ok()?;
    Some(format!("{} {}", m.len(), t.as_nanos()))
}

/// What the build reads: the commit, what differs from it, and this ounce; None where git does not say
pub fn sources(root: &Path) -> Option<String> {
    let mut s = format!("commit {}\n", git(root, &["rev-parse", "HEAD"]).ok()?);
    // (each entry: two letters, a space, the path)
    for entry in git(root, &["-c", "core.quotepath=off", "status", "--porcelain=v1", "--no-renames", "--untracked-files=all", "-z"]).ok()?.split('\0') {
        // (git's own trim of the output may have taken the first entry's first space)
        let Some((state, path)) = entry.trim_start().split_once(' ') else { continue };
        let contents = std::fs::read(root.join(path.trim_start())).map_or(0, |b| hash(&b));
        let _ = writeln!(s, "{state} {} {contents:016x}", path.trim_start());
    }
    let _ = writeln!(s, "ounce {}", file_state(&std::env::current_exe().ok()?)?);
    Some(s)
}

fn stamp(layout: &Layout, game: &Game, sources: &str) -> Option<String> {
    Some(format!("{sources}executable {}\n", file_state(&layout.game_dir().join(&game.exe))?))
}

/// After a build of `sources`, taken before it began: a file changed meanwhile is a change
pub fn mark(layout: &Layout, game: &Game, sources: Option<&str>) {
    let path = stamp_path(layout);
    match sources.and_then(|s| stamp(layout, game, s)) {
        Some(s) => drop(std::fs::write(&path, s)),
        None => drop(std::fs::remove_file(&path)),
    }
}

pub fn is_current(layout: &Layout, game: &Game) -> bool {
    let Some(now) = sources(&layout.root).and_then(|s| stamp(layout, game, &s)) else { return false };
    std::fs::read_to_string(stamp_path(layout)).is_ok_and(|s| s == now)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_sources_follow_the_commit_and_the_files() {
        let dir = std::env::temp_dir().join(format!("ounce-current-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let run = |a: &[&str]| git(&dir, a).unwrap();
        run(&["init", "-q"]);
        std::fs::write(dir.join("a"), "1").unwrap();
        run(&["add", "a"]);
        run(&["-c", "user.name=t", "-c", "user.email=t@t", "-c", "commit.gpgsign=false", "commit", "-qm", "a"]);
        let clean = sources(&dir).unwrap();
        assert_eq!(sources(&dir).unwrap(), clean);
        std::fs::write(dir.join("a"), "2").unwrap();
        let changed = sources(&dir).unwrap();
        assert_ne!(changed, clean);
        std::fs::write(dir.join("a"), "3").unwrap();
        assert_ne!(sources(&dir).unwrap(), changed);
        std::fs::write(dir.join("a"), "1").unwrap();
        assert_eq!(sources(&dir).unwrap(), clean);
        std::fs::write(dir.join("new"), "1").unwrap();
        assert_ne!(sources(&dir).unwrap(), clean);
        std::fs::remove_dir_all(&dir).unwrap();
    }
}

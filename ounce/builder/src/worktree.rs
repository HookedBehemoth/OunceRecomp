//! `ounce worktree <name> [--base <commit>]` and `ounce worktree --remove <name>` (docs/agents.md, "Worktrees and
//! landing"): a worktree to work in, set up as its first build and the checks need it, and its end once it has landed.

use crate::fail;
use crate::statecmp::{git, main_checkout};
use std::path::Path;
use std::process::Command;

/// The main checkout's work/ folders every worktree reads: tools/re's export, Python and Ghidra
const SHARED: [&str; 3] = ["re", "venv", "ghidra"];

pub fn command(args: &[String]) {
    let here = ounce_core::games::root().unwrap_or_else(|e| fail(e));
    let main = main_checkout(&here);
    let usage = "worktree <name> [--base <commit>] | worktree --remove <name>";
    match args.iter().map(String::as_str).collect::<Vec<_>>()[..] {
        ["--remove", name] => remove(&main, valid(name)),
        [name] => add(&main, valid(name), None),
        [name, "--base", base] => add(&main, valid(name), Some(base)),
        _ => fail(usage),
    }
}

fn valid(name: &str) -> &str {
    if name.is_empty() || !name.chars().all(|c| c.is_ascii_alphanumeric() || c == '_' || c == '-') || name.starts_with('-') {
        fail(format!("worktree: a name of letters, digits, _ and -, not {name:?}"));
    }
    name
}

/// The main checkout's branch: what worktrees start from and land on
fn trunk(main: &Path) -> String {
    git(main, &["symbolic-ref", "--short", "HEAD"]).unwrap_or_else(|_| fail(format!("worktree: {} is on no branch", main.display())))
}

fn add(main: &Path, name: &str, base: Option<&str>) {
    let dir = main.join("work/wt").join(name);
    let base = base.map_or_else(|| trunk(main), str::to_string);
    git(main, &["worktree", "add", "-b", &format!("wt/{name}"), &dir.to_string_lossy(), &base]).unwrap_or_else(|e| fail(format!("worktree: {e}")));
    std::fs::create_dir_all(dir.join("work")).unwrap_or_else(|e| fail(e));
    for d in SHARED {
        let (from, to) = (main.join("work").join(d), dir.join("work").join(d));
        if from.exists() && !to.exists() {
            #[cfg(unix)]
            std::os::unix::fs::symlink(&from, &to).unwrap_or_else(|e| fail(format!("{}: {e}", to.display())));
        }
    }
    let step = |what: &str, c: &mut Command| {
        println!("worktree: {what}");
        let o = c.current_dir(&dir).output().unwrap_or_else(|e| fail(format!("worktree: {what}: {e}")));
        if !o.status.success() {
            fail(format!("worktree: {what} failed (the worktree is kept):\n{}{}", String::from_utf8_lossy(&o.stdout), String::from_utf8_lossy(&o.stderr)));
        }
    };
    step("its ounce", Command::new("cargo").args(["build", "--release", "--quiet", "-p", "ounce", "--manifest-path", "ounce/Cargo.toml"]));
    step("libs' unit tests", &mut zoo_setup(&dir));
    println!("{} (branch wt/{name}, from {base})", dir.display());
}

/// `meson setup build/zoo` in the checkout at root, with the SDL the builder links, as the system's may have no headers, and
/// its FFmpeg for the video decoders' test
pub fn zoo_setup(root: &Path) -> Command {
    let mut c = Command::new("meson");
    c.current_dir(root).args(["setup", "build/zoo", "--native-file", "libs/src/vk/meson/clang.ini"]);
    // (the reference checkout of an older commit may not know the option)
    let options = std::fs::read_to_string(root.join("meson.options")).unwrap_or_default();
    if options.contains("'sdl_headers'") {
        c.arg(format!("-Dsdl_headers={}", sdl(root).display()));
    }
    #[cfg(not(windows))]
    if options.contains("'ffmpeg_headers'") {
        let cache = crate::config().cache_dir();
        let jobs = std::thread::available_parallelism().map_or(1, |n| n.get());
        c.arg(format!("-Dffmpeg_headers={}", crate::ffmpeg::find(root, &cache, jobs, &crate::sysroot::find(root, &cache)).display()));
    }
    c
}
#[cfg(not(windows))]
fn sdl(root: &Path) -> std::path::PathBuf {
    let cache = crate::config().cache_dir();
    let jobs = std::thread::available_parallelism().map_or(1, |n| n.get());
    crate::sdl::find(root, &cache, jobs, &crate::sysroot::find(root, &cache))
}
#[cfg(windows)]
fn sdl(_root: &Path) -> std::path::PathBuf {
    crate::windows::sdl(&crate::config().cache_dir())
}

/// Why a worktree is not to be deleted: changes not committed, or commits that `trunk` has neither as they are nor as
/// the same patch
fn unlanded(main: &Path, dir: &Path, branch: &str, trunk: &str) -> Option<String> {
    let changed = git(dir, &["status", "--porcelain"]).unwrap_or_else(|e| fail(format!("worktree: {e}")));
    if !changed.is_empty() {
        return Some(format!("it has changes that are not committed:\n{changed}"));
    }
    let left = git(main, &["cherry", "-v", trunk, branch]).unwrap_or_else(|e| fail(format!("worktree: {e}")));
    let left: Vec<&str> = left.lines().filter(|l| l.starts_with('+')).collect();
    (!left.is_empty()).then(|| format!("{} commit(s) are not on {trunk}:\n{}", left.len(), left.join("\n")))
}

fn remove(main: &Path, name: &str) {
    let (dir, branch) = (main.join("work/wt").join(name), format!("wt/{name}"));
    if !dir.is_dir() {
        fail(format!("worktree: no {}", dir.display()));
    }
    if let Some(why) = unlanded(main, &dir, &branch, &trunk(main)) {
        fail(format!("worktree: {name} is kept: {why}"));
    }
    git(main, &["worktree", "remove", &dir.to_string_lossy()]).unwrap_or_else(|e| fail(format!("worktree: {e}")));
    let tip = git(main, &["rev-parse", "--short", &branch]).unwrap_or_default();
    git(main, &["branch", "-D", &branch]).unwrap_or_else(|e| fail(format!("worktree: {e}")));
    println!("removed {} and {branch} (was {tip})", dir.display());
}

#[cfg(test)]
mod tests {
    use super::*;

    /// a worktree with a change, then with a commit of its own, is kept; one whose commit landed as another is not
    #[test]
    fn only_landed_work_is_removed() {
        let main = std::env::temp_dir().join(format!("ounce-worktree-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&main);
        std::fs::create_dir_all(&main).unwrap();
        let g = |d: &Path, a: &[&str]| git(d, &[&["-c", "user.name=t", "-c", "user.email=t@t", "-c", "commit.gpgsign=false"], a].concat()).unwrap();
        g(&main, &["init", "-q", "-b", "trunk"]);
        std::fs::write(main.join(".gitignore"), "work/\n").unwrap();
        g(&main, &["add", "."]);
        g(&main, &["commit", "-qm", "first"]);
        let dir = main.join("work/wt/a");
        g(&main, &["worktree", "add", "-q", "-b", "wt/a", &dir.to_string_lossy(), "trunk"]);
        assert_eq!(unlanded(&main, &dir, "wt/a", "trunk"), None);
        std::fs::write(dir.join("f"), "x\n").unwrap();
        assert!(unlanded(&main, &dir, "wt/a", "trunk").unwrap().contains("not committed"));
        g(&dir, &["add", "f"]);
        g(&dir, &["commit", "-qm", "second"]);
        assert!(unlanded(&main, &dir, "wt/a", "trunk").unwrap().contains("second"));
        std::fs::write(main.join("other"), "y\n").unwrap();
        g(&main, &["add", "other"]);
        g(&main, &["commit", "-qm", "between"]);
        g(&main, &["cherry-pick", "wt/a"]);
        assert_eq!(unlanded(&main, &dir, "wt/a", "trunk"), None);
        std::fs::remove_dir_all(&main).unwrap();
    }
}

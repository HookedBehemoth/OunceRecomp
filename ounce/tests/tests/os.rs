//! libs/src/host and the threads' host code (the file system's link rules), compiled from the source as it is around authored inputs.

use ounce_tests::*;
use std::path::PathBuf;

/// writes text as name into t and compiles it: flags, the source, then tail (more sources, libraries)
fn build(t: &Tmp, compiler: &str, name: &str, text: &str, flags: &[&str], tail: &[&str]) -> PathBuf {
    let src = t.write(name, text);
    let mut args: Vec<String> = flags.iter().map(|s| s.to_string()).collect();
    args.push(src.display().to_string());
    args.extend(tail.iter().map(|s| s.to_string()));
    compile(compiler, &args, &t.join("fixture"))
}

/// work/renderer's archive `target`, up to date
fn archive(target: &str) -> String {
    let build = path("work/renderer");
    if build.join("build.ninja").exists() {
        run(std::process::Command::new("ninja").args(["-C", build.to_str().unwrap(), target]));
    }
    let lib = build.join(target);
    assert!(lib.exists(), "{}: build work/renderer first", lib.display());
    lib.display().to_string()
}

fn libhost() -> &'static str {
    static LIB: std::sync::OnceLock<String> = std::sync::OnceLock::new();
    LIB.get_or_init(|| archive("libs/src/host/libhost.a"))
}

/// The game's file system stays inside its mounts and never works through links (nn_fs.c guest_path_ok and
/// delete_tree, mods.c's RomFS walk, over host's file functions): guest paths with ".." or "." parts are refused;
/// deleting a save folder removes a link inside it, not what it points to; the mod index leaves out links to folders
/// (two links back up made the walk endless), lists file links, and indexes nothing through a romfs folder that is a
/// link; os_path_kind marks a link as one.
#[test]
fn fs_links() {
    let fs = read("runtime/nn_fs.c");
    let mods = read("runtime/mods.c");
    let pieces = [
        block(&fs, "static int guest_path_ok(const char *rest) {"),
        block(&fs, "static void delete_tree(const char *dir) {"),
        block(&mods, "static int index_romfs(const char *host_dir, const char *rel, int depth) {"),
    ]
    .join("\n");
    let t = Tmp::new("fs-links");
    let tail = [
        libhost().to_string(),
        "-lstdc++".to_string(), "-lpthread".to_string(), "-ldl".to_string(),
    ];
    let refs: Vec<&str> = tail.iter().map(|s| s.as_str()).collect();
    let exe = build(&t, &cc(), "fixture.c", &fixture("fs_links_test.c").replace("@PIECES@", &pieces),
                    &["-std=gnu11", &inc("libs/include/host"), "-Wno-unused-function"],
                    &refs);
    let work = t.join("work");
    std::fs::create_dir(&work).unwrap();
    run(clean(&exe).arg(&work));
}

/// An input recording's copy of the saves (hos_main.c copy_saves): only the save folder's save/, temp/ and cache/, the
/// folders the game mounts, afresh. A window run's save folder is the data folder, which also holds the recordings: a
/// whole copy nested every recording inside itself until the paths were too long to replay.
#[test]
fn record_saves() {
    let main = read("runtime/hos_main.c");
    let pieces = [
        block(&main, "static int is_dir(const char *p) {"),
        block(&main, "static int copy_tree(const char *from, const char *to) {"),
        block(&main, "static void delete_tree(const char *p) {"),
        block(&main, "static int copy_saves(const char *from, const char *to) {"),
    ]
    .join("\n");
    assert!(main.contains("copy_saves(hos_user_dir, user)"), "hos_main.c: input.record no longer copies through copy_saves");
    let t = Tmp::new("record-saves");
    let tail = [
        libhost().to_string(),
        "-lstdc++".to_string(), "-lpthread".to_string(), "-ldl".to_string(),
    ];
    let refs: Vec<&str> = tail.iter().map(|s| s.as_str()).collect();
    let exe = build(&t, &cc(), "fixture.c", &fixture("record_saves_test.c").replace("@PIECES@", &pieces),
                    &["-std=gnu11", &inc("libs/include/host"), "-Wno-unused-function"],
                    &refs);
    let work = t.join("work");
    std::fs::create_dir(&work).unwrap();
    run(clean(&exe).arg(&work));
}

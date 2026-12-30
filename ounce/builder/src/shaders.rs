//! Shaders ahead of time as a build step: the shader pack from the romfs (ounce-shaders, the same on every PC), then
//! the game's own `--precompile` (the renderer translates every program of the pack and has the driver compile it,
//! into the game folder's shader caches, so the first boot finds them warm). `ounce tool shaders` makes a pack by hand.

use crate::fail;
use std::io::{BufRead, BufReader};
use std::path::Path;
use std::process::{Command, Stdio};
use std::time::Instant;

pub const HELP: &str = "shaders <romfs> --out <pack> [--game <dir>] [--all]
  shaders --precompile <game folder> [--exe <name>]";

/// The pack's name in a game folder, beside the executable (where the renderer looks)
pub const PACK: &str = "shaders.pack";

/// The romfs file of the game's zstd dictionaries (none: a path that is not there)
pub fn dictionaries(romfs: &Path, g: &ounce_lift::game::Game) -> std::path::PathBuf {
    romfs.join(g.assets.zstd_dictionaries.as_deref().unwrap_or("-"))
}

/// The kinds of archive and the files the game's patches make unreachable (game.toml's `[assets].shaders_left_out`)
pub fn left_out(g: &ounce_lift::game::Game) -> Result<Vec<ounce_shaders::LeftOut>, String> {
    g.assets
        .shaders_left_out
        .iter()
        .map(|m| ounce_shaders::LeftOut::parse(m).ok_or_else(|| format!("game {}: shaders_left_out: {m:?} is no kind of shader archive and no romfs path", g.name)))
        .collect()
}

/// Makes `out` from the romfs, and `<out>.origins` (each code's archive and file); `@@shaders pack <done> <of>` lines
/// with --progress
pub fn pack(romfs: &Path, g: &ounce_lift::game::Game, scope: ounce_shaders::Scope, out: &Path) -> Result<(), String> {
    let t = Instant::now();
    let last = std::sync::Mutex::new(Instant::now());
    let tick = |done: usize, of: usize| {
        if !crate::progress_on() {
            return;
        }
        let mut l = last.lock().unwrap();
        if done == of || l.elapsed().as_millis() >= 250 {
            *l = Instant::now();
            println!("@@shaders pack {done} {of}");
        }
    };
    let left_out = left_out(g)?;
    let (p, st) = ounce_shaders::make(romfs, &dictionaries(romfs, g), scope, &left_out, &tick)?;
    p.write(out)?;
    let origins = std::path::PathBuf::from(format!("{}.origins", out.display()));
    std::fs::write(&origins, p.origins_text()).map_err(|e| format!("{}: {e}", origins.display()))?;
    println!(
        "shaders: {} programs, {} stages, {} MB in {}: {} materials ({} resolved) reach {} of {} bfsha programs ({} shading models); {} programs of the other archives; {:.1} s",
        p.programs.len(),
        p.stages.len(),
        p.bytes() >> 20,
        out.display(),
        st.materials,
        st.resolved,
        st.bfsha_reached,
        st.bfsha_programs,
        st.models,
        st.other_programs,
        t.elapsed().as_secs_f64()
    );
    let by: Vec<String> = st.by_archive.iter().map(|(a, n)| format!("{} {n}", a.magic())).collect();
    for m in &st.unnamed {
        println!("shaders: {m}: no material names it, taken whole");
    }
    println!("shaders: programs by archive: {}", by.join(", "));
    if !left_out.is_empty() {
        let names: Vec<&str> = left_out.iter().map(|l| l.text()).collect();
        println!("shaders: left out ({}, unreachable with the game's patches): {} programs, {} codes", names.join(", "), st.left_out_programs, p.left_out.len());
    }
    println!("shaders: {} programs are for integer vertex attributes", st.integer_entries);
    for u in st.unread.iter().take(10) {
        println!("shaders: not read: {u}");
    }
    Ok(())
}

/// Runs the game in `folder` with `--precompile`: its renderer fills the folder's shader caches from the pack. Its
/// `@@shaders <done> <of>` lines are passed on with --progress; the rest of its output goes to the log.
pub fn precompile(folder: &Path, exe: &str) -> Result<(), String> {
    let t = Instant::now();
    let folder = &ounce_core::sys::canonical(folder).map_err(|e| format!("{}: {e}", folder.display()))?;
    let path = folder.join(exe);
    let mut c = Command::new(&path);
    // (no window and nothing of the game: the renderer alone; its log beside the game)
    let log_at = folder.join("ounce_precompile_log.txt");
    let log = std::fs::File::create(&log_at).map_err(|e| format!("{}: {e}", log_at.display()))?;
    c.arg("--precompile").current_dir(folder).stdout(Stdio::piped()).stderr(log);
    let mut child = c.spawn().map_err(|e| format!("{}: {e}", path.display()))?;
    let (mut summary, mut counts) = (String::from("no output"), String::new());
    for line in BufReader::new(child.stdout.take().unwrap()).lines().map_while(Result::ok) {
        if let Some(r) = line.strip_prefix("@@shaders ") {
            if crate::progress_on() {
                println!("{line}");
            }
            counts = match r.split(' ').collect::<Vec<_>>()[..] {
                [_, "0", ..] => "nothing: the caches hold the pack's programs".into(),
                [d, _, made, kept, failed] => format!("{d} programs: {made} translated, {kept} kept, {failed} failed"),
                _ => counts,
            };
        } else {
            summary = line;
        }
    }
    let st = child.wait().map_err(|e| e.to_string())?;
    if !st.success() {
        return Err(format!("the shaders' precompile failed ({st}): {summary}; its log is {}", log_at.display()));
    }
    println!("shaders: precompiled {counts} in {:.1} s (the log is {})", t.elapsed().as_secs_f64(), log_at.display());
    Ok(())
}

/// The build's step: the folder's pack made again when its inputs changed (`shaders.pack.key`), then the precompile.
/// A PC whose GPU the back end cannot start on (a build in a container) gets the pack alone, and `@@shaders skipped
/// <why>`: the game makes the programs while it plays, as after a driver update.
pub fn step(romfs: &Path, g: &ounce_lift::game::Game, folder: &Path) -> Result<(), String> {
    let (pack_at, key_at) = (folder.join(PACK), folder.join(format!("{PACK}.key")));
    let key = format!("{:016x}\n", ounce_shaders::inputs_key(romfs, ounce_shaders::Scope::Reached, &left_out(g)?));
    if pack_at.is_file() && std::fs::read_to_string(&key_at).ok().as_deref() == Some(key.as_str()) {
        println!("shaders: the pack in {} is current", pack_at.display());
    } else {
        pack(romfs, g, ounce_shaders::Scope::Reached, &pack_at)?;
        std::fs::write(&key_at, key).map_err(|e| format!("{}: {e}", key_at.display()))?;
    }
    if let Err(why) = crate::probe::device_ready() {
        println!("shaders: no precompile, the back end does not start on this PC ({why}): the game makes its programs while it plays");
        if crate::progress_on() {
            println!("@@shaders skipped {why}");
        }
        return Ok(());
    }
    precompile(folder, &g.exe)
}

/// Before a test's or a check's run of a developer's build in `folder`: the pack linked into it, one for all worktrees
/// (work/<game>/ of the main checkout; made again when its inputs changed), and the shader caches filled from it. A
/// worktree's caches held only what its own runs had drawn, so what a run had to translate, and with it its load and once
/// its pictures, followed the worktree's past. Once an executable: the game keeps what is current (a second)
pub fn dev(root: &Path, config: &ounce_core::config::Config, game: &str, folder: &Path) -> Result<(), String> {
    let g = ounce_lift::game::Game::load(&root.join("games").join(game))?;
    let romfs = config.dump(game)?.join("romfs");
    let shared = crate::statecmp::main_checkout(root).join("work").join(game);
    let (pack_at, key_at) = (shared.join(PACK), shared.join(format!("{PACK}.key")));
    let key = format!("{:016x}\n", ounce_shaders::inputs_key(&romfs, ounce_shaders::Scope::Reached, &left_out(&g)?));
    let exe = std::fs::metadata(folder.join(&g.exe)).and_then(|m| Ok((m.len(), m.modified()?))).map_err(|e| format!("{}: {e}", folder.join(&g.exe).display()))?;
    let made = exe.1.duration_since(std::time::UNIX_EPOCH).map_or(0, |d| d.as_nanos());
    let (done_at, done) = (folder.join("shaders.dev"), format!("pack {}executable {} {made}\n", key, exe.0));
    if pack_at.is_file() && folder.join(PACK).exists() && std::fs::read_to_string(&done_at).ok().as_deref() == Some(done.as_str()) {
        return Ok(());
    }
    if !pack_at.is_file() || std::fs::read_to_string(&key_at).ok().as_deref() != Some(key.as_str()) {
        // (under another name first: another worktree's run may be reading the old one)
        let new = shared.join(format!("{PACK}.{}", std::process::id()));
        std::fs::create_dir_all(&shared).map_err(|e| format!("{}: {e}", shared.display()))?;
        pack(&romfs, &g, ounce_shaders::Scope::Reached, &new)?;
        let origins = |p: &Path| std::path::PathBuf::from(format!("{}.origins", p.display()));
        std::fs::rename(origins(&new), origins(&pack_at)).and_then(|_| std::fs::rename(&new, &pack_at)).map_err(|e| format!("{}: {e}", pack_at.display()))?;
        std::fs::write(&key_at, &key).map_err(|e| format!("{}: {e}", key_at.display()))?;
    }
    let link = folder.join(PACK);
    let _ = std::fs::remove_file(&link);
    #[cfg(unix)]
    std::os::unix::fs::symlink(&pack_at, &link).map_err(|e| format!("{}: {e}", link.display()))?;
    #[cfg(not(unix))]
    std::fs::copy(&pack_at, &link).map(|_| ()).map_err(|e| format!("{}: {e}", link.display()))?;
    precompile(folder, &g.exe)?;
    std::fs::write(&done_at, done).map_err(|e| format!("{}: {e}", done_at.display()))
}

/// `ounce tool shaders ...`
pub fn command(args: &[String]) {
    let (mut romfs, mut out, mut game_dir, mut all, mut pre, mut exe) = (None, None, None::<String>, false, None, None);
    let mut it = args.iter();
    while let Some(a) = it.next() {
        let mut val = || it.next().cloned().unwrap_or_else(|| fail(format!("{a} wants a value")));
        match a.as_str() {
            "--out" => out = Some(val()),
            "--game" => game_dir = Some(val()),
            "--all" => all = true,
            "--precompile" => pre = Some(val()),
            "--exe" => exe = Some(val()),
            _ if romfs.is_none() && !a.starts_with('-') => romfs = Some(a.clone()),
            _ => fail(HELP),
        }
    }
    let root = ounce_core::games::root().unwrap_or_else(|e| fail(e));
    let game = |name: Option<String>| {
        let dir = name.map(std::path::PathBuf::from).unwrap_or_else(|| root.join("games/oot"));
        ounce_lift::game::Game::load(&dir).unwrap_or_else(|e| fail(e))
    };
    if let Some(folder) = pre {
        let exe = exe.unwrap_or_else(|| game(None).exe);
        return precompile(Path::new(&folder), &exe).unwrap_or_else(|e| fail(e));
    }
    let (Some(romfs), Some(out)) = (romfs, out) else { fail(HELP) };
    let g = game(game_dir);
    let romfs = Path::new(&romfs);
    let scope = if all { ounce_shaders::Scope::All } else { ounce_shaders::Scope::Reached };
    pack(romfs, &g, scope, Path::new(&out)).unwrap_or_else(|e| fail(e));
}

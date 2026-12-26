//! The tables made from libs' declarations, in the game's work folder and never committed (docs/boundary.md):
//!
//! - `work/<game>/boundary.tsv`, the boundary's inventory: the renderer build's `ounce tool boundary` step
//!   (libs/boundary/meson.build) writes it into its own folder each time it runs, and it is copied here when it changed. The
//!   lift reads it (game.toml `boundary`) without its last column (`declared`, file:line, for people and for the
//!   ports map's harvest), so a declaration that only moved lifts nothing again.
//! - `work/<game>/ports.tsv`, the ports map (lint/ports.rs): harvested from libs' sources and the
//!   inventory, rewritten when it changed. Its rows name a file, no line.
//!
//! `ounce build` makes both (the inventory in its Ninja run, then the map). A command that reads them without a build
//! (ounce lint, nvn, statecmp, coverage, regen; tools/re through `ounce tool tables <game>`) calls boundary() or
//! ports(), which do the same: Ninja runs the step only when a header it read changed, and the renderer's folder is
//! set up first when it has none. A tree from before the tables left git (an older commit's reference build: ounce
//! check, statecmp) commits games/<game>/boundary.tsv and its build writes it there: that one is copied instead.

use crate::fail;
use ounce_core::layout::Layout;
use sha1::{Digest, Sha1};
use std::path::{Path, PathBuf};
use std::process::Command;

/// the inventory in the renderer's build folder: the Ninja target of the step that writes it
pub const INVENTORY_TARGET: &str = "libs/boundary/boundary.tsv";
/// the same of a checkout, which may be an older commit's (ounce check, statecmp)
pub fn inventory_target(root: &Path) -> &'static str {
    if crate::commands::old_boundary(root) { "hrhost/boundary.tsv" } else { INVENTORY_TARGET }
}

/// The inventory a tree from before the tables left git commits, which its build writes: when it has one
pub fn legacy(layout: &Layout) -> Option<PathBuf> {
    let p = layout.root.join("games").join(&layout.game).join("boundary.tsv");
    p.is_file().then_some(p)
}

/// `p` holds `text`: written (folders made) only when it held something else, so its time says when it changed
fn write_if_changed(p: &Path, text: &[u8]) {
    if std::fs::read(p).ok().as_deref() == Some(text) {
        return;
    }
    if let Some(d) = p.parent() {
        std::fs::create_dir_all(d).unwrap_or_else(|e| fail(format!("{}: {e}", d.display())));
    }
    let tmp = p.with_extension(format!("tmp{}", std::process::id()));
    std::fs::write(&tmp, text).and_then(|_| std::fs::rename(&tmp, p)).unwrap_or_else(|e| fail(format!("{}: {e}", p.display())));
}

/// work/<game>/boundary.tsv brought up to date from the inventory in the renderer's build folder `build` (its Ninja ran), or
/// a release's (commands.rs ship_link)
pub fn take_inventory(layout: &Layout, build: &Path) -> PathBuf {
    let from = legacy(layout).unwrap_or_else(|| build.join(inventory_target(&layout.root)));
    let text = std::fs::read(&from).unwrap_or_else(|e| fail(format!("{}: {e} (the boundary's inventory: the renderer build's ounce tool boundary step writes it)", from.display())));
    let to = layout.table("boundary.tsv");
    write_if_changed(&to, &text);
    to
}

/// work/<game>/boundary.tsv as the declarations give it now, for a command that runs without a build: the renderer's
/// build folder set up when it has none (as ounce build sets it up), then the inventory's step, which Ninja runs only
/// when what it read changed
pub fn boundary(layout: &Layout) -> PathBuf {
    if legacy(layout).is_none() {
        let dir = layout.renderer_build();
        if !dir.join("build.ninja").is_file() {
            let log = layout.table("tables.log");
            println!("the boundary's inventory: setting the renderer's build up in {} first (its log: {})", dir.display(), log.display());
            if let Some(d) = log.parent() {
                std::fs::create_dir_all(d).unwrap_or_else(|e| fail(format!("{}: {e}", d.display())));
            }
            #[cfg(windows)]
            let sysroot = None::<PathBuf>;
            #[cfg(not(windows))]
            let sysroot = Some(crate::sysroot::find(&layout.root, &crate::config().cache_dir()));
            let jobs = std::thread::available_parallelism().map_or(1, |n| n.get());
            crate::commands::renderer_setup(layout, &log, sysroot.as_deref(), jobs);
        }
        let out = Command::new("ninja").arg("-C").arg(&dir).arg(inventory_target(&layout.root)).output().unwrap_or_else(|e| fail(format!("the boundary's inventory: ninja: {e}")));
        if !out.status.success() {
            fail(format!(
                "the boundary's inventory: ninja -C {} {} failed ({}):\n{}{}",
                dir.display(),
                inventory_target(&layout.root),
                out.status,
                String::from_utf8_lossy(&out.stdout),
                String::from_utf8_lossy(&out.stderr)
            ));
        }
    }
    take_inventory(layout, &layout.renderer_build())
}

/// work/<game>/ports.tsv brought up to date from the sources and the inventory at `inventory`: harvested again only
/// when the files it reads (their paths, sizes and times: the sources, the labels, the inventory, this program) are
/// not those of the last harvest (ports.key beside it), so a build that changed none of them reads no source for it
pub fn write_ports(layout: &Layout, inventory: &Path) -> PathBuf {
    let to = layout.table("ports.tsv");
    let key_file = layout.table("ports.key");
    let mut inputs: Vec<PathBuf> = vec![inventory.to_path_buf(), layout.root.join(crate::lint::ports::LABELS)];
    inputs.extend(std::env::current_exe().ok());
    for d in crate::lint::ports::DIRS {
        inputs.extend(crate::lint::walk(&layout.root.join(d), &crate::lint::SUFFIXES));
    }
    let mut key = Sha1::new();
    for p in &inputs {
        let m = std::fs::metadata(p).ok();
        let t = m.as_ref().and_then(|m| m.modified().ok()).and_then(|t| t.duration_since(std::time::UNIX_EPOCH).ok());
        key.update(format!("{}\t{:?}\t{:?}\n", p.display(), m.map(|m| m.len()), t).as_bytes());
    }
    let key: String = key.finalize().iter().map(|b| format!("{b:02x}")).collect();
    if to.is_file() && std::fs::read_to_string(&key_file).ok().as_deref() == Some(key.as_str()) {
        return to;
    }
    let text = std::fs::read_to_string(inventory).unwrap_or_else(|e| fail(format!("{}: {e}", inventory.display())));
    let (rows, _) = crate::lint::ports::harvest(&layout.root, &text);
    write_if_changed(&to, crate::lint::ports::render(&rows).as_bytes());
    write_if_changed(&key_file, key.as_bytes());
    to
}

/// work/<game>/ports.tsv as the sources give it now (and the inventory: boundary()), for a command without a build
pub fn ports(layout: &Layout) -> PathBuf {
    let inventory = boundary(layout);
    write_ports(layout, &inventory)
}

/// `ounce tool tables <game>`: both tables current (boundary(), ports()); their paths printed, `boundary\t<path>`
/// and `ports\t<path>` (tools/re reads them so)
pub fn command(args: &[String]) {
    let (layout, game, rest) = crate::commands::game_args("tool tables", args);
    if let Some(a) = rest.first() {
        fail(format!("tool tables: what is {a}? (ounce help)"));
    }
    if !game.spine {
        fail(format!("tool tables: {} declares no boundary (no spine in its game.toml)", game.name));
    }
    let inventory = boundary(&layout);
    let ports = write_ports(&layout, &inventory);
    println!("boundary\t{}\nports\t{}", inventory.display(), ports.display());
}

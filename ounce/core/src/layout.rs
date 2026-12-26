//! Where a game's build and runs go. Every checkout writes only into its own `work/<game>/`:
//!
//! ```text
//! work/<game>/game/         the game folder: the executable, image.bin, title, icon, build.txt
//! work/<game>/lift/         the lift's files for the RE tools (gen/, facts.tsv, image/)
//! work/<game>/obj/          this build's objects
//! work/<game>/build.log     the last build's log
//! work/<game>/boundary.tsv  the boundary's inventory, and ports.tsv the ports map: tables made from libs'
//!                           declarations (ounce tool boundary, ounce lint's harvest; docs/boundary.md), never
//!                           committed. Every build of the game (twin, coverage, statecmp too) reads the normal one's
//! work/<game>/runs/<name>/  one run: log.txt, stdout.txt, timeline.txt, shots/, user/
//! work/<game>-twin/          a twin build's (`ounce build <game> --twin`, docs/twin.md): game/, lift/, obj/, runs/
//! work/<game>-coverage/      a coverage build's (`ounce build <game> --coverage`, docs/ports.md#coverage), the same
//! work/<game>-statecmp/      a statecmp build's (`ounce build <game> --statecmp <name>`, docs/twin.md), the same
//! work/renderer/            the renderer's Meson build, shared by the games (it is the same for each)
//! ```
//!
//! A release (sources without .git, the AppImage's) writes the same folders under `~/.cache/ounce/work/` instead.
//! `OUNCE_WORK=<dir>` puts them in `<dir>` (a faster disk, or on Windows a folder the virus scanner leaves alone: it
//! stops freshly built programs from starting elsewhere).
//!
//! What is shared lives in the config's folders: the object cache (`<cache>/objects`) and, per game, the data folder's
//! `<game>/golden/` (the smoke tests' goldens) and `<game>/rec/` (input recordings).

use crate::config::Config;
use std::path::PathBuf;

/// Which of a checkout's builds of a game: the normal one, or one beside it with its own folders
#[derive(Clone, Copy, PartialEq, Eq, Debug, Default)]
pub enum Kind {
    #[default]
    Normal,
    /// a twin build (docs/twin.md): work/<game>-twin/
    Twin,
    /// a coverage build (docs/ports.md#coverage): work/<game>-coverage/
    Coverage,
    /// a statecmp build (ounce statecmp, docs/twin.md): the normal one with f_<address> wrapped, work/<game>-statecmp/
    Statecmp,
}

pub struct Layout {
    pub root: PathBuf,
    pub game: String,
    pub kind: Kind,
}

impl Layout {
    pub fn new(root: PathBuf, game: &str) -> Layout {
        Layout { root, game: game.to_string(), kind: Kind::Normal }
    }

    /// A checkout's work/, or for a release (its sources in a read-only folder, no .git) the cache folder's work/
    fn work_base(&self) -> PathBuf {
        if let Some(d) = std::env::var_os("OUNCE_WORK").filter(|d| !d.is_empty()) {
            return PathBuf::from(d);
        }
        if self.root.join(".git").exists() {
            return self.root.join("work");
        }
        crate::dirs::cache().join("work")
    }

    pub fn work(&self) -> PathBuf {
        self.work_base().join(match self.kind {
            Kind::Normal => self.game.clone(),
            Kind::Twin => format!("{}-twin", self.game),
            Kind::Coverage => format!("{}-coverage", self.game),
            Kind::Statecmp => format!("{}-statecmp", self.game),
        })
    }

    pub fn game_dir(&self) -> PathBuf {
        self.work().join("game")
    }

    pub fn lift_dir(&self) -> PathBuf {
        self.work().join("lift")
    }

    pub fn obj_dir(&self) -> PathBuf {
        self.work().join("obj")
    }

    pub fn renderer_build(&self) -> PathBuf {
        self.work_base().join("renderer")
    }

    /// A table made from libs' declarations (boundary.tsv, ports.tsv): in the normal build's work/<game>/, whichever
    /// build asks (ounce's tables.rs keeps them current)
    pub fn table(&self, name: &str) -> PathBuf {
        self.work_base().join(&self.game).join(name)
    }

    pub fn build_log(&self) -> PathBuf {
        self.work().join("build.log")
    }

    pub fn run_dir(&self, name: &str) -> PathBuf {
        self.work().join("runs").join(name)
    }

    /// The game folder's build stamp: the commit it was built from, then the version text.
    pub fn build_stamp(&self) -> PathBuf {
        self.game_dir().join("build.txt")
    }

    pub fn cache(config: &Config) -> PathBuf {
        config.cache_dir().join("objects")
    }

    pub fn golden(&self, config: &Config) -> PathBuf {
        config.data_dir().join(&self.game).join("golden")
    }

    pub fn recordings(&self, config: &Config) -> PathBuf {
        config.data_dir().join(&self.game).join("rec")
    }
}

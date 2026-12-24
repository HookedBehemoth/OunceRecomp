//! The games of a checkout: every folder under `games/` that holds a `game.toml`, found from the checkout `ounce`
//! was built in. What the window and a run need of a game (its executable's name, its title, its smoke tests in
//! tests.toml) is read here; the lift reads the whole description itself (ounce-lift's game.rs).

use serde::Deserialize;
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

/// The checkout: a release's `<prefix>/share/ounce` beside `<prefix>/bin/ounce`, else the nearest folder above this
/// executable, else above the current folder, that holds `games/` and `runtime/sources.txt`.
pub fn root() -> Result<PathBuf, String> {
    let is_root = |d: &Path| d.join("games").is_dir() && d.join("runtime/sources.txt").is_file();
    // (another checkout's sources built by this ounce: ounce statecmp's reference, statecmp.rs)
    if let Some(d) = std::env::var_os("OUNCE_CHECKOUT").map(PathBuf::from).filter(|d| is_root(d)) {
        return Ok(d);
    }
    let exe = std::env::current_exe().ok();
    let cwd = std::env::current_dir().ok();
    // (a release keeps the sources beside its programs: <prefix>/bin/ounce and <prefix>/share/ounce, the AppImage's usr/)
    let share = exe.as_deref().and_then(Path::parent).and_then(Path::parent).map(|p| p.join("share/ounce"));
    if let Some(d) = share.filter(|d| is_root(d)) {
        return Ok(d);
    }
    for start in [exe.as_deref().and_then(Path::parent), cwd.as_deref()].into_iter().flatten() {
        if let Some(d) = start.ancestors().find(|d| is_root(d)) {
            return Ok(d.to_path_buf());
        }
    }
    Err("no checkout found above this program or the current folder (a folder with games/ and runtime/)".into())
}

/// The games' names, sorted: the folders of `root`/games that hold a game.toml.
pub fn list(root: &Path) -> Vec<String> {
    let mut names: Vec<String> = std::fs::read_dir(root.join("games"))
        .into_iter()
        .flatten()
        .flatten()
        .filter(|e| e.path().join("game.toml").is_file())
        .map(|e| e.file_name().to_string_lossy().into_owned())
        .collect();
    names.sort();
    names
}

#[derive(Debug, Deserialize)]
struct Raw {
    name: String,
    exe: String,
    #[serde(default)]
    title: Option<String>,
    #[serde(default)]
    spine: bool,
}

/// A smoke test (games/<game>/tests.toml): one headless run, compared with the golden runs in the data folder's
/// `<game>/golden/<test>/`.
#[derive(Debug, Clone, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Test {
    /// how long the run is, paced throughout, for a test that does not end on presents (Test::ends_on_presents); else
    /// its time limit (a run that has not reached its last present by then stalled)
    pub seconds: u64,
    /// the presents left out before pictures are compared (the load differs run to run)
    pub smoke_skip: u32,
    /// the last present whose picture is compared (none: the run's last; a run ends on wall time, so set it, below
    /// what every run reaches, for the same shots in every run)
    #[serde(default)]
    pub smoke_last: Option<u32>,
    /// how many presents apart a shot and a golden shot it is compared with may be (a scene that moves while the
    /// player stands still: present N is not the same game time in two runs)
    #[serde(default)]
    pub smoke_window: u32,
    /// the run's settings, NAME=VALUE (as `ounce run --set`); `{golden}` is this test's golden folder
    #[serde(default)]
    pub set: Vec<String>,
    /// a frame cost (CPU and GPU ms a frame) past the golden run's fails the test; without it, it is a warning
    #[serde(default)]
    pub gate_cost: bool,
    /// the most glyph uploads a frame the test allows (OoT's `assets: glyphs` line)
    #[serde(default)]
    pub max_glyph_up: Option<f64>,
    /// the picture's cells (of 144) that make a shot bad when they are off (8): fewer for a scene that stands still, more
    /// for one whose own motion moves many
    #[serde(default)]
    pub cells_bad: Option<usize>,
    /// the test runs alone on the machine, no other game run beside it (`--exclusive` takes the whole machine, and
    /// `ounce verify` runs it by itself): its verdict compares timing that a run beside it would distort (`gate_cost`
    /// needs it)
    #[serde(default)]
    pub alone: bool,
    /// a scenario of games/<game>/scenarios/ (input.scenario, runtime/scenario.c): what the player does and what must
    /// hold; the verdict fails its failed asserts and a scenario that did not reach its end
    #[serde(default)]
    pub scenario: Option<String>,
    /// a folder whose save/, temp/ and cache/ the run starts from, as a recording's user/ (`{golden}` is the test's
    /// golden folder): a save to continue
    #[serde(default)]
    pub saves: Option<String>,
    /// what the presents of the shots and of smoke_skip, smoke_last and smoke_window count from: the run's first present
    /// (none), the first after Link is in play (shots_from=in_play), for a scene that moves from its load's end on
    /// while the load ends at another present each run, or the first after the scenario's `anchor` command
    /// (shots_from=scenario), for a scenario whose last stand starts at another present each run (its loads)
    #[serde(default)]
    pub anchor: Option<Anchor>,
}

impl Test {
    /// The run ends soon after the last present its verdict needs (ounce test: the shots', the flicker check's, the
    /// scenario's end, the golden runs' last counts line), presenting as fast as the PC allows wherever the scene is
    /// settled (pacing=settled: Link in play, no load, no texture, shader, file or resource work). That needs game
    /// time stepped 1/60 s a frame (input.fixed_step), so that a present is the same game time however fast it comes,
    /// and no frame cost gated (the golden runs' frames were paced). Else the run lasts `seconds`, paced throughout
    /// (also an input script timed by the wall clock: its test has no fixed step)
    pub fn ends_on_presents(&self) -> bool {
        !self.gate_cost && self.set.iter().any(|s| s.starts_with("input.fixed_step="))
    }
}

/// A test's anchor (Test::anchor)
#[derive(Debug, Clone, Copy, PartialEq, Eq, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Anchor {
    /// the first present after the game's patches report Link in play (runtime/scenario.c hos_player_update)
    InPlay,
    /// the first present after the scenario's `anchor` command (runtime/scenario.c)
    Scenario,
}

#[derive(Debug, Default, Deserialize)]
#[serde(deny_unknown_fields)]
struct TestsFile {
    /// the tests `ounce test <game>` runs without --name, in turn
    #[serde(default)]
    default: Vec<String>,
    #[serde(default)]
    tests: BTreeMap<String, Test>,
}

/// A scene of `ounce profile` (games/<game>/profile.toml): one headless benchmark run.
#[derive(Debug, Clone, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Scene {
    /// the map a chiseled boot goes to (its GameBancParam name); none: the run boots as it would
    #[serde(default)]
    pub banc: Option<String>,
    /// its StartPos ("" the map's own)
    #[serde(default)]
    pub start: String,
    /// whether the benchmark waits for the player in play (false: a scene with none)
    #[serde(default = "yes")]
    pub play: bool,
    /// the run's time limit
    #[serde(default = "profile_seconds")]
    pub seconds: u64,
    /// what the scene stands for
    #[serde(default)]
    pub note: String,
}
fn yes() -> bool {
    true
}
fn profile_seconds() -> u64 {
    120
}

#[derive(Debug, Default, Deserialize)]
#[serde(deny_unknown_fields)]
struct ProfileFile {
    #[serde(default)]
    scenes: BTreeMap<String, Scene>,
}

/// One game, as a run and the window see it.
#[derive(Debug)]
pub struct Game {
    pub name: String,
    /// games/<name>
    pub dir: PathBuf,
    /// the executable's file name in the game folder
    pub exe: String,
    pub title: String,
    /// the game runs with the translated frame: its executable links hrhost/'s archive
    pub spine: bool,
    /// games/<name>/tests.toml's smoke tests
    pub tests: BTreeMap<String, Test>,
    /// the tests `ounce test` runs by default
    pub default_tests: Vec<String>,
    /// games/<name>/profile.toml's scenes, in the file's order
    pub scenes: Vec<(String, Scene)>,
}

impl Game {
    /// games/<name>/game.toml (and tests.toml when there is one). Err names the games there are.
    pub fn load(root: &Path, name: &str) -> Result<Game, String> {
        let dir = root.join("games").join(name);
        let file = dir.join("game.toml");
        if !file.is_file() {
            return Err(format!("no game {name:?}: the games are {}", list(root).join(", ")));
        }
        let text = std::fs::read_to_string(&file).map_err(|e| format!("{}: {e}", file.display()))?;
        let raw: Raw = toml::from_str(&text).map_err(|e| format!("{}: {e}", file.display()))?;
        if raw.name != name {
            return Err(format!("{}: its name is {:?}, not {name:?}", file.display(), raw.name));
        }
        let tf = dir.join("tests.toml");
        let tests: TestsFile = match std::fs::read_to_string(&tf) {
            Ok(t) => toml::from_str(&t).map_err(|e| format!("{}: {e}", tf.display()))?,
            Err(_) => TestsFile::default(),
        };
        // (a frame cost gated is a frame cost measured alone, and paced: the golden runs' frames were)
        if let Some((t, _)) = tests.tests.iter().find(|(_, t)| t.gate_cost && !t.alone) {
            return Err(format!("{}: test {t} gates on its frame cost: it needs alone = true", tf.display()));
        }
        let pf = dir.join("profile.toml");
        let scenes = match std::fs::read_to_string(&pf) {
            Ok(t) => {
                let mut p: ProfileFile = toml::from_str(&t).map_err(|e| format!("{}: {e}", pf.display()))?;
                // (the file's order: its [scenes.<name>] headers)
                let names: Vec<String> = t.lines().filter_map(|l| l.trim().strip_prefix("[scenes.")?.strip_suffix(']').map(String::from)).collect();
                names.into_iter().filter_map(|n| p.scenes.remove(&n).map(|s| (n, s))).collect()
            }
            Err(_) => Vec::new(),
        };
        Ok(Game {
            title: raw.title.unwrap_or_else(|| raw.name.clone()),
            name: raw.name,
            dir,
            // (the executable's file name on this system: Windows runs only a name ending in .exe)
            exe: if cfg!(windows) { format!("{}.exe", raw.exe) } else { raw.exe },
            spine: raw.spine,
            tests: tests.tests,
            default_tests: tests.default,
            scenes,
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn repo() -> PathBuf {
        Path::new(env!("CARGO_MANIFEST_DIR")).join("../..")
    }

    #[test]
    fn every_game_loads() {
        let names = list(&repo());
        assert!(names.contains(&"oot".to_string()), "{names:?}");
        for n in &names {
            let g = Game::load(&repo(), n).unwrap();
            assert!(!g.exe.is_empty());
            for t in &g.default_tests {
                assert!(g.tests.contains_key(t), "{n}: the default test {t} is not one of its tests");
            }
            for (t, d) in &g.tests {
                assert!(d.set.iter().all(|s| s.contains('=')), "{n}: test {t}: a setting is NAME=VALUE");
            }
        }
        let oot = Game::load(&repo(), "oot").unwrap();
        assert!(oot.scenes.len() >= 10 && oot.scenes.iter().all(|(_, s)| s.banc.is_some()), "games/oot/profile.toml: its scenes");
        assert_eq!(oot.scenes[0].0, "kokiri", "the scenes keep the file's order");
        assert!(Game::load(&repo(), "nope").unwrap_err().contains("oot"));
    }
}

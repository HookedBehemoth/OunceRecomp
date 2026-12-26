//! A game run from the checkout's build (`ounce run`, `ounce test`). The game reads its romfs from the config's
//! dump and writes its log into `work/<game>/runs/<name>/`; settings (libs/include/ounce/ounce_Settings.h) are passed as `--set
//! key=value`. A window run keeps the user's own saves (the data folder) and options file (the game folder's); a headless
//! run is muted, takes screenshots and keeps its saves and options file in the run folder, so it never changes the user's. While the game runs, `timeline.txt` gets one line a second (seconds, presents, RSS in MB) and `mem.txt`
//! the free and shared memory (MB).

use crate::config::Config;
use crate::games::Game;
use crate::layout::Layout;
use std::io::{Read, Seek, Write};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::time::{Duration, Instant};

#[derive(Default)]
pub struct Options {
    pub headless: bool,
    /// stop the game after this long, by the clock
    pub seconds: Option<u64>,
    /// the run is hung, and ended, after this many seconds without a present or a file read of the game's (its
    /// `progress:` lines), or twice as many without a present alone. A slow run is not: it goes on to its `stop`
    pub hang: Option<u64>,
    /// end the run at this present when its `stop` has not come by then (an anchor or a scenario's end that never comes)
    pub max_presents: Option<u64>,
    /// end the run at a present: the game stops before the next frame (stop_at) and logs it, and the run ends it
    pub stop: Option<Stop>,
    /// record the input into the data folder's rec/<name>
    pub record: Option<String>,
    /// replay rec/<name> (from its copy of the saves, with the switches its header names)
    pub replay: Option<String>,
    /// the bench setting: measure this many frames once the scene is ready
    pub bench: Option<u32>,
    /// settings: key=value, passed as --set
    pub set: Vec<(String, String)>,
    /// the run folder's name (default: play, or headless)
    pub name: Option<String>,
    /// a screenshot every this many presents (headless; default 300)
    pub shot_every: Option<u32>,
    /// another game folder than the checkout's build (a player's folder from `ounce build --out`): its own romfs/
    /// when it has one
    pub build: Option<PathBuf>,
    /// the effective settings of an earlier run (its folder: the settings its log.txt names, from the options file and
    /// --set, and its frame size and resizes), as --set, before `set`: a headless run with a window session's settings
    pub like: Option<PathBuf>,
    /// a Superluminal CPU capture of the whole run into this file (`paths.superluminal`, run through its passwordless
    /// `sudo -n` rule; the game itself runs as the user)
    pub superluminal: Option<PathBuf>,
    /// keep the system's core dump of a crash (off: a crash ends the game at once, sys::core_dumps)
    pub core: bool,
    /// a program and its arguments that start the game: they go before its command line (`ounce debug`'s gdb)
    pub wrapper: Vec<String>,
    /// a folder whose save/, temp/ and cache/ a headless run starts from (a test's saves), as a recording's user/
    pub saves: Option<PathBuf>,
}

pub struct Outcome {
    pub dir: PathBuf,
    /// one line: how long, how it ended, the peak RSS
    pub summary: String,
}

/// A warning line when the game folder was built from another commit than the checkout's.
pub fn stale_warning(layout: &Layout, stamp: &Path) -> Option<String> {
    let built = std::fs::read_to_string(stamp).ok()?.lines().next()?.trim().to_string();
    let head = Command::new("git").arg("-C").arg(&layout.root).args(["rev-parse", "HEAD"]).output().ok()?;
    let head = String::from_utf8_lossy(&head.stdout).trim().to_string();
    // (a release's build names no commit)
    (built != head && built != "unknown").then(|| {
        format!("warning: this build is of {}, the checkout is at {}: run `ounce build {}`", short(&built), short(&head), layout.game)
    })
}

fn short(commit: &str) -> &str {
    &commit[..commit.len().min(10)]
}

/// (MemAvailable, Shmem) in MB
use crate::sys::{meminfo, rss_mb};

/// Where a run ends (Options::stop): at present `at`, and not before `anchor` presents after the shots' anchor (the
/// present after Link is first in play, or after the scenario's anchor: shots_from) nor `scenario` after the
/// scenario's end, when those are not 0 (the runtime's stop_at, stop_anchor, stop_scenario)
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Stop {
    pub at: u64,
    pub anchor: u64,
    pub scenario: u64,
}

/// Options::hang of the tests and the checks: long enough for a PC so busy that a load takes many times its length
pub const HANG_SECONDS: u64 = 180;

/// What the game's log said since the last look: the last line's present ("[hos <seconds> p<present> <thread>] ..."),
/// and whether it went on, by a present further or by its line about its presents and file reads (libs/src/ounce/ounce_Bench.h)
#[derive(Default)]
struct Progress {
    present: u64,
    moved: bool,
}

impl Progress {
    fn line(&mut self, l: &str) {
        let n = l.strip_prefix("[hos ").and_then(|r| r.split(' ').nth(1)?.strip_prefix('p')?.parse().ok()).unwrap_or(0);
        self.moved |= n > self.present || l.contains("] progress: ");
        self.present = self.present.max(n);
    }
}

/// The game's line at the present it stops at (libs/src/ounce/ounce_Presents.cpp), after which it waits for the run to end it
const STOP_LINE: &str = "] stop_at: present ";

/// The last "] vk: <n> presents" in the log's text since `pos`; Some(the present) when the text holds the stop_at line.
fn presents_since(log: &Path, pos: &mut u64, last: &mut u64, progress: &mut Progress) -> Option<u64> {
    let Ok(mut f) = std::fs::File::open(log) else { return None };
    if f.seek(std::io::SeekFrom::Start(*pos)).is_err() {
        return None;
    }
    let mut buf = Vec::new();
    let _ = f.read_to_end(&mut buf);
    // (only whole lines: the rest is read again next time)
    let end = buf.iter().rposition(|&b| b == b'\n').map_or(0, |i| i + 1);
    *pos += end as u64;
    let mut stopped = None;
    for line in String::from_utf8_lossy(&buf[..end]).lines() {
        progress.line(line);
        if let Some(Ok(n)) = line.split("] vk: ").nth(1).and_then(|r| r.split_once(" presents")).map(|(n, _)| n.parse()) {
            *last = n;
        }
        if let Some(r) = line.split(STOP_LINE).nth(1) {
            stopped = Some(r.split(' ').next().and_then(|n| n.parse().ok()).unwrap_or(0));
        }
    }
    stopped
}

fn copy_tree(from: &Path, to: &Path) -> Result<(), String> {
    std::fs::create_dir_all(to).map_err(|e| format!("{}: {e}", to.display()))?;
    for e in std::fs::read_dir(from).map_err(|e| format!("{}: {e}", from.display()))?.flatten() {
        let (src, dst) = (e.path(), to.join(e.file_name()));
        if e.file_type().map_err(|e| e.to_string())?.is_dir() {
            copy_tree(&src, &dst)?;
        } else {
            std::fs::copy(&src, &dst).map_err(|e| format!("{}: {e}", src.display()))?;
        }
    }
    Ok(())
}

/// Kernel lines of a GPU reset or a ring timeout since `since` (seconds since the epoch).
fn gpu_resets(since: u64) -> Vec<String> {
    if cfg!(windows) {
        return Vec::new(); // (no kernel log to read there; a lost device is in the game's log)
    }
    let Ok(o) = Command::new("journalctl").args(["-k", "-q", "--no-pager", "--since"]).arg(format!("@{since}")).output() else {
        return Vec::new();
    };
    String::from_utf8_lossy(&o.stdout).lines().filter(|l| l.contains("GPU reset(") || (l.contains("ring ") && l.contains("timeout"))).map(String::from).collect()
}

/// Runs the game until it ends, its `stop` or `seconds`, or until it hangs.
pub fn run(layout: &Layout, config: &Config, game: &Game, o: &Options) -> Result<Outcome, String> {
    let folder = o.build.clone().unwrap_or_else(|| layout.game_dir());
    let exe = folder.join(&game.exe);
    if !exe.is_file() {
        return Err(format!("no build of {} ({} is missing): run `ounce build {}`", game.name, exe.display(), game.name));
    }
    if let Some(w) = stale_warning(layout, &folder.join("build.txt")) {
        eprintln!("{w}");
    }
    let romfs = if folder.join("romfs").is_dir() { folder.join("romfs") } else { config.dump(&game.name)?.join("romfs") };
    let name = o.name.clone().unwrap_or_else(|| if o.headless { "headless".into() } else { "play".into() });
    let dir = layout.run_dir(&name);
    let _ = std::fs::remove_dir_all(&dir);
    std::fs::create_dir_all(&dir).map_err(|e| format!("{}: {e}", dir.display()))?;

    let mut set: Vec<(String, String)> = Vec::new();
    let s = |p: &Path| p.to_string_lossy().into_owned();
    // (the saves: a window run plays with the user's own (a player's game folder's user/, else the data folder), any
    // other run with a copy of its own in the run folder)
    let user = if o.headless || o.replay.is_some() {
        dir.join("user")
    } else if o.build.is_some() && folder.join("user").is_dir() {
        folder.join("user")
    } else {
        config.data_dir()
    };
    if let Some(r) = &o.record {
        let rec = layout.recordings(config).join(r);
        if rec.exists() {
            return Err(format!("{} exists: record under another name", rec.display()));
        }
        std::fs::create_dir_all(rec.parent().unwrap()).map_err(|e| e.to_string())?;
        set.push(("input.record".into(), s(&rec)));
    }
    if let Some(r) = &o.replay {
        let rec = layout.recordings(config).join(r);
        let input = rec.join("input.rec");
        let data = std::fs::read(&input).map_err(|e| format!("{}: {e}", input.display()))?;
        // (the settings the recording was made with, from its first line, and its window's resizes)
        let (rs, notes) = record_settings(&String::from_utf8_lossy(&data))?;
        for n in notes {
            eprintln!("replay: {n}");
        }
        set.extend(rs);
        set.push(("input.replay".into(), s(&input)));
        // (the folders the game mounts: a recording made before ounce_GameFolder.cpp's CopySaves holds the whole data folder,
        // its own recordings nested inside it)
        for part in ["save", "temp", "cache"] {
            if rec.join("user").join(part).is_dir() {
                copy_tree(&rec.join("user").join(part), &user.join(part))?;
            }
        }
    }
    if let Some(from) = &o.saves {
        let parts: Vec<&str> = ["save", "temp", "cache"].into_iter().filter(|p| from.join(p).is_dir()).collect();
        if parts.is_empty() {
            return Err(format!("the saves {} hold no save/, temp/ or cache/", from.display()));
        }
        for part in parts {
            copy_tree(&from.join(part), &user.join(part))?;
        }
    }
    if o.headless {
        let shots = dir.join("shots");
        std::fs::create_dir_all(&shots).map_err(|e| e.to_string())?;
        set.push(("headless".into(), "1".into()));
        set.push(("audio".into(), "0".into()));
        set.push(("shots".into(), s(&shots)));
        let every = o.shot_every.unwrap_or(if o.bench.is_some() { 1_000_000 } else { 300 });
        set.push(("shot_every".into(), every.to_string()));
    }
    if let Some(n) = o.bench {
        set.push(("bench".into(), format!("{n},60")));
    }
    if let Some(s) = o.stop {
        set.push(("stop_at".into(), s.at.to_string()));
        set.push(("stop_anchor".into(), s.anchor.to_string()));
        set.push(("stop_scenario".into(), s.scenario.to_string()));
    }
    if let Some(like) = &o.like {
        let log = like.join("log.txt");
        let text = std::fs::read(&log).map_err(|e| format!("--like: {}: {e}", log.display()))?;
        let ls = like_settings(&String::from_utf8_lossy(&text));
        eprintln!("like {}: {}", like.display(), ls.iter().map(|(k, v)| format!("{k}={v}")).collect::<Vec<_>>().join(" "));
        set.extend(ls);
    }
    set.extend(o.set.iter().cloned());
    std::fs::create_dir_all(&user).map_err(|e| format!("{}: {e}", user.display()))?;

    let file = |n: &str| std::fs::File::create(dir.join(n)).map_err(|e| format!("{}: {e}", dir.join(n).display()));
    let mut cmd = match &o.superluminal {
        None => match o.wrapper.split_first() {
            None => Command::new(&exe),
            Some((program, args)) => {
                let mut c = Command::new(program);
                c.args(args).arg(&exe);
                c
            }
        },
        Some(cap) => {
            let tool = config.superluminal().ok_or("--superluminal: set paths.superluminal (ounce config set paths.superluminal <SuperluminalCmd>)")?;
            let mut c = Command::new("sudo");
            c.arg("-n").arg(tool).args(["run", "linux", "--json", "--capture-path"]).arg(cap);
            if let Some(n) = o.seconds {
                c.arg("--max-duration").arg(n.to_string());
            }
            c.arg(&exe);
            c
        }
    };
    cmd.arg(folder.join("image.bin"))
        .arg("--romfs")
        .arg(&romfs)
        .arg("--user")
        .arg(&user)
        .current_dir(&dir)
        .stdin(Stdio::null())
        .stdout(file("stdout.txt")?)
        .stderr(file("log.txt")?);
    // (the game dies with ounce: killed or interrupted, it would otherwise go on holding the GPU)
    crate::sys::tie_to_parent(&mut cmd);
    crate::sys::core_dumps(&mut cmd, o.core);
    let start_epoch = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map_or(0, |d| d.as_secs());
    let t0 = Instant::now();
    if o.headless || o.replay.is_some() {
        // (a run of the tests' own: its options file in the run folder, empty at the start)
        cmd.arg("--options").arg(dir.join("ounce_options.ini"));
    }
    for (k, v) in &set {
        cmd.arg("--set").arg(format!("{k}={v}"));
    }
    let mut child = cmd.spawn().map_err(|e| format!("{}: {e}", exe.display()))?;
    let _tie = crate::sys::Tie::adopt(&child);
    let pid = child.id();
    let (mut timeline, mut mem) = (file("timeline.txt")?, file("mem.txt")?);
    let (mut pos, mut presents, mut peak) = (0u64, 0u64, 0u64);
    let (mut how, mut reached) = (None, None);
    let (mut progress, mut moved_at, mut given_up) = (Progress::default(), Instant::now(), None::<String>);
    let (mut last_present, mut present_at) = (0, Instant::now());
    // (the log looked at every 100 ms, for the stop_at line; the timeline and memory sampled once a second, counted
    // from the start)
    let mut sampled = 0u64;
    loop {
        if let Some(st) = child.try_wait().map_err(|e| e.to_string())? {
            how = Some(match st.code() {
                Some(c) => format!("exited with {c}"),
                None => format!("ended by {st}"),
            });
            break;
        }
        let t = t0.elapsed().as_secs();
        if o.seconds.is_some_and(|n| t >= n) {
            break;
        }
        reached = presents_since(&dir.join("log.txt"), &mut pos, &mut presents, &mut progress).filter(|_| o.stop.is_some());
        if reached.is_some() {
            // (a coverage build writes its profile every two seconds: one more of them, of the stopped game)
            if layout.kind == crate::layout::Kind::Coverage {
                std::thread::sleep(Duration::from_millis(2500));
            }
            break;
        }
        if std::mem::take(&mut progress.moved) {
            moved_at = Instant::now();
        }
        if progress.present != last_present {
            (last_present, present_at) = (progress.present, Instant::now());
        }
        if let Some(n) = o.hang.filter(|n| moved_at.elapsed().as_secs() >= *n) {
            given_up = Some(format!("hung: no present and no file read for {n} s after present {}", progress.present));
            break;
        }
        // (the music of a hung game is still read from its files)
        if let Some(n) = o.hang.map(|n| 2 * n).filter(|n| last_present > 0 && present_at.elapsed().as_secs() >= *n) {
            given_up = Some(format!("hung: no present for {n} s after present {last_present}, though files are read"));
            break;
        }
        if o.max_presents.is_some_and(|n| progress.present >= n) {
            given_up = Some(format!("given up at present {}", progress.present));
            break;
        }
        if t >= sampled {
            let rss = rss_mb(pid);
            peak = peak.max(rss);
            let (avail, shm) = meminfo();
            let _ = writeln!(timeline, "{t} {presents} {rss}");
            let _ = writeln!(mem, "{avail} {shm}");
            sampled = t + 1;
        }
        std::thread::sleep(Duration::from_millis(100));
    }
    let how = match how {
        Some(h) => h,
        None => {
            peak = peak.max(rss_mb(pid));
            crate::sys::stop(&mut child);
            let t = Instant::now();
            while child.try_wait().map_err(|e| e.to_string())?.is_none() {
                if t.elapsed() > Duration::from_secs(2) {
                    let _ = child.kill();
                    let _ = child.wait();
                    break;
                }
                std::thread::sleep(Duration::from_millis(100));
            }
            match (o.stop, reached) {
                (_, Some(n)) => format!("ran to present {n}"),
                (s, None) if given_up.is_some() => {
                    format!("{}, before present {}", given_up.unwrap(), s.map_or(0, |s| s.at))
                }
                (Some(s), None) => format!("stopped after {} s, before present {}", o.seconds.unwrap_or(0), s.at),
                (None, None) => format!("stopped after {} s", o.seconds.unwrap_or(0)),
            }
        }
    };
    for l in gpu_resets(start_epoch) {
        eprintln!("GPU: {l}");
    }
    let summary = format!("run '{name}': {} s, {how}, peak RSS {peak} MB", t0.elapsed().as_secs());
    Ok(Outcome { dir, summary })
}

/// A setting a run gives itself (its folder, its screenshots, its input), which a replay or `--like` leaves to the run
/// it makes (ounce_InputRecording.cpp, IsKept)
fn own_setting(key: &str) -> bool {
    key.starts_with("input.")
        || ["shots", "shot_every", "shots_from", "headless", "audio", "bench", "debug.dump", "debug.resize"]
            .contains(&key)
}

/// The settings an input recording names (ounce_InputRecording.h): its first line's `key=value` words (format 3 and 2), or
/// the HOS_ names of format 1; with format 3 its window's resizes ("r <present> <w> <h>") as debug.resize. Notes for
/// the user beside them. A format newer than this build's is an error.
fn record_settings(text: &str) -> Result<(Vec<(String, String)>, Vec<String>), String> {
    let head = text.lines().next().unwrap_or("");
    let version: u32 = head.strip_prefix("# ounce input record ").and_then(|r| r.split_whitespace().next()).and_then(|v| v.parse().ok()).unwrap_or(1);
    if version > 3 {
        return Err(format!("the recording is format {version}; this ounce replays up to format 3: build a newer one"));
    }
    let (mut out, mut notes) = (Vec::new(), Vec::new());
    for w in head.split_whitespace() {
        let Some((k, v)) = w.split_once('=') else { continue };
        let key = match k {
            "build" => continue,
            "HOS_OUTPUT_RES" => "output_res",
            "HOS_LANGUAGE" => "language",
            "HOS_FPS_MAX" => match v {
                "120" => {
                    out.push(("frame_rate".into(), "120".into()));
                    continue;
                }
                _ => continue,
            },
            k if k.starts_with("HOS_") => continue,
            // (format 2 wrote output_res whether or not it was chosen: its default, given, makes the game's own picture,
            // not the window's a session without a chosen Output resolution had)
            "output_res" if version == 2 && v == "2048x1152" => {
                notes.push("format 2 recording: output_res=2048x1152 (the default, maybe never chosen) left out: the frame follows the window".into());
                continue;
            }
            k if version >= 3 && own_setting(k) && k != "input.fixed_step" => continue,
            k => k,
        };
        out.push((key.to_string(), v.to_string()));
    }
    if version < 3 {
        notes.push(format!("format {version} recording: pads only, by the read's number; no six-axis, no fixed time step, no window size"));
    }
    let resizes: Vec<String> = text
        .lines()
        .filter_map(|l| {
            let mut w = l.strip_prefix("r ")?.split_whitespace();
            let (p, x, y) = (w.next()?, w.next()?, w.next()?);
            Some(format!("{x}x{y}@{p}"))
        })
        .collect();
    if !resizes.is_empty() {
        out.push(("debug.resize".into(), resizes.join("+")));
    }
    Ok((out, notes))
}

/// The effective settings of a run from its log (libs/src/host/host_Settings.cpp Settings::Report: "settings: <key> = <value> (the
/// options file)" or "(--set)"), but a run's own (own_setting); its frame's size at the start as window_size and each
/// later size as debug.resize at its present (libs/src/ounce/ounce_Picture.cpp: "[hos <s> p<present> ...] frame: <w>x<h>,")
fn like_settings(log: &str) -> Vec<(String, String)> {
    let mut out: Vec<(String, String)> = Vec::new();
    let (mut first, mut last, mut resizes) = (None::<String>, None::<String>, Vec::new());
    let (mut hz, mut fps) = (None::<String>, None::<f64>);
    for l in log.lines() {
        if let Some(r) = l.split("] boot: the frame follows the window: picture ").nth(1) {
            if let Some(p) = r.split_whitespace().next() {
                out.retain(|(k, _)| k != "screen_size");
                out.push(("screen_size".into(), p.to_string()));
            }
        }
        if let Some(r) = l.split("] display: refresh ").nth(1) {
            hz = r.split_whitespace().next().and_then(|v| v.parse::<f64>().ok()).map(|v| format!("{}", v.round() as u32));
        }
        if let Some(r) = l.split("] vk: ").nth(1) {
            fps = r.split(", ").nth(1).and_then(|f| f.split_whitespace().next()).and_then(|v| v.parse().ok()).or(fps);
        }
        if let Some(r) = l.split("] settings: ").nth(1) {
            let r = r.strip_suffix(" (the options file)").or_else(|| r.strip_suffix(" (--set)"));
            if let Some((k, v)) = r.and_then(|r| r.split_once(" = ")) {
                if !own_setting(k) && k != "window_size" {
                    out.retain(|(o, _)| o != k);
                    out.push((k.to_string(), v.to_string()));
                }
            }
        } else if let Some(r) = l.split("] frame: ").nth(1) {
            let size = r.split(',').next().unwrap_or("").to_string();
            let present = l.split_whitespace().find_map(|w| w.strip_prefix('p').and_then(|n| n.parse::<u64>().ok())).unwrap_or(0);
            if first.is_none() {
                first = Some(size.clone());
            } else if last.as_deref() != Some(size.as_str()) {
                resizes.push(format!("{size}@{present}"));
            }
            last = Some(size);
        }
    }
    if let Some(f) = first {
        out.push(("window_size".into(), f));
    }
    // (frame_rate=vsync paced to the window's display: its refresh, or a log from before the display line: the frame
    // rate the run reached)
    if out.iter().any(|(k, v)| k == "frame_rate" && v == "vsync") && !out.iter().any(|(k, _)| k == "display_hz") {
        if let Some(h) = hz.or_else(|| fps.map(|f| format!("{}", f.round() as u32))) {
            out.push(("display_hz".into(), h));
        }
    }
    if !resizes.is_empty() {
        out.push(("debug.resize".into(), resizes.join("+")));
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_run_goes_on_by_presents_and_file_reads() {
        let mut p = Progress::default();
        let mut moved = |l: &str| {
            p.line(l);
            (std::mem::take(&mut p.moved), p.present)
        };
        // (the load before the first present)
        assert_eq!(moved("[hos 3.1 p0 Game] progress: 210 file reads"), (true, 0));
        assert_eq!(moved("[hos 3.2 p0 assets mem] assets: 12 MB"), (false, 0));
        assert_eq!(moved("[hos 9.0 p31 Game] a line"), (true, 31));
        // (a hung game's other threads still log)
        assert_eq!(moved("[hos 19.0 p31 assets mem] assets: 12 MB"), (false, 31));
        assert_eq!(moved("no line of the game's log"), (false, 31));
        // (the file reads go on while no present comes)
        assert_eq!(moved("[hos 20.0 p31 Game] progress: 900 file reads"), (true, 31));
    }

    #[test]
    fn record_format_3() {
        let text = "# ounce input record 3 build=v1 frame_rate=60 field_of_view=140% shots=/x input.script=1:A window_size=1280x720 input.fixed_step=60\n\
                    # read present ms buttons lx ly rx ry play loading\n1 0 0 0 0 0 0 0 1 0\nr 300 1920x1080\nr 300 1920 1080\nr 900 1280 720\n";
        let (s, notes) = record_settings(text).unwrap();
        let get = |k: &str| s.iter().find(|(a, _)| a == k).map(|(_, v)| v.as_str());
        assert_eq!(get("frame_rate"), Some("60"));
        assert_eq!(get("field_of_view"), Some("140%"));
        assert_eq!(get("window_size"), Some("1280x720"));
        assert_eq!(get("input.fixed_step"), Some("60"));
        assert_eq!(get("shots"), None);
        assert_eq!(get("input.script"), None);
        assert_eq!(get("debug.resize"), Some("1920x1080@300+1280x720@900"));
        assert!(notes.is_empty());
    }

    #[test]
    fn record_format_2_and_newer() {
        let (s, notes) = record_settings("# ounce input record 2 build=v output_res=2048x1152 frame_rate=60 language=en-US\n1 0 0 0 0 0 0 0\n").unwrap();
        assert!(!s.iter().any(|(k, _)| k == "output_res"));
        assert!(s.iter().any(|(k, v)| k == "language" && v == "en-US"));
        assert_eq!(notes.len(), 2);
        let (s, _) = record_settings("# ounce input record 2 build=v output_res=3840x2160\n").unwrap();
        assert!(s.iter().any(|(k, v)| k == "output_res" && v == "3840x2160"));
        assert!(record_settings("# ounce input record 4 build=v\n").is_err());
    }

    #[test]
    fn like_a_window_run() {
        let log = "[hos 0.010 p0 host] settings: frame_rate = 60 (the options file)\n\
                   [hos 0.010 p0 host] settings: field_of_view = 140% (the options file)\n\
                   [hos 0.010 p0 host] settings: debug.marks = 1 (--set)\n\
                   [hos 0.010 p0 host] settings: shots = /tmp/x (--set)\n\
                   [hos 0.010 p0 host] settings: /home/u/game/ounce_options.ini: 9 lines\n\
                   [hos 0.076 p0 host] frame: 1280x720, camera ratio 1.7778, HUD and movies in the middle 100.0%\n\
                   [hos 3.447 p1 Presentation Thread] frame: 1280x720, camera ratio 1.7778\n\
                   [hos 9.000 p500 Presentation Thread] frame: 1920x1080, camera ratio 1.7778\n";
        let s = like_settings(log);
        let get = |k: &str| s.iter().find(|(a, _)| a == k).map(|(_, v)| v.as_str());
        assert_eq!(get("frame_rate"), Some("60"));
        assert_eq!(get("field_of_view"), Some("140%"));
        assert_eq!(get("debug.marks"), Some("1"));
        assert_eq!(get("shots"), None);
        assert_eq!(get("window_size"), Some("1280x720"));
        assert_eq!(get("debug.resize"), Some("1920x1080@500"));
        assert_eq!(get("display_hz"), None);
        let s = like_settings("[hos 0.090 p0 host] boot: the frame follows the window: picture 2560x1440\n");
        assert!(s.iter().any(|(k, v)| k == "screen_size" && v == "2560x1440"));
        let s = like_settings("[hos 0.1 p0 host] settings: frame_rate = vsync (the options file)\n\
                               [hos 9 p600 Presentation Thread] vk: 600 presents, 120.2 fps (direct); frame time\n\
                               [hos 19 p2000 Presentation Thread] vk: 1200 presents, 143.9 fps (direct); frame time\n");
        assert!(s.iter().any(|(k, v)| k == "display_hz" && v == "144"));
        let s = like_settings("[hos 0.1 p0 host] settings: frame_rate = vsync (the options file)\n[hos 0.2 p0 host] display: refresh 143.856 Hz\n\
                               [hos 9 p600 Presentation Thread] vk: 600 presents, 120.2 fps (direct)\n");
        assert!(s.iter().any(|(k, v)| k == "display_hz" && v == "144"));
    }
}

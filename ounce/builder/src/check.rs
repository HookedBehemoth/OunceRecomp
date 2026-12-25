//! `ounce check <game> [--scenes S[,S...]] [--ref <commit>] [--frames N] [--stress N] [--exclusive]`: the game brought into a known
//! state and its frames compared with a known, stored capture of a reference build (docs/dlist.md, "ounce check").
//! Each scene is a smoke test's (its overlay, saves and settings) with the check's own scenario: freeze early, wait
//! until settled, then N frames captured (debug.dlist) and the run ended (ounce run --stop). The reference is the
//! sources of <commit> (default HEAD), built and run once in statecmp's cache (the main checkout's
//! work/statecmp/<commit>/, under its lock): its capture stays there, in its run folder check-<scene>, and its
//! issuers are named by its own build. This checkout is built, run once a scene, and each frame compared with the
//! reference's (dlist diff --rules --words): a verdict per difference (its command, block and offsets): a known
//! exception (KNOWN: a source not yet held, named) or new. Exits 1 on a new difference.

use crate::fail;
use crate::statecmp::{child, git, main_checkout, reference_checkout};
use ounce_core::layout::{Kind, Layout};
use std::fmt::Write as _;
use std::path::{Path, PathBuf};
use std::time::Instant;

/// The scenes: (the name, the smoke test whose overlay, saves and settings it takes, the scenario's lines before the
/// capture; the scenario then waits for the capture's frames)
/// (freeze early: still from Link's 10th update in play; wait_until frozen: the capture at one count of frozen frames in
/// every run, since some of the game's values still move a share a frame while frozen: docs/dlist.md "ounce check")
const SCENES: &[(&str, &str, &str)] = &[
    ("kokiri", "kokiri", "freeze early\nwait_until settled 60\nwait_until frozen 1200\nanchor\n"),
    ("kokiri_outdoor", "kokiri_outdoor", "freeze early\nwait_until settled 60\nwait_until frozen 1200\nanchor\n"),
];

/// The sources two runs of one build still differ by, not yet held (docs/dlist.md "Frozen early"): each a name, why,
/// and the differences it covers. A difference all of whose parts one covers is that known exception, not new.
const KNOWN: &[(&str, &str)] = &[(
    "end-view-point",
    "gsys::DrawEndViewImages' point (the game's own code, pass_end_view_images: one point a request in the view's \
     list): frozen, 0 or 1 a frame within one run",
)];

/// One difference of a frame pair, from dlist diff's line
struct Diff {
    line: String,
    kind: char,
    issuer: String,
    /// the uniform blocks that differ: (the state key, its size, the offsets of the words)
    blocks: Vec<(String, usize, Vec<usize>)>,
    /// differs in its arguments, in other state, or only in one frame
    args: bool,
    other: bool,
}

fn parse(line: &str) -> Option<Diff> {
    let kind = line.chars().next().filter(|c| matches!(c, '~' | '-' | '+'))?;
    if line.get(1..2) != Some(" ") {
        return None;
    }
    let at = line.find(" | @")?;
    let rest = &line[at + 4..];
    let rest = rest.split_once(' ').map_or("", |x| x.1);
    let (issuer, fields) = rest.split_once(": ").unwrap_or((rest, ""));
    let mut d = Diff { line: line.to_string(), kind, issuer: issuer.to_string(), blocks: Vec::new(), args: false, other: kind != '~' };
    for part in fields.split("; ") {
        let offs = |s: &str| -> Vec<usize> { s.split(" @0x").skip(usize::from(!s.starts_with("@0x"))).filter_map(|w| usize::from_str_radix(w.trim_start_matches("@0x").split(':').next()?, 16).ok()).collect() };
        if part.starts_with("ubo:") || part.starts_with("pc") {
            let size = part.split(" +").nth(1).and_then(|s| s.split(' ').next()?.parse().ok()).unwrap_or(0);
            d.blocks.push((part.split(' ').next().unwrap_or("").to_string(), size, offs(part)));
        } else if part.starts_with("@0x") {
            if let Some(b) = d.blocks.last_mut() {
                b.2.extend(offs(part));
            }
        } else if part.starts_with("args") {
            d.args = true;
        } else if !part.is_empty() && !part.ends_with("more runs") {
            d.other = true;
        }
    }
    Some(d)
}

/// The known exception that covers the whole difference, if one does
fn known(d: &Diff) -> Option<&'static str> {
    if d.issuer.contains("gsys::DrawEndViewImages") && d.line.contains(" draw points ") && (d.kind != '~' || (d.args && d.blocks.is_empty() && !d.other)) {
        return Some("end-view-point");
    }
    None
}

/// "drawx tris ... prog=..." of the line, short, and its issuer's first function
fn short(d: &Diff) -> String {
    let cmd = d.line.split(" | @").next().unwrap_or("");
    let cmd = cmd.split_whitespace().skip_while(|w| !w.starts_with('p') || w[1..].parse::<u32>().is_err()).skip(1).take(4).collect::<Vec<_>>().join(" ");
    let who = d.issuer.split(" from ").next().unwrap_or("").rsplit(" in ").next().unwrap_or("").split('<').next().unwrap_or("");
    let what: Vec<String> = d.blocks.iter().map(|b| format!("{} +{} {}", b.0, b.1, b.2.iter().take(4).map(|o| format!("@{o:#x}")).collect::<Vec<_>>().join(","))).collect();
    let mut s = format!("{cmd} | {who}");
    if d.args {
        s.push_str(": args");
    }
    if !what.is_empty() {
        let _ = write!(s, ": {}", what.join(" "));
    }
    if d.other && d.kind == '~' {
        s.push_str(": other state");
    }
    s
}

fn secs(t: Instant) -> String {
    format!("{:.0} s", t.elapsed().as_secs_f64())
}

/// A phase's time, and how much of it its ounce waited for the machine's lock, as its log says (exclusive.rs)
fn with_wait(time: &str, log: &Path) -> String {
    let text = std::fs::read_to_string(log).unwrap_or_default();
    let waited = text.lines().filter(|l| l.starts_with("ounce: got ")).filter_map(|l| l.rsplit_once(" after ")).map(|(_, t)| t).collect::<Vec<_>>();
    if waited.is_empty() { time.to_string() } else { format!("{time} ({} of it waiting for the PC)", waited.join(" and ")) }
}

pub fn command(args: &[String]) {
    let (layout, game, rest) = crate::commands::game_args("check", args);
    let config = crate::config();
    let (mut scenes, mut reference, mut frames, mut exclusive, mut stress, mut no_issuers) = (vec!["kokiri".to_string()], String::new(), 4u64, false, 0usize, false);
    let mut it = rest.iter();
    while let Some(a) = it.next() {
        let mut val = || it.next().cloned().unwrap_or_else(|| fail(format!("{a} wants a value")));
        match a.as_str() {
            "--scenes" => scenes = val().split(',').map(String::from).collect(),
            "--ref" => reference = val(),
            "--frames" => frames = val().parse().ok().filter(|&n| n > 0).unwrap_or_else(|| fail("--frames N")),
            "--exclusive" => exclusive = true,
            "--no-issuers" => no_issuers = true,
            "--stress" => stress = val().parse().unwrap_or_else(|_| fail("--stress N")),
            _ => fail(format!("check: what is {a}? (ounce help)")),
        }
    }
    let ex: Vec<String> = if exclusive { vec!["--exclusive".into()] } else { Vec::new() };
    // (the default reference: where this branch left renderer-rewrite, so that every commit of a branch reuses its one
    // build and run)
    if reference.is_empty() {
        reference = git(&layout.root, &["merge-base", "HEAD", "renderer-rewrite"]).unwrap_or_else(|e| fail(format!("check: the merge base with renderer-rewrite: {e} (give --ref)")));
    }
    let commit = git(&layout.root, &["rev-parse", &format!("{reference}^{{commit}}")]).unwrap_or_else(|e| fail(format!("check: --ref: {e}")));
    if git(&layout.root, &["grep", "-q", "wait_until frozen", &commit, "--", "runtime", "libs"]).is_err() {
        fail(format!("check: the reference {} has no wait_until frozen (its scenarios' code), which the check's scenario needs: give --ref <a commit with it>", &commit[..12]));
    }
    let out = layout.work().join("check");
    std::fs::create_dir_all(&out).unwrap_or_else(|e| fail(format!("{}: {e}", out.display())));
    let mut phases: Vec<(String, String)> = Vec::new();

    // (this checkout's build)
    let t = Instant::now();
    if crate::current::is_current(&layout, &game) {
        println!("check: this checkout's build is current");
        phases.push(("build".into(), "current".into()));
    } else {
        println!("check: this checkout's build");
        child(&layout.root, &[vec!["build".into(), game.name.clone()], ex.clone()].concat(), &[], &out.join("build.log")).unwrap_or_else(|e| fail(format!("check: the build failed: {e}")));
        phases.push(("build".into(), with_wait(&secs(t), &out.join("build.log"))));
    }

    let mut failed = false;
    let mut report = String::new();
    for scene in &scenes {
        let Some(&(_, test, scenario)) = SCENES.iter().find(|s| s.0 == scene) else {
            fail(format!("check: no scene {scene}: the scenes are {}", SCENES.iter().map(|s| s.0).collect::<Vec<_>>().join(", ")))
        };
        let Some(t) = game.tests.get(test) else { fail(format!("check: {scene}: no test {test} in games/{}/tests.toml", game.name)) };
        let gd = layout.golden(&config).join(test);
        // (the scenario: the scene's lines, then the capture's frames and a few presents for the run to end on)
        let file = out.join(format!("{scene}.txt"));
        std::fs::write(&file, format!("{scenario}wait {}\n", frames + 10)).unwrap_or_else(|e| fail(e));
        let hang = ounce_core::run::HANG_SECONDS.to_string();
        let run_args = |name: &str| -> Vec<String> {
            let mut a: Vec<String> = ["run", &game.name, "--headless", "--hang", &hang, "--max-presents", "18000", "--name", name].iter().map(|s| s.to_string()).collect();
            a.extend(["--stop".into(), format!("1,{},5", frames + 5)]);
            if let Some(s) = &t.saves {
                a.extend(["--saves".into(), crate::commands::golden_path(s, &gd)]);
            }
            let mut set: Vec<String> = t.set.iter().map(|s| crate::commands::golden_path(s, &gd)).collect();
            set.extend([format!("input.scenario={}", file.display()), "shots_from=scenario".into(), format!("debug.dlist=@0+{frames}"), "debug.seed=1".into(), "debug.rand=actor".into()]);
            for s in set {
                a.extend(["--set".into(), s]);
            }
            a.extend(ex.iter().cloned());
            a
        };
        let run_name = format!("check-{scene}");

        // (the reference: built and run once, kept under its lock)
        let t0 = Instant::now();
        let cache = main_checkout(&layout.root).join("work/statecmp");
        std::fs::create_dir_all(&cache).unwrap_or_else(|e| fail(format!("{}: {e}", cache.display())));
        let refdir = cache.join(&commit);
        let theirs = Layout { root: refdir.clone(), game: game.name.clone(), kind: Kind::Normal };
        // (a layout's work folder is the checkout's work/ once that exists: the reference's, after its checkout)
        let mut ref_run = theirs.run_dir(&run_name);
        let lock_path = cache.join(format!("{commit}.lock"));
        let lock = std::fs::OpenOptions::new().create(true).truncate(false).write(true).open(&lock_path).unwrap_or_else(|e| fail(format!("{}: {e}", lock_path.display())));
        if lock.try_lock().is_err() {
            println!("check: waiting for {} (another check or statecmp builds or runs this reference)", lock_path.display());
            lock.lock().unwrap_or_else(|e| fail(format!("{}: {e}", lock_path.display())));
        }
        // (the first line says what a kept capture must have been taken with)
        let want = format!("frames {frames}; {}\nscenario {}", scenario.trim_end().replace('\n', "; "), file.display());
        let current = std::fs::read_to_string(ref_run.join("check.txt")).ok().is_some_and(|s| s.lines().next() == want.lines().next()) && frame_files(&ref_run).len() as u64 >= frames;
        if current {
            println!("check: {scene}: the reference's capture ({}) is kept", ref_run.display());
            phases.push((format!("{scene}: reference"), "kept".into()));
        } else {
            reference_checkout(&layout.root, &refdir, &commit).unwrap_or_else(|e| fail(format!("check: the reference's checkout: {e}")));
            println!("check: {scene}: the reference's build ({}, {})", &commit[..12], theirs.work().display());
            std::fs::create_dir_all(refdir.join("work")).unwrap_or_else(|e| fail(e));
            std::fs::create_dir_all(theirs.work()).unwrap_or_else(|e| fail(e));
            ref_run = theirs.run_dir(&run_name);
            child(&refdir, &[vec!["build".into(), game.name.clone()], ex.clone()].concat(), &[], &theirs.work().join("check-build.log")).unwrap_or_else(|e| fail(format!("check: the reference's build failed: {e}")));
            let tb = secs(t0);
            let t1 = Instant::now();
            println!("check: {scene}: the reference's run");
            crate::shaders::dev(&layout.root, &config, &game.name, &theirs.game_dir()).unwrap_or_else(|e| fail(format!("check: the reference's shaders: {e}")));
            let _ = std::fs::remove_dir_all(&ref_run);
            let r = child(&refdir, &run_args(&run_name), &[], &theirs.work().join("check-run.log")).unwrap_or_else(|e| fail(format!("check: the reference's run: {e}")));
            if (frame_files(&ref_run).len() as u64) < frames {
                fail(format!("check: {scene}: the reference's run captured {} of {frames} frames: {r}", frame_files(&ref_run).len()));
            }
            if let Some(why) = scenario_failure(&ref_run) {
                fail(format!("check: {scene}: the reference's run is not in the check's state: {why}"));
            }
            std::fs::write(ref_run.join("check.txt"), &want).unwrap_or_else(|e| fail(e));
            phases.push((format!("{scene}: reference build"), tb));
            phases.push((format!("{scene}: reference run"), secs(t1)));
        }
        drop(lock);

        // (this checkout's run)
        let t2 = Instant::now();
        println!("check: {scene}: this checkout's run");
        crate::shaders::dev(&layout.root, &config, &game.name, &layout.game_dir()).unwrap_or_else(|e| fail(format!("check: the shaders: {e}")));
        let mine = layout.run_dir(&run_name);
        let _ = std::fs::remove_dir_all(&mine);
        // (--stress N: the run's own N threads spin, as other programs load the PC: debug.stress)
        let mut mine_args = run_args(&run_name);
        if stress > 0 {
            mine_args.extend(["--set".into(), format!("debug.stress={stress}")]);
        }
        let r = child(&layout.root, &mine_args, &[], &out.join(format!("{scene}-run.log"))).unwrap_or_else(|e| fail(format!("check: {scene}: the run: {e}")));
        let fb = frame_files(&mine);
        if (fb.len() as u64) < frames {
            fail(format!("check: {scene}: the run captured {} of {frames} frames: {r}", fb.len()));
        }
        // (a scenario line that failed, the capture's count of frozen frames passed before its line began among them:
        // the frames are then not the reference's state, and a comparison would name its differences as new)
        if let Some(why) = scenario_failure(&mine) {
            fail(format!("check: {scene}: the run is not in the check's state: {why} (the log is {})", mine.join("log.txt").display()));
        }
        phases.push((format!("{scene}: run"), with_wait(&secs(t2), &out.join(format!("{scene}-run.log")))));

        // (each frame against the reference's: the verdicts)
        let t3 = Instant::now();
        let _ = writeln!(report, "check {scene} against {} ({}): {frames} frames", reference, &commit[..12]);
        let mut by: std::collections::BTreeMap<&str, usize> = std::collections::BTreeMap::new();
        let mut new = 0;
        // (one process for all the frame pairs: each reads both executables' symbols once)
        let exe = std::env::current_exe().unwrap_or_else(|e| fail(e));
        let o = std::process::Command::new(exe)
            .args(["dlist", "diff", "--pairs", &frames.to_string(), "--rules", "--words", "--max", "100000"])
            .args(no_issuers.then_some("--no-issuers"))
            .arg(&ref_run)
            .arg(&mine)
            .output()
            .unwrap_or_else(|e| fail(e));
        if !o.status.success() {
            fail(format!("check: {scene}: dlist diff --pairs: {}", String::from_utf8_lossy(&o.stderr)));
        }
        let all = String::from_utf8_lossy(&o.stdout);
        let texts = pair_texts(&all);
        for (k, text) in texts.iter().enumerate().take(frames as usize) {
            let head: Vec<&str> = text.lines().filter(|l| l.starts_with("A ") || l.starts_with("rules:") || l.contains("not aligned")).collect();
            let _ = writeln!(report, "frame {k}: {}", head.join("; "));
            if text.contains("not aligned") {
                new += 1;
                failed = true;
                continue;
            }
            for d in text.lines().filter_map(parse) {
                match known(&d) {
                    Some(n) => {
                        *by.entry(n).or_default() += 1;
                        let _ = writeln!(report, "  {} known {n}: {}", d.kind, short(&d));
                    }
                    None => {
                        new += 1;
                        let _ = writeln!(report, "  {} NEW: {}", d.kind, short(&d));
                    }
                }
            }
        }
        if texts.iter().any(|t| t.lines().any(|l| l.starts_with("rules:") && l.contains(" order "))) {
            let _ = writeln!(report, "{scene}: rule order: draws that only traded places, and commute (docs/dlist.md): the picture tests say whether two at one depth show it");
        }
        phases.push((format!("{scene}: compare"), secs(t3)));
        let known_text: Vec<String> = by.iter().map(|(n, c)| format!("{n} {c}")).collect();
        let _ = writeln!(report, "{scene}: {new} new difference(s); known: {}", if known_text.is_empty() { "none".into() } else { known_text.join(", ") });
        failed |= new > 0;
    }
    for (n, why) in KNOWN {
        let _ = writeln!(report, "known {n}: {why}");
    }
    let _ = writeln!(report, "phases: {}", phases.iter().map(|(p, s)| format!("{p} {s}")).collect::<Vec<_>>().join(", "));
    let _ = writeln!(report, "CHECK: {}", if failed { "FAIL" } else { "PASS" });
    let file = out.join("check.txt");
    std::fs::write(&file, &report).unwrap_or_else(|e| fail(e));
    print!("{report}");
    println!("check: the report is {}", file.display());
    std::process::exit(i32::from(failed));
}

/// dlist diff --pairs' output cut into each pair's diff (the lines after its `pair k:` line)
fn pair_texts(all: &str) -> Vec<String> {
    let mut v: Vec<String> = Vec::new();
    for l in all.lines() {
        if l.starts_with("pair ") && l.contains(": ") && l.split_whitespace().nth(1).is_some_and(|k| k.trim_end_matches(':').parse::<u64>().is_ok()) {
            v.push(String::new());
        } else if let Some(t) = v.last_mut() {
            t.push_str(l);
            t.push('\n');
        }
    }
    v
}

/// The first failed line of a run's scenario (libs/src/ounce/ounce_Scenario.h's `scenario: FAIL` lines), if one failed
fn scenario_failure(run: &Path) -> Option<String> {
    let log = std::fs::read_to_string(run.join("log.txt")).ok()?;
    log.lines().find_map(|l| l.find("scenario: FAIL").map(|i| l[i..].to_string()))
}

/// A run folder's captured frames, in present order
fn frame_files(run: &Path) -> Vec<PathBuf> {
    let mut v: Vec<(u64, PathBuf)> = std::fs::read_dir(run.join("dlist"))
        .map(|d| d.filter_map(|e| e.ok()).filter_map(|e| Some((e.path().file_stem()?.to_str()?.parse().ok()?, e.path()))).collect())
        .unwrap_or_default();
    v.sort();
    v.into_iter().map(|x| x.1).collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn differences_parse_and_match_the_known_exceptions() {
        let shadow = "~ A#35 B#35 s2 l1 p0 disp 1,1,1 prog=5:1 | @2189 libs - in gsys::LocalShadowManager::CountLightVisibility<gsys::ColorCopyPass::DrawExposureSums from 0<x: ubo:5:1 +256 #1>+256 #2 @0x0: -46.1194>-46.1195";
        let d = parse(shadow).unwrap();
        assert_eq!(d.blocks, vec![("ubo:5:1".to_string(), 256, vec![0])]);
        assert_eq!(known(&d), None, "the player's local shadow is no known exception");
        let grid = "~ A#3 B#3 s5 l1 p34 draw tris 0 3 i1 b0 prog=0:1 | @9 libs - in gsys::DeferredLighting::Draw<gsys::ColorCopyPass::DrawLighting from 0<x: ubo:1:0 +13568 #1>+13568 #2 @0x11d8: 6.99>6.98; @0x12b0: 5.80>5.79";
        let d = parse(grid).unwrap();
        assert_eq!(d.blocks[0].2, vec![0x11d8, 0x12b0]);
        assert_eq!(known(&d), None, "the depth grid is no known exception");
        let fluid = "~ A#16 B#16 s2 l1 p0 disp 64,64,1 prog=5:1 | @1467 libs - in gsys::SimulateFluid<gsys::ColorCopyPass::DrawStartCompute from 0<x: ubo:5:0 +704 #1>+704 #2 @0x250: 1>2";
        assert_eq!(known(&parse(fluid).unwrap()), None);
        let camera = "~ A#4 B#4 s5 l1 p34 draw tris 0 3 i1 b0 prog=0:1 | @9 libs - in gsys::DeferredLighting::Draw<x from 0<x: ubo:1:0 +13568 #1>+13568 #2 @0x40: 1>2";
        assert_eq!(known(&parse(camera).unwrap()), None, "the main camera's matrices are no known exception");
        let point = "+ B#53 s5 l2>l1 p3 draw points 0 1 i1 b0 prog=0:4,1:6 tex=0:0='K' rt=d=- | @1673 game - in guest_run<gsys::DrawEndViewImages from f_802a9ed0+0x510<pass_end_view_images+0xc8";
        assert_eq!(known(&parse(point).unwrap()), Some("end-view-point"));
        let vfx = "~ A#566 B#566 s5 l1 p59 draw tristrip 0 4 i25 b0 prog=0:1 | @3174 libs - in nn::vfx::ParticleRenderer::DrawParticles<nn::vfx::Emitter::Draw from 0<x: args tristrip 0 4 i26 b0>tristrip 0 4 i25 b0; ubo:0:11 +464 #1>+464 #2 @0x16c: 121>65";
        let d = parse(vfx).unwrap();
        assert!(d.args);
        assert_eq!(known(&d), None, "the particles are no known exception");
    }

    #[test]
    fn pairs_output_is_cut_by_pair() {
        let all = "pair 0: a/1.bin b/1.bin\nA 3 commands, B 3\n~ x\npair 1: a/2.bin b/2.bin\nA 4 commands, B 4\n";
        let t = pair_texts(all);
        assert_eq!(t, vec!["A 3 commands, B 3\n~ x\n".to_string(), "A 4 commands, B 4\n".to_string()]);
    }
}

# Test OunceRecomp

How to check a change: the game-free checks, headless runs, the smoke test, a benchmark, a recorded session.
`ounce help` has every command's options, `--list-settings` the settings. What to run before a commit is in
[agents.md](agents.md#verify-a-change).

## Run the game-free checks

```sh
cargo test --manifest-path ounce/Cargo.toml                          # all: seconds, no dump
cargo test --manifest-path ounce/Cargo.toml -p ounce-tests frame::   # one module of ounce/tests
cargo test --manifest-path ounce/Cargo.toml -p ounce-lift --test abi # compiled C++ through the lifter
```

Most checks in `ounce/tests` cut a function out of a source file, put it into a small C or C++ fixture and run it. A rename
or a reshaped function can break a check far from your change: update the check in the same change rather than weakening
it. A new check is a `#[test]` in the module of its area, with the helpers of `ounce/tests/src/lib.rs`; a Python tool's stays
in Python (`ounce/tests/py`) with a one-line test in `python.rs`. A check must run without the game.

`abi` compiles for AArch64 with `clang` and `aarch64-linux-gnu-g++`, and links with `aarch64-linux-gnu-ld`: what is not installed is
left out, with a message (`-- --nocapture`). `ABI_SEED=<n>` makes other random signatures, `ABI_KEEP=1` keeps the programs.

They need `clang`, `python3` with `numpy` and `zstandard`, `spirv-val`, `spirv-opt` and `glslangValidator`. The tests of `libs/` run
under Meson: [libs](../libs/README.md#build-and-test).

## Make a test run

```sh
ounce run oot --headless --seconds <n> [--name <folder>] [--set NAME=VALUE ...]
```

The run writes `work/oot/runs/headless/` (or `--name`): `shots/`, `log.txt`, `timeline.txt`, `mem.txt`, and its own saves. The first
run of a build is cold (shaders, pipelines): run once more before you compare timings. Delete the screenshots once you
have looked at them; they reach gigabytes.

`--like work/oot/runs/<run>` takes an earlier run's settings and frame size: a window run differs from a headless one in the
options file, the frame size, sound, controllers and pacing.

A GPU reset ends every run beside it. After `VK_ERROR_DEVICE_LOST`, `journalctl -k` names the ring and thread that hung.

### Start in a scene

A *chiseled boot* skips the title menu and the opening: patched sequence graphs go straight into a map.

```sh
work/venv/bin/python -I tools/dump/make_chisel_overlay.py work/overlay/chisel_kokiri --route newgame --banc KokiriForest_Child
ounce run oot --headless --seconds 40 --set fs.overlay=$PWD/work/overlay/chisel_kokiri
```

`--route load [--slot N]` continues a save instead (`ounce run --saves <folder>` gives it one), `--start <name>` picks a start
position. A new game without its intro is at night: `--set game.hour=<H>[:MM]`. The new-game route saves, so run it
headless. Maps that work include `HyruleField_Child`, `HyruleField_Adult`, `KakarikoVillage_Child` and `InsideTheDekuTree`.

If you patch a game file by another way, raise its entry in the resource size table too (`tools/dump/rstb.py`): the game
sizes the file's heap from that table, and a larger file overflows it.

### Drive a scene with a scenario

A scenario is a text file of what the player does and what must hold afterwards, one command a line, timed in presents:
`--set input.scenario=<file>`, or a test's `scenario = "<file>"`. Examples are in `games/oot/scenarios/`. The commands are listed in
`libs/src/ounce/ounce_Scenario.h` (waits, presses, sticks, asserts on the effects' counts, `anchor`) and
`games/oot/patches/scenario.cpp` (OoT's: `where`, `teleport`, `time`, `equip`, `warp`, `effect`, `freeze`). Traps:

- `wait_until` has no time limit: a scenario that never gets there does not end.
- `effects` logs each emitter set's name, to find what an action makes.
- After a `teleport` the camera stays where it was: `press ZL` puts it behind Link, or what he does may be out of view, and
  its effects culled. A map's actor positions are in its banc (`tools/dump/byml.py`).
- `warp` wants the start of a door that leads there, as the name of a `StartPos` in the map's banc: `warp FireTemple FireTemple`,
  `warp DodongoCavern DodongoCavern_MountainTrailSide`. The doors have it as `NextStartPosName` in the banc on the other side.
  Without a start Link can fall out of the map for ever, never 60 presents in play. With a start no door uses (`EntrancePos`)
  he stands right, but the arrival event does not play, and the game refuses each event after it, the next `warp` too (which
  fails then). Follow it with `wait_until in_play`. A third word names the arrival event when it is not
  `Dm_SY_BancChangeArrive`: the door's `NextEventName`.
- After a `warp` the camera can stand right over Link, who is then not seen (Death Mountain Trail); a save loaded there shows
  him. Let him go a few steps before a picture.
- `freeze` stands the world still while it is drawn, for comparing frames; `freeze early` freezes two runs alike whatever their
  loads took.

The log names each step, each failure (`scenario: FAIL line N: <why>`) and the end (`scenario: done at present P`). The verdict fails
a run with a `FAIL` line or without its end.

## Run the smoke test

```sh
ounce test oot [--name <test>] [--set NAME=VALUE ...]        # without --name: kokiri and kokiri_outdoor
ounce test oot --name <test> --repeat 5 --against <commit>   # beside another build: the medians a side
```

The tests and the meaning of their keys are in `games/oot/tests.toml`. Golden data is in
`~/.local/share/ounce/oot/golden/<test>/`.

- A test has no limit in seconds: it ends soon after the last present its verdict needs. A hang (180 s without a present
  or a file read) or `max_presents` ends it with `stall (presents)`.
- It steps game time a fixed 1/60 s a frame and presents as fast as it can while the scene is settled
  (`pacing=settled`), so its frame rate and times are not comparable with a paced run's. Times are shown, never judged.
- A load takes the same presents on a busy PC (`debug.hold_loads`, `libs/include/ounce/ounce_LoadHold.h`): loader threads take work
  only at a frame's end. `load hold: still at work after a minute` most often names a loader that works on until a later
  frame has made something, which then needs a `WaitForRound` (`games/oot/patches/frame_time.cpp`).
- A scene that moves from its load's end on takes `anchor = "in_play"`; a scenario's last stand `anchor = "scenario"`, with the
  scenario's `anchor` line after the last `wait_until in_play`.
- To see whether a change alters what is drawn, use a test whose world stands still, `hyrule_field_still` or `dungeons`: one cell off is
  a failure there. In a moving scene the mist and Navi follow the load's length, which differs by a few presents from run to run
  (`hyrule_field`: up to 25 of 144 cells); it is for flicker, effects and crashes.
- A scenario with several loads takes its pictures itself: `freeze early 120` before each `warp`, `shot <name>` once it stands still, then
  `unfreeze` (`games/oot/scenarios/dungeons.txt`). The verdict's `loads:` line has the loads' lengths.

Open: in `hyrule_field_return` the second load takes two presents more in some runs, and Navi's path differs, so it can
fail; `hyrule_field_tiles_moved` shows the same change of her path. The cause is unknown.

### Read the verdict

`ounce test` prints a pass in short and a failure whole; all of it is in the run folder's `verdict.txt`, whose last line is
`VERDICT: PASS` or `VERDICT: FAIL (<reasons>)`:

| Reason | Means |
|---|---|
| `crash` | A `CRASH:` report or a `FATAL:` line: the summary, then `crash.txt` |
| `exit` | The game did not run to its end (the `EXIT` line says why) |
| `fatal` | A fatal log line that is not a crash |
| `stall (few shots)`, `stall (presents)` | The game stopped presenting, or hung or was given up before its last present; a slow run is no stall |
| `counts` | Draws a frame (0.8 to 1.25 of the goldens') or the vfx totals (their power of ten) out of the golden runs' range |
| `pictures` | A screenshot differs from every golden run's: its hash, or its colours in 8 or more of 144 cells |
| `loads` | A load of the scenario (from a `warp` until Link is in play) took over 10 % more presents than any golden run's |
| `flicker` | More presents that jump and come back than any golden run had |
| `glyph uploads` | More glyph uploads a frame than the test's `max_glyph_up` |
| `new errors` | Warning groups not in the test's `known.txt` |
| `scenario` | A `scenario: FAIL` line, or the scenario did not reach its end |

`--keep-shots` keeps the screenshots. When a run fails on a view the golden set lacks and its screenshots are right,
`--golden-kept` adds that kept run to the set.

### Read a crash

Read the run folder's `crash.txt` before the log, top down: the summary (what crashed and where, the `FATAL:` message, the
thread, the first host and guest frames); the host frames, where the first one in `libs/`, `runtime/` or
`games/<game>/patches/` is usually where to start; the guest frames (`f_<address>+offset`, its label); the registers and the memory at `x0`, `x1`, `x19`. `--core` keeps the system's core dump.
`--set debug.crash=segv@300` crashes on purpose.

### Re-record the goldens

The goldens are what every agent's test compares with, so record them from a build of one commit, never from a working
tree that holds someone's unfinished changes. Re-record them when a change alters what a test draws on purpose (in the
same series of commits, saying why), or when the verdict's `golden:` line names old builds.

```sh
git worktree add --detach work/wt/golden HEAD
mkdir -p work/wt/golden/ounce/target/release
cp ounce/target/release/ounce work/wt/golden/ounce/target/release/   # (ounce finds its checkout from where it lies)
cd work/wt/golden
./ounce/target/release/ounce build oot
./ounce/target/release/ounce test oot --name kokiri --golden-reset   # the set starts anew
for i in 1 2 3 4 5 6 7; do ./ounce/target/release/ounce test oot --name kokiri --golden; done
cd - && git worktree remove --force work/wt/golden
```

Navi flies about and the camera drifts while Link stands: kokiri needs about eight golden runs to hold each of Navi's
paths, kokiri_outdoor four. Two were not enough. `--golden-reset` keeps the old `golden.json` and `known.txt` as
`*.before-reset`. Then run `ounce test oot` from your checkout: its `golden:` line names the build, with no `-dirty`.

## Benchmark a scene

```sh
ounce run oot --headless --seconds 110 --bench 600 --set fs.overlay=<overlay folder>
ounce profile oot [--scene <name>]... [--shaders]      # CPU by part and GPU by pass, games/oot/profile.toml's scenes, the 3D at 150%
ounce profile oot --set debug.pass_counters=1          # the GPU's hardware counters by pass instead: passcounters.csv in the run's folder
```

The game steps exactly 1/60 s a frame and presents as fast as it can; measuring starts once the scene has been settled for
60 frames. `bench.csv` has a row a frame.

`python -I tools/launch_time.py work/oot/runs/<name>` says when gameplay began and when it was playable. RADV ends an RGP
capture at a window's present, so take one in a window: `MESA_VK_TRACE=rgp`, `MESA_VK_TRACE_TRIGGER=<file>`, and create that file
in the scene you want.

## Record and replay a session

```sh
ounce run oot --record <name>
ounce run oot --replay <name> --headless --seconds <n> [--set <switch>=1]
```

The recording is in `~/.local/share/ounce/oot/rec/<name>/`: the saves it started from and `input.rec` (the settings, the window's
size, the input keyed by game frame). The game takes the title and its menus for a part of the first map load, so what is
pressed there is not replayed: start the recorded game in a scene. `grep "hid: replay" log.txt` compares the camera with the
recording's.

A replay does not hold everything: the game seeds some values from the clock or thread timing, and what streams in
arrives at another frame.

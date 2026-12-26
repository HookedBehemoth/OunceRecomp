# Test OunceRecomp

This page shows you how to check a change: the game-free checks, and runs of the built game (a headless
run with screenshots, the smoke test, a benchmark, a recorded session, and a profile). Read it before you land a
change.

## Run the game-free checks

These need no dump. Every check must run without the game: a run in the game is something you do locally and report.
To run them all, run:

```sh
cargo test --manifest-path ounce/Cargo.toml
```

This runs the lifter's and the builder's unit tests and the checks in `ounce/tests`, in parallel. To run some checks
only, name part of their path, for example `cargo test --manifest-path ounce/Cargo.toml -p ounce-tests frame::`.

`ounce/tests` holds one test binary with a module per area:

| Module | What it checks |
|---|---|
| `audio` | The mixer's deadline, the output section, the voices' filters and wave buffers, which SDL the sound loads |
| `frame` | Frame pacing above 60 fps, the benchmark mode, the movie count, the widescreen shapes, DLSS's camera math |
| `input` | Key bindings, rumble, motion, the mouse camera, the sticks' rest, headless shutdown |
| `nvn` | The NVN layer's pools, buffers, textures and host tables, the render-target pool's size, host copies into guest memory |
| `os` | The operating-system layer, the guest FPCR, `setjmp` calls, threads' cores, mutexes and multi-waits, the file system's links |
| `renderer` | The claims' regions, strict mode, the register-pressure pass, Sirit's SPIR-V, the translator's subgroup IR operations |
| `host_reads` | What the host reads of the guest context against what its patch declarations say |
| `source` | Rules read from the source text, such as UTF-8 paths |
| `python` | The Python tools' own tests (`ounce/tests/py`) and a byte-compile of every tracked Python file |

Most checks read source text: they cut a function out of a source file, put it into a small C or C++ fixture
(`ounce/tests/fixtures`) and compile and run it. A rename or a reshaped function can break a check far from your change.
Update the check in the same change rather than weakening it.

The checks need `clang` and `clang++` (or `CC` and `CXX`), `python3` with `numpy` and `zstandard`, `spirv-val`, and
`glslangValidator` with `spirv-opt` for one stage of the register-pressure check. A missing tool fails the check that
needs it. The SPIR-V headers are `OUNCE_SPIRV_HEADERS`, by default `third_party/SPIRV-Headers/include`.

To add a check, add a `#[test]` to the module of its area. Use the helpers in `ounce/tests/src/lib.rs` to cut source
text, compile a fixture, and run it. A check of a Python tool stays in Python, in `ounce/tests/py`, and gets a
one-line test in `python`. Keep checks fast: the whole run takes seconds.

The tests of `libs/` run under Meson, not cargo: see [libs](../libs/README.md#build-and-test).

## Run the game

All runs need a build ([Development guide](development.md)) and the dump. Everything a run writes is made from the
game and stays on your PC.

### Share the PC

Pass `--exclusive` to `ounce run` and `ounce test`. Do not wrap `ounce` in `flock`. The lock lets two game runs go
at once (`limits.run_slots`, default 2): a test run uses about 1.3 CPU cores and 6 ms of the GPU a frame at 60 fps, so
two fit. A build, a benchmark (`--bench`, `ounce profile`), a Superluminal capture, the recording of golden runs and a
test with `alone = true` take the whole PC instead, and one waiting for the whole PC goes before runs that come after
it. A run also waits until the memory it needs is free, beside what the run in the other slot may still grow to: its
test's golden peak RSS plus `limits.run_mem_margin_gb` (default 2), else `limits.run_mem_gb` (default 8).

Two games from one build share its renderer caches beside the executable (the programs, the compute programs, the
shader object binaries): the first keeps them, the other reads them as their index names them and keeps nothing it
makes.

A GPU reset ends every run beside it. After `VK_ERROR_DEVICE_LOST`, `journalctl -k` names the ring and thread that hung;
`ounce run` prints the kernel's GPU reset lines itself.

### Make a test run

To run the build headless and muted, run:

```sh
ounce run oot --headless --seconds <n> --exclusive [--set NAME=VALUE ...]
```

The run writes `work/oot/runs/headless/` (`--name` picks another folder): `shots/` (a screenshot every `--shots`
presents, default 300), `log.txt`, `stdout.txt`, `timeline.txt` (second, presents, RSS) and `mem.txt` (free and shared
memory). A headless run keeps its saves in the run folder. `--build <folder>` runs a player's game folder (one
made with `ounce build <game> --out <folder> --dump <dump>`) with its own `romfs/`. `--set` passes a switch to the game
([Switches](switches.md)).

The first run of a build is cold: shaders and pipelines are prepared. Run once more before you compare timings.
Delete the screenshots once you have looked at them; they reach gigabytes.

### Read a crash

When the game crashes (a fault, `abort()`, or a fatal error of the runtime or libs), the runtime writes one crash
report into `log.txt` as `CRASH:` lines, after the `FATAL:` line of a fatal error: what and where, the host stack, the
thread, its guest registers and frame chain. One thread reports; others that crash meanwhile wait, and the report's
last line counts them. Every `std::abort()` in libs says why first (`engine::Fatal`).

After the run, `ounce run` and `ounce test` write the run folder's `crash.txt`:

- the host frames from the faulting one on, symbolized: the function, then `file:line` from the checkout's root
  (`libs/`, `runtime/`, `hrhost/`, `games/<game>/patches/`), inlined frames under the frame they are inlined into;
- the guest frames: each address of the lr chain as the lifted function that holds it (`f_<address>+offset`), its label
  and note from `games/<game>/labels.txt`, and `[replaced by a PATCH_FUNC]` when a patch replaces that function;
- the code pointers in the registers, the guest registers, and the memory they point to.

Its first lines, up to the first empty one, are a summary, which `ounce test`'s verdict prints. Read that before the
log. A crash ends the game at once: a run turns off the system's core dump, which took ten seconds and more for the
game's address space (and a run timed by `--seconds` stopped it first, as if nothing had happened). `--core` keeps the
dump (`coredumpctl list`). To check the report itself, crash on purpose with `--set debug.crash=segv@300` (or `abort`,
`fatal`, `threads`: [Switches](switches.md)).

### Start in a scene

The title menu and the opening take minutes. A *chiseled boot* skips them: patched sequence graphs go straight into a
map. To make one and run it, run:

```sh
work/venv/bin/python -I tools/dump/make_chisel_overlay.py work/overlay/chisel_kokiri --route newgame --banc KokiriForest_Child
ounce run oot --set fs.overlay=$PWD/work/overlay/chisel_kokiri
```

`--route load [--slot N]` continues a save instead, `--start <name>` picks a start position, and `--skip-title` and
`--skip-fades` cut the title movie and the loading fades. A new game without its intro is at night; run it with
`--set game.hour=<H>[:MM]` to set the clock once the player is in play (no overlay sets it: a cut of the intro's boot
event, the only event that sets the clock, keeps the player in that event, so he never takes input). The new-game
route saves, so run it headless, with the run's own saves. Maps that work include `KokiriForest_Child`, `HyruleField_Child`,
`HyruleField_Adult`, `KakarikoVillage_Child` and `InsideTheDekuTree`.

The tool raises the game's resource size table entry of every file it makes larger. If you patch a game file by
another way, raise its entry too (`tools/dump/rstb.py`): the game sizes the file's heap from that table, and a
larger file overflows it.

### Drive a scene with a scenario

A scenario is a text file of what the player does and what must hold afterwards, one command a line, timed in presents
(`libs/src/ounce/ounce_Scenario.h`). Run it with `--set input.scenario=<file>`. While it runs, it alone drives the game. To start
from a save, give the run a folder that holds `save/` (and `temp/`, `cache/`) with `--saves <folder>`, such as a
recording's `user/`, and an overlay of the load route (`make_chisel_overlay.py --route load --slot 0 [--banc <map>]`).

```sh
ounce run oot --headless --seconds 40 --exclusive --saves ~/.local/share/ounce/oot/rec/usersave_now/user \
  --set fs.overlay=$PWD/work/overlay/kokiri_load --set input.scenario=$PWD/games/oot/scenarios/grass_cut.txt
```

| Command | Does |
|---|---|
| `wait_until in_play [<n>]` | Waits until Link is in play (no map loading, no event playing), for n presents in a row. It has no time limit: a scenario that never gets there does not end |
| `wait_until settled [<n>]` | Waits until the scene is settled (Link in play, no load, no texture, shader, file or resource work: what streams in has come), for n presents in a row; no time limit either |
| `wait_until frozen <n>` | Waits until the world has stood still (`freeze`) for n game frames, so that what still moves a share a frame while frozen (the vfx state's wind phase, the casters' bones) has moved as often in every run; a failure when it stood still longer already as the line starts |
| `wait <n>` | Waits n presents |
| `press <button>[+<button>...] [<n>]` | Holds the buttons for n presents (6 by default), then lets go for one |
| `hold <buttons>`, `release <buttons> \| all` | Holds buttons until they are released |
| `stick L\|R <x> <y> [<n>]` | Puts a stick at x, y (-1 to 1, y up); with n, for n presents, then back at rest |
| `repeat <n>` ... `end` | The lines between, n times |
| `mark` | The counts start again from 0 |
| `assert <count>[[<effect>]] <op> <n>` | A count since the start or the last `mark`. The counts are libs' vfx: `sets_created`, `sets_drawn`, `renderer_draws`, `particles`, `stripes`, `computes` (a compute emitter queued for its frame's dispatch: once a frame while its set lives). `[<effect>]` counts only the emitter sets whose name starts with it. `<op>` is one of `> >= < <= == !=` |
| `log <text>` | Writes the text to the log |
| `effects` | From now on, logs each emitter set's name the first time one is made, to find what an action makes |
| `anchor` | The shots' anchor of a test with `anchor = "scenario"` (`shots_from=scenario`): its shots count from the next present. Only the first one counts |

The buttons are `A B X Y L R ZL ZR PLUS MINUS LS RS LEFT UP RIGHT DOWN`. In OoT, Y swings the sword. Any other command
goes to the game, which takes it while it updates Link (`games/oot/patches/oot_scenario.c`):

| OoT command | Does |
|---|---|
| `where` | Logs Link's position |
| `teleport <x> <y> <z>` | Moves Link there. A map's actor positions are in its banc (`Banc/<area>/<map>_{Static,Dynamic}.bcett.byml.zs`, `tools/dump/byml.py`). The camera stays where it was and follows him only slowly: follow a teleport with `press ZL` to put it behind him, or what he does may be out of view (and its effects culled) |
| `time <h>[:<mm>]` | Sets the time of day |
| `terrain_free <share>` | (test-only) The share of the terrain stream's memory under which the game frees the tiles it has released (0.1): near 1, the stream's heap is compacted all the time, and the tiles in view move ([terrain tiles](direct/terrain-texels.md)) |
| `equip <slot> <item>` | Puts the item on an equipment slot, e.g. `equip Weapon Weapon_Sword_Kokiri`. It does not check that the save owns it |
| `warp <map> [<start>]` | Changes the map as an entrance does, e.g. `warp InsideTheDekuTree Entrance` (the start is a StartPos's `Name` in the banc; without one Link can land out of bounds). Follow it with `wait_until in_play` |
| `effect <set> [<x> <y> <z>]` | Makes an emitter set by name, at Link or at that place |
| `freeze [early [<n>]]`, `unfreeze` | (test-only) The world stands still from the next frame on, while it is drawn: the two frame steps and the gsys system task's step are 0, the WorldMgr does not update (time of day, palette, wind), the game cameras' views stay as they were handed over first, the foliage's frame count and the pre-actor display set's timer are held and the stack bytes some block writers upload unwritten are zeroed (`deviations.tsv` world-freeze); `unfreeze` lets it go on. `freeze early` stands it still from the frame after Link's n-th update in play in a row after a map load (10; the run's first load counts; a load or an event between counts again: the load's arrival event, which starts 4 or 5 updates in, never ends frozen), and holds the gsys system task's clocks and the pre-actor display set's timer from the run's start until 4 frames before it (counted in frames) and the WorldMgr until it (its 30th frozen frame updates it once, as a reset with no time step: the environment at its targets, as after a load, at the save's time of day; not the first, whose palette would take the shading analyzer's average C of the frames since the load), and the exposure reads the eye adaptation's averages as 1 from the run's start, so that two runs freeze alike whatever their loads took. For comparing frames of one run and of two ([dlist.md](dlist.md)) |

The log names each step as it starts (`scenario: line N at present P: <command>`), each assert that held, each failure
(`scenario: FAIL line N: <why>`: an assert that did not hold, or a game command refused), and the end
(`scenario: done at present P: <a> asserts held, <f> failed`). A malformed file stops the game at its start.

A smoke test runs a scenario with `scenario = "<file>"` (in `games/<game>/scenarios/`) and starts from a save with
`saves = "<folder>"` (`{golden}` is its golden folder). The verdict fails a run with a `FAIL` line, and one whose
scenario did not reach its `done` line. It never records either as a golden run.

### Run the smoke test

The smoke test answers one question: did anything break? It stands in one scene and prints a verdict of about ten
lines. The tests are in `games/<game>/tests.toml`; each names its length and its settings, and a test that starts in a
scene keeps its overlay beside its golden data. `ounce test <game>` runs the file's default tests in turn: for OoT,
Link's house (`kokiri`) and the bridge out of Kokiri Forest (`kokiri_outdoor`, where grass and ivy are drawn).

1. Once per build, with no switches, record a golden run of each test. Record two or three for a scene that moves
   while you stand still. To record a clean set, see [Re-record the goldens](#re-record-the-goldens).

   ```sh
   ounce test oot --name <test> --golden --exclusive
   ```

2. Run the test, with or without switches:

   ```sh
   ounce test oot [--name <test>] --exclusive [--set NAME=VALUE ...]
   ```

The verdict fails a run that crashed: a `CRASH:` report or a `FATAL:` line in its log. It prints the summary of the
run's `crash.txt` ([Read a crash](#read-a-crash)). It also fails a run that did not run to its time (`EXIT`: the game
exited, or a signal ended it, before `--seconds`). Then it lists fatal log lines, screenshots whose perceptual hash differs from every golden run's by more than 12
of 64 bits or whose colours differ in 8 or more of 144 cells (a 16 x 9 thumbnail, a cell off by more than 12 in a
channel), single-present glitches, rough numbers beside the golden run's (frame rate, replay times, memory), the
counts beside the golden runs', and warning groups that are not in the test's `known.txt`. A run that crashed or ended
early is never recorded as a golden run.

The counts line holds what the game drew:

- `draws`: the renderer's draws a frame, from its `direct: draws a frame: <n> drawn` line every 600 presents (the
  median of the last four). Below 0.8 of the golden runs' least or above 1.25 of their most fails (`COUNT`).
- The vfx totals: emitter sets created and drawn, renderer draws, particles and stripes drawn, from libs' `vfx count:`
  lines. Each total is logged only when it reaches the next power of ten, so only its power of ten is compared. None
  where every golden run has some fails, and so does more than one power of ten outside the golden runs' range: effects
  gone, an emitter that emits nothing, or one that runs away.

Golden runs recorded before the counts have none; the line says so and nothing fails. The `golden:` line names the
builds the golden runs were recorded with.

The numbers line also gives the frame cost, which the frame-rate cap hides. Every test runs with `debug.gputime`.

- `cpu_ms`: the process's CPU time a frame.
- `cpu_top_ms`: the busiest thread group's CPU time a frame.
- `sender_ms`: the renderer's sender thread's CPU time a frame.

  These three come from the runtime's `cpu:` line, every 600 presents.
- `gpu_ms`: the GPU's busy time a frame, from the `gputime:` timestamps.
- `glyph_up`: OoT's glyph uploads a frame, from the `assets: glyphs` line every 600 presents.

Each is the median of the run's last four values, as fps is. The times follow the PC's load, so they are only shown beside
the golden run's and no verdict depends on them. To hold a build's cost against another's, run both side by side, so
that a load meets both: `ounce test oot --name options_menu --repeat 5 --against <commit> --set pacing=on` prints each
side's medians. `max_glyph_up` bounds the glyph uploads a frame, a count, the same on a busy PC (`GLYPHS`). `cells_bad` is
how many of a shot's 144 cells off are a failure (8 without it): 1 in `hyrule_field_still`, whose world stands still. OoT's `options_menu` test opens the Options screen, moves the
focus so the help line changes, and stands idle; it bounds its glyph uploads. It is not a default test: run it with
`--name options_menu`.

A test steps game time a fixed 1/60 s a frame (`input.fixed_step`, which `tests.toml` must set) and ends soon after the last
present its verdict needs: the latest of its last shot compared (`smoke_last`, from the shots' anchor for an anchored test),
the flicker check's last present, its scenario's end and the golden runs' last counts line (the numbers and the draws'
median are read from the lines up to it, the lines both have). The game stops there (`stop_at`, `stop_anchor`,
`stop_scenario`, [Switches](switches.md)), however long the PC takes to get there: no test has
a limit in seconds. A run ends sooner in two cases, both `stall (presents)`: it hung (no present and no file read for 180 s,
from the log's `progress:` lines), or it reached the test's `max_presents` and what it ends on had not come (Link in play,
its scenario's anchor or end). It presents as fast as the PC allows while the scene is settled and at the
display's pace otherwise (`pacing=settled`: Link in play, no load, no texture, shader, file or resource work; the log
says how many presents of each 600 were unpaced and what held the others), so the boot, a load and an event take the
presents they take in a paced run, and the rest are the same frames, sooner. `--set pacing=on` paces the whole run.
Its `fps` and frame cost are its own, not comparable with the paced golden runs'. A run that ends sooner than the
golden runs may miss a vfx total's last power of ten, which the comparison allows. The test compares the
screenshots from `smoke_skip` through `smoke_last`, a present every run reaches, so every run compares the same shots;
later shots are reported as not compared. Things move while the player stands still (Navi flies about), and the boot can
take a present more or less. `smoke_window` lets a shot match any golden shot up to that many presents away.

In such a run a load takes the same presents on any PC, busy or not (`debug.hold_loads`, on by default;
`libs/include/ounce/ounce_LoadHold.h`): the game's loader threads take work only at the end of a frame, and the next
frame's game logic starts once they are all idle. Logic that waits for a load in the middle of its frame gets it there.
The game's clocks stand still meanwhile. A loader that is still at work after a minute ends the run with an error that
names it (`load hold: still at work after a minute: ...`): most often one that works on until a later frame has made
something, which then needs a `WaitForRound` (`games/oot/patches/frame_sleep.c`). A loader that sleeps between two looks
for its work looks again when the other loaders have come to rest, not by the clock. Sound, movies and the network keep
the PC's time.
Open: in `hyrule_field_return` the second load takes two presents more in some runs, and Navi's path differs, so it can
fail (one run had 17 cells off). `hyrule_field_tiles_moved` shows the same change of Navi's path. The cause is unknown.

A test with `anchor = "in_play"` counts its presents from the load's end instead: the run takes its shots from the
first present after the game's patches report Link in play (`shots_from=in_play`, [Switches](switches.md)), each named
by its present counted from there, and `smoke_skip`, `smoke_last` and `smoke_window` count the same way. Its verdict's
pictures line names the present the shots count from. Use it for a scene that moves from its load's end on, the same way
in every run, and give the test `input.fixed_step=60` too, so that a present is the same game time on a busy PC.
OoT's `kokiri` does: Navi flies one of a few paths from the load's end, each at the same present after it in every run,
while the load ends at presents 360 to 425; counted from present 0, a shot caught her at another point of a path than
any golden shot, and the test failed in about half the full verifies, where it runs beside another test. The anchor
moves the shots and the draws' median (read from the lines after the anchor, not a scene still streaming in before it); the other counts are totals of the whole run, and `flicker_from` counts from present 0.

A scenario test whose shots show its last stand, after loads whose length varies, takes `anchor = "scenario"`: its
scenario's `anchor` command marks the shots' anchor (`shots_from=scenario`), and the shots count from the present after
it as above. Put it where the stand begins, after the last `wait_until in_play` (or the press that turns the camera),
so that shot N is N presents of game time into the stand whatever present the loads ended at. `ounce test` refuses
such a test whose scenario has no `anchor`.

The flicker check catches a layer that is missing or wrong for one present at a time, which shots every 120 presents
miss. A test that sets `flicker_from=<present>` ([Switches](switches.md)) has the renderer write a 16 x 9 brightness
map of each of the 600 presents from there. A glitch is a present that jumps against the present before it and
comes back at the one after: by more than 1.5% of the whole frame, or by more than 12 grey levels in 4 or more cells.
The verdict prints `flicker: N single-present glitches` and fails when N is more than any golden run had. It ends with `VERDICT: PASS` or `VERDICT: FAIL (<why>)`, and `ounce test` exits with 1 on a
failure. Read the verdict, not the log. The colours catch a layer that goes without changing the
picture's shapes, such as Kokiri's grass, which the hash misses; golden runs recorded before the thumbnails have none
and are compared by hash only. `--keep-shots` keeps the screenshots, and `--golden-reset` starts the golden
set anew. When a run fails on a view the golden set lacks (the scene moved another way) and its screenshots are right,
`ounce test <game> --golden-kept` adds that kept run to the set without a new run. The golden data is in `~/.local/share/ounce/<game>/golden/<test>/`.

### Re-record the goldens

The goldens are what every agent's test compares with, so record them from a build of one commit, never from a working
tree that holds someone's unfinished changes. Re-record them when a change alters what a test draws on purpose (in the
same series of commits, saying why), or when the verdict's `golden:` line names old builds. A golden run must not have
crashed or ended early: the verdict refuses to record one that did.

```sh
git worktree add --detach work/wt/golden HEAD
mkdir -p work/wt/golden/ounce/target/release
cp ounce/target/release/ounce work/wt/golden/ounce/target/release/   # (ounce finds its checkout from where it lies)
cd work/wt/golden
./ounce/target/release/ounce build oot --exclusive
./ounce/target/release/ounce test oot --name kokiri --golden-reset --exclusive   # the set starts anew
for i in 1 2 3 4 5 6 7; do ./ounce/target/release/ounce test oot --name kokiri --golden --exclusive; done
./ounce/target/release/ounce test oot --name kokiri_outdoor --golden-reset --exclusive
for i in 1 2 3; do ./ounce/target/release/ounce test oot --name kokiri_outdoor --golden --exclusive; done
cd - && git worktree remove --force work/wt/golden
```

`--golden` and `--golden-reset` take the whole PC under `--exclusive`: golden runs are recorded with no run beside them.

Navi flies about and the camera drifts while Link stands, so a shot differs from run to run: kokiri needs about eight
golden runs to hold each of Navi's paths, kokiri_outdoor four. Two were not enough. A test with
`--name` (`kokiri_menu`, `market`, `options_menu`) is re-recorded the same way when `ounce verify --level full` fails
it on old goldens.

`--golden-reset` keeps the old `golden.json` and `known.txt` beside the new ones as `*.before-reset`. Then run
`ounce test oot --exclusive` from your checkout: its `golden:` line names the build `v0.9-<n>-g<commit>`, with no `-dirty`.

### Benchmark a scene

To measure frame times, run:

```sh
ounce run oot --headless --seconds 110 --bench 600 --exclusive --set fs.overlay=<overlay folder>
```

The game steps exactly 1/60 s a frame and presents as fast as it can, so two runs simulate the same game time whatever
their speed. Measuring starts once the scene has been settled for 60 frames in a row: Link in play, no load, no
shader or texture work pending, no file reads. The summary gives when the scene was ready, the frames' mean, median,
p99 and maximum, draws a frame, and CPU seconds by thread group. The run folder's `bench.csv` has a row per frame.

The `vk: <n> presents, <x> fps` line in any run's log gives the frame rate of an ordinary run.

To measure many scenes at once, with the CPU and GPU time split by part and by pass, see
[Profile scenes](development.md#profile-scenes).

### Record and replay a session

To record, run `ounce run oot --record <name>`. The recording is in `~/.local/share/ounce/<game>/rec/<name>/`: `user/`
holds a copy of the save folder's `save/`, `temp/` and `cache/` as the game started, and `input.rec` everything the
game was given that a player decides (format 3, libs/src/ounce/ounce_InputRecording.h):

- the settings of the session (the options file's and `--set`'s, but a run's own such as `shots` or `input.*`) and
  the window's size, in its first line; the window's resizes;
- the pad state (buttons and both sticks, after the key and mouse mappings), the six-axis states of a gyroscope, and
  the mouse's motion the native mouse camera takes.

While recording or replaying, game time steps a fixed 1/<cap> s a frame (`input.fixed_step`): a frame slower than the
cap slows the game down instead of taking a larger step, because the real-time step follows the clock, which no replay
can match. Every input is keyed by the game frame it is read in (the game's clock), not counting the frames of a map
load, and the game gets one state a frame: a load that takes longer in the replay does not shift the input.

The title and its menus are part of the first map load for the game, so what is pressed there is recorded but not replayed: the
replay stays at the title. Start the recorded game in a scene (a mod or `fs.overlay` with the scene's `Sequence/` files).

To replay it headless, run `ounce run oot --replay <name> --headless --seconds <n> --exclusive [--set <switch>=1]`.
The replay takes the recording's settings and window size. Every 60 frames the recording keeps the player camera's
yaw and pitch, and the replay compares its own: `grep "hid: replay" work/oot/runs/headless/log.txt` shows the checks
(`replay check at read <n>: <k> of <m> states as recorded`), the first differences (`DIFFERS`) and where the replay
ended. A recording of format 2 (pads only, by the read's number) still replays, with a note.

What a replay cannot hold: the game seeds some values from the clock or thread timing (a camera value differed between
two replays from their start), and what streams in while it plays (textures, map parts) arrives at another frame.

For short scripted input, set `input.script` ([Switches](switches.md#drive-the-game-with-scripted-input)); `GYL`,
`GYR`, `GYU` and `GYD` turn a synthetic gyroscope (half a turn a second about the up axis, or tilted).

### Run headless with a window session's settings

A window run (`ounce run oot`) and a headless one differ in more than the window: the options file (the window run
reads the game folder's `ounce_options.ini`, a headless run an empty one of its own), the frame size (a window run's
frame follows the window, 1280x720 at first, in a picture of the screen's size; a headless one is 1920x1080), sound, the
controllers and the display's pacing. To run headless with the settings and frame size of an earlier run, run:

```sh
ounce run oot --headless --seconds <n> --exclusive --like work/oot/runs/play [--set <switch>=1]
```

`--like` reads that run's `log.txt`: the settings it names (`settings: <key> = <value> (the options file)` or
`(--set)`), its frame size at the start as `window_size` and its later sizes as `debug.resize`. A `--set` given beside
it wins.

### Profile the CPU

- **Threads and stacks:** use a system profiler.
- **Launch time:** `python -I tools/launch_time.py work/<game>/runs/<name>` says when gameplay began and when it was
  playable.

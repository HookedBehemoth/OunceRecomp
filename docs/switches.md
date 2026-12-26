# Settings

Every setting is in one table, `libs/include/ounce/ounce_Settings.h`, with its default, its choices and what it does. The game prints it:

```sh
"work/oot/game/Ocarina of Time" --list-settings
```

- **User settings** are kept in `ounce_options.ini` beside the game (or `--options <file>`), a `<key>=<value>` a line; the Options screen
  shows some and writes changes back.
- **Dev settings** are given as `--set <key>=<value>` only (`ounce run` and `ounce test` pass it through) and never kept. `--set` also sets a
  user setting for one run.
- A value the setting does not take stops the start when it comes from `--set`; from the file it is reported and left out. The
  log's first lines name every setting that is not at its default.
- A headless run, a test and a replay get an options file of their own, so they never change yours.

## The ones to reach for first

| Setting | For |
|---|---|
| `fs.overlay=<folder>` | Patched game files before the RomFS (a [chiseled boot](testing.md#start-in-a-scene)) |
| `input.scenario=<file>` | A scene driven by a [scenario](testing.md#drive-a-scene-with-a-scenario) |
| `debug.validation=1`, `debug.strict=<present>` | The Khronos validation layer; any message from then on ends the run |
| `debug.dlist=<present>[+<frames>]` | What the GPU was asked to draw ([dlist.md](dlist.md)) |
| `debug.dump=<present>` | Every pass's targets of that frame as PNGs |
| `debug.marks=1`, `debug.fault=1` | A lost device: the unfinished draws, the addresses bound and unbound |
| `debug.logall=1`, `debug.log<part>=1` | The detailed log lines |
| `debug.seed=<u32>` | A deterministic run for captures |
| `debug.watch=<expression>:<bytes>` | Who changes guest memory |

## Scripted input

`input.script=2:A,5.5:LUP/1500,9:ZL+R`: `<seconds>:<button>[+<button>...][/<ms>]`, 200 ms unless given. The buttons are
`A B X Y L R ZL ZR PLUS MINUS LS RS LEFT UP RIGHT DOWN`, the sticks at their edge `LUP LDOWN LLEFT LRIGHT RUP RDOWN RLEFT RRIGHT`, a synthetic
gyroscope `GYL GYR GYU GYD`. `input.live=<file>` reads such lines while the game runs.

## Read the log

Every line starts with `[hos <seconds> p<present> <thread>]`. The first names the build, with a hash of the sources.

- `FATAL: the game threw a C++ exception of type <name> from <address>`: lifted code cannot unwind
  ([lifter-output.md](lifter-output.md#fibers-and-c-exceptions)).
- A line naming an unimplemented import or NVN proc: [patches.md](patches.md#calls-that-stop-the-game).
- `ring owner: ring N pushed by <A> and <B>`: a second thread wrote one of the game's per-core rings, which the game updates
  without a lock: the host's threading broke the game's assumption.

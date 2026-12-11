# Rules for agents

This page lists the rules an agent follows when it builds, runs or tests a game. They keep agents from running out the
PC's memory or resetting the GPU under each other.

- Build, run and test with `--exclusive`: `ounce build <game> --exclusive`, `ounce run <game> --headless --seconds N
  --exclusive`, `ounce test <game> --exclusive`. It waits for its turn, and says who holds the PC every 30 seconds.
- Never wrap `ounce` in `flock` or `systemd-run`. `--exclusive` takes the lock itself, and an `--exclusive` build runs in
  a memory-capped scope (`limits.build_mem`, or `--mem <size>`). An `ounce` started under an outer `flock` of the lock
  stops with an error instead of waiting for ever.
- The lock hands out the PC in two ways. A build, a benchmark (`run --bench`, `profile`), the recording of golden runs
  and a test that must run alone (`alone = true` in `tests.toml`) take the whole PC: nothing runs beside them. Other
  game runs (`run`, `test`, `twin`, `coverage`) take one of two run slots (`limits.run_slots`), so two can run at
  once. One waiting for the whole PC goes before runs that come after it. Before it starts, a run also waits until the
  memory it needs is free: its test's golden peak RSS plus `limits.run_mem_margin_gb` (2), or `limits.run_mem_gb` (8)
  without one, beside what the run in the other slot may still grow to.
- Run games headless and muted (`--headless`), with a time limit (`--seconds`), and read the verdict of `ounce test`,
  not the log.
- Work in your own worktree, made with `git worktree add work/wt/<name> -b wt/<name>`. It needs no links: the
  config, the object cache and the data folder are outside the checkout, and its first `ounce build` copies the main
  checkout's texture store by itself.
- To land a branch, rebase it onto the branch you work for and fast-forward that branch to it:

  ```sh
  git -C work/wt/<name> rebase <branch>
  git merge --ff-only wt/<name>
  ```

## Verify a change

`ounce verify <game> --level <level> --exclusive` runs the checks a change must pass before it lands. It ends with
`VERIFY: PASS` or `VERIFY: FAIL (<n> step(s))` and a table of the steps, written to `work/<game>/verify.txt`. Each step
takes the machine's lock for itself, so verify never holds the lock between steps. The smoke tests run two at a time
(one per run slot), the longest first; a test that must run alone runs by itself. Each smoke test's output goes to
`work/<game>/verify-<run folder>.log` and is printed when it ends. A smoke test that ends in `VK_ERROR_DEVICE_LOST` (a
GPU reset ends every run on the GPU, the one beside it too) runs once more, and verify says so. The levels add up:

| Level | Runs | About |
|---|---|---|
| `quick` | the game's build; libs' unit tests (`meson test -C build/zoo --suite libs`); `ounce lint`; ounce's `cargo test` | 2 min |
| `standard` | quick, then the default smoke tests (`ounce test <game>`) | 3 min |
| `full` | standard, then the other smoke tests, and a crash on purpose that the verdict must fail and `crash.txt` must name | 6 min |

Which level a change must pass:

- **quick**: docs, comments, and `ounce` changes that leave the game and the verdict alone (the builder's messages,
  a new subcommand).
- **standard**: anything that runs in the game: libs, the runtime, the renderer, the game patches, `hrhost`, labels,
  settings; and lifter or builder changes that alter the generated code.
- **full**: a change to the tests themselves (`smoke.rs`, `crash.rs`, the runtime's crash report, the goldens), to
  what a scene draws on purpose, to threads, locks or memory that every scene shares; and before landing a branch onto
  the branch you work for.

`cargo test` is held to `ounce/tests/known_failures.txt`, the checks that fail on the branch today, each with why. A
failure not in it fails the step; one in it that passes is named, so take it off. Never add a line to make verify pass.

### Read the verdict

`ounce test` prints a verdict per test and writes it to the run folder's `verdict.txt`; its last line is
`VERDICT: PASS` or `VERDICT: FAIL (<reasons>)`. The reasons, roughly in the order to look at them:

| Reason | Means |
|---|---|
| `crash` | A `CRASH:` report or a `FATAL:` line: read the `CRASH` line's summary, then `crash.txt` |
| `exit` | The game did not run to `--seconds`: it exited or a signal ended it (the `EXIT` line says which) |
| `fatal` | A fatal log line that is not a crash (the lines are listed) |
| `stall (few shots)`, `stall (presents)` | The game stopped presenting: a hang, or a crash the two above name |
| `counts` | Draws a frame or the vfx totals out of the golden runs' range (the `COUNT` lines): something stopped drawing or runs away |
| `pictures` | A screenshot differs from every golden run's (the shot and its golden are named) |
| `flicker` | Single-present glitches |
| `frame cost` | CPU or GPU time a frame worse than the golden run's, in a test that gates on cost |
| `new errors` | Warning groups not in the test's `known.txt` |

A `golden:` line names the builds the golden runs came from. When the goldens are old, or a change alters a scene on
purpose, re-record them: [Re-record the goldens](testing.md#re-record-the-goldens).

### Read a crash.txt

After a crash, the run folder holds `crash.txt` (and `ounce run` prints its path). Read it top down:

1. The summary, up to the first empty line: what crashed and where, the `FATAL:` message if there was one, how the run
   ended, the thread, how many other threads crashed meanwhile, the first host and guest frames.
2. The host frames, from the faulting one on: the function, then `file:line` in the checkout. The first frame in
   `libs/`, `runtime/` or `games/<game>/patches/` is usually where to start.
3. The guest frames: the lifted function (`f_<address>+offset`), its label and note from `games/<game>/labels.txt`, and
   `[replaced by a PATCH_FUNC]` when a patch stands in for it. Read those with `tools/re/re --game <game>`.
4. The guest registers, the code pointers among them, and the memory at `x0`, `x1` and `x19`.

The full report is in `log.txt` as `CRASH:` lines. [Read a crash](testing.md#read-a-crash) says more, and how to crash on
purpose to check the report.

## Notes are not rules

Notes under `work/` (handovers, archives, progress files) record what someone did and found. They are not rules: the
rules are on this page and in `docs/`. Where a note and this page disagree, this page holds.

## Changing code

- What the project supports is being narrowed on purpose (one renderer, no fallbacks). When a change needs it,
  overhaul, restructure or delete the code it touches instead of patching around it until it works: remove paths,
  switches and compatibility code that the new design no longer needs, and leave the code as if it had been written
  that way. Say in the report what was removed and why.

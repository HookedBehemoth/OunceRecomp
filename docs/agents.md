# Agents: start here

Read this page, [libs/README.md](../libs/README.md) (the libraries and their style) and your area's page in
[libs/docs](../libs/docs/README.md). Read the rest only when the [table below](#read-only-when) says so: everything
you read early stays in your context for the whole task.

## Rules

- Build, run and test through `ounce` only: `ounce build <game>`, `ounce run <game> --headless --seconds N`, `ounce test
  <game>`. In a checkout each takes the PC's lock by itself (`--exclusive`; never `--no-exclusive`: three games at once
  took all the memory and ended a session). A bare `ninja` or `cargo` over the whole tree takes no lock: `-j 4`. It waits for its turn, first come, first served, and says who holds the
  PC and who is ahead when it starts to wait, then every 5 minutes.
- Never sleep or poll. Start a long command once with the Bash tool's `run_in_background`; the harness wakes you when it
  exits. Until then do other work, or end your turn. No `sleep`, no `pgrep` loop, no reading its output again and again;
  steps that follow each other go in one background command. A hook (`.claude/hooks/no_polling.py`) refuses the rest.
- Ask clangd, not grep, about C++: [Read our code](#read-our-code).
- Find a crash or a wrong value with `ounce debug` ([debugging.md](debugging.md)) before you add a log line. Log for
  what a stop would change (timing, threads) or what must be counted over many frames, and take the lines out before
  you commit.
- Never wrap `ounce` in `flock` or `systemd-run`. `--exclusive` takes the lock itself, and an `--exclusive` build runs in
  a memory-capped scope (`limits.build_mem`, or `--mem <size>`). An `ounce` started under an outer `flock` of the lock
  stops with an error instead of waiting for ever. Run no CPU or GPU load of your own outside the lock.
- The lock hands out the PC in two ways. A build, a benchmark (`run --bench`, `profile`), the recording of golden runs
  and a test that must run alone (`alone = true` in `tests.toml`) take the whole PC. Other game runs (`run`, `test`,
  `twin`, `coverage`, `debug`) take one of two run slots (`limits.run_slots`). Before it starts, a run also waits until
  the memory it needs is free: its test's golden peak RSS plus `limits.run_mem_margin_gb` (2), or `limits.run_mem_gb`
  (8).
- Run games headless and muted (`--headless`), with a time limit (`--seconds`), and read the verdict of `ounce test`,
  not the log.
- Commit only your own paths: `git add <paths> && git commit -m ... -- <paths>`, never `git add -A`. Never commit
  `work/`, `.claude/settings.local.json` or secrets. No push, no amend, no `--no-verify`.
- A commit's subject is short and lower case, `<area>: <what now holds>`, e.g. `tera: the frame step's blocks and the
  view frame are libs'`. End the message with the attribution line your instructions give.
- Never re-record a test's goldens unless your change alters its pictures or counts on purpose; then say which and why,
  and record them from a clean build of one commit ([Re-record the goldens](testing.md#re-record-the-goldens)).
- Stop at a committed point when your context gets heavy, and report what is left.
- Change source with the Edit tool. A script is for the same mechanical change in many places: it checks that each old
  text is there (`assert s.count(old) == 1`) before it replaces it (a hook, `.claude/hooks/unchecked_replace.py`, refuses
  one that does not), takes no regex broader than the change, and you read its whole diff. A `git diff` of a change that
  should leave the code alone (comments, spacing) is checked with the comments taken out.
- Never change a value in the source for one run and change it back: a script that is stopped leaves it changed. Give it
  a `debug.*` setting, or make the change in a worktree of its own.
- Use the command there is before you write a script: several runs, or two builds, is `ounce test --repeat --against`;
  CPU and GPU time is `ounce profile`; a debugger is `ounce debug`; the game's code run alone is `re emu`. Every script
  you write twice belongs in `ounce` or `tools/`: say so in your report.
- Ask for what you already know you need in one go: files to read, functions (`re callers a b c`), searches.
- Keep nothing large in `/tmp`, the harness's scratch directories included: it is memory on this PC, and a copy of a game
  folder there (14 GB) once ended a session. Large temporary files go to `/mnt/multimedia/hookshot-scratch/<worktree>/`;
  delete them when you are done. A hook (`.claude/hooks/tmp_in_memory.py`) warns when `/tmp` holds more than 3 GB.
- Other agents share the scratch directories: give your temporary files names no one else would pick (your worktree's
  name in them).

## Worktrees and landing

Work in your own worktree, which one command makes and sets up (its `ounce`, libs' unit tests, the links to tools/re's
export, Python and Ghidra):

```sh
ounce worktree <name>                  # work/wt/<name> on the branch wt/<name>, from the main checkout's branch (--base <commit>)
ounce worktree --remove <name>         # both deleted, once its commits have landed
```

The config, the object cache and the data folder are outside the checkout, and its first `ounce build` copies the main
checkout's texture store by itself. After a rebase that changes `ounce/`, build it again: `cargo build --release -p ounce
--manifest-path ounce/Cargo.toml`.

Once for the repository (every worktree shares it): the committed generated tables (`tools/boundary/counts.tsv`,
`nvn-ownership.tsv`) merge as rows, by each worktree's own `ounce` (`.gitattributes`, `ounce tool merge-table`):

```sh
git config merge.ounce-table.driver 'ounce/target/release/ounce tool merge-table %O %A %B %P'
```

Rebase onto the branch you work for when it moves. To land:

```sh
git -C work/wt/<name> rebase <branch>
git merge --ff-only wt/<name>
```

Nothing needs regenerating after a rebase. The tables made from libs' declarations, the boundary's inventory
(`work/oot/boundary.tsv`) and the ports map (`work/oot/ports.tsv`), are not committed: every build writes them, and
`ounce lint`, `ounce nvn`, `tools/re` and `ounce tool tables oot` make them current without one. The committed counts
merge as counts (both sides' changes add up). A conflict left in `counts.tsv` is a merge without the driver (set up
above): take either side, finish the rebase, run `ounce regen oot` (it rewrites the counts as the tree gives them) and
commit what it rewrote.

The coordinator:

- runs two or three agents at a time, each with a whole object or section: the PC does one build or two game runs at
  once, and more agents only wait for each other;
- does not move the branch agents work on while they finish; a rebase makes them build and test again;
- lands a batch after one `full` on it, then refreshes main's coverage (below), which `--affected` and step 6 read from
  every worktree: a report more than 100 commits old counts as none, and every test runs.

Agents do not recount who calls NVN, and post no status in docs: what a commit did is in its message. The coordinator
recounts `nvn-ownership.tsv` in main after it lands a batch, and commits what it rewrote:

```sh
ounce build oot --coverage --exclusive
ounce coverage oot --exclusive     # every test's nvn_calls.tsv
ounce nvn oot --write              # rewrites nvn-ownership.tsv only; then ounce nvn oot prints the sections' totals
```

## Read our code

The `LSP` tool asks clangd, which reads the build's own flags (`.clangd`, `work/renderer/compile_commands.json`: there
after the worktree's first `ounce build`). Load it with ToolSearch (`select:LSP`) if it is not among your tools.

| You want | Operation |
|---|---|
| where a class or function is, by name | `workspaceSymbol` |
| a signature, a type, its comment | `hover` |
| a header's classes, fields and methods | `documentSymbol` |
| the definition | `goToDefinition` |
| who uses it, who calls it | `findReferences`, `incomingCalls` |

Then `Read` only the lines you need. The first question in a worktree starts clangd's index: until it is done,
references can be missing. Use `rg` for what clangd does not know: labels, guest addresses, comments, TSVs, shaders. The
game's code is `tools/re/re`'s.

## Port a game function

1. **Read it.** Look the subsystem up in `games/oot/labels.txt`. `tools/re/re --game oot dec <fn> [<fn>...]` gives the
   decompiled C (read its `CHECK BEFORE TRUSTING` block); check the lines a claim rests on with `re fn <fn>` or
   `re asm <addr> <n>`. `re callers`, `re tree`, `re xref` and `re field` find the rest (`.claude/skills/re/SKILL.md`).
2. **Find its home in libs.** `rg <label> libs work/oot/boundary.tsv work/oot/ports.tsv` (the build's tables; without a
   build, `ounce tool tables oot` makes them): a class may already
   mirror the object, or declare the function as the game's (`GUEST_CALL`). The map is in
   [libs/README.md](../libs/README.md).
3. **Write it** as typed C++ in the class it belongs to, and put `GUEST_REPLACE(<label>)` on its declaration. What it
   still calls of the game is a `GUEST_CALL` declaration, a virtual function of a game class a `GUEST_VIRTUAL` of its
   `GUEST_CLASS`, a code pointer a `GUEST_CODE` ([libs/README.md](../libs/README.md#calling-the-game)). A function you
   identify gets a label in `games/oot/labels.txt` (rules in [reverse-engineering.md](reverse-engineering.md#label-a-function);
   check with `python -I tools/re/labels.py --game games/oot check`).
   **A `GUEST_CALL` to a graphics function needs a technical reason,** named at the declaration or in the report: the
   function never runs (then the call goes), it is a getter that reads the same object, or it rests on something libs
   cannot hold yet. Its size is none, and a port adds no new one: port what it calls too.
   **A struct the game shares keeps its size and every offset.** Its description changes only where the game's code shows
   that it was wrong; the commit message says which and why. No `static_assert` of a layout goes because a field became
   `reserved` or part of an inner struct.
4. **Build and lint:** `ounce build oot --exclusive`, `ounce lint`. The census in `tools/boundary/counts.tsv` and the
   untyped counts in `tools/lint/untyped.tsv` (unk names, void * parameters, loose prefixed constants) may only fall
   (`ounce lint --write-counts` after they fell; `--accept-untyped` only for a file that moved).
5. **Compare it with the game's own code:** `ounce build oot --twin --exclusive`, then
   `ounce twin oot --name <test> --only <label>[,<label>...] --exclusive`; `twin.txt` in the run folder says `same`, or
   what differs. Look a difference up in [twin.md, Known differences](twin.md) before you chase it. When the twin
   cannot run the game's body (a system call) or samples nothing, compare what the calls leave with the commit before
   the port: `ounce statecmp oot --label <label> --ref <commit> --test <test> --dump x0:<class> --exclusive`
   ([twin.md](twin.md#when-the-twin-cant-run-the-body)).
   A function that works on memory it is given can run alone, outside the game: `re emu <fn> buf:64 f32:1,2,3 ...`
   prints what it returns and every byte it writes ([tools/re](../tools/re/README.md)).
6. **Find the tests that run it:** the `tests` column of `work/oot-coverage/coverage.tsv` (after `ounce build oot
   --coverage --exclusive` and `ounce coverage oot --exclusive`; [ports.md](ports.md#coverage-the-ports-the-tests-run)). Run those with
   `ounce test oot --name <test> --exclusive`.
7. **Verify and commit** ([below](#verify-a-change)).

## Verify a change

`ounce verify <game> --level <level> --exclusive` ends with `VERIFY: PASS` or `VERIFY: FAIL (<n> step(s))` and a table
of the steps, written to `work/<game>/verify.txt`. Each smoke test's output goes to `work/<game>/verify-<run folder>.log`.
The smoke tests run two at a time; a test that must run alone runs by itself. One that ends in `VK_ERROR_DEVICE_LOST`
runs once more. The levels add up:

| Level | Runs | About |
|---|---|---|
| `quick` | the game's build; libs' unit tests (`meson test -C build/zoo --suite libs`); `ounce lint`; ounce's `cargo test` | 2 min |
| `standard` | quick, then the default smoke tests (`ounce test <game>`) | 3 min |
| `full` | standard, then the other smoke tests, and a crash on purpose that the verdict must fail and `crash.txt` must name | 10 min |

The run slots are shared by every agent, so test as little as still catches a mistake:

- **Each commit:** `quick`, the twin (or state comparison) of what you ported, and `ounce test` of the one or two
  tests that run the changed code most (step 6; for code every scene runs, `kokiri` alone).
- **A branch's last commit:** nothing more. Hand it over with what you ran and what no test runs. The coordinator merges
  the finished branches into one batch and runs `full` once on that; a `standard` per branch would run the same tests
  once for each.
- **A twin that sampled nothing is no evidence** (`TWIN: FAIL (never sampled: ...)`). Look the function up in the
  coverage report first. If no test runs it, turn its pass on in a patch you do not commit (a forced twin), keep the
  patch in `work/handover/`, and say in the commit's message which cases only your reading covers.
- **full** yourself only for a change to the tests themselves, to what a scene draws on purpose, or to threads, locks
  or memory that every scene shares.
- **A port of a function that writes what the GPU is asked to draw** (a uniform block, a draw's arguments or state):
  also `ounce check oot --exclusive` (about a minute; the first run against a commit builds and runs the reference
  once, about 2 more). It freezes kokiri early, lets the world stand still for 600 frames, captures 4 frames and
  compares them with a stored capture of a reference build: by default the branch's base (`git merge-base HEAD
  renderer-rewrite`), so the whole branch is checked; `--ref <commit>` another (`HEAD`: what is not committed). Two
  runs of one build mostly give the same frames: kokiri against its own commit's stored capture, 5 checks of 6 with not
  one command changed in their 4 frames (every command's arguments and state, its uniform blocks and push constants; not
  the contents of storage buffers or textures), one with 52 differences ([dlist.md](dlist.md#ounce-check)). So run a check
  that fails twice more; a difference that comes back is the change's: the check gives each one a verdict,
  `known <name>` (a source two runs of one build still differ by, named in its report: today only
  `DrawEndViewImages`' point, the game's own) or `NEW`, and ends with `CHECK: PASS` or `CHECK: FAIL` and the report
  `work/oot/check/check.txt`; a `NEW` line names the command, the issuer and the block's offsets to chase
  ([dlist.md, ounce check](dlist.md#ounce-check)). A port that matches the game leaves no `NEW` line; fix every one,
  or show it is the game's own run-to-run difference and name it in check.rs's `KNOWN`.
- **Docs, comments, `ounce` changes that leave the game and the verdict alone:** `quick`.
- While a run of yours goes, keep working without building: read and label the next function, write its port in your
  head or in scratch. A build replaces the game the run is using.

`--affected [<base>]` adds them for you: the libs and `hrhost` functions and the labels the diff since
  `<base>` (default `HEAD~1`, plus what is not committed) changed, looked up in the coverage report's `tests`
  column, and the tests whose `tests.toml` section or scenario changed. It runs every test when the coverage is
  missing or stale or the change reaches beyond those (the runtime, the renderer, the patches), and says why.

A smoke test with `input.fixed_step` ends soon after the last present its verdict needs, and presents as fast as the
PC allows while the scene is settled (Link in play, no load or streaming). It has no limit in seconds: a busy PC makes it
later, not failed (a hang, 180 s without a present or a file read, ends it).
`--set pacing=on` paces it throughout: a failure that goes away paced is the unpaced run's (report it).

Known flakes, rerun once alone before you look further: `trail_warps` pictures (Navi's wander), single `kokiri_menu` and `options_menu` picture misses. A flake that
repeats is a finding: report it. Whether a failure is your change's: `ounce test --repeat 3 --against <base>`. Hyrule
Field's mist drifts, so only `hyrule_field_still` compares that scene's pictures closely.

`cargo test` is held to `ounce/tests/known_failures.txt`. Never add a line to make verify pass.

### Read the verdict

`ounce test` prints a pass in short (the numbers, the worst picture, the validation layer's messages) and a failure
whole. It writes the whole verdict to the run folder's `verdict.txt`; its last line is `VERDICT: PASS` or
`VERDICT: FAIL (<reasons>)`, roughly in this order:

| Reason | Means |
|---|---|
| `crash` | A `CRASH:` report or a `FATAL:` line: the `CRASH` line's summary, then `crash.txt` |
| `exit` | The game did not run to its end (the `EXIT` line says why) |
| `fatal` | A fatal log line that is not a crash |
| `stall (few shots)`, `stall (presents)` | The game stopped presenting, or hung or was given up before its last present (the `STALL` line says which); a slow run is no stall |
| `counts` | Draws a frame or the vfx totals out of the golden runs' range |
| `pictures` | A screenshot differs from every golden run's |
| `flicker` | Single-present glitches |
| `glyph uploads` | More glyph uploads a frame than the test's `max_glyph_up` |
| `new errors` | Warning groups not in the test's `known.txt` |

### Read a crash.txt

Top down: the summary (what crashed and where, the `FATAL:` message, the thread, the first host and guest frames); the
host frames, where the first one in `libs/`, `runtime/` or `games/<game>/patches/` is usually where to start; the guest
frames (`f_<address>+offset`, its label, `[replaced by a PATCH_FUNC]`); the registers and the memory at `x0`, `x1`,
`x19`. More in [testing.md, Read a crash](testing.md#read-a-crash).

## Tools

| Need | Command |
|---|---|
| Read game code | `tools/re/re --game oot <dec, fn, asm, callers, tree, xref, field> ...` |
| Run a scene | `ounce run oot --headless --seconds N --exclusive [--set k=v]...` (`input.scenario=<file>`, `fs.overlay=<dir>`) |
| Test | `ounce test oot --name <test> --exclusive` |
| Test several times, or against another build | `ounce test oot --name <test> --repeat <n> --against <commit, checkout or game folder> --exclusive`: a line a run, the medians a side |
| Run a game function alone | `tools/re/re --game oot emu <fn> <argument>...` |
| Stop at a function or a crash, look at the state | `ounce debug oot --name <test> --break <function> --ex <gdb command> --exclusive` |
| Find a definition, a signature, the callers in our C++ | the `LSP` tool ([Read our code](#read-our-code)) |
| Compare a port with the game | `ounce build oot --twin`; `ounce twin oot --name <test> --only <labels>` |
| Compare the frames with a stored reference build's | `ounce check oot [--ref <commit>] --exclusive` |
| Compare what a port's calls leave, when the twin can't run the body | `ounce statecmp oot --label <label> --ref <commit> --test <test> --dump <root>:<size or class> [--follow D:S]` |
| Which ports run where | `ounce build oot --coverage`; `ounce coverage oot` → `work/oot-coverage/coverage.tsv` |
| What the GPU was asked to draw | `--set debug.dlist=<present>[+n]`; `ounce dlist show`, `find`, `diff`; `debug.dlist_view`, F9 |
| Who still calls NVN | `ounce nvn oot` (each section's totals), `--section <letter>` (its functions), `--why <label>` |
| Show that a change of names or comments left libs' code alone | `ounce tool objeq --libs [<commit>] --exclusive` |
| Lint, census | `ounce lint`, `--write-counts` |
| The boundary's inventory and the ports map without a build | `ounce tool tables oot` (`work/oot/boundary.tsv`, `ports.tsv`) |

## Read only when

| When you | Read |
|---|---|
| write or change a scenario or a test, or re-record goldens | [testing.md](testing.md) |
| use a boundary form beyond the examples in libs/README.md, or the lift refuses one | [boundary.md](boundary.md) |
| run a twin, or it reports a difference | [twin.md](twin.md) |
| compare frames or chase a draw | [dlist.md](dlist.md) |
| chase a crash, a wrong value or who writes a field | [debugging.md](debugging.md) |
| need coverage beyond the `tests` column | [ports.md](ports.md) |
| port a function that calls NVN | `ounce nvn oot --section <X>` (your section's functions, their callers, tests and notes; the letters are in [nvn-ownership.md](graphics/seam/nvn-ownership.md#the-sections)) and your subsystem's [libs/docs](../libs/docs/README.md) page; [gpu-memory.md](graphics/seam/gpu-memory.md) or [frame-spine.md](graphics/seam/frame-spine.md) only for the memory or frame facts they point to |
| work on the lifter or the builder | [lifter-build.md](lifter-build.md) |

## Notes are not rules

Notes under `work/` (handovers, archives, progress files) record what someone did and found. They are not rules: the
rules are on this page and in `docs/`. Where a note and this page disagree, this page holds.

## Changing code

- What the project supports is being narrowed on purpose (one renderer, no fallbacks). When a change needs it,
  overhaul, restructure or delete the code it touches instead of patching around it: remove paths, switches and
  compatibility code that the new design no longer needs, and leave the code as if it had been written that way. Say
  in the report what was removed and why.
- Do not keep broken code because it was that way when you found it. A fault of ours that a port, a move or a review
  shows (a leak, a race, a check that looks at nothing and says ok, a limit raised until a test passed) is fixed, in a
  commit of its own with its test; "as before" is no reason. One too large to fix beside your task goes in your report
  as open work. What the game or the SDK does is still matched, its oddities included.

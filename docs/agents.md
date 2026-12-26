# Agents: start here

Read this page, [libs/README.md](../libs/README.md) (the libraries and their style) and your area's page in
[libs/docs](../libs/docs/README.md). Read the rest only when the [table below](#read-only-when) says so: everything
you read early stays in your context for the whole task.

## Rules

Running things:

- Build, run and test through `ounce` only. In a checkout `build`, `test`, `twin`, `statecmp`, `check`, `coverage`, `debug`,
  `verify` and headless runs take the PC's lock by themselves; give `profile`, `tool` and a run in a window `--exclusive`.
  Never `--no-exclusive`: three games at once took all the memory and ended a session. `ounce` waits for its turn and says
  who holds the PC.
- Never wrap `ounce` in `flock` or `systemd-run`. A bare `ninja` or `cargo` over the whole tree takes no lock: `-j 4`. Run no
  CPU or GPU load of your own outside the lock.
- A build, a benchmark, the recording of goldens and a test with `alone = true` take the whole PC; other game runs take one of
  two slots. A run also waits until the memory it needs is free.
- Never sleep or poll. Start a long command once with the Bash tool's `run_in_background`; the harness wakes you when it
  exits. Until then do other work, or end your turn. No `sleep`, no `pgrep` loop, no reading its output again and again;
  steps that follow each other go in one background command. A hook refuses the rest.
- Run games headless (`--headless`, which is muted), with a time limit (`--seconds`), and read the verdict of `ounce test`, not
  the log.
- Use the command there is before you write a script: several runs, or two builds, is `ounce test --repeat --against`;
  CPU and GPU time is `ounce profile`; a debugger is `ounce debug`; the game's code run alone is `re emu`. Every script
  you write twice belongs in `ounce` or `tools/`: say so in your report.
- Find a crash or a wrong value with `ounce debug` ([debugging.md](debugging.md)) before you add a log line. Log for what a
  stop would change (timing, threads) or what must be counted over many frames, and take the lines out before you commit.

Changing source:

- Ask clangd, not grep, about C++: [Read our code](#read-our-code).
- Change source with the Edit tool. A script is for the same mechanical change in many places: it checks that each old
  text is there (`assert s.count(old) == 1`; a hook refuses one that does not), takes no regex broader than the change, and
  you read its whole diff. A `git diff` of a change that should leave the code alone (comments, spacing) is checked with
  the comments taken out.
- Never change a value in the source for one run and change it back: a script that is stopped leaves it changed. Give it
  a `debug.*` setting, or make the change in a worktree of its own.
- What the project supports is being narrowed on purpose (one renderer, no fallbacks). When a change needs it, overhaul,
  restructure or delete the code it touches instead of patching around it: remove paths, switches and compatibility code
  that the new design no longer needs, and leave the code as if it had been written that way. Say in the report what was
  removed and why.
- Do not keep broken code because it was that way when you found it. A fault of ours that a port, a move or a review
  shows (a leak, a race, a check that looks at nothing and says ok, a limit raised until a test passed) is fixed, in a
  commit of its own with its test. One too large to fix beside your task goes in your report as open work. What the game
  or the SDK does is still matched, its oddities included.
- What should not happen ends the program with a message that says what and where; it is never skipped, counted or logged
  and passed over. Write no code for a state that only a fault of ours or the game's can bring about, and no clamp, guard,
  retry or delay without a case that was seen. Null tests, clamps and early returns that the game's or the SDK's own
  function has stay as they are.

Committing:

- Commit only your own paths: `git add <paths> && git commit -m ... -- <paths>`, never `git add -A`. Never commit
  `work/`, `.claude/settings.local.json` or secrets. No push, no amend, no `--no-verify`.
- A commit's subject is short and lower case, `<area>: <what now holds>`, e.g. `tera: the frame step's blocks and the
  view frame are libs'`. End the message with the attribution line your instructions give.
- Never re-record a test's goldens unless your change alters its pictures or counts on purpose; then say which and why,
  and record them from a clean build of one commit ([testing.md](testing.md#re-record-the-goldens)).

Sharing the PC and your context:

- Ask for what you already know you need in one go: files to read, functions (`re callers a b c`), searches.
- Stop at a committed point when your context gets heavy, and report what is left.
- Keep nothing large in `/tmp`, the harness's scratch directories included: it is memory on this PC. Large temporary files go
  to `/mnt/multimedia/hookshot-scratch/<worktree>/`; delete them when you are done.
- Other agents share the scratch directories: put your worktree's name in the names of your temporary files.
- Notes under `work/` (handovers, archives, progress files) are not rules. Where a note and this page disagree, this page holds.

## Worktrees and landing

Work in your own worktree:

```sh
ounce worktree <name>                  # work/wt/<name> on the branch wt/<name>, from the main checkout's branch (--base <commit>)
ounce worktree --remove <name>         # both deleted, once its commits have landed
```

After a rebase that changes `ounce/`, build it again: `cargo build --release -p ounce --manifest-path ounce/Cargo.toml`.
Rebase onto the branch you work for when it moves. To land:

```sh
git -C work/wt/<name> rebase <branch>
git merge --ff-only wt/<name>
```

Nothing needs regenerating after a rebase. The committed tables (`tools/boundary/counts.tsv`, `nvn-ownership.tsv`) merge as
rows, once the repository has the driver:

```sh
git config merge.ounce-table.driver 'ounce/target/release/ounce tool merge-table %O %A %B %P'
```

A conflict left in `counts.tsv` is a merge without it: take either side, finish the rebase, run `ounce regen oot` and commit
what it rewrote.

The coordinator:

- runs two or three agents at a time, each with a whole object or section: more only wait for each other;
- does not move the branch agents work on while they finish; a rebase makes them build and test again;
- lands a batch after one `full` on it, then refreshes main's coverage, which `--affected` and step 6 read from every worktree
  (a report more than 100 commits old counts as none, and every test runs), and the NVN counts, and commits what changed:

```sh
ounce build oot --coverage && ounce coverage oot
ounce nvn oot --write
```

Agents do not recount who calls NVN, and post no status in docs: what a commit did is in its message.

## Read our code

The `LSP` tool asks clangd, which reads the build's own flags (there after the worktree's first `ounce build`). Load it with
ToolSearch (`select:LSP`). `workspaceSymbol` finds a class or function by name, `hover` its signature and comment,
`documentSymbol` a header's members, `goToDefinition`, `findReferences` and `incomingCalls` the rest. Then `Read` only the lines
you need. The first question starts clangd's index: until it is done, references can be missing. Use `rg` for what clangd
does not know: labels, guest addresses, comments, TSVs, shaders. The game's code is `tools/re/re`'s.

## Port a game function

1. **Read it.** Look the subsystem up in `games/oot/labels.txt`. `tools/re/re --game oot dec <fn> [<fn>...]` gives the
   decompiled C (read its `CHECK BEFORE TRUSTING` block); check the lines a claim rests on with `re fn <fn>` or
   `re asm <addr> <n>` (`.claude/skills/re/SKILL.md`).
2. **Find its home in libs.** `rg <label> libs work/oot/boundary.tsv work/oot/ports.tsv` (the build's tables; without a
   build, `ounce tool tables oot` makes them): a class may already mirror the object, or declare the function as the game's.
3. **Write it** as typed C++ in the class it belongs to, and put `GUEST_REPLACE(<label>)` on its declaration; what it still
   calls of the game is declared too ([libs/README.md](../libs/README.md#calling-the-game)). A function you identify gets a label
   ([the rules](reverse-engineering.md#label-a-function)).
   **A `GUEST_CALL` to a graphics function needs a technical reason,** named at the declaration or in the report: the
   function never runs (then the call goes), it is a getter that reads the same object, or it rests on something libs
   cannot hold yet. Its size is none, and a port adds no new one: port what it calls too.
   **A struct the game shares keeps its size and every offset.** Its description changes only where the game's code shows
   that it was wrong; the commit message says which and why. No `static_assert` of a layout goes because a field became
   `reserved` or part of an inner struct.
4. **Build and lint:** `ounce build oot`, `ounce lint`. The counts in `tools/boundary/counts.tsv` and
   `tools/lint/untyped.tsv` may only fall (`ounce lint --write-counts` after they fell; `--accept-untyped` only for a file that
   moved).
5. **Compare it with the game's own code:** `ounce build oot --twin`, then `ounce twin oot --name <test> --only <label>[,<label>...]`;
   `twin.txt` in the run folder says `same`, or what differs ([known differences](twin.md#known-differences)). When the twin cannot
   run the game's body or samples nothing: `ounce statecmp` ([twin.md](twin.md#when-the-twin-cant-run-the-body)). A function that works on
   memory it is given can run alone: `re emu <fn> buf:64 f32:1,2,3 ...`.
6. **Find the tests that run it:** the `tests` column of `work/oot-coverage/coverage.tsv` ([coverage](ports.md#coverage)). Run
   those with `ounce test oot --name <test>`.
7. **Verify and commit.**

## Verify a change

`ounce verify oot --level <level>` ends with `VERIFY: PASS` or `VERIFY: FAIL` and a table of the steps. The levels add up:

| Level | Runs | About |
|---|---|---|
| `quick` | the game's build; libs' unit tests; `ounce lint`; ounce's `cargo test` | 2 min |
| `standard` | quick, then the default smoke tests | 3 min |
| `full` | standard, then the other smoke tests, and a crash on purpose | 10 min |

The run slots are shared by every agent, so test as little as still catches a mistake:

- **Each commit:** `quick`, the twin (or state comparison) of what you ported, and `ounce test` of the one or two
  tests that run the changed code most (for code every scene runs, `kokiri` alone). `--affected [<base>]` picks the tests from
  the coverage report.
- **Docs, comments, `ounce` changes that leave the game and the verdict alone:** `quick`.
- **A branch's last commit:** nothing more. Hand it over with what you ran and what no test runs. The coordinator runs `full`
  once on the batch.
- **`full` yourself** only for a change to the tests themselves, to what a scene draws on purpose, or to threads, locks
  or memory that every scene shares.
- **A twin that sampled nothing is no evidence** (`TWIN: FAIL (never sampled: ...)`). If no test runs the function, turn its pass
  on in a patch you do not commit (a forced twin), keep the patch in `work/handover/`, and say in the commit's message which
  cases only your reading covers.
- **A port of a function that writes what the GPU is asked to draw** (a uniform block, a draw's arguments or state):
  also `ounce check oot`, which compares frozen frames with a build of the branch's base ([dlist.md](dlist.md#ounce-check)). Run a
  check that fails twice more; a difference that comes back is the change's. A port that matches the game leaves no `NEW`
  line: fix every one, or show it is the game's own run-to-run difference and name it in check.rs's `KNOWN`.
- While a run of yours goes, keep working without building: a build replaces the game the run is using.

Known flakes, rerun once alone before you look further: `trail_warps` pictures (Navi's wander), single `kokiri_menu` and
`options_menu` picture misses. A flake that repeats is a finding: report it. Whether a failure is your change's:
`ounce test --repeat 3 --against <base>`. A failure that goes away with `--set pacing=on` is the unpaced run's: report it. Hyrule
Field's mist drifts, so only `hyrule_field_still` compares that scene's pictures closely.

`cargo test` is held to `ounce/tests/known_failures.txt`. Never add a line to make verify pass.

What a verdict's reasons mean, and how to read a `crash.txt`: [testing.md](testing.md#read-the-verdict).

## Read only when

`ounce help` has every command, the settings are in the game's `--list-settings`.

| When you | Read |
|---|---|
| write or change a scenario or a test, read a crash, or re-record goldens | [testing.md](testing.md) |
| use a boundary form beyond the examples in libs/README.md, or the lift refuses one | [boundary.md](boundary.md) |
| run a twin, or it reports a difference | [twin.md](twin.md) |
| compare frames or chase a draw | [dlist.md](dlist.md) |
| chase a crash, a wrong value or who writes a field | [debugging.md](debugging.md) |
| need coverage beyond the `tests` column | [ports.md](ports.md) |
| port a function that calls NVN | `ounce nvn oot --section <X>` (your section's functions, their callers, tests and notes) and your subsystem's [libs/docs](../libs/docs/README.md) page |
| work on the lifter or the builder | [lifter-build.md](lifter-build.md) |

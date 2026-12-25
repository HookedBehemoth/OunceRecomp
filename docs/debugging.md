# Debug the game

This page shows how to stop the game at a function or a crash and look at its state, without a person at the debugger.
Use it for a crash or a wrong value. Use a log line instead when a stop would change what you look at (timing, thread
order) or when you count something over many frames, and take the line out before you commit.

## Stop at a function

`ounce debug` runs a smoke test's scene under gdb. At the first stop it runs your `--ex` commands and ends the game:

```sh
ounce debug oot --name kokiri --exclusive --break gsys::SmaaRenderer::Draw --ex 'bt 12' --ex 'p size' --ex 'p *this'
```

Without `--ex` it prints the backtrace and the frame's locals. Without `--break` it stops only at a crash. What gdb
printed is shown at the end and kept in the run folder's `debugger.txt`; the game's log is `log.txt` beside it. When
nothing stopped the game, the last line says so: pick a test that runs the function (the `tests` column of
`work/oot-coverage/coverage.tsv`), as kokiri, for one, never draws a volume mask.

- `--break` takes what gdb's `break` does, a condition included: `--break 'gsys::SmaaRenderer::Draw if drawFlags != 0'`.
  Quote it.
- `--seconds N` is a time limit (default none; a run without a present or a file read for 15 minutes ends).
- `--set key=value` sets a setting, as for `ounce run`.

## Find who writes a value

A watchpoint stops at the write. It needs an address, so stop where the object is known first. Give the steps as a gdb
script, which has its own breakpoints and its own `run`:

```
break gsys::SmaaRenderer::Draw
run
delete
watch -l <a field, such as pOwner->count>
continue
bt 12
```

```sh
ounce debug oot --name kokiri --exclusive --script /path/to/watch.gdb
```

`watch -l` watches the address. An x86 CPU has four such watches of up to eight bytes each. Avoid a condition on a
function called thousands of times a frame: gdb stops the game to check it each time.

## What to know

- The runtime and the renderer answer some memory faults themselves (their write watches), so `ounce debug` lets
  SIGSEGV, SIGBUS, SIGILL and SIGFPE pass. A real crash stops in `host::ReportCrash` (`libs/src/host/host_Crash.cpp`); the faulting
  frame is below the signal handler in the backtrace.
- libs is built with `-O2 -g`: some locals print `<optimized out>`. Print the argument one frame up, or a field through
  `this`. The runtime has line tables only: functions and lines, no locals.
- The game's own functions are `f_<address>`, or `<label>.f_<address>` when labeled
  ([reverse-engineering.md](reverse-engineering.md)). `tools/re/re` reads them.
- This system lets a debugger attach to its own children only, so `gdb -p` on a running game fails.

## Find memory errors without the game

libs' unit tests can be built with the address and the undefined behavior sanitizer:

```sh
meson setup build/zoo-san --native-file libs/src/vk/meson/clang.ini -Db_sanitize=address,undefined -Db_lundef=false
ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=print_stacktrace=1 meson test -C build/zoo-san --suite libs --print-errorlogs
```

# Debug the game

`ounce debug` runs a smoke test's scene under gdb, nobody at it: at the first stop it runs your `--ex` commands and ends the
game. The output is in the run folder's `debugger.txt`.

```sh
ounce debug oot --name kokiri --break gsys::SmaaRenderer::Draw --ex 'bt 12' --ex 'p size' --ex 'p *this'
ounce debug oot --name kokiri --break 'gsys::SmaaRenderer::Draw if drawFlags != 0'      # what gdb's break takes; quote it
```

Without `--ex` it prints the backtrace and the locals; without `--break` it stops only at a crash. When nothing stopped the
game, pick a test that runs the function (the `tests` column of `work/oot-coverage/coverage.tsv`).

## Find who writes a value

A watchpoint needs an address, so stop where the object is known first, with `--script <file>`:

```
break gsys::SmaaRenderer::Draw
run
delete
watch -l <a field, such as pOwner->count>
continue
bt 12
```

An x86 CPU has four such watches of up to eight bytes each. Avoid a condition on a function called thousands of times a
frame: gdb stops the game to check it each time. `--set debug.watch=<expression>:<bytes>` logs who changes guest memory without a
debugger.

## What to know

- The runtime and the renderer answer some memory faults themselves, so `ounce debug` lets SIGSEGV, SIGBUS, SIGILL and SIGFPE
  pass. A real crash stops in `host::ReportCrash`; the faulting frame is below the signal handler in the backtrace.
- libs is built with `-O2 -g`: when a local prints `<optimized out>`, print the argument one frame up, or a field through `this`.
- The game's own functions are `f_<address>`, or `<name>.f_<address>` when `labels.txt` has them; `--break <label>` takes one that libs does not declare.
- This system lets a debugger attach to its own children only, so `gdb -p` on a running game fails.

## Find memory errors without the game

libs' unit tests under the sanitizers:

```sh
meson setup build/zoo-san --native-file libs/src/vk/meson/clang.ini -Db_sanitize=address,undefined -Db_lundef=false
ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=print_stacktrace=1 meson test -C build/zoo-san --suite libs --print-errorlogs
```

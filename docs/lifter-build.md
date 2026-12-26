# Build and iterate on the lifter

`ounce build <game>` is the one command after any change. It lifts again (about 16 s) when something the lift reads changed,
takes the partitions whose inputs are the same from the last lift, and compiles only the objects whose IR changed. A change
of the lifter that touches every partition takes up to three minutes.

- Removing `work/<game>/obj/lift.stamp` makes the next build lift; removing `lift.deps` beside it makes that lift take nothing from
  the last one.
- Partitions are about 120,000 instructions, one LLVM module each. Hot ones (`games/oot/hot_funcs.bin`) build at `-O2`, the rest at
  `-O1`.
- The object cache (`~/.cache/ounce`) keys an object by its IR, its recipe and the LLVM version; `limits.cache_days` (3) removes
  what no build used.
- Free memory, not the core count, sets how many compiles run at once. `-j`, `limits.jobs` or `OUNCE_JOBS` caps them;
  `OUNCE_MEM_RESERVE_GB` (1.5) is left free, `OUNCE_MEM_GATE=0` turns the gate off.
- A game that runs from the build folder keeps going: each new file is renamed over the old one.
- `--gen-parts` writes the partitions' IR to `work/<game>/lift` for `ounce/lift/tools/diffout.py` and the dump tools.
- `OUNCE_LLVM_BIN` names another LLVM's tools.

## Inspect a function

```sh
ounce/target/release/ounce-lift dump --game games/oot <address or label> [--tree] [--opt O1|O2] [--asm] [-o <dir>]
```

It writes the guest code, the lifter's IR, the LLVM IR and, with the options, the optimized IR and the x86 assembly, and
prints the function's summary. `--tree` includes the callees.

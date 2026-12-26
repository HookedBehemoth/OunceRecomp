# Constraints the lifter keeps

The rules behind code that looks slower than it has to be. Read it before you change what the lifter emits. *Unproven*: the
experiment named decides whether the rule can go. A change that alters the output is compared with
`ounce/lift/tools/diffout.py` (it needs `ounce build <game> --gen-parts`), and then run in the game: one whose every
difference was explained still hung it at the boot.

| Constraint | Why | Status |
|---|---|---|
| Stores before calls to code that reads the context | Unknown callees, indirect calls, the exclusive monitor, setjmp stubs and replaced functions read registers from the context | Needed at those sites; elsewhere unproven |
| A register the callee preserves does not make the caller's store before the call dead | The callee writes it back as it found it in the context: with the store gone, a later reader gets the stale value | Keep: without it the game hung in the SDK's static initializers |
| Frame pointer chains and guest frames | Some `NV` procs walk the caller's `x29` chain to name the caller (`reads(x29, ...)` in `runtime/nvn_native.c`); guest calls from host code run below the SP they are given | Needed in those functions; elsewhere unproven. Experiment: delete the pairs of full-summary functions |
| The cycle barrier | The SDK has count-bounded spin-waits on a plain byte load; a hoisted load would wait out the count instead of seeing the flag | Keep |
| STLR as `xchg` | An STLR followed by an LDAR of another address keeps ARM's order only so | Unproven. Experiment: a release store behind a lift-time switch, then the smoke test and a benchmark |
| Unprovable jump tables switch on the offset | An index switch needs the table's facts | Keep until discovery proves more tables |
| C++ throws stop the game | Lifted frames cannot be unwound | Keep; normal play throws nothing |
| `-O1` for cold partitions | `-O2` takes over twice the compile time for 3 % less code | Keep unless a profile shows cold code hot |
| A null test before every BLR and BR | The game reaches a zeroed callback once | Goes when that site is found and patched |
| `-ffp-contract=off` | Exact results | Keep |

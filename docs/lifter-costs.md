# Constraints the lifter keeps

The rules behind code that looks slower than it has to be. Read it before you change what the lifter emits. *Unproven*: the
experiment named decides whether the rule can go. A change that alters the output is compared with
`ounce/lift/tools/diffout.py` (it needs `ounce build <game> --gen-parts`), and then run in the game: one whose every
difference was explained still hung it at the boot.

| Constraint | Why | Status |
|---|---|---|
| One signature for every function | A callee may be any function, by a code pointer or the host's. The game's compiler follows the AAPCS64, whose arguments and results the signature has | Keep: a register beyond it has no place in a call |
| Guest frames | Guest calls from host code run below the SP they are given; the return addresses in them are the backtrace | Keep |
| The cycle barrier | The SDK has count-bounded spin-waits on a plain byte load; a hoisted load would wait out the count instead of seeing the flag | Keep |
| STLR as `xchg` | An STLR followed by an LDAR of another address keeps ARM's order only so | Unproven. Experiment: a release store behind a lift-time switch, then the smoke test and a benchmark |
| Unprovable jump tables switch on the offset | An index switch needs the table's facts | Keep until discovery proves more tables |
| C++ throws stop the game | Lifted frames cannot be unwound | Keep; normal play throws nothing |
| `-O1` for cold partitions | `-O2` takes over twice the compile time for 3 % less code | Keep unless a profile shows cold code hot |
| `-ffp-contract=off` | Exact results | Keep |

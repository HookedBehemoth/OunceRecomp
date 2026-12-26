# Open lifter work

Planned improvements of the lifter's output. Each needs one on/off benchmark first
([Benchmark a scene](testing.md#benchmark-a-scene)), and stays correct for setjmp callers (a `longjmp` re-enters them mid-function: they
reload every register), replaced functions, the readers of guest frames ([constraints](lifter-costs.md)) and functions entered
through a code pointer.

- **Pair deletion:** delete the save and restore pairs of `x19`-`x29` and `x30` in full-summary functions (about 600,000). The guest
  stack then no longer holds what a debugger or the stall dump expects.
- **Path-sensitive liveness** in the summaries would remove most demotions for temporary registers live at entry; the
  examples read are on paths that correlated branches make infeasible.
- **Typed prototypes** for `HLE` and `NV` functions, which count as reading `x0`-`x8`, and for the fiber functions, which
  read every register because they declare `clobbers(...)`.
- **Register-passing prototypes** are the step expected to change speed. An attempt is paused: the whole-game build
  crashed at boot, and the executable doubled in size because LLVM inlined across the new entries.
- **Profile-guided promotion of indirect calls:** `target == K ? call f_K : call target`, from a profile of each site's targets.
  LLVM's own promotion refuses targets defined in another partition, which is most of them.
- **Frame slots as `alloca`s:** leaf functions whose frame address is never taken first.
- **Short items:** the replaced `memcpy`, `memset` and `memmove` as intrinsics with an inline range check; CRC32C as `crc32`; SHA-256 with a
  per-function `+sha` and a CPUID check; saturating shifts by register on narrow lanes; `-fsplit-machine-functions` with a profile and
  2 MB text pages.

Ruled out: recognizing LDXR and STXR loops (the game has almost none, against tens of thousands of LSE atomics), and
folding BLR targets loaded from read-only memory (no site does).

# What the lifter emits

The code a guest instruction becomes, and what the host can rely on. To see one function's:
`ounce-lift dump` ([Build and iterate](lifter-build.md#inspect-a-function)).

## Functions, registers and the context

- Every guest function becomes `void f_<address>(ptr %ctx)`; `%ctx` is the thread's `GuestContext`.
- Inside a function, guest registers are SSA values. They are stored to the context where a callee, an exit or the host
  reads them; a store no reader can read is not emitted. After a call, registers are loaded again, except `x19`-`x29` and SP
  across a callee with a full summary.
- A context read from outside the thread (the crash handler, the stall dump) can therefore show an older value. The
  registers that an indirect call or a call into the host reads are always current.
- Flags are stored only at exits that leave the function for other code. A return stores none: the AAPCS64 leaves them
  undefined there.

## Memory and ordering

Guest address `a` is host address `0x1000_0000_0000 + a`, with no bounds checks. The ordering follows x86-TSO:

| Guest | x86 |
|---|---|
| LDR, STR, LDAR, LDAPR | `mov` |
| STLR | `xchg` |
| DMB or DSB, full kinds | `lock or`; the load-only and store-only kinds are compiler barriers |
| LSE atomics, CAS, CASP | `lock`-prefixed, sequentially consistent |
| LDXR, STXR and the pair forms | calls of the runtime's exclusive monitor |

Every cycle of a function's control-flow graph gets a *cycle barrier*, an empty inline-assembly statement that LLVM treats as
reading and writing all memory: a guest load in a loop is done on every iteration, so a spin-wait on another thread's
flag keeps working. YIELD and WFE become `pause`.

## Calls and returns

- **BL** calls `f_<callee>`; after a callee proven never to return, a trap follows. **B to another function** is a `musttail`
  call.
- **setjmp callers** are called through a host stub; the guest `longjmp`'s BR becomes `hos_longjmp`, which resumes the caller at the
  setjmp return address (`libs/src/guest/guest_Jump.cpp`).
- **An answered function** (`PATCH_ANSWER`) makes no call; **an import the host lacks** stops the game, naming it.

## Indirect calls and jumps

Code pointers are host function pointers, translated where they originate: the image's relocated slots right after it is
loaded (`libs/src/guest/guest_CodePointers.cpp`), addresses the code forms with `ADR` or `ADRP`+`ADD` at lift time, and the NVN procs the
host hands out. The build stops if the code forms an entry's address any other way.

A BLR calls the target as it is. The one test before it is for null, which is skipped and logged (`hos_null_call`,
`hos_null_jump`), because the game reaches a zeroed callback at one cutscene point. A jump to an address below 4 GB in a crash
report is a code pointer the lift did not translate. `a64_guest_of` gives a host pointer's guest address for logs.

Two places in the game look at a code pointer's value: `__nnmusl_init_dso` checks that `nnMain` lies inside its module (a row in
`games/oot/patches/hooks.cpp` gives it the image's address), and a gRPC compare orders arguments by function pointer, which nothing
observes.

A BR through a jump table that discovery can prove is a `switch` on the index; the others switch on the target's offset.

## FP and NEON

FP arithmetic is native LLVM FP, correctly rounded, with no `contract` flags and `-ffp-contract=off`, so nothing the guest kept
separate is fused. The host's MXCSR follows the guest's FPCR: the game sets FZ on its main thread, and results differ
without it. Where x86 differs from ARM, the emitter uses an exact replacement. The deviations that remain, which the
tests accept:

| Class | What differs |
|---|---|
| `nan` | A NaN result's sign or payload. FPCR.DN is not modeled. `LIFT2_DEFAULT_NAN=1` at lift time gives ARM's default NaN for a NaN made from non-NaN operands |
| `fz-boundary` | Under FZ, a result of the smallest normal magnitude: ARM detects tininess before rounding, x86 after |
| `fz-minmax` | Under FZ, FMIN, FMAX and their relatives return a subnormal operand unflushed |
| `snan-minmax` | FMINNM and FMAXNM treat a signaling NaN operand as quiet |
| FPSR | MRS FPSR sees MXCSR's sticky bits, which also record operations the guest never did |
| FRSQRTS | The halving is a separate multiply, which differs for results below 2^-125 (single precision) |

Half-precision FZ16 and AHP are not supported.

## Fibers and C++ exceptions

The SDK's fiber functions are replaced by the host (`libs/src/guest/guest_Fiber.cpp`). A C++ throw stops the game with the exception's type
and the caller's address: lifted frames do not keep the return addresses an unwinder needs. The game throws only on
error paths.

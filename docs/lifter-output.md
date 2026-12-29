# What the lifter emits

The code a guest instruction becomes, and what the host can rely on. To see one function's:
`ounce-lift dump` ([Build and iterate](lifter-build.md#inspect-a-function)).

## The calling convention

Every guest function has one signature, and every call of one, direct or indirect, the game's or the host's, is a plain call of
it. A register is always in the same place, so nothing asks what a callee reads.

| Guest | LLVM (`preserve_nonecc`; C++ `HOS_GUEST_CC`, `libs/include/guest/hos_guest.h`) |
|---|---|
| SP, `x30`, `x0`-`x8`, `v0`-`v7` | The parameters, in this order |
| `x0`, `x1`, `v0`-`v3` | The result |
| `x19`-`x29`, `v8`-`v15` | Values of the function that has them: a call leaves them as they were. The game's own code saves and restores them on the guest's stack |
| `x9`-`x18`, `v16`-`v31`, the flags | Undefined at a function's entry and after a call |

This is what the AAPCS64 allows a compiler to rely on. Inside a function, guest registers are SSA values. The host cannot read
them from outside: the crash report has the PC's registers, and the guest's return addresses as its stack shows them.
`GuestContext` holds only a thread's state that is no register of a call: the thread pointers, FPCR, FPSR and the exclusive monitor.

Undefined is LLVM's `undef`, not `poison`: code that writes a part of such a register (`bfxil`, `ins`) and reads the part back gets
what it wrote.

**From C++:** both sides are one LLVM's, whose versions may change `preserve_none`. The host calls a lifted function by its
pointer, with SP from `hos_call_begin` (the thread's guest stack, below the frame that called the host), and its own guest functions are called the same way. It passes SP, `x30` and the
callee's own arguments, each as a whole register (`guest::Enter`): the registers after the last are undefined for the callee, as on
the console. The function type names the result that is read:

| Result | C++ type |
|---|---|
| `x0`; `x0` and `x1` | `uint64_t`; `guest::WordPair` |
| `v0`; `d0`; `d0` and `d1` | `hos_v`; `double`; a struct of two doubles |
| `x0` and `d0` | a struct of a `uint64_t` and a `double` |
| two or more of `s0`-`s3`, three or more of `d0`-`d3`, two or more whole `v` registers | None: x86-64 packs, splits or returns them in memory. `ounce tool boundary` refuses such a `GUEST_CALL` |

`ounce/lift/tests/abi.rs` checks all this: C++ that GCC and clang compile for AArch64 is lifted, run, and compared with the same
source compiled for the host. The code that `ounce tool boundary` writes is part of it: each signature there is a `GUEST_CALL`, a
`GUEST_CODE`, a `GUEST_REPLACE`, a `GUEST_WRAP` and a `GUEST_HOOK` of a lifted function.

**A cut function:** where the discovery split code that goes on in one frame, a branch is no call. `merge.rs` gives such a branch's
function the target's code too: the branch leaves with the frame still allocated, or the code runs into the next entry.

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

- **BL** calls `f_<callee>`. **B to another function** is a `musttail` call. A trap follows a call that ends a function's code.
- **After a call of `setjmp`** its caller calls a setjmp of the PC's; the guest `longjmp`'s BR becomes `hos_longjmp`, which goes back
  there (`libs/src/guest/guest_Jump.cpp`).
- **An answered function** (`GUEST_ANSWER_SDK`) makes no call; **an import the host lacks** stops the game, naming it.

## Indirect calls and jumps

Code pointers are host function pointers, translated where they originate: the image's relocated slots right after it is
loaded (`libs/src/guest/guest_CodePointers.cpp`), addresses the code forms with `ADR` or `ADRP`+`ADD` at lift time, and the NVN procs the
host hands out. The build stops if the code forms an entry's address any other way.

A BLR calls the target as it is, and a BR that leaves the function is a tail call of it. Nothing is tested first: a null target
faults. A jump to an address below 4 GB in a crash report is a code pointer the lift did
not translate. `a64_guest_of` gives a host pointer's guest address for logs.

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

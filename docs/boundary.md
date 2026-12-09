# The typed boundary: game functions called from C++

libs and hrhost call a game function that libs does not port through a C++ declaration with a label. The build writes
the call's body, and the lift checks it against the function.

~~~cpp
#include "engine/engine_Boundary.h"

namespace gsys {
GUEST_CALL(frame_filter_draw) void DrawFrameFilter(void* pFilter, agl::DrawHolder& holder, u32 viewSlot, void* pTarget);
}
~~~

- `GUEST_CALL(label)` is `[[clang::annotate("hookshot.guest_call:label")]]` (`libs/include/engine/engine_Boundary.h`). The label
  is one of `games/oot/labels.txt`: never an address. A function may be a member function. The object is `x0`, and
  `const` is allowed. Virtual functions, templates, variadic functions and functions in an anonymous namespace are
  refused.
- Callers use the declaration as they would use any function. Its body is the boundary's: do not define it.
- A call that hrhost makes with a constant argument, or as one step of several, is a declaration in
  `hrhost/game_functions.h` (`hrhost::guest`), called by the hrhost function that wraps it.

## What the build does

1. `ounce tool boundary` (`ounce/builder/src/boundary.rs`) is a step of the renderer's meson build
   (`hrhost/meson.build`). It runs before the lift. It parses every header under `libs/include` and `hrhost/` that
   holds a `GUEST_CALL(`. It uses the clang that ounce links in process (`src/boundary_shim.cpp`), with the flags of
   `hrhost/spine.cpp` from `compile_commands.json`. A release ounce needs no separate libclang or Python.
2. The headers are parsed one folder at a time (the shards: `agl`, `engine`, `game`, `gsys`, `sead`, `hrhost`), as a
   translation unit each. libs holds headers that no one source includes together (two `agl::TextureData` classes).
   A shard keeps only its own headers' declarations. A declaration in a folder that is not in the list fails the step:
   add the folder to `boundary_shards` in `hrhost/meson.build`.
3. The generator classifies each parameter and the result as AAPCS64 does. It writes the bodies
   (`guest_calls_<shard>.cpp` in the build folder) and the inventory, `games/oot/boundary.tsv`.
4. The lift reads the inventory (`game.toml` `boundary`). Each row names `f_<label>`, and its registers are checked
   against the function's summary as `GUEST_FN`'s are. Example: a declared result in `s0` that the function does
   not write on every path fails the build. The error names the header and line.

The inventory is committed, like a lockfile. The step rewrites it only when it changes, so its diff shows each change
to the boundary. `tools/boundary/census.py` counts its rows (`guest_call`, per subsystem of the declaring header).

## The calling convention

The bodies put each argument where AAPCS64 puts it, run the lifted function on the guest's context
(`hrhost/guest_call.h`, `hos_guest_call` in `runtime/hos_hostcall.c`), and read the result where AAPCS64 returns it.

- Whole numbers, enums, `bool`, pointers and references go in `x0`-`x7`. A type of 4 bytes or less is zero-extended
  from 32 bits, as the inventory's `w` registers say. A `bool` result is its lowest bit.
- `float` and `double` go in `v0`-`v7`.
- A homogeneous aggregate (1 to 4 floats or doubles) goes in consecutive `v` registers. If it does not fit, it goes on
  the stack, and no later fraction takes a register (C.3).
- A composite of 16 bytes or less goes in one or two `x` registers. With 16-byte alignment it starts at an even
  register (C.9). If it does not fit, it goes on the stack, and no later whole number takes a register (C.13).
- A composite above 16 bytes is passed as a pointer to a copy the caller makes. A result above 16 bytes is written to
  the memory that `x8` names.
- Stack arguments take slots of at least 8 bytes, aligned to max(8, alignment). The call copies them below the guest's
  stack pointer, on the call's own stack.

A class passed by value must be trivially copyable (a `static_assert` in the body). Its size and alignment must be the
ones the generator saw. A class that cannot pass in registers (a non-trivial copy or destructor) is refused.

`libs/tests/boundary_fixture.h` and `test_boundary.cpp` check the bodies against these rules: HFAs, a spilled HFA, a large
composite by copy, an `x8` result, a 16-byte pair, an even register pair, stack arguments, narrow numbers and a member
function (`meson test -C build/zoo --suite libs test_boundary`). The classifier's own unit tests are in `boundary.rs`
(`cargo test --release -p ounce boundary`).

## Add a call

1. Find or add the function's label (`tools/re`, [reverse engineering](reverse-engineering.md)).
2. Declare it in the libs header where it belongs, with `GUEST_CALL(label)`.
3. `ounce build oot --exclusive`. Commit the change to `games/oot/boundary.tsv` and `tools/boundary/counts.tsv`
   (`python3 -I tools/boundary/census.py --write`) with it.

Porting the function moves its definition into libs. Then remove `GUEST_CALL`, and the row leaves the inventory.

# The typed boundary: game functions called from C++, and patched by it

libs and hrhost call a game function that libs does not port through a C++ declaration with a label. The build writes
the call's body, and the lift checks it against the function. The same way, a libs function replaces a game
function, or runs before it ([Patches](#patches)).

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

## Patches

~~~cpp
#include "engine/engine_Boundary.h"

namespace agl {
struct GpuJobs {
    // ...
    GUEST_REPLACE(job_gpu_sync) void EndList(DrawHolder& holder, u32 kind, s32 listIndex, bool submitsNow);
    GUEST_REPLACE(layer_lists_submit) static void SubmitLists(u32 kind, const lyr::LayerList* const* ppLists, s32 count, bool flushes, bool finishes);
};
struct DisplayFrame {
    // ...
    GUEST_REPLACE(frame_queue_present) GUEST_REPLACE(frame_present_b) void Present();
};
}  // namespace agl

// (a hook, for instance)
GUEST_HOOK(some_label) engine::PatchResult BeforeIt(void* pObject, u32 index);
GUEST_HOOK(other_label) engine::PatchResult InsteadOf(f32 scale, void* pView, engine::HookResult<s32>& result);
~~~

- `GUEST_REPLACE(label)` (`[[clang::annotate("hookshot.replace:label")]]`): every call of the game's function is a call
  of this one. Its arguments are read where AAPCS64 puts them, and its result is written where AAPCS64 returns it. One
  function may replace several game functions (a label each), when they take the same arguments.
- `GUEST_HOOK(label)` (`hookshot.hook:label`): this function runs first, on the same arguments, and returns
  `engine::PatchResult`. `Continue` runs the game's function after it, on the registers as the call left them: the hook
  writes none. `Replace` returns to the caller without it. When the game's function returns a value, the hook's last
  parameter is an `engine::HookResult<T>&`, `T` the game function's result: a hook that replaces leaves the result in
  its `value`, which is written where AAPCS64 returns a `T`. A hook that continues leaves the result to the game's
  function.
- The annotation goes on libs' own declaration, typed with libs' types: the entry calls that function, with no
  function between. A member function is called by its qualified name (`pJobs->agl::GpuJobs::EndList(...)`): an
  overload by the declared types, a `const` one on a `const` object, a `virtual` one as declared (never through the
  game object's table, which holds the game's functions), a `static` one with no object. The rules are otherwise a
  call's (a header, a label, no templates or variadic functions).
- Libs' function has the game function's shape: the object first for a member, the same parameters in the same
  registers. Where the game's function differs from libs' (it reads the object from a global, it has no parameter libs'
  has), libs gets the game's (a `static` member, an overload: `GpuJobs::BeginList(holder, kind, sortKey)` beside the
  one with `isHead`), not a wrapper that adapts. Read the game's function (`tools/re/re`) when in doubt.
- A `bool` parameter is the register's lowest bit, a narrower whole number (`u8`, `u16`, `s8`) its low bits: AAPCS64
  leaves the bits above undefined, and the entry drops them. Declare them as what they are.
- A patch's arguments are in registers (`x0`-`x7`, `v0`-`v7`), and its result is one register (`x0`, `w0`, `s0`,
  `d0`) or the memory `x8` names (a result above 16 bytes): the generator refuses stack arguments and results of two
  or more registers.
- Two patches of one label are an error. A call of a patched function (a `GUEST_CALL` of the same label) runs the patch;
  the two declarations must agree on the registers. (Better: call libs' function.)
- A header's shard is its folder's (`libs/include/agl`: `agl`), and a shard is one translation unit of every annotated
  header in it: a header that gains an annotation must compile beside the others. `agl_WindowBlit.h` declares
  `RenderTargetColor` rather than include `agl_DrawRecord.h`, which brings `agl_RenderTarget.h`'s own `TextureData`.

The generator writes each patch's entry into the same files as the calls' bodies: `hos_replace_<label>` or
`hos_hook_<label>`, a C function of the call's context (`hrhost::PatchEntry`, `hrhost/guest_call.h`; the context's
layout is `HOS_CTX_X` and `HOS_CTX_V` of `runtime/hos_guest.h`, which the runtime asserts). The inventory lists it as a
`replace` or `hook` row. The lift reads the row as a `PATCH_FUNC` without `word(...)` and `body(...)` (the game's
build, `game.toml`'s `[identity]`, pins what a label names): the lifted `f_<label>` tail-calls the entry, a hook's with
`orig` (the game's body, `hos_orig_<label>`, which the entry calls on `Continue`). The callers keep what the declared
registers say, as for any `PATCH_FUNC`, and the registers are checked against the game function's summary as a call's
are: a result the function does not write on every path, or an argument register its code reads that the declaration
lacks, fails the build. A `PATCH_FUNC` and a patch of one function fail it too.

An entry writes only the result: the registers the caller sees afterwards are a `PATCH_FUNC`'s. A `bool` result is 0
or 1, a whole number of 4 bytes or fewer is zero-extended from 32 bits (`w0`). `host_reads` (`cargo test`) does not
see the entries, which the generator writes: `libs/tests/test_boundary.cpp` checks them (arguments of each class, narrow
ones, a reference, members plain, `const`, `static`, `virtual` and overloaded, a result in `v0` and through `x8`, one
function for two labels, a hook that continues and one that replaces).

These replace the C relays of `games/oot/patches` (a `PATCH_FUNC` that converted the registers and called an
`extern "C"` entry of `hrhost/hr_host.h`, which cast its `void*` parameters to libs' types): the relay, its entry and
its prototype go. `tools/boundary/census.py` counts hrhost's casts of an untyped pointer to a libs type
(`hrhost_cast`), which may only fall.

## What the build does

1. `ounce tool boundary` (`ounce/builder/src/boundary.rs`) is a step of the renderer's meson build
   (`hrhost/meson.build`). It runs before the lift. It parses every header under `libs/include` and `hrhost/` that
   holds a `GUEST_CALL(`, a `GUEST_REPLACE(` or a `GUEST_HOOK(`. It uses the clang that ounce links in process (`src/boundary_shim.cpp`), with the flags of
   `hrhost/spine.cpp` from `compile_commands.json`. A release ounce needs no separate libclang or Python.
2. The headers are parsed one folder at a time (the shards: `agl`, `engine`, `game`, `gsys`, `sead`, `hrhost`), as a
   translation unit each. libs holds headers that no one source includes together (two `agl::TextureData` classes).
   A shard keeps only its own headers' declarations. A declaration in a folder that is not in the list fails the step:
   add the folder to `boundary_shards` in `hrhost/meson.build`.
3. The generator classifies each parameter and the result as AAPCS64 does. It writes the bodies
   and the patches' entries (`guest_calls_<shard>.cpp` in the build folder) and the inventory, `games/oot/boundary.tsv`.
4. The lift reads the inventory (`game.toml` `boundary`). A call's row names `f_<label>`, a patch's replaces the function,
   and the registers of each are checked against the function's summary as `GUEST_FN`'s are. Example: a declared result in `s0` that the function does
   not write on every path fails the build. The error names the header and line.

The inventory is committed, like a lockfile. The step rewrites it only when it changes, so its diff shows each change
to the boundary. `tools/boundary/census.py` counts its rows (`guest_call`, `replace`, `hook`,
per subsystem of the declaring header).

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

To replace a game function with libs' code, annotate libs' declaration of it with `GUEST_REPLACE(label)` (or
`GUEST_HOOK(label)`) and define it; build, and commit the inventory and the counts the same way.

Porting the function moves its definition into libs. Then remove `GUEST_CALL`, and the row leaves the inventory.

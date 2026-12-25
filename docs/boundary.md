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
  `const` is allowed. C++ virtual functions, templates, variadic functions and functions in an anonymous namespace are
  refused. A virtual function of the game's class is a `GUEST_VIRTUAL` ([Virtual functions](#virtual-functions)).
- Callers use the declaration as they would use any function. Its body is the boundary's: do not define it.
- A call that hrhost makes with a constant argument, or as one step of several, is a declaration in
  `hrhost/game_functions.h` (`hrhost::guest`), called by the hrhost function that wraps it.

## Patches

~~~cpp
#include "engine/engine_Boundary.h"

namespace agl {
namespace driver {
struct DriverQueues {
    // ...
    GUEST_REPLACE(job_gpu_sync) void EndList(DrawHolder& holder, u32 queue, s32 listIndex, bool submitsNow);
    GUEST_REPLACE(layer_lists_submit) static void SubmitLists(u32 queue, const lyr::LayerList* const* ppLists, s32 count, bool flushes, bool finishes);
};
}  // namespace driver
struct DisplayFrame {
    // ...
    GUEST_REPLACE(frame_queue_present) GUEST_REPLACE(frame_present_b) void Present();
};
}  // namespace agl

// (a hook, for instance)
GUEST_HOOK(some_label) engine::PatchResult BeforeIt(void* pObject, u32 index);
GUEST_HOOK(other_label) engine::PatchResult InsteadOf(f32 scale, void* pView, engine::HookResult<s32>& result);

// (a wrap: runs in the game function's place and calls its body as it chooses)
namespace movie {
struct Module {
    GUEST_WRAP(movie_module_play) bool Play(const char* pPath, const Ndve* pNdve,
                                            engine::Original<bool(Module*, const char*, const Ndve*)> original);
};
}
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
- `GUEST_WRAP(label)` (`hookshot.wrap:label`): this function runs in the game function's place, on the same arguments,
  and returns its result. Its last parameter, an `engine::Original<R(Args...)>`, calls the game's function (its body,
  `hos_orig_<label>`, as the game has it): `original(args...)` with the arguments the wrap chooses, the object first
  for a member function (a pointer, `const` for a `const` member), as often as it asks: before its own work, after
  it, with other arguments, or not at all. `R` and `Args` are the function's own (a `static_assert` in the entry).
  The original is a call as a `GUEST_CALL`'s body makes it (`hos_original_<label>`); its arguments and result go where
  AAPCS64 puts them, x8 for a result in memory.
- The annotation goes on libs' own declaration, typed with libs' types: the entry calls that function, with no
  function between. A member function is called by its qualified name (`pQueues->agl::driver::DriverQueues::EndList(...)`): an
  overload by the declared types, a `const` one on a `const` object, a `virtual` one as declared (never through the
  game object's table, which holds the game's functions), a `static` one with no object. The rules are otherwise a
  call's (a header, a label, no templates or variadic functions).
- Libs' function has the game function's shape: the object first for a member, the same parameters in the same
  registers. Where the game's function differs from libs' (it reads the object from a global, it has no parameter libs'
  has), libs gets the game's (a `static` member, an overload: `DriverQueues::BeginList(holder, queue, sortKey)` beside the
  one with `isHead`), not a wrapper that adapts. Read the game's function (`tools/re/re`) when in doubt.
- A `bool` parameter is the register's lowest bit, a narrower whole number (`u8`, `u16`, `s8`) its low bits: AAPCS64
  leaves the bits above undefined, and the entry drops them. Declare them as what they are.
- A patch's arguments are where AAPCS64 puts them: in registers (`x0`-`x7`, `v0`-`v7`), and past them on the stack
  at the call's SP (`gpu_pool_create`'s ten arguments, say), which the entry reads there (`PatchEntry::StackWhole`,
  `StackBytes`: an 8-byte slot or more each, a whole number as its register would hold it). Its result is one
  register (`x0`, `w0`, `s0`, `d0`; a composite of 8 bytes or fewer is its bytes in `x0`) or the memory `x8` names
  (a result above 16 bytes). A `GUEST_REPLACE`'s composite of 9 to 16 bytes is its bytes in `x0` and `x1` (`x0_x1`:
  the entry writes both, and the lift takes both as written); the generator refuses other results of two or more
  registers.
- A class that is not trivially copyable (a user-provided copy constructor or destructor) is returned in memory at
  `x8`, whatever its size, as the C++ ABI returns it; the entry makes it there (`std::construct_at`). Where the game
  returns a small struct through `x8`, its class was such a class: libs' mirror is one too. Only a `GUEST_REPLACE` or
  a `GUEST_HOOK` returns one (a body cannot take over the game's object); as a parameter it is refused (pass a pointer).
- Two patches of one label are an error. A call of a patched function (a `GUEST_CALL` of the same label) runs the patch;
  the two declarations must agree on the registers. (Better: call libs' function.)
- A header's shard is its folder's (`libs/include/agl`: `agl`), and a shard is one translation unit of every annotated
  header in it: a header that gains an annotation must compile beside the others.

The generator writes each patch's entry into the same files as the calls' bodies: `hos_replace_<label>`,
`hos_hook_<label>` or `hos_wrap_<label>`, a C function of the call's context (`guest::PatchEntry`, `libs/include/guest/guest_BoundaryCode.h`; the context's
layout is `HOS_CTX_X` and `HOS_CTX_V` of `libs/include/guest/hos_guest.h`, which the runtime asserts). The inventory lists it as a
`replace`, `hook` or `wrap` row. The lift reads the row as a `PATCH_FUNC` without `word(...)` and `body(...)` (the game's
build, `game.toml`'s `[identity]`, pins what a label names): the lifted `f_<label>` tail-calls the entry, a hook's and a
wrap's with `orig` (the game's body, `hos_orig_<label>`, which a hook's entry calls on `Continue` and a wrap's
original calls). The callers keep what the declared
registers say, as for any `PATCH_FUNC` (a row whose `stack` column is not 0 adds `sp`: the callers keep SP in the
context, where the entry finds the arguments the call put on the stack), and the registers are checked against the game function's summary as a call's
are: a result the function does not write on every path, or an argument register its code reads that the declaration
lacks, fails the build. A `PATCH_FUNC` and a patch of one function fail it too.

An entry writes only the result: the registers the caller sees afterwards are a `PATCH_FUNC`'s. A `bool` result is 0
or 1, a whole number of 4 bytes or fewer is zero-extended from 32 bits (`w0`). `host_reads` (`cargo test`) does not
see the entries, which the generator writes: `libs/tests/test_boundary.cpp` checks them (arguments of each class, narrow
ones, a reference, members plain, `const`, `static`, `virtual` and overloaded, a result in `v0` and through `x8`, one
function for two labels, a hook that continues and one that replaces, a wrap whose original runs with other arguments,
of a function and of a member with a result in memory, a composite in `x0`, a class returned in memory, arguments on the stack).

These replace the C relays of `games/oot/patches` (a `PATCH_FUNC` that converted the registers and called an
`extern "C"` entry of `hrhost/hr_host.h`, which cast its `void*` parameters to libs' types): the relay, its entry and
its prototype go. The boundary's census (`ounce lint`) counts hrhost's casts of an untyped pointer to a libs type
(`hrhost_cast`), which may only fall.

## The SDK's functions and the supervisor calls

~~~cpp
#include "engine/engine_Boundary.h"

namespace nv {
// libs' function in place of the SDK's nv::GetGraphicsMemoryInfo(nv::MemoryInfo*)
GUEST_REPLACE_SDK() void GetGraphicsMemoryInfo(MemoryInfo* pInfo);
}
namespace nn::aoc {
GUEST_ANSWER_SDK(0, "no add-on content is installed") s32 CountAddOnContent();
}
namespace guest {
// svc 0x0C (-, handle) -> (result, priority)
GUEST_SVC(0x0C) nn::Result GetThreadPriority(engine::SvcOut<s32>& priority, Handle thread);
}
~~~

- **`GUEST_REPLACE_SDK(option...)`** (an `HLE(symbol)` by type): the image's symbol that is this very declaration's in
  C++ is libs' function. The name, the namespaces, the class and the parameters' types make the symbol, so a wrong
  signature stops the lift ("functions no module of this image has"). The result is not in a symbol: read the SDK's
  function for it. The game's imports and the SDK's own calls reach the entry `imp_<symbol>`.
  Options, in any order:
  - a symbol, where libs cannot spell the function as the SDK does: a constructor (as a `static` member that takes the
    object), a C function, a class of another name;
  - `sdk(min)` or `sdk(min, max)`: the SDK majors that have the function (another image leaves it out);
  - `clobbers("why")`: a call keeps no register (a function that switches the context).
- **`GUEST_ANSWER_SDK(value, "why", option...)`** (a `PATCH_ANSWER`): the lifter writes the value to `x0` where the game
  calls the function, and the host is not called. Do not define the function: its body returns the value to libs too.
- **`GUEST_SVC(number)`** (an `SVC`): the declaration is the call's C wrapper. A parameter is read from the register of its
  place. An `engine::SvcOut<T>&` is a result: the first in `x1`, the next in `x2`, whatever its own place. The function's
  result is in `x0`. A last parameter `engine::SvcAddress` gets the address of the `svc`. Everything is one register: no
  floats, no class above 8 bytes.
- A class that `libs` declares and the SDK's symbol names must be a class of that name (`struct` and `class` are the same).
  `u64` and `s64` are the console's `unsigned long` and `long`; the generator puts that right on Windows.
- A `PATCH_FUNC_SYM(symbol)` is a function in the image that has a body: give it a label and use `GUEST_REPLACE(label)`, or
  `GUEST_REPLACE_SDK(symbol)`, whose operands the lift does not check against the body.
- **Who calls** ([guest_Context.h](../libs/include/guest/guest_Context.h)): a patch whose last parameter is a
  `guest::ReturnAddress` gets the guest address its call returns to (`x30`; also a `GUEST_REPLACE`'s, a `GUEST_HOOK`'s and a
  `GUEST_WRAP`'s, before the result or the original). A `GUEST_REPLACE_SDK` may take `guest::CallFrames` instead: with it the
  frame pointer (`x29`), from which the callers' return addresses can be read; the lift then keeps `x29` in the context for the
  call. Neither is an argument of the game's function, so the function's symbol is given by name. The other registers have
  no typed form.

The generator writes the entries beside the patches'; the twin has nothing to compare them with. The inventory has an `sdk`,
an `answer` and a `svc` row each, at address 0: the label is the symbol (`<symbol>=0x<value>` for an answer) with its `sdk(...)`
and `clobbers` after a space, or the number. The lift reads them as the declarations of `runtime/patch.h`, and one symbol
declared both ways is an error.

## Virtual functions

~~~cpp
#include "engine/engine_Boundary.h"

namespace gsys {
struct GUEST_CLASS(vt_model_unit) ModelUnit : ModelUnitBase, ModelEventHandler {
    // ...
    GUEST_VIRTUAL(0x78) void CalcBoneWorldMatrix(nn::util::MatrixRowMajor4x3f* pOut, s32 bone) const;
};
}  // namespace gsys

struct GUEST_CLASS(vt_job_queue) JobQueue {
    GUEST_VIRTUAL_DEFAULT(0x20, job_queue_lock_own, LockOwn) void Lock();   // the game's own lock: libs' port runs
    void LockOwn();
    GUEST_VIRTUAL_IS(0x28, job_queue_unlock_own) bool HasOwnUnlock() const;
};

GUEST_CODE(vfx_draw_key_a) f32 CallDrawKey(engine::GuestCode code, nn::vfx::EmitterSet* pSet, const DrawKeyArgs* pArgs);
~~~

- `GUEST_CLASS(label, ...)` names the game vtables a libs class mirrors: labels of `games/oot/vtables.txt` (an address
  and a `vt_` label a line), never an address. A class whose objects the game makes of several unrelated classes names
  each.
- `GUEST_CLASS()`, of no label: the unchecked form, for a class whose vtable is not known (the image's code that makes
  its objects was not found). Its `GUEST_VIRTUAL`s are generated and called as any class's, but nothing checks their
  slots or registers (the census counts each as `virtual_unchecked`), so the lint wants each slot cited in
  `tools/boundary/unchecked-slots.tsv`: a call of the game's whose `ldr` loads it (checked against the image when the
  tools/re export is at hand; the registers still are not: read the call's arguments when citing it, as the decal
  item's ninth, on the stack, showed). A `GUEST_VIRTUAL_DEFAULT` or `GUEST_VIRTUAL_IS` needs a vtable that holds its
  function: the generator refuses them here. Name the vtable once it is found.
- `GUEST_VIRTUAL(slot)` on a member function of such a class: the slot is its byte offset in the vtable. The boundary
  defines the member: it reads the object's own vtable (the game's, the object's first word), calls what the slot
  holds with the registers AAPCS64 gives the declared parameters, and reads the result as a call's. The member is a
  plain one: not C++ `virtual`, not `static`. Callers call it as any member; no slot or name at the call.
- `GUEST_VIRTUAL_DEFAULT(slot, label, port)`: devirtualized as the game does it, where the game compares the slot with
  its default function and runs that inline. When the slot holds `label`, the member `port` (libs' port of it, the
  same parameters) runs; else the slot's function.
- `GUEST_VIRTUAL_IS(slot, label)`: `bool Name() const`, whether the object's slot holds the game's function `label`
  (a class test, as the game makes it).
- `GUEST_CODE(label, ...)`: a call through a code pointer that is no vtable slot (a callback the game registered, a field
  of its data). The first parameter is the code (`engine::GuestCode`), the others the arguments. The labels are the
  functions known to be called so; without one, nothing checks the call (the census counts it as `code_unchecked`).

The lift checks each `GUEST_VIRTUAL` in every vtable its class names and in every vtable it finds derived from one:
a run of relocated words that each hold a function's entry, at least as long as the named one, with the same function
in at least two of its slots and in at least half of them (the image has no class hierarchy; a derived class inherits
the slots it does not override; an HLE'd entry or the pure virtual stand-in in a slot counts for neither, so two
unrelated abstract classes do not derive from each other). The function in the slot is checked as a call's: a slot past the vtable's end, a
result the function does not write on every path, or an argument register it reads that the declaration lacks fails
the build. A wrong slot, such as +0x800 for +0x100, fails it as "outside the vtable". A result in `x0` that is also
an operand (the object, a first argument) counts as written on a path that leaves it: the function returns its
argument there, as a run-time cast returns its object. A slot that holds libc++abi's `__cxa_pure_virtual`
(`std_cxa_pure_virtual`, an abstract class's) is no function a call reaches and is not checked. A `GUEST_VIRTUAL_IS` fails
when neither the vtable nor one derived from it holds the function there; a `GUEST_VIRTUAL_DEFAULT`'s default and a
`GUEST_CODE`'s targets are checked as calls.

The inventory has a `virtual` row a vtable (labelled `<vtable>+0x<slot>`, at the vtable's address; `-+0x<slot>`
at 0 for a class of `GUEST_CLASS()`, which the lift skips), a `virtual_default` row for a default, a `virtual_is`
row (`<vtable>+0x<slot>=<label>`) with a `name` row of its function, and a `code` row a known target (`-` for none).

A run-time cast (sead's `RuntimeTypeInfo`: the object itself when it is of the class, else null) is a `GUEST_VIRTUAL`
`Cast(const void* pType)` of the class root's, shared by every caller: `sead::Framework`, `sead::FrameBuffer`,
`sead::TaskBase`, `sead::HeapRoot`, `sead::FileDeviceRoot`, `sead::CameraRoot`, `sead::ProjectionRoot`, `agl::lyr::Layer`,
`agl::utl::ParameterObjHeader`, `engine::res::Resource`, `engine::res::Factory`, `engine::Job`. Its argument is the
address of the class's type object, a guarded static of the game's that `engine::MakeTypeObject` makes as the game does.
A parameter class's static and its table are an `agl::utl::ParameterTypeId` (the parent casts of `GetInheritedValue`
and `CastParameterObject` take it); one whose static is not named yet is empty, and a cast to it is fatal.

### C++ virtual calls

A plain C++ virtual call reads the object's vtable as the host's. On an object the game made, whose vtable holds the
lifted functions' addresses, it jumps to the function in the C++ slot (not the game's) with the object where that
function's context belongs: a crash, or worse, only when it runs (the polish's, 7e3ece67a; the pipeline listener's, whose
fifth C++ virtual was the game's slot +0x20, e64d96dff). `ounce lint` finds them (`ounce/builder/src/lint/virtuals.rs`):
it parses libs/src and hrhost with the build's compile database, `work/renderer/compile_commands.json`, and fails on
each call through a vtable (not qualified, not final, and each delete of a class with a virtual destructor) on a class
libs constructs no object of (nor of a class derived from it), in a function the boundary's entries reach
(`GUEST_REPLACE`, `GUEST_HOOK`, `GUEST_WRAP`, hrhost's functions, and what they call, reference, construct or
override). The calls nothing reaches yet are counted in a note: they fail once a function that reaches them is connected.
Convert such a call: the class a `GUEST_CLASS` (its vtable labels when known) and the function a `GUEST_VIRTUAL` at the
game's slot. A class whose objects libs alone makes where the scan does not see it goes in
`tools/lint/host-virtuals.tsv` with why; `tools/lint/game-virtuals-todo.tsv` counts those found and not converted yet,
and may only fall.

### Banned

The untyped calls these forms replaced (`CallVirtual<`, `CallCode<`, `GetVirtual(`, the slot constants) are gone.
`RunCode(` is `guest::GuestCall`'s own (`libs/include/guest/guest_BoundaryCode.h`, which the generated bodies call) and banned elsewhere in
`libs/` and `hrhost/`: `ounce lint` reports each use as an error,
`[banned] <mechanism> in <file>:<line>`, whatever `counts.tsv` says. Declare the call instead: `GUEST_VIRTUAL` on the
class's member, `GUEST_CODE` for a code pointer.

## What the build does

1. `ounce tool boundary` (`ounce/builder/src/boundary.rs`) is a step of the renderer's meson build
   (`hrhost/meson.build`). It runs before the lift. It parses every header under `libs/include` and `hrhost/` that
   holds a `GUEST_CALL(`, a `GUEST_REPLACE(`, a `GUEST_HOOK(`, a `GUEST_WRAP(`, a `GUEST_VIRTUAL` (any of its forms) or a `GUEST_CODE(` (the labels from
   `games/oot/labels.txt`, the vtables from `games/oot/vtables.txt`). It uses the clang that ounce links in process (`src/boundary_shim.cpp`), with the flags of
   `hrhost/spine.cpp` from `compile_commands.json`. A release ounce needs no separate libclang or Python.
2. The headers are parsed one folder at a time (the shards: `agl`, `engine`, `game`, `gsys`, `nn`, `sead`, `tera`, `ui2d`, `hrhost`), as a
   translation unit each.
   A shard keeps only its own headers' declarations. A declaration in a folder that is not in the list fails the step:
   add the folder to `boundary_shards` in `hrhost/meson.build`.
3. The generator classifies each parameter and the result as AAPCS64 does. It writes the bodies
   and the patches' entries (`guest_calls_<shard>.cpp` in the build folder) and the inventory (`boundary.tsv` there,
   which `ounce build` copies to `work/oot/boundary.tsv` when it changed).
4. The lift reads the inventory (`game.toml` `boundary`). A call's row names `f_<label>`, a patch's replaces the function,
   and the registers of each are checked against the function's summary as `GUEST_FN`'s are. Example: a declared result in `s0` that the function does
   not write on every path fails the build. The error names the header and line, and for a register the code reads
   that no operand gives, where: the instruction (`(a patch row)` when a row's operand reads it), or the call whose
   callee (up to 4 calls deep) reads it.

### The register check's exceptions

The check is a liveness analysis that does not follow the flags along a path, so a few reads it reports are on paths
the game never takes. `game.toml`'s `[[boundary_written]]` lists them, one instruction each: `pc`, the game's `word`
there (checked), `regs` (`x3`, `w18`, `v16-v31`) and `why`. The check takes those registers as written just before
the instruction; the lifted code does not change. An exception no check reaches, or one with a register that without
the exceptions is not live both just before it and at its function's entry, fails the build as stale. Before adding
one, read the code (`tools/re/re`) on every path from the instruction: an argument the function really takes belongs in
the declaration. The kinds there today:
- an inlined string compare (sead's, bounded at 4 MiB): `csel wR, wR, wzr, ne` then `csel wR, wR, wD, eq` keep wR only
  while the bytes are equal and not 0, which goes round the loop again; each way out writes wR first, or (the bound)
  skips its test;
- a branch that repeats an earlier test of the same register, taken only on the way that loaded the register;
- a diagnosis row (`state_snap.c`, `debug.snap`) that takes every register as it is at a function's entry.

A `GUEST_REPLACE`'s function is checked without its own rows (`PATCH_AT`, `PATCH_AT_SITE`; `summary::code_entry_reads`):
its body runs only in the twin (`hos_orig_<label>`, on the call's whole context), so a row there, such as a diagnosis
row at the entry that takes every register, reads no operand of the declaration and needs no exception. Its callees'
rows count, as for any call.

The inventory is made from the declarations and never committed: the declarations in the headers are the record of
the boundary, and their diff shows each change to it. Every build writes `work/oot/boundary.tsv`, and a command that
reads it without a build (`ounce lint`, `ounce nvn`, `ounce statecmp`, `tools/re`, `ounce tool tables oot`) makes it
current first ([tables.rs](../ounce/builder/src/tables.rs)): Ninja runs the step only when a header it read changed.
Its last column, `declared` (file:line), is for people and the ports map's harvest: nothing compares it, and the lift
reads the inventory without it, so a declaration that only moved lifts nothing again. Its `replace`, `hook` and
`virtual_default` rows are also ports, and the ports map, `work/oot/ports.tsv` (made the same way), maps them with the
f_ citations in libs' comments. `games/oot/vtable_facts.tsv` checks `vtables.txt` and the classes'
sizes against the image ([the ports map and the vtable checks](ports.md)). The census (`ounce lint --census`) counts its rows
(`guest_call`, `replace`, `hook`, `wrap`, `virtual`, `virtual_is`, `code`, `code_unchecked`, `virtual_unchecked`, a
declaration once, per subsystem of the declaring header).

The libs tests have no game: `libs/meson.build` runs the step with `--stubs` over `libs/include`, and each body it
writes stops the test with the function's name. The stubs are weak, so a test fakes a game function (a
`GUEST_VIRTUAL` member too) by defining it.

## The calling convention

The bodies put each argument where AAPCS64 puts it, run the lifted function on the guest's context
(`libs/include/guest/guest_BoundaryCode.h`, `hos_guest_call` in `libs/src/guest/guest_Call.cpp`), and read the result where AAPCS64 returns it.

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
3. `ounce build oot --exclusive` (it writes the inventory, `work/oot/boundary.tsv`). Commit the change to
   `tools/boundary/counts.tsv` (`ounce lint --write-counts`) with it, when a count moved.

To replace a game function with libs' code, annotate libs' declaration of it with `GUEST_REPLACE(label)` (or
`GUEST_HOOK(label)`) and define it; build, and commit the counts the same way. The inventory and the ports map are
the build's, never committed.

Porting the function moves its definition into libs. Then remove `GUEST_CALL`, and the row leaves the inventory. Cite
the game's function beside the port (`// f_<address>` or its label) so the ports map has it ([ports](ports.md)).

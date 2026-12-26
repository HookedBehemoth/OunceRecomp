# The typed boundary: game functions called from C++, and patched by it

libs calls a game function that libs does not port through an annotated C++ declaration, and a libs function
replaces a game function the same way. The build writes the bodies, and the lift checks each declaration's registers
against the game's function. The everyday forms are in [libs/README.md](../libs/README.md#calling-the-game), each macro's
comment in `libs/include/engine/engine_Boundary.h`; this page has the rules that a build error does not explain.

## Calls

- `games/oot/labels.txt` has the function's address beside the declaration's qualified name; overloads that are declared have their
  parameters there too, as the build error or `boundary.tsv` spells them. Each function has one declaration. C++ virtual functions, templates, variadic functions and
  functions in an anonymous namespace are refused. Do not define a `GUEST_CALL`: its body is the boundary's.
- A class passed by value must be trivially copyable.
- A new header folder goes in `boundary_shards` (`libs/boundary/meson.build`). A shard is one translation unit of all its annotated
  headers: a header that gains an annotation must compile beside the others.
- The libs tests have no game: each generated body stops the test with the function's name. The stubs are weak, so a test
  fakes a game function by defining it.

## Patches

- `GUEST_REPLACE()`: every call of the game's function is a call of this one. One function may replace several with
  the same arguments (its name at each address in `labels.txt`).
- `GUEST_HOOK()` runs first and returns `engine::PatchResult`: `Continue` runs the game's function after it, `Replace` returns
  without it, with the result in a last parameter `engine::HookResult<T>&`.
- `GUEST_WRAP()` runs in its place, with a last parameter `engine::Original<R(Args...)>` that calls the game's body as often as
  it asks.
- Libs' function has the game function's shape. Where the game's differs from libs' (it reads the object from a global, it
  has no parameter libs' has), libs gets the game's (a `static` member, an overload), not a wrapper that adapts.
- The lift refuses a replacement that leaves out a result which the game's callers read (a second register too, and through callers
  that pass it on). It does not see calls through pointers and virtual tables: read the end of the game's function for its result.
- Declare a `bool` or a narrow number as what it is: AAPCS64 leaves the register's upper bits undefined, and the entry drops
  them.
- Where the game returns a small struct through `x8`, its class was not trivially copyable: libs' mirror is not either.
- Two patches of one function are an error.
- A last parameter `guest::ReturnAddress` gets the address the call returns to ([guest_Context.h](../libs/include/guest/guest_Context.h)).

## The SDK's functions and the supervisor calls

- **`GUEST_REPLACE_SDK(option...)`**: the declaration's own C++ symbol is the SDK's function, so a wrong signature stops the lift
  ("functions no module of this image has"). The result is not in a symbol: read the SDK's function for it. Options: a symbol
  where libs cannot spell it (a constructor, a C function), `sdk(min[, max])`, `clobbers("why")`.
- **`GUEST_ANSWER_SDK(value, "why")`**: the lifter writes the value where the game calls the function. Do not define it.
- **`GUEST_SVC(number)`**: a parameter is the register of its place; `engine::SvcOut<T>&` are results (`x1`, `x2`, ...); the function's
  result is in `x0`. One register each.
- An SDK function that has a body in the image is better given a line in `labels.txt` and a `GUEST_REPLACE`: the lift does not check a
  `GUEST_REPLACE_SDK(symbol)`'s operands against the body.

## Virtual functions

- `GUEST_CLASS(label, ...)` names the game vtables a class mirrors, from `games/oot/vtables.txt`. `GUEST_CLASS()`, for a vtable not
  known, is unchecked: `ounce lint` wants each of its slots cited in `tools/boundary/unchecked-slots.tsv`. Read the call's arguments
  when you cite one: nothing checks the registers. Name the vtable once it is found.
- `GUEST_VIRTUAL(slot)`: the slot is a byte offset. `GUEST_VIRTUAL_DEFAULT(slot, port)`: where the game compares the slot with its
  default function and runs that inline, libs' port runs (`labels.txt` has the default by the port's name). `GUEST_VIRTUAL_IS(slot, name)`: whether the slot holds that function.
- `GUEST_CODE(name, ...)`: a call through a code pointer that is no vtable slot; the names are the functions known to be
  called so, without one nothing checks the call.
- The lift checks a slot in the named vtables and in those it finds derived from them. A slot of `__cxa_pure_virtual` is not
  checked.
- A run-time cast is the class root's shared `Cast(const void* pType)`; its argument comes from `engine::MakeTypeObject` or an
  `agl::utl::ParameterTypeId`. A cast to one whose static is not named yet is fatal.

### C++ virtual calls

A plain C++ virtual call on an object the game made jumps into the lifted code with the object where that function's
context belongs: a crash, or worse, only when it runs. `ounce lint` finds those the boundary's entries reach
(`ounce/builder/src/lint/virtuals.rs`). Convert the class to a `GUEST_CLASS` and the function to a `GUEST_VIRTUAL` at the game's slot. A
class whose objects libs alone makes where the scan does not see it goes in `tools/lint/host-virtuals.tsv` with why;
`tools/lint/game-virtuals-todo.tsv` may only fall.

From the same scan `ounce lint` also finds:

- **a function of libs that nothing in the executable reaches** (`unreached.rs`): connect it, or delete it. One that waits is a
  row of `tools/lint/unreached.tsv` with why;
- **the host's `new`, `delete` or `malloc` in a folder of the game's objects** (`host_memory.rs`): take the game's heap
  (`sead/sead_Heap.h`). Memory that is libs' own from its making to its end is a row of `tools/lint/host-memory.tsv`.

### Banned

`CallVirtual<`, `CallCode<`, `GetVirtual(` and `RunCode(` (outside `guest_BoundaryCode.h`) are errors of `ounce lint`: declare a
`GUEST_VIRTUAL` or a `GUEST_CODE`. So is a weak symbol: what nothing defines must be a link error, not 0.

## What the build makes

`ounce tool boundary` parses the headers with the clang linked into ounce and writes the bodies, the entries and the
inventory, `work/oot/boundary.tsv`, which the lift, the lint, `tools/re` and the [ports map](ports.md) read. It is never committed: the
declarations are the record. Commit `tools/boundary/counts.tsv` when a count fell (`ounce lint --write-counts`).

### The register check

A declared result the function does not write on every path, or an argument register its code reads that the
declaration lacks, fails the build; the error names the instruction. Such an argument mostly belongs in the
declaration: read the code (`tools/re/re`) on every path first.

The check does not follow the flags along a path, so a few reads it reports are on paths the game never takes. `game.toml`'s
`[[boundary_written]]` lists them, one instruction each, with why. The kinds there: an inlined string compare whose `csel` keeps a
register only while the bytes are equal; a branch that repeats an earlier test of the same register; a diagnosis row that
takes every register at a function's entry. A stale exception fails the build.

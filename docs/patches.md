# Write a patch

This page shows you how to change what the game does: run host code at a guest instruction, replace a guest function,
or stand in for an SDK function. Read it before you add or change a declaration in `runtime/` or `games/<game>/patches`.

A patch is a C declaration at file scope in a host source file, next to the host function it runs. The lifter reads
the declarations with a fixed-grammar scanner (`ounce/lift/src/patch.rs`); the compiler expands the same text into the
host function's prototype. The authoritative description of every macro, mode and operand is the comment at the top of
`runtime/patch.h`.

## Choose the kind of patch

| To do this | Declare | Needs a new lift |
|---|---|---|
| Run host code after, before, or instead of one instruction, including an indirect call | `PATCH_AT(pc, word(W), mode, result, fn, operand...) { ... }`, plus `PATCH_AT_SITE(...)` for further sites | No |
| Watch every call of a function without changing it | `PATCH_AT` at the function's entry with mode `before` and result `none` | No |
| Replace a guest function | `PATCH_FUNC(addr, word(W), body(H), aapcs, result, fn, [orig,] operand...) { ... }` | No |
| Replace a function the image exports by name | `PATCH_FUNC_SYM(symbol, aapcs, result, fn, ...) { ... }` | No |
| Replace a game function with a libs function, or run one before it | `GUEST_REPLACE(label)` or `GUEST_HOOK(label)` on libs' declaration ([the typed boundary](boundary.md#patches)) | No |
| Implement an SDK function the game imports | `HLE(symbol, effect...) { ... }` | Yes |
| Answer an SDK function with a constant (no host code: each direct call becomes the constant) | `PATCH_ANSWER(symbol, value, "why");` | Yes |
| Implement an NVN proc | `NV(name, effect...) { ... }` in `runtime/nvn_native.c` | No |
| Send the guest's accesses of an image variable through a thread-local address (a per-thread copy) | `PATCH_REDIRECT(addr, size, cell, slots(slot, ...), "why");` | Yes |
| Replace one instruction word, no-op an instruction, or branch over a range | `PATCH_WORD(pc, word(W), new, "why");`, `PATCH_NOP(pc, word(W), "why");`, `PATCH_SKIP(pc, word(W), to, "why");` | Yes |
| Name the image's data or a lifted function | `IMAGE_DATA(addr, type, name);`, `IMAGE_FN(addr, f_label);` in the image header | Yes |
| Call a guest function, or a code pointer, from C | `GUEST_FN(addr, result, fn, as(reg, type, name)...);`, `GUEST_FN_PTR(fn, result, as(...)...);` (C++: `GUEST_CALL(label)`, `GUEST_VIRTUAL`, [the typed boundary](boundary.md)) | Yes |

A few real declarations, one per kind:

```c
PATCH_AT(0x8009a474, word(0x94ef225b), instead, none, hos_oot_calc_sleep, as(x0, ns), as(k(0x8009a478), lr)) { ... }
PATCH_AT(0x8005e9a4, word(0x94d17fa7), before, none, pools_heap_block) { nvn_pool_role_begin(NVN_POOL_ROLE_HEAP, "..."); }
PATCH_FUNC(0x8005ed00, word(0xd503237f), body(0xa0d86942ab307816), aapcs, x0, spine_dta_alloc,
           orig, as(x0, dta), as(x2, desc), as(x3, flags), as(x30, lr)) { ... }
PATCH_FUNC_SYM(strlen, aapcs, x0, hos_strlen, as(x0, s)) { return strlen((const char *)GP(s)); }
PATCH_ANSWER(_ZN2nn3aoc17CountAddOnContentEv, 0, "0: no add-on content");
```

To run an engine function as `libs/` code, annotate the libs function that does it with `GUEST_REPLACE(label)`
([the typed boundary](boundary.md#patches)): the build writes the entry and the lift replaces the function. The older
form, a `PATCH_FUNC` in `games/oot/patches/frame_spine*.c` whose body calls an `extern "C"` entry of `hrhost/`, remains for
the patches not moved yet. `hrhost/` calls the game code that `libs/` does not port
through `GUEST_CALL` declarations ([the typed boundary](boundary.md)). See [libs](../libs/README.md) and
[the module](graphics/hr-in-process.md).

## Write the declaration

1. Read the function first. To see its guest code and lifted output, run:

   ```sh
   ounce/target/release/ounce-lift dump --game games/oot <address or label>
   ```

2. Print the site's facts and a declaration to start from:

   ```sh
   ounce/target/release/ounce-lift site --game games/oot <address or label>
   ```

   It prints the instruction and its neighbors, every path into the instruction (branches, jump tables, other
   entries), the registers live in and out, the function's call-boundary record, the declarations already in that
   function, and a `PATCH_AT` with its `word(...)` filled in. At a function's entry it also prints the `PATCH_FUNC`
   form with its `body(...)` hash. The command takes a few seconds.

3. Paste the declaration next to its host function and write the body. Declare only the operands the body uses: each
   one widens what the function's callers must keep in the context.

4. If the file is new, add it to the `patches` list in `games/oot/game.toml`. A patch file holds the game's addresses;
   the runtime holds none. Where the runtime's own work needs the game, it calls a hook point of
   `runtime/game_hooks.h`, and the game's `patches/hooks.c` fills it.

5. Check every declaration against the plan:

   ```sh
   ounce/target/release/ounce-lift check --game games/oot --all
   ```

   It runs the checks the build runs and prints each error with its `file:line`. When everything fits, it ends with
   `N declarations checked against the plan, 0 errors`.

6. Build ([Build and iterate](lifter-build.md)). Only the partitions whose functions the declaration touches are
   lifted and compiled again.

To see what a declaration costs, run `check <file:line>`, or `check -` with a proposed declaration on standard input.
It recomputes the summaries without the declaration and lists the functions and call sites whose kept registers
change. It takes about two minutes and several GB of memory, so run it like any other heavy job. `report` prints the
local cost of every declaration, costliest first, in about half a minute, and each answer's direct call sites.

## Rules the scanner and the build enforce

- `word(...)` is the instruction's or the function's first word, and `body(...)` is a hash of the function's body. Both
  are checked at the build, so a different game version stops the build instead of patching the wrong code. The
  build's error names the expected values.
- A declaration stands at file scope, outside `#if`, and is never produced by another macro. In a `.cpp` file a
  namespace and an `extern "C"` block count as file scope. The functions the lifted code calls get C linkage there.
- A `before` row cannot sit on a branch target, a jump-table target, or another function's entry. Its own function's
  entry is allowed: the row then runs on every call.
- An `instead` row replaces a BL or BLR (the call is not made), or replaces another instruction's result. The
  declared result must then be that instruction's destination register.
- A row's result and `io(...)` registers must be caller-saved or written by the instruction itself, so a row never
  changes what its function preserves.
- The build compares the compiled host's declarations with the scan. A declaration that one of them sees and the other
  does not stops the build.

## Edit an instruction word

A word patch changes the game's code the way an edit of the binary would. The lifter lifts the new word as if it were
the game's, and the image the game runs from holds it too, so code that reads instruction words at run time sees the
edited word.

- `PATCH_WORD(pc, word(W), new, "why");` puts the instruction word `new` at `pc`.
- `PATCH_NOP(pc, word(W), "why");` puts a NOP there. It removes a store, a call (BL or BLR), or any other instruction.
- `PATCH_SKIP(pc, word(W), to, "why");` puts an unconditional branch to `to` there. The target must be in the same
  function and within 128 MiB; the lifter computes the offset.

The patch author owns what the replaced or skipped code computed. The lifter checks no liveness: a register or memory
word that the removed code wrote and later code reads keeps whatever it held.

Rules the build enforces for word patches:

- `word(...)` is the game's word at `pc`. Every `word(...)` and `body(...)` of other declarations also asserts the
  game's words, so a function with a word patch keeps its `body(...)` hash.
- One word patch per address.
- A `PATCH_AT` at a patched address must use mode `before`: it runs on the edge into the edited instruction. A skip's
  target is a branch target, so a `before` row cannot sit there.
- The patched address must be in a lifted function whose body runs. A word patch in a function that a `PATCH_FUNC`
  without `orig` replaces stops the build.

A word patch changes the image that the discovery and the plan are made from, so `check <file:line>` does not compute
its cost, and `check -` refuses a word patch that the build has not lifted.

## Name the image

The game's one image header (`image_symbols` in `games/<game>/game.toml`; for OoT `games/oot/patches/image_symbols.h`)
names what the host reads in the image. The lift reads it and defines each name at its address, so host code uses a
typed symbol instead of looking an address up at run time (`hos_img_addr`, `IMG64`, `a64_guest_of`). C and C++ files
include it. The header uses `#pragma once`, not an include guard: a declaration never stands inside `#if`.

```c
IMAGE_DATA(0x84e5e258, void *, hr_pWorld);          /* extern void *hr_pWorld: the image's bytes there */
IMAGE_FN(0x8002a580, f_ubo_alignment_get);          /* the lifted function: vt[5] == CODE_PTR(f_ubo_alignment_get) */
```

- `IMAGE_DATA` is the data itself, read and written in place: name the global, not the GOT slot that points to it.
  A pointer the image holds is already a host pointer after the boot. The address must lie in the image (the lift's
  check) and suit the type's alignment (the compiler's check).
- `IMAGE_FN` names a lifted function's entry `f_<label>`, with the label the label file gives that address.
- The module's calls of game functions are not declared here: they are `GUEST_CALL` declarations in C++, and their
  inventory, `work/oot/boundary.tsv` (the build's), gives the lift their names and registers ([the typed boundary](boundary.md)).
- A virtual function of the game's is called from C++ by a `GUEST_VIRTUAL` declaration ([the typed boundary](boundary.md)).

## Call guest code with C types

`GUEST_FN` declares a typed stub for one guest function, in the C patch file that calls it (C++ calls a game function
by a `GUEST_CALL` declaration instead, [the typed boundary](boundary.md)):

```c
GUEST_FN(0x834722d0, none, world_set_time, as(x0, uint64_t, world), as(w1, uint32_t, seconds));
...
world_set_time(world, seconds);
```

The stub sets the declared registers, calls the lifted function directly (no lookup), puts every register back and
returns the result: `none`, `x0`, `w0`, `s0`, `d0`, `q0` or `s0_s3` (four floats). It runs on
the thread's context and a stack of its own. Call a stub anywhere on a guest thread; on a host thread it stops the game
and names the stub. To run the callee on another stack (below a guest object you place under `sp`), call `fn_sp(sp, ...)`.

- The address is written as `0x` and eight lower-case hex digits, and must be a lifted function's entry. If the label
  file names it, the stub has the label's name.
- The lift checks the declaration against the function's summary: a declared result is written on every path, and a
  function that does not return has no result. It prints a note for each argument register the summary reads beyond
  the declared operands; most of them come from callees whose facts assume every argument register (an HLE'd or an
  indirect callee).
- A `PATCH_FUNC` lists nothing of what it calls. A `PATCH_AT` names the callees in its `guest(...)`: the lifter then
  passes the row the context, so the lifted code around it keeps no context value across the call. The check
  `host_reads` looks for the callees a `PATCH_AT` does not name.

`GUEST_FN_PTR(fn, result, as(...)...)` is the same for a code pointer you hold (a vtable entry, an NVN proc):
`fn(code, ...)`. A code pointer the image holds is a host function pointer after the boot, and the stub calls it
directly.

## Patch an indirect call

To change what a BLR (or a BR that is a tail call) does, put an `instead` row on that instruction. Pass the target
register as an operand, and assert in the host function that it is the proc you expect. To keep the original behavior,
call the target through a `GUEST_FN_PTR` stub, declared with `guest(computed)`. A row never rewrites a code pointer, and no
host-call slot is handed to the game for a patch. `games/oot/patches/ndsr.c` has such
rows.

`guest(computed)` counts as reading every register, so such a row costs more than one that names its guest callees;
`report` shows it.

## What the host function gets

- Host functions take plain values and guest addresses, never the guest context. To use a guest object, define a
  struct of the fields you use at their guest offsets, with a `_Static_assert` for each offset.
- A frame slot the host needs is handed over as an operand, `ld(sp, K)`; the host does not read guest frames itself.
- To call guest code from a host function, call it through a typed stub (`GUEST_FN`, `GUEST_FN_PTR`; `runtime/patch.h`;
  in C++ a `GUEST_CALL` or `GUEST_VIRTUAL` declaration); a `PATCH_AT` declares `guest(<address>, ...)` too. The call runs on a stack of its own (or
  the one a `_sp` stub is given) and puts every register back afterwards.
- A `PATCH_FUNC` with `orig` can run the function's own lifted body with `guest_orig(orig, ...)`. Arguments you pass
  go to `x0` and up; every other register is the call's own.
- An `HLE` or `NV` function that reads registers beyond the AAPCS64 arguments declares `reads(reg, "why")`. One that
  does not preserve the callee-saved registers declares `clobbers("why")`. Every effect needs its reason.

The check `host_reads` (`cargo test`) compiles the host and fails if a `PATCH_AT`'s host function calls guest code that its
declaration does not name, if a `PATCH_FUNC`'s enters guest code other than by a typed stub, or if one reads registers it does not declare.

## Calls that stop the game

- A call of an SDK import that the host neither implements nor answers stops the game and names the function.
- A call of an NVN proc the host does not implement stops the game and names the proc.
- An `HLE` or `PATCH_ANSWER` of a symbol that no module of the image has stops the lift.

A declaration of a symbol that only some SDK versions have names them: `sdk(22)` (22 and later) or `sdk(19, 20)`,
an effect of an `HLE` or the last operand of a `PATCH_ANSWER`. The lift reads the image's SDK version from its `sdk`
module and leaves out the declarations of other versions. Inside the range, a missing symbol still stops the lift.

If one of these stops your run, implement the function or add a `PATCH_ANSWER` with the reason the constant is enough.

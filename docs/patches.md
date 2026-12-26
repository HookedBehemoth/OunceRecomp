# Write a patch

A patch is a C declaration at file scope in `games/<game>/patches` (or `runtime/`), next to the host function it runs. The comment at
the top of `runtime/patch.h` describes every macro, mode and operand. To run an engine function as libs' code, use a
`GUEST_REPLACE` on libs' declaration instead ([the typed boundary](boundary.md#patches)).

| To do this | Declare |
|---|---|
| Run host code after, before, or instead of one instruction, including an indirect call | `PATCH_AT`, plus `PATCH_AT_SITE` for further sites |
| Watch every call of a function | `PATCH_AT` at its entry with mode `before` and result `none` |
| Replace a guest function, or one the image exports by name | `PATCH_FUNC`, `PATCH_FUNC_SYM` |
| Implement an SDK function the game imports, answer it with a constant, implement an NVN proc | `HLE`, `PATCH_ANSWER`, `NV` |
| Send the guest's accesses of an image variable through a thread-local address | `PATCH_REDIRECT` |
| Replace an instruction word, no-op it, or branch over a range | `PATCH_WORD`, `PATCH_NOP`, `PATCH_SKIP` |
| Name the image's data or a lifted function | `IMAGE_DATA`, `IMAGE_FN` |
| Call a guest function, or a code pointer, from C | `GUEST_FN`, `GUEST_FN_PTR` |

```c
PATCH_AT(0x80032f24, word(0x94f0bfaf), instead, none, hos_oot_banc_sleep, as(x0, ns), as(k(0x80032f28), lr)) { ... }
PATCH_FUNC_SYM(strlen, aapcs, x0, hos_strlen, as(x0, s)) { return strlen((const char *)GP(s)); }
PATCH_ANSWER(_ZN2nn3aoc17CountAddOnContentEv, 0, "0: no add-on content");
GUEST_FN(0x834722d0, none, world_set_time, as(x0, uint64_t, world), as(w1, uint32_t, seconds));
```

## Write the declaration

1. Read the function (`tools/re/re`), then print the site's facts and a declaration to start from, its `word(...)` or `body(...)` filled in:

   ```sh
   ounce/target/release/ounce-lift site --game games/oot <address or label>
   ```

2. Declare only the operands the body uses: each one widens what the function's callers must keep in the context.
3. Add a new file to the `patches` list in `games/oot/game.toml`. A patch file holds the game's addresses; the runtime holds none: where
   its own work needs the game, it calls a hook point of `runtime/game_hooks.h`, which `patches/hooks.c` fills.
4. Check it, then build:

   ```sh
   ounce/target/release/ounce-lift check --game games/oot --all          # as the build does: each error with its file:line
   ounce/target/release/ounce-lift check --game games/oot <file:line>    # what it costs its callers (2 minutes, several GB)
   ounce/target/release/ounce-lift report --game games/oot               # every declaration's local cost, costliest first
   ```

## Rules

- A `before` row cannot sit on a branch target, a jump-table target, or another function's entry.
- An `instead` row on a BL or BLR makes no call; on another instruction its result is that instruction's destination.
- A row never changes what its function preserves: its result and `io(...)` registers are caller-saved or written by the
  instruction itself.
- **A word patch checks no liveness:** a register or memory word that the removed code wrote and later code reads keeps
  whatever it held. One word patch per address; a `PATCH_AT` there must be `before`.
- **To change an indirect call,** put an `instead` row on the BLR, pass the target register, assert that it is the proc you
  expect, and call it through a `GUEST_FN_PTR` stub with `guest(computed)` (`games/oot/patches/ndsr.c`). `guest(computed)` counts as reading
  every register, so it costs more than named callees.
- **Host functions take plain values and guest addresses,** never the guest context. Define a struct of the fields you use,
  with a `_Static_assert` for each offset. A frame slot is an operand, `ld(sp, K)`.
- A `PATCH_AT` names the guest functions its body calls in `guest(...)`; `host_reads` (`cargo test`) fails one that does not, and one that
  reads registers it does not declare.
- An `HLE` that reads registers beyond the AAPCS64 arguments declares `reads(...)`, one that does not preserve the callee-saved
  registers `clobbers(...)`, one whose symbol only some SDKs have `sdk(...)`.

### Name the image

`games/oot/patches/image_symbols.h` names what the host reads in the image, so nothing looks an address up at run time. Name the global
itself, not the GOT slot that points to it. A pointer the image holds is already a host pointer after the boot. The header
uses `#pragma once`: a declaration never stands inside `#if`.

## Calls that stop the game

A call of an SDK import or NVN proc that the host neither implements nor answers stops the game and names it. Implement it,
or add a `PATCH_ANSWER` with the reason the constant is enough.

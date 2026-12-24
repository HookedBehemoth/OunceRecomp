---
name: re
description: Reverse engineering of game code (games/oot) with tools/re/re. Use before reading any game function, answering what game code does, finding callers, strings, or fields, or adding labels to games/<game>/labels.txt.
---

# Reverse engineering game code

Read the game's code yourself with `tools/re/re --game oot <command>`. Do not delegate it. `--game` is required:
there is no default game.

## Order of work

1. Read `games/<game>/labels.txt` first (grep it for the subsystem). A label with a note may already answer the
   question.
2. Find the code with the one-line commands (each after `re --game <game>`): `re callers <fn>`, `re tree <fn> [--depth N]`, `re xref <string|addr>`,
   `re field <offset>`. `fn`, `tree`, `callers`, `callees` and `field` take several at once. `re emu <fn> <argument>...` runs
   a function on its own and prints what it writes.
3. Understand the function with `re dec <fn>` (oot): Ghidra's decompiled C, compacted, with no size limit, typed
   from libs' headers (tools/re/README.md, "Typed dec"; `--raw` for none). Every line ends with its lowest
   instruction address (`@80583f54`). A libs field reads `x->name/*+0x18*/` (byte 0x18 from the pointer x, a struct
   member's member counted in), a virtual call `x->vt->Slot/*+0x50*/(...)`, an index on a typed pointer `p[i]/*x0x98*/`
   (elements of 0x98 bytes); what libs does not cover stays a byte offset (`a0[0x2aa0].w` is the 4-byte word at
   a0 + 0x2aa0). Read the `CHECK BEFORE TRUSTING` block at its top first: decompiler warnings, missed arguments
   (IN_REG, UNAFF), untyped splits (CONCAT), switches, a function Ghidra had to create, UNSCALED variables whose
   offsets you must read in `fn`, and what libs' types did: TYPED (the signature, from which libs function), GROWN /
   GAP (the object is larger than libs' struct), WIDTH (libs' field type disagrees with the access), GUESS (a type
   Ghidra inferred onto arithmetic). A field shows up by name once its libs header has it. The function's extent is the lifter's, as in `fn`: a branch out of it is shown as a tail call.
   Register-built bases (e.g. a struct address kept in x26) can stay unresolved: read those offsets in `asm`.
   Several functions in one call: `re dec f1 f2 f3` (one Ghidra start, ~10 s).
4. Cite from `re fn <fn>` or `re asm <addr> <n>`: check the instructions a claim rests on (a gate, an offset, a call's
   argument) there, since the decompiler can merge or drop details. `re fn`: one instruction a line, the blocks marked, and at every call the callee's
   name and its arguments. The arguments are named from the NVN headers or the SDK symbol's signature when there is
   one, else shown as the registers set since the previous call. Values are constants, `&label`, `"string"`,
   `&pfn_<proc>`, `argN` (the function's own argument, unchanged), `sp+0x..` (a local), `[x19+0x20]` (a value just
   loaded), or the register itself when the listing does not know it.

## Labels

- Add a label only after you read the listing at the lines that support it.
- Follow docs/reverse-engineering.md, "Label a function": our description, a subsystem prefix, `# <file>: what`, `# ?`
  for a doubt. Check with `python -I tools/re/labels.py --game games/<g> check`.
- Name a field you are sure of with `re fieldname <offset> <name>` only when the offset is distinctive (well above
  0x100); `re fn` then annotates it everywhere.

## Cost tips

- `re fn` prints the whole function, never a cut; above 6000 instructions it exits with an error instead. Prefer
  `re dec` to read a function (and its callees: `re dec` takes several at once), then `re asm <addr> <n>` around the
  lines you cite.
- Nothing here sends game data anywhere but the session's own model. Do not upload listings elsewhere.

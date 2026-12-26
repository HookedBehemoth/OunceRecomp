---
name: re
description: Reverse engineering of game code (games/oot) with tools/re/re. Use before reading any game function, answering what game code does, finding callers, strings, or fields, or adding labels to games/<game>/labels.txt.
---

# Reverse engineering game code

Read the game's code yourself with `tools/re/re --game oot <command>`. Do not delegate it. `--game` is required.

## Order of work

1. Grep `games/oot/labels.txt` for the subsystem. A label with a note may already answer the question.
2. Find the code with `re callers <fn>`, `re tree <fn> [--depth N]`, `re xref <string|addr>`, `re field <offset>`.
3. Understand the function with `re dec <fn> [<fn>...]`: Ghidra's decompiled C, typed from libs' headers. Read the
   `CHECK BEFORE TRUSTING` block at its top first; what its marks and the notation mean is in tools/re/README.md, "Typed
   dec". The extent is the lifter's: a branch out of it is shown as a tail call. Register-built bases (a struct address
   kept in x26) can stay unresolved: read those offsets in `asm`.
4. Cite from `re fn <fn>` or `re asm <addr> <n>`: check the instructions a claim rests on (a gate, an offset, a call's
   argument) there, since the decompiler can merge or drop details. In `fn`, a call's arguments are constants, `&label`,
   `"string"`, `argN` (the function's own argument, unchanged), `sp+0x..`, `[x19+0x20]` (a value just loaded), or the register
   itself when the listing does not know it.
5. `re emu <fn> <argument>...` runs a function on its own and prints what it writes.

Give several functions in one call: `re dec f1 f2 f3` is one Ghidra start (about 10 s). `re fn` prints the whole function and
refuses one above 6000 instructions.

## Labels

- Add a label only after you read the listing at the lines that support it.
- Follow docs/reverse-engineering.md, "Label a function". Check with `python -I tools/re/labels.py --game games/oot check`.
- Name a field you are sure of with `re fieldname <offset> <name>` only when the offset is distinctive (well above
  0x100); `re fn` then annotates it everywhere.

Nothing here sends game data anywhere but the session's own model. Do not upload listings elsewhere.

# Who calls NVN

No game function calls NVN any more: every row of [nvn-ownership.tsv](nvn-ownership.tsv) is `libs (first count)`, reached
only through listeners and tables that libs answers itself. The count is kept as a check. A section (A to Y) is a part of
the renderer with its memory and draws; `ounce nvn oot` lists them.

- `ounce nvn oot` prints the totals, `--section <letter>` a section's rows, `--why <label>` why a function is taken as
  libs' or not. Only the coordinator recounts (`--write`, [agents.md](../../agents.md#worktrees-and-landing)).
- [nvn-cuts.tsv](nvn-cuts.tsv) lists the functions that libs keeps from running where no replace row says so.
- A line `ran, though libs'` means a wrong cut or replace.

## How it is counted

At the head of `ounce/builder/src/nvn.rs`. It cannot see calls through pointers that the walk cannot follow (such a function
stays the game's), nor writes to mapped memory without an NVN call. Whether a function runs in saves, movies, maps or
menus that no test opens is not known from the table.

# The ports map and the vtable checks

libs ports the game's functions. Two generated tables record what is ported and what the game's image says about the
classes libs mirrors. Both are committed and checked by the libs lint (`meson test -C build/zoo --suite libs`).

## The ports map: `games/oot/ports.tsv`

One row per game function and libs function that ports it:

| Column | What |
|---|---|
| `address` | the game function's entry |
| `label` | its label in `games/oot/labels.txt`, or `-` |
| `how` | how the port was found, joined by `+`: `replace`, `hook` (a `GUEST_REPLACE` or `GUEST_HOOK` declaration: the inventory, `games/oot/boundary.tsv`), `default` (the port a `GUEST_VIRTUAL_DEFAULT(slot, label, port)` names), `citation` (a comment beside the declaration) |
| `symbol` | libs' or hrhost's function, qualified by its namespaces and classes |
| `file` | the first file that declares it (a header before its source). No line, so an edit elsewhere in the file leaves the map as it is |

`tools/boundary/ports.py` harvests it from `libs/include`, `libs/src`, `hrhost` and the inventory. A
citation names the game's function as `f_<address>` or by its label, in a comment beside a declaration or definition
of a function at namespace or class scope. The comment must have one of these forms:

~~~cpp
bool Init(const char* pName) override;   // f_8087fec0
void SetOwner(u64 address, u32 owner);   // texheap_owner_tag
s32 GetPriority() const;                 // the modules' order: smaller first (f_8124df90)
/// f_81299720: the frame's vertices
void CalcVertices();
/// The holder's job ends (frame_list_end_submit)
void End(DrawHolder& holder);
~~~

- A trailing comment counts when it begins with the citations (`f_x`, `f_x, f_y`, `(f_x)`, `f_x: ...`,
  `engine: empty (f_x)`), or ends with them in parentheses.
- A comment block above a declaration counts when its first line begins with the citations or ends with them in
  parentheses, or when the whole block ends with them in parentheses.
- `f_x's` (a part of the function) and a citation anywhere else (in a body, mid-sentence) are mentions, not ports.

`python3 -I tools/boundary/ports.py --write` rewrites the map when it changed. Commit it with the change.

The check fails on these:

- `[ports-stale]`: the map is not what `--write` would write.
- `[ports-label]`: a cited label that `labels.txt` lacks.
- `[ports-entry]`: an `f_<address>` anywhere in libs or hrhost that is no function entry of the game. This needs
  the game's image, the `tools/re` export (`work/re/oot/export` of the main checkout, or `$OUNCE_WORK`). Without
  the image this check is skipped. An address inside a function names the function; data is `g_<address>`.

## The vtables: `games/oot/vtable_facts.tsv`

The lift checks each `GUEST_VIRTUAL` slot ([the typed boundary](boundary.md#virtual-functions)).
`tools/boundary/vtables.py` checks the rest of `games/oot/vtables.txt` against the image. It records one row per
vtable, in the order of `vtables.txt`:

| Column | What |
|---|---|
| `vtable`, `address` | as `vtables.txt` lists them |
| `slots` | the code pointers from the address on: words that each hold a function's entry or an SDK symbol the lift stands in for, such as `__cxa_pure_virtual` |
| `size` | the bytes the game allocates for an object of that class, where the image proves it (below), else `-`. Sizes that disagree between sites are joined by `\|` |
| `allocated` | the functions that allocate it |

A size is proven by an allocation with a constant size: `operator new`, `malloc`, `aligned_alloc`, or the heap
allocators `heap_new_in_heap`, `heap_alloc_ptr` and `sead_heap_try_alloc`. The allocator's result must also get
the vtable at offset 0 as its last vtable, in address order. The vtable is stored either in the allocating function
itself or by a constructor called on the result. A constructor is a function that stores the vtable at its `x0`'s
offset 0, itself or through a call with its `x0`. The analysis keeps only the register values that every path agrees
on. A later store at offset 0 that it cannot read leaves the object unproven, and so does a call that may store one
(a derived class's vtable through the GOT, say).

An allocation through a heap's virtual function (`blr`) is not read, so many vtables have no size. The tool asserts
only what the image proves.

`python3 -I tools/boundary/vtables.py --write` rewrites the table. It needs the image, and `tools/re`'s decoder
(capstone, numpy) from `work/venv`, which it runs under by itself. The check fails on these:

- `[vtable-stale]`: the table does not hold the vtables of `vtables.txt` in its order, or, with the image at hand,
  a vtable's slots differ.
- `[vtable-unused]`: no `GUEST_CLASS` names a label of `vtables.txt`.
- `[vtable-twice]`: an address or a label is listed twice.
- `[vtable-start]` (with the image): the address holds no code pointer, or the word before it is one, so the address
  is inside another vtable.
- `[class-size]`: a class names one vtable and asserts its size (`static_assert(sizeof(Class) == N)` in its file,
  so the class mirrors the whole object), and N is not the size the game allocates. Fix the class.
  `tools/boundary/known_sizes.tsv` lists the mismatches found and not fixed yet, each with why. A listed class that
  asserts the game's size fails too (`[class-size-known]`), so take its row off.

`tools/boundary/test_tools.py` tests both tools (`meson test --suite libs boundary_tools`). The size prover's
test needs capstone: `work/venv/bin/python -I tools/boundary/test_tools.py`.

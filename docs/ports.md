# The ports map, the vtable checks and coverage

libs ports the game's functions. Two generated tables record what is ported and what the game's image says about the
classes libs mirrors: the ports map, made from libs' sources by every build and never committed, and the vtable
facts, committed. `ounce lint` checks both (`ounce/builder/src/lint/`). A
coverage build says which ports the tests run ([Coverage](#coverage-the-ports-the-tests-run)).

## The ports map: `work/oot/ports.tsv`

One row per game function and libs function that ports it:

| Column | What |
|---|---|
| `address` | the game function's entry |
| `label` | its label in `games/oot/labels.txt`, or `-` |
| `how` | how the port was found, joined by `+`: `replace`, `hook` (a `GUEST_REPLACE` or `GUEST_HOOK` declaration: the inventory, `work/oot/boundary.tsv`), `default` (the port a `GUEST_VIRTUAL_DEFAULT(slot, label, port)` names), `citation` (a comment beside the declaration) |
| `symbol` | libs' or hrhost's function, qualified by its namespaces and classes |
| `file` | the first file that declares it (a header before its source). No line, so an edit elsewhere in the file leaves the map as it is |

The harvest (`ounce/builder/src/lint/ports.rs`) reads `libs/include`, `libs/src`, `hrhost` and the inventory. A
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

`ounce build` rewrites the map when it changed (after the inventory), and so does a command that reads it without a
build: `ounce coverage`, `tools/re`, `ounce tool tables oot` ([tables.rs](../ounce/builder/src/tables.rs)). It is
never committed.

The check fails on these:

- `[ports-label]`: a cited label that `labels.txt` lacks.
- `[ports-entry]`: an `f_<address>` anywhere in libs or hrhost that is no function entry of the game. This needs
  the game's image, the `tools/re` export (`work/re/oot/export` of the main checkout, or `$OUNCE_WORK`). Without
  the image this check is skipped. An address inside a function names the function; data is `g_<address>`.

## The vtables: `games/oot/vtable_facts.tsv`

The lift checks each `GUEST_VIRTUAL` slot ([the typed boundary](boundary.md#virtual-functions)).
`ounce lint` checks the rest of `games/oot/vtables.txt` against the image, and `tools/boundary/vtables.py` records
what the image proves about each vtable, one row per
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

An allocation through a heap's virtual function (`blr`) is not read, so many vtables have no size. The writer asserts
only what the image proves.

`python3 -I tools/boundary/vtables.py --write` rewrites the table. It needs the image, and `tools/re`'s decoder
(capstone, numpy) from `work/venv`, which it runs under by itself; so it stays in Python, out of the build. The check
(`ounce lint`) fails on these:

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

The checks' tests are in `ounce/builder/src/lint/` (`cargo test --release -p ounce lint`). The size prover's test
needs capstone: `work/venv/bin/python -I tools/boundary/test_vtables.py`.

## Coverage: the ports the tests run

The ports map says what libs ports; the coverage build says which of those ports the smoke tests run, and the twin
runs' reports which of them were compared with the game's body ([twin runs](twin.md)).

~~~sh
ounce build oot --coverage --exclusive
ounce coverage oot --exclusive
~~~

`ounce build oot --coverage` builds into `work/oot-coverage/` (`game/`, `lift/`, `obj/`, `runs/`) beside the normal
build, which it leaves alone. Its libs and hrhost are `libnn_cov.a` and `libhrhost_cov.a`: the same sources, compiled
with clang's profile counters (`-fprofile-instr-generate`, a byte a region that its first run sets). The compiler's front
end places the counters before inlining, so a function inlined into every caller is still counted under its own name.
`libs/src/ounce/ounce_Coverage.cpp` writes them into the run folder as `coverage.profraw` every two seconds and at exit (`ounce run`
ends a run with a signal, so clang's own writer at exit would never run). The counters cost no frame time that a test
shows: kokiri reaches the same presents in its 40 s as the normal build does.

`ounce coverage oot` runs every test of `games/oot/tests.toml` (`--name T`, repeatable, for some) from the coverage
build, in run folders `coverage-<test>`, with the test's settings, scenario and saves. It reads each run's counters
(`llvm-profdata merge --text`, names by `llvm-cxxfilt`) and joins them by name with `ports.tsv`, and the replaced
functions by label with the twin runs' reports: by default those of the twin build's runs
(`work/oot-twin/runs/twin-<test>/twin.txt`, which `ounce twin` writes), or `--twin <report or folder>`.
`--no-run` reports on the last runs again. It writes `work/oot-coverage/coverage.txt` (the summary, the ports by
subsystem, the replaced functions that run and no twin run sampled, the ports no test runs by file) and `coverage.tsv`
(a row a port of `ports.tsv`, with `linked`, `tests` and `twin` columns). What a port is:

| Class | Means |
|---|---|
| run by a test | a counter of the function was set in at least one test's run; `tests` names them |
| never run | the executable has its body, and no test calls it |
| not in the build | nothing calls it: no lifted function of the game and no function of libs that the link keeps, so the link drops it (a replace entry whose game callers are all replaced by ports that do not call it, a cited port libs never calls), or an inline function never used. The game never runs it, whatever the tests do |
| twin `same`, `rounding`, `differs`, `failed` | a replace entry's samples, summed over the reports: `differs` when one sample differed; `failed` when every sample failed (no verdict) |
| twin `not sampled` | a replace entry no report names: no twin run called it |
| twin `-` | a cited port with no replace entry of its own: compared only as part of a replaced function that calls it |

A name is matched as `ports.tsv` writes it: qualified, without parameters, template arguments or an anonymous
namespace. Overloads are one name, so one that ran counts for all. A run that crashed, or whose scenario did not reach
its end, is named in the summary: its coverage stops short of the test's.

A coverage run also writes `nvn_calls.tsv`: each NVN proc the game called, by the call's guest return address, which
`ounce nvn <game>` reads to say which game functions still call NVN in the tests
([who calls NVN](graphics/seam/nvn-ownership.md#how-it-is-counted)).

It needs compiler-rt's profile runtime (`libclang_rt.profile.a`, from `clang++ -print-runtime-dir`) of the clang that
compiles libs, and `llvm-profdata` and `llvm-cxxfilt` of the same LLVM.

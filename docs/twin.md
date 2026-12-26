# Twin runs: the game's body against libs' port

At a sampled call of a function that libs replaces, a twin run runs the game's lifted body (`hos_orig_<address>`) and libs'
port from the same state, each in a forked copy of the process, and compares the memory each wrote and the result each
returned.

```sh
ounce build oot --twin                                       # into work/oot-twin/, beside the normal build
ounce twin oot --name kokiri --only 'agl::Uniform*'         # the run folder's twin.txt; exits 1 on a difference
```

Each function is sampled at its calls 1, 2, 5, 10, 20, 50, ... (`--samples`, 6). `--cases N` instead takes N samples of each
kind of call of the functions listed in `libs/src/ounce/ounce_TwinCases.cpp` (an actor in a hidden room, a paused one); the
report counts them, so a kind that is missing there was not reached. A replaced function no test reaches: call it
from libs for the run only (where a test passes), `ounce build oot` first, then the twin build. Hooks and wraps
are not twinned. The code is `libs/src/ounce/ounce_Twin.cpp` and `ounce_TwinCore.cpp`.

## What counts as a difference

- A byte of guest memory that the two leave different, over the pages either wrote, and the declared result. The other
  registers, the guest stack below the call's SP and the host's memory are not compared: a port that keeps state on the
  host is checked only for what it writes to the guest.
- A run of bytes is named `x<n>+0x<offset>` (from an argument's pointer), `g_<address>` (the image's data),
  `x<n>+0x<field>->+0x<offset>` (one pointer away), else the host address. `addr2line -f -e <the twin build's executable> <offset>` names the
  code that wrote the page.
- `(rounding)`: 1 or 2 ulps, the host compiler's.
- A function that waits on a lock another thread held at the fork, or makes any system call but memory management and
  the clock, stops the child and is reported as failed.

### One sample

- The child has one thread, and nothing it does reaches the game. A Vulkan mapping, which a fork shares, is made private
  first, and both sides read the same bytes of it.
- A lifted call leaves SP as the caller's entry had it, so the body gets a stack of its own, with the arguments the call put
  on the stack copied to its top.

### The GPU

A twin compares no function that records or submits GPU work, or makes or ends a pool, a texture or a buffer: the sample fails with
the command or the proc it reached. The child answers what the game's body asks of the device, a pool, a buffer, a view and a
texture, and fills their builders; NVN's other objects have no procs any more. A mapped range's flush
is left out on both, so **a flush the port forgets is not found**. Check a port that draws with
[`ounce check`](dlist.md#ounce-check); the part of it that computes is comparable when it is a function of its own.

### Host-side fields

A field where libs keeps a value of the host's by design is listed in `kHostFields` (`ounce_Twin.cpp`) with why, and left out. It
belongs there only when no function that libs leaves to the game reads it.

### Known differences

- `nn::vfx::System::Swap`: the heaps' pages (`x0+0x600->+0x1b8`): they are libs' `DefaultMemoryPoolHeap`, whose C++ virtual table the game's
  body cannot call, so only the port locks and swaps them. Open: whether game code that libs leaves to the game reaches
  these virtual functions (the getters `f_81277610` and `f_81277620` have 11 more callers).
- `gsys::ShapeSphere` +0x14 to +0x1f, padding (seen in `game::CalcActorModel` of the player): the game copies its own local sphere with
  what was on the stack there, libs' starts at 0.
- `game::MakeProc`: three type objects and their guards, which the class's own casts set at their first use and the game's body has
  inlined without them.

## When the twin can't run the body

A function whose game body makes a system call (a memory pool's creation, a wait on a file's load) has no sample.
`ounce statecmp` compares what its calls leave in two whole runs of a test, one from a commit before the port:

```sh
ounce statecmp oot --label agl::GPUMemBlockBase::CreateOwnPool --ref <commit>^ --test kokiri \
    --dump x0:0x40 --dump 'x0+0x10->:agl::MemoryPool' --follow 1:0x118
```

- `--dump <root>[+<off>->]...:<size or class>`: bytes at `x0`..`x7` or `ret`, as the call left them (default `x0:0x100`).
  `--follow D:S`: every pointer in them followed, D levels deep, S bytes there. `--no-run` compares the last runs' dumps again.
- Pointers are made relative before the compare. A word the two reference runs leave different is counted apart.
- It sees every call that reaches `f_<address>`, not a libs function that calls the port by its C++ name: when this build
  makes no call, wrap a caller the game keeps.
- This ounce builds no commit from before labels.txt had libs' C++ names, here or for `check`, `objeq` and `--against`.
- The reference stays in the main checkout's `work/statecmp/<commit>/`. Remove the folder and `git worktree prune` to free it.
- The report is `work/oot-statecmp/statecmp/<name>.txt`, a line a call.

# Twin runs: the game's body against libs' port

A libs function that replaces a game function (`GUEST_REPLACE`, [the typed boundary](boundary.md#patches)) must do
what the game's function does. A twin run checks it on the game's own state: at a sampled call of a replaced function,
the game's body and libs' port each run from the same state, and the memory each wrote and the result each returned
are compared. The game's body is the lifted function itself (`hos_orig_<label>`), not a reading of it.

## The twin build

`ounce build oot --twin` builds into `work/oot-twin/` (`game/`, `lift/`, `obj/`) beside the normal build, which it
leaves alone. Two things differ:

- The lift writes every replaced function's body as `hos_orig_<label>`, a twin build or not (ounce/lift part.rs: a
  patched function's lifted body takes that name, and `f_<label>` tail-calls the entry). The normal build's link drops
  the bodies of the replaced functions, since nothing calls them (`--gc-sections`). The twin build's entries call
  them, so they stay.
- hrhost is `libhrhost_twin.a`: the same sources, with the generated entries of `ounce tool boundary --twin`
  (`guest_calls_twin_<shard>.cpp`) and `hrhost/twin.cpp`. A replace entry is then

  ~~~cpp
  static void hos_port_<label>(GuestContext* pContext) { /* the normal entry: libs' function */ }
  extern "C" void hos_replace_<label>(GuestContext* pContext) {
      static hrhost::TwinSite s_Site{"<label>", <the result's register and bytes>};
      hrhost::Twin(s_Site, pContext, hos_orig_<label>, hos_port_<label>);
  }
  ~~~

  `hrhost::Twin` runs the port, and before it, on a sampled call, the twin. Hooks and wraps are not twinned (yet).

The twin run is switched on per run: `--set debug.twin=<label>[,<label>...][@<samples>]`, a label ending in `*` a
prefix (`debug.twin=ui_*,blocks_*@4`, or `*` for every replaced function). Each function is sampled at its calls 1, 2, 5,
10, 20, 50, ... up to `samples` times (default 6). One twin runs at a time: a sampled call that comes while another
thread's twin runs is put off to the function's next call. Without the setting the twin build runs as the normal one does.

## One sample

On the calling thread, synchronously, at the call:

1. The thread forks the process (`_Fork`: no fork handlers run). The child is a copy of the game at the call: the guest
   memory is copied on write, so nothing the child does reaches the game. The child has one thread, this one: no other
   thread runs or writes while the two functions run, so the two start from the same state.
2. The child write-protects the guest's memory (the ranges of `hos_mem_ranges`: the image's data, the heap, the
   system region, the VAMM region, the address regions). A part of a range that another thread unmapped between the
   parent's reading of the ranges and the fork is left out (`/proc/self/maps` says what is still mapped). A write to a
   page faults once: the handler keeps the page's bytes as they were (its pre-image), makes it writable, and the write
   goes on.

   A host-cached or mapped pool's memory is a Vulkan mapping ([the pools' classes](../renderer/api/nvn_pool_role.h)),
   which a fork shares with the parent and the GPU: what one side wrote there, the other would read, and the game would
   see. The child makes it its own (`hos_gpu_mapped_ranges`, the runtime's list of them): each mapping is moved aside
   (`mremap`) and its place is private memory that no one may touch, until a page is first touched (by either side, in
   its own process). Then the handler puts the page's bytes in and makes the page read-only, as the guest's pages are. The
   bytes are those the game's body was given when it filled the page first, kept for the port in memory the two share, so
   both read one state though the GPU may have written the page since; else the GPU's. These pages are compared as the
   guest's are.
3. The child forks again: the game's body (`hos_orig_<label>`) runs in a process of its own, on the call's registers
   and a stack of its own. (A lifted call of a replaced function leaves SP in the context as the caller's entry had it:
   the lift stores SP for a callee that reads it, a replace with arguments on the stack among them. The caller's
   locals, an argument's object among them, may lie below that SP, where the body's frames would go. The arguments
   the call put on the stack, the bytes the inventory's `stack` column gives, are copied to the top of the body's
   stack, where it reads them; the port reads them at the call's SP.) It keeps the bytes of each page it wrote and the result register, in memory it shares with the child,
   and exits. The two sides so start from one state, the host's memory too: the runtime's books of the guest's memory
   (a region the body frees with `nn::os::FreeAddressRegion` is free for the port again), libs' statics, the stand-ins'
   counts. Nothing is put back between them.
4. The child runs libs' port (`hos_port_<label>`, the normal entry) the same way.
5. It compares, page by page over the pages either wrote, the game's bytes with the port's, and the result registers;
   writes what it found to memory it shares with the parent; and exits. A page that one side wrote and then unmapped
   (freed memory) and the other left mapped is a difference; one both unmapped is none.
6. The parent waits for it (5 s at most, then kills it), logs the finding (`twin:` lines), and runs the port as any call
   does.

The child runs under a seccomp filter: a system call that writes (`write`, `pwrite`, ...) fails with `EBADF` (a log
line of the port goes nowhere), and any other call but memory management, the clock and leaving (`ioctl` to the GPU, a
file, a thread, a lock that waits) stops the child, reported as the system call it made. The child never talks to the
GPU or the files the game has open.

### The GPU

The functions that draw reach the GPU through NVN's procs (`runtime/nvn_native.c`), the game's body and libs' port
alike (libs' through `nvn_ProcList.h`). With `debug.twin` set, the proc table hands out each proc's counted entry, which
asks `hos_proc_hook` first (`runtime/patch.h`). In the child, `hrhost/twin.cpp` sets that hook and stands in for the GPU
the same way for both sides:

- A proc that only reads or writes the guest's own objects runs as it is: the getters (`Get`, `Is`), the builders'
  procs, the state objects' setters (`nvnBlendState...`, `nvnTextureView...` and the like), `nvnMemoryPoolMap` and
  `nvnBufferMap`. An `Initialize` or `Finalize` never does.
- Any other proc (recording, submitting, uploading, creating) is not made. The child keeps its name and arguments, and
  the call returns the stand-in's result: the same for the n-th call of either side, nonzero, so a returned bool is
  true and a handle is stored the same way.
- After both ran, the two sides' calls are aligned as a diff aligns lines (the shortest edit script; two calls alike
  when they are the same or rounding), so a call one side makes and the other does not is one difference, not a shift
  of every call after it. A run of one side's calls against a run of the other's pairs up in order (a changed call).
  A proc of another name, a missing one, or an argument that differs is a difference (`GPU call 3: game
  nvnCommandBufferBindTexture(...), port ...`, numbered by the game's calls, with `(the port's 4)` where the port's
  number is another, and `GPU call (the port's 4): game none, port ...` for a call of the port's only), a float
  argument 2 ulps or fewer from the other's is rounding. The arguments are the ones `nvn_ProcList.h` declares, a
  32-bit integer its low 4 bytes; a proc libs never calls is compared by its name and `x0` alone. Past 2048
  differences the calls are compared in order. The stand-in's result is that of the n-th call of its side, so after
  a call one side makes alone, the two sides' results (handles, say) are another's.
- A proc for a debugger only (`...DebugLabel`, `...DebugGroup...`, `...DebugMarker...`) is not made and not kept: the game
  names objects that libs leaves unnamed.
- A pointer argument is compared as an address: what it points to is not read. Two pointers into stacks (the game's
  locals on its body's stack, the port's on the host's) count as the same.

What the renderer would have done (its own state, the commands it records) is not run and not compared: the twin checks
what the function asked of the GPU, not how the renderer carried it out. A call that reaches the renderer some other way
(its functions called by name: `gpu_*`, `rx_nvn_*`) still makes its system call and stops the child.

## What counts as a difference

- A byte of guest memory that the game's body and the port leave different, over the pages either wrote. A byte written
  to the same value by both, or written by one to the value it had, is no difference.
- The result: the declared result's bytes in `x0` (a `bool` its lowest byte, a `w0` 4 bytes) or `v0` (`s0` 4, `d0` 8).
  A result returned in memory (`x8`) is memory. The other registers are not compared: the port's entry writes only
  the result (a `PATCH_FUNC`'s callers keep what the declared registers say).
- Not compared: the guest stack below the call's SP and the body's own stack (its frames; the port runs on the host's
  stack), and host memory (libs' own statics and host heap, which the game's body never writes).

### Host-side fields

A few fields hold a value of the host's in libs where the game keeps another, by design: libs' texels where the game
maps the texture's memory, say. `kHostFields` in `hrhost/twin.cpp` lists each as the function's label, the argument
register, the offset and the size, with why. Such a field is left out of the compare, and when the two leave it different
the report names it (`host-side x0+0xf0: 8 bytes (...): not compared`) without counting it as a difference. A field
belongs there only when no function of the game's that libs leaves to the game reads it (the readers are all libs'),
and the comment beside it must say so.

| Functions | Field | Why |
|---|---|---|
| `font_glyph_tex_init`, `font_glyph_tex_reset`, `ui_glyphs_end` | `x0+0xf0` (8) | `ui2d::GlyphTexture`: the game maps the texture's memory there from the reset to the unmap and plots with CPU stores through it; libs keeps its own texels there and sends them with an NVN copy ([terrain texels](direct/terrain-texels.md#the-font-glyph-cache)). The plot (`font_glyph_cell_write_b`) and the unmap are libs' (`ui_spine.c`) |

### Known differences

Differences a twin run reports that are not a port's mistake, each with what shows it. They stay reported: the twin
has no way to leave them out.

- `tera_normalmap_resource_draw`: the game makes 168 GPU calls, the port 152, and the binds of the levels below the
  first name other samplers. `texture_mip_chain_draw`'s sampler on its stack leaves its description's byte +0x25
  (`agl::SamplerDesc::unk25`, padding) unwritten (the stores at 0x809f1474..0x809f1478 skip it), and the sampler
  pool's hash (`SamplerDesc::GetHash`, CRC32C of the first 0x26 bytes) takes it in. In the game's body the byte is
  what its own frames left there, byte 5 of a host pointer (0x7e or 0x7f, as the run's addresses begin 0x7e.. or
  0x7f..); a pointer of the console's (addresses below 2^39) has 0 there, as the port's zeroed description has. So
  the body misses the samplers the port registered (the same description but that byte) and registers one per level:
  `nvnSamplerInitialize` and `nvnSamplerPoolRegisterSampler` more each, 16 for 8 levels. The levels' LODs, filters
  and draws are the same. Besides, the game draws the first level through the terrain system's per-core context
  (`f_809f3900`, `f_809f2c40`'s sampler at +0xaa0, `f_809f2f10`) and keeps the heights' sampler and view registered
  there until the next draw takes the context; libs draws it with a target and a sampler on the stack and gives them
  back at its end (a sampler's or a view's references differ by one). The GPU calls of the first level are the same.
- `texdata_copy_to_buffer`: 5 bytes at `x0+0x538` (the render manager's immediate list +0x38, the holder recording into
  it). `terrain_read_texels` and `terrain_write_texels` on a copy path leave the same 5 bytes of the copy list (the
  render manager's +0x990 list +0x38, reported as a host address). Both sides record the copy through a `DrawHolder` on their stack and leave the list naming it after the call
  (`gfx_immediate_end` does not clear it, in the game as in libs): the game's body's stack address against the
  port's host stack address. The GPU calls (17) and every other byte are the same.
- `shape_list_vertex_driver`, `shape_list_build_draw`: 4 or 5 bytes at a list's +0x38
  (`agl::lyr::CommandList::pHolder`): a slot's vertex list (reported as `x0+0x28->+0x38` or as the list's address)
  and, for `shape_list_build_draw`, each LOD's record at `[x0+0x638]` (often reported as `x0+0x780`: the records lie
  behind the resource). Each list records through a `DrawHolder` on the caller's stack and keeps naming it after the
  call (the holder's destructor does not clear it, in the game as in libs): the game's body's stack address against the
  port's host stack address. The GPU calls (9 to 20 a sample in kokiri) and every other byte are the same.
- `movie_renderer_copy_frame`: the frame's draw (the renderer's virtual function +0x18, `movie_renderer_draw_plain`, the
  game's in both) describes its sampler on its stack and leaves byte +0x25 (`agl::SamplerDesc::unk25`) unwritten, as
  `texture_mip_chain_draw` does (above): it is what the caller's frames left there, the game's body's or the port's. On
  the threads where the two differ (in trail_warps, sead::MainThread's calls) the port's description misses the
  sampler pool's and registers one more (`nvnSamplerInitialize`, `nvnSamplerPoolRegisterSampler`), and later binds
  that one's handle. The copies, the textures and the other GPU calls are the same; kokiri's 5 samples are the same.
  `movie_renderer_init` cannot be sampled: the game's body makes the system call of a memory pool's creation.
- `vfx_system_swap`: the game's body swaps the context's GPU heaps through their virtual function +0x20 (the heaps
  of `f_81277610` and `f_81277620`), but the heaps are libs' `DefaultMemoryPoolHeap`, a C++ class of the host's
  with the host's virtual table. The body leaves the heap's page unwritten; the port's
  `DefaultMemoryPoolHeap::Swap` locks the heap's mutex, whose word (`x0+0x600->+0x1b8`) so differs. Whether game
  code that libs leaves to the game reaches these virtual functions is not settled: the two getters have 11 more
  callers, most not replaced themselves.
- `foliage_culling_wait_draw`, `foliage_placement_wait_draw`: in the depth pass inside a render job, the game's body makes
  `nvnCommandBufferWaitEvent` and `nvnCommandBufferBarrier` (0x28) on the job's command buffer; the port asks
  `agl::JobWork` first (`ListEvent::Wait`, `KeepBarrier`), which keeps them for the list that calls the job, as
  `job_sync.c`'s rows kept the game's own before: the port makes neither. Outside of a job the two are the same (4 of 6
  samples in hyrule_field).

Each difference is a run of bytes, named by where it is: `x<n>+0x<offset>` (from an argument register's pointer: the
field of the object), `g_<address>` (the game's data in the image, as `tools/re` names it), `x<n>+0x<field>->+0x<offset>`
(one pointer away: the object a pointer in the argument's first 16 KiB names, read as the port left it), else the host
address. Under a page's first run it names the code that first wrote the page on each side (`the page first written by
the game's body at the executable +0x2ec9016, by the port not at all`): `addr2line -f -e` the twin build's executable
names the function (`hos_orig_<label>` is the game's body itself). The run prints both sides' bytes and, for an
aligned word, both as `f32` with the distance in ulps: a difference of 1 or 2 ulps
is the host compiler's rounding (fused multiply-adds, another order of additions), reported but marked `(rounding)`.

## Nondeterminism

- Threads: the child has none but the caller. A lock another thread held at the fork stays held: a function that waits
  on it stops the child (the system call), reported as such.
- Time: both run within microseconds of each other in the child; a function that reads the clock may still differ.
- The game's random numbers: their state is guest memory, so both start from the same state and each advances its own
  copy. libs' state of its own (a host static) is the same at the start of each too (each side runs in its own copy
  of the process); a port that keeps state on the host is checked only for what it writes to the guest.
- Memory the system zeroes (`nn::os::FreeMemoryPages` discards its pages) is no write: a page only so changed is not
  compared.

## Run it

~~~sh
ounce build oot --twin --exclusive
ounce twin oot --name kokiri --only 'blocks_*,ubo_*' --exclusive
~~~

A replaced function no test reaches: call its label from libs for the run only (a `GUEST_CALL` of the label in a
header, called where a test passes, e.g. in `tera::DrawNormalMap`), `ounce build oot` first (the label's row in
`work/oot/boundary.tsv` comes from that build), then the twin build and run. Where the game's body makes a system call
that the twin cannot run, compare what its calls leave with `ounce statecmp` ([below](#when-the-twin-cant-run-the-body)).

`ounce twin` runs a smoke test's scene (overlay, saves, scenario) from the twin build with `debug.twin`, for three times
the test's length unless `--seconds` says otherwise (a function's later sampled calls, the 500th or the 1000th, come only
then; a test that ends on presents: three times its last present, `--presents`, unpaced as the test is, within three
times its seconds), then prints
one line per function (samples, same, different, failed) and the differences, and writes them to the run folder's
`twin.txt`. A sample that faults names the fault's code as an offset in the executable (`the fault's code: the
executable +0x...`): `addr2line -f -e <the game's executable> <offset>` names the function, a lifted `f_<address>` or
libs'. It exits 1 when a sample differs or fails. `ounce run oot --build work/oot-twin/game --set debug.twin=...`
runs it as any run.

## When the twin can't run the body

A function whose game body makes a system call the twin stops at (a memory pool's creation, a wait on a file's load) has
no sample. `ounce statecmp` compares what its calls leave instead, in two whole runs of a test: one from a build where the
label runs the game's body (the reference: the sources of a commit before the port), one from this checkout.

~~~sh
ounce statecmp oot --label agl_memory_pool_create --ref 72ad180f2^ --test kokiri \
    --dump x0:0x40 --dump 'x0+0x10->:agl::MemoryPool' --follow 1:0x118 --exclusive
~~~

- Both are statecmp builds (`ounce build oot --statecmp <label>`): the lift makes `f_<label>` call
  `hos_statecmp_enter`, then the function (the lifted body, or the tail call of libs' entry), then
  `hos_statecmp_leave` (`runtime/statecmp.c`, ounce/lift part.rs). Every call that reaches `f_<label>` is seen: the
  game's BLs and tail branches, code pointers, a `GUEST_CALL`'s body. A libs function that calls libs' port by its C++
  name is not: when this build makes no call, wrap a caller the game keeps (`depth_picks_create` for
  `DepthPicks::Create`).
- This ounce builds both. This checkout's goes to `work/oot-statecmp/`, beside the normal build. The reference is a
  detached worktree of the commit in the main checkout's `work/statecmp/<commit>/` with its own build, made once and
  kept for every worktree (rebuilt when the label or this ounce changes); `<commit>.lock` beside it is held while it is
  built and run. A commit older than `runtime/statecmp.c` gets this checkout's copy. Remove the folder and `git worktree
  prune` to free it.
- The test runs twice from the reference and once from this build (`ounce test --build`; their verdicts do not
  matter), each with the spec in `--set debug.statecmp=...` (a reference older than `runtime/statecmp.c` gets a copy that
  reads it from the environment). At each call's end the runtime writes what the spec names, as the
  call left it, to `work/oot-statecmp/statecmp/<label>-{ref1,ref2,this}.txt`.
- `--dump <root>[+<off>->]...:<size>`: `<size>` bytes at a root, `x0`..`x7` (the register at the call) or `ret` (`x0`
  after it), each `+<off>->` first the pointer at that offset of what the call left. The size is bytes or a class of
  libs, by its `static_assert(sizeof(<class>) == <n>)` (`agl::MemoryPool` looks in `libs/include/agl` first). Default
  `x0:0x100`. `--follow D:S` (default `1:0x100`): every word of a dumped object that points into the heap, the system
  region, the VAMM region, an address region or a pool mapped from Vulkan is followed, `D` levels deep, `S` bytes
  there. `--only N`: the first N calls. `--set` goes to the runs.
- The calls pair by their number. Before comparing, a word that points into an object of the same call is
  `@<path>+<off>`, one into a region `<kind>+<off>` (image, heap, sys, vamm, region, gpu), a host function pointer
  the game holds `code <guest address>`: the two builds' addresses differ, these do not.
- A word the two reference runs leave different (padding the game never writes, a host pointer, a time) is not a
  difference: the report counts it as `differ in the reference itself too`. Nor are GPU addresses (NVN's, no CPU
  pointer) that all lie the same distance from the reference's: an earlier GPU allocation's size differs, not the call.
- The result is compared when the inventory, `work/oot/boundary.tsv`, gives the label one (or `--ret`), and the argument registers it
  lists, made relative the same way, are named when they differ (`called otherwise`). `--no-run` compares the last
  runs' dumps again, with nothing built or run.

The report, `work/oot-statecmp/statecmp/<label>.txt`, has a line a call: `same`, or `different` with the first 8
words that differ (`<object>+<off>: reference ..., this build ...`), and a summary. It exits 1 on a difference, a call
without a partner, or no calls. Its unit tests: `cargo test --release -p ounce statecmp`.

Which replaced functions the twin runs sampled, and which ports no test runs at all: [coverage](ports.md#coverage-the-ports-the-tests-run).

`cargo test -p ounce-tests twin::` checks the harness without the game: a fixture forks, runs a "game" function and a
"port" over a protected buffer, and must find the field a wrong port writes differently, a wrong result, a port that
calls the OS, a page freed on one side only, a write to memory shared with the GPU that the game's body does not make,
and no difference for a right one, for a range unmapped in part, for memory both free, and for a read-back of shared
memory that the game's body clears (the port reads what the body read; the parent's bytes stay as they were).

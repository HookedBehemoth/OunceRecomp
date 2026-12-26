# GPU memory

How the game's GPU memory is backed on a PC, and why that is safe. The classes, roles and rules are in
`libs/include/vk/vk_PoolClass.h`; a pool is a `vk::MemoryPool`, and the Vulkan memory behind it is
`libs/src/vk/vk_memory.cpp`. A buffer is a `vk::Buffer`: a range of a pool, with no memory of its own.

## Decisions

- **No memory is watched.** A pool the CPU writes is one copy that both sides use, or it is copied at named points. A page
  watch cost 1.4 ms of the sender thread per submission.
- **A pool's class never changes.** It comes from its NVN flags and from the role that its maker, a function of libs, gives.
- **Nothing is flushed or invalidated.** An uploaded pool changes only by a file read, whose end uploads its range, and the
  GPU never writes it; every other class the CPU can reach is one copy in coherent memory.
- **Every gap stops the game:** a pool with no role, a use outside every pool, a CPU write into an uploaded pool, a
  buffer used after the end of its pool.
- **Resizable BAR is required** (graphics memory the CPU can write directly). Without it the first pool stops the game, and
  `ounce probe` fails `rebar`. There is no copy path.
- GPU addresses are Vulkan device addresses, other numbers in every run, and separate from CPU pointers. Bad CPU pointers fault; nothing checks them in software.
- **A pool's memory goes with the pool, at once.** The game ends one when the GPU has done with it, as the console needs it to.
  Our own copies into an uploaded pool, which the game does not know of, are waited for at its end. No list keeps a pool.

## Why direct-mapped uniform memory needs no tracking

- **Two copies.** A dynamic block has two copies, and its owner flips to the other one right before it writes. Static models
  have one. There is no central flip: `gsys::LocalShadowManager::BeginFrame` does the views, others flip inline.
- **One frame behind.** `agl::DisplayFrame::EndWaitAndGate` waits for the previous frame's fence before it opens the next frame. So
  frame N + 1 writes a copy that only frame N − 1 read.
- **Flushes are no signal.** The game never flushes these blocks.
- **Reads of mapped memory are slow:** 24 MB/s, against 22 GB/s for writes. Code that reads a block back on the CPU costs
  about 0.04 ms a KB: read the CPU's source instead.

## Memory budget

- **The accounts stay** (`mem_account` in `libs/src/vk/vk_vma.cpp`, by owner). The 600-present log lines that printed them are gone; the monitor reads the accounts.
- **What the game is told** (`libs/src/guest/guest_Memory.cpp`): used = program + 16 MB + heap + mapped
  pages. The game sizes its heap at the start as total − used − 2,802 MB. agl's address heap answers total − used as its
  free size, and its growth maps pages and never checks. Nothing in the game evicts on these figures.
- **What our patches add** comes on top (`game_memory_extra`: the render-target pool's growth).
- **Textures:** [eviction by a budget](../direct/texture-streaming.md#eviction-by-a-texture-budget-and-by-free-vram).

What is open: [open work](open-work.md#memory).

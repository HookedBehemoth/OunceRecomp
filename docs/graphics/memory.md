# GPU memory

This page says how the game's GPU memory is backed on a PC, and why that is safe. The classes, roles and rules are in
`libs/include/vk/vk_PoolClass.h`; a pool is a `vk::MemoryPool`
(`libs/include/vk/vk_MemoryPool.h`), and the Vulkan memory behind it is `libs/src/vk/vk_memory.cpp`.
A buffer is a `vk::Buffer` (`libs/include/vk/vk_Buffer.h`): a range of a pool, with no memory of its own.

## Decisions

- **No memory is watched.** A pool the CPU writes is one copy that both sides use, or it is copied at named points. The old
  page watch cost 1.4 ms of the sender thread per submission; the old claims broke on any path their census had not met.
- **A pool's class never changes.** It comes from its NVN flags and from the role that its maker, a function of libs, gives.
- **Nothing is flushed or invalidated.** An uploaded pool changes only by a file read, whose end uploads its range, and the GPU
  never writes it; every other class the CPU can reach is one copy in coherent memory. The game's flush functions do nothing
  (`UniformBlock::FlushElement` and its like).
- **Every gap stops the game:** a pool with no role, a use outside every pool, a CPU write into an uploaded pool, a
  buffer used after the end of its pool.
- **Resizable BAR is required** (graphics memory the CPU can write directly). Without it the first pool stops the game, and
  `ounce probe` fails `rebar`. There is no copy path.
- NVN addresses are separate from CPU pointers. Bad CPU pointers fault; nothing checks them in software.
- A pool's memory is freed once no recorded list holds it and the GPU has finished the last work sent by then.

Who makes the pools (read in OoT's code):

- There are 22 `nvnMemoryPoolInitialize` sites. All 4,574 pools of the gsys heap come from `ubo_heap_block_alloc` 0x8005e7c0 →
  `gpu_pool_create` 0x809de920.
- The heap shares a pool only between blocks of equal flags (0x809dea30), so 0x24 and 0x22 blocks never share a page.
- The game uses the pointer that `nvnMemoryPoolMap` returns. That is why a Vulkan mapping can be handed out.
- The CPU writes `memory_pool_allocator_heap_init`'s 0xa2 pool, `f_80f6a950`'s 0x22 pool and Vfx3's `f_812bc750` pools after making them.

## Uniform blocks: why direct-mapped 0x22 memory needs no tracking

C: read at the address. I: inferred.

- **Two copies.** A dynamic block has two copies, and its owner flips to the other one right before it writes. Static models
  have one. There is no central flip: `ubo_view_copy_flip` 0x80364ac0 does the views, others flip inline (0x80366f44, 0x804939fc,
  0x8034d09c, 0x8034d270) (C). Materials keep a buffer per copy and write what is dirty for it (`ubo_material_copy_write` 0x8009b7b0) (C).
  That each path runs once a frame is I. Blocks and writers: [uniform data](../direct/uniform-rings.md).
- **One frame behind.** `frame_end_wait_and_gate` 0x8042cd20 waits for the previous frame's fence (0x8042cdb4) before it opens the next
  frame (0x8042ce90). So frame N + 1 writes a copy that only frame N − 1 read (C; which fence index is I).
- **Flushes are no signal.** 0x22 blocks are never flushed (`tbz w0, #2` at 0x80c5846c) (C).

Exceptions, each to be fixed at its site:

1. **The camera block reads its previous copy:** `ubo_view_camera_write` (0x806dc650, 0x806dc6d8; inlined at 0x806dcac4..0x806dcec0) and
   `ubo_block_member_copy` 0x80355380. No race, but reads of mapped memory run at 24 MB/s (writes at 22 GB/s): 11.4 KB a frame is about
   0.45 ms. The fix is to copy from the CPU-side source at `[x28+0x2e0]`.
2. **Other CPU reads of model pools:** `model_prev_transform_write` 0x80021ca0, `cull_cpu_shapes`. About 1.3 KB a frame (I).
3. **`f_800ac5d0` writes every copy** (loop at 0x800ac66c). When it runs is unknown. The console would have the same race.
4. **The 16 MB ring's pool:** about 33 KB a frame of CPU reads (zstd, `terrain_tile_load`, `terrain_decode_cpu_copy`, `cull_cpu_occlusion_reader`),
   probably other data in the pool. It could cost 1.4 ms a frame. Look here first in a profile.
5. **GPU results in 0x22 pools** (reports, light sums, visibility): small, read after the fence.

Not known: what advances the fence index (+0x164 / +0x168); whether `ubo_view_copy_flip` and `0x8034cea0` run once a frame on every
dynamic-resolution path; who calls `f_800ac5d0`; what the `nvnBufferFlushMappedRange` site at `f_82108500`+0x510 flushes.

## Memory budget

- **Read it:** every 600 presents the log has `direct: vram (MB)`, `direct: main memory (MB)` and `direct: memory counts`
  (`libs/src/vk/vk_vma.cpp` `mem_owner_stats`). The main memory line also has the game's threads, made so far and alive, and what is
  used of the system region: 96 MB, from which each thread takes its thread-local
  blocks. Those of ended threads are used again once less than 1 MB is fresh.
- **What the game is told** (`mem.real_used`, `libs/src/guest/guest_Memory.cpp`): used = program + 16 MB + heap + mapped pages. `sys_nninit_startup`
  0x8262bb10 sizes the heap as total − used − 2,802 MB. agl's address heap (`f_809e2130`, `f_8080f010`, `f_8080f090`) answers total − used as its free
  size. Its growth (`f_8080d440`) maps pages and never checks. Nothing in the game evicts on these figures (C).
- **What our patches add** comes on top (`game_memory_extra`: the render-target pool's growth).
- **The picture** is the screen's size, 1920 x 1080 to 4K. The [transient pool](../direct/transient-pool.md) takes memory in 128 MB blocks.
- **Textures:** [eviction by a budget](../direct/texture-streaming.md#eviction-by-a-texture-budget-and-by-free-vram).
- **Command buffers** grow to each thread's need and are trimmed after a burst (`libs/src/vk/vk_cmd.cpp`).

## Open

- **Memory class of large GPU data:** flags put culling object a (about 93 MB), the probe block (150 MB), job scratch (16.5 MB),
  Vfx3's pools (88 MB) in system memory, which the GPU reads over PCIe. Fine on an RX 6950 XT, not measured
  on NVIDIA. The follow-up: a small host-cached header and a device-local payload.
- **The address heap maps more than the console allows** (Market: 4.1 GB against 2.8 GB), so its free size reads 0. Why is not known.
- **`kokiri_outdoor`** failed 1 of 7 runs on pictures (8 of 144 cells, the limit). Guess: the scene still settles.
- Not run: cutting grass and leaves by hand, saves, scene changes, NVIDIA, Windows.
- **Render-target storage as a buffer** is not served (logged, a strict event): textures and targets own no guest GPU memory.

## NVN call sites

The game calls NVN directly from inlined `nn::gfx` code, so the cut is at the NVN calls: `nvnBufferGetAddress` 498 sites,
`BindUniformBuffer` 167, `BindStorageBuffer` 164, `CallCommands` 106, `BindProgram` 98, `FlushMappedRange` 94, `nn::gfx::Buffer::Map` 81,
`DrawElements` 66, `BindTexturesDeferred` 35. Making resources is narrow: 22 pool initialize sites, 9 pool maps, 7 buffer maps,
19 `nvnTextureInitialize`, 9 `SetRenderTargets`, 12 `QueueSubmitCommands`.

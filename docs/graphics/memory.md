# GPU memory and buffers

## Why `claims` and the fixed guest window are replaced

The `claims` system forced every CPU-visible buffer pool into `DEVICE_LOCAL` VRAM using per-caller censuses (Kokiri and Market), bound-range upload heuristics, irreversible GPU-owned 16-byte grains, and dozens of instruction-level `nvn_claim_write` / `PATCH_NOP` patches. That design breaks on any gameplay path not hit during a census (for example, cutting grass/leaves via `SsboGrassCut` and `cull_veg_task_records_write`), breaks when unrelated allocators share a heap slab, and does not scale cleanly across games.

At the same time, keeping all game-visible memory inside a fixed 512 GiB `A64_MEM` guest window prevented the Vulkan renderer from handing its own mapped allocations (`vkMapMemory`) directly to the game without platform-specific hacks (`VK_EXT_map_memory_placed`, `udmabuf`, or `VK_EXT_external_memory_host`).

## Prerequisite: native host pointers (`agents/nintendo-switch2-aot-recompiler-fix`)

The native-memory worktree (`agents/nintendo-switch2-aot-recompiler-fix`, commits `b55afce7`..`54dbe59c`, untested) removes the fixed 512 GiB guest window (`A64_MEM` / `HOS_GUEST_SPACE`) and separates CPU pointers (`MkwVkCpuAddress`) from NVN logical GPU addresses (`MkwVkNvnAddress`, allocated by `gpu_address_reserve`).

Because `tools/re/re --game games/oot` confirms that `gpu_pool_create` (all 3 paths: `0x809dedf8`, `0x809df168`, `0x809df2bc`) and `agl_memory_pool_create` (`0x80f6cb30`) store and use the pointer **returned by `nvnMemoryPoolMap()`** (and `f_800a8df0` uses `nvnBufferMap()`), removing the guest-window constraint means **Vulkan can allocate and map GPU buffers itself and return `vkMapMemory(...)` pointers directly to the game on both Linux and Windows**.

One item in `agents/nintendo-switch2-aot-recompiler-fix` must be completed first when bringing it in:

- **Relocate static image data first — zero runtime pointer translation or range checks:** `emit.rs` currently emits a runtime call to `a64_cpu_ptr(i64)` on every memory load/store, and `hos_mem.c` acquires `objects_lock` + linearly scans `objects[]` inside `a64_cpu_ptr` / `hos_guest_range`. Relocate static image data and `ADR`/`ADRP` references at load/build time first so every pointer in lifted and host code is a plain native host pointer (`inttoptr` / `void *`) with **no** runtime address translation, no image-range check, no `objects[]` lookup, and no software range validation — invalid pointers fault directly via the OS MMU.

## Replacement boundary

All GPU memory pools in OoT come from **22 `nvnMemoryPoolInitialize` sites**, and all 4,574 gsys heap pools come through **one function**: `ubo_heap_block_alloc` (`0x8005e7c0`) → `gpu_pool_create` (`0x809de920`).

### 1. Slab isolation at `ubo_heap_block_alloc`

Never pack CPU-cached (`0x24`, potentially GPU-written + CPU-read) allocations into the same slab or 4 KiB page as CPU-uncached (`0x22`, CPU-write-only) allocations.

**Not needed in OoT (verified with `tools/re/re --game games/oot`):** `ubo_heap_block_alloc` computes the block's NVN flags word from its attributes and `gpu_pool_create` sub-allocates only from an existing pool whose flags word equals it (`0x809dea30`: `[pool + 0x148]` compared with the requested flags, masked `0x7fffffff`). Every heap pool therefore holds blocks of one flags word only, so `0x24` and `0x22` blocks never share a pool or a page. (Blocks of the same flags but different makers do share pools; that is why heap pools are classified from their flags alone, below.)

### 2. Pool classes from flags and role (implemented, Stage 3)

A pool's class is decided once, in `nvnMemoryPoolInitialize`, from its NVN flags and the **role** declared by the code that makes it (`renderer/api/nvn_pool_role.h`, `nvn_pool_classify`). `nvnMemoryPoolMap` / `nvnBufferMap` only return the CPU pointer fixed then; nothing about a pool changes after creation. Roles are declared as scopes by game patches at the creation sites (`games/<game>/patches/pools.c`, `assets.c`): the outermost scope names the role (a caller's role holds over a generic wrapper's default such as `gfx_memory_pool_init` or `agl_memory_pool_create`), except that the gsys GPU heap's own scope (`NVN_POOL_ROLE_HEAP`, at `gpu_pool_create` and `ubo_heap_block_alloc`'s allocator path) always wins when it is innermost: heap pools are classified from their flags alone. A pool made outside every scope, or a flags/role combination no rule covers, stops the game with the pool, its flags, role and maker named.

**No memory is watched.** Nothing scans, diffs or copies what the CPU may have written: a CPU-written pool is the GPU's only copy (mapped), or the GPU's copy is updated at named points (uploaded). The OS dirty-page watch (`os_mem_watch`, runtime/os) is no longer used by the renderer; it cost about 1.4 ms of the sender thread per submission (three a frame) in its page-table walks, and the menu ran at 49 fps (progress.md).

| Role | Used for | Class by flags |
|---|---|---|
| `HEAP` | gsys GPU heap pools | `CPU_NO_ACCESS` → VRAM; `GPU_NO_ACCESS` or `PHYSICAL` → host-only; `CPU_CACHED` (`0x24`) or `GPU_UNCACHED` (`0x12`) → host-cached; `0x22` → mapped; `SHADER_CODE` → fatal |
| `DYNAMIC` | agl's pool allocators (OoT: `memory_pool_allocator_heap_init`'s 8 MB `0xa2` pool, FontWork and the like; `f_80f6a950`'s `0x22` pool) | as `HEAP` |
| `HOST` | command memory, event words, descriptor pools, shader code, never-bound CPU tables | host-only |
| `IMAGES` | texture heaps, in-place texture files, render-target allocators, display buffers (and virtual pools) | host-only |
| `GPU_INPUT` | in-place files' GPU sections (BFRES vertex/index data, `res_inplace_pool`), NDSR weights | `CPU_NO_ACCESS` → VRAM, `GPU_NO_ACCESS` → host-only, else uploaded |
| `SHARED` | Vfx3's pools (`gsys_vfx_mgr_init`, its pool helper `f_812bc750`), terrain texel staging, NDVE, agl wrapper default | `CPU_NO_ACCESS` → VRAM, `GPU_NO_ACCESS` → host-only, else host-cached |

| Class | Vulkan backing | `nvnMemoryPoolMap` returns | CPU ↔ GPU |
|---|---|---|---|
| **Host-only** | none | the storage | a GPU buffer use of it is fatal |
| **VRAM** | `DEVICE_LOCAL`, made with the pool (shaders may reach it only through a stored address) | `NULL` | GPU only; a CPU invalidate is fatal |
| **Uploaded** | `DEVICE_LOCAL`, made with the pool | the storage (the CPU's copy, which the game also reads through its own pointer) | copied at the next submission (pages that are zero skipped), then only where a file is read into the storage (`nn_fs.c` → `nvn_pool_file_read`: writable for the read, the range uploaded after it) and where the game flushes a range (`nvnMemoryPoolFlushMappedRange`, `nvnBufferFlushMappedRange`). The storage is read-only from creation to finalize: any other CPU write faults and stops the game, naming the pool (gpu, size, flags, role, maker), the thread and the guest backtrace. A GPU write use or an invalidate is fatal too. |
| **Host-cached** | `HOST_VISIBLE \| HOST_COHERENT \| HOST_CACHED`, mapped once | the Vulkan mapping | one copy, as on the console; the CPU reads it at cached speed (the pools the CPU reads back) |
| **Mapped** | `DEVICE_LOCAL \| HOST_VISIBLE \| HOST_COHERENT` (resizable BAR), mapped once | the Vulkan mapping | one copy in VRAM: the CPU's writes go straight to it (about 22 GB/s on an RX 6950 XT); CPU reads are uncached (about 24 MB/s) |

Both mapped classes are seeded from the storage at creation; the pool's NVN address is retargeted to the mapping (`nvn_gpu_read/write`, the back end's `nvn_cpu_ptr`, events, reports, `nvn_cpu_to_gpu`); the storage gives its pages back and is sealed (no access, `os_cpu_mapping_protect`, runtime/os) until `nvnMemoryPoolFinalize`, which unseals it and copies the pool's bytes back. Reports the resolve step writes for render conditions land in the pool's only copy, so the CPU's and the GPU's values cannot differ.

The sites that wrote into a `GPU_INPUT` pool after its creation, found by the read-only storage's fault and given another role: `memory_pool_allocator_heap_init` (`0x80f6a894`, written 1.5 s into the boot) and `f_80f6a950` (`0x80f6aa08`) → `DYNAMIC`; Vfx3's pool helper `f_812bc750` (`0x812bc7ac`; `vfx_resource_load` fixes its resource up in `f_812a9700`) → `SHARED`.

### Requirement: Resizable BAR

The renderer needs a `DEVICE_LOCAL | HOST_VISIBLE | HOST_COHERENT` memory type in a heap of 1 GB or more: Resizable BAR (AMD: Smart Access Memory) with Above 4G Decoding, enabled in the PC's firmware. An integrated (UMA) GPU, whose memory is all device-local and host-visible, has it. Without it the first memory pool stops the game with the GPU's name and that instruction (`memory_init`), and `ounce probe` fails its `rebar` item. There is no copy path for GPUs without it.

## Uniform blocks: why direct-mapped 0x22 memory needs no tracking

Found with `tools/re/re --game games/oot`; labels in `games/oot/labels.txt`. "Verified": read at the instructions named; "inferred": not read to the end.

- **Owners.** Every gsys heap uniform block is a "ubo object": `ubo_object_pool_alloc` (`0x805215b0`) → `ubo_object_block_alloc` (`0x80522050`) → `ubo_heap_block_alloc` (`0x8005e7c0`) → `gpu_pool_create` (`0x809de920`), in `0x22` pools. Fields: +0x20 base offset, +0x38 pool record (`[[+0x38]+0x10]+0x100` the CPU mapping), +0x40 member size, +0x48 element count, **+0x4a the copy count (low nibble) and the current copy (high nibble)**. A binder's address is `base + align(size, 0x100) × (count × copy + element)` (`ubo_object_bind_uniform` `0x8029f590`, `ubo_object_flush` `0x80c583d0`). Verified.
- **Copies.** Two for the view/camera block (13,568 bytes), the environment block (16,960), the small per-view block, dynamic models' shape, material and skeleton blocks, instanced, deformable and Vfx3 blocks; one for static models (a fixed address). The mechanism is verified; the per-block counts come from the census in work/assets/native/uniform-buffers.md §1.1.
- **The swap.** There is no central swap: each owner flips its own copy index (`1 - copy`) right before it writes. `ubo_view_copy_flip` (`0x80364ac0`) flips the pipeline's index at +0xbc4 (`0x80364ae0`) and calls `ubo_model_scene_view_write` (`0x80364ee0`) for each view, which stores the copy into the view block's +0x42a high nibble (`0x80365124`) and the copy's CPU address at +0x3f8 (`0x80365188`); the camera writers (`ubo_view_camera_write` `0x806dc520`, `ubo_view_pool_write` `0x80354ac0`) write through those. Other owners flip inline: `0x80366e00` (`0x80366f44`), `0x80493950` (`0x804939fc`), `0x8034cea0` (`0x8034d09c`, `0x8034d270`). Materials keep an NVNbuffer per copy: `ubo_material_copy_write` (`0x8009b7b0`, from `cull_cpu_shapes` at `0x800a2728`, the copy from the model's +0x14 low bits) writes the parameters dirty for that copy and clears that copy's mask, so a change reaches each copy at its turn. Verified. That each flipping path runs exactly once a frame is inferred (the census measured period 2).
- **Threads and the fence.** Stage C writes (main thread and ModuleSystemWorker1–5: calc jobs, render jobs, layer lists; camera, shape and skeleton blocks after their binds are recorded) come before the Presentation Thread's `frame_present_submit` (`0x805902c0`) calls `nvnQueueSubmitCommands` (`0x80590374`) and `nvnQueueFenceSync` into one of two fences (`0x80590378`). `frame_end_wait_and_gate` (`0x8042cd20`) waits on the other, the previous frame's (`nvnSyncWait(..., -1)` at `0x8042cdb4`), before it signals the gate that starts the next frame's stage C (`0x8042ce90`). So frame N+1 writes copy (N+1)&1, which only frame N−1's GPU work read, and that work is complete. The wait and the fence placement are verified; which fence index the wait takes (+0x168 against +0x164) rests on docs/direct/frame-loop.md (inferred).
- **Flushes are no signal.** The ubo paths call `nvnMemoryPoolFlushMappedRange` only for `CPU_CACHED` pools (`tbz w0, #2` at `0x80c5846c`; also `0x806dd424`, `0x803551fc`): `0x22` blocks are never flushed. Verified.

**Exceptions** (each a per-site fix, never a watch):

1. **CPU reads of `0x22`: the camera block's read-modify-write.** `ubo_view_camera_write` copies the previous copy (`(cur + n − 1) % n`, `0x806dc650`) into the current one (`0x806dc6d8`, verified; four more inline copies at `0x806dcac4`..`0x806dcec0`, inferred), and `ubo_block_member_copy` (`0x80355380`) copies members ubo → ubo (7 calls from `ubo_view_pool_write`, 1 from `ubo_view_camera_write`). Race-free (nobody writes the source copy), but through the BAR it is an uncached read: about 11.4 KB a frame (census), and at the measured ~24 MB/s an 11.4 KB read takes about 0.45 ms of the writing thread. The fix: copy from a CPU-side shadow (the writer's own 0x2420-byte source at `[x28+0x2e0]` is already in CPU memory), patched at those sites.
2. **Other CPU reads of model pools:** `model_prev_transform_write` (`0x80021ca0`) and `cull_cpu_shapes`, about 1.3 KB a frame (census; inferred). The same fix if they show in a profile.
3. **Blocks written into every copy:** `f_800ac5d0` copies into all copies (loop at `0x800ac66c`). When it runs is unknown; during a frame it would write the copy the GPU reads, a race the console has too.
4. **Single-copy (static) blocks:** written in place, as on the console. No tracking needed.
5. **The dynamic ring** `ubo_ring_16mb` (`0x802a8fc0`): a lock-free bump allocator over 16 MB with no fence, written once per allocation; it lasts hundreds of frames. The census puts about 33 KB a frame of CPU reads on its pool (zstd, `terrain_tile_load`, `terrain_decode_cpu_copy`, `cull_cpu_occlusion_reader`), probably other data sharing the pool (unresolved). Uncached, that would cost about 1.4 ms a frame: the first thing to check in a profile.
6. **GPU-written data in `0x22` pools the CPU reads:** report and query slots, the exposure light sums, the light-visibility counters, dynres timing (docs/direct/pool-claims.md): coherent through the BAR, read after the fence; small (64 bytes to about 5 KB a frame), uncached.
7. Inline updates (`nvnCommandBufferUpdateUniformBuffer`) are ordered by the GPU and never CPU-written: unaffected.

Not determined: the instruction that advances the fence index (+0x164/+0x168); whether `ubo_view_copy_flip` and `0x8034cea0` run exactly once a frame on every dynres path; who calls `f_800ac5d0` and when; what the one `nvnBufferFlushMappedRange` site (`f_82108500`+0x510) flushes.

### Performance debt this leaves

Flags-only heap classification puts every `0x24` heap pool in `HOST_CACHED` system memory, including large GPU-hot ones (OoT: culling object a's lists and instance buffers, ~93 MB; the probe calc block, ~150 MB; job scratch, ~16.5 MB; DKB: a 450 MB GPU-written block), and the `SHARED` role puts Vfx3's 88 MB particle pool there. Correct on every GPU (UMA semantics), but GPU reads of them cross PCIe. The plan's per-class split (a `HOST_CACHED` header, a `DEVICE_LOCAL` payload) for these systems is the follow-up. The uncached CPU reads of mapped memory (the exceptions above) are the other.

## Required invariants

- Every GPU-visible pool gets an independent NVN logical address (`MkwVkNvnAddress`) mapped in the shader BDA address table — completely decoupled from CPU pointers.
- No software range validation on native CPU pointers; bad CPU pointers fault via the OS MMU.
- Frame-fenced release: a finalized pool's region (and its arena block, given back to Vulkan once wholly free) is released when no recorded list holds it any more (a list is freed only after its last submission was sent) and the GPU completed the timeline value sent by then; staging waits for the value of the batch that carries it.
- **Fatal on stub:** Any pool with unrecognized NVN flags or no role, any unimplemented `nvnMemoryPool*` / `nvnBuffer*` proc, any GPU access outside a registered pool or of a host-only pool, a GPU write or invalidate of an uploaded pool, a CPU write into an uploaded pool's storage outside a file read, and a GPU without resizable BAR stop the game immediately (descriptor-table candidates, which a program may never pick, are checked with `memory_holds` first).

## Memory budget

The console gives OoT about 9.8 GB of unified memory. On a PC the same game holds guest memory (main memory), VRAM, and the
driver's memory beside them. What keeps each part near the console's, and where to read it.

### Read it: the memory lines

Every 600 presents the renderer logs three lines (`renderer/vk_vma.cpp` `mem_owner_stats`, `vk_present.cpp`):

- `direct: vram (MB)`: textures (store, terrain, glyphs, ...), targets (the transient pool's blocks with memory and its
  use; targets outside it), buffers (arenas, task pools, constants, tables, pool buffers), room free in VMA's blocks, and
  the rest of the driver's usage as "unaccounted" (command buffers, shader objects, the swapchain).
- `direct: main memory (MB)`: the process's resident memory as anonymous + file + shared. The guest's memory is anonymous
  (native host mappings), so the anonymous pages are split into the guest's (resident by `mincore`: program, system
  region, heap, address regions, VAMM region; of them the storage of uploaded and host-only pools), ours (the back end's
  owners and the host's ledger, `runtime/hos_ledger.h`) and the rest. It also gives what the game is told (used of total,
  the pages it mapped) and the address space handed out.
- `direct: memory counts`: allocations by owner; command buffers with a byte estimate (about 70 KB a buffer: the driver's
  unaccounted VRAM against the buffer count in two builds, RADV; inferred, the driver gives no figure and its usage did not
  move at a trim); shader objects; constant blocks asked, distinct, and the bytes shared.

### What the game is told (runtime/hos_mem.c, `mem.real_used`)

`nninitStartup` (`sys_nninit_startup`, `0x8262bb10`) sizes the heap once as total − used − 2,802 MB, and agl's
virtual-address heap (`f_809e2130`, getFreeSize `f_8080f010`, getMaxAllocatableSize `f_8080f090`) answers its free size as
total − used on every call; a heap made with size 0 on it (`sead_exp_heap_create_b`) takes all of it. The VA heap's
growth (`f_8080d440`) maps pages with `AllocateAddressRegion` + `AllocateMemoryPages` and never checks a budget. Used
memory is therefore program + system (16 MB) + the heap + the pages mapped by `AllocateMemoryPages` /
`MapPhysicalMemory` (counted per page, a bitmap per address region and for the VAMM region, less `FreeMemoryPages` /
`UnmapPhysicalMemory`), in `QueryMemoryInfo` and svc `GetInfo` 7 and 22 alike. Before, the answer was program + 16 MB
for ever: the VA heap saw about 9.7 GB free instead of the console's 2.8 GB, and its address space grew from 8.8 to
13.6 GB in play (Kokiri, 34 s: address regions 3,423 → 2,673 MB resident, process 5,250 → 4,510 MB). Nothing in the game
evicts on these figures (RE, verified): a full VA heap is a failed allocation, as on the console. `mem.real_used=0` gives
the old answers, for an A/B.

What our patches add comes on top of the console's budget: `game_memory_extra` (OoT: the render-target pool's whole
growth over the shipped 305 MB, `oot_probes.c`) raises the total, so the heap, which holds the grown Graphics heap, grows by
as much and the VA heap's free figure stays the console's.

### The picture and the render targets

The window textures (three) hold the picture, the largest frame: the screen's size (or the window's when larger, or
headless), at least 1920 x 1080 and at most 3840 x 2160's pixels (`runtime/hos_main.c`). It was at least 3840 x 2160,
so the render-target pool was scaled for 4K (687 MB) whatever the window. The transient pool's range stays twice the
game's pool, but it is address space: device memory comes in 128 MB blocks as targets are bound in them
([the transient pool](../direct/transient-pool.md)).

### Textures

Eviction follows this process's texture bytes against a budget (`tex.budget_mb`; by default three quarters of the VRAM
heap less the rest of the process's use, at least 4,378 MB), with free VRAM as the second trigger
([texture streaming](../direct/texture-streaming.md#eviction-by-a-texture-budget-and-by-free-vram)).

### Command buffers (renderer/vk_cmd.cpp)

Each recording thread's slots grow to that thread's own need (the most buffers one of its frames took in the last two
windows of 600 frames), not to the most a whole frame took. After a burst, a slot holding more than twice its need is
trimmed back to the need and a quarter (the surplus freed, its pool reset with `VK_COMMAND_POOL_RESET_RELEASE_RESOURCES_BIT`).
Steady frames neither make nor free buffers.

### Other

- Program constants (c1, `vk_shader.cpp` `c1_put`) are put once per distinct content: the draw variants of a program
  asked for the same block each time and kept a copy each, never freed.
- Terrain tile bytes (`assets.c`) are let go when their storage is reused (a texture or another tile over part of it at
  another address) or its pool is finalized (`game_pool_finalized`); they were kept per storage address for ever.

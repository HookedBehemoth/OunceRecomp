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

Never pack CPU-cached (`0x24`, potentially GPU-written + CPU-read) allocations into the same slab or 4 KiB page as CPU-uncached (`0x22`, CPU-write-only) allocations. Force dedicated pools or separate slabs by memory class at `ubo_heap_block_alloc` so bidirectional buffers never alias write-only `DEVICE_LOCAL` slabs.

### 2. Structural Vulkan memory classes (no per-caller table)

Every pool is assigned a Vulkan backing from its NVN flags and resource role alone:

| Class | How it is identified | Vulkan backing & `nvnMemoryPoolMap` behavior |
|---|---|---|
| **Textures & targets** | `agl` texture heap, BNTX, DTA, display buffers | Host-owned `VkImage`s (`DEVICE_LOCAL`). No GPU buffer pool. |
| **Host-only** | `GPU_NO_ACCESS`, `SHADER_CODE`, command/event/descriptor pools | Plain host CPU memory (`b->mem`). Never mapped to the GPU. |
| **Pure GPU** | `CPU_NO_ACCESS` | `DEVICE_LOCAL` VRAM. `nvnMemoryPoolMap` returns `NULL`. |
| **Static read-only buffers** | In-place asset files (`gfx_memory_pool_init` `0x24` BFRES VB/IB, pre-filled in `b->mem`) | `DEVICE_LOCAL` VRAM, uploaded once from `b->mem` on init / first use. |
| **CPU→GPU per-frame buffers** | `0x22` CPU-uncached pools (UBOs, dynamic rings, vertex streams, BDA pointer tables, probe streams) | On ReBAR GPUs where CPU reads are absent: `DEVICE_LOCAL \| HOST_VISIBLE \| HOST_COHERENT`, with `vkMapMemory` returned directly from `nvnMemoryPoolMap` (zero staging copy). On non-ReBAR GPUs or pools with CPU reads (e.g. camera UBO read-modify-write): `DEVICE_LOCAL` VRAM synced via automatic OS dirty-page tracking (`userfaultfd` WP / `mprotect` on Linux, `GetWriteWatch` on Windows) flushed before submit. |
| **Small bidirectional CPU↔GPU buffers** | `0x24` CPU-cached / invalidated blocks (`SsboGrassCut`, `GatherLeaf`, culling headers/counts, `DepthBufferEx`, exposure, light visibility, timing blocks, reports) | Standard Vulkan **`HOST_VISIBLE \| HOST_COHERENT \| HOST_CACHED`**, with `vkMapMemory` returned directly from `nvnMemoryPoolMap` / `nvnBufferMap` (seeded from `b->mem` if initialized with existing bytes). Exact console UMA semantics on AMD, NVIDIA, and Intel (Linux & Windows) with zero `PATCH_NOP` resets and zero readback state machines. |
| **Hot/large bidirectional exceptions** | Bandwidth-heavy GPU arrays also mutated by CPU (e.g. `Vfx3` GPU particle records) | Keep the GPU payload in `DEVICE_LOCAL` VRAM and replace **only that engine class** cleanly (or split its small CPU-read header into `HOST_CACHED` while keeping its large payload in `DEVICE_LOCAL`). |

### Why this holds across AMD, NVIDIA, and Intel

- Returning Vulkan's `vkMapMemory` pointer directly works identically on Linux and Windows, AMD, NVIDIA, and Intel — zero guest-window placement hacks and zero external-memory imports.
- System RAM (`HOST_CACHED`) only hurt NVIDIA performance when **hundreds of megabytes of scene geometry, hot UBOs (read ~150×/frame), and GPU scratch** lived in it. Keeping all high-bandwidth data in `DEVICE_LOCAL` VRAM while mapping only small bidirectional mailboxes directly from `HOST_CACHED` preserves discrete-VRAM performance and restores 100% UMA correctness for culling, leaf cutting, depth grid, exposure, and readbacks.
- Any pool that falls back to staging uses automatic dirty-page tracking over the small CPU-written working set (~40–60 KiB/frame of UBOs plus streams) and catches **every** CPU write — including pointer-chased BDA writes — with zero manual `nvn_claim_write` patches.

## Required invariants

- Every GPU-visible pool gets an independent NVN logical address (`MkwVkNvnAddress`) mapped in the shader BDA address table — completely decoupled from CPU pointers.
- No software range validation on native CPU pointers; bad CPU pointers fault via the OS MMU.
- Frame-fenced release: destroyed pools, `vkMapMemory` allocations, and staging buffers wait for the Vulkan timeline value of the last submission that referenced them.
- **Fatal on stub:** Any pool with unrecognized NVN flags, any unimplemented `nvnMemoryPool*` / `nvnBuffer*` proc, or any GPU access outside a registered NVN region calls `hos_fatal` immediately.

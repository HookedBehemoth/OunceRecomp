# Architecture

## Where the cut sits (verified from the OoT binary)

Reverse engineering OoT (`tools/re/re --game games/oot`) shows an asymmetric boundary between command recording and resource allocation:

- **Command and address calls are wide and inlined.** Nintendo's header-only `nn::gfx` templates were inlined directly into `main`: `nvnBufferGetAddress` has 498 direct call sites, `nvnCommandBufferBindUniformBuffer` 167, `nvnCommandBufferBindStorageBuffer` 164, `nvnCommandBufferCallCommands` 106, `nvnCommandBufferBindProgram` 98, `nvnMemoryPoolFlushMappedRange` 94, `nvnCommandBufferDrawElements` 66, `nvnCommandBufferBindTexturesDeferred` 35, and `nn::gfx::Buffer::Map` (`f_800a8df0`) 81 callers. Cutting above NVN for draws/binds means rewriting hundreds of scene and pass functions.
- **Resource and memory creation is narrow.** Across the entire binary there are only 22 `nvnMemoryPoolInitialize` sites, 9 `nvnMemoryPoolMap` sites, 7 `nvnBufferMap` sites, 19 `nvnTextureInitialize` sites, 9 `nvnCommandBufferSetRenderTargets` sites, and 12 `nvnQueueSubmitCommands` sites. All 4,574 `gpu_pool_create` pools funnel through a single caller: `ubo_heap_block_alloc` (`0x8005e7c0`), which itself has only two callers (`dta_alloc` and `ubo_object_block_alloc`).

The architecture cuts at that natural narrow waist:

1. **Commands: NVN proc table (`nvn_procs_load` @ `0x812be290`) directly into Vulkan.** No per-pass scene hooks and no parallel UI draw recorder.
2. **Memory: `nvnMemoryPoolInitialize` + `ubo_heap_block_alloc`.** Structural discrete-GPU memory classes replace the per-caller `claims` table and `PATCH_NOP` reset hacks.
3. **Images: `agl::TextureDataMgr` + `DTA` + `nvnTextureInitialize`.** Host owns `VkImage`s directly with explicit uploads and render-target allocation.
4. **Shaders: recompiled Ampere → SPIR-V.** Original game shaders stay; the translator may be updated alongside the backend (e.g. descriptor heaps, cleaner bindings).

## One recording, submitted in game order

The legacy path records every NVN command twice: `runtime/nvn_native.c` encodes arguments into `nvn_op_hdr` + `NOP_*` byte records (`REC(...)`), tracks handles via `nvn_list.c` control-memory marks/sweeps, flushes them through `gpu_emit`, and `renderer/vk_lists.cpp` / `vk_pass.cpp` decodes those records back out into Vulkan calls. The UI prototype added yet another layer (`oot_host_gfx.c` → `HostGfxPass` → `vk_host_gfx.cpp` → `NOP_*` → Vulkan).

That entire record-and-decode pipeline is removed:

- Each NVN command proc calls a **direct, typed host Vulkan recorder function** on the calling thread (`cmd_bind_program`, `cmd_bind_ubo`, `cmd_draw_indexed`, `cmd_dispatch`, `cmd_barrier`, etc.).
- Per-frame command buffers (layer, gate, render job, compute, immediate) record straight into their Vulkan command buffer in one pass.
- No intermediate `NOP_*` byte stream, no `nvn_list.c` control-memory sweeping, and no `HostGfxPass` copy-and-re-encode layer.
- When the game calls `nvnQueueSubmitCommands`, the recorded Vulkan command buffers are submitted to the GPU in the exact order the game submitted them.
- Pre-recorded load-time lists (`CallCommands` of static vertex/draw/shape/material lists) are the only recordings retained across frames ([Scene and pre-recorded lists](scene.md)).

## Three layers

1. **Runtime proc & seam layer (`runtime/` and `games/oot/patches/`):** Implements the NVN proc table directly over the typed renderer ABI, plus minimal engine seams only where needed (`ubo_heap_block_alloc` slab isolation, `agl` texture/DTA ownership, and hot bidirectional class exceptions such as `Vfx3`).
2. **Direct Vulkan C ABI (`renderer/api/`):** Typed commands for command buffers, resources, uploads, programs, queues, syncs, and present — no `NOP_*` opcodes and no version negotiation (host and renderer build together).
3. **Vulkan 1.3 renderer (`renderer/`):** Single-pass command recording, platform-agnostic discrete-GPU memory management, shader translation, and presentation.

## Rules

- **Fatal on every stub.** Every unimplemented proc, unsupported flag, unclassified pool, or stubbed path during implementation calls `hos_fatal` immediately with the call name and site. Never silently skip, drop, or fall back to an old path.
- **One recording, no decode pass.** Never serialize a command into an intermediate NVN/host opcode stream only to parse it again before emitting Vulkan.
- **Submit in game order.** Preserve the game's submission, barrier, event, and queue ordering directly.
- **No per-caller `claims` guesses.** Memory placement and coherency come from structural flags, slab isolation, automatic dirty-page tracking, and standard Vulkan `HOST_CACHED` memory — never from scene-sampled censuses or instruction-level `nvn_claim_write` / `PATCH_NOP` patches.
- **Portable Vulkan 1.3 with native host pointers.** Builds on the native-pointer memory model (`agents/nintendo-switch2-aot-recompiler-fix`: no fixed 512 GiB `A64_MEM` guest window, distinct `MkwVkCpuAddress` and `MkwVkNvnAddress` domains). Because lifted code uses native host pointers, `nvnMemoryPoolMap` / `nvnBufferMap` can hand out Vulkan `vkMapMemory` pointers directly on both Linux and Windows without `udmabuf`, `VK_EXT_external_memory_host`, or Linux-only `VK_EXT_map_memory_placed`.
- **Keep original shaders and scene/UI logic.** Only host-only work (presentation, optional upscaling) uses host shaders.

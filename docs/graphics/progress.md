# Implementation progress

## Current stage

**Plan revised — ready to begin Stage 1.**

After auditing the OoT binary with `tools/re/re --game games/oot` and reviewing the UI prototype (`94045185`) alongside the `claims` regressions (e.g. uncuttable leaves/grass), the plan was realigned around the binary's actual narrow waist ([Architecture](architecture.md), [Migration and validation](migration.md)):

- **Why the earlier plan did not hold:** `docs/graphics/` was originally drafted (`1626042b`) assuming custom shaders and a full scene/UI renderer replacement. Even after pivoting (`25209417`) to keep the game's shaders, `nn::gfx` is inlined across hundreds of functions in `main` (498 `nvnBufferGetAddress`, 167 `BindUniformBuffer`, 164 `BindStorageBuffer`, 106 `CallCommands`, 98 `BindProgram`, 66 `DrawElements`), so hooking UI/scene draws above NVN duplicated command recording without removing unified-memory assumptions. The UI prototype (`94045185`) ended up copying data by value into `HostGfxPass`, discarding it, and re-encoding `HostGfxDraw` back into `NOP_*` structs on the existing NVN list.
- **New direction:** Keep the scene renderer, UI renderer, and recompiled original shaders; remove the `REC()`/`NOP_*` record-and-decode layer so NVN command procs record directly into Vulkan once and submit in exact game order; replace `claims` at the narrow allocation bottleneck (22 `nvnMemoryPoolInitialize` sites + single `ubo_heap_block_alloc` caller) using slab isolation, automatic OS dirty-page sync for `DEVICE_LOCAL` CPU→GPU pools, and `HOST_VISIBLE | HOST_COHERENT | HOST_CACHED` for small bidirectional CPU/GPU buffers. **Fatal on every stubbed path during implementation.**

## Current tree state (before Stage 1)

- Direct Vulkan backend (`renderer/vk_*.cpp`) and native NVN proc layer (`runtime/nvn_native.c`) run OoT with Eden's Ampere → SPIR-V translator, but still route commands through `REC()`/`NOP_*` byte-stream recording + `nvn_list.c` control-memory sweeping + `vk_lists.cpp` decoding.
- Legacy `claims` (`renderer/vk_claims.cpp`, `games/oot/patches/pools.c`, `cull_lists.c`, `depth_grid.c`, `gpu_readers.c`) is still active and has known gameplay regressions on unexercised bidirectional paths (such as cutting leaves/grass).
- Earlier UI prototype files (`games/oot/patches/oot_host_gfx.c`, `runtime/host_gfx.c`, `renderer/api/graphics_host_api.h`, `renderer/vk_host_gfx.cpp`, and `host_gfx_ui_active()` hooks in `runtime/nvn_native.c`) are still in the tree and scheduled for removal in Stage 1.
- Binary audit completed via `tools/re/re --game games/oot`: all NVN command, memory, map, flush, invalidate, texture, render-target, and queue call sites counted and mapped; confirmed `gpu_pool_create` and `agl_memory_pool_create` store and use the return value of `nvnMemoryPoolMap()`.
- Native-pointer worktree (`agents/nintendo-switch2-aot-recompiler-fix`, commits `b55afce7`..`54dbe59c`, untested) reviewed: removes the 512 GiB `A64_MEM` guest window and separates `MkwVkCpuAddress` from `MkwVkNvnAddress`, enabling direct `vkMapMemory` return pointers from `nvnMemoryPoolMap` / `nvnBufferMap`. Before landing, finish static image data relocation first so every CPU pointer is a plain native pointer (`inttoptr` / `void *`) with zero `a64_cpu_ptr` / image-range / `hos_guest_range` checks.

## Next

1. **Stage 1:** Remove the parallel UI `HostGfxPass` double-recording seam (`oot_host_gfx.c`, `host_gfx_ui_*`, `vk_host_gfx.cpp` re-encoding) and introduce the direct, typed Vulkan command-recording C ABI with `hos_fatal` on every stubbed entry point.
2. **Stage 2:** Eliminate `REC()`/`NOP_*` encoding/decoding and `nvn_list.c` control-memory sweeping — record NVN command procs directly into Vulkan command buffers once and submit in game order.
3. **Stage 3:** Land and fix the native-pointer memory model from `agents/nintendo-switch2-aot-recompiler-fix`, add slab isolation at `ubo_heap_block_alloc` (`0x8005e7c0`), return `vkMapMemory` directly for `0x24` `HOST_VISIBLE | HOST_COHERENT | HOST_CACHED` bidirectional pools (and ReBAR `0x22` pools where safe) with automatic dirty-page sync fallback, delete `claims`, and verify cutting leaves/grass works natively.
4. **Stage 4:** Consolidate all 19 `nvnTextureInitialize` sites, `agl::TextureDataMgr`, glyph/terrain uploads, and DTA render targets onto host-owned `VkImage`s.

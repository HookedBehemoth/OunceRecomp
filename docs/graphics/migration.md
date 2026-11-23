# Migration and validation

## Fatal-on-stub policy

**During every stage of implementation, any stubbed or unimplemented path MUST call `hos_fatal` immediately** (naming the missing proc, op, flag, or resource). Do not leave silent no-ops, do not skip draws/commands, and do not keep a legacy `NOP_*` or `claims` fallback behind a flag.

## Stages

1. **Retire the double-recording UI seam and define the direct typed ABI.**
   - Remove the parallel `HostGfxPass` / `host_gfx_ui_*` UI recorder (`oot_host_gfx.c`, `host_gfx.c` UI state/draw hooks, `vk_host_gfx.cpp` re-encoding, and `host_gfx_ui_active()` branches in `nvn_native.c`).
   - Define the direct, typed Vulkan recording C ABI in `renderer/api/` (one function per command/state/resource operation, no `NOP_*` opcodes, no version negotiation). Every unimplemented entry point calls `hos_fatal`.

2. **Eliminate the record-and-decode (`REC` / `NOP_*` / `nvn_list.c`) layer.**
   - Wire each `nvnCommandBuffer*` proc in `runtime/nvn_native.c` directly to its typed Vulkan command-buffer call on the calling thread — one recording, no `nvn_op_hdr` scratch buffer, no `gpu_emit` decoding switch.
   - Replace `nvn_list.c` control-memory `COPY_MARK` sweeping with direct host handle lifetimes; keep compact typed replay lists *only* for pre-recorded load-time lists (`CallCommands`), never for per-frame lists.
   - Submit recorded Vulkan command buffers in the game's exact `nvnQueueSubmitCommands` order.
   - Delete `NOP_*` opcodes, `REC()`/`RECN()`, `vk_lists.cpp` op decoders, and `nvn_list.c`.

3. **Land native host pointers and replace `claims` with the structural discrete-GPU memory model.**
   - Bring in and test the native-pointer work from `agents/nintendo-switch2-aot-recompiler-fix`: finish static image data / `ADR`/`ADRP` relocation first so every lifted load/store and host pointer is a plain native pointer (`inttoptr` / `void *`), removing `a64_cpu_ptr`, `hos_guest_range`, and all runtime pointer checks (relying solely on the OS MMU to fault on bad pointers).
   - Add slab isolation at `ubo_heap_block_alloc` (`0x8005e7c0`) so `0x24` CPU-cached/bidirectional blocks never share a slab or 4 KiB page with `0x22` CPU-write-only blocks.
   - Implement structural backing at the 22 `nvnMemoryPoolInitialize` sites: `CPU_NO_ACCESS` → `DEVICE_LOCAL`; `GPU_NO_ACCESS`/`SHADER_CODE` → host RAM; in-place BFRES → load-once `DEVICE_LOCAL`; `0x24` CPU-cached / bidirectional blocks → `HOST_VISIBLE | HOST_COHERENT | HOST_CACHED` with `vkMapMemory` returned directly from `nvnMemoryPoolMap` / `nvnBufferMap`; `0x22` CPU→GPU pools → direct `vkMapMemory` of ReBAR `DEVICE_LOCAL | HOST_VISIBLE` where safe, or `DEVICE_LOCAL` with automatic OS dirty-page tracking (`userfaultfd` WP / `mprotect` on Linux, `GetWriteWatch` on Windows) for CPU-read or non-ReBAR pools.
   - Keep whole-class replacement only for bandwidth-hot bidirectional systems (`Vfx3` GPU particle records, plus splitting large GPU-only culling payloads from CPU-read headers if profiling requires it).
   - Delete `vk_claims.cpp`, `nvn_claims.h`, the per-caller `pools.c` table, `nvn_claim_write` instruction hooks, `cull_lists.c` grass-cut/reset `PATCH_NOP`s, `depth_grid.c` camera-staging hacks, and redundant `gpu_readers.c` workarounds.

4. **Host-owned textures, glyph atlas, and render targets.**
   - Route all 19 `nvnTextureInitialize` sites, `agl::TextureDataMgr`, glyph/terrain uploads, DTA render targets, and display buffers through host-owned `VkImage` creation and fence-governed lifetimes with zero guest GPU texture pools.

5. **Shader translator upgrades (optional, decoupled).**
   - Once single-pass recording and the new memory model are clean and green, evolve the Ampere → SPIR-V translator (e.g. descriptor heaps, cleaner bindings) without touching game draw logic.

6. **Cross-platform verification & cleanup.**
   - Verify on AMD and NVIDIA, Linux and Windows, with zero `claims` or `NOP_*` code left in the tree.

## Stage completion criteria

Each stage requires:
- Game-free unit tests covering ABI, dirty-page tracking, and handle lifetime logic.
- Clean OoT patch scan (`ounce-lift scan --game games/oot`) and build (`ounce build oot`).
- Automated runs (`ounce test oot` including `kokiri`, `kokiri_outdoor`, `kokiri_menu`) with Vulkan validation + synchronization validation clean.
- Interactive gameplay checks covering paths previously broken by `claims` (including cutting grass/leaves in Kokiri Forest, menus, saves, and scene transitions).
- Frame-time and VRAM profiling (confirming `HOST_CACHED` mailboxes add negligible GPU cost on NVIDIA and AMD).
- Progress update in [progress.md](progress.md).

# Implementation progress

## Current stage

**Stage 1 complete — ready for Stage 2.**

After auditing the OoT binary with `tools/re/re --game games/oot` and reviewing the UI prototype (`94045185`) alongside the `claims` regressions (e.g. uncuttable leaves/grass), the plan was realigned around the binary's actual narrow waist ([Architecture](architecture.md), [Migration and validation](migration.md)):

- **Keep the scene renderer, UI renderer, and recompiled original shaders.**
- **One recording, submitted in game order:** remove `REC()`/`NOP_*` record-and-decode and `nvn_list.c` control-memory sweeping.
- **Native host pointers + structural memory model:** relocate static image data first (zero `a64_cpu_ptr` / `hos_guest_range` software checks), return Vulkan `vkMapMemory` pointers directly from `nvnMemoryPoolMap`/`nvnBufferMap`, and replace `claims` at the allocation bottleneck (`ubo_heap_block_alloc` + 22 `nvnMemoryPoolInitialize` sites).
- **Fatal on every stub** during implementation.

## Completed

- **Binary audit (`tools/re/re --game games/oot`):** mapped all NVN command, memory, map, flush, invalidate, texture, render-target, and queue call sites; confirmed `gpu_pool_create` and `agl_memory_pool_create` store and use the return value of `nvnMemoryPoolMap()`.
- **Native-pointer worktree reviewed (`agents/nintendo-switch2-aot-recompiler-fix`, commits `b55afce7`..`54dbe59c`, untested):** removes the 512 GiB `A64_MEM` guest window and separates `MkwVkCpuAddress` from `MkwVkNvnAddress`, enabling direct `vkMapMemory` return pointers. Before landing in Stage 3, finish static image relocation first so every CPU pointer is a plain native pointer (`inttoptr` / `void *`) with zero runtime checks.
- **Stage 1 complete:**
  - Retired the parallel UI double-recording seam (`oot_host_gfx.c`, `host_gfx.c`, `host_gfx_runtime.h`, `graphics_host_runtime.h`, `graphics_host_api.h`, `vk_host_gfx.cpp`, `host_gfx_ui_*` hooks in `runtime/nvn_native.c`, `pass_host_draw`, `pool_*_id_valid`, and the 3 old UI prototype tests/fixtures).
  - Defined the direct, typed Vulkan command-recording ABI in `renderer/api/gpu_cmd_api.h` (52 typed entry points, zero `NOP_*` opcodes, no version negotiation) and implemented `renderer/vk_cmd_api.cpp` with immediate fatal termination (`os_exit(88)`) on every stubbed entry point.
  - Wired `gpu_cmd_api()` loading and complete non-NULL table validation into `runtime/rx_backend.c` (`rx_cmd()` in `runtime/renderer.h`).
  - Added game-free unit test `nvn::gpu_cmd_api` (`ounce/tests/fixtures/gpu_cmd_api_test.cpp`) verifying every slot in `GpuCmdApi` is covered and non-NULL, and that invoking a stub terminates fatally with exit code 88.

## Verification (Stage 1)

- `cargo test --manifest-path ounce/Cargo.toml -p ounce-tests` — 74 passed, 0 failed (`nvn::gpu_cmd_api` PASS).
- `ounce build oot` — PASS (12.6 s; `ounce_renderer.so`, `ounce_renderer.so.symbols`, host C, full OoT link).
- `ounce test oot` — PASS:
  - `kokiri`: 10 compared, worst distance 2, worst 1/144 color cells, 0 bad, 0 flicker, 59.7 fps, 0 new warnings.
  - `kokiri_outdoor`: 10 compared, worst distance 6, worst 6/144 color cells, 0 bad, 0 flicker, 59.8 fps, 0 new warnings.
- `ounce test oot --name kokiri_menu` — PASS: 3 compared, worst distance 2, worst 0/144 color cells, 0 bad, 56.3 fps, 0 new warnings.

## Next

1. **Stage 2:** Eliminate `REC()`/`NOP_*` encoding/decoding, `gpu_scratch`/`gpu_flush`, and `nvn_list.c` control-memory sweeping — implement the `GpuCmdApi` entry points directly against Vulkan recording in `renderer/` and wire `runtime/nvn_native.c` straight to `rx_cmd()` in one pass, submitting in game order.
2. **Stage 3:** Land static image relocation + native host pointers from `agents/nintendo-switch2-aot-recompiler-fix` (zero `a64_cpu_ptr` / `hos_guest_range` checks), add slab isolation at `ubo_heap_block_alloc` (`0x8005e7c0`), return `vkMapMemory` directly for `0x24` `HOST_VISIBLE | HOST_COHERENT | HOST_CACHED` bidirectional pools (and ReBAR `0x22` pools where safe) with automatic dirty-page sync fallback, delete `claims`, and verify cutting leaves/grass works natively.
3. **Stage 4:** Consolidate all 19 `nvnTextureInitialize` sites, `agl::TextureDataMgr`, glyph/terrain uploads, and DTA render targets onto host-owned `VkImage`s.

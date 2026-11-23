# Implementation progress

## Current stage

**Stage 2 complete (single-pass direct Vulkan recording via `GpuCmdApi`) — moving to Stage 3 (structural Vulkan memory model, deleting `claims`).**

After auditing the OoT binary with `tools/re/re --game games/oot` and reviewing the UI prototype (`94045185`) alongside the `claims` regressions (e.g. uncuttable leaves/grass), the plan was realigned around the binary's actual narrow waist ([Architecture](architecture.md), [Migration and validation](migration.md)):

- **Keep the scene renderer, UI renderer, and recompiled original shaders.**
- **Static image relocation + native host pointers first:** relocate the static guest image into `@hos_image_mem` with zero runtime range validation (no `A64_MEM` guest window, no `a64_cpu_ptr()` checks — OS MMU faults on bad pointers) and decouple 39-bit NVN logical GPU addresses from native host CPU pointers.
- **One recording, submitted in game order:** remove `REC()`/`NOP_*` record-and-decode and `nvn_list.c` control-memory sweeping.
- **Structural Vulkan memory model:** return Vulkan `vkMapMemory` pointers directly from `nvnMemoryPoolMap`/`nvnBufferMap`, and replace `claims` at the allocation bottleneck (`ubo_heap_block_alloc` + 22 `nvnMemoryPoolInitialize` sites).
- **Fatal on every stub** during implementation.

## Completed

- **Binary audit (`tools/re/re --game games/oot`):** mapped all NVN command, memory, map, flush, invalidate, texture, render-target, and queue call sites; confirmed `gpu_pool_create` and `agl_memory_pool_create` store and use the return value of `nvnMemoryPoolMap()`.
- **Stage 1 complete:**
  - Retired the parallel UI double-recording seam (`oot_host_gfx.c`, `host_gfx.c`, `host_gfx_runtime.h`, `graphics_host_runtime.h`, `graphics_host_api.h`, `vk_host_gfx.cpp`, `host_gfx_ui_*` hooks in `runtime/nvn_native.c`, `pass_host_draw`, `pool_*_id_valid`, and the 3 old UI prototype tests/fixtures).
  - Defined the direct, typed Vulkan command-recording ABI in `renderer/api/gpu_cmd_api.h` (52 typed entry points, zero `NOP_*` opcodes, no version negotiation) and implemented `renderer/vk_cmd_api.cpp` with immediate fatal termination (`os_exit(88)`) on every stubbed entry point.
  - Wired `gpu_cmd_api()` loading and complete non-NULL table validation into `runtime/rx_backend.c` (`rx_cmd()` in `runtime/renderer.h`).
  - Added game-free unit test `nvn::gpu_cmd_api` (`ounce/tests/fixtures/gpu_cmd_api_test.cpp`) verifying every slot in `GpuCmdApi` is covered and non-NULL, and that invoking a stub terminates fatally with exit code 88.
- **Static image relocation + native host pointers complete:**
  - **Lifter & builder (`ounce/lift/`, `ounce/builder/`):** added `Op::ImgAddr(u64)` + constant folding, relocated `ADRP`/`ADR`/`LDR` literal/PLT/jump-table base addresses to `@hos_image_mem` (direct `getelementptr` / `ptrtoint`), switched general loads/stores to direct `inttoptr` with zero runtime pointer validation, generated `a64_data_slots.ll` for boot-time relocation of static data pointers, and excluded zero-padded `.text` boundary symbols (`_etext`) from `code_targets` so `__nnmusl_init_dso` module bounds compare consistently in `@hos_image_mem`.
  - **Runtime (`runtime/`):** deleted the 512 GiB `A64_MEM` guest window and replaced `os_guest_*` with independent aligned `os_cpu_mapping`s (`hos_mem.c`, `hos_main.c`, `hos_svc.c`, `hos_process.c`, `hos_thread.c`, `nn_libc.c`, `nn_fs.c`, `code_ptrs.c`); implemented a lock-free TLS-cached 39-bit NVN logical GPU ↔ native CPU address map in `runtime/nvn_native.c` and `runtime/nvdrv.c`.
  - **Renderer & host ABI (`renderer/`, `runtime/rx_backend.c`):** replaced `guest_base`/`guest_size`/`gpu_read`/`gpu_write`/`gpu_ptr`/`gpu_guest`/`gpu_pools`/`maps_generation`/`guest_alloc`/`watch_guest_writes` in `MkwVkHost` with `cpu_mapped`, `nvn_cpu_ptr`, `nvn_read`, `nvn_write`, `nvn_address_limit`; separated native CPU pointer reads (`sd.control`, deferred handle arrays `f.src`, BNTX probing `bntx_at`) from NVN GPU reads across `vk_shader.cpp`, `vk_draw.cpp`, `vk_compute.cpp`, `vk_claims.cpp`, `vk_assets.cpp`, `vk_query.cpp`, `vk_sync.cpp`.
  - **OoT patches & tests (`games/oot/patches/`, `ounce/tests/`):** relocated all static image reads (`IMG64`/`IMG32`/`hos_img_addr`) and translated CPU addresses to NVN GPU addresses where passed to `nvnCommandBufferClearBuffer` or keyed against `nvn_tex.gpu`.
- **Stage 2 complete (single-pass direct Vulkan recording via `GpuCmdApi`):**
  - **Eliminated record-and-decode (`REC()` / `RECN()` / `NOP_*` / `nvn_p_*` / `gpu_emit` / `gpu_scratch` / `gpu_flush`):** deleted all `NOP_*` opcodes and payload structs from `renderer/api/rx_nvn.h`, removed `gpu_emit` from `renderer/api/vk_list_api.h` and `runtime/rx_backend.c`, and replaced `state_emit`, `query_op`, `compute_state`/`dispatch`/`buffer_op`, and `pass_emit` switches with direct typed C++ entry points in `renderer/vk_{state,query,compute,draw,pass,lists}.cpp`.
  - **Direct `GpuCmdApi` implementation (`renderer/vk_cmd_api.cpp`):** implemented all 52 `GpuCmdApi` entry points directly against Vulkan recording on the calling thread for per-frame lists (`!l->packet`), with compact typed packet append + `cmd_replay_packet` strictly for pre-recorded load-time lists (`l->packet == true`).
  - **Direct host handle lifetimes (`runtime/nvn_handles.{h,c}`, replacing deleted `runtime/nvn_list.{h,c}`):** generation-tagged handle table mapping `NVNcommandHandle` directly to host `List*` with 64 KiB control-memory bucket index for immediate retirement in `AddControlMemory` and `FinalizeCommandHandle`, zero per-recording byte buffers (`nvn recordings: 0 MB`), and zero `COPY_MARK` mutations/sweeping of guest control memory.
  - **Rewired `runtime/nvn_native.c`:** every `nvnCommandBuffer*` proc calls `rx_cmd()->...` directly in one pass while preserving `hw_used` accounting.
  - **Tests (`ounce/tests/`):** updated `nvn::gpu_cmd_api` to test all 52 typed entry points, direct execution, and load-time packet replay; added `nvn::command_handles` (`nvn_handles_test.c`) testing handle lifetimes and control-memory retirement.

## Verification (Stage 2 — Single-Pass Direct Vulkan Recording)

- `cargo test --manifest-path ounce/Cargo.toml` — all workspace crates + 75/75 `ounce-tests` PASS.
- `ounce/target/release/ounce build oot` — PASS (clean renderer + runtime + game link).
- `ounce/target/release/ounce test oot` — PASS:
  - `kokiri`: 10 compared, worst distance 2, worst 0/144 color cells, 0 bad, 0 flicker, 59.5 fps, `nvn recordings 0 MB`, `37677 live / 262323 released` handles, `0` dropped unended, 0 new warnings.
  - `kokiri_outdoor`: 10 compared, worst distance 4, worst 4/144 color cells, 0 bad, 0 flicker, 59.5 fps, `rss_mb` 5686, 0 error-like warnings.
- `ounce/target/release/ounce test oot --name kokiri_menu` — PASS: 4 compared, worst distance 4, worst 3/144 color cells, 0 bad, 57.5 fps, `rss_mb` 5438 (vs golden 5819), 0 new warnings.

## Next

1. **Stage 3:** Replace `claims` with the structural Vulkan memory model — return `vkMapMemory` directly for `0x24` `HOST_VISIBLE | HOST_COHERENT | HOST_CACHED` bidirectional pools (and ReBAR `0x22` pools where safe) with automatic dirty-page tracking fallback, verify slab isolation, delete `vk_claims.cpp`, `nvn_claims.h`, `games/oot/patches/pools.c`, `cull_lists.c` grass-cut/reset NOPs, `depth_grid.c` camera-staging hacks, and redundant `gpu_readers.c` workarounds, and verify grass/leaf cutting works natively.
2. **Stage 4:** Consolidate all 19 `nvnTextureInitialize` sites, `agl::TextureDataMgr`, glyph/terrain uploads, and DTA render targets onto host-owned `VkImage`s.

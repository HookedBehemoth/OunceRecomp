# Implementation progress

## Current stage

**Stage 3 memory model landed (pool classes from flags + role, `claims` deleted, no dirty-page watch: CPU-written pools mapped through resizable BAR) — OoT green; open items below. Next: Stage 4.**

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

- **Stage 3 (structural memory model, `claims` deleted):**
  - **Classes fixed at creation** (`renderer/api/nvn_pool_role.h`, `renderer/vk_memory.cpp`): `nvnMemoryPoolInitialize` classifies each pool from its NVN flags and its maker's role (host-only, VRAM, uploaded `DEVICE_LOCAL`, host-cached, mapped); `nvnMemoryPoolMap` / `nvnBufferMap` return the pointer fixed then (`nvn_pool.cpu`). Mapped classes (host-cached; mapped = `DEVICE_LOCAL | HOST_VISIBLE | HOST_COHERENT`, resizable BAR, for the `0x22` heap pools and agl's pool allocators): the Vulkan mapping is the game's pointer, the NVN address is retargeted to it (`gpu_address_retarget`), the storage is discarded and sealed (`os_cpu_mapping_protect`, runtime/os) until finalize, which copies the bytes back. Uploaded pools (in-place files): copied at creation (zero pages skipped), then only at file reads into the storage (`nn_fs.c` → `nvn_pool_file_read`) and the game's `nvnMemoryPoolFlushMappedRange` / `nvnBufferFlushMappedRange`; the storage is read-only, any other CPU write fatal (naming the pool, thread, backtrace). **No watch:** no submission scans anything; `memory_prepare_submit` takes no lock unless a first copy or an upload is due. Resizable BAR is required (fatal at the first pool otherwise; `ounce probe` item `rebar`). Why `0x22` memory needs no tracking (the game's per-owner double-buffering, fenced a frame back) and the exceptions: [memory.md](memory.md#uniform-blocks-why-direct-mapped-0x22-memory-needs-no-tracking).
  - **Roles** at OoT's 22 and DKB's 14 `nvnMemoryPoolInitialize` sites (`games/*/patches/pools.c`, `assets.c`): outermost scope wins, the gsys heap's own scope always classifies from flags. No rule callbacks, census or write reports. Slab isolation verified unnecessary (the heap matches pools by exact flags). Found by the uploaded pools' read-only storage and given other roles: `memory_pool_allocator_heap_init` and `f_80f6a950` (`DYNAMIC`, classified as the heap), Vfx3's pool helper `f_812bc750` (`SHARED`).
  - **Fatal on stub:** unknown flags or no role, GPU use outside every pool or of a host-only pool, GPU write/invalidate of an uploaded pool, a CPU write into an uploaded pool's storage, no resizable BAR, pool made before the device. Exception kept: a buffer use of render-target storage (a virtual pool's range, Stage 4's images) is not served, logged and a strict event, as before.
  - **Lifetimes:** a region is held by every list that used it (`List::mem_refs`) and released once its pool is finalized, no list holds it, and the timeline value sent by then completed; wholly free arena blocks go back to Vulkan.
  - **Deleted:** `vk_claims.cpp`, `nvn_claims.h`, `poolcensus.c`, `debug.claimcheck/claimuse/poolcensus`, the claim scopes, rule tables, allocation table and write/flush hooks in OoT's and DKB's `pools.c`, `depth_grid.c`, `gpu_readers.c`, `vfx_particles.c`, and `cull_lists.c`'s GPU resets, gather/grass-cut `PATCH_NOP`s and `nvn_claim_read`s (it now only gives the game's own record resets Vulkan's `{x, 1, 1}` layout). The game's own readers, resets and setters run on shared memory.
  - **Tests:** `nvn::pool_classes` (every flags word × role against the decision table), `nvn::pool_runtime`, `renderer::memory_regions` (source-level), updated `nvn::null_pool` / `nvn::buffer_map`. `os::os_mem_watch` (the watch stays in runtime/os, unused by the renderer) forces its fallback through `os_mem_watch_test_fallback` instead of environment variables (`renderer::settings_one_reader`). The storage seal moved into runtime/os (`os_cpu_mapping_protect`; `runtime/pool_storage.c` deleted).

## Verification (Stage 2 — Single-Pass Direct Vulkan Recording)

- `cargo test --manifest-path ounce/Cargo.toml` — all workspace crates + 75/75 `ounce-tests` PASS.
- `ounce/target/release/ounce build oot` — PASS (clean renderer + runtime + game link).
- `ounce/target/release/ounce test oot` — PASS:
  - `kokiri`: 10 compared, worst distance 2, worst 0/144 color cells, 0 bad, 0 flicker, 59.5 fps, `nvn recordings 0 MB`, `37677 live / 262323 released` handles, `0` dropped unended, 0 new warnings.
  - `kokiri_outdoor`: 10 compared, worst distance 4, worst 4/144 color cells, 0 bad, 0 flicker, 59.5 fps, `rss_mb` 5686, 0 error-like warnings.
- `ounce/target/release/ounce test oot --name kokiri_menu` — PASS: 4 compared, worst distance 4, worst 3/144 color cells, 0 bad, 57.5 fps, `rss_mb` 5438 (vs golden 5819), 0 new warnings.

## Verification (Stage 3)

- `cargo test --manifest-path ounce/Cargo.toml` — all pass (including `settings_one_reader`, `os_mem_watch`, `pool_classes`).
- `ounce build oot`, `ounce build dkb` — PASS. (DKB's `tunnel` test crashed at boot in `nnMain` before any pool was made, before this stage; not rerun.)
- Before and after removing the watch (RX 6950 XT, RADV, Linux; tests at 60 fps cap):

| | dirty-page watch (before) | no watch (now) |
|---|---|---|
| `kokiri_menu` | FAIL (pictures drift), 49.3 fps (golden 56.4) | PASS ×2, 57.2 / 55.7 fps (the second while `cargo build` ran) |
| `kokiri` | PASS, 58.4 fps | PASS, 59.8 fps |
| `kokiri_outdoor` | PASS, 59.1 fps | 6 of 7 PASS, 59.0–59.8 fps |
| sync, sender thread | 1.56 ms a submission steady (kokiri; 1.41 outdoor), 5 `PAGEMAP_SCAN`s a submission, ~3 submissions a frame | 0.014 ms a submission averaged over the run (first copies at the load); none steady |
| `rss_mb` | 5290 kokiri, 4967 outdoor, 5149 menu | 5184 kokiri, 4924–5037 outdoor, 5155 menu |
| MB live by class (kokiri) | host-only 4012, VRAM 549, watched 716, host-cached 477 | host-only 4012, VRAM 549, uploaded 611, host-cached 489, mapped 93 (BAR, memory type 3: `DEVICE_LOCAL \| HOST_VISIBLE \| HOST_COHERENT`, 16 GB heap) |

- Where the scan's cost was (microbenchmark and per-cluster timing in the game): `PAGEMAP_SCAN` walks the page table of every watched page, written or not (~1 ns a page idle, several under the game's load: 0.66 ms a scan for 471 MB of in-place file data nobody wrote), and re-arming written pages costs TLB flushes across the game's threads (~0.6 ms a scan for ~200 pages of the `0x22` rings). Unwatched memory in a scan's range costs nothing.
- CPU reads of BAR memory run at ~24 MB/s (writes ~22 GB/s; host-cached memory ~40 GB/s both): the camera block's read-modify-write (memory.md, exception 1) costs about 0.45 ms of its writer per 11.4 KB. Not visible in the tests' fps (all at the cap); not profiled.
- The report written into a watched pool's region for render conditions (the stale page copy): gone with the watch; reports land in a mapped pool's only copy.

## Memory budget (memory.md#memory-budget)

- **Accounting:** the main memory line splits the anonymous pages into the guest's (resident by `mincore`: program, system,
  heap, address regions, VAMM; uploaded and host-only pool storage), ours and the rest, and says what the game is told.
- **What the game is told** (`mem.real_used`, default on): used = program + 16 MB + heap + pages mapped, in
  `QueryMemoryInfo` and svc `GetInfo` 7/22. Kokiri, 34 s, A/B: address regions resident 3,423 → 2,673 MB, RSS 5,250 →
  4,510 MB. The render-target pool's whole growth now comes on top of the console's total.
- **Picture** from the screen (headless: 1920 x 1080) instead of at least 3840 x 2160; **transient pool** backed in 128 MB
  blocks as targets land (1,374 MB → 384 MB in the smoke tests, 640 MB in a 280 s Market run).
- **Command buffers** grow to their thread's need and are trimmed after bursts (options_menu: 2,704 + 6,240 → 496 + 448;
  unaccounted VRAM 1,636 → 1,100 MB). **c1 constants** deduplicated (216-260 → 116-128 MB). **Terrain tile bytes** let go
  when their storage is reused or its pool finalized. **Texture eviction** against a per-process budget.
- Smoke tests (before → after, `rss_mb` / driver VRAM usage): kokiri_outdoor 5,156 / 9,044 → 4,350 / 7,565; kokiri_menu
  5,277 / 8,773 → 4,395 / 7,686; options_menu 5,409 / 9,486 → 4,487 / 7,740 (cpu_ms 8.94, gpu_ms 1.19 against the golden
  8.7 / 1.23). The goldens' `rss_mb` (5,4-5,8 GB) are now ~1 GB above the runs; not re-recorded.
- Open: the VA heap maps more than the console's budget allows (Market: 4.1 GB of pages against total − heap ≈ 2.8 GB, with
  either answer), so the game is told used > total there and its free size reads 0. The console's kernel would refuse the
  pages and the VA heap's alloc-failed callback would run; we never refuse. Not enforced: why our runtime maps more
  (resource loading on the "Resource Memory" thread, `f_8080d440`) is not known.

## Open (Stage 3)

- **`kokiri_outdoor` flake:** 1 of 7 clean runs failed on pictures (8 of 144 colour cells at present 1080, the threshold is 8; the passing runs' worst were 2–7), as one of four did with the watch (11–12 cells). It is not the watch. Unexplained; the spread of the passing runs' worst cells at presents 960–1320 suggests the scene still settling (the game's exposure, Navi) near the threshold, a hypothesis.
- **Uncached CPU reads of mapped `0x22` memory:** the camera block's copy of its previous copy, member copies (`ubo_block_member_copy`) and, per the census, ~33 KB a frame from other readers of the 16 MB ring's pool: per-site fixes (memory.md), unmeasured in a profile.
- **Perf debt:** flags-only heap classification puts the large GPU-hot `0x24` heap pools (culling object a ~93 MB, probe calc ~150 MB, job scratch ~16.5 MB) and Vfx3's pools in `HOST_CACHED` system memory; fine on the RX 6950 XT, unmeasured on NVIDIA. The per-class split (CPU-read header in `HOST_CACHED`, payload in `DEVICE_LOCAL`) is the follow-up.
- DKB not run (its uploaded pools may meet CPU writes the way OoT's three sites did); interactive checks (grass/leaf cutting, saves, scene transitions) and NVIDIA / Windows runs not done.

## Next

1. **Stage 3 follow-ups:** the open items above; verify grass/leaf cutting interactively.
2. **Stage 4:** Consolidate all 19 `nvnTextureInitialize` sites, `agl::TextureDataMgr`, glyph/terrain uploads, and DTA render targets onto host-owned `VkImage`s.

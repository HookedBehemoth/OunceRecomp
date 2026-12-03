# Which game patches go, and when

All 41 files in `games/oot/patches` (839 patches, 20,948 lines of C). Read at `19d256074`, 2026-12-03. Nothing was run
or built. "Our code" is libs; it runs with `hr.spine=1`, which is **off by default**.

**What goes.** The game's own recording of its picture, the patches that only serve it, and the mirror draw.
**What stays.** The NVN side (`runtime/nvn_*.c`, `renderer/`). Both paths use it. Texture loading, memory pools and
list names feed that side, so they stay too, even though they are game patches.

**Done since:** verdict A was deleted on 2026-12-03 (66 patches). The tables below are the count before that, at `19d256074`.
At `f835de465` libs also calls the passes' recorded jobs itself (`gsys_PassJobs.cpp`, reached from the hooks of 0x806688c0
and 0x8028a2a0). Rows about `job_sync.c`, `passes.c` and `pass-list.md` are as of that commit.

## Verdicts

| | Meaning | Patches | Lines (about) | Files with at least one row |
|---|---|---|---|---|
| A | Delete now | 66 | 1,120 | 3 whole, 2 in part |
| B | Delete once our code is on by default | 21 | 1,215 | 3 whole, 6 in part |
| C | Port a game function first | 44 | 1,105 | 3 whole, 4 in part |
| D | Keep | 253 | 6,220 | the rest |
| E | Goes with the mirror draw | 339 | 8,284 (+ about 5,100 outside, hr's own code not counted) | 1 whole, 1 in part |
| F | Development aid | 116 | 3,000 | 6 whole, 2 in part |
| | **Sum** | **839** | **20,948** | |

Whole-file line counts are exact. Files that are split are estimated. A file without patches counts by its lines.

## How a row was judged

- "With the spine on" was traced from the patched function: `spine()` at `frame_spine.c:630`, started at `:611`.
- "Lost" means: the patch sits inside a function that libs replaces, so it does not run. Source:
  `tools/re/lost_patches.py list` (its run of 2026-12-03 lists 55 patches "inside") and `s_replaced` / `s_called_by_hand`
  (`frame_spine.c:550` and `:583`).
- **unproven** = the name exists in libs, or the call graph says so, but the path was not traced to the end.
- **churn** = test texture and render-target churn before deleting: turn the camera, walk in Hyrule Field.

## A: delete now

With the switch off, each patch runs the game's own instruction or nothing. All switches are off by default and are named
in no test or tool, only in docs. They are the four A/B switches from before the shared memory model, plus two old ones.

| File, group | What it does | Game function | Patches | Lines | Kind | Spine off / on | Proof |
|---|---|---|---|---|---|---|---|
| `depth_grid.c`, all | Old way to copy the occlusion grid's camera on the GPU | 0x80c5a8c0, 0x80365b70, 0x80365f00, 0x8067d944, 0x80364738 | 5 | 248 | workaround, unused | game's code / same; the last two are lost with the spine | `debug.depthgridgpu` off: `guest_orig`, size stays 0x390, the game's call is made |
| `gpu_readers.c`, all | Old way to clear and read light sums | 0x80357060, 0x80354060, five rows in the exposure passes | 7 | 391 | same | game's code / same; the rows are lost, libs calls `gpu_sum_reset` and `exposure_record_reset`, which do nothing | `debug.gpureaders` off |
| `vfx_particles.c`, all | Old way to write GPU particles | 0x812f0eb0 to 0x812f1030 (5), 0x812efbd8, 0x80664620, 0x81277450 | 8 | 161 | same | game's code / same. 0x812efbd8 repeats the game's memset | `debug.vfxgpu` off; 0x81277450 only notes the pool |
| `cull_lists.c`, 39 of 41 | Old way to reset cull lists | rows 0x82c1d7f8.., 0x82c1dcc8.., 0x805871e0, 0x80587230, 0x805875e0, 0x80291310, 0x802917c0 | 39 | 300 of 450 | same | game's value, store or call / same | `debug.cullgpureset` off. **Delete each `PATCH_NOP` together with its row**: the row makes the store the NOP removed |
| `oot_probes.c`, occlusion rows | Stops the game's occlusion queries | 0x811cce68 and five more | 6 | 16 | diagnosis | returns the game's flag / same | `occlusion_off` off |
| `oot_probes.c`, `fix_res` | Marks a wrong 3D scale dirty | 0x831f3200 | 1 | 8 | diagnosis | returns at once / same | `fix_res` off |

Delete with them: the six settings in `renderer/api/settings.h`, their lines in `patch_log.c`, the engine calls
`foliage_lists_reset`, `gpu_sum_reset`, `exposure_record_reset` and `depth_grid_camera_copy` in `engine_CallList.h`,
`frame_spine.c` and libs. Today libs makes these calls, and they do nothing. The `scene_native` part of 0x80670308 is also off, but its row does other work (see C).

## B: delete once our code is on by default

"On by default" must also mean that the game's version can no longer be picked. `hr.spine_check` runs the game's version
on purpose, so it has to go first, or some rows must stay for it.

| File, group | What it does | Game function | Patches | Lines | Kind | Spine on: what happens | libs does it by |
|---|---|---|---|---|---|---|---|
| `rt_slots.c`, all | Gives each transient render target the same memory each frame | 0x8005fb74, 0x80061814, 0x80264128, 0x802640a0 | 4 | 1,038 | workaround, churn, setting | Its rows are lost. `target_patch` is not called by the allocator hooks (`frame_spine_draw.c:922`, `:931`) | `agl_DynamicTexturePlaces.cpp`, from the hooks of `dta_alloc` and `dta_free`; shadow sizes: `gsys_LocalShadowMap.cpp`, from `:877`. **churn**; already agreed |
| `mesh_system.c`, all | Binds four buffers for each job's mesh draws | 0x80101ec0, 0x800855a8 | 2 | 84 | workaround | 0x800855a8 is lost. 0x80101ec0 still runs, only to count | `BindInheritedStorages`, `gsys_RenderJob.cpp:1204`, from `eng_jobs.c`'s hook of 0x80084de0. Already agreed |
| `depth_copy.c`, all | Puts barriers around two depth copies | 0x80289cc0, 0x806675d8 | 2 | 59 | workaround | second lost; first lost on the path from `pass_scene_pipeline`; other callers **unproven** | `CopyTexture(.., kDrawnThenRead)` in `gsys_FogPrepass.cpp`, from the hook of 0x80660320; `gsys_SceneDepth.cpp:147`, from 0x80666d20 |
| `list_kinds.c`, 5 of 17 | Names jobs, layer and compute lists | 0x80085334, 0x8006d250, 0x80665578, 0x8007b0c0, 0x8007b9f8 | 5 | 5 | workaround | first three lost; last two lost when libs runs the layer job (`spine_layer_job`), other callers **unproven** | `BeginCommands`, `agl_LayerList.cpp:78..84` |
| `eng_jobs.c`, 0x80085334 | Keeps the job's view | `render_job_record` | 1 | 2 | hook | lost | `name_job_list`, `frame_spine.c:534` |
| `graphics.c`, 3 of 5 | Shadow size, bloom and depth of field settings | 0x80669460, 0x8027e6dc, 0x8027f578 | 3 | 6 | player setting | lost | `sun_shadow_sizes_follow`, `is_bloom_wanted`, `is_depth_of_field_wanted`. The settings stay |
| `oot_probes.c`, 0x802a4824 | Shape of the save picture | `draw_viewport_scissor` | 1 | 5 | player setting | lost | `adjust_viewport`. The function it calls stays |
| `frame_counters.c`, 0x800675f8 | Whole steps of a water timer | `pass_mip_chain_compute` | 1 | 1 | timing | lost (it is reached only from replaced code) | `whole_frames`, `gsys_WaterSim.cpp:115` |
| `pools.c`, 0x8005f724 (two rows) | Names the pool a texture allocator makes | `dta_alloc` | 2 | 2 | NVN side | lost | `dta_pool_record_create` is the game's, with its own role patch (0x80c49380) |

## C: port a game function first

| File, group | What it does | Function to port, instructions | Patches | Lines | Kind | Spine on | On a list? |
|---|---|---|---|---|---|---|---|
| `job_sync.c`, all | Moves waits, barriers and dispatches out of a job into the list that calls it | the callbacks 0x82c02f20, 0x82c03170, 0x831fa4a0, 0x8067c110 (no size listed). `job_occlusion_grid_dispatch` 0x8067c310 (147) is in libs | 7 | 219 | workaround | 0x80668c80 is **lost**: libs' `CallJobs` calls `job_sync_place` (`job_work_place`) itself. The callback rows still run: the callbacks are game code (pointer calls **unproven**). A job's grid dispatch comes from 0x8067c110, so through the patched 0x8067c310 | callbacks: no |
| `passes.c`, all | A job whose target formats are unknown is drawn inline for one frame | nothing to port in the game; the need is the renderer's. With libs, the formats could be given up front | 2 | 138 | workaround | both rows are **lost**: libs calls `passes_inline_note` (`inline_pass_note`) itself. `passes_recorder` still runs first in `eng_jobs.c` | – |
| `mesh_binds.c`, all | Binds two buffers for three mesh drawers | 0x801a43e0, 0x801a46a0, 0x801a6720 (no size listed) | 3 | 62 | workaround | runs (not in the lost list; pointer calls **unproven**) | **no** |
| `cull_lists.c`, 2 of 41 | Puts the GPU cull records in Vulkan's layout | `cull_gpu_lists_reset` 0x80361c80 (1,241; `remaining.md` chunk C7), `actor_records_read_b` 0x82c1d4c8 | 2 | 150 | workaround | runs (game code before the hand-over) | first yes; second not checked |
| `ndsr.c`, 5 of 8 | Picks the upscaler; allows a 3D size above the output | 0x80271448, 0x83518ad8, 0x8027176c (`pass_smaa_output` 0x802715b0, 294), 0x80674f60, 0x831f3fec | 5 | 60 | player setting | runs: libs calls the game's draw as a virtual function (`gsys_Layer3DEffects.cpp:512`) | settings package (resolution); 294 in `pass-list.md` |
| `oot_probes.c`: 3D scale (4), refresh row (1), output size (6), target pool (4) | 3D and output resolution; room for larger targets | 0x80825bcc, 0x80826420, 0x831f3efc, 0x831f3f08, 0x80670308, 0x81222ee4, 0x810a7b8c, 0x80ea2ffc.., 0x836cea54.. | 15 | 150 | player setting | runs | settings package; pool rows also in the GPU memory inventory. Function sizes: not listed. **churn** (they were made to stop re-made targets) |
| `oot_probes.c`: widescreen sizes (7) and camera shape (1) | Window shape for the picture and the 3D; main camera's shape | 0x806705f8, 0x80ea2f94, 0x80ea2fa4, 0x8114c604, 0x81222ee4 (second row), 0x832139f8, 0x83213a04, 0x804e5334 | 8 | 225 | player setting | runs | settings package (camera) |
| `graphics.c`, 2 of 5 | Sun shadow size table; field of view | 0x80ea2508 (54, "stays: setup only"), 0x804e52f8 | 2 | 100 | player setting | runs | settings package |

For the settings rows, "port" may mean: libs reads the setting itself. The patch can also stay. It runs in game code
that is not a drawing pass.

## D: keep

| File | What it does | Patches | Lines | With the spine on |
|---|---|---|---|---|
| `frame_spine.c`, `frame_spine_draw.c`, their headers | Our hooks. Rows go one by one as their callers become libs | 136 (the 137th is F) | 2,970 | they are the switch |
| `eng_jobs.c`, 0x80084de0 | Hook of the job recorder | 1 | 88 | runs libs' recorder (`spine_render_job`) |
| `pools.c`, 50 of 52 | Says what each memory pool is for | 50 | 132 | runs. NVN side; GPU memory inventory |
| `assets.c`, `texdata.c`, `tex_dedup.c`, `tex_cpu.c`, `sky_lut.c` | Give textures to the renderer from the prepared store. Without them texels are black | 25 | 988 | run. **churn** if touched |
| `list_kinds.c`, 12 of 17 | Names load, immediate, gate and head lists | 12 | 40 | run (game code) |
| `ndsr.c`, 3 of 8 | Leaves out two network files; logs the third | 3 | 66 | run |
| `nn_zstd.c`, `movie.c`, `mouse_native.c`, `option_rows.c`, `prompts.c` | Fast unpacking, movies, mouse, Options rows, button icons | 8 | 1,014 | run |
| `frame_rate.c`, `frame_sleep.c`, `frame_counters.c` (1 of 2) | Frame rate and waits | 7 | 350 | run |
| `oot_probes.c`, 9 of 54 | Frame time, movie count, text speed (4), HUD (3), movie area (1), player update for the benchmark (1) | 9 | 340 | run |
| `hooks.c`, `patch_log.c`, `hr_host.c` (loader) | Runtime hook points, log lines, loads our module | 2 | 239 | run. `hr_host.c`'s `hr.host` and `hr.compare` parts are E |

`passes_recorder` and the list names serve the NVN side, not the game's recorder. Their reason stays with libs.

## E: goes with the mirror draw

`hr.mirror` and `hr.mirror_draw` are off by default. With `hr.mirror` off every row returns at once (`level()`,
`model_mirror.c:232`). No row returns a value or stands in for an instruction; they only read. When it is on it also swaps
the models' function tables.
With the spine on, 27 of its 339 rows are inside replaced functions, 2 more can run only from them, and 11 are shared.
So **mirror draw plus spine is already broken by design**: libs' jobs give it nothing.

| What | Lines | Note |
|---|---|---|
| `model_mirror.c` (339 patches) | 8,284 | whole |
| `hrhost/mirror_draw.cpp`, `.h`, `engine_blocks.h`, `cmp_check.cpp`, `zoo_placed.cpp` | 4,122 | whole |
| `hrhost/hr_host.cpp` | about 350 of 400 | the module's table stays: the spine uses it |
| `hr_host.c` | about 60 of 129 | `hr.host`, `hr.compare` |
| `renderer/vk_fence.cpp`, `.h` and its sink | about 550 | `hr.compare` feeds the game's targets to hr. **Only if nobody else compares with it** |
| `hos_code_ptr_as_guest` (`code_ptrs.c`, `hos.h`) | 15 | its one user is `model_mirror.c` |
| `zoo/captured.cpp`, `.h` in hrhost's build | 365 | the zoo uses it too: keep there |
| hr's own drawing (`hr/renderer.cpp`, `mirror.*`, `compare.*`, ...) | not split | the zoo uses most of it; the spine links hr as well |

The spine's count of calls back into the game (`hr_host_frame` → `spine_frame`) runs only with `hr.host=1`
(`hr_host.c:122`). Move it before the E parts go.

## F: development aids

| File | What it does | Patches | Lines | Verdict and reason |
|---|---|---|---|---|
| `diag_trace.c` | Logs entries of chosen game functions (`debug.trace`, `modelwalk`, `cullplanes`) | 49 | 1,563 | **Drop** with the mirror: its large parts feed mirror questions. Three rows are lost with the spine on. Off by default |
| `state_snap.c` | Copies memory at a function, to test ports offline (`HOOKSHOT_SNAP`) | 44 | 539 | **Drop** when no more ports need it. No new port tests are wanted. Four rows a target, off by default |
| `spine_check.c` | Compares NVN calls of the game and libs | 0 | 457 | **Keep** until the game's versions go, then drop. It blocks B |
| `determinism.c` | Fixed random numbers and two start aids (`debug.seed`, `start_tunic`, `start_noheat`) | 6 | 189 | **Keep**: frozen-scene comparison needs a fixed start. Off by default |
| `diag_env.c` | Logs exposure inputs; read-back check (`debug.envlog`, `debug.capture`) | 2 | 76 | **Drop**: both are for finished questions |
| `diag_nodata.c` | Logs textures with no data (`debug.nodata`) | 0 | 111 | **Drop**, unless textures still go missing |
| `oot_probes.c`, ring rows | Warns when two threads write one ring | 14 | 67 | **Keep, or drop by choice**. Always on. It checks our threads, not drawing |
| `frame_spine.c`, 0x80083960 | Logs whether another scheduler runs | 1 | 5 | **Drop**: it is "never called" in both scenes (`frame-spine.md`) |
| `runtime/texwatch.c` (no patch) | Finds CPU writes to textures | – | 695 | **Keep**: `tex_cpu.c` and `sky_lut.c` depend on finding these |

## Order of deleting, and what blocks each step

1. **A.** Nothing blocks it. Build, then run Hyrule Field and the Deku Tree with the spine off and on. Delete NOP and row in one commit.
2. **F, the drops** (`diag_env`, `diag_nodata`, 0x80083960). Nothing blocks them.
3. **Turn our code on by default.** See below.
4. **Remove `hr.spine_check` and the off mode.** Blocked by 3 and by a wait to see no need to go back.
5. **B**: `rt_slots.c` first (largest; **churn** test), then `mesh_system.c`, `depth_copy.c`, then single rows. Blocked by 4.
6. **E**: the mirror, then `diag_trace.c` and `state_snap.c`. Blocked by one rule: mirror draw goes when all passes run
   translated. It does not wait for B. The module must first be split so the spine does not need hr's drawing.
7. **C**: the callbacks of `job_sync.c`, the mesh drawers, the cull records, the settings package. `passes.c` needs only
   that libs tells the renderer the formats.

## What must be true before our code is on by default

1. **It must ship.** `hookshot_hrhost.so` is built only with `-Dzoo=true` (`hrhost/meson.build`) and looked up in the
   checkout's `build/zoo`. `ounce` does not build it. No Windows build was found. If it is missing, the log says
   `frame spine: off` and the game's code runs, so the default would change **without an error**.
2. **Stand-ins must not be reachable.** About 190 engine functions end the process when the frame reaches them.
   Two scenes reach none. Other scenes are not shown.
3. **The game functions called by address are counted.** 134 `GUEST_FN` declarations (7 of them are hooked as well) and
   58 through pointers. The last count is 214 direct calls a frame in the Deku Tree, 356 in Hyrule Field (and 594 / 758
   virtual). They need not be 0; each must be safe to call.
4. **Open rows of `pass-list.md`.** All 258 rows were rechecked at `f835de465`. One draws and is open: `pass_smaa_output`
   0x802715b0 (294). One is open but draws nothing: `f_834bf510`. 32 stay the game's (set-up, before the hand-over point).
   One has nothing to translate. The other 223 are in libs; some are marked untested or were only run with forced settings.
   My earlier count (112 rows without a mark) was of the page before that.
5. **Some rows are marked untested or not run** in both scenes; about half of those are debug passes or effects. Not seen in any scene:
   snapshot actors, the bilateral grid, the G-buffer path. The last commit (`19d256074`) has the effects' draws, all **untested**.
6. **Known difference without an explanation:** `BindTexture` of textures 0x10 and 0x11 in a few jobs of some runs. libs
   against libs shows it too, so it may be the check. Inherited blocks of the cube's jobs are not proven on the console.
7. **Churn equal or better** with libs' allocator: turn the camera, walk in Hyrule Field. The log line `rt slots: libs, ...` has the numbers.
8. **Speed, longer play and menus.** No figures were found in the pages read.

## What reading cannot prove

- That a row is never reached through a pointer. `lost_patches.py list` misses such calls; `count` sees only what a run reaches.
- That deleting A rows changes nothing in the lifted code around them. They sit in hot game code, so a build and a run are needed.
- That the settings (bloom, shadow size, field of view) look right with the spine on. The call is there; the picture was not compared.
- Whether the churn is equal, and whether `rt_slots.c` still changes anything with the spine off only in rare scenes.
- What hr's drawing code the zoo alone needs. It is therefore not in the E line count.
- Sizes of functions marked "not listed".
- Whether the six-thread timing hides an order problem (`job_sync.c` in particular).

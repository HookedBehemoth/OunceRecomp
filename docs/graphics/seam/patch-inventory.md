# Which game patches go, and when

The files in `games/oot/patches`, judged by whether they can go now that libs draws the frame. "Our code" is libs; it always
runs. Read at `19d256074` (2026-12-03) and rechecked against the patches at the trim; nothing was run or built.

**What stays.** The NVN side (`runtime/nvn_*.c`, `renderer/`). Texture loading, memory pools and list names feed that side, so
they stay too, even though they are game patches.

**Done.** The patches that only served the game's own frame, the mirror draw, the off switch and the check are deleted
(`depth_grid.c`, `gpu_readers.c`, `vfx_particles.c` in `2227a9b0f`; `rt_slots.c`, `mesh_system.c` in `481b1b00f`; `passes.c`
in `78ff74865`; `model_mirror.c` in `0936493a3`; the switch in `2d21f622b`; `spine_check.c` in `939e4533e`). Of the old verdicts, A and E are gone and B is left
with the rows below.

## How a row is judged

- "Lost" means: the patch sits inside a function that libs replaces, so it does not run. `tools/re/lost_patches.py list`
  finds them; it misses calls through pointers.
- **unproven** = the name exists in libs, or the call graph says so, but the path was not traced to the end.

## Left of B: delete once their other callers are proven

| File, rows | What it does | Game function | libs does it by |
|---|---|---|---|
| `depth_copy.c`, both | Puts barriers around two depth copies | 0x80289cc0, 0x806675d8 | `CopyTexture(.., kDrawnThenRead)` in `gsys_FogPrepass.cpp`, the barriers in `gsys_SceneDepth.cpp`. The second row is lost; the first is lost on the path from `pass_scene_pipeline`, other callers **unproven** |
| `list_kinds.c`, 0x8007b0c0 and 0x8007b9f8 | Names two layer lists | `layer_list_record_b`, `layer_list_begin_unused` | Lost when libs runs the layer job; other callers **unproven** |
| `eng_jobs.c`, 0x80085334 | Keeps the job's view | `render_job_record` | Lost: libs records the jobs (`spine_render_job`) |

## C: port a game function first

| File, rows | What it does | Function to port | Note |
|---|---|---|---|
| `job_sync.c`, all | Moves waits, barriers and dispatches out of a job into the list that calls it | the culling pre-draws 0x82c02f20 and 0x82c03170, the water wait in 0x831fa4a0, `job_occlusion_grid_dispatch` 0x8067c310 (147, reached from the item callback 0x8067c110) | The callbacks are game code. libs' own jobs keep their work in libs (`agl_JobWork.h`); a job the game records and libs calls, or the other way round, loses its kept work |
| `mesh_binds.c`, all | Binds two buffers for three mesh drawers | 0x801a43e0, 0x801a46a0, 0x801a6720 | Runs (not lost; pointer calls **unproven**) |
| `cull_lists.c`, both | Puts the GPU cull records in Vulkan's layout | `cull_gpu_lists_reset` 0x80361c80 (1,241), `actor_records_read_b` 0x82c1d4c8 | Runs: game code before the hand-over ([remaining](remaining.md)) |
| `ndsr.c`, 5 of 8 | Picks the upscaler; allows a 3D size above the output | 0x80271448, 0x83518ad8, 0x8027176c, 0x80674f60, 0x831f3fec | Settings package (resolution) |
| `oot_probes.c`: 3D scale, refresh row, output size, target pool | 3D and output resolution; room for larger targets | 0x80825bcc, 0x80826420, 0x831f3efc, 0x831f3f08, 0x80670308, 0x81222ee4, 0x810a7b8c, 0x80ea2ffc.., 0x836cea54.. | Settings package. They were made to stop re-made targets: test the churn (turn the camera, walk in Hyrule Field) before removing |
| `oot_probes.c`: widescreen sizes and camera shape | Window shape for the picture and the 3D; the main camera's shape | 0x806705f8, 0x80ea2f94, 0x80ea2fa4, 0x8114c604, 0x81222ee4 (second row), 0x832139f8, 0x83213a04, 0x804e5334 | Settings package (camera) |
| `graphics.c` | Field of view | 0x804e52f8 (in `camera_view_loop`) | Settings package |

For the settings rows, "port" may mean: libs reads the setting itself. The patch can also stay: it runs in game code that is
not a drawing pass.

## D: keep

| File | What it does |
|---|---|
| `frame_spine*.c`, `frame_submit.c`, `terrain_spine.c`, `ui_spine.c`, `eng_jobs.c` (0x80084de0) | Our hooks ([hooks](hooks.md)). Rows go one by one as their callers become libs |
| `pools.c` | Says what each memory pool is for (NVN side; [GPU memory](gpu-memory.md)) |
| `assets.c`, `texdata.c`, `tex_dedup.c`, `tex_cpu.c`, `sky_lut.c` | Give textures to the renderer from the prepared store. Without them texels are black. Test the churn if touched |
| `list_kinds.c`, the other rows | Names load, immediate, gate and head lists |
| `ndsr.c`, 3 of 8 | Leaves out two network files; logs the third |
| `nn_zstd.c`, `movie.c`, `mouse_native.c`, `option_rows.c`, `prompts.c` | Fast unpacking, movies, mouse, Options rows, button icons |
| `frame_rate.c`, `frame_sleep.c`, `frame_counters.c` | Frame rate and waits |
| `oot_probes.c`, the rest | Frame time, movie count, text speed, HUD, movie area, player update for the benchmark |
| `hooks.c`, `patch_log.c`, `hr_host.c` | Runtime hook points, log lines, loads our module |

`passes_recorder` (`eng_jobs.c`) and the list names serve the NVN side, not the game's recorder.

## F: development aids

| File | What it does | Verdict and reason |
|---|---|---|
| `diag_trace.c` | Logs entries of chosen game functions (`debug.trace`, `modelwalk`, `cullplanes`) | **Drop**: its large parts fed mirror questions. Off by default |
| `state_snap.c` | Copies memory at a function, to test ports offline (`debug.snap`) | **Drop** when no more ports need it. Off by default |
| `determinism.c` | Fixed random numbers and two start aids (`debug.seed`, `start_tunic`, `start_noheat`) | **Keep**: a frozen-scene comparison needs a fixed start |
| `diag_env.c` | Logs exposure inputs; read-back check (`debug.envlog`, `debug.capture`) | **Drop**: both are for finished questions |
| `diag_nodata.c` | Logs textures with no data (`debug.nodata`) | **Drop**, unless textures still go missing |
| `oot_probes.c`, ring rows | Warns when two threads write one ring | **Keep, or drop by choice**. Always on. It checks our threads, not drawing |
| `frame_spine.c`, 0x80083960 | Logs whether `job_scheduler_virtual` runs | **Drop** once it is proven never called ([frame-spine](frame-spine.md): never called in two scenes) |
| `runtime/texwatch.c` (no patch) | Finds CPU writes to textures | **Keep**: `tex_cpu.c` and `sky_lut.c` depend on finding these |

`renderer/vk_fence.*` stays for `hr.compare`, which hashes targets for the frozen-scene comparison; its sink
(`gpu_compare_sink`) has no caller now.

## What reading cannot prove

- That a row is never reached through a pointer. `lost_patches.py list` misses such calls; `count` sees only what a run reaches.
- That the settings (field of view, resolution) look right with libs drawing. The call is there; the picture was not compared.
- Whether the six-thread timing hides an order problem (`job_sync.c` in particular).

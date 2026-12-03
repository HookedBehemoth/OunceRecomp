# The frame spine: where translated code takes over

**Never call a virtual function of a game object the C++ way.** Its table holds game code, which takes other arguments:
the call corrupts memory. Use `engine::GetVirtual` and a call from `libs/include/engine/engine_CallList.h`. libs code that
also runs on our own objects asks `engine::IsEngineObject` first (`UniformBlock::AskAlignment` is an example).

Only NVN stays ours. From the hand-over to the draw threads down to the NVN calls, the engine's code is translated.
This page says where that starts, what crosses it, and how translated code calls NVN.

Marks: **read** = read in the code at the address given. **guess** = not checked.

## The hand-over point

Draw work is handed over through arrays and shared counters. Any of the six threads takes the next item.

| What | Where | Mark |
|---|---|---|
| Threads | the main thread and five ModuleSystem workers, in stage C of `module_calc` | from [frame-loop](../../direct/frame-loop.md) |
| Code | `job_scheduler` 0x8007fe60; `job_scheduler_virtual` 0x80083960 and `job_scheduler_sibling` 0x80083580 are copies | read: they call the same recorders |
| Render jobs | node bits 9 (sort) and 0xa (record): `render_job_record` at 0x80081548 | read: the bit tests, 0x800809c4 and 0x800809cc |
| Layers | node bit 0xf, tested at 0x800809d8. A thread adds 1 to graph +0x4e0 and takes that entry of the array graph +0x500 (count +0x4f8), 0x800817bc..0x800817d4 | read |
| What an entry runs | kind w[+0x10]: 0 `layer_list_record_post`, 1 `layer_gpu_cull_graphics`, 3 `layer_list_begin_unused` (0x800817f0..0x80081844) | read |
| Order | calc jobs, join, render jobs, join, layers, join | from frame-loop |

**The hand-over point is the node's bits 9 and 0xa for the render jobs, and bit 0xf for the layers.** Both run on all
six threads. The layers' array is filled at bit 1 of the same node, by `layer_jobs_build` 0x80072960 (read).

## The list call

`layer_list_record_post` records a list. It then adds the list to the display's array +0x830 (count +0x828, limit
+0x82c), only when the layer's h[+0x88] bit 10 is set (read, 0x8006d9d4..0x8006d9f8).
The main thread calls the lists later, in the draw phase: `layer_lists_call_caller` 0x807ccda0 sorts them by w[+0x68] and
`layer_lists_call` 0x807cd380 calls them (the call chain: read; the sort: its key load 0x807cce10 read, its order a guess).

## What crosses

| Object | Reached from | Mark |
|---|---|---|
| Layer job entry: kind +0x10, layer +0x18, display +0x20, flags +0x2c | graph +0x500 | read; the names are guesses |
| Layer: steps (0x820 each) at +0xb8, count +0xb0; scene L +0x888; view byte +0x8e8 | the entry | read |
| Step context: step index, draw context | built on the thread's stack | read |
| Scene L, its views (0x5548 each) at +0x138, count +0x130 | layer +0x888 | read, in `layer_step_kind0` |
| Render job entry and the queue list | L+0x3c08 | read |
| Draw context; its NVN command buffer at +0xd8 | a per-thread free list | read for +0xd8; the list is a guess |

## What changes after the hand-over

| Object | Who changes it | Mark |
|---|---|---|
| View h[+0x54dc] bit 3, +0x520, +0x528 | steps 0 and 9 | read (earlier audit; 0x520 and 0x528 read again) |
| Camera block's current copy | `ubo_view_camera_write`, step 1 | earlier audit |
| Layer job counter, list array, list flags +0x58 | the recording threads | read for the first two; the flag's writer is a guess |
| Render jobs' queues and lists | bits 9 and 0xa, before the layers start | read for the order |
| Models, instances, skeletons | game logic of the next frame may start before the lists are submitted | guess: stage A of the next frame runs on (frame-loop, step 5); which objects it touches is not known |
| GPU-visible buffers | filled with CPU copies that flip each frame | guess |
| Stores in steps 2, 4, 5 and 7 | | not audited |

## How translated code calls NVN and the game

- A `PATCH_FUNC` in `games/oot/patches/frame_spine.c` runs the translated function in place of the game's, on the game's
  own objects and threads. Addresses are the same on both sides, so nothing is copied. The setting is `hr.spine`.
- **NVN:** `libs/include/nvn/nvn_ProcList.h`, one line per entry. Each entry fills a register block and calls the
  renderer's function. No game code is in between.
- **The game:** `libs/include/engine/engine_CallList.h` is the list of what still runs in the game: functions, virtual
  functions, the operating system's calls and addresses in the image. A new function needs its line there and a `GUEST_FN`
  (virtual: `GUEST_FN_PTR` and a wrapper) in `frame_spine.c`. The functions also go into the `guest(...)` of each
  `PATCH_FUNC` that can reach them.
- **Virtual functions of game objects:** their tables hold the game's code, which C++ must not call directly. Use
  `engine::GetVirtual` and a call from the list. `UniformBlock::AskAlignment` is an example.
- **Start check:** when g_84ca2dd8 is not 0, the game writes NVN command memory itself. The log then has an error and the
  game's functions are used.

Translated: `layer_lists_call`, `layer_list_record_post` (with its inlined list begin and end), `layer_item_step`,
`layer_3d_draw_method`, `layer_step_kind0`, `layer_step_kind1` (`ubo_view_camera_write` with it),
`layer_decals_static_shadow` and `pass_opaque_xlu` (step 4) (the drawing functions they call run in the game).

Left out or still in the game:

- A skipped view's copy of its last picture (f_8006ff50) and the debug views (f_800700a0, f_806dc370) run in the game.
- The engine asks some virtual functions and drops the answer (step skipped, step name). The translation leaves these
  out in `layer_item_step`.
- Layer jobs: kind 0 is `Layer::Record`, kind 1 `Layer::RecordProfiledSteps` (`layer_gpu_cull_graphics`), kind 2
  `LayerDisplay::RecordBeginEnd` (f_80083580 with `pass_ui_layer_clear`). Kind 3 is
  `Layer::RecordSkippedSteps` (f_8007b520, whose label `layer_list_begin_unused` is wrong: it records the camera step).
  The game's bit 0xd runs a third list of these jobs, about 5 a frame: `f_80083580` is patched for it.

## The drawing helpers

`libs/src/agl/agl_DrawRecord.cpp` (`agl::record`), patched in `games/oot/patches/frame_spine_draw.c`.

| Game function | libs |
|---|---|
| f_802a2bf0, `draw_state_blend` | `Initialize`, `Apply` of a `DrawState` |
| `shader_program_bind`, f_80654cc0 | `BindProgram`, `ResolveProgram` |
| `shader_program_texture_bind` | `BindTexture` |
| `ubo_object_bind_uniform` (location by pointer), `ubo_object_bind` (location by value) | `BindBlock` |
| `draw_viewport_scissor` | `SetViewport` |
| `draw_target_push`, `draw_target_end` | `PushTarget`, `PopTarget` |
| `agl_index_mesh_draw` | `DrawIndices` |
| `agl_vertex_array_buffers_bind`, f_809f1180 | `BindVertexBuffers`, `BindVertexStates` |
| f_809ebc00 | `Barrier` |

- Still in the game: making or resolving a program (f_80654d70), registering a texture sampler again (f_802a6d70).
- The wide-screen save picture (`oot_probes.c`): `SetViewport` asks the game's executable (`adjust_viewport`), as its own At row does not run.
- NVN calls with floats have their own list, `NVN_FLOAT_PROC_LIST`.
- The game's flag at command buffer +0x10 is not written: the renderer does not read it (`renderer/api/rx_nvn.h`).

## The threads' common entry: bits 9, 0xa and 0xf of a node

`job_scheduler` 0x8007fe60 gets a node and reads its word w[node+0x10] into w23 (0x80080868). It tests the bits one
after another. Bits 9, 0xa and 0xf follow each other directly (0x800809c4, 0x800809cc, 0x800809d8; read).

| Bit | What | In libs |
|---|---|---|
| 9 | Sorts each pipeline's job pointers, the highest cost first | `SortRenderJobs` |
| 0xa | Takes render jobs (L+0x3c84) until none is left | `RecordRenderJobs` |
| 0xf | Takes layers from two lists until both are empty | `LayerJobs::Run` |

- **The cut:** the patch at 0x80080868 takes the three bits out of w23. The patch at 0x800809d4 calls
  `gsys::RecordFrame` with them. The game does the rest of the node, before and after.
- **What crosses:** the three bits, kept in a thread-local between the two patches. Everything else is reached from two
  globals: 0x84ea2780 (the pipelines) and 0x84ea2de0 (its +0xd0: the layer lists).
- **Bit 31 stands in** for the bits taken out: the game skips a node whose word is empty. Nothing tests bit 31 (read).
- Joins between the phases are the node graph's: the game does them.
- Bits 0xb to 0xe come after 0xf in the game's order and stay the game's.

`job_scheduler_sibling` 0x80083580 is a layer job's own run. `job_scheduler` has a copy of it inlined (0x800817e8).
`job_scheduler_virtual` 0x80083960 is a node's own run. `job_scheduler` has a copy of that inlined too (0x80080850).

The game sorts the pointers but takes jobs from the entries' own array (0x80081428, 0x80081524), so the sort does not set the order (read).

### Which schedulers run

Seen in both scenes (the Deku Tree and Hyrule Field, hr.spine on, from the log's first use on each thread):

| Function | Runs? | On which threads |
|---|---|---|
| `job_scheduler` 0x8007fe60 | yes | all six: the main thread and ModuleSystemWorker1 to 5 |
| `job_scheduler_sibling` 0x80083580 | yes, as a layer job's own run. With hr.spine on, libs does all of it, and a patch does the same for the game's third list | all six, in both scenes |
| `job_scheduler_virtual` 0x80083960 | never called; its inlined copy in `job_scheduler` does run | – |

Over a run, a thread gets nearly every bit of 0x3ffff (bits 0 to 17). Bits 9, 0xa and 0xf came up on all six threads.

### The patches on this code

| Patch | What happens to it |
|---|---|
| `eng_jobs.c` 0x80084de0, 0x80085334 | unchanged: `render_job_record` is called through it |
| `job_sync.c` (waits and barriers inside jobs) | unchanged |
| `model_mirror.c` 0x80082d28 (the main view's block, bit 0xb) | unchanged |

`layer_ahead.c` is removed: it ran the 3D layer while the jobs still read the main view (`pass_snapshot` swaps the view's
+0x540); see [render jobs](../../direct/jobs.md#the-layers-wait-for-the-jobs).

### Calls back into the game

`hrhost/spine_calls.cpp` counts them over presents 600 to 800 and logs them once a run (`frame spine: call back: ...`).
The codes of the virtual calls are host addresses: the game's program has the symbols, less `hos_image_mem` of the log's
`boot: image` line. The work left (functions and virtual functions a frame, Deku
Tree / Hyrule Field):

- 2026-12-03, `4eab36fe`: 346 / 399
- 2026-12-03, layer jobs of kind 1, 2 and 3, small virtual functions: 200 / 228
- 2026-12-03, the call of the layers' lists, steps 5, 7 and 9: 237 / 267. The number goes up because three large calls were
  opened: the passes inside them now count one by one
- 2026-12-03, render_job_record in libs, views and targets begun in libs: 180 functions / 210 (virtual ones 634 / 904 more:
  render_job_record was one call a job and its own calls were not counted; now its delegates and shape draws are)
- 2026-12-03, package 14 (anti-aliasing, tone mapping, window copy): 206 / 248 functions, 564 / 724 virtual ones (together with
  the items' own draws; 191 / 221 and 636 / 906 without them: those draws make more direct calls and fewer virtual ones)
- 2026-12-03, five functions of package 11 (half color, the reduced layers, the anti-aliasing color, the small compute pass, the
  texture copy): 142 / 171 functions, 565 / 726 virtual ones (with the samplers and programs of eff5bb36; 204 / 247 without)
- 2026-12-03, `f_802a7380` and the sun shadow pass: 140 / 172 functions, 565 / 730 virtual ones
- 2026-12-03, `cull_gpu_dispatch`, `pass_volume_mask`, `pass_stars` and `pass_copy_color_buffer`: 140 / 172 functions, 565 / 729
  virtual ones (the four were entered by the game, and what they call now counts one by one)
- 2026-12-03, phases 0, 8, 9 and 0x10 of `pass_scene_pipeline`: 159 / 188 functions, 565 / 728 virtual ones. The number goes
  up (139 / 168 before) because one large call was opened: the passes inside it now count one by one
- 2026-12-03, the last phase (0xc) of `pass_scene_pipeline`: 182 / 212 functions, 565 / 737 virtual ones. Up from 159 / 188,
  for the same reason
- 2026-12-03, `pass_snapshot` and `pass_snapshot_models`: 183 / 213 functions, 565 / 736 virtual ones. `pass_snapshot` is gone
  (-1); the merged skin shading calls `pass_key_draw` (+2)
- 2026-12-03, `pass_dof`, radial and motion blur: 188 / 218 functions, 565 / 737 virtual ones. Runs after two merges (wet mask,
  depth grid constants); `pass_dof` itself adds 2 calls of `dof_mesh_draw`
- 2026-12-03, the bloom: 186 / 216 functions, 565 / 737 virtual ones
- 2026-12-03, the lens flares and the bloom's on/off check: 182 / 214 functions, 565 / 736 virtual ones. Merges of other parts are
  in it too
- 2026-12-03, the rest of the depth of field: 186 / 218 functions, 574 / 744 virtual ones. Merges of other parts are in it
  too
- 2026-12-03, the main screen and the debug passes: 192 / 219 functions, 592 / 755 virtual ones. Merges of other parts are in
  it too
- 2026-12-03, the depth probes: 190 / 221 functions, 592 / 755 virtual ones. The merged light clusters are in it too
- 2026-12-03, the effects on the water surface and in the fluid: 193 / 226 functions, 593 / 755 virtual ones. Merges of other
  parts are in it too
- 2026-12-03, the scene's and the water's effect draws: 195 / 230 functions, 594 / 757 virtual ones. Merges of other parts
  are in it too
- 2026-12-03, the reduced prepass of the fog effects: 194 / 229 functions, 594 / 757 virtual ones. Merges of other parts are
  in it too
- 2026-12-03, the effects before the water and the effects' compute step: 2437 / 654 functions, 594 / 758 virtual ones. Merges
  of other parts are in it too: 2208 of the Deku Tree's are the bake lights' callbacks
- 2026-12-03, the water simulation: 216 / 367 functions, 594 / 756 virtual ones. Merges of other parts are in it
- 2026-12-03, the water volumes: 214 / 356 functions, 594 / 758 virtual ones

Of the functions that ran alone (list below): `layer_jobs_build`, `layer_jobs_collect`, `layer_suspend_apply`,
`layer_display_update` and the `pass_key_*` functions run before the hand-over point and stay the game's.
`layer_lists_caller`, `pass_final_blit` and `pass_draw_main_screen` come after it and are libs' now.

Run of 2026-12-03: functions of pass-list.md entered with none of our code on the stack, a frame, Deku Tree / Hyrule Field
(presents 600 to 800; 214 of the 258 functions were watched; the others have a patch at their entry already, or are
branch targets). 148 of them ran in at least one scene; only these 17 also ran alone:

- Record and present the picture: `pass_draw_main_screen`, `layer_lists_caller` and `pass_final_blit` (1 / 1 each).
- Prepare the layers' jobs: `layer_jobs_build`, `layer_jobs_collect`, `layer_suspend_apply`, `layer_display_update`,
  `pass_key_target_channels`, `pass_key_zprepass` (1 / 1 each), `pass_key_depth_shadow_cascade` (0 / 3).
- Shared helpers also called from elsewhere: `vfx_system_last_group` (65 / 60), `vfx_group_has_emitters` (26 / 26),
  `0x80021a10` (9 / 204), `0x80037f60` (0 / 21), `0x8007dcb0` (1 / 13), `0x802a6d70` (1 / 1),
  `system_texture_table_write` (0.7 / 0.7).

Not seen: who the caller was. A function that our code called through the game counts as inside.

The count sees only calls that start in translated code. What the game's scheduler runs on its own is not in it.

| Call | a frame |
|---|---|
| `render_job_record` (through the job patch) | 77 / 101 |
| `sampler_desc_register` and `sampler_desc_release`, each (the sampler update itself is libs') | 28 / 34 |
| the listener's draw, f_80076cd0 | 10 / 10 |
| `layer_step_event`: f_8006ec60 | 5 / 5 |
| layer draws, the display's begin and end items among them | 8 / 8 |
| `pass_job_caller` | 5 / 5 |
| `draw_viewport` | 4 / 4 |
| `render_buffer_begin`, f_8025dae0 | 3 / 3.75 |
| the others, each 0.5 to 4 times | |
| **all the game's functions and virtual functions** | **200 / 228** |
| operating system (lock, yield, worker index) and the renderer's notes | 319 / 373 |

Step 4 calls `pass_gbuffer_begin` and `pass_opaque` once a frame, but
not `gbuffer_textures_set` or the other G-buffer passes: its G-buffer path (`DrawGBuffer`) does not run in these scenes.

### Comparing a pass over two frames

For a pass that cannot run twice in a frame, `spine_alternate_begin` (`spine_check.h`, on with `hr.spine_check=1`) runs the
game's version in one frame and libs' in the next. Compared: the names and order of the command buffer and state calls, and
their small numbers. Not compared: addresses, handles, the contents of uniform blocks and push constants.

### Uniform writes after the hand-over: who does each

Each must run exactly once: by us or by the game, never both and never neither. Column "Who" is with hr.spine on.

| Write | Where | Who | Once? |
|---|---|---|---|
| Camera block m3 (clock phases) and m15 | `job_scheduler` 0x80082c60, bit 0xb | the game | yes: one thread claims it per view; libs does not touch bit 0xb. libs' `WriteViewClocks` must not be called as well |
| The last step of bit 0xb, `f_8007b2d0` | 0x80082c58 | the game | yes, same claim |
| The rest of the camera blocks, `ubo_view_camera_write` 0x806dc520 | step 1; its only caller is `layer_step_kind1` | libs (`WriteCameras`) | yes: the game's caller is replaced |
| Environment block, `ubo_env_block_write` 0x808a3050 | the first bind of a frame, in 14 functions | libs (`RmViewRecord::WriteEnvBlock`): called by libs' own bind, and by a patch for the game's callers | once a frame for each block: the first bind claims it, for libs and the game alike |
| `ubo_ring_16mb` 0x802a8fc0 | each use gets its own piece of the ring (48 functions) | the game | not once a frame: once per use. A pass goes over to us together with its ring writes |
| `ubo_view_pool_write` 0x80354ac0, `ubo_view_small_block_write` 0x80075d40 | calc part | the game | yes: not replaced |

**Stand-ins end the process.** hr answers about 190 of libs' engine functions with nothing or with a note
because its own drawing does not need them. Each now starts with `HR_STAND_IN()`
(`hr/stand_in.h`). When the calling thread is inside the translated frame, it logs `frame spine: ERROR: translated code
called hr's stand-in ...` and aborts. hr's own threads are not affected. The translated frame reaches none of them today.
A translated bind of the environment block needs the real function, or a call into the game.

Model draws: `gsys_RenderJob.h` (libs) is the render job and the pass drawn at once. `games/oot/patches/eng_jobs.c` (the
job) and `frame_spine.c` (the pass) run it.
- The material bind is `gsys_MaterialBind.h`; the game's own callers of `draw_material_bind` get it too.
- Patches inside a replaced function do not run; the log names each at start (`s_replaced` in `frame_spine.c`: add a line for a newly replaced function). The job's list kind (`list_kinds.c`), its view record (`eng_jobs.c`) and
  `mesh_system.c`'s binds (libs' own) are done by hand; the model mirror's (`mirror_rjr_*`, `mirror_bias_load`) are not: with
  `hr.spine` they get nothing from jobs.
- The effects' draws (`gsys::VfxManager::DrawEngineMethod`, `vfx_DrawWalk.h`, `vfx_DrawEngine.cpp`) are libs' down to the
  renderers. The model mirror's four rows there (`mirror_vfx_state`, `mirror_vfx_dispatch`, `mirror_vfx_method`,
  `mirror_vfx_dispatch_exit`) are not called for them: only the mirror's capture for hr reads them, and with `hr.spine`
  that capture already has no jobs. The draws do not need them.

### Patches inside replaced functions

Found by `tools/re/lost_patches.py` over the patch addresses, the function ranges and the call graph, and by counting each patch's runs with
`hr.spine` on and off (Hyrule Field, Deku Tree). Only these matter to the game; each is done by hand unless noted.

| Patch | Inside | What it does | By hand |
|---|---|---|---|
| `list_kinds.c` 0x80085334, 0x8006d250, 0x80665578 | job, layer and compute lists | tells the renderer the list's kind | `name_job_list`, `name_layer_list`, `name_compute_list` |
| `eng_jobs.c` 0x80085334 | `render_job_record` | the job's view | `name_job_list` |
| `mesh_system.c` 0x800855a8 | `render_job_record` | binds for mesh shapes | libs' `BindInheritedStorages` |
| `cull_lists.c` 0x80291310, 0x802917c0 | `pass_vegetation_compute` | clears the culling lists (only with `debug.cullgpureset`) | `foliage_lists_reset` |
| `gpu_readers.c`, 5 places | exposure passes, light visibility | clears sums on the GPU (only with `debug.gpureaders`) | `gpu_sum_reset`, `exposure_record_reset` |
| `depth_grid.c` 0x8067d944 | `pass_occlusion_grid_gather` | copies the camera (only with `debug.depthgridgpu`) | `depth_grid_camera_copy` |
| `depth_grid.c` 0x80364738 | `cull_gpu_dispatch` | skips an invalidate (only with `debug.depthgridgpu`) | no: libs still makes the call, as the game does without the switch |
| `depth_copy.c` 0x806675d8 | `pass_soft_edge_depth` | barriers around a depth copy | in `gsys_SceneDepth.cpp` |
| `rt_slots.c`, 6 places | `dta_alloc`, `dta_free`, `pass_local_shadow_depth` | places textures, sizes shadow maps | libs' own (`agl_DynamicTexturePlaces.h`; the sizes: `gsys_LocalShadowMap.cpp`), the patch acts only with `hr.spine` off |
| `pools.c` 0x8005f724 | `dta_alloc` | the pool's role | `dta_pool_record_create` is the game's, with its own role patch |
| `graphics.c` 0x80669460, 0x8027e6dc, 0x8027f578 | sun shadow, bloom, depth of field | user settings | `sun_shadow_sizes_follow`, `is_bloom_wanted`, `is_depth_of_field_wanted` |
| `oot_probes.c` 0x802a4824 | `draw_viewport_scissor` | the save picture's shape | `adjust_viewport` |

The other lost patches (`model_mirror.c`, `diag_trace.c`) only record.

## Comparing the NVN calls: hr.spine_check

`--set hr.spine=1 --set hr.spine_check=1`: every render job and inline pass runs twice, first as the game's function, then
as libs'. Both lists of NVN calls are written down and compared. Only the game's reach the GPU, so the picture is the
game's. The log has a line every 1000 runs (`spine check: ...`) and the first differing call with its shape.
How to check another function: `games/oot/patches/spine_check.h`.

- Not compared: where command memory is, time stamps' addresses, state objects' addresses (their contents are).
- `BindTexture` of the pass's textures 0x10 and 0x11 differs in a few jobs of some runs: the texture's number changes while
  the job is recorded twice. libs compared with itself showed it too.
- `job_sync.c` keeps 8 waits a job: recording a job more than twice lets some through as calls.

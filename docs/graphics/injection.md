# Renderer injection: where our renderer enters the game

The rewrite replaces the game's renderer, so the cut moves up from the NVN proc table
([architecture.md](architecture.md)) into the game's own render code. This page gives the seams the game's code
offers, what each seam costs, the GPU results the game's logic reads back, and a recommended design with its stages.

Everything here is static reverse engineering of `games/oot`. Marks: **C** = read in the code at the address given;
**C-run** = measured in an earlier run and cited, not re-read; **I** = inferred; **U** = unknown. Function names are
labels from `games/oot/labels.txt`; `f_<addr>` has no label. The working notes are in
`work/handover/re-injection.md`.

## Summary

- **The seam.** All 3D recording enters through eight functions: the seven step functions of the 3D layer's draw
  method, and `render_job_record`. Replacing them removes every 3D pass and draw the game records, and leaves the UI
  layers, the gate primary and the present on the old path.
- **The data.** At that seam the game has already culled, sorted and written its uniform blocks. Read its job lists
  and its block bytes instead of recomputing them. This removes the two error classes the verifier shows today (wrong
  uniform words, a wrong draw set) for model draws.
- **The constraints.** The game's code reads 17 kinds of GPU result on the CPU. Two feed game logic for certain (the
  foliage gather lists and the save picture). Seven more have a consumer that is not traced yet.
- **The recommendation.** Use design A, the pass pipeline cut, entered through an observer stage (design D): hook the
  eight functions without replacing them, render the same frame beside the game's, and let the pass verifier compare
  the two inside one run. Cut over one stage at a time. See [Recommendation](#recommendation).

## The frame: where the game records the 3D scene

### Frame order and threads

| Phase | Thread | Function | Mark |
|---|---|---|---|
| Calc stage A: actors, physics | BaseProcExecutor0-5 | `module_calc` 0x80706be0 runs the job graph once per stage (`job_graph_run_and_join` at 0x80706cd0, 0x80706ff0, 0x80707008) | C for the calls; C-run for which run is which stage ([frame-loop](../direct/frame-loop.md)) |
| Calc stage B | | | C-run |
| Calc stage C: the graphics node | main, ModuleSystemWorker1-5 | `job_scheduler` 0x8007fe60 | C |
| Wait for the present, acquire | main | `frame_wait_present_acquire` 0x81207a50 | C-run |
| Draw: the gate primary | main | `frame_proc_draw` 0x802eb020 → `frame_gate_primary` 0x802eb390 → `frame_draw_tv` 0x8066fc80 | C |
| Frame end: starts the next frame's logic | main | `frame_end_wait_and_gate` 0x8042cd20 | C-run |
| Submit and present | Presentation Thread | `frame_present_submit` 0x805902c0 | C-run |

`job_scheduler` runs a graphics node by the bits of its type word. R is the scene list `[g_84ea2780]` (the slot
`g_84ca9cc0` holds that variable's address): R+0x30 is the count, R+0x38 the scenes L. All C:

| Bit | Work | Site |
|---|---|---|
| 0 | GPU timing: `f_8007a490`, `f_8007d0d0`, `f_8007a8f0` | 0x80082770..0x800827c4 |
| 1, 2 | `f_80672260`, `f_80072960`; `f_80764040`, `f_80763da0` | 0x80080980, 0x80082808 |
| 3 | `job_calc_runner` 0x800998a0: the depth grid, the CPU cull, the block writes | 0x80081254 |
| 5 | `f_800738e0` | 0x80081060 |
| 6 | `f_8007e200`: the projection shadow items, block flushes | 0x80081654 |
| 8 | `job_phase_per_list` 0x800766e0 for each L | 0x80081384 |
| 9 | sorts each L's pointer array +0x3c30 (count +0x3c28) by the entries' +0x20 | 0x80081fd8 |
| 10 | the render-job loop: `render_job_record` 0x80084de0 | 0x80081518 |
| 0xb | per view: `f_8007b2d0` | 0x80082c58 |
| 0xc | `dynres_update` 0x8007c120 for each L | 0x800816a4 |
| 0xd, 0xe | `job_scheduler_sibling`; `f_80272be0` | 0x800812c0, 0x8008287c |
| 0xf | the layer phase: one job per layer | 0x800809d8 |

The phases run in the order calc (bits 3 to 9), render jobs (bit 10), then layers (bit 0xf), each joined before the
next (C-run, [frame-loop](../direct/frame-loop.md) "Inside stage C"). The patch `games/oot/patches/layer_ahead.c`
changes that order: it starts the 3D layer during the job phase. Remove it before you rely on the order.

### The three roots of 3D recording

1. **The 3D layer's draw method.** The layer phase takes a job J per layer from the graph object: J+0x10 is the kind,
   J+0x18 the layer, J+0x20 the display's renderer (0x800817d0..0x8008183c). Kind 0 runs `layer_list_record_post`
   0x8006cd60, kind 1 `layer_gpu_cull_graphics` 0x8007d2e0, kind 3 `layer_list_begin_unused`, and kind 2 records the
   display's own list. The first three call `layer_item_step` 0x8006e160 for each render step 0 to 9.
   `layer_item_step` calls the draw methods registered for the step: a method M has a delegate at M+0x38
   (0x8006e320..0x8006e430).

   The 3D layer's constructor `layer_3d_ctor` 0x80f8ef70 installs one draw method whose target is
   `layer_3d_draw_method` 0x83613900 (0x80f8efb8). The layer holds the scene L at +0x888 and its view index at +0x8e8.
   The method dispatches on the step (C):

   | Step | Function | Records |
   |---|---|---|
   | 0 | `layer_step_kind0` 0x8006fe10 | |
   | 1 | `layer_step_kind1` 0x806dc280 | nothing itself: `ubo_view_camera_write`, a readback (`f_806dc370`); its listeners (`[L+0x178]` vfunc +0x48) and hook +0x88 are not read |
   | 2 | `layer_decals_static_shadow` 0x8006f9c0 | the worker list: GPU cull, foliage compute, sky LUT, env cube |
   | 4 | `pass_opaque_xlu` 0x80a47660 | the main 3D list (`pass_scene_pipeline` 0x80660320) |
   | 5 | `layer_scene_layers` 0x80070350 | water, translucent, indirect |
   | 7 | `layer_post_effects` 0x8027e840 | DOF, bloom, the tonemap |
   | 9 | `layer_step_kind9` 0x802702e0 | `pass_aa` 0x80270b10, key 0x20, the copy `f_8027aa60` |

   The method's body is inlined in `layer_item_step` (0x8006e35c..) and in the delegate's invoke
   `layer_3d_delegate_invoke` 0x8006f8b0. So each of the seven functions has exactly three callers, and no other code
   calls them (C: `re callers`). Hook the seven, not the method.
2. **`render_job_record` 0x80084de0.** It has two callers, `job_scheduler` +0x16e8 and `job_scheduler_virtual` +0x7ac
   (C). It records one chunk of one pass's sorted items for one view
   ([jobs](../direct/jobs.md), `work/assets/native/engine-jobs.md`). `games/oot/patches/eng_jobs.c` already replaces it
   with a `PATCH_FUNC`.
3. **The calc side** (bits 0 to 9, 0xb, 0xc). It records nothing into the 3D lists. It culls, writes the uniform
   blocks, builds the per-instance shape lists (`shape_list_build_instance` 0x806002e0, from `cull_cpu_shapes`) and
   runs the CPU readers.

The pipeline's hook listeners (`pass_scene_pipeline_entry`, the vegetation, depth copy, VRS and colour copy listeners)
are raised from inside the seven step functions, so they need no hook of their own. Hook +0x48 and hook +0x40 are
raised from the calc side (`f_807ce270` 0x807ce4a4, 0x807ce4dc) and do no pass recording (I for +0x40: 7 NVN calls a
frame, C-run).

### The smallest replacement set

Replace these eight functions to remove all of the game's 3D pass and draw recording: `layer_step_kind0`,
`layer_step_kind1`, `layer_decals_static_shadow`, `pass_opaque_xlu`, `layer_scene_layers`, `layer_post_effects`,
`layer_step_kind9` and `render_job_record`. Each takes (L, step context, view index), so a menu's 3D view or a second
scene reaches the same hooks with another L or view (C for the arguments; which views exist in menus is U).

Three things outside the eight still record for the 3D scene, all U for when they run:

- `job_gpu_sync` 0x8007de00, called from the render-job loop (0x800815d8) and `layer_list_record_post` (0x8006dc18).
- `pass_pause_texture` 0x8006ec60, the pause background, called from `layer_list_record_post` +0x670.
- `shape_list_build_instance`, which records the precompiled per-instance lists in the calc job. Nothing calls those
  lists once the render jobs are gone (I).

### What the UI needs when it stays on the old path

The UI is other layers' draw methods on the same `layer_item_step` path (`ui_layer_draw` 0x81557ca0,
`pass_ui_layer_b` 0x802650f0). It keeps working when you replace only the eight (C for the structure). It needs:

- **The NVN path alive** for its lists, the display's own list (kind 2: `pass_ui_layer_clear`), the gate primary and
  the present.
- **Our final image in the display's buffer.** The gate primary calls the layer lists sorted by slot+0x68
  (`layer_lists_call_caller` 0x807ccda0); the key is `[layer+0x94]` × 0x102 + 0xffff + step (0x8008181c). The 3D
  layer's last step writes the anti-aliased image (#649 in the captures), the UI lists draw over the same image, and
  `pass_final_blit` 0x80285b00 copies it to the window (C-run: [pass-manifest](pass-manifest.md) rows 65 and 66,
  [post-chain](post-chain.md)). The holder is display 0's render buffer `[[renderer+0x18]]+0x18`, renderer =
  `[[g_84ca6bc0]]` (`pass_draw_main_screen`, 0x802ab880; I that it is the same image).
- **Its textures**, from the game's texture manager.
- **Scene images it samples:** the pause background (`pass_pause_texture`), capture panes (`ui_capture_draw`
  0x8154ee50) and the save picture (`texdata_serialize_jpg` 0x80bd1d00).

### State the pass functions advance

The step functions are not pure recorders. They also advance CPU state that later frames read. A replacement must
own each item:

| State | Where | Mark |
|---|---|---|
| The camera block's bytes, the previous-frame copy | `ubo_view_camera_write` 0x806dc520, from `layer_step_kind1` (0x806dc310) | C |
| The environment blocks' bytes | `ubo_env_block_write` 0x808a3050, on the first bind in a frame ([blocks-environment](blocks-environment.md)) | C |
| The 30 system texture slots per view | `system_texture_table_write` 0x80667d20 | C |
| The water sim's timer and reset bits | `water_surface_sim_gate` 0x80067160 ([water](water.md) "The gate") | C |
| The fluid's pending bit (+8 bit 3) | `fluid_sim_gate` 0x831f44f0 | C |
| The sky's bake request (bit 16) | `sky_bake_on_demand_gate` 0x80291850 | C |
| The env cube's face cursor (+0x1b8 = +0x1b9) | `pass_env_cube_capture` 0x80288d10 | C |
| The view flag +0x54dc bit 3 | `layer_step_kind9` (0x80270578) | C |
| A map hook with HyruleField_Adult and KakarikoVillage branches | `map_frame_hook` 0x8048d2f0 ([frame-passes](frame-passes.md) M2) | C, effect U |
| The vfx draw lists | `vfx_draw_list_build` 0x8027ce80, from `draw_method_dispatch` | C |
| Every other store in the pass functions | | U: audit each step's subtree before you cut it |

### One point to read from

- **Inside stage C, where the game's own readers run.** The calc phase finishes the culling results, the instance
  matrices and the model blocks. The render-job phase and the layer phase only read them. A reader at the entry of a
  step function, or in place of `render_job_record`, reads at the same place in the task graph as the game's reader,
  so it has the same guarantees (C by construction). This is the read point to use.
- **The main thread in `frame_proc_draw`, before `layer_lists_call` 0x807cd380.** Stage C is joined and the frame-end
  stage has not started (C-run). It is the single point where the frame's task graph is quiet. The loader and
  placement threads still run (`actor_preactor_job` 0x80b1a950, the "PreActorModelCompose" queues, SceneLowPriority),
  and what locks they share with stage C is U.

Do not read after `frame_end_wait_and_gate`: the next frame's logic and calc jobs are then writing (the material
parameter writer `ubo_param_dirty_write` is seen writing during the GPU's frame, C-run
[pool-claims](../direct/pool-claims.md)).

## Scene data: what the renderer reads from the live game

Read the row's holder at the read point above unless the row says otherwise. "Calc" means a stage C calc job,
"actor" a BaseProc executor in stage A, "pass" a step function. A thread given for a writer that is reached only
through a vtable entry is I. The last column names the page with the layout.

| Data | Holder | Written by, when | Mark | Layout |
|---|---|---|---|---|
| Scenes and views | R = `[g_84ea2780]`: scenes `[R+0x38]`, count R+0x30. Views L+0x138, stride 0x5548, count L+0x130 | scene set-up | C (0x80081374, 0x80270300) | |
| Per-pass draw lists | L+0x3c18: entries of 0x28 bytes {job, queue, pass key, start, count}, count L+0x3c28. Queue+0x20 the sorted items, +0x2c their count; an item's +0x10 is the drawable | the appender is U; final when the render-job phase starts (the game reads them there) | C for the reads (0x800813fc..0x80081528) | `work/assets/native/engine-jobs.md` |
| Models | chains `[L+0x3290]`, count L+0x3298 (the previous frame's: `job_list_reset` copies +0x3288); node +0 model, +0x10 next. Population groups `[L+0x3258]` | `cull_group_node_add` 0x80ddc350 from the model components; thread U | C (`diag_trace.c` `diag_walk_frame`) | [shadows](shadows.md) |
| A model's shapes, items, materials | `[model+0x100]` (0x70 a shape), `[model+0x158]` items, `[model+0x38]` materials, name `[[model+0x78]+8]+0x14` | load | C | [shadows](shadows.md) "The per-cascade CPU cull" |
| Matrices and the skeleton | the matrix buffer `[[model+0xf8]+0x20]`: 0x40-byte column matrices | `model_world_matrix_set` 0x802ce300 (actor); the pose writer is U | C for the holder | [shadows](shadows.md), [blocks-camera](blocks-camera.md) |
| Instances | X = `[model+0x48]`: `[X+0x10]` + 8i, h`[X+0x22]`; world 3×4 at I+0x30 | `model_component_models_build` 0x82e78ec0 (actor), `actor_preactor_render_update` 0x83b0a9e0 (placement thread), rebuilt by `cull_cpu_shapes` (0x8009c78c, calc) | C | [shadows](shadows.md) "Instanced models", [pre-actor](pre-actor.md) |
| Shape, material and skeleton blocks | the block objects the per-instance shape list binds; the item's fields that hold them are U | `cull_cpu_shapes` (calc): `ubo_material_copy_write` 0x8009b7b0, `shape_list_build_instance` | C for the writers | `work/assets/native/engine-materials.md` |
| Animated material parameters | the material object M = `[[entry]+0x88]`; its dirty table | `ubo_param_dirty_write` 0x814f2c80 (calc); `model_component_calc` 0x82dfa8a0 sets the wind ratio (actor) | C for the writers, U for the table | [blocks-camera](blocks-camera.md) |
| Program choice | the shader selector: `g3d_shader_selector_update_variation` 0x80442f00 | caller and stage U | C | [program-selection](program-selection.md) |
| Camera | the 0x480-byte view records at `[pipe+0x18]`: matrices, planes, near, far, fovy | U for the main view's writer; a cull camera is set by `view_camera_set` 0x8035a410 from `f_807ce270` (0x807ce5b0, calc). The main camera object is `f_8035a0f0([g_84c9e888], "Main")` ([fluid](fluid.md)) | C for the holder | [blocks-camera](blocks-camera.md) |
| Environment | the procedural struct at item+0x20 of `[scene+0x990]` (0x8d0 an item); scene = `[[[g_84c9e740]]+0x1e8]` | `scene_env_procedural_update` 0x80494700 ← `scene_env_state` 0x80494360, the hook +0x48 listener (C-run) ← `f_807ce270` (0x807ce4a4) ← `job_calc_runner` (0x8009a708) (calc) | C for the calls | [blocks-environment](blocks-environment.md) |
| Palette, time, weather | the world manager `[[g_84c9e898]]`; env `[g_84c9e870]` | `scene_env_wm_update`, `scene_env_wm_apply`; stage U | C for the holders | [palette-chain](palette-chain.md) |
| Wind | W = `[[[g_84c9e898]]+0x578]`; scene+0xdec..+0xdf8, +0xeb8 | `f_803e9130` ← `f_803ec480`; stage U | C | [blocks-environment](blocks-environment.md) |
| Player | G = `[[g_84c9e740]]`: +0x29c..+0x2ac | `f_832c4c40`, the player's calc (actor; a vtable entry, 0x84bc1db8) | C | [blocks-environment](blocks-environment.md) |
| Lights | the light objects of the env block's members; the list at +0xab0 (count +0xaa8, mutex +0xa68) of `render_light_visibility_readback`'s object; bake lights `[[G+0x1e8]+0xc70]` | the CPU writers are U | C for the list | [lights](lights.md) |
| Sun shadow | V = `[L+0x3270]`; F = `[V+0xd60]` + c·0x15d0; the cascade records | `sun_shadow_split_update` 0x80492370 (calc) | C | [shadows](shadows.md) |
| Projection shadows | `[L+0x19c0]` + i·0x5d8, count L+0x19b8 | `proj_shadow_items_update` from `f_8007e200` (calc, bit 6) | C | [shadows](shadows.md) |
| Particles | the vfx manager `[g_84ca2bc8]`: the Vfx3 system at +0x1030 ([fog](fog.md)); CPU emitters' arrays; GPU emitters' records in Vfx3's pool | `vfx_calc_job` 0x8007f340 per eset, from a scheduler node (0x8008044c); the draw list at draw time (pass) | C for the calls; I that the node's object is that manager. The GPU records are GPU state | [vfx](vfx.md), [vfx-sim](vfx-sim.md) |
| Terrain | the tera manager `[g_84c9f1e8]`, config `[g_84e5e258]` | `tera_scene_view_setup` 0x80a39c40; `tera_ground_select` 0x807f75e0 at draw (a vtable entry) | C for the holders, U for the stage | [terrain](terrain.md) |
| Foliage | the culling objects a and b; mgr `[[g_84e42540]+0x120]`; UboCtx | `vegetation_ctx_update` 0x80587c80 ← `cull_frame_begin` 0x805879e0. The placement lists are GPU state | C | [foliage](foliage.md) |
| Water surface sim | `[scene+0xc58]` | `water_surface_sim_update` 0x8048d9a0 (calc); the images are GPU state | C | [water](water.md) |
| Fluid | `[scene+0xb68]` | `fluid_update`; the grids are GPU state | C | [fluid](fluid.md) |
| Volume fog | the fog object's clock, wind and frame | `volume_fog_update` 0x80491580 (calc); the history volumes are GPU state | C | [fog](fog.md) |
| Probes and bake | the bake records manager; probe slots | `model_probe_point_update` 0x8050d9f0 (actor; a vtable entry) | C | [light-probes](light-probes.md) |
| Exposure | the exposure object (`exposure_light_buffers_create` 0x80c54290): averages, EV′ | `exposure_light_readback` 0x80357060 (calc) from GPU sums | C | [palette-chain](palette-chain.md) |

Two kinds of data have no CPU holder: **GPU state** (foliage placement lists, GPU particles, the water and fluid
grids, the fog history, the env cube) and **results of passes** (the system textures). The renderer owns those; the
game only supplies their inputs.

## Resources: who creates them and what remains when we own them

| Resource | Game functions | With our renderer | Still read by game code |
|---|---|---|---|
| Model files | `model_resource_setup` 0x804558a0, `res_relocate` 0x80456370, `res_inplace_pool` 0x804563b0 | Keep the load and the relocation. Give the GPU section's pool no GPU backing | Yes: shapes, bounds, skeletons, material and option tables (C: the cull reads S+0x40) |
| Precompiled lists | `shape_list_build_draw` 0x80293890, `_scratch` 0x80293190, `_material` 0x80445020, `_vertex_scratch` 0x8044e8e0, `f_804581b0`, `shape_list_build_instance` 0x806002e0 | Stub them once nothing calls the lists. Design A reads the block addresses `shape_list_build_instance` binds first | The handles, by the binders only (I) |
| Asset textures | `texres_request` 0x805c5ca0, `g3d_res_bind_textures` 0x80380230, `texdata_create` 0x80798d00, `texdata_copy_texels` 0x80798690, `gfx_texture_initialize` 0x80798920, `agl_texture_heap_create` 0x80f6c580 | Keep the names, ids and streaming bookkeeping. Skip the texel copy for textures only 3D materials use (`texdata_copy_texels` is hooked today) | The UI's textures; `texdata_cpu_copy_region` 0x8353d560 reads texels. Which textures only 3D uses is U |
| Shader archives and programs | `res_bfsha_load` 0x80455bc0, `shader_sharcb_load` 0x80b65f00, `shader_program_create` 0x806569a0, `gfx_shader_initialize` 0x812c42c0, `g3d_shader_program_setup_cb` 0x814f26c0 | Keep the archives: program selection reads their option and key tables on the CPU. Program creation becomes a no-op for 3D programs | The key tables (C: `g3d_shading_model_find_program_range` 0x80451140) |
| Render targets | `dta_alloc` 0x8005ed00, `dta_free` 0x802737a0, `dta_pool_record_create` 0x80c49380, `desc_reregister` 0x800634b0 | The 3D targets are allocated inside the step functions, so they are not allocated after the cut (I: not every caller checked). The UI's remain | No |
| The gsys heap and block objects | `ubo_heap_block_alloc` 0x8005e7c0, `gpu_pool_create` 0x809de920, `ubo_object_pool_alloc` 0x805215b0 | Keep as CPU memory: the calc jobs write the blocks there and we read them | Yes: `ubo_view_camera_write` and `ubo_block_member_copy` read the previous copy, `model_prev_transform_write` 0x80021ca0 and `cull_cpu_shapes` read their own blocks ([memory](memory.md)) |
| Vfx3 | `gsys_vfx_mgr_init` 0x8087b9b0, `vfx_resource_load` 0x81272760 | Keep: the emitters are created by game logic. The particle pool needs no GPU backing if we simulate | The CPU emitters' arrays |
| Terrain tiles, glyphs | `terrain_tile_load` 0x80c17040, `terrain_write_texels` 0x83a6d8f0, `font_glyph_cell_write_b` 0x81539300 | Take the bytes at the existing hooks (`assets.c`) | `tera_ground_node_test` reads heights from a cached pool (0x807fba2c; I: file data) |
| Display buffers, descriptor pools | `display_buffers_pool_init` 0x8114e4f0, `desc_pools_create` 0x80966440 | Keep for the UI and the present | |

## GPU results the CPU reads

These are the hard constraints on any seam. The list comes from a static scan of every reference to
`nvnMemoryPoolInvalidateMappedRange` (66 sites in 27 functions), `nvnBufferInvalidateMappedRange`,
`nvnTextureReadTexels`, `nvnCommandBufferCopyTextureToBuffer` and `nvnQueueFinish`, plus the report slots, which live
in uncached pools and need no invalidate ([pool-claims](../direct/pool-claims.md)).

| # | Result | GPU writer | CPU reader | Consumer | Mark |
|---|---|---|---|---|---|
| 1 | Occlusion depth grid (two 0x3970 slots) | `pass_occlusion_grid_gather` 0x8067d890 | `report_reader_a` 0x80365f00, in `job_calc_runner` (0x80099d5c) | CPU occlusion cull (`cull_cpu_objects`). No valid slot turns the cull off (C-run, `work/assets/native/readback.md`) | C |
| 2 | Depth analysis result (0x5b40) | the depth analysis compute ([post-chain](post-chain.md)) | `depth_grid_result_read` 0x80652a80 | the shadow focus distance ([shadows](shadows.md)); a delegate at DBX+0x3480 (target U) | C |
| 3 | GPU cull lists: six header counts, the list counts | the cull and placement compute (step 2) | `report_reader_b` 0x80362ff0 ← `cull_gpu_lists_reset` 0x80361c80 ← `cull_frame_begin` | the foliage drawers in the render jobs | C |
| 4 | Foliage gather lists (GatherLeaf, GatherUndergrowth, GatherTurf) | the gather compute | `actor_records_read_a` 0x82c1d750 ← `cull_object_b_frame` 0x80586fd0 | builds actor records: **game logic**; what the actors do with them is U | C for the read |
| 5 | Grass-cut count | `cull_grass_cut_dispatch` 0x80582be0 | `cull_object_b_frame` | U | C for the read |
| 6 | Exposure sums A, B, C | `exposure_pass_sum_a` / `_b` / `_c` | `exposure_light_readback` 0x80357060 | the adapted exposure EV′, then the env block | C |
| 7 | Light visibility counters | `light_visibility_pass` 0x80658660 | `render_light_visibility_readback` 0x80354060 | a light's factor at +0x7ec | C |
| 8 | Timing: the dynres block, timestamp reports | `f_80291fc0`'s dispatch; reports | `dynres_gpu_timing_read` 0x8034f440; `f_8007a8f0` (`nvnDeviceGetTimestampInNanoseconds` at 0x8007a9b4) | dynamic resolution, GPU frame time | C |
| 9 | Occlusion report slots | `pass_occlusion_depth` 0x802ad740, the query draws, gated draws | `cull_cpu_occlusion_reader` 0x812342c0 | per-shape visibility | C-run, not re-read |
| 10 | Depth picks: 0x20-byte records per registered item | U | `gpu_result_block_b_read` 0x807068e0 ← `f_80706610` ← `f_80706470` | the item's vfuncs +0x18, +0x48, and +0x38 with a world position rebuilt from the depth (0x80706ac4..0x80706b84). Who registers items is U | C for the read |
| 11 | Occlusion queries asked by game code | U (I: `cull_gpu_dispatch` 0x80364080) | `f_80825460` ← `f_808251a0`, a job (vtable entry 0x84aaae18) | a visible byte at `[job+0x48]`, three frames after the request. The requester is U | C for the read |
| 12 | `[scene+0x32f0]`'s per-view record and float grid | U | `f_806dc370` (from `layer_step_kind1`), `f_83572370` ← `f_807ce630` | U | C for the read |
| 13 | A block of seven 16-byte records | U | `f_8353f4c0` ← `f_8353f470` ← `f_8353fd00` | U | C for the read |
| 14 | Vfx3 GPU particle records | the Vfx3 compute | `f_812bd450` (0x812bd464) ← `f_812bccf0` ← four Vfx3 functions | U; the current patch runs with no CPU read (`vfx_particles.c`) | C for the site |
| 15 | The sun occlusion word | `pass_scene_dispatch` 0x8065fa70 | U | U ([frame-passes](frame-passes.md) M37c) | U |
| 16 | The save picture and captures | a texture | `texdata_copy_to_buffer` 0x80bd22b0 (copy, `nvnQueueFinish`, invalidate) ← the JPG, PNG and TGA serializers ← `ui_serialize_capture` 0x80bd1820 | the save file's picture: **game data** | C |
| 17 | Texel reads | a texture | `texdata_cpu_copy_region` 0x8353d560; `terrain_read_texels` 0x83a6d540 ← `terrain_polish_readback` ← `terrain_tera_polish` 0x80d7e090 | U when they run | C for the sites |

The other invalidate sites read data the CPU wrote itself into cached pools, not GPU results (I, except the first):
`f_82c201c0` (a debug print of the cull lists, gated by `[[g_84e42540]+0x2b8]`, C), `cull_gpu_dispatch` (0x80364730),
`model_prev_transform_write`, `cull_cpu_shapes` (12 sites), `f_8007a8f0`'s own, `dta_alloc`, `dta_alloc_b`,
`dta_resize_a`, `f_80064c30`, `desc_reregister`, `desc_register_view`, `texview_mip_chain_register`,
`shape_list_build_scratch`, `_material`, `_vertex_scratch`, `frame_head_begin`, `tera_ground_node_test`,
`agl_span_invalidate` 0x80c4df00 (its callers: `f_809f43c0`, `f_80c4dda0`, `f_8353c2d0`, `terrain_write_texels`).

Results that stay on the GPU are no constraint: the sky and probe analysis, the light probe interpolator, the light
clusters, the water and fluid grids, the fog history.

## Injection designs

| | A: pass pipeline cut | B: scene cut | C: pass-by-pass hybrid | D: observer |
|---|---|---|---|---|
| Functions hooked | the eight, replaced | the eight, plus the calc side: `job_calc_runner`, `f_800738e0`, `f_8007e200`, `job_phase_per_list`, `f_8007b2d0`, `dynres_update` | single pass functions inside the step functions, one at a time | the eight, entered with `before` patches; nothing replaced |
| Game code that keeps running | stages A and B, the calc side (cull, blocks, env), the queue build and sort, the UI layers, the frame, the present | stages A and B, the UI, the frame | everything but the passes swapped | everything |
| Data we read | the job entries and sorted items; the game's block bytes; the view and env records; inputs of the GPU-state systems | the model chains, matrix buffers, instance sets, cameras, and every source object of the env block | the game's targets and bindings for the pass | as A |
| Readbacks we must feed | 1 to 11 and 16 (the calc side and game code still read them; row 1 may stay absent); 12 to 15 once known | 4, 5, 10, 11, 16; 2 and 6 if `scene_env_state` stays | none for swapped passes that write no result; otherwise that pass's | none |
| What we must compute right | passes, programs, state, textures, GPU-state systems, the pass-side state | all of A, plus culling, every block word and every draw set | one pass at a time | as A, but errors are only visible, not fatal |
| Risk | Medium. The draw list and block layouts are gsys internals (traced for the job path). The pass-side state must be owned | High. Today's verifier gap (3411 wrong words, 1773 of 2555 draws matched) becomes the game's picture | Medium, and the interop is throwaway: our passes must render into the old back end's images, with its descriptor ids, in its submission order | Low. Costs a second frame of GPU work |
| Verifier | per pass, same frame, in one run | as today (zoo against a capture), plus live | per pass, against the frame before the swap | per pass, same frame, in one run; removes the run-to-run divergence |

Notes on the designs:

- **A reads the game's bytes.** The verifier's isolation mode already does this offline: with the game's words the
  remaining error is the draw set. In A both come from the game. The renderer maps a game model to its own by the
  model's name and maps a drawable to a draw by the shape and material indices (the shape item's +0x18 and +0x1a;
  how a queue item's drawable leads to its shape item is I).
- **B is where the zoo is today**, with files replaced by live objects. Every STOPGAP row in
  [zoo-inputs](zoo-inputs.md) is a value B must compute. B also drops the calc side's CPU cost (the model scene job
  is 5.4 to 6.5 ms a frame, C-run `work/assets/native/engine-layers.md`).
- **C needs an interop layer** between `renderer/` and our renderer (shared device, target import, descriptor ids)
  that the end state deletes.
- **D is A's hooks without the cut.** Because both renderers draw the same frame of the same run, the determinism
  problem of capture comparisons (two runs differ in when streaming ends) does not apply.

## Recommendation

Use A, staged through D. Each stage ends with the verifier at zero for the passes it covers.

1. **Observe.** Add `before` patches at the eight entries. At `render_job_record`, log the entry (pass key, queue,
   range). At the step functions, read the job entries and the blocks, and render the frame with our renderer into
   our own targets. Feed the per-pass verifier from the old path's targets and ours, in the same present.
2. **Show.** Keep the game's recording, but copy our final image into the display's buffer after the 3D layer's
   step 9. The game is then played on our picture, while every readback and every pass-side state still comes from
   the game's own passes. This is the only interop the plan needs between `renderer/` and our renderer: one image,
   once a frame.
3. **Cut.** Replace the eight. Own the pass-side state (the table above) and feed the readbacks in this order: 4, 5
   and 16 (game data), then 6, 2 and 9 (picture and culling), then the rest. Row 1 can stay absent. Free the 3D
   targets and the precompiled lists. The old path's patches on the same functions go at this stage:
   `eng_jobs.c` and `passes.c` (`render_job_record`), `layer_ahead.c`, `job_sync.c`, `mesh_system.c` and
   `mesh_binds.c`.
4. **Move up, word by word.** Replace a block's bytes with our own computation when the verifier shows them equal.
   When every block and the draw set are ours, replace the calc side (design B), then the UI.

Stage 1 needs no game function to change behaviour, so it can start now and run beside the zoo work.

## Validate with the pass verifier

- In stages 1 and 2, both sides come from one process and one present. Dump the old path's targets as today
  (`debug.dump`, `debug.dumpraw`) and write our trace in the zoo's format (`trace.tsv`, `trace.bin`); `verify.py
  targets` and `inputs` run unchanged ([pass-manifest](pass-manifest.md) "The pass verifier").
- The first diverging pass stays the work queue. With the game's draw set and words, a divergence is a pass, program,
  state or texture error.
- In stage 3, verify each readback you feed against the value the game's own pass produced in stage 2 (the same
  frame, both present).
- In stage 4, `inputs --words` compares our computed block against the game's block in the same frame; switch a
  block only at zero wrong words.

## Unknowns and the runs that settle them

Each row gives the sites to add to `games/oot/patches/diag_trace.c` or the switch to set. Use the verify settings of
[pass-manifest](pass-manifest.md).

| Unknown | Run |
|---|---|
| Which game code consumes the depth picks (row 10) | `debug.trace` at 0x807068e0: x1, `[x1+0]` (the item's vtable), `[x1+8]`, six frames |
| Who asks for occlusion queries (row 11) | `debug.trace` at 0x808251a0: `[x0+0x28]q`, `[x0+0x48]q`, six frames |
| What the gather records feed (rows 4, 5) | `debug.trace` at 0x82c1d750 and 0x80586fd0 with six frames; then `debug.watch` on the first actor record it writes |
| The targets of the depth analysis delegate (row 2) | `debug.trace` at 0x80652a80: `[x0+0x3480]q`, `[x0+0x3488]q` |
| The owners of rows 12 and 13 | `debug.trace` at 0x83572370, 0x806dc370 and 0x8353f4c0: x0, `[x0+0]q`, six frames |
| Whether Vfx3 reads GPU particles (row 14) | `debug.trace` at 0x812bd450 with `debug.vfxgpu=0`: x0, six frames |
| The display buffer our image must land in | `debug.guestlog=[[[[84ca6bc0]]+18]]+18:64` and the drawlog target of the last 3D draw and of `pass_final_blit`'s source |
| Who appends the job entries, and when they are final | `debug.watch=[[[[84ca9cc0]]+38]]+3c28:4` |
| Which threads change the model chains outside stage C | `debug.watch=[[[[84ca9cc0]]+38]]+3288:4,[[[[84ca9cc0]]+38]]+3250:4`; the log names the thread |
| Scenes and views in menus | `debug.guestlog=[[84ca9cc0]]+30:4,[[[[84ca9cc0]]+38]]+130:4` in the pause menu and the inventory |
| When `job_gpu_sync` and `pass_pause_texture` run | `debug.trace` at 0x8007de00 and 0x8006ec60 with six frames |
| The stage of the palette, wind and terrain writers | `debug.trace` at 0x803ec480 and 0x80a39c40; the log names the thread |

Static work that needs no run:

- The fields of a shape item that hold its shape, material and skeleton block objects: read
  `shape_list_build_instance` 0x806002e0 (`[x0+0x60]`, `[x0+0x68]`).
- The store audit of each step function's subtree, before stage 3 cuts it.
- The appender of the job entries (L+0x3c18), if the watch above does not name it.
- Which asset textures only 3D materials use.

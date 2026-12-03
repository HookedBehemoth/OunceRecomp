# Who reads and writes GPU memory

The goal: our code does every read and write of memory that the GPU uses. This page lists the game functions that do it
today. It was made by reading code only; nothing was run. It describes 19d256074 plus the hook of `pass_smaa_output`; what d5aa1276c deleted (old switches and their patches) was taken out of the text.

## Result

| Owner now | Meaning | Rows | Instructions |
|---|---|---|---|
| game | the game's function runs, and no libs code was found | 123 | 87,167 |
| libs, not connected | libs has the code, the game's still runs | 83 | 62,392 |
| game, with a patch | the game's function runs, a patch changes a part | 17 | 5,156 |
| libs | our code runs with hr.spine on | 12 | 12,645 |
| not proven | reading alone gives no answer | 9 | 8,307 |
| all | | 244 | 175,667 |

- **Counts are per row.** A row can stand for a family; the size is the first function's. So the sizes are a lower bound, and
  big functions do much more than memory access (`cull_cpu_shapes` alone is 12,451).
- **The drawing passes are done, the data is not.** Most blocks a pass reads are still filled by the game's frame update.
- **Easiest first:** the 83 "libs, not connected" rows. The code exists; each needs a hook and its inputs. The order is below.
- **Pools:** the game makes every memory pool. Patches only say what kind of memory each is.
- **Reads that game logic waits for:** the AI visibility query, depth picks and the save picture have no libs code. The grass cut has, but is not connected.

## In which order to connect the "libs, not connected" rows

One hook per row, next to the spine's other hooks. Small and once-a-frame first, shared parts before their users.

1. **The view's blocks.** Everything drawn reads them, and their writes are many small functions: `ubo_view_copy_flip`,
   `ubo_model_scene_view_write`, `ubo_view_pool_write`, `ubo_view_small_block_write`, then the per view steps from `screen_space_shadow_view_update`
   to `scene_white_balance_update`.
2. **The environment's blocks.** `env_light_gather`, `f_803521d0`, sky, fluid, water, fog, `f_80493950`, `f_80499dd0`, `f_8048fee0`,
   `proj_shadow_items_update`. The weak functions in libs (`EnvFluid::Update` and others) must be given their real bodies here.
3. **The reads of GPU results.** `exposure_light_readback`, `render_light_visibility_readback`, `report_reader_a`, `f_807ce630` with `f_83572370`.
   Each has a game side that must get the same answer.
4. **Foliage, as one group.** `cull_gpu_lists_reset` with its two helpers, `cull_object_b_frame`, `actor_records_read_a` and `_b`, the gather query,
   `cull_veg_task_records_write`, `vegetation_ctx_update`. cull_lists.c patches after `cull_gpu_lists_reset` and in `actor_records_read_b`, so they change owner together.
5. **The CPU cull, as one group.** `cull_cpu_shapes`, `model_world_matrix_set_full`, shape, palette and material writes, the
   instance entries. 12,451 instructions in one function; the largest step. `f_835b8550` and the pre-actors go with it.
6. **Effects.** `vfx_particle_stream_write` with the set's frame step, `f_8124dd90`, then the set-ups (`vfx_emitter_init`, `vfx_eset_init`,
   `vfx_attr_buffer_copy_dirty`, `vfx_resource_load`).
7. **Terrain.** `tera_ground_node_test` with `tera_ground_select`, `tera_scene_view_refresh`, `terrain_tile_load`.
8. **Set-up of a scene or a model.** The rows "once a scene", "once per unit" and "on change". They run rarely, so they cost
   little while waiting, but they create the blocks, so they come before the pools.
9. **Memory.** The pools themselves have no libs code (heap pools, nn::gfx pools, queue, shaders): port after the above.

`layer_list_record_b` and `layer_list_end_b` are the views agent's.

## How it was made

1. Every place that holds the address of an NVN function for mapping, flushing, invalidating, creating pools, copying,
   texels, descriptors, command memory, reports, submits and waits was listed. Each gives the function around it.
2. The shared small helpers (map a buffer, flush a block, set a block's copy, the uniform ring and others) were
   followed one step up, to their callers.
3. Functions that change a block's current copy themselves were searched (a byte store at +0x4a).
4. **Owner.** A function is "libs" if it is hooked, or if all its direct callers are and no pointer to it exists. Else it counts
   as the game's. "libs, not connected" was given when its code was found in libs. Every
   row that was left was also searched by address and by game name in libs' code and docs, and in the headers of libs' own
   comparison tests (deleted with the old renderer).

## What this method cannot see

- **Writes without any NVN call.** Uncached pools (flags 0x22) need no flush. A function that keeps a mapped pointer and just
  stores to it shows up only if it uses a helper above or contains the flush check. Vfx3's streams are the known example.
- **Calls through pointers** (virtual functions, tables, callbacks, jobs). A function with such a pointer is never counted
  as replaced, even if libs' code always takes its place. The draw functions in item tables are like this.
- **A copy flip at another offset.** Blocks inside bigger objects have their byte elsewhere; step 3 finds only +0x4a.
- **Reads of uncached memory.** They need no invalidate, so they are found only when they use a helper.
- **How often** was taken from callers, labels and older notes; "not traced" means nobody looked. "(guess)" marks guesses.
- **Whether libs' code gives the same values.** This page did not compare anything.
- **Code in libs with no address or game name in a comment or test.** The search finds only what is named.
- **Two-step helpers.** Callers of callers were not followed.
- The leads (pool-users.md, the notes under work/assets/native) describe older builds. Their addresses were looked up again, but their
  counts of bytes and calls were not.

What was not listed: 267 functions record reports (`ReportCounter`). Nearly all are copies of one draw template in the
item tables, so they are one row below.

## Values the GPU computed, read by the CPU

| Function | What memory | Access | How often | Owner now | Needed to connect it | Size |
|---|---|---|---|---|---|---|
| `exposure_light_readback` 0x80357060 | exposure sums: one float of each of three 0x1010 blocks, then set to 0; writes the exposure block | read, write | every frame | libs, not connected | `SceneShadingAnalyzer::Update` is written; hook the function and take its player and settings input | 910 |
| `render_light_visibility_readback` 0x80354060 | lights' visibility counters (0x40 bytes per light), read and set to 0 | read, write | every frame | libs, not connected | `LocalShadowManager::ReadLightVisibility`; hook it | 203 |
| `report_reader_a` 0x80365f00 | depth grid: the slot stamped one or two frames ago | read | every frame | libs, not connected | `DepthBufferEx::ReadDepthGrid` is written; hook it | 446 |
| `depth_grid_result_read` 0x80652a80 | depth grid's 0x5b40 result buffer (depth picks, focus) | read | every frame (guess) | game | port; who reads the result is in answers.md | 138 |
| `report_reader_b` 0x80362ff0 | the six GPU cull lists' headers (0x40 bytes), then set to 0 | read, write | 6 a frame | libs, not connected | part of `ResetLists` (`FoliageMeshPlacement::ReadBack`) | 435 |
| `actor_records_read_a` 0x82c1d750 | object b's gather counts, then set to 0 | read, write | every frame | libs, not connected | `FoliageGatherList::ReadBack`; hook it | 998 |
| `actor_records_read_b` 0x82c1d340 | object b's list counters | read, write | every frame | libs, not connected | the counter list in gsys_FoliageGatherQuery.cpp; hook it | 156 |
| `cull_object_b_frame` 0x80586fd0 | the grass cut ring: count and up to 0x80 records, then count 0 and a new request | read, write | every frame | libs, not connected | `FoliageScene::BeginFrame`; hook it. Game logic gets events from it | 639 |
| `cull_gather_query_readback` 0x82c1efd0 | gather query answer | read | one popped query (cull_frame_begin) | libs, not connected | `FoliageGatherQueryQueue` (gsys_FoliageGatherQuery.cpp); hook it | 20 |
| `f_82c201c0` | a result read under a lock (from f_82c1f950); which one is not traced | read | not traced | game | trace it first | 177 |
| `occl_query_result_read` 0x80825460 | the AI's occlusion query, a ring of three | read | a job, while a query is open | game | port; game logic waits for the answer | 169 |
| `cull_query_result_read` 0x8356ae30 | an instance's occlusion report (64 bits) | read | per instance and view | libs, not connected | `ReadQueryResult`; goes with the cull functions that call it | 42 |
| `cull_cpu_occlusion_reader` 0x812342c0 | occlusion reports, shape blocks, report slots | read, write | every frame, per shape and view | libs, not connected | `CallModelInstancesView` (entry 79); hook with the CPU cull | 1896 |
| `cull_instances_view_e111` 0x83647b20 | the same for the instances of another kind | read, write | every frame | libs, not connected | `CallModelInstancesView` (entry 111); hook with the CPU cull | 1987 |
| `gpu_result_block_b_read` 0x807068e0 | small result blocks (0x40 bytes), one item | read | every frame (guess) | game | port (small) | 175 |
| `dynres_gpu_timing_read` 0x8034f440 | misnamed: not GPU times. Pixel counts per registered object, from the `active_camera_alpha_renderer` shaders, made into a number from 0 to 1 (object +0x9c; its reader is not traced) | read, write | every frame (counts only with registered objects) | game | port, with the readbacks (models agent) | 285 |
| `f_8007a8f0` | GPU time stamps of the frame | read | every frame | game | port (small), or drop: no game logic reads it (retiring page) | 271 |
| `f_807ce630` | a view table from the GPU, flips and writes a block | read, write | from view_bias_table_update, often not traced | libs, not connected | `ViewWorkEnd::BeginView`; hook it | 480 |
| `f_83572370` | the debug object's result, flips its block | read, write | from 807ce630 | libs, not connected | `ViewWorkEndD8::Update`; hook it | 133 |
| `f_806dc370` | the debug view's block: flip, then read | read | every frame, when the object is there | game | libs calls it as the game's; port (104 instructions) | 104 |
| `f_8353f4c0` | a cube target's light sums | read | when a cube is finished (guess) | game | libs has the draw (`GatherSums`), not the read; port (small) | 166 |
| `tera_ground_node_test` 0x807fb000 | terrain heights out of textures' memory | read | many a frame | libs, not connected | part of `tera_ground_select` in libs; hook it. Texels are the CPU's own | 1095 |
| `f_8353c2d0` | terrain texels for heights and materials (callers tera_ground_height, tera_ground_material, f_83ab8380, f_83a6bb70, the screen shot f_83560df0) | read | per height query | libs, not connected | in tera_GroundHeight.cpp and the material look-up for two of five callers; the rest are the game's | 49 |
| `f_809f43c0` | a span set up as readable, with inline block updates (full_texture draws) | read, write | not traced | game | trace it | 466 |
| `terrain_read_texels` 0x83a6d540 | texels of a terrain tile, copied out by the GPU and waited for | read | terrain polish only | game | port, or leave: a debug tool by its name (guess) | 235 |
| `texdata_copy_to_buffer` 0x80bd22b0 | texture copied to a buffer, waited for (save picture, captures) | read | once per capture | game | port; game logic needs the picture | 248 |
| `cull_cpu_shapes` 0x8009bb80 | old copies of shape, material and instance blocks; 12 invalidate sites | read, write | every frame | libs, not connected | most regions are in `gsys_ShapeCull`/`gsys_ModelViews`; connect region by region | 12451 |
| `model_prev_transform_write` 0x80021ca0 | last frame's transforms (read back from mapped memory) | read, write | every frame | game | port: 7315 instructions, or keep a CPU copy of the matrices | 7315 |

## Uniform and storage blocks written by the CPU each frame

| Function | What memory | Access | How often | Owner now | Needed to connect it | Size |
|---|---|---|---|---|---|---|
| `ubo_view_small_block_write` 0x80075d40 | light cluster block of a view | write | every frame | libs, not connected | `ViewFrustumCluster::WriteBlock`; hook it | 259 |
| `ubo_model_scene_view_write` 0x80364ee0 | view block: model scene members | write | every frame, per view | libs, not connected | `RmViewRecord::WriteSceneView`; hook it | 661 |
| `ubo_view_copy_flip` 0x80364ac0 | flips the view blocks' copies | write | every frame | libs, not connected | `LocalShadowManager::BeginFrame`; hook it | 214 |
| `ubo_view_pool_write` 0x80354ac0 | small views' camera block (cube faces) | write | every frame | libs, not connected | `RmViewRecord::WriteViewPool`; hook it | 559 |
| `env_light_gather` 0x80366e00 | environment lights | write | every frame | libs, not connected | `EnvLightScene::Gather`; hook it (the weak `GatherEnvLights` must then go) | 291 |
| `water_volume_view_list_build` 0x8034cea0 | water volume blocks (0x70 bytes each) | write | every frame, per view | libs, not connected | `BuildWaterVolumeViewList`; hook it | 499 |
| `screen_space_shadow_view_update` 0x8034eff0 | screen space shadow's context block | write | every frame, per view | libs, not connected | `ScreenSpaceShadow::UpdateView`; hook it | 272 |
| `f_8034f8c0` | a per view block (f_8034f8c0) | write | every frame, per view | libs, not connected | `SunOcclusion::UpdateView`; hook it | 236 |
| `f_8034fc80` | a per view block (f_8034fc80) | write | every frame, per view | libs, not connected | `ShapeBlock::Update`; hook it. Some shapes have their own functions | 246 |
| `f_80350060` | a per view block (f_80350060) | write | every frame, per view | libs, not connected | `EnvItemCamera::Update`; hook it | 213 |
| `f_80350610` | a per view block (f_80350610) | write | every frame, per view | libs, not connected | `GpuCullCamera::Update`; hook it | 139 |
| `f_80350840` | a per view block with exponentials (f_80350840) | write | every frame, per view | libs, not connected | `Ssao::UpdateBlur`; hook it | 191 |
| `f_80351bb0` | a per view block (f_80351bb0) | write | every frame, per view | libs, not connected | `EnvAf8::UpdateView`; hook it | 121 |
| `f_803521d0` | local shadows' lights | write | every frame, per view | libs, not connected | `EnvBa0::WriteLights`; hook it | 84 |
| `f_80355990` | a per view block (f_80355990) | write | every frame, per view | libs, not connected | `Ssao::UpdateView`; hook it | 227 |
| `scene_white_balance_update` 0x80355d20 | white balance block | write | every frame, per view | libs, not connected | `EnvWhiteBalance::Update`; hook it | 515 |
| `fluid_update` 0x8048b8a0 | fluid grid block | write | every frame | libs, not connected | `UpdateFluid`; hook it | 1682 |
| `water_surface_sim_update` 0x8048d9a0 | water surface simulation's block | write | every frame | libs, not connected | `UpdateWaterSurface`; hook it | 999 |
| `volume_fog_update` 0x80491580 | volume fog's block and areas | write | every frame | libs, not connected | `UpdateVolumeFog`; hook it | 889 |
| `f_80493950` | exposure and tone curve blocks | write | every frame | libs, not connected | `UpdateToneCurve`: it is whole in gsys_EnvObjects.cpp; `EnvCa8::Update` must call it (an empty weak function now) | 269 |
| `f_80499dd0` | a phase 4 block of the scene | write | every frame | libs, not connected | `EnvC10::Update`; hook it | 122 |
| `sky_atmosphere_block_write` 0x8049a0c0 | sky's atmosphere block | write | every frame | libs, not connected | `WriteSkyAtmosphereBlock`; hook it | 410 |
| `sky_dims_block_write` 0x808462f0 | sky's dimensions block | write | at set-up and on changes (guess) | libs, not connected | `WriteSkyDimsBlock`; hook it | 194 |
| `f_8049bac0` | an environment block filled by a job (f_8049bac0) | write | every frame (guess) | game | trace it | 464 |
| `f_8049ce90` | the same, f_8049ce90 | write | every frame (guess) | game | trace it | 588 |
| `ubo_view_camera_write` 0x806dc520 | view's camera block | write | every frame | libs | – | 1532 |
| `ubo_env_block_write` 0x808a3050 | environment block | write | first bind each frame | libs | – | 1205 |
| `depth_grid_constants_write` 0x80680730 | depth grid's constants (0x390) | write | every frame | libs | – | 276 |
| `depth_grid_camera_write` 0x80365b70 | depth grid's camera data in the slot | write | every frame | not proven | `StageDepthGrid` is close; that it is this function is not proven | 93 |
| `f_80366930` | a virtual of the depth grid's family, 60 instructions | write | not traced | game | trace it | 60 |
| `cull_veg_task_records_write` 0x80365950 | grass tasks of object b: count and 0x40-byte records | write | every frame | libs, not connected | `WriteTasks` (gsys_Foliage.h:515); hook it | 135 |
| `vegetation_ctx_update` 0x80587c80 | foliage view blocks (UboCtx copies, UboBindless) | write | every frame | libs, not connected | `FoliageCullContext::UpdateCtxBlocks`; hr runs it on copies, the game still writes its own. Hook it | 4790 |
| `cull_gpu_lists_reset` 0x80361c80 | resets of the GPU cull lists, whole-pool flushes | write | every frame | libs, not connected | `FoliageMeshObjects::ResetLists`; hook it, and carry over what cull_lists.c changes | 1241 |
| `cull_gpu_list_reset_one` 0x80361a00 | one list's reset | read, write | per list | libs, not connected | part of `ResetLists` | 154 |
| `f_807d1720` | a 1567-instruction scene set-up with blocks and a texture | write | once a scene | game | port | 1567 |
| `f_80802990` | caller of f_83579030, which writes a block with exponentials | write | not traced | game | trace it | 210 |
| `f_8007e200` | shadow projection items' block | write | every frame | game | port (bit 6 of the graphics node) | 549 |
| `proj_shadow_items_update` 0x805283d0 | shadow projection rows, texture ids | write | every frame | libs, not connected | `SunShadowModule::UpdateFrame`; hook it | 292 |
| `f_800700a0` | a block in layer step 0 | write | every frame | game | libs calls it as the game's; port (170) | 170 |
| `f_83625e60` | a block with f_83626740 (f_83625e60, f_83626230) | write | not traced | game | trace it | 241 |
| `f_83b402f0` | blocks named "Neutral" (with f_83b40c20, f_83b41d80, f_83b41e50, f_83b41ff0) | write | not traced | game | trace it (color correction by its string, guess) | 493 |
| `f_8361d3a0` | two-copy blocks (f_8361d3a0, f_8361df50), from f_80075c00 | write | every frame | game | port | 177 |
| `f_8360f9a0` | line drawing: storages and targets (f_8360f9a0, f_80a25570) | write | not seen in the two scenes (guess) | game | port, or drop if never reached | 2226 |
| `f_835be810` | blocks of f_835bc560/f_835bc5a0 (f_835be810, f_835bef40) | write | not traced | game | trace it | 457 |
| `f_83886a10` | a two-copy block, by pointer | write | not traced | game | trace it | 175 |
| `f_835ab2a0` | three alike pairs (835ab2a0/835ab4b0, 835ac130/835ac340, 835acfc0/835ad1d0) | write | by pointer, not traced | game | trace it | 92 |
| `tera_scene_view_refresh` 0x80a33ad0 | terrain's view block | write | every frame, per view | libs, not connected | tera_ViewBlock.cpp has it; hr uses it, not hooked | 536 |
| `f_8068e390` | terrain frame step: views' blocks (with f_8068eee0) | write | every frame | game | port; by pointer | 628 |
| `f_80c9b090` | a block copy flip in a 1014-instruction function | write | not traced | game | trace it | 1014 |
| `f_8035fc80` | a block copy flip (f_8035fc80, 884) | write | not traced | game | trace it | 884 |
| `f_8048fee0` | a block copy flip (f_8048fee0, 818) | write | not traced | libs, not connected | `VfxGsysState::UpdateViewBlock`; hook it | 818 |
| `f_80464e60` | a block copy flip (f_80464e60, 642) | write | not traced | game | trace it | 642 |
| `ubo_object_set_copy` 0x80c55070 | the shared flip of a block's copy (23 callers) | write | per caller | game | goes with its callers | 53 |
| `ubo_object_flush` 0x80c583d0 | the shared flush of a block's copy (58 callers) | flush | per caller | game | goes with its callers | 89 |
| `f_80cdf2f0` | texdata_model_procedural's blocks | write | once, and f_80dd91f0 | game | port | 787 |
| `f_82c1f020` | game module (f_8324a1b0 and two more) flushes a block | write | not traced | libs, not connected | the same file (the reset); hook it | 123 |
| `f_809eb8b0` | map frame's block | write | every frame with the map open | game | port | 100 |
| `f_839f4b50` | a virtual, 61 instructions | write | not traced | game | trace it | 61 |

## Model, shape, skeleton and material blocks

| Function | What memory | Access | How often | Owner now | Needed to connect it | Size |
|---|---|---|---|---|---|---|
| `shape_block_lod_seed_write` 0x800a9540 | shape blocks: LOD values and seeds | write | every frame, per model | libs, not connected | `WriteShapeBlockLodSeed`; hook it | 2762 |
| `ubo_material_copy_write` 0x8009b7b0 | material block's copy | write | per dirty material | libs, not connected | libs' ports of the cull copied it on the old renderer's objects; hook it | 60 |
| `shape_unit_seed_write` 0x800a87a0 | a unit's seed in its shape blocks | write | on set-up | libs, not connected | `WriteShapeUnitSeed`; hook it | 123 |
| `shape_user_param_write` 0x800a8ae0 | user rows of a shape block | write | on change | libs, not connected | `WriteShapeUserParam`; hook it | 194 |
| `model_list_bounds_write` 0x800a8e20 | a model list's box and rows | write | on change | libs, not connected | `WriteModelListBounds`; hook it | 441 |
| `model_list_params_write` 0x8050ee60 | a model list's row 5 | write | on change | libs, not connected | `WriteModelListParams`; hook it | 229 |
| `f_800a89a0` | shape blocks at unit set-up | write | once per unit | libs, not connected | `WriteShapeBlockDefaults`; goes with `InitModelUnit` | 73 |
| `model_unit_init` 0x8051c740 | model unit: makes its blocks, first contents | write | once per unit | libs, not connected | `InitModelUnit`; hook it (large: all its callers) | 887 |
| `ubo_shape_block_write` 0x81500200 | shape block (world matrix) | write | per dirty shape | libs, not connected | `SkeletonObj::CalculateMtxBlock`; hook it | 215 |
| `shape_world_block_write` 0x814e86b0 | shape block (world) | write | per dirty shape | libs, not connected | `ShapeObj::CalculateShape`; hook it | 57 |
| `shape_weights_write` 0x814e7dc0 | key shape weights, vertex data | read, write | per dirty shape | libs, not connected | `ShapeObj::CalculateBlendShape`; hook it | 166 |
| `f_814e7a20` | shape buffers (with f_814e7ba0, f_814f0f80) | write | set-up or change | game | port | 95 |
| `f_80451ba0` | material's first values | write | once per unit | game | port | 109 |
| `f_800ac5d0` | every copy of a material block | write | once (guess: set-up) | game | port; the only writer of all copies | 66 |
| `shape_resource_init_from_fshp` 0x8044d6c0 | shape resource from the file | write | on load | game | port | 294 |
| `f_835b8550` | unit update: skeleton palettes, worlds | write | every frame, per unit | libs, not connected | `UpdateModelUnits` (remaining.md, row 41); hook it | 1149 |
| `f_835b6f90` | unit's block update (with 835b9b00, f_835ba320) | write | every frame, per unit | game | port; by pointer | 1106 |
| `model_world_matrix_set_full` 0x80828170 | instances' world matrices | write | every frame or on change | libs, not connected | `SetModelWorldMatrixFull`; hook it | 1274 |
| `instance_array_init` 0x80827830 | instances' blocks | write | once per instance set (with 80827cd0) | libs, not connected | `InitModelInstances`; hook it | 293 |
| `f_80369d90` | instances' matrices and flags (f_80369d90) | write | not traced | game | port | 1110 |
| `f_80a3dfc0` | instance values copied (f_80a3dfc0, with f_835b2450) | write | from the cull | libs, not connected | ring writer used by `SetModelWorldMatrixFull` and the cull; goes with them | 164 |
| `cull_instance_lod_flush` 0x835b21f0 | one instance's LOD word (62 callers: the cull's variants by pointer) | write | per instance | libs, not connected | libs' template has the cull's variants; hook with the cull | 148 |
| `actor_preactor_render_update` 0x83b0a9e0 | pre-actors' instances (with f_83b09ff0, f_83b0d8c0, f_83b0dcd0, f_800ac330) | write | every frame | libs, not connected | `game_PreActorRenderer.cpp`; hook it | 1566 |
| `actor_model_calc` 0x800cdbe0 | actor model calc: a block's copy (with f_800cc4b0, f_800dcfb0, f_800db970, f_831e1200) | write | every frame, per actor | game | game logic mixed with the write: split the write off | 6234 |
| `f_83b49e00` | a model group with a block (f_83b49e00) | write | on set-up (guess) | game | trace it | 1421 |
| `bake_texture_atlas_init` 0x83b105e0 | bake texture atlas, its first texels | write | on load | game | port with the bake streaming | 282 |

## Vertex, index and other mesh data

| Function | What memory | Access | How often | Owner now | Needed to connect it | Size |
|---|---|---|---|---|---|---|
| `terrain_streams_create` 0x80902560 | terrain's vertex and index streams | write | once | game | libs has the grid loop only (remaining.md); port the rest | 2553 |
| `agl_primitive_shapes_init` 0x80905430 | agl's primitive shapes (with f_80906090..f_80910e90, 23 callers of f_80906bd0, 19 of agl_index_buffer_setup) | write | once | not proven | `agl_PrimitiveShape` makes the box, cylinder and two vertex arrays; the rest is not checked | 402 |
| `f_808feea0` | two more streams (808feea0, 808ffb90) | write | once | game | port | 827 |
| `shape_list_build_material` 0x80445020 | per material precompiled lists: command memory and blocks | write | on load and change | game | port, 7564 instructions; the hottest list maker | 7564 |
| `shape_list_build_instance` 0x806002e0 | per instance precompiled lists | write | in the calc job | game | not found in libs; port | 2181 |
| `shape_list_build_scratch` 0x80293190 | scratch lists of shapes (with 80293890, 8044e020, 8044e8e0, 80457e60) | write | on load and change | game | port | 446 |
| `f_83607900` | data of stored lists (f_83607900) | write | with the lists | game | port | 199 |
| `f_81236160` | effects' start: buffers, noise | write | once | game | port | 1249 |
| `vfx_resource_load` 0x81272760 | effect file loaded: its pools, f_812a9700's buffers | write | on load | libs, not connected | `Resource` load (vfx_ResourceFile.cpp); textures and meshes inside are not ported | 1320 |

## Effects (Vfx3)

| Function | What memory | Access | How often | Owner now | Needed to connect it | Size |
|---|---|---|---|---|---|---|
| `vfx_particle_stream_write` 0x81260600 | an emitter's values, particles, live list and block; the stripes' vertices | write | every frame, per emitter | libs, under `hr.spine` | hook 0x81270c20 (`EmitterSet::WriteEngineGpuData`); no run reached the stripes | 620 |
| `vfx_attr_buffer_copy_dirty` 0x81267bc0 | an effect owner's set-up: channels, values, buffers (the label names one piece of it) | write | once per emitter set resource | libs, not connected | `EmitterOwner` set-up (vfx_EmitterOwner.cpp); hook it | 691 |
| `vfx_emitter_init` 0x8125b9c0 | emitter's buffers | write | per emitter | libs, under `hr.spine` | inside the two set-ups below (`Emitter::Init`); the emitter's set-up no longer runs in the game | 2685 |
| `vfx_eset_create` 0x8126f440 (with f_8126eb80) | an effect set's memory, GPU buffers and emitters | write | per set | libs, under `hr.spine` | hook 0x8126f440 (`EmitterSet::Create`); the emitter's constructor 0x8125af80 and the heaps are called in the game | 600 |
| `vfx_eset_init` 0x8126f660 | effect set's buffers (with f_8126ff40) | write | per set | libs, under `hr.spine` | hooks 0x8126f660 (`EmitterSet::Init`) and 0x8126ff40 (`EmitterSet::InitPendingEmitters`); modules, renderers and gsys' callbacks are called in the game; the set-ups of the GPU memory an emitter makes itself and of the stripes: read only | 565 |
| `vfx_view_block_upload` 0x8124dcc0 | view block in the core ring | write | per draw | libs, not connected | `TemporaryBuffer::UploadBlock`; reached through the effects draw that libs has. Which game callers are left is not traced | 49 |
| `f_8124dd90` | GPU emitters' block | write | per compute | libs, under `hr.spine` | part of `EmitterOwner::BindComputeProgram` | 79 |
| `f_80105170` | dynamic vertex buffer of a custom draw (with f_80107680) | write | by pointer, not traced | libs, under `hr.spine` | `BindVfxRenderer` | 827 |
| `f_81298aa0` | renderers' buffers (812a1020, 812a6bc0; the frame's writes 81299720, 812a3dc0, 812a87c0 are libs', vfx_StripeEngine.cpp) | write | per emitter, by pointer | game | port with the renderers | 415 |
| `vfx_particle_set_f32` 0x812f0eb0 | GPU particles' fields set by the CPU (812f0eb0..812f1030, five setters) | write | per new particle | libs, not connected | particle setters in vfx_Particle.cpp; they go with the effect simulation | 17 |
| `f_83577c80` | a debug or tool mesh (f_83577c80) | write | not traced | game | trace it | 117 |

## 2D user interface and text

| Function | What memory | Access | How often | Owner now | Needed to connect it | Size |
|---|---|---|---|---|---|---|
| `ui_constants_write` 0x8155e9c0 | 2D constants (0x634 bytes) | write | per pane | game | the 2D layer stays with the game so far; port with it | 134 |
| `f_802f2ba0` | 2D data copied into the ring (with f_81541b50, f_81532340, f_81519e90, f_81545820) | write | every frame | game | as above | 28 |
| `f_815640c0` | font and glyph memory: mapped and cleared | write | on set-up | game | as above | 99 |
| `font_glyph_tex_reset` 0x8152f4d0 | glyph texture: mapped address | write | on reset | game | as above | 19 |
| `f_8151c250` | texture clear or copy for a capture pane (with f_802f58e0, f_802f35a0) | GPU copy | per capture | game | as above | 226 |

## Textures and streaming

| Function | What memory | Access | How often | Owner now | Needed to connect it | Size |
|---|---|---|---|---|---|---|
| `texdata_copy_texels` 0x80798690 | texture's bytes into the heap | write | per load | game, with a patch | assets.c gives the texels from the store, no copy. Port the load itself | 78 |
| `texdata_rebind_copy` 0x807981f0 | texture moved by compaction | write | per move | game, with a patch | texdata.c replaces it | 64 |
| `texdata_rebind` 0x807982f0 | texture registered again after a move | descriptor | per move | game, with a patch | assets.c row inside; the rest is the game's | 229 |
| `texdata_write_texels` 0x809e9d60 | texels written by NVN (CPU textures: lut, primitive, noise, jpg) | write | once each | game | port (92); callers below | 92 |
| `f_809e7100` | a lut's texels | write | once | game | port | 44 |
| `f_809e9ed0` | a texture made from CPU texels | write | once | game | port | 112 |
| `texdata_init_jpg` 0x809ea090 | jpg decoded into a texture | write | once each | game | port | 549 |
| `agl_primitive_texture` 0x809e9300 | agl's primitive textures | write | once | game | port; libs' PrimitiveTexture is used by hr (not proven whole) | 657 |
| `terrain_tera_polish` 0x80d7e090 | terrain polish: writes tiles back | write | tool (guess) | game | leave or port | 421 |
| `terrain_tile_load` 0x80c17040 | terrain tile's texels | write | per tile | libs, not connected | tera_TileUpload.h; assets.c patches the copy. Hook it | 758 |
| `terrain_write_texels` 0x83a6d8f0 | terrain texels by NVN or buffer copy | write | per tile | game | declared "not ported" in tera_TileUpload.h | 234 |
| `texdata_cpu_copy_region` 0x8353d560 | region of a texture read and written (bake atlas; f_83b10e30, f_83b11030, f_83b11290) | read, write | per bake load | game | port | 245 |
| `sky_lut_copy` 0x80846070 | sky tables' texels from the file | write | per scene load | game, with a patch | sky_lut.c replaces the three copies; port | 159 |
| `f_8086ee30` | a texture's bytes (f_8086ee30, "countup") | write | not traced | game | trace it | 175 |
| `f_8093b340` | a texture with data (f_8093b340) | write | once (sky tables) | game | port | 345 |
| `tera_unit_textures_init` 0x8093e7c0 | 1x1 terrain textures cleared by the CPU | write | once | game, with a patch | tex_cpu.c replaces the fill | 260 |
| `rgba32f_targets_init` 0x80c553b0 | 1x1 targets cleared by the CPU | write | once | game, with a patch | tex_cpu.c replaces the fill | 396 |
| `texdata_water_volume_dummy` 0x80c5f1e0 | water volume's dummy texture | write | once | game | port | 252 |
| `f_80ddecc0` | star data (f_80ddecc0) | write | once | game | port | 335 |
| `movie_renderer_copy_frame` 0x83b82250 | movie frame copied into textures | GPU copy | every movie frame | game | movie player: port last | 121 |
| `f_83560df0` | screen shot read | read | on demand | game | port | 402 |
| `gfx_copy_buffer_to_texture` 0x812bda40 | noise texture copied from a buffer | GPU copy | once | game | port | 90 |

## Probes, bake records and other streamed storage

| Function | What memory | Access | How often | Owner now | Needed to connect it | Size |
|---|---|---|---|---|---|---|
| `probe_calc_stream_write` 0x806ad760 | probe stream values (16 bytes each) | write | every frame | game | port | 233 |
| `probe_bake_records_write` 0x80711820 | baked probe records | write | per loaded record block | game | port | 240 |
| `probe_calc_fields_write` 0x806ace20 | probe block's fields | write | every frame (guess) | game | port | 187 |
| `probe_storage_records_write` 0x80c4e880 | a storage's bake records | write | per load | game | port | 88 |
| `probe_storage_init` 0x80b16530 | probe storage zeroed | write | once a scene | game | port | 255 |
| `gpu_calc_block_create` 0x80c5c5a0 | 150 MB probe block made and filled | write | once a scene | libs, not connected | `LightProbeStorage::Create`; hook it | 1082 |
| `cull_task_block_fill` 0x80cb2a40 | foliage task blocks | write | once a scene | libs, not connected | `Fill` (gsys_Foliage.h:523); hook it | 414 |
| `cull_task_block_create` 0x80c5da90 | the same blocks made | write | once a scene | libs, not connected | `CreateTaskBlocks`; hook it | 743 |
| `foliage_grid_block_fill` 0x80c63e70 | foliage grid record (with f_80c642c0) | write | per file | game | libs describes the record only; port | 274 |
| `cull_address_block_create` 0x80c64650 | a block that holds a GPU address | write | once | game | port; if the address is lost no grass is drawn | 320 |
| `vegetation_shootbranch_params` 0x80cabe50 | foliage parameter blocks (with f_80caf250, 80cb3c40, 80cb56e0) | write | once a scene | libs, not connected | gsys_FoliageParam.cpp; hook it | 1759 |
| `vegetation_shoot_param_pack` 0x80cb14e0 | foliage shoot parameters | write | once a scene | game | not named in libs; port | 710 |
| `cull_scene_blocks_init` 0x80c62260 | a scene's GPU cull blocks | write | once a scene | game | port | 1287 |
| `vegetation_res_lists_load` 0x82c24db0 | foliage resource lists, 12394 instructions | write | once a scene | game | port | 12394 |
| `f_80b19360` | a storage's values (f_80b19360) | write | not traced | game | trace it | 364 |
| `f_8069c900` | bkdat.byaml: blocks and textures | write | on load | game | port | 472 |

## GPU work recorded by the game that fills memory (indirect arguments, reports, copies)

| Function | What memory | Access | How often | Owner now | Needed to connect it | Size |
|---|---|---|---|---|---|---|
| `cull_grass_cut_dispatch` 0x80582be0 | grass cut dispatch | GPU write | every frame | libs | – | 354 |
| `cull_gpu_dispatch` 0x80364080 | probe points' dispatch; constants written by the CPU | write | every frame | libs | – | 649 |
| `light_visibility_pass` 0x80658660 | light visibility counters | GPU write | every frame | libs | – | 2655 |
| `cull_dispatch_lists` 0x80583e70 | gather lists | GPU write | every frame | libs | – | 663 |
| `f_80078490` | occlusion reports of queue items by 250 functions in item tables (ReportCounter 267 and ResetCounter 249 functions) | GPU write | every frame | not proven | libs' job recorder has them as one template. That no table call is left is not proven here | 218 |
| `dynres_gpu_timestamps` 0x8074b190 | dynamic resolution time stamps | GPU write | every frame with timing on | game | port | 182 |
| `frame_head_begin` 0x80665980 | frame head: time stamps, command memory | GPU write, command memory | every frame | game | port | 970 |
| `layer_list_record_b` 0x8007ad40 | long layer list: begin, time stamps, command memory | GPU write, command memory | every frame | libs, not connected | `agl_LayerList.cpp`; the views agent has it | 350 |
| `layer_list_end_b` 0x8007da20 | layer list's end, flush of command memory | flush | every frame | libs, not connected | `agl_LayerList.cpp`; the views agent has it | 163 |
| `f_834c0660` | command memory of heads and compute lists | command memory | every frame | game | port with frame_head_begin | 341 |
| `agl_cmdbuf_begin` 0x804581b0 | command memory of other agl lists | command memory | not traced | game | port | 121 |
| `f_812bd510` | nn::gfx command memory call-back | command memory | effects' one-shot lists | game | port | 51 |
| `shader_uniform_block_bind` 0x809f11e0 | inline block updates (UpdateUniformBuffer) by the game's remaining draws: 809f1bf0, 809f1e80, 809f0b30, 8093a160, 80698e20, 831e29a0 and its family | GPU write | per draw | not proven | goes with the draws; callers inside replaced passes run as libs' | 109 |
| `f_80a25570` | line drawing, 8 updates | GPU write | not seen | game | see f_8360f9a0 | 1999 |
| `f_8084ef80` | cube updates (with 8025ece0, 83556710) | GPU write | per cube | not proven | named in agl_CubeTarget.cpp; their callers were not proven replaced | 523 |
| `foliage_blade_draw` 0x801a3d00 | foliage draws with indirect counts (14 functions, by pointer) | GPU read | every frame | game | the counts are read by the GPU. Item draws are called through tables: not proven which are libs' | 228 |
| `f_8353aa30` | indirect dispatch of the line drawing | GPU read | not seen | game | see f_8360f9a0 | 65 |

## Submits, fences, waits (they decide when memory may be touched)

| Function | What memory | Access | How often | Owner now | Needed to connect it | Size |
|---|---|---|---|---|---|---|
| `frame_end_wait_and_gate` 0x8042cd20 | waits for the last frame's fence, opens the gate | wait | every frame | game | port | 184 |
| `frame_gate_primary` 0x802eb390 | the CPU gate's list (event, time stamp) | GPU write | every frame | game | port | 135 |
| `frame_submit_queues` 0x80527f00 | submits (with f_80527e90) | submit | every frame | game | port | 306 |
| `frame_present_submit` 0x805902c0 | last submit and fence of the frame | submit | every frame | game | port | 167 |
| `job_gpu_sync` 0x8007de00 | submit and wait in the middle of a list | submit, wait, flush | 3 a frame | game | libs calls it as the game's; port | 251 |
| `frame_list_end_submit` 0x806668b0 | end, submit, fence, wait of the frame's lists | submit, wait | every frame | game | libs calls it as the game's; port | 282 |
| `holder_submit` 0x834c0540 | a holder's submit (with 835397a0, 83539880) | submit | every frame | game | libs calls them as the game's; port | 70 |
| `f_80547fc0` | sync wait and queue finish | wait | present and end | game | port | 253 |

## Descriptor pools

| Function | What memory | Access | How often | Owner now | Needed to connect it | Size |
|---|---|---|---|---|---|---|
| `desc_pools_create` 0x80966440 | makes the texture and sampler pools | create | once | game | port | 161 |
| `desc_register_texture` 0x80064920 | texture registered | write | per texture | libs | – | 179 |
| `f_80064c30` | a texture's registration in another path (from f_8353d410) | write | not traced | game | port (670); libs has the parts | 670 |
| `desc_reregister` 0x800634b0 | texture view registered again | write | per change | libs | – | 818 |
| `desc_register_view` 0x834bf750 | texture view registered | write | per new view | libs | – | 150 |
| `sampler_desc_register` 0x802a6e80 | sampler registered | write | per new sampler | libs | – | 197 |
| `f_82109910` | movie network's textures (82104d20, 821057e0, 82105e20, 82109c10, 82108500) | write | per movie | game | movie.c plays without this network | 189 |
| `f_8348fcc0` | the frame work's textures | write | once | game | port | 249 |

## Memory pools: made, mapped, freed

| Function | What memory | Access | How often | Owner now | Needed to connect it | Size |
|---|---|---|---|---|---|---|
| `gpu_pool_create` 0x809de920 | all pools of the GPU heap (4,574 of them) | create, map | on load | game, with a patch | pools.c gives the role; port | 733 |
| `ubo_heap_block_alloc` 0x8005e7c0 | block out of the GPU heap (with 80522050, 834be840, 834bbc80) | create | on load | game, with a patch | agl_GPUMemBlock.h describes the block; the allocator is not ported | 131 |
| `agl_memory_pool_create` 0x80f6c9d0 | agl's pools: texture heap, terrain, 'ForResourceG' | create, map | on load | game, with a patch | pools.c gives the role | 119 |
| `gfx_memory_pool_init` 0x80792e30 | nn::gfx pools: files in place, effects, fonts | create | on load | game, with a patch | pools.c gives the role | 39 |
| `sead_device_queue_pools` 0x80f69040 | queue's, display's and event's pools; buffers mapped | create, map | once | game, with a patch | pools.c gives the role | 577 |
| `dta_alloc` 0x8005ed00 | transient textures' pools grow | create | rare | libs | – | 3967 |
| `dta_virtual_pool_create` 0x811c9ba0 | transient textures' virtual pool | create | once | game, with a patch | pools.c gives the role; called by dta_pool_record_create, which libs calls as the game's | 151 |
| `dta_pool_record_create` 0x80c49380 | transient textures' memory record | create | rare | game, with a patch | libs calls it as the game's; port | 166 |
| `display_buffers_pool_init` 0x8114e4f0 | display buffers | create | once | game, with a patch | pools.c gives the role | 335 |
| `gfx_shader_initialize` 0x812c42c0 | shader memory (with 812c3d60, 80b65f00) | create, write | per program file | game, with a patch | pools.c gives the role; libs makes programs through spine_program_create, the pool is the game's | 778 |
| `ndsr_network_setup` 0x80f71a00 | upscaler network's memory | create, map, flush | once per network | game, with a patch | ndsr.c and pools.c | 629 |
| `ndve_programs_init_b` 0x82105e20 | movie network's memory (82104d20, 8210aae0, 8210a8c0, 82108500) | create, map | per movie | game, with a patch | movie.c: not used | 312 |
| `f_8093f4e0` | pools freed (23 functions call nvnMemoryPoolFinalize; 80522050, 8079cb90, 80b5b7a0 and others) | free | on unload | game | goes with the makers | 84 |
| `gfx_buffer_map` 0x800a8df0 | the shared buffer map (44 callers: all in the rows above) | map | per write | game | goes with its callers | 5 |

## Left over from the scan

| Function | What memory | Access | How often | Owner now | Needed to connect it | Size |
|---|---|---|---|---|---|---|
| `pass_local_shadow` 0x80255be0 | local shadow maps' draws, one flush | GPU write, flush | every frame with such lights | not proven | libs has the parts (gsys_LocalShadow.h); its caller f_8065fe30 is called by pass_scene_pipeline_entry, for which no caller was found | 5961 |
| `f_8065fe30` | a flush (f_8065fe30) | flush | see the row above | not proven | the same | 120 |
| `pass_fog_half_depth` 0x80289590 | fog's half depth copy | GPU copy | every frame | not proven | libs has it (`gsys_FogPrepass.cpp`); also called from f_8065fe30 | 834 |
| `layer_list_begin_unused` 0x8007b520 | a list begun and never submitted | command memory | every frame | game | drop | 764 |
| `occlusion_query_alloc` 0x805224d0 | occlusion report memory | create, write | once per query set | libs, not connected | `QueryBlock::Allocate`; hook it | 270 |
| `tera_scene_init` 0x80a38800 | terrain scene's blocks | write | once a scene | game | port (remaining.md) | 1065 |
| `job_list_build_b` 0x80c7bd00 | job list's blocks | write | once a scene | game | port | 2420 |
| `ubo_view_env_blocks_create` 0x80c5b2b0 | environment blocks made | write | once a scene | libs, not connected | `CreateViewBlocks`; hook it | 1126 |
| `view_frustum_cluster_init` 0x80c5ea90 | light cluster's memory | write | once a view | libs, not connected | `ViewFrustumCluster::Create`; hook it | 378 |
| `cull_gpu_results_create` 0x80c612a0 | GPU cull result lists made | write | once a scene | game | port | 473 |
| `gpu_result_block_b_create` 0x80ece560 | small result blocks made | write | once | game | port | 156 |
| `f_803616d0` | task block's first contents | write | once a scene | libs, not connected | `InitFoliageTaskBlock`; hook it | 201 |
| `f_80c59d20` | gather lists made | write | once a scene | game | port | 216 |
| `gfx_immediate_end` 0x80bd2690 | immediate list's end | flush | per immediate list | game | port | 128 |
| `f_80c4dda0` | display list copied into GPU memory | read, write | once | game | port | 86 |
| `f_80c51190` | events of the queues | create | once | game | port | 507 |
| `model_bounds_get` 0x80ba37a0 | model bounds: maps a buffer to read vertices' bounds (guess) | read | per query | game | game logic asks for it; stays | 3444 |
| `f_8356dec0` | a virtual of 334 instructions with one flush | write | not traced | game | trace it | 334 |
| `f_80675cf0` | a flush, from f_80675400 | write | not traced | game | trace it | 178 |
| `f_803636c0` | a virtual of 60 instructions with a flush | write | not traced | game | trace it | 60 |
| `f_809f4b20` | inline block updates | GPU write | not traced | game | trace it | 300 |
| `f_8353c3a0` | texture copies (8353c3a0, 8353c530, 8348fc10) | GPU copy | per pass | game | libs' passes have their own; remaining callers not traced | 98 |
| `occl_gating_c` 0x83607e80 | conditional indirect draw (with 83607f60, 256 table callers) | GPU read | per queue item | not proven | libs' job recorder has it as a template | 47 |

## Functions found by the scan, without a row of their own

These belong to a row above: a caller of a reader, a shared helper, a pool's end, or a draw with indirect counts.

- **Game's:** f_80074b60, dynres_ratio_listener 0x80076e60, dynres_update 0x8007c120, job_scheduler 0x8007fe60, job_scheduler_virtual 0x80083960, job_calc_runner 0x800998a0, gfx_buffer_flush_cached 0x800a9510, vbuf_dynamic_map 0x80105e80, foliage_draw_leaf_near 0x801a4090, mesh_drawer_a 0x801a43e0, mesh_drawer_b 0x801a46a0, foliage_draw_stalk 0x801a4a30, foliage_low_tree_impostor_draw 0x801a60f0, foliage_ornament_impostor_draw 0x801a6410, foliage_low_tree_shootleaf_impostor_draw 0x801a6720, f_8021d560, dynres_a 0x8034dac0, lyr_hook_30_gpu_timing 0x80350b40, dynres_state_forward 0x80352340, gpu_result_block_b_read_all 0x80706610, occl_query_job 0x808251a0, f_80825710, model_instance_elements_init 0x80827cd0, f_80904f10, f_80904fa0, agl_index_buffer_setup 0x8090ca10, gpu_storage_cpu_flush 0x8093d130, f_8093dda0, f_8093e030, f_8093e420, f_8093f0c0, f_8093f2d0, f_8093f380, f_8093f430, f_8093f940, f_80941d60, texdata_cpu_lut_copy_out 0x809e70a0, f_809e9d50, f_809eb1a0, f_809f43b0, tera_ground_height 0x80a3c690, texdata_serialize_jpg 0x80bd1d00, agl_span_invalidate 0x80c4df00, f_80c4df80, f_80c4e1d0, f_80f6cbb0, f_812ab570, f_812bccf0, vfx_ring_buffer_flush 0x812bcd00, gfx_buffer_invalidate_cached 0x812bd450, f_812bd6d0, f_812bd6f0, gfx_memory_pool_map 0x812be240, f_812c3cc0, f_812c3d40, gfx_shader_finalize 0x812c4f00, f_81501f60, ndve_destroy 0x821056f0, f_82106300, f_8210ad50, f_82c01010, foliage_forest_draw 0x82c01af0, mesh_drawer_culled_b 0x82c024f0, mesh_drawer_culled_a 0x82c02bc0, mesh_drawer_gather_b 0x82c03470, mesh_drawer_gather_a 0x82c039c0, f_831e2b50, f_831e2d10, f_831f25a0, f_831f4600, f_83490800, f_834c0030, f_834c3b40, f_834c5a00, ubo_object_invalidate 0x8351cef0, texdata_serialize_tga 0x8353da20, texdata_serialize_png 0x8353dd60, f_83540a00, cull_query_rotate 0x8366cb40, cull_query_rotate_pair 0x8366cdc0, tera_ground_material 0x83a6b480, terrain_polish_readback 0x83a6d170.
- **Run as libs' code:** dta_resize_a 0x80064180, dta_alloc_b 0x80065b10, texview_mip_chain_register 0x800662e0, layer_list_record_post 0x8006cd60, render_job_record 0x80084de0, f_8025e280, f_8025e4d0, pass_env_cubemap 0x8025fee0, draw_set_render_targets 0x80265760, pass_bloom_blur 0x80267200, pass_bloom_detect 0x8026a9e0, pass_smaa_edge 0x80271be0, f_80276210, pass_dof 0x80280270, f_80286580, f_8028fd90, agl_quad_texture_draw 0x8028ffc0, f_80298d10, shading_rate_draw 0x802a81e0, ubo_ring_16mb 0x802a8fc0, pass_scene_pipeline 0x80660320, frame_compute_list_begin 0x806650d0, pass_soft_edge_depth 0x80666d20, pass_scene_depth_helper 0x806790d0, vegetation_mesh_placement 0x808833e0, f_80947380, pass_copy_target 0x809edb50, dof_vignetting_set 0x80c73380, f_80ce3570, smaa_ndsr_blend_dispatch 0x81503720, f_834bf140, f_834bf300.

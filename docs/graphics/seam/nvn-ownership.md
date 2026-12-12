# Who calls NVN, and how to take it over in whole sections

**NVN** is the console's graphics API. The goal: no game function calls NVN any more, the 2D user interface included. Our
code (libs) then owns all memory the GPU uses, every upload, and every read of GPU results.

- **Counted by `ounce nvn oot`** from the image and libs' side of the boundary, joined with the coverage runs (how:
  [below](#how-it-is-counted)). Refreshed at `e820cda1f` (the first count, at `c7ce5de32`, was read by hand).
- **Every function left is in [nvn-ownership.tsv](nvn-ownership.tsv)**: address, name, NVN procs, size, callers, pointers,
  owner, section, the tests in which it called NVN, and why we think libs has it. `ounce nvn oot --write` rewrites it;
  the section and evidence columns are people's and are kept by address. This page lists sections only.
- **Sizes** are instructions of the game's functions. They measure work roughly.
- **"(guess)"** and **"not proven"** mean what they say.

## What is left

627 game functions (288,633 instructions) still name an NVN proc and may run as the game's. 360 of them (158,203) are
libs' by the first count's reading (`libs (first count)`: reached only through listeners and tables that libs answers
itself, which the walk cannot follow) and called no NVN proc in any coverage run. That leaves **267 functions
(130,430 instructions)**: 189 the game's, 13 more that libs calls as the game's, 7 that libs hooks or wraps (their body
still runs), 17 with libs code that is not connected, 41 partly (some known callers are libs', others the game's or a
pointer).

**99 of them (80,174 instructions) called NVN in the thirteen tests' coverage runs** (`ounce coverage oot`). The other
168 were not seen: dead, or reached in scenes the tests do not play (saves, other maps, menus the tests do not open).

- The movie upscale network ("NDVE"): its one way in is `movie_player_renderer_init`'s branch for a player that holds an
  NDVE resource, which `hrhost/game_movie.h`'s wrap of `movie_module_play` keeps from being taken
  ([nvn-cuts.tsv](nvn-cuts.tsv) has the proof). 25 of its 46 functions (4,105 instructions) are out of the count; the 21
  compute kernels left (12,161) are reached only through the network object's table of kernel types (the object's
  vtable 0x84948c18 is named only by `ndve_network_build` and `f_82105ad0`, both behind that branch), which the walk
  cannot follow. No coverage run called any of them.
- `nvn_procs_load`, 5,153: one long list that looks up the 735 function addresses.
- Found by the runs only (the walk saw no proc; procs marked `(run)`): 25 functions, most of them the shape and model
  block writers that map a buffer (`nvnBufferMap`) through a wrapper they call, and `nvn_procs_load`.

The runs also corrected the first count: the 3D scene's phases (`pass_scene_pipeline`) run as the game's whenever libs'
listener does not answer (an event that is not a view's: the menus' scene), and with them `pass_local_shadow` (S),
`pass_reduce_prepass`, `pass_fog_half_depth` and `f_8065fe30`, in `kokiri_menu` and `options_menu`.
`pass_copy_color_buffer` runs as the game's while a capture runs (the warps).

Memory pools, the texture heap, shader programs, the boot and the movie are the game's. Recording, submits, the present
and the window are libs'.

## The sections

A **section** is an object or class with its memory, update, upload, recording and read-back. It can be replaced in one
go. The counts are functions / instructions left in the TSV (without `libs (first count)`), and of them those that
called NVN in a coverage run.

| Section | Left | Called NVN in a test | TSV section |
|---|---|---|---|
| A. Submit, waits, command memory | 1 / 63 | 0 / 0 | submit |
| B. Present, window, display buffers | – | – | – |
| C. Resolution and GPU timing | – | – | – |
| D. View, environment and light blocks | 3 / 822 | 0 / 0 | views |
| E. Foliage and the GPU cull lists | 1 / 177 | 0 / 0 | foliage |
| F. Terrain | 1 / 421 | 0 / 0 | terrain |
| G. Effects (Vfx3) | – | – | – |
| H. CPU cull and occlusion queries | 15 / 21,680 | 3 / 16,334 | cull |
| I. Models, skeletons, instances | 17 / 24,783 | 13 / 21,976 | models |
| J. Shape lists recorded ahead | 16 / 12,837 | 13 / 12,155 | shape lists |
| K. Vertex and index data | 6 / 701 | 6 / 701 | mesh data |
| L. Uniform and storage block helpers | – | – | – |
| M. Memory pools and heaps | 22 / 2,844 | 6 / 1,067 | pools |
| N. Descriptor pools, texture views, samplers | 16 / 1,817 | 7 / 624 | descriptors |
| O. Shader programs | 6 / 1,580 | 5 / 1,546 | programs |
| P. Textures: load, streaming, texel writes | 14 / 2,221 | 10 / 1,852 | textures |
| Q. Water, fluid, fog and sky | 4 / 3,714 | 3 / 983 | water and sky |
| R. Light probes and bake records | 7 / 2,386 | 7 / 2,386 | probes |
| S. Local shadows | 2 / 6,200 | 1 / 5,961 | shadows |
| T. 2D: layouts, text, HUD | – | – | – |
| U. Leftover draws and draw helpers | 79 / 24,803 | 11 / 5,594 | leftover draws |
| V. Upscaler network (NDSR) | 15 / 2,414 | 4 / 995 | upscaler |
| W. Movie drawing | 21 / 12,161 | 0 / 0 | movie |
| X. Save picture and captures | – | – | – |
| Y. Device, queues, boot | 24 / 9,018 | 10 / 8,000 | boot |

### A. Submit, waits and command memory
Done: the frame's submits, fence, gate, list ends and command memory are libs' (`libs/src/agl/agl_GpuJobs.cpp`,
`games/oot/patches/frame_submit.c`). Left: the water's wait inside a job (`job_sync_water_wait`); the foliage's two wait drawers
(`foliage_culling_wait_draw`, `foliage_placement_wait_draw`) are libs' (E).
- **The wait decides when the next frame may write memory.** A wrong wait breaks memory rarely and far from the cause.
  **Test:** long play, scene changes, 30/60/unlocked rate, low memory.
- `frame_proc_calc` is in the same function table as `frame_proc_draw` (0x84c168a0..0x84c16910) and stays the game's.

### B. Present, window, display buffers
Done: `frame_wait_present_acquire`, `frame_queue_present`, the window's re-creation and its buffers are libs'
(`frame_submit.c`, `pools.c`). **Test:** resize, full screen, HDR formats, docked and handheld sizes, suspend.

### C. Resolution and GPU timing
Done: the "Perf" layer item that writes the time stamps (`dynres_gpu_timestamps`, `perf_item_draw`, with the slot
textures and blocks it binds, `f_8074b560`, `f_8074b820`), the frame's read of them (`gpu_times_update`:
`libs/src/gsys/gsys_DynamicResolution.cpp`) and the camera alpha renderer's read-back
(`dynres_gpu_timing_read`: `CameraAlphaRenderer::ReadResults`, `gsys_CameraAlphaRenderer.cpp`). The scale's
decision is libs' (`dynres_config_update`, `scene_resolution_update` are hooked).
- **Who reads the times:** `gpu_times_update` keeps, for the two last frames, the GPU's microseconds and their share of a
  60 fps frame, and a ring of samples. libs' `ResolutionControl` reads the share (`times[0]`); the game's
  `f_807f6960` (dynamic resolution's update) reads it too. The values are the host GPU's time, as the renderer writes
  the time stamps (`vk_query.cpp`): what the game sees is what a console's GPU would report for the same work, at the
  host's speed.
- `dynres_gpu_timing_read` is misnamed: it reads the pixels the camera alpha compute counted, two frames back, and
  sets each colour item's coverage (item +0x9c, 0 to 1). Twin: same in kokiri and hyrule_field (12 samples each).
- The colour reduction the item can start is not in the renderer (NVN's ColorReduction procs): libs stops there
  (`DEVIATION(color-reduction)`); no test reaches it.

### D. View, environment and light blocks
- **Done:** the per-view and environment blocks (`frame_spine_blocks.c`), the depth grid and its write into the
  occlusion data (`depth_grid_camera_write`), light visibility and exposure read-backs, the blocks' making
  (`ubo_view_env_blocks_create`, `view_frustum_cluster_init`), the depth picks' making
  (`gpu_result_block_b_create`; these three checked by hashing what each call leaves against a build of the game's,
  the twin cannot sample a body that allocates), the G-buffer merge block (`gbuffer_merge_block_write`), the depth
  picks' read (`gpu_result_block_b_read`), the shape items' view blocks (`shape_item_view_blocks_write`, a virtual
  of four shape item tables behind a sead run-time cast) and the block holders' flushes (`block_holder_flush`,
  `block_holder_item_flush`, `block_holder_job_run`: no test reaches them, twinned through a harness) (libs'
  functions, `GUEST_REPLACE`).
- **Left:** `f_807ce630` (debug only, 480 instructions: a view's debug settings, its colours and a callback per
  record; libs has no port of it), `f_8067c560` (deferred texture binds of the occlusion grid's job, writing NVN
  commands into the command memory itself) and `local_shadow_handle_write` (S's).
- **Game logic:** the environment values come in from the world manager; that update stays with the game for now.
  **Test:** block bytes against the game's, in frozen scenes; underground, rain, night (a night variant of
  kokiri_outdoor, its scenario's `time 22`, is not a test yet: its overlay path through its own golden folder,
  `{golden}/../kokiri_outdoor/overlay`, does not resolve before that folder exists, so its first run booted to the
  title, 16 draws a frame).

### E. Foliage and the GPU cull lists
- **Done:** the frame (`cull_frame_begin` → `FoliageCullContext::BeginFrame`, a `GUEST_REPLACE`):
  lists, gather, reset, context blocks, the grass cut, and the dispatches.
- **Done, the kinds' draws** (`gsys_FoliageDraws.h`): the 16 drawer classes' virtual +0x58 (kinds 0..15 of
  `foliage_drawer_create`: `foliage_leaf_draw`, `foliage_draw_leaf_near`, `foliage_blade_draw`, `foliage_draw_stalk`,
  the three impostors, `foliage_moss_draw`, `foliage_frost_draw`, `foliage_turf_draw`, `foliage_turf1_draw`,
  `foliage_flower_draw`, `foliage_stone_draw`, `foliage_forest_draw`, and the two waits of A) are `FoliageDrawer`'s and
  `FoliageTurfDrawer`'s, with the six helpers they share: `foliage_mesh_item_bind` (was `f_801a7a60`, 1,625),
  `foliage_mesh_uniform_bind` (970), `foliage_mesh_storage_list_bind` (995), `foliage_mesh_storage_bind` (1,025),
  `foliage_mesh_textures_bind` (250), `foliage_mesh_tasks_draw` (68). Twinned through a harness (the delegate's gate
  left to the game, so the classes' slots run through their labels; the helpers called through their labels; the frost,
  which no test draws, called after each moss draw): hyrule_field, 6 of 6 the same each; the two waits 4 of 6, the other
  two a job's WaitEvent and Barrier that libs keeps for the list that calls the job ([twin](../../twin.md#known-differences)).
- **Done, the load's blocks** (`gsys_FoliageTaskBlock.cpp`): the unit records' task blocks (`cull_task_block_create`,
  `cull_task_block_fill`, with `f_803616d0` inlined as the game's is), the grids' (`foliage_grid_block_fill`,
  `cull_address_block_create`), the draw lists' arguments (`cull_draw_list_args_init`, was `f_80c642c0`), the mesh
  placements' results (`cull_gpu_results_create`) and the gather lists' counters (`cull_gather_counters_init`, was
  `f_80c59d20`). The twin samples the last two (the same); the others allocate from a pool, so the hash harness of
  docs/twin.md compared every block they leave against a build of the base, through both loads of
  `hyrule_field_reenter`: the same. And the shoot branches' parameters (`vegetation_shootbranch_params` →
  `VegetationManager::UpdateShootBranchParams`; twin: the same, it runs once per load).
- **Done, the scene's load:** `cull_scene_blocks_init` → `FoliageScene::Load` (`GUEST_REPLACE`; the six stage flag
  getters and the two file loads stay the game's, `GUEST_CALL`s). The twin cannot run it (the file loads wait); a hash
  of what it leaves (the scene's state, the unit and grid records, the eight state lists and their blocks' contents, the
  stage resource's references) matched a build of the base through the four loads of `hyrule_field_reenter`.
- **Done, the load:** `vegetation_res_lists_load` → `VegetationManager::LoadResLists` (`gsys_FoliageResLists.cpp`,
  `GUEST_REPLACE`, ported whole): the six texture tables, the six resource lists (one template), the seven parameter
  lists from the foliage pack (one template each for finding the files and giving them ids), the impostors' info files,
  then the fourteen blocks, the node trees and impostor info copied in, and `vegetation_shoot_param_pack`. The
  resource binding batch, the file lists, the texture tables' three steps, the asynchronous file request, the impostor
  info packer and the list classes' item getters stay the game's (`GUEST_CALL`s, labelled). The twin cannot run it
  (the file loads wait); a hash of what it leaves (every list's ids, hashes, resources and their counts, the texture
  tables, the six resource lists, the fourteen blocks' layouts, the node tree block's contents, the drawn impostors, the
  leaf slots) matched a build of the base through `hyrule_field_reenter`, but for the node tree block's words the game
  never writes (the impostor info records' fourth words): they hold what the pool's memory held before, which differs
  between two runs of the base too.
- **Still the game's:** libs' other parameter packers (`UpdateShootLeafParams` and the rest of
  `gsys_FoliageParam.cpp`) are not connected. Left too, no test calls NVN in it: `f_82c201c0`, a debug dump of the
  mesh placements (`f_82c1f950`, behind debug flags).
- **Done, the list resets:** `cull_gpu_lists_reset` → `FoliageMeshObjects::ResetLists`, `cull_gpu_list_reset_one` →
  `FoliageCountedList::Reset`, `report_reader_b` → `FoliageMeshPlacement::ReadBack` (`GUEST_REPLACE`s; libs' frame
  calls them directly, so no game code does). `cull_lists.c`'s hook went: libs writes Vulkan's record layout itself
  (`DEVIATION(cull-list-vulkan-records)`). Checked against the listings; the twin samples nothing (no game caller).
- **Cut:** the load from `foliage_mgr_update`.
- **Game logic:** wind, contacts and the player come in; the grass cut goes out.
- **Patches:** none (`mesh_binds.c` and `job_sync.c`'s rows in the wait drawers went with the draws). **Test:** Hyrule
  Field turning and walking, cutting grass, leaving and entering (`hyrule_field`, `hyrule_field_grass_cut`,
  `hyrule_field_reenter`).
- **The load's cut:** `vegetation_res_lists_load` reads its files first (the six texture tables, the parameter lists,
  eight resource lists and their hash maps, to the three `f_8002f220` calls ending about 0x82c2cec0), then makes its GPU
  blocks from 0x82c2cf50 (`ubo_object_init` of the node tree, fourteen blocks' members and pools, the node trees copied
  in and flushed, `vegetation_shoot_param_pack`). One function cannot be cut at the boundary: it is ported whole (its
  eight list loads are one template), the file reads through the game's resource calls.

### F. Terrain
- **Done:** the drawer (`draw_deformable_model` → `tera::Drawable`), the normal maps, the view block and its frame
  values, the view update and the tile choice (`terrain_spine.c`).
- **Done before:** `tera_graphics_frame_blocks` (628, was `f_8068e390`: `tera::GraphicsConfig::WriteFrameBlocks`, slot
  +0x2a8 of `vt_stub_model_c`): the views' cascade blocks, the frame block, `tera_scene_frame_begin` and the scenes'
  view frames. `tera_scene_view_frame_write` (286) and `tera_scene_view_refresh` (536) are replaced whole (they were
  hooks). Twin: the frame step 6 of 6 the same in hyrule_field and kokiri_outdoor, the refresh 3 of 3; the view frame,
  which only the frame step calls, 6 of 6 in each with the frame step left to the game for the check.
- **Done last:** `tera_scene_init` (1,065: `tera::Scene::Init`; the game's `ubo_object_init` and
  `ubo_object_pool_alloc` still make the view blocks; no twin, the game's body makes a pool: the state it leaves hashed
  in both builds, the same in hyrule_field, kokiri and kokiri_outdoor but the pool serial), `tera_targets_end` (555,
  was `f_809f2f10`: `tera::DrawGlobals::EndTargets`; no test reaches it, twinned through a harness: 10 of 10, 6 with
  a stand-in), `texture_cpu_invalidate` (49, was `f_8353c2d0`: `agl::TextureData::InvalidateCpuCache`, the
  invalidate before `tera_ground_height` and `tera_ground_material` read texels; harness twin 11 of 11).
- **Done, texels:** `terrain_read_texels` / `terrain_write_texels` (235 / 234: `agl::ReadTexels`, `agl::WriteTexels`;
  callers `terrain_polish_readback`, `terrain_tile_load` and `terrain_tera_polish`, all on the direct path), with
  `agl_rm_pool_initialize`, `agl_rm_buffer_initialize`, `agl_rm_buffer_finalize` (were `f_834c0030`, `f_834c0050`,
  `f_834c00a0`: `agl::RenderManager`'s) and the copy list's begin and end (`gfx_immediate_context_begin`,
  `gfx_immediate_context_end`, whose only callers they were). The staging pool's role is declared by libs
  (`engine::BeginPoolRole`; its two pools.c rows and list_kinds.c's row of the copy list are gone). No test reaches
  them: twinned through a harness (8 normal maps' height textures, each path read, written back and read again): 5 of 5
  samples of each the same but the copy list's holder ([twin.md](../../twin.md#known-differences)), the copy paths among
  them; and the hashes of every read and the copy buffer count the same as the game's build's.
- **Done, occluder boxes:** `depth_grid_occluder_boxes_draw` (was `f_803b3eb0`, 86:
  `agl::DepthBufferEx::DrawOccluderBoxes`, a box a grid cell, depth tested). No test reaches it (its +0xc bit 5 is
  never set): twinned through a harness that set the two flags it asks for after the occlusion depth: 6 of 6 the same.
- **Done, mip chain:** `texture_mip_chain_draw` (532: `agl::record::DrawTextureLevels`, was the 2D case only, for
  the normal maps): each layer of each level, by the shape's program (2D, 3D, 2D array, cube, cube array; the four
  helpers `texture_mip_level_draw_3d` etc. are folded in). Twinned through a harness (the normal maps' call through
  the label, and textures of the four other shapes): 6 of 6 the same in hyrule_field, each shape among them.
- **Left (none ran in a test):** `terrain_tera_polish` (421). The grid's streams (`terrain_streams_create`) and `terrain_tile_load` are counted under mesh data. The polish
  functions look like tools (guess).
- **Game logic:** height and material queries (`tera_ground_height`, `tera_ground_material`) read texels.
  **Test:** Hyrule Field, Death Mountain, walking across tiles.

### G. Effects (Vfx3)
- **Done:** the system's init, sets, emitters, calc job, compute, and draws (`vfx_*.cpp`; `frame_spine.c`).
- **Done too:** the nn::gfx wrappers the effects and the game's other drawers call on their own command buffers
  (`gfx_bind_blend_state`, `gfx_bind_depth_state`, `vfx_emitter_ubo_write`, `gfx_bind_storage`, `draw_texture_handle`,
  `gfx_draw_arrays`, `gfx_draw_arrays_instanced`, `gfx_bind_colour_write_mask`: `nn::gfx::CommandBuffer`'s `...OfGame`),
  the state inits (`gfx_blend_state_init`, `gfx_depth_stencil_state_init`, `gfx_rasterizer_state_init`:
  `nn::gfx::InitializeState`) and `draw_state_depth` (`agl::record::ApplyDepth`). Twin: the inits and
  `draw_state_depth` the same in kokiri, hyrule_field and trail_warps, `draw_state_depth` in market and vfx_static too;
  no test calls the wrappers through the game (`test_gfx` checks them).
- **Done last:** `gsys_vfx_compute` (218: `gsys::VfxManager::DispatchCompute`, the effects' compute pass; libs calls
  it directly, so a twin samples nothing: every compute camera block hashed at the bind matched the game's in kokiri,
  kokiri_menu and hyrule_field), and `vfx_gsys_renderer_bind` (827, was `f_80105170`) with
  `vfx_gsys_renderer_polygon_state` (60, was `f_80105080`): `gsys::VfxSystemCallback::OnRendererBind` and
  `BindCascadeOffset`. libs' callback takes over the game's object and table, so the game's slot is never called and no
  twin is possible. Earlier: `vfx_resource_load` (libs has the `Resource` load) and the renderers' buffers
  (`f_81298aa0`).
- **Game logic:** ELink starts and ends sets and gives transforms. Collision rays go to the physics.
- **Risk:** large: random numbers must match. **Test:** fire, rain, boss scenes, menus with effects.

### H. CPU cull and occlusion queries
- **Owns:** the shapes' visibility words, query memory (a ring), the item lists. Job scratch 16.5 MB (`job_list_build_b`).
- **Done:** the query reports' read (`cull_query_result_read`), the cull's query blocks (`cull_query_block_alloc`) and an
  instance's own query (`occlusion_query_alloc`, its GPU memory block made as the game inlines it) (libs' functions,
  `GUEST_REPLACE`; the two allocations twinned, `occlusion_query_alloc`'s first 1048 calls of hyrule_field also hashed
  against a wrap of the game's body).
- **libs has:** almost all (`gsys_ShapeCull`, `gsys_ModelViews`, `gsys_ShapeOcclusionQuery`, `gsys_RenderPipelineCreate`),
  not connected. `cull_cpu_shapes` alone is 12,451. The three left that called NVN in the tests
  (`cull_cpu_shapes`, `cull_cpu_occlusion_reader`, `cull_instances_view_e111`) reach it through what they inline
  (the query blocks' buffer set-up, the query reads' invalidates, the LOD flushes): connecting the cull's template
  bodies (`CallModelInstancesView`) takes them.
- **Cut:** `job_calc_runner`'s calls and `cull_population_worker`; tables 0x84c2f838 and 0x84c30038 (the cull's variants).
- **Game logic:** it asks whether models are visible (answers.md). **Risk:** largest single step. **Test:** every scene;
  frozen comparison of the lists.

### I. Models, skeletons, instances
- **Owns:** shape, skeleton, material and instance blocks (0.55 to 0.97 MB bound).
- **Game:** `model_prev_transform_write` 7,315 and `actor_model_calc` 6,234 with `f_800cc4b0` 1,304. The second mixes
  game logic and GPU writes. **The cut is unclear here**: either split the write off, or let the actor write a CPU copy
  that libs uploads.
- **libs has:** `gsys_Model*.cpp`, `g3d_*.cpp`, `game_PreActor*.cpp`, not connected.
- **Game logic:** bone matrices, ModelUnit calls (models.md). **Test:** animated actors, many instances, loads and unloads.

### J. Shape lists recorded ahead
- **Owns:** command lists of shapes, made once and called often, with their memory.
- **Functions:** `shape_list_build_material` 7,564, `shape_list_build_instance` 2,181, three scratch makers.
- **libs has:** the calls of these lists, not the makers. If libs' recorder draws the shapes directly, **the makers can be
  dropped**; this costs recording time. **Cut:** `shape_list_draw_driver`, `shape_material_list_driver`, `cull_cpu_shapes`
  and `f_835b8550`. **Game logic:** none found.

### K, L, M, N, O: what everything stands on
| | Owns | libs has | Cut | Game side |
|---|---|---|---|---|
| K. Vertex and index data | terrain streams, agl's primitive shapes | `agl_PrimitiveShape` (box, cylinder, two arrays), `tera_GridMesh` | `agl_index_buffer_setup` (19 callers), `f_80906bd0` (23) | none |
| L. Block helpers | each block's buffers | `agl_UniformBlock`, `agl_UniformBlockAlloc`, `agl_UniformRing`, `agl_MappedRange`, `gfx_Memory`: the buffers' map, flush, address and alignment, the blocks' flush, buffers, binds, barriers and ends (`ubo_object_finalize`), the vertex buffers', index streams', occlusion queries' and timestamp sets' ends, the dynamic uniform block's buffer | none left (libs' own `UniformBlock::AllocateMemory` is gone: its callers use the game's `ubo_object_pool_alloc`; the dynamic uniform block's buffer, which the twin cannot sample, hash-checked against the game's body) | game blocks use them too: libs' code is theirs |
| M. Pools and heaps | 4,574 heap pools; TextureHeap 2,400 + 32 MB; transient targets 305 MB on the console, at least 512 MB here; agl's allocator 8 MB | `agl_GPUMemBlock` (libs): a pool's making (`agl_memory_pool_init`), a block's set-up with its flush and heap link (`gpu_mem_block_set_up`), a block's own pool's end (`gpu_mem_block_own_pool_free`) agl's pool wrapper (`agl_memory_pool_create`, its Shared role with it), a heap block's making (`ubo_heap_block_alloc`, its Heap role with it), a block's memory (`ubo_object_block_alloc`), its free, release and destructor (`gpu_mem_block_free`, `gfx_memory_pool_finalize_b`, `agl_memory_pool_destruct`) | `gpu_pool_create` 733 (10 arguments, 2 on the stack; libs calls it as the game's), the heap groups' lock, free and removal (`gpu_pool_group_lock`, `gpu_pool_group_block_free`, `gpu_pool_group_remove_empty`), `gpu_mem_block_new` (34 callers) | the game's heaps own the address ranges; `pools.c` gives the other roles |
| N. Descriptors, views, samplers | the texture and sampler pools | registration (hooked) | `desc_pools_create` 161 (a virtual of sead's graphics class) | UI shaders hold texture and sampler ids, so ids must stay |
| O. Shader programs | shader memory of each file | program creation (hooked) | `gfx_shader_initialize` 778, `shader_sharcb_load` 197, `sharcb_programs_build` 349 | files stay the game's |

Many functions call L and M. The function at the bottom is easy to replace early, with the same arguments; the
*state* (who holds which block) moves with each user. **Test:** scene changes over an hour, memory numbers in the log,
unloads.

### P. Textures
- **Owns:** the texture heap's contents: loads, moves (compaction), replacements, aliases, CPU-made tables.
- **libs has:** names, requests, retries, rollback (`agl_Tex*.cpp`); no load. **Cut:** `texdata_create` / `texdata_destroy` /
  `texdata_frame_update`, and `texres_request` for game logic.
- **Patches:** `assets.c`, `texdata.c`, `tex_dedup.c`, `tex_cpu.c`, `sky_lut.c`. They feed our texture store, so their
  work moves into libs. **Test:** Market, fast travel, the texture budget, `debug.nodata`.

### Q. Water, fluid, fog and sky
Done: the passes and the blocks. Left: `sky_bake_on_demand` 2,731 (one caller, a gate libs calls), `sky_model_draw`,
`sky_lut_copy` (patched by `sky_lut.c`). **Test:** Zora's Domain, Water Temple, rain, dawn.

### R. Light probes and bake records
- **Owns:** the 150 MB probe block (116 MB zeroed, 35 MB of constants), the bake records (0x580020 bytes).
- **libs has:** `LightProbeStorage::Create`, `gsys_ProbeStream`, `gsys_Bake*`. **Game:** the value writers (`probe_calc_*`,
  `probe_bake_records_write`), `f_835a4e60` 553 (capture). **Cut:** `probe_calc_block_init`, `bake_records_register`,
  `probe_calc_stream_gate`. **Game logic:** none found.

### S. Local shadows
`pass_local_shadow` 5,961 and its caller `f_8065fe30` (in U now). libs has the whole pass
(`LocalShadowManager::DrawShadows`), and runs it for a view's event. For any other event of the scene's phases libs'
listener does not answer (`gsys_PipelineListener.cpp`) and the game's `pass_scene_pipeline` runs, `pass_local_shadow`
with it: the coverage runs see it in `kokiri_menu` and `options_menu`.

### T. 2D: layouts, text, HUD
- **Done:** the layout draw (`f_802f3ae0`, the 2D layer's draw slot), the panes' constants, the glyph textures
  (`games/oot/patches/ui_spine.c`, `libs/src/ui2d`).
- **Done too:** the nn::gfx wrappers the 2D's pane draws call (`gfx_bind_polygon_state`, `gfx_bind_program`,
  `gfx_query_begin`, `gfx_query_end`, `gfx_write_timestamp`: `nn::gfx::CommandBuffer`'s `...OfGame`, `BeginQuery`,
  `EndQuery`, `WriteTimestamp`). No test reaches them, and none can: their 2D callers (`ui_text_draw`,
  `ui_picture_draw`, `ui_capture_draw` and a pane's draw) lie under `ui_layout_draw`, which libs replaces whole
  (libs' pane draws call none of the pane contents' draw slots), and their effect callers are renderer-resource tables
  libs' vfx draw never calls. So no twin; `test_gfx` checks their NVN calls against the game's listings.
- **Which library:** the image has no type names for it. Files are `UI/Layout2Archive` (`.buil` layouts, a Layout2
  `.bfsha`). The game's side names itself `engine::ui`, `eui::ArcResourceMgr` and `game::ui`. Whether it is
  NintendoWare's lyt under another name is a guess.
- **Game logic:** builds layouts, sets text and panes every frame. It stays. **Test:** title, pause menus, all text
  speeds, item get, save icon, map, capture panes.

### U. Leftover draws and draw helpers
82 functions of five kinds: the game's cube filter (`pass_cubemap_filter` 1,281, `_b` 1,728, `f_8025ece0`, `f_80261b40`,
`f_83556710`), used only for a filter object of another class; line drawing (`f_8360f9a0` 2,226, `f_80a25570` 1,999, not
seen); `color_copy_*`, `pass_shadow_after_ao`, noise, stars; debug and sead primitive draws; and shared helpers. It
shrinks as other sections go; most helpers die with their last caller. For about a third nobody has shown that they run
at all: count runs before porting.

### V to Y
- **V. Upscaler (NDSR).** Three network objects and their pools. `ndsr.c` replaces the network run. Drop the network
  set-up, keep the choice of upscaler. Cut: `ndsr_network_setup`, `smaa_graphics`.
- **W. Movie.** Done besides NDVE: the plain renderer (`game::MovieRenderer`, `libs/src/game/game_MovieRenderer.cpp`):
  `movie_renderer_init` (the planes' memory and buffers), `movie_renderer_copy_frame` (the decoded frame into two
  textures, then the renderer's draw), `movie_renderer_destruct` and `movie_renderer_finalize`. They run in every
  test. Twin: the copies and the release the same; the draw's sampler padding byte differs on some threads
  ([twin.md](../../twin.md#known-differences)). Left: `movie_player_renderer_init` (no NVN of its own) and NDVE's
  21 kernels, which never run (above). The decoder is the runtime's (`runtime/nn_video.c`).
- **X. Save picture.** Done: `texdata_copy_to_buffer` (`agl::utl::CopyTextureToBuffer`,
  `libs/src/agl/agl_TextureSerializer.cpp`): the serializers' (JPG, TGA, PNG) copy of a texture into memory, in the
  immediate list, submitted alone and waited for. The tests reach it (kokiri, market, the menus, the warps); twin: the
  GPU calls and the bytes the same but the stale holder address ([twin.md](../../twin.md#known-differences)).
- **Y. Device and boot.** `nvn_procs_load` 5,153, `sead_framework_graphics_init` 444, `sead_device_queue_pools` 577,
  `agl_driver_mgr_dl` 711, `f_80c51190` 507 (events and queues), `f_8348fcc0`. Cut: `sys_nn_main_body`'s one call.
  **Last of all:** it goes when no game function holds an NVN object.

**Order.** D before H (the cull reads views); H before I's per-frame part; J falls with H. L, M, N, O (bottom functions)
before P, K and R; their state goes last. E, F, G, T, W, X depend on no other section. U shrinks by itself. Y is last.

## How it is counted

`ounce nvn oot` (`ounce/builder/src/nvn.rs`) reads the tools/re export (`work/re/oot/export`: the image, the lift's
function bodies, the PLT stubs, the symbols):

1. **The procs.** The game looks every NVN function up by name and keeps it in a slot; the loaders are the functions
   that take a proc name's address and store the result of the call after it to a fixed address (735 slots).
2. **Who calls one.** Each function's instructions in address order, with the values ADRP, ADR, ADD, MOV, LDR and LDP
   give a register: a load from a slot, directly or through the GOT's word that holds it, is a call of that proc; so
   is a BL to the PLT stub of an NVN symbol.
3. **What is libs'.** A replace row of `games/oot/boundary.tsv` and a `PATCH_FUNC` without `orig` replace the game's
   function. So do the cuts of [nvn-cuts.tsv](nvn-cuts.tsv): functions the game still names whose address libs answers
   itself, always (a listener's member, a pass key's delegate), or reached only by a branch libs keeps from being
   taken. What may run as the game's is what is reached from the roots (what libs calls or hooks, functions nothing
   names, tables no code names) by calls (a BL, a B to an entry), addresses taken (ADRP+ADD, ADR) and tables named: a
   table (a run of code pointers in the data) is reached when a function that names it runs, or one that names the
   structure holding a word that points into it (a structure: the nearest address code names before the word, in a
   run of addresses). Everything else is libs'.
4. **What ran.** A coverage build (`ounce build oot --coverage`) counts each NVN proc call's guest return address
   (`hrhost/coverage.cpp`, `nvn_calls.tsv` in each `coverage-<test>` run folder). A BLR before it is the function's
   own call; a BL before it called a function that jumps to the proc (its BR), so that one made it. libs' calls carry
   no return address. `ounce nvn` names a call from a function it took as libs' (`ran, though libs'`): a cut or a
   replace that is wrong.

`--why <label>` prints why a function is taken as libs' or not: its callers, the functions that take its address, its
tables.

## What this method cannot see

| Cannot see | Effect |
|---|---|
| **Calls through pointers** (virtual functions, callbacks, jobs) | a function reached by a pointer the walk cannot follow stays the game's; the first count's reading keeps 360 of these as libs' while no run sees them |
| **Writes with no NVN call** (mapped memory that needs no flush, Vfx3's streams, GPU-computed data) | missing here; gpu-memory.md finds some |
| **Wrappers** | a section behind wrappers looks small: G and T above all |
| **Proc pointers kept in a register across blocks** | the walk goes in address order; the runs find such callers (`(run)`), only in the scenes the tests play. A BLR may call a wrapper through a pointer, and then names its caller |
| **Whether a function the tests do not reach runs** | 280 functions were not seen calling NVN: U, V and W hold dead code, but saves, movies and other maps are not in the tests |
| **The inlined NVN writer** (420 functions test the word at 0x84ca2dd8) | off while the word is 0; the game stops at start if it is not ([frame-spine](frame-spine.md#how-translated-code-calls-nvn-and-the-game)) |
| **The video decoder, system applets, the album and other system libraries** | they are the runtime's, not in the image's code |

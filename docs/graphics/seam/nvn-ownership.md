# Who calls NVN, and how to take it over in whole sections

**NVN** is the console's graphics API. The goal: no game function calls NVN any more, the 2D user interface included. Our
code (libs) then owns all memory the GPU uses, every upload, and every read of GPU results.

- **Read only.** Made from the code at `c7ce5de32`, then cut down to what is left: functions libs hooks, and functions
  whose known callers are all libs', are taken out. Nothing was built or run for it.
- **Every function left is in [nvn-ownership.tsv](nvn-ownership.tsv)**: address, name, NVN calls, size, callers, owner,
  section, and why we think libs has it. This page lists sections only.
- **Sizes** are instructions of the game's functions. They measure work roughly.
- **"(guess)"** and **"not proven"** mean what they say.

## What is left

440 game functions (176,803 instructions) still call NVN: 349 the game's (13 more that libs
itself calls as the game's), 34 with libs code that is not connected, 44 partly (some known callers are ours,
others the game's or a pointer). Two parts are not real work:

- The movie upscale network ("NDVE"), 46 functions, 16,266: `hrhost/game_movie.h` never passes the game a network. Delete, do not
  port. (That no other path starts it is not proven.)
- `nvn_procs_load`, 5,153: one long list that looks up the 735 function addresses.

Memory pools, the texture heap, shader programs, the boot and the movie are the game's. Recording, submits, the present
and the window are libs'.

## The sections

A **section** is an object or class with its memory, update, upload, recording and read-back. It can be replaced in one
go. The count is functions / instructions left in the TSV.

| Section | Left | TSV section |
|---|---|---|
| A. Submit, waits, command memory | 3 / 307 | submit |
| B. Present, window, display buffers | – | – |
| C. Resolution and GPU timing | 8 / 1,502 | dynres |
| D. View, environment and light blocks | 13 / 3,443 | views |
| E. Foliage and the GPU cull lists | 31 / 26,202 | foliage |
| F. Terrain | 12 / 3,848 | terrain |
| G. Effects (Vfx3) | 33 / 3,962 | effects |
| H. CPU cull and occlusion queries | 17 / 22,015 | cull |
| I. Models, skeletons, instances | 17 / 24,783 | models |
| J. Shape lists recorded ahead | 16 / 12,837 | shape lists |
| K. Vertex and index data | 6 / 701 | mesh data |
| L. Uniform and storage block helpers | 25 / 1,184 | blocks |
| M. Memory pools and heaps | 23 / 2,659 | pools |
| N. Descriptor pools, texture views, samplers | 16 / 1,817 | descriptors |
| O. Shader programs | 7 / 1,712 | programs |
| P. Textures: load, streaming, texel writes | 17 / 2,546 | textures |
| Q. Water, fluid, fog and sky | 4 / 3,714 | water and sky |
| R. Light probes and bake records | 8 / 2,939 | probes |
| S. Local shadows | 3 / 6,320 | shadows |
| T. 2D: layouts, text, HUD | 16 / 1,223 | 2D |
| U. Leftover draws and draw helpers | 82 / 24,935 | leftover draws |
| V. Upscaler network (NDSR) | 15 / 2,414 | upscaler |
| W. Movie drawing | 52 / 16,890 | movie |
| X. Save picture and captures | 1 / 248 | capture |
| Y. Device, queues, boot | 15 / 8,602 | boot |

### A. Submit, waits and command memory
Done: the frame's submits, fence, gate, list ends and command memory are libs' (`libs/src/agl/agl_GpuJobs.cpp`,
`games/oot/patches/frame_submit.c`). Left: the waits inside jobs (`job_sync_pre_draw_a/b`, `job_sync_water_wait`).
- **The wait decides when the next frame may write memory.** A wrong wait breaks memory rarely and far from the cause.
  **Test:** long play, scene changes, 30/60/unlocked rate, low memory.
- `frame_proc_calc` is in the same function table as `frame_proc_draw` (0x84c168a0..0x84c16910) and stays the game's.

### B. Present, window, display buffers
Done: `frame_wait_present_acquire`, `frame_queue_present`, the window's re-creation and its buffers are libs'
(`frame_submit.c`, `pools.c`). **Test:** resize, full screen, HDR formats, docked and handheld sizes, suspend.

### C. Resolution and GPU timing
- **Left:** the timings read back (`dynres_gpu_timing_read` 285, `f_8007a8f0` 271, `dynres_gpu_timestamps` 182). The
  scale's decision is libs' (`dynres_config_update`, `scene_resolution_update` are hooked).
- **Game logic:** none found that reads a timing. Most of this section can be **dropped**, not ported.
  `dynres_gpu_timing_read` is misnamed: it reads pixel counts per registered object (gpu-memory.md).

### D. View, environment and light blocks
- **Done:** the per-view and environment blocks (`frame_spine_blocks.c`), the depth grid, light visibility and exposure
  read-backs (`frame_spine_read.c`).
- **Left:** the blocks' making (`ubo_view_env_blocks_create`, `view_frustum_cluster_init`), `f_807ce630`, the depth
  picks (`gpu_result_block_b_read`) and some untraced virtuals.
- **Game logic:** the environment values come in from the world manager; that update stays with the game for now.
  **Test:** block bytes against the game's, in frozen scenes; underground, rain, night.

### E. Foliage and the GPU cull lists
- **Done:** the frame (`cull_frame_begin` → `FoliageCullContext::BeginFrame`, `games/oot/patches/frame_spine_foliage.c`):
  lists, gather, reset, context blocks, the grass cut, and the dispatches.
- **Still the game's:** the kinds' **draws** (14 functions like `foliage_blade_draw`, 2,853; plus `f_801a7a60` 1,625),
  and the load (`vegetation_res_lists_load` 12,394, `cull_scene_blocks_init` 1,287), with the parameter and task blocks
  made at the load (libs has `CreateTaskBlocks`, `Fill`, the parameter packers: not connected).
- **Cut:** the drawers' slot +0x58 (tables 0x84b41da8..0x84b424b0), and the load from `foliage_mgr_update`.
- **Game logic:** wind, contacts and the player come in; the grass cut goes out.
- **Patches:** `mesh_binds.c` (3), two rows of `job_sync.c`. **Test:** Hyrule Field turning and walking, cutting grass,
  leaving and entering.
- **Unclear:** the load reads files the game keeps. Cutting inside the 12,394 (file part / GPU part) was not worked out.

### F. Terrain
- **Done:** the drawer (`draw_deformable_model` → `tera::Drawable`), the normal maps, the view block and its frame
  values, the view update and the tile choice (`terrain_spine.c`).
- **Left:** `tera_scene_init`, the grid's streams (`terrain_streams_create`), `terrain_tile_load` (libs has
  `tera_TileUpload.h`), `f_8068e390` (frame step, by pointer). The polish functions look like tools (guess).
- **Game logic:** height and material queries (`tera_ground_height`, `tera_ground_material`) read texels.
  **Test:** Hyrule Field, Death Mountain, walking across tiles.

### G. Effects (Vfx3)
- **Done:** the system's init, sets, emitters, calc job, compute, and draws (`vfx_*.cpp`; `frame_spine.c`).
- **Left:** few functions call NVN, because effects use thin wrappers: `vfx_resource_load` (libs has the
  `Resource` load), the renderers' buffers (`f_81298aa0`), and `vfx_emitter_ubo_write`-like wrappers that are partly ours.
- **Game logic:** ELink starts and ends sets and gives transforms. Collision rays go to the physics.
- **Risk:** large: random numbers must match. **Test:** fire, rain, boss scenes, menus with effects.

### H. CPU cull and occlusion queries
- **Owns:** the shapes' visibility words, query memory (a ring), the item lists. Job scratch 16.5 MB (`job_list_build_b`).
- **libs has:** almost all (`gsys_ShapeCull`, `gsys_ModelViews`, `gsys_ShapeOcclusionQuery`, `gsys_RenderPipelineCreate`),
  not connected. `cull_cpu_shapes` alone is 12,451.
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
| L. Block helpers | each block's buffers | `agl_UniformBlock`, `agl_UniformBlockAlloc`, `agl_UniformRing` | `ubo_object_set_buffer`, `ubo_object_flush` (58 callers), `gfx_buffer_map` (44) | game blocks use them too |
| M. Pools and heaps | 4,574 heap pools; TextureHeap 2,400 + 32 MB; transient targets 305 MB on the console, at least 512 MB here; agl's allocator 8 MB | `agl_GPUMemBlock.h` describes a block; no allocator | `gpu_pool_create` 733, `ubo_heap_block_alloc`, `agl_memory_pool_create` | the game's heaps own the address ranges; `pools.c` gives roles |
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
`pass_local_shadow` 5,961 and its caller `f_8065fe30`. libs has the whole pass (`LocalShadowManager::DrawShadows`). No
caller of the game's chain was found, so it may never run as the game's. **Hard to test**: no sample scene has such a
light.

### T. 2D: layouts, text, HUD
- **Done:** the layout draw (`f_802f3ae0`, the 2D layer's draw slot), the panes' constants, the glyph textures
  (`games/oot/patches/ui_spine.c`, `libs/src/ui2d`).
- **Left:** the 2D library's own bind and buffer wrappers (`f_812bd*`, `f_802f3*`), the capture panes' copies.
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
- **W. Movie.** Besides NDVE: `movie_renderer_copy_frame` 121 (the decoded frame into two textures), `f_83b81bd0`,
  `movie_ndve_renderer_setup`. libs has nothing. Cut: `movie_player_renderer_init`. The decoder is the runtime's
  (`runtime/nn_video.c`). Test: attract movie, skip, pause, a resize.
- **X. Save picture.** `texdata_copy_to_buffer` 248: copies a picture, submits alone and waits. Game logic needs the
  bytes (saves). Cut: its three callers. Test: save, load screen, album.
- **Y. Device and boot.** `nvn_procs_load` 5,153, `sead_framework_graphics_init` 444, `sead_device_queue_pools` 577,
  `agl_driver_mgr_dl` 711, `f_80c51190` 507 (events and queues), `f_8348fcc0`. Cut: `sys_nn_main_body`'s one call.
  **Last of all:** it goes when no game function holds an NVN object.

**Order.** D before H (the cull reads views); H before I's per-frame part; J falls with H. L, M, N, O (bottom functions)
before P, K and R; their state goes last. E, F, G, T, W, X depend on no other section. U shrinks by itself. Y is last.

## What this method cannot see

**How it was made.** (1) The addresses of all 735 NVN functions are kept in one table, filled by one loader. Every
instruction that loads one was found, also through the second table (the GOT). Values were followed through a function's
instructions in order, then again along its branches. (2) "Ours" starts from the hooks, then takes functions whose
callers are all ours and that nothing else points to. (3) A table of pointers counts only when all code that names the
table is ours. (4) "libs, not connected" = a row of [gpu-memory.md](gpu-memory.md), the function a libs test says it
runs, or one named in a test's head.

| Cannot see | Effect |
|---|---|
| **Calls through pointers** (virtual functions, callbacks, jobs) | a function with an unknown pointer is never "ours": nobody may call it, or something does |
| **Writes with no NVN call** (mapped memory that needs no flush, Vfx3's streams, GPU-computed data) | missing here; gpu-memory.md finds some |
| **Wrappers** | a section behind wrappers looks small: G and T above all |
| **libs code without an address in a test or page** | "game" is then too high, "libs" a lower bound |
| **libs code that is there but partial** | "libs" can be too high: some tests run only parts (`job_list_build_b`, `cull_cpu_shapes`) |
| **Whether a function ever runs** | nothing was run. U, V and W hold dead code |
| **The inlined NVN writer** (420 functions test the word at 0x84ca2dd8) | off while the word is 0; the game stops at start if it is not ([frame-spine](frame-spine.md#how-translated-code-calls-nvn-and-the-game)) |
| **The video decoder, system applets, the album and other system libraries** | they are the runtime's, not in the image's code |
| **The cut-down after the first count** | only hooks and the callers listed in the TSV were checked again; a function whose callers all became ours through a new hook may still be listed |

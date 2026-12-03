# Who calls NVN, and how to take it over in whole sections

**NVN** is the console's graphics API. The goal: no game function calls NVN any more, the 2D user interface included. Our
code (libs) then owns all memory the GPU uses, every upload, and every read of GPU results.

- **Read only.** Made from the code at `c7ce5de32`. Nothing was built or run for it.
- **Every function is in [nvn-ownership.tsv](nvn-ownership.tsv)**: address, name, NVN calls, size, callers, owner, section,
  branch in flight, and why we think libs has it. This page lists sections only.
- **Sizes** are instructions of the game's functions. They measure work roughly.
- **"(guess)"** and **"not proven"** mean what they say.

## 1. Totals

996 game functions call NVN (458,973 instructions). They use 286 of the 735 NVN functions the game loads.

| Owner now (with hr.spine on) | Functions | Instructions |
|---|---|---|
| **Ours, and reached** | **477** | **246,909** |
| – we hook the function itself | 86 | 84,557 |
| – every known caller is ours, so it no longer runs | 389 | 158,402 |
| – an item's draw function that libs recognises and replaces | 2 | 3,950 |
| **libs has the code, the game's still runs** | **72** | **70,846** |
| **Partly** (some known callers are ours, others the game's or a pointer) | **50** | **7,556** |
| **The game** | **397** | **133,662** |
| – libs itself calls 18 of these as the game's | 18 | 4,086 |

**519 functions (212,064 instructions) are not ours.** Two parts of that are not real work:
- The movie upscale network ("NDVE"), 46 functions, 16,266: `movie.c` never passes the game a network. Delete, do not port. (That no
  other path starts it is not proven.)
- `nvn_procs_load`, 5,153: one long list that looks up the 735 function addresses.

That leaves about 190,600, and libs already has code for 70,800 of it.

By kind of NVN call (a function can be in several rows):

| Calls | Functions | Ours | Not ours |
|---|---|---|---|
| Command buffer (draws, binds, barriers) | 697 | 452 | 245 |
| Buffer | 414 | 338 | 76 |
| Memory pool | 193 | 20 | 173 |
| Texture, texture view, texture builder | 86 | 29 | 57 |
| Device (handles, limits) | 64 | 20 | 44 |
| Queue (submit, present, finish) | 21 | **0** | 21 |
| Program | 16 | 1 | 15 |
| Texture pool / sampler pool | 13 / 4 | 4 / 1 | 9 / 3 |
| Sampler | 13 | 1 | 12 |
| Sync / event / window | 8 / 7 / 5 | **0** | 20 |

**Recording is mostly ours. Memory, queues and the window are not.** All 11 functions that submit are the game's. So are 16 of the 17 that make a
memory pool, and all 6 that map one.

## 2. The sections

A **section** is an object or class with its memory, update, upload, recording and read-back. It can be replaced in one go.

"NVN" = functions that call NVN and are not ours. "One up" = other functions that call these directly. One up counts shared
callers twice across sections, so do not add it up; it shows where the NVN functions are thin wrappers and the real
section is larger. Owner columns are functions / instructions.

| Section | NVN | Game | libs, not connected | Partly | One up |
|---|---|---|---|---|---|
| A. Submit, waits, command memory | 26 / 4,161 | 19 / 3,378 | 1 / 163 | 6 / 620 | 19 / 5,418 |
| B. Present, window, display buffers | 9 / 910 | 9 / 910 | – | – | 2 / 104 |
| C. Resolution and GPU timing | 8 / 1,502 | 8 / 1,502 | – | – | 9 / 11,014 |
| D. View, environment and light blocks | 34 / 9,823 | 13 / 2,680 | 20 / 6,996 | 1 / 147 | 35 / 20,153 |
| E. Foliage and the GPU cull lists | 39 / 34,750 | 23 / 19,825 | 16 / 14,925 | – | 10 / 2,561 |
| F. Terrain | 18 / 14,018 | 11 / 3,553 | 7 / 10,465 | – | 20 / 9,821 |
| G. Effects (Vfx3) | 33 / 3,962 | 28 / 3,706 | 1 / 84 | 4 / 172 | 56 / 12,879 |
| H. CPU cull and occlusion queries | 18 / 22,260 | 3 / 842 | 9 / 19,512 | 6 / 1,906 | 96 / 31,815 |
| I. Models, skeletons, instances | 17 / 24,783 | 7 / 17,798 | 10 / 6,985 | – | 21 / 12,034 |
| J. Shape lists recorded ahead | 16 / 12,837 | 10 / 12,295 | – | 6 / 542 | 46 / 12,591 |
| K. Vertex and index data | 6 / 701 | 6 / 701 | – | – | 49 / 20,259 |
| L. Uniform and storage block helpers | 27 / 1,260 | 23 / 1,191 | – | 4 / 69 | 214 / 45,861 |
| M. Memory pools and heaps | 25 / 2,713 | 25 / 2,713 | – | – | 172 / 18,466 |
| N. Descriptor pools, texture views, samplers | 16 / 1,817 | 12 / 1,526 | – | 4 / 291 | 9 / 516 |
| O. Shader programs | 7 / 1,712 | 7 / 1,712 | – | – | 14 / 17,972 |
| P. Textures: load, streaming, texel writes | 17 / 2,546 | 17 / 2,546 | – | – | 34 / 9,084 |
| Q. Water, fluid, fog and sky | 10 / 8,387 | 4 / 3,714 | 6 / 4,673 | – | 13 / 12,180 |
| R. Light probes and bake records | 8 / 2,939 | 7 / 1,857 | 1 / 1,082 | – | 8 / 701 |
| S. Local shadows | 3 / 6,320 | 2 / 359 | 1 / 5,961 | – | 1 / 13 |
| T. 2D: layouts, text, HUD | 17 / 1,574 | 17 / 1,574 | – | – | 16 / 866 |
| U. Leftover draws and draw helpers | 82 / 24,935 | 63 / 21,126 | – | 19 / 3,809 | 137 / 27,204 |
| V. Upscaler network (NDSR) | 15 / 2,414 | 15 / 2,414 | – | – | 4 / 267 |
| W. Movie drawing | 52 / 16,890 | 52 / 16,890 | – | – | 15 / 560 |
| X. Save picture and captures | 1 / 248 | 1 / 248 | – | – | 3 / 851 |
| Y. Device, queues, boot | 15 / 8,602 | 15 / 8,602 | – | – | 10 / 1,795 |
| **All** | **519 / 212,064** | 397 / 133,662 | 72 / 70,846 | 50 / 7,556 | – |

Sections without an owner column of "libs" can still have parts in libs; the column needs a named, tested counterpart.

### A. Submit, waits and command memory
- **Owns:** the main queue's submits, the frame's fence, the CPU gate's event, the lists' command memory. Size of the command memory: not found.
- **Main functions:** `frame_proc_draw` 218, `frame_gate_primary` 135, `frame_head_begin` 970, `f_834c0660` 341, `frame_submit_queues` 306,
  `frame_present_submit` 167, `frame_end_wait_and_gate` 184, `frame_list_end_submit` 282, `job_gpu_sync` 251, `holder_submit` 70, and the two waits `job_sync_pre_draw_a/b`.
- **libs has:** recording a layer's list whole (`agl_LayerList.cpp`, `agl_DrawHolder.cpp`, `agl_ComputeList.cpp`, `agl_GpuEvent.cpp`). It submits through
  the game's functions: five lines of `engine_CallList.h`. `nvn_ProcList.h` has no queue, sync, window or pool-making call yet.
- **Cut:** one table of functions, 0x84c168a0..0x84c16910, the frame's own class. It holds `frame_proc_draw` (0x84c168c8), `frame_present_submit`,
  `frame_end_wait_and_gate` and `frame_wait_present_acquire` side by side. A clean cut.
- **Game logic:** `frame_proc_calc` is in the same table and stays the game's. The wait decides when the next frame may write memory.
- **Patches it removes:** `list_kinds.c` (the 12 left), `job_sync.c`'s callback rows, parts of `frame_rate.c` / `frame_sleep.c`.
- **Risk:** middle. A wrong wait breaks memory rarely and far from the cause. **Test:** long play, scene changes, 30/60/unlocked rate, low memory.
- **Unclear:** `job_scheduler_virtual` 0x80083960 also records and submits. It never ran in two scenes. That nothing starts it is not proven.

### B. Present, window, display buffers
- **Owns:** the window, its textures and their pool, the present interval, the crop.
- **Functions:** `display_buffers_pool_init` 335, `f_80547fc0` 253 (makes the window again), `frame_wait_present_acquire` 140, `frame_queue_present` 37, `f_8348c9b0` (a second
  present), three small ones. libs has the last blit (`agl_WindowBlit.cpp`), not the window.
- **Cut:** the same table as A. **Patches:** the output size rows of `oot_probes.c`, one role of `pools.c`, `frame_rate.c`.
- **Risk:** low code, high visibility. **Test:** resize, full screen, HDR formats, docked and handheld sizes, suspend.

### C. Resolution and GPU timing
- **Owns:** the 3D scale, the time stamp buffers, the timings read back (`dynres_gpu_timing_read` 285, `f_8007a8f0` 271, `dynres_gpu_timestamps` 182).
- **libs has:** `gsys_ResolutionControl`, `gsys_DynamicResolution.cpp`, `gsys_FrameTimer.cpp`. The scale's decision is ours (`dynres_config_update` is hooked).
- **In flight:** `wt/agent-views3` adds the base sizes, the levels and the restart. The camera half of the settings (shape, field of view) is in no branch commit yet; it calls no NVN and is game code before the hand-over.
- **Game logic:** none found that reads a timing. If our setting decides the scale, most of this section can be **dropped**, not ported.
- **Patches:** 3D scale rows and widescreen sizes of `oot_probes.c`, two rows of `graphics.c`. **Test:** each scale, resize, target churn.

### D. View, environment and light blocks
- **Owns:** each view's and the scene's uniform blocks, two copies each; 40 to 60 KB written a frame, with the models'. Also the light cluster, depth grid and exposure read-backs.
- **libs has** nearly all: `gsys_View*`, `gsys_Env*`, `gsys_ViewBlocks*`, `gsys_Ssao.cpp`, `gsys_ScreenSpaceShadow.cpp`, `gsys_WhiteBalance.cpp`, `agl_ViewFrustumCluster*`, `gsys_SceneShadingAnalyzer.cpp`.
- **Cut:** `job_phase_per_list` 0x800766e0 (a job of the frame), `scene_env_procedural_update` and the calc runner's view part. Seven callers repeat the same list of
  per-view steps (`dynres_update`, `dynres_ratio_listener`, `dynres_a` and others): hook the steps, not the callers, first.
- **Game logic:** the environment values come in from the world manager; that update stays with the game for now (wiring.md 6).
- **Patches:** none whole. **Risk:** middle: a wrong word changes the picture. **Test:** block bytes against the game's, in frozen scenes; underground, rain, night.
- **Unclear:** `f_8049bac0`, `f_8049ce90` (jobs), the `gpu_result_block_b` reader. Not traced.

### E. Foliage and the GPU cull lists
- **Owns:** culling object a (about 93 MB), task and list blocks, the parameter blocks, the grass cut ring, the grid files' records.
- **libs has:** lists, gather, reset, context blocks, parameter blocks, the binds by name (`gsys_Foliage*.cpp`, 12 files). The dispatches are ours and run.
- **Still the game's:** the kinds' **draws** (14 functions like `foliage_blade_draw`, 2,853; libs has one, `mesh_drawer_gather_a`; plus `f_801a7a60` 1,625), and the load (`vegetation_res_lists_load`
  12,394, `cull_scene_blocks_init` 1,287).
- **Cut:** three entries: `cull_frame_begin` 0x805879e0, the drawers' slot +0x58 (tables 0x84b41da8..0x84b424b0), and the load from `foliage_mgr_update`. Clean.
- **Game logic:** wind, contacts and the player come in; the grass cut goes out.
- **In flight:** `wt/readbacks` hooks `cull_gpu_lists_reset` and `cull_object_b_frame`. With their helpers that is 7 of these 39 functions.
- **Patches:** `cull_lists.c` (2), `mesh_binds.c` (3), two rows of `job_sync.c`. **Risk:** large. **Test:** Hyrule Field turning and walking, cutting grass, leaving and entering.
- **Unclear:** the load reads files the game keeps. Cutting inside the 12,394 (file part / GPU part) was not worked out.

### F. Terrain
- **Owns:** the tiles' textures, the view block, the grid's vertex and index streams, normal maps.
- **libs has:** 40 `tera_*.cpp` files; the **drawer** `draw_deformable_model` (7,175) is `tera::Drawable::DrawShape` (`tera_GroundShape.cpp`), tested, not connected. The normal map draw too.
- **Cut:** the drawable's slot +0x30 (table 0x84bfbd20), called by libs' own item draw; `terrain_tile_load`; `terrain_scene_load`.
- **Game logic:** height and material queries (`tera_ground_height`, `tera_ground_material`) read texels.
- **Patches:** the tile rows in `assets.c`, `tex_cpu.c` (one). **Risk:** middle; the drawer alone is low. **Test:** Hyrule Field, Death Mountain, walking across tiles.
- **Unclear:** `f_8068e390` (frame step, by pointer). The polish functions look like tools (guess).

### G. Effects (Vfx3)
- **Owns:** Vfx3's pools (88 MB), the particle streams, the core ring, the curl noise texture.
- **Size:** few functions call NVN, because effects use thin wrappers. `remaining.md` counts about 46,000 instructions for the area, half of that one big switch.
- **libs has:** simulation, emitters, sets, compute and draws (`vfx_*.cpp`, 36 files; `gsys_Vfx*.cpp`).
- **Cut:** `vfx_calc_job` for the simulation, `vfx_emitter_draw` (ours) for the draws. **In flight:** `wt/agent-cull-2` (`vfx_particle_renderer_inst_draw`, `vfx_renderer_draw_setup`).
- **Game logic:** ELink starts and ends sets and gives transforms. Collision rays go to the physics.
- **Patches:** none whole (the old `vfx_particles.c` is gone). **Risk:** large: random numbers must match. **Test:** fire, rain, boss scenes, menus with effects.
- **Unclear:** `f_80105170` (a game-side custom draw, 827, pointer only); GPU-computed emitters' writes have no NVN call.

### H. CPU cull and occlusion queries
- **Owns:** the shapes' visibility words, query memory (a ring), the item lists. Job scratch 16.5 MB (`job_list_build_b`).
- **libs has:** almost all (`gsys_ShapeCull`, `gsys_ModelViews`, `gsys_ShapeOcclusionQuery`, `gsys_RenderPipelineCreate`). `cull_cpu_shapes` alone is 12,451.
- **Cut:** `job_calc_runner`'s calls and `cull_population_worker`; tables 0x84c2f838 and 0x84c30038 (the cull's variants).
- **Game logic:** it asks whether models are visible (answers.md). **Patches:** none.
- **Risk:** largest single step. Some tests cover parts only (`job_list_build_b`, `cull_shapes_blocks`). **Test:** every scene; frozen comparison of the lists.

### I. Models, skeletons, instances
- **Owns:** shape, skeleton, material and instance blocks (0.55 to 0.97 MB bound).
- **Game:** `model_prev_transform_write` 7,315 and `actor_model_calc` 6,234 with `f_800cc4b0` 1,304. The second mixes game logic and GPU writes. **The cut is
  unclear here**: either split the write off, or let the actor write a CPU copy that libs uploads.
- **libs has:** `gsys_Model*.cpp`, `g3d_*.cpp`, `game_PreActor*.cpp`. **Cut:** ModelUnit's 102 virtual functions (models.md), 30 of them inlined in 139 places.
- **Game logic:** bone matrices, ModelUnit calls. **Risk:** large. **Test:** animated actors, many instances, loads and unloads.

### J. Shape lists recorded ahead
- **Owns:** command lists of shapes, made once and called often, with their memory.
- **Functions:** `shape_list_build_material` 7,564, `shape_list_build_instance` 2,181, three scratch makers, the item draws `draw_visible_list_*` (guess: of other item kinds).
- **libs has:** the calls of these lists, not the makers. If libs' recorder draws the shapes directly, **the makers can be dropped**; this costs recording time.
- **Cut:** `shape_list_draw_driver`, `shape_material_list_driver`, `cull_cpu_shapes` and `f_835b8550`. **Game logic:** none found. **Test:** speed, material changes.

### K, L, M, N, O: what everything stands on
| | Owns | libs has | Cut | Game side | Patches |
|---|---|---|---|---|---|
| K. Vertex and index data | terrain streams, agl's primitive shapes | `agl_PrimitiveShape` (box, cylinder, two arrays), `tera_GridMesh` | `agl_index_buffer_setup` (19 callers), `f_80906bd0` (23) | none | – |
| L. Block helpers | each block's buffers; the 16 MB ring (ours) | `agl_UniformBlock`, `agl_UniformBlockAlloc`, `agl_UniformRing` | `ubo_object_set_buffer`, `ubo_object_flush` (58 callers), `gfx_buffer_map` (44) | game blocks use them too | – |
| M. Pools and heaps | 4,574 heap pools; TextureHeap 2,400 + 32 MB; transient targets 305 MB on the console, at least 512 MB here; agl's allocator 8 MB | `agl_GPUMemBlock.h` describes a block; no allocator | `gpu_pool_create` 733, `ubo_heap_block_alloc`, `agl_memory_pool_create`, `gfx_memory_pool_init` (11 callers) | the game's heaps own the address ranges | `pools.c` (50), `rt_slots.c` |
| N. Descriptors, views, samplers | the texture and sampler pools | registration (hooked): `agl_TextureRegistry`, `agl_TextureSampling` | `desc_pools_create` 161 (a virtual of sead's graphics class) | UI shaders hold texture and sampler ids, so ids must stay | – |
| O. Shader programs | shader memory of each file | program creation (hooked); `agl_ShaderProgramCreate` | `gfx_shader_initialize` 778, `shader_sharcb_load` 197, `sharcb_programs_build` 349 | files stay the game's | – |

They are small (6,000 instructions without K) but **214 and 172 functions call L and M**. So:
the function at the bottom is easy to replace early, with the same arguments. The *state* (who holds which block) moves with each user.
**Risk:** low code, wide effect. **Test:** scene changes over an hour, memory numbers in the log, unloads.

### P. Textures
- **Owns:** the texture heap's contents: loads, moves (compaction), replacements, aliases, CPU-made tables.
- **Functions:** `texdata_rebind` 229, `texdata_rebind_copy`, `texdata_copy_texels`, `texdata_write_texels`, `gfx_texture_initialize` 61, `texdata_init_jpg` 549, sky and star tables.
- **libs has:** names, requests, retries, rollback (`agl_Tex*.cpp`); no load. **Cut:** `texdata_create` / `texdata_destroy` / `texdata_frame_update`, and `texres_request` for game logic.
- **Patches:** `assets.c`, `texdata.c`, `tex_dedup.c`, `tex_cpu.c`, `sky_lut.c` (25). They feed our texture store, so their work moves into libs.
- **Risk:** middle. **Test:** Market, fast travel, the texture budget, `debug.nodata`.

### Q. Water, fluid, fog and sky
- **Owns:** the surface's, fluid's, fog's and sky's blocks; the sky bake.
- **libs has:** the passes (running) and the blocks (`gsys_Fluid`, `gsys_Water*`, `gsys_VolumeFog*`, `gsys_SkyAtmosphere`). Game: `sky_bake_on_demand` 2,731 (one caller, a gate libs calls).
- **Cut:** `scene_env_procedural_update`, `sky_atmosphere_update`. **Game logic:** area actors register records. **Patches:** `sky_lut.c` touches its tables. **Test:** Zora's Domain, Water Temple, rain, dawn.

### R. Light probes and bake records
- **Owns:** the 150 MB probe block (116 MB zeroed, 35 MB of constants), the bake records (0x580020 bytes).
- **libs has:** `LightProbeStorage::Create`, `gsys_ProbeStream`, `gsys_Bake*`. **Game:** the value writers (`probe_calc_*`, `probe_bake_records_write`), `f_835a4e60` 553 (capture).
- **Cut:** `probe_calc_block_init`, `bake_records_register`, `probe_calc_stream_gate`. **Game logic:** none found. **Risk:** low. **Test:** scene loads, wet scenes.

### S. Local shadows
- **Functions:** `pass_local_shadow` 5,961 and its caller `f_8065fe30`. libs has the whole pass (`LocalShadowManager::DrawShadows`), tested. No caller of the game's chain was found, so it may never run as the game's.
- **Cut:** `f_8065fe30`. **Risk:** low, **hard to test**: no sample scene has such a light.

### T. 2D: layouts, text, HUD
- **Which library:** the image has no type names for it. Files are `UI/Layout2Archive` (`.buil` layouts, a Layout2 `.bfsha`). The game's side names itself `engine::ui`,
  `eui::ArcResourceMgr` and `game::ui`. Code of the drawing library and text shaping: 0x81504000..0x81570000 (1,717 functions, 106,954, most of it layout and animation, no GPU).
  Whether it is NintendoWare's lyt under another name is a guess.
- **Owns:** a constant ring: a pool of two halves, one a frame (`f_80f6a950`, 0x22; size not read); a glyph texture per text box (R8); 921 textures from files; capture panes' targets.
- **Drawing:** `f_802f3ae0` (the 2D layer's draw slot, 0x84c419a0) → `f_802f4100` → `f_8156a8c0` → `f_815466c0` → `ui_layer_draw` 0x81557ca0 → the pane kinds (picture 147, text 162, capture 86).
  Following direct calls from there gives 175 functions, 7,726 instructions, and **only 22 NVN functions**, mostly wrappers shared with effects. The HUD is layouts like the rest.
- **Not in it:** the cursor has no NVN code of its own (it is a pane; guess). The fader is a target of the 3D scene ("rndr_FaderLayer", effects.md); who draws a fade was not read.
- **libs has:** the 2D layer's list recording around it. No pane code. **Cut:** `f_802f3ae0` above (clean) for drawing; `ui_constants_write` (the panes' virtual constants step) and the glyph writer for uploads.
- **Game logic:** builds layouts, sets text and panes every frame. It stays. **Patches:** HUD rows of `oot_probes.c` (3), `prompts.c` and glyph rows of `assets.c` stay until text is ours.
- **Risk:** middle; a small, separate port. **Test:** title, pause menus, all text speeds, item get, save icon, map, capture panes.

### U. Leftover draws and draw helpers
82 functions of five kinds: the game's cube filter (`pass_cubemap_filter` 1,281, `_b` 1,728, `f_8025ece0`, `f_80261b40`, `f_83556710`), used only for a filter object of another class; line drawing
(`f_8360f9a0` 2,226, `f_80a25570` 1,999, not seen); `color_copy_*`, `pass_shadow_after_ao`, noise, stars; debug and sead primitive draws; and shared helpers (full-screen draws, inline block updates).
- **Cut:** none as a whole. It shrinks as other sections go. Most helpers die with their last caller. **Test:** what still runs is in remaining-calls.md ("They draw").
- **Unclear:** for about a third nobody has shown that they run at all. Count runs before porting.

### V to Y
- **V. Upscaler (NDSR).** Three network objects and their pools. `ndsr.c` (8 patches) already replaces the network run. Drop the network set-up, keep the choice of upscaler. Cut: `ndsr_network_setup`, `smaa_graphics`.
- **W. Movie.** Besides NDVE: `movie_renderer_copy_frame` 121 (the decoded frame into two textures), `f_83b81bd0`, `movie_ndve_renderer_setup`. libs has nothing. Cut: `movie_player_renderer_init`. The decoder is the
  runtime's (`runtime/nn_video.c`). Test: attract movie, skip, pause, a resize.
- **X. Save picture.** `texdata_copy_to_buffer` 248: copies a picture, submits alone and waits. Game logic needs the bytes (saves). Cut: its three callers. Test: save, load screen, album.
- **Y. Device and boot.** `nvn_procs_load` 5,153, `sead_framework_graphics_init` 444, `sead_device_queue_pools` 577, `agl_driver_mgr_dl` 711, `f_80c51190` 507 (events and queues), `f_8348fcc0`.
  Cut: `sys_nn_main_body`'s one call. **Last of all:** it goes when no game function holds an NVN object. Patches: roles in `pools.c`.

### Sections that reach the GPU only through code that is already ours
- **Passes and item recording.** All 256 + 512 functions of the two item tables (0x84c29878, 0x84c304a0) are read only by `render_job_record`,
  `pass_draw_inline` and `draw_occlusion_gated_b`. All three are replaced. So the 250 report functions gpu-memory.md left open are ours (from the code; pointers built at run time would not show).
- **Sun shadows, post effects, deferred lighting:** their functions that call NVN are ours. Only their blocks (D) are the game's.
- **Transient targets:** allocation is ours; only the pool's making is the game's (M).

## 3. Order

**What depends on what**

- **A** before B and Y. C joins A's agent (same frame functions).
- **D** before H (the cull reads views). **H** before I's per-frame part. **J** falls with H.
- **L, M, N, O** (bottom functions) before P, K and R. Their state goes last.
- **E, F, G, T, W, X** depend on no other section. Only the files they touch overlap.
- **U** shrinks by itself. **Y** is last.

**First batch: four agents, few shared files**

| Agent | Sections | Why now | Own files |
|---|---|---|---|
| 1 (the settings agent, after `wt/agent-views3`) | A + B + C: one frame class | one table; small (6,600); removes all submits and waits from the game | new agl queue and window files, `nvn_ProcList.h` (queue, sync, window) |
| 2 (the readbacks agent) | E: per-frame lists, context, then the sixteen draws, then the load | its hooks are half the per-frame part already | `gsys_Foliage*` |
| 3 | D, then Q's blocks | 26 of 44 functions exist in libs; a hook each | `gsys_Env*`, `gsys_View*`, `gsys_Water*` |
| 4 | F: the drawer (7,175) first, then the view block, tiles | isolated, one hook for the largest "not connected" drawer | `tera_*` |
| (effects agent, goes on) | G | in flight | `vfx_*` |

Shared by all: `frame_spine.c`, `hr_host.h`, `spine.cpp`, `engine_CallList.h`, `libs/meson.build`. `wt/readbacks` put its hooks in a file of its own (`frame_spine_read.c`);
the same per section (`frame_spine_foliage.c`, ...) keeps conflicts to one line each.

**Second batch:** T (2D), L+M+N+O bottom functions (one agent), H + J, P + K. **Third:** I, R, S, W, X, U. **Last:** Y, then the game's leftovers are dropped.

**In flight now**

| Branch | What it does | Fit | Widen to |
|---|---|---|---|
| `wt/agent-views3` (b30072d20) | base sizes, levels, restart of the 3D scale | part of C | C whole, then A + B |
| `wt/readbacks` (8148e9d23) | depth grid, light visibility, exposure sums, cull lists and grass cut, AI visibility, depth analysis: 7 hooks; 11 functions of the table (5,486 instructions) become ours | D and E, and one game answer | E whole; then the last readers: gather query `f_82c201c0`, `gpu_result_block_b_read`, GPU timings, terrain texels |
| `wt/agent-cull-2` (e42ba96ac) | particles' draw and renderers' set-up | G; no row of the table moves, because NVN is behind wrappers | G whole: `vfx_compute_program_bind`, volumes, streams, set-up |
| `wt/spine-default` (1e973d767) | hr.spine on by default, the module is built and shipped by `ounce build oot` | enables every "patch removed" above | hr's removal, section 4 |
| `wt/drop-check` | drop the comparison | no such branch exists yet | it lets section B of patch-inventory.md go. Do it after the first batch: the check is the best test of D |

## 4. What the module needs from hr, the zoo and hrhost

**At `c7ce5de32`**, `hrhost/meson.build` links `hookshot_hrhost.so` against all of `hr/` (a static library, 43,500 lines), forces three hr files in with `-u`, and needs `-Dzoo=true`.
At `1e973d767` it links hr whole, drops what is not reached, and needs no Vulkan. Its link map (read; that file was built in that worktree while it was worked on) shows what
remains of hr: **about 21 KB of code next to libs' 715 KB**. Most of it is destructors of hr's static objects. The real functions are few:

| Kind | Functions | Today in |
|---|---|---|
| Threads | `nn::os::LockMutex`, `UnlockMutex`, `GetTlsValue`, `GetCurrentCoreNumber` | `shadow_port.cpp` |
| Texture views | `gsys::GetTextureViewManager`, `TextureViewManager::RegisterView` | `shadow_port.cpp` |
| Small answers | `agl::GetViewportMode`, `agl::DrawState::DrawState`, `agl::GetGraphicsDepthMode`, `gsys::GetDeviceRotation`, `gsys::GetCoreIndexSlot` | `pass_draw_sink`, `dof_port`, `queue_jobs_port` |
| Base class bodies | empty `nn::gfx::CommandBufferBackend::*` (16), destructors of `GPUMemBlockBase`, `StorageBlockList`, `sead::Camera`, the empty delegate | `renderer.cpp`, `foliage_gather_port`, others |
| The guard | `hr/stand_in.h` (`TranslatedFrame`, `HR_STAND_IN`) | included by three hrhost files |

`hrhost/` is the module itself and stays (better in `libs/` or `games/oot/`, with another name). `renderer/` links the shader translator (eden, sirit, zstd) itself, so it does not need hr.
`hr/port/` holds only notes and tests now: 301 test hosts, plus the scripts. Nothing in `hr/port` is linked by the module.

**Steps**
1. Merge `wt/spine-default`.
2. Move the functions of the table to libs as real ones (threads to `nn/os` in hrhost, the rest beside their classes). Move `stand_in.h`. About 150 `HR_STAND_IN` functions stay
   behind: each either has a real libs function the frame uses, or is not linked. Link without hr; a missing one is now a **link error** (`--no-undefined`), no guess needed.
3. Drop `hr_module_dep` from `hrhost/meson.build` and `subdir('hr')` from the `spine` configuration.
4. Move `libs` and its unit tests out of the `zoo` option. Tests in `hr/port/tests` need libs only (no hr include was found); move the ones worth keeping to `libs/tests`, delete the rest.
5. Delete `hr/`, `zoo/`, `games/oot/zoo/`, `cmp_check`, the zoo parts of `tools/verify` (`gold.sh`, `verify.py`) and `tools/dump/make_zoo.py`, `sample_from_run.py`, then the `zoo` option.
   `hr.compare` (`renderer/vk_fence.cpp`) needs none of it, but `cmp_check` reads its files. Choose whether the frozen comparison keeps that small program (then move it and `hr/compare.*` first).
6. Docs: `zoo.md`, `zoo-inputs.md`, `hr-in-process.md`, `takeover.md` mostly describe hr. Move what is still a fact about the game.

## 5. What this method cannot see

**How it was made.** (1) The addresses of all 735 NVN functions are kept in one table, filled by one loader. Every instruction that loads one was found, also through the second table (the GOT).
Values were followed through a function's instructions in order, then again along its branches: the second pass found 2 more calls and no more functions. (2) "Ours" starts from the hooks in
`frame_spine*.c` and `eng_jobs.c`, then takes functions whose callers are all ours and that nothing else points to. Calls from the scheduler's parts 9, 0xa and 0xf count as ours (`spine_node_parts`).
(3) A table of pointers counts only when all code that names the table is ours. (4) "libs, not connected" = a row of [gpu-memory.md](gpu-memory.md), the function a libs test says it runs, or one named in a test's head.

| Cannot see | Effect |
|---|---|
| **Calls through pointers** (virtual functions, callbacks, jobs) | a function with an unknown pointer is never "ours". 85 not-ours functions (36,148) have pointers only: nobody may call them, or something does |
| **Writes with no NVN call** (mapped memory that needs no flush, Vfx3's streams, GPU-computed data) | missing here; gpu-memory.md finds some |
| **Wrappers** | a section behind wrappers looks small: G and T above all. "One up" shows one step only |
| **libs code without an address in a test or page** | "game" is then too high, "libs" a lower bound. Example: `agl_ShaderProgramCreate`, parts of P |
| **libs code that is there but partial** | "libs" can be too high: some tests run only parts (`job_list_build_b`, `cull_cpu_shapes`) |
| **Whether a function ever runs** | nothing was run. U, V and W hold dead code |
| **`job_scheduler_virtual`** | its calls count as the game's; "never ran" comes from frame-spine.md |
| **The inlined NVN writer** (420 functions test the word at 0x84ca2dd8; 365 are ours) | off while the word is 0. libs stops the game's start if it is not |
| **The video decoder, system applets, the album and other system libraries** | they are the runtime's, not in the image's code. The sdk module has no NVN table of its own; a library fetching NVN by itself would not show |
| **The instructions of "all callers ours"** | an upper bound for work done: libs may reach the same result differently |

**Lower bounds:** "libs, not connected", memory sizes (only those in other pages), every section size, effects and 2D most of all. **Upper bound:** "the game".

**Corrections to other pages found on the way**
- gpu-memory.md: `layer_list_record_b` is reached only from `layer_gpu_cull_graphics`, whose calls are ours (`Layer::RecordProfiledSteps`): it is libs' now, if the second scheduler never runs.
- gpu-memory.md: `layer_list_begin_unused` is not unused: it records the skipped steps, and libs runs it (frame-spine.md says so too).
- gpu-memory.md: `f_815640c0` makes one 4 x 4 texture and clears it. It is not the glyphs' memory.
- gpu-memory.md: the 250 report functions (`f_80078490` row) are ours, see section 2.
- gpu-memory.md: `draw_deformable_model` (terrain, 7,175) and the foliage binds have libs code that is not connected. They have no row there.

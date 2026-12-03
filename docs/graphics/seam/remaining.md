# Remaining engine code

This page lists the engine functions that `libs/` still lacks, and splits the work into chunks for single agents. It is a
shallow pass: function starts, calls, labels and notes were read, not whole functions.

- **Analysed commit:** `1c2ddf63` (renderer-rewrite, 2026-12-02). Other agents' unmerged branches were read too; their
  work is marked "in work".
- **Size** is the number of instructions from the call data of `tools/re/re`.
- **Guess** marks what was not checked in the code.

## Total

| Bound | Instructions | What it assumes |
|---|---|---|
| Low | about 28,000 | Only functions marked needed. Game logic keeps the environment update (no C1, 8,600). The pipeline build (C8) is left out |
| Likely | about 65,000 | All needed functions (39,200), half of the unclear ones (15,500), small callees that are not in the tables (+15%), and about 4,000 of effect modules |
| High | about 110,000 | All needed and unclear functions (70,200), the small callees, and all effect modules and renderers (28,800) that the files might use |

Not in any bound: the engine's drawing passes. 285 labelled functions (`pass_*`, `layer_*`, `texdata_*` and others) that no
test runs have 131,400 instructions. hr draws these passes itself. If hr must record them as the engine does, add
those (the bloom, depth of field and noise rows below are among them).
Game logic (14,300) and the code hr replaces (57,100) are not counted either. Half of the replaced code is one 31,276
instruction switch (`0x81464fd0`) that a table replaces.

The sizes in the tables subtract what is already in libs where the split is known: the local shadow update (1,900),
`model_unit_init` (300) and the pre-actor update (800). These three are guesses.

Count per area (functions / instructions, without work in progress):

| Area | Needed | Unclear | hr replaces | Game logic | Dead | Functions | Instructions |
|---|---|---|---|---|---|---|---|
| Shadows and post | 0 / 0 | 2 / 1195 | 5 / 12336 | 0 / 0 | 0 / 0 | 7 | 13531 |
| Environment, fog, water, probes | 16 / 10023 | 8 / 10852 | 1 / 1173 | 4 / 8704 | 0 / 0 | 29 | 30752 |
| Terrain | 6 / 4513 | 0 / 0 | 1 / 2553 | 0 / 0 | 0 / 0 | 7 | 7066 |
| Foliage | 7 / 4827 | 0 / 0 | 2 / 1875 | 1 / 2468 | 0 / 0 | 10 | 9170 |
| Models and textures | 5 / 4061 | 11 / 5855 | 2 / 2651 | 1 / 2601 | 1 / 467 | 20 | 15635 |
| Visibility and pre-actors | 9 / 2514 | 3 / 1105 | 0 / 0 | 1 / 514 | 0 / 0 | 13 | 4133 |
| Views and frame | 0 / 0 | 0 / 0 | 2 / 4624 | 1 / 28 | 1 / 285 | 4 | 4937 |
| Effects | 6 / 4784 | 6 / 9649 | 2 / 31881 | 0 / 0 | 0 / 0 | 14 | 46314 |
| Total | 49 / 30722 | 30 / 28656 | 15 / 57093 | 8 / 14315 | 2 / 752 | 104 | 131538 |

In work on other branches: 17 functions, 15,500 instructions (whole sizes; `pass_dof` is 5,074 of it and only its gate is
done).

## What surprised

- **One group of about 23 small per-view functions blocks three roots.** The two scene job handlers `0x831f25a0` and
  `0x80ad5850` and `dynres_a` call the same functions. Port them once (C13, C14). With their two callers they are about 9,000 instructions;
  two levels of calls reach 13,300. 16 of them and the two handlers are in libs now (`gsys_SceneJobs.h`); the rows below are left.
- **The record draws are translated** (`gsys_RenderJob.h`; no test; run in the Deku Tree with `hr.spine`): `render_job_record` 0x80084de0, its 256 record
  loops (one template), `pass_draw_inline` 0x80681320, the state binds 0x80078b10 and 0x80077d60, the item draw 0x80078fc0,
  and in `gsys_MaterialBind.h` `draw_material_bind` 0x8008fc00 with what it calls (0x83604500, 0x802a03f0, 0x835c2690,
  0x83606290) and `occl_gating_a/b/c`; untested: no scene was seen to draw an index stream or blended vertex buffers.
  `hr.spine` runs them. The items' own draws (instanced, delegate, owner and effect
  items), the sampler update, a linked shape's draw and the env block's write run as libs' code too. They still call the
  game for the registration of samplers, the effects' and water's draws, other models' own draws, the environment
  objects' casts, and callbacks. The drawers have no test; `hr.spine_check` compares the NVN calls they make in two
  scenes, and the env block byte by byte. The paths those scenes do not take are untested.
- **The sun shadow's pass is translated** (package 8): `pass_sun_shadow`, its cascades, the allocation of its texture and
  `sun_shadow_view_end`. Left in the game: the debug display and `pass_sun_shadow_quality_init`, which draws nothing. The shadows of other lights drawn by this pass are untested.
- The water volumes' pass (`gsys_WaterVolumeDraw.cpp`): calls, textures and sampler settings compared in both scenes. Untested:
  cylinders, volumes that are one of a model's instances, and a frame that draws the pass without a volume in its list.
- The rest of package 8: neither scene reaches it. With its settings forced in Hyrule Field, the calls of the game's frame and libs'
  next frame were equal for the variance shadow map, the reduced depth, the shadow mask and the static shadow's target. Not run:
  the debug draw that changes the picture's colors (`pass_shadow_copy`), the other filters of the reduced depth, the shadow mask at half
  size, the static shadow in its own memory. Both places that end a view's shadow release everything, so the game never reduces.
- The G-buffer's merge, in `pass_linear_depth_grid`: its drawing and its five texture places are untested. No scene was seen to have a channel to merge.
- `pass_compute_12x1`: the copy of the colour drawn before (both of its draws), the debug colour and the block's ranges are untested.
- `pass_soft_edge_depth`: the copy within the list (the game does it only with a setting no scene was seen to have) is untested.
- `pass_scene_depth_helper`: the motion buffer, with its texture place, and the second camera kind are untested.
- `pass_depth_buffer`: the drawing of the last frame's textures (f_8351d020) is untested, only the clears ran.
- `f_802a81e0`: the rectangles (their values, the texture and the mesh draw) are untested. No scene was seen to ask for one.
- `pass_smaa_edge`: it has a compute and a graphics version, with three texture places each. Which one the scenes run was not looked up, so one may be untested.
- The foliage's dispatches: without the unified draw list (`DispatchDrawLists`, `DispatchGridDrawLists`), and the objects' own
  dispatches. Not looked up whether the scenes run them.
- `pass_occlusion_depth`: its color target, and queries with virtual functions of their own.
- `pass_decal_ao` and its layer draw (`gsys_DecalAo.cpp`): neither scene draws one.
- `pass_sky_lut`: both scenes make the first table, with both of its options. The second and third tables and the fill are untested.
- `pass_env_cubemap`: the compared frames blend two faces. The copy of all six faces was not compared, and the array of cubes was not looked up.
- `CubeTarget` (`agl_CubeTarget.cpp`): faces drawn at double size or with a depth texture are untested; only the capture draws those.
- The light clusters: the snapshot's were not compared. Whether the scenes use the occlusion data was not looked up.
- The cubes' capture (`gsys_EnvCubeDraw.cpp`): clearing a block compressed cube (f_8353c990: `agl_CompressedCopy.cpp`) is untested: never run, compiled only.
- The cubes' capture, untested: bake lights in the faces, cube arrays, faces drawn at double size, `ClearFaces`.
- The sky (`gsys_SkyDraw.cpp`): compared in Deku Tree and Hyrule Field child with one set of values each, the camera at rest. The cube's sky (depth tested) is compared too. Untested: any options of the program the two scenes do not use.
- The bake lights (`gsys_BakeLightDraw.cpp`): calls and values compared in the cubes of Deku Tree and Hyrule Field child; the equal brightness of the main view compared there too. Untested: the main view (its flag is off in both scenes) and infinitely long vectors.
- What the scene adds to a cube's face (`gsys_CubeFaceDraw.cpp`): the sky and the bake lights compared in both scenes. Untested or not known to have run: the effects, the sky models, the cube with one model only and the second kind of event.
- The cubes' filter (`agl_CubeFilter.cpp`, `Filter` in `gsys_EnvCubeDraw.cpp`): Deku Tree and Hyrule Field child use only the filter object, in the cube itself. The other cases are translated but untested (next line). Only a filter object of another class still goes to the game's `pass_cubemap_filter_caller`. Untested in the translated part: cube arrays and a roughness curve that is on. When too few samples lie above the surface, the game's loop in `MakeSamples` seems not to end; libs stops.
- The fluid's simulation (`gsys_FluidSim.cpp`): the calls of the usual step were compared in Deku Tree and Hyrule Field child. Untested: the change of layer, the event's programs, the last step of flag 21; the clear and the first step of a new area ran, but were not compared. The same in a view without effects (the game's `fluid_sim_gate`) was not looked up.
- The volume fog's volumes (`gsys_VolumeFogDraw.cpp`): compared in Deku Tree and Hyrule Field child, as part of the light phase. Which of the program's options they use was not looked up, so the area storages, the occlusion data and the option of flag 0 may be untested.
- The fog's depths and the fog around the water (`gsys_FogPrepass.cpp`): calls compared in Deku Tree and Hyrule Field child. The fluid's depth and fog (`gsys_FluidFog.cpp`): calls compared in Deku Tree only, no other scene was run that draws them; which kinds of fog and which quality were drawn was not looked up. The case without a half depth, and without the fluid's depth, was not looked up either.
- The small fog effects over the picture (`SceneDispatchSource::DrawReduced`, pass_fog_type3): calls compared in Deku Tree and Hyrule Field child. Not compared with values; that the effects themselves were visible was not looked up.
- The light sums of a finished cube (`CubeTarget::GatherSums`, f_8353f450), the pool's filter listener, the Gaussian blur (`CubeTarget::BlurLevels`, `CopyBlurred`) and the filter of a block compressed cube (`FilterCube` in `gsys_EnvCubeDraw.cpp`): untested, never run, compiled only. The copy back into the cube (`CubeTargetRef::CopyTo`, f_8353fde0, and `OutputObject::Draw`, f_8354c710), for pools that are not filtered in place: untested, never run, compiled only.
- The exposure sums: Hyrule Field makes all three, the Deku Tree one (which one was not looked up). Whether a parent's value is ever used (`GetParent`) was not looked up.
- `pass_vegetation_compute`: the foliage in the frame's own list, and the view that skips it, were not looked for.
- `pass_camera_alpha`: in Hyrule Field only its compute runs; in the Deku Tree it draws, but which shapes is not known.
- **Four foliage functions are on no list:** the cull frame start, the GPU list reset, object b's frame step and
  `report_reader_b`. `patches/cull_lists.c` replaces some of them today.
- **The environment update has a bigger parent.** `scene_env_wm_apply` (5,272) reads what `scene_env_wm_update` (4,120)
  wrote. Both read palettes. Whether the second is game logic is a choice, not a fact in the code.
- **`83bb56e0` loads animation events** (its strings say so). It is not picture code (guess).
- **The effect channel update looks huge but is not.** Its 1,950 call targets are copies of small readers.

The two largest chunks below are also split: C1 and C10 in the function tables are C1a / C1b and C10a / C10b under
"Chunks".

## Stale rows of hr/port/README.md (corrected here only)

| Row | What the row says | What libs has |
|---|---|---|
| 2 | `0x80a36910` and `0x80a3b500` not ported | Both, with tests (terrain_node_tree, terrain_residency) |
| line 41 (the duplicates table) | `0x835b8550` open | `gsys::UpdateModelUnits` |
| 46 | "all setup from channels" not ported | The setup of several modules is in libs; the channel reading itself is not |
| 51 | `fluid_update` not ported | Done on agent-vfx's branch (unmerged); the other functions of the row are in libs |
| 52 | Not ported | `0x80491580` (UpdateVolumeFog) and `0x80df8aa0` in libs |
| 54 | `0x80357060` not ported | In libs (SceneShadingAnalyzer::Update) |
| 56 | Record reads not ported | `0x82c1d750` whole, with test gather_list_read |
| 47, 48, 59 | Parts not ported | View cameras, light probe points and the texture bind are on agent-viewdata's branch |

Row 53 is right: `0x80b02db0` is still missing.

## Functions

"Unported callees" counts calls to functions no test runs. It leaves out operating system stubs, not heap or texture
helpers. Those helper classes (group runtime, heap, driver and OS) are not listed as rows.

### Shadows and post

| Function | Size | Unported callees (2 largest) | What it does | Kind | Needs first | Difficulty | Need: evidence | Owner | Chunk |
|---|---|---|---|---|---|---|---|---|---|
| `0x8026a9e0` pass_bloom_detect | 5265 | 10 (pass_bloom_blur, 80298d10) | Bloom: find the bright parts of the picture, start the blur | commands | the post context, temporary textures | H: long, many draws, 35 virtual calls | hr replaces: hr draws the bloom itself (hr/renderer.cpp) | - | skip |
| `0x80267200` pass_bloom_blur | 3575 | 2 (802a6d70, 80e5a620) | Bloom: the blur passes | commands | the bright part above | H: long | hr replaces: same | - | skip |
| `0x80298d10`  | 510 | 3 (80298a70, 802a6d70) | Helper of the bloom draws | commands | - | L | hr replaces: same (guess: not opened) | - | skip |
| `0x80280270` pass_dof | 5074 | 12 (80c73380, 802851c0) | Depth of field, final pass | commands | DofContext | M: gate and textures exist on the agent's branch, the passes are left | hr replaces: hr draws it; STOPGAP(dof-params) still needs its register values | agent-shadow (in work) | in work |
| `0x80c73380`  | 547 | 1 (835512b0) | Helper of the depth of field | commands | - | M | hr replaces: only reached from pass_dof (guess) | agent-shadow | in work |
| `0x802851c0`  | 358 | 0 (-) | Helper of the depth of field | commands | - | L | hr replaces: same (guess) | agent-shadow | in work |
| `0x80653a60` noise_render_common | 780 | 6 (ubo_ring_16mb, 809ebaf0) | Draws the noise volume slice by slice | commands | full screen triangle, temporary block | L | hr replaces: hr/renderer.cpp already draws the 64 slices | - | C11 |
| `0x80681320` pass_draw_inline | 2206 | 2 (draw_state_bind_d, 802798a0) | Draw a pass's records (DrawPassInline) | commands | queues, jobs, draw state | H: 2206, the hot draw loop | translated: `gsys_RenderJob.h` (no test; run in the Deku Tree); hr/env_cube_port.cpp still has its stubs | - | C11 |
| `0x80667d20` system_texture_table_write | 404 | 4 (desc_reregister, 80ce3570) | Fill a pass's system texture table | per frame | system textures | L | unclear: hr/shadow_port.cpp has an empty body; no game file decides it | - | C11 |
| `0x8049dd00` light_local_shadow_update | 2691 | 12 (80c4f790, 831e5480) | Local shadow: the part not covered by the box and camera tests | per frame | lights list | M: 2691 in all, the arithmetic and box parts are in libs | unclear: no sample scene has such a light: data question | - | C11 |

### Environment, fog, water, probes

| Function | Size | Unported callees (2 largest) | What it does | Kind | Needs first | Difficulty | Need: evidence | Owner | Chunk |
|---|---|---|---|---|---|---|---|---|---|
| `0x803da7d0` scene_env_wm_apply | 5272 | 30 (803dfcd0, scene_env_color_get) | Apply the weather and time environment to the scene | per frame | world manager, palette | H: 5272, 45 virtual calls | needed: row 49; c6, fog and light words come from it; hr takes results today | - | C1 |
| `0x803dfcd0`  | 1651 | 8 (83431710, 834314e0) | Blend colours between palettes (74 callers) | logic | palette | M: 1651 | done: `EnvSettings::HasFlag` (a yes/no question to the override settings, no blend) | - | C1 |
| `0x803e2380` scene_env_color_get | 438 | 4 (env_palette_color_get, 803e2a70) | Read one environment colour | logic | palette | L | done: `SceneEnvValues::GetColor` | - | C1 |
| `0x803e5420` env_chara_light_apply_override | 212 | 4 (803dfcd0, 8064a130) | Character light: the override | logic | palette | L | done: `CharaLightUpdater::ApplyOverride` | - | C1 |
| `0x803da300` env_volume_fog_set_fill | 164 | 1 (scene_env_color_get) | Fill the volume fog settings from the environment | logic | palette | L | done: `FillVolumeFogSet` | - | C1 |
| `0x803f1e40`  | 104 | 4 (803dfcd0, 803f2130) | Colour helper (guess) | logic | palette | L | done: `EnvValues448::GetColor` | - | C1 |
| `0x803dfa90` env_chara_light_apply | 94 | 2 (8064a130, shading_analyzer_chara_light_curve) | Character light: apply | logic | palette | L | done: `CharaLightUpdater::Apply` | - | C1 |
| `0x831fa050` math_color_temperature_to_rgb | 203 | 0 (-) | Colour temperature to RGB | logic | - | L | done: `CalcColorTemperature` | - | C1 |
| `0x8045fd50`  | 89 | 2 (80460170, 80038900) | Parameter lookup (guess) | logic | parameters | L | not ported: it looks an entry up by name and queues the object (so likely an event, I; no palette or parameter); called once, from C1a | - | C1 |
| `0x83440280`  | 125 | 0 (-) | Parameter visit (guess) | logic | parameters | L | done: `SceneEnvValues::GetVector` | - | C1 |
| `0x803ccba0`  | 115 | 2 (83434840, 83434c30) | Parameter visit (guess) | logic | parameters | L | done: `EnvValues448::GetVector` | - | C1 |
| `0x803e16a0` exposure_env_set | 86 | 0 (-) | Set the exposure environment | logic | - | L | done before: `SetExposureEnv` | - | C1 |
| `0x803ce120` scene_env_wm_update | 4120 | 29 (803dfcd0, 803d32a0) | Update the weather and time environment (light direction, EV) | per frame | palette, clock | H: 4120, guards and game state | ours: libs `gsys::WorldEnv::Update`, run by hr each frame (`hr/world_env_port.cpp`) | - | C2 done |
| `0x834378d0`  | 2348 | 10 (804029e0, 8343ba70) | Blends the base, area, event and local palette layers | logic | - | M | libs `gsys::EnvBaseSource::Update`; hr runs it as a check only | - | C2 done |
| `0x803d4840`  | 1759 | 14 (803aaef0, 803d71c0) | Player side of the environment (called by actor_player_calc) | logic | game state | H: 1759, locks and events | game logic: caller is player logic | - | skip |
| `0x832c4c40`  | 6387 | 57 (804b7ea0, 804c7780) | Player and wind words | logic | game state | H: 6387 | game logic: row 61: game logic, keep as input | - | skip |
| `0x803e9130`  | 525 | 9 (803ea400, 803e9d90) | Player and wind words, second writer | logic | game state | M | game logic: row 61 | - | skip |
| `0x80a634d0` player_param_env_words_set | 33 | 2 (80a63560, player_game_param_3d0_get) | Writes player words to the environment | logic | - | L | game logic: row 61 | - | skip |
| `0x80b02db0`  | 633 | 0 (-) | Flag map reader beside the volume flags | logic | the flag map | L: 633 but no own callees | unclear: the map's filler is unknown | - | C3 |
| `0x80366e00` env_light_gather | 291 | 0 (-) | Gather the environment's lights (GatherEnvLights) | per frame | light objects (virtual) | M: 28 virtual calls | needed: weak stand-in in gsys_Env.cpp | - | C3 |
| `0x80075d40` ubo_view_small_block_write | 259 | 0 (-) | Small per view block (WriteSmallViewBlock) | per frame | view block | L | needed: declared, hr has an empty body | - | C3 |
| `0x80354ac0` ubo_view_pool_write | 559 | 0 (-) | Per view camera pool block (env cube faces, small views) | per frame | view block | M | needed: tests stub it twice | - | C3 |
| `0x8048b8a0` fluid_update | 1682 | 2 (8113f450, 80bec0b0) | Fluid simulation update | per frame | - | M | needed: weak stand-in | agent-vfx (done, unmerged) | in work |
| `0x8083fba0` bake_scene_stream_update | 1771 | 19 (bake_stream_candidates_sort, 80845540) | Choose and load the bake files near the player | resource loading | loader, file jobs | H: 1771, many loader callees | unclear: hr/bake.cpp has its own rule (STOPGAP bake-stream-base) | - | C4 |
| `0x80842640` bake_stream_candidates_sort | 1173 | 3 (832978c0, 808438a0) | Sort of the bake candidates (std::sort) | logic | - | L: replace by std::sort | hr replaces: std::sort | - | C4 |
| `0x80845540`  | 526 | 9 (801b4870, 80fd2c00) | Bake file loading step | resource loading | loader | M | unclear: same as 8083fba0 | - | C4 |
| `0x80841fb0`  | 213 | 3 (801b4090, 80dcbe70) | Bake helper | resource loading | loader | L | unclear: same | - | C4 |
| `0x80841840` probe_stream_level_update | 159 | 1 (probe_stream_request_push) | Light probe level update | resource loading | loader | L | unclear: same | - | C4 |
| `0x80c5c5a0` gpu_calc_block_create | 1082 | 2 (8093e230, ubo_object_block_alloc) | Create the light probe blocks | setup | memory | M | unclear: row 59; hr hands over bytes | agent-viewdata (probe storage, in work: check) | C4 |
| `0x80364080` cull_gpu_dispatch | 649 | 2 (ubo_ring_16mb, 80296b40) | Light probes at the models' points | commands | probe block | M | needed: row 59 | agent-viewdata (done, unmerged) | in work |
| `0x802a67c0` shader_program_texture_bind | 320 | 4 (desc_reregister, sampler_desc_register) | Bind a texture to a program's slot | commands | - | L | needed: callee of many passes | agent-viewdata (done, unmerged) | in work |
| `0x80839fc0` scene_banc_shadow_setting_apply | 361 | 31 (8083abe0, 8083aaf0) | Apply a stage's shadow settings | setup | banc parameters | L: 25 tiny getters | needed: rendering_mode test already stubs its callees | - | skip |

### Terrain

| Function | Size | Unported callees (2 largest) | What it does | Kind | Needs first | Difficulty | Need: evidence | Owner | Chunk |
|---|---|---|---|---|---|---|---|---|---|
| `0x80b0c4e0` terrain_scene_load | 585 | 10 (tera_scene_init, 80a38110) | Build and load the terrain scene | setup | terrain scene, loader | M | needed: row 67 | - | C5 |
| `0x80a38800` tera_scene_init | 1065 | 7 (80a38500, sead_exp_heap_create_b) | Set up the terrain scene (views, blocks) | setup | memory, blocks | M: 1065 | needed: called by 80b0c4e0 | - | C5 |
| `0x80a320e0`  | 1104 | 0 (-) | Callee of the scene set up (guess: view set up) | setup | - | M: 1104 | needed: same | - | C5 |
| `0x80a31e80` tera_scene_ctor | 152 | 1 (80a320e0) | Terrain scene constructor | setup | - | L | needed: same | - | C5 |
| `0x80a34fa0` tera_scene_load_tscb | 1274 | 8 (tera_scene_unload, 80a371d0) | Scene file read, colours and texture layers (SetUpMaterialTextures part) | setup | scene file | M | needed: declared, not defined | agent-terrain (near) | C5 |
| `0x80a3a6a0` tera_residency_nodes_change | 333 | 0 (-) | Residency: request and drop nodes | resource loading | node textures | M | needed: callee of 80a3b500 | - | C5 |
| `0x80902560` terrain_streams_create | 2553 | 10 (80905050, 80904fa0) | Make terrain vertex and index pools | setup | memory | M: 2553, all but the grid loop | hr replaces: hr makes its own buffers | - | skip |
| `0x80a34330` tera_scene_unload | 186 | 2 (80a34820, 80a34620) | Unload the terrain scene | setup | - | L | needed: needed for map changes | agent-terrain (in work) | in work |
| `0x82ee2d80` tera_scene_game_setup | 788 | 2 (8083b650, 8083f7c0) | Terrain game set up, stage search | setup | stage name | L | needed: - | agent-terrain (in work) | in work |
| `0x80a36910` tera_node_get_or_create | 437 | 0 (-) | Get or create a terrain node | logic | - | - | already in libs (stale row): test terrain_node_tree and libs have it: README row 2 is stale | - | - |
| `0x80a3b500` tera_residency_update | 325 | 1 (tera_residency_nodes_change) | Residency difference | logic | - | - | already in libs (stale row): test terrain_residency has it: row 2 is stale | - | - |

### Foliage

| Function | Size | Unported callees (2 largest) | What it does | Kind | Needs first | Difficulty | Need: evidence | Owner | Chunk |
|---|---|---|---|---|---|---|---|---|---|
| `0x801a7a60`  | 1625 | 5 (83564aa0, 80602830) | Bind a foliage mesh draw record (BindMeshDrawRecord) | commands | programs, vertex state | M: 1625, 14 callers | hr replaces: hr/foliage.cpp draws; weak stand-in | - | C6 |
| `0x801a5d00`  | 250 | 0 (-) | Bind the draw settings (BindMeshDrawSettings) | commands | - | L | hr replaces: weak stand-in | - | C6 |
| `0x808a3050` ubo_env_block_write | 1205 | 1 (834a51e0) | Write the environment block on its first bind (WriteEnvUniformBlock) | per frame | environment | M: 1205, 31 virtual | needed: weak stand-in; also needed by cull, mesh placement and probes | - | C6 |
| `0x805879e0` cull_frame_begin | 82 | 2 (cull_gpu_lists_reset, cull_object_b_frame) | Cull frame start: reset the GPU lists | per frame | - | L | needed: found by this pass, not in any list | - | C7 |
| `0x80361c80` cull_gpu_lists_reset | 1241 | 2 (report_reader_b, cull_gpu_list_reset_one) | Reset every GPU culling list and read counts | per frame | GPU lists | M: 1241 | needed: hr has patch cull_lists.c in its place (unclear if hr needs it) | - | C7 |
| `0x80362ff0` report_reader_b | 435 | 0 (-) | Read a header list | per frame | - | L | needed: only called from the reset | - | C7 |
| `0x80586fd0` cull_object_b_frame | 639 | 3 (std_atomic_wait_backoff, 82c21c30) | Culling object b's frame step (grass cut read) | per frame | GPU lists | M | needed: grass cut goes back to game logic (answers.md) | - | C7 |
| `0x8058cb20` foliage_actor_contacts_update | 2468 | 14 (foliage_bone_segment_push_a, foliage_contact_point_push) | Player and actor contacts pushed to the foliage | logic | actor state | M: 2468 | game logic: called from player_movement: seam value | - | skip |
| `0x80cb4c40` vegetation_default4leaf_params | 655 | 1 (80cb5680) | Default 4 leaf parameters | logic | - | L | needed: found by this pass | - | C7 |
| `0x80cb4350` vegetation_default8leaf_params | 570 | 1 (80cb5680) | Default 8 leaf parameters | logic | - | L | needed: same | - | C7 |

### Models and textures

| Function | Size | Unported callees (2 largest) | What it does | Kind | Needs first | Difficulty | Need: evidence | Owner | Chunk |
|---|---|---|---|---|---|---|---|---|---|
| `0x80c7bd00` job_list_build_b | 2420 | 40 (model_unit_init, 809ca980) | Build the render jobs and the pipeline (rest) | setup | every module | H: 54 calls in many modules | needed: wholesale phase; most of it makes engine memory hr replaces | - | C8 |
| `0x809ca980`  | 493 | 20 (835bab80, 835a3e00) | Pipeline module set up | setup | heap | M | unclear: callee of 80c7bd00 (guess) | - | C8 |
| `0x808269d0`  | 447 | 28 (809cb970, 834c1780) | View environment blocks set up | setup | - | M | unclear: same | - | C8 |
| `0x809cf1d0`  | 383 | 7 (80037980, 8355e9e0) | Pipeline module set up | setup | - | M | unclear: same | - | C8 |
| `0x80ec3c70` scene_stages_init | 313 | 14 (807d1720, model_unit_init) | Scene stages | setup | - | L | needed: same | - | C8 |
| `0x80ddd1b0`  | 307 | 7 (80ddcd50, 80ddc9f0) | Pipeline module set up | setup | - | L | unclear: same | - | C8 |
| `0x809dcd00` model_group_create | 295 | 1 (809dd1a0) | Model group: create | setup | - | L | needed: same | - | C8 |
| `0x8051c740` model_unit_init | 887 | 13 (model_autoplay_anim_bind, 8051e0a0) | Model unit: init | setup | - | - | already in libs: `gsys::InitModelUnit` (test model_unit_init). Not its block memory (0x8051c4e0, 0x8051c620, 0x8051c180): hr replaces GPU memory | - | - |
| `0x809bd550` model_autoplay_anim_bind | 560 | 10 (809bcbe0, 809bde10) | Bind a unit's automatic animations | setup | - | - | already in libs: `gsys::BindModelAutoAnims` (test model_auto_anims). The objects' own functions: the next two rows | - | - |
| `0x814f46d0`, `0x814fd300`, `0x814fca70` and their classes' other functions | 2,317 | (814f44a0, 814fd5a0, 814fcae0) | Animation objects: binds of all three classes; calculate and apply of materials and bone visibility | per frame | animations | - | already in libs: `nn::g3d::SkeletalAnimObj`, `MaterialAnimObj`, `BoneVisibilityAnimObj` (test model_anim_objs) | - | - |
| `0x814ee4a0`, `0x814efd20` | 864 | (814ed4c0, 814ef870) | Float animation curves with every reader | per frame | animations | - | already in libs: `agl::ResAnimCurve::EvalFloat` (test anim_curve_float) | - | - |
| `0x802c73c0`, `0x814f5000`, `0x814f4f80`, `0x814ee5c0` | 1,650 | (814f2e00, 814f3500, 80753fd0, 814f5120) | Skeletal animation, mode 0: start pose, calculate, apply, rotation curves | per frame | animations | - | already in libs: `nn::g3d::SkeletalAnimObj`, `agl::ResAnimCurve::EvalRotation`. The start pose is tested (model_anim_objs); calculate, apply and the rotation curves are ported, not tested | - | - |
| `0x814f2f00`, `0x814f3620`, `0x814f3900`, `0x814f3d80`, `0x80ad5e20` | 2,250 (estimate) | (814f47c0, 814f4a20, 814f30c0, 814f3280, 814f98a0..814f9ff0) | Skeletal animation, modes 1 to 3 (another skeleton's, mirrored). The files need them: 55 skeleton files come with animations, at least 11 unlike the model's own (Hylians, Gorons, Octorok); 7 skeletons have a mirror table (Stalchild, Lizalfos, Skulltula, Bongo Bongo) | per frame | animations | - | already in libs: `nn::g3d::SkeletalAnimObj::Bind(BindArgument)`. Ported, not tested | - | - |
| `0x802c83c0`, `0x814f8f60`, `0x802c8480`, `0x802c7350`, `0x814f9460` | 4,900 (estimate) | (814f5740..814f5ef0, 814f9000, 814fab70, 814fb350) | Mixed skeletal poses | per frame | animations | - | already in libs: `nn::g3d::SkeletalAnimBlender`. Ported, not tested. | - | - |
| `0x814fe6c0` | 571 | (814fe860) | Material animation, part way | per frame | animations | - | already in libs: `nn::g3d::MaterialAnimObj::ApplyTo` with a weight. Ported, not tested | - | - |
| `0x8051e0a0` | 370 | 6 (814e6fe0, 814e74a0) | Make the model object | setup | - | - | already in libs: `nn::g3d::ModelObj::Initialize` (test g3d_model_obj) | - | - |
| `0x80516f10` material_set_build | 264 | 2 (model_shape_flags_from_material, material_set_ctor) | Build the material set | setup | - | - | already in libs: `gsys::BuildModelMaterialSet` (test material_set_build) | - | - |
| `0x8051bd80` | 249 | 3 (814e6fe0, 80450a40) | Size of the model object | setup | - | - | already in libs: `nn::g3d::ModelObj::InitializeArgument` (test g3d_model_obj) | - | - |
| `0x806002e0` shape_list_build_instance | 2181 | 11 (83564aa0, job_gpu_sync) | Record a shape's own command list | commands | - | M: 2181, 62 virtual | hr replaces: retiring-the-engine-frame.md: nothing needs it; hr throws Unreached | - | skip |
| `0x835b8550`  | 1149 | 0 (-) | Update a model unit | - | - | - | already in libs (stale row): the same as gsys::UpdateModelUnits (README line 41) | - | - |
| `0x82dfa8a0` model_component_calc | 2601 | 28 (803c8bb0, 803adb00) | An actor's component update | per frame | game state | H: 2601, 11000 in callees | game logic: row 14: only the two by-name writes touch a block; they are ported | - | skip |
| `0x80520a20` | 638 | 2 (8022e220, 80a54f40) | An effect module's per-frame step: reads an actor's models and writes tables of its own | per frame | effects | M | unclear: not a fade of materials. Its only pointer (0x84b3a180) is in the effect library's tables (a neighbour, 0x80a54870, reads emitters); it writes no material. Whether an effect file uses the module is not checked | - | C15 (guess) |
| `0x805c5ca0` texres_request | 1322 | 13 (texdata_create, texres_register_file) | Request a texture by name | resource loading | texture manager | M: 1322 | unclear: hr/model.cpp resolves names itself | agent-texstream (next, guess) | C10 |
| `0x80798d00` texdata_create | 470 | 10 (texdata_evict, 8079d540) | Create a texture | resource loading | device | M | hr replaces: hr makes its textures | - | C10 |
| `0x83ad27c0` texres_register_file | 462 | 6 (809ef1e0, texres_release) | Register a texture file | resource loading | loader | M | unclear: callee of 805c5ca0 | - | C10 |
| `0x809ef1e0`  | 385 | 1 (texheap_mark_evictable) | Texture set up (guess) | resource loading | - | M | unclear: same | - | C10 |
| `0x80517d80` texres_release | 380 | 2 (texdata_evict, texheap_mark_evictable) | Release a texture resource | resource loading | - | M | unclear: test texture_rollback stubs it | - | C10 |
| `0x83bb56e0`  | 467 | 5 (814eacc0, texres_load_file) | Load animation event files | resource loading | loader | M | dead / unused: strings "AnimationEvent/%s.baev": animation events, not pictures (guess) | - | skip |
| `0x803fbc80`  | 591 | 2 (8071fa60, 8071b8f0) | Build a file path for a resource | logic | - | L | needed: libs declares ResolveParamPath | - | C10 |
| `0x8071fa60`  | 1676 | 2 (8071b8f0, 8382ffc0) | Callee of the path builder (guess: string tables) | logic | - | M | unclear: same | - | C10 |
| `0x83bc2a30`  | 442 | 3 (805d5850, 80e91760) | Tag test of an actor parameter | logic | tag file | L | needed: libs declares HasFileTag | - | C10 |
| `0x8079b260`  | 572 | 2 (8079a690, 809eec20) | Take a texture name lock | logic | - | - | needed: - | agent-texstream (in work) | in work |
| `0x8079cbd0`  | 592 | 1 (8079c620) | Release a texture name lock | logic | - | - | needed: - | agent-texstream (in work) | in work |

### Visibility and pre-actors

| Function | Size | Unported callees (2 largest) | What it does | Kind | Needs first | Difficulty | Need: evidence | Owner | Chunk |
|---|---|---|---|---|---|---|---|---|---|
| `0x83b06a60`  | 187 | 0 (-) | Pre-actor: are the resources loaded | resource loading | loader state | L | needed: called twice from 83b0a9e0 | - | C12 |
| `0x83b0d8c0`  | 211 | 0 (-) | Pre-actor: part of the model side | per frame | - | L | needed: also used by model set up | - | C12 |
| `0x83b0ea10`  | 334 | 5 (bake_entry_bind, bake_entry_bind_check) | Pre-actor: bind its bake entry | per frame | bake entries | L | needed: light-probes.md | - | C12 |
| `0x83b0ef50`  | 168 | 0 (-) | Pre-actor: part of the model side | per frame | - | L | needed: - | - | C12 |
| `0x83b0a9e0` actor_preactor_render_update | 1566 | 10 (83bf4030, 83bf3ad0) | Pre-actor render update (rest) | per frame | all above | M: 1566, about half in libs | needed: row 65 | - | C12 |
| `0x83bf4030`  | 435 | 2 (83bf4cf0, 808f0ed0) | Pre-actor load step | resource loading | loader | M | unclear: test preactor_loads stubs it | - | C12 |
| `0x83bf3ad0`  | 342 | 2 (elink_instance_build, 83bf4cf0) | Pre-actor load step | resource loading | loader | M | unclear: same | - | C12 |
| `0x80715430`  | 328 | 2 (801b13c0, 80717dd0) | Pre-actor load step | resource loading | loader | L | unclear: same | - | C12 |
| `0x80431560` bake_entry_bind | 255 | 1 (bake_entry_resolve) | Bake entry bind | per frame | bake entries | L | needed: callee of 83b0ea10 | - | C12 |
| `0x80430d00` bake_entry_bind_check | 226 | 0 (-) | Bake entry bind check | per frame | - | L | needed: same | - | C12 |
| `0x83b0dcd0`  | 222 | 0 (-) | Bake entry helper | per frame | - | L | needed: same | - | C12 |
| `0x83b0e200` bake_entry_words_build | 145 | 0 (-) | Bake entry words | per frame | - | L | needed: same | - | C12 |
| `0x800b34d0`  | 514 | 19 (828abae0, 83aebb90) | Game expressions (operators) | logic | - | L: 19 tiny callees | game logic: game script values; stubbed on purpose | - | skip |

### Scene job values without a reader in hr

hr does not compute these. Each was searched for in hr, hrhost and the scene pipeline `0x80660320`; nothing in hr uses them.

| Value | Who reads it in the game | State |
|---|---|---|
| Shadow boxes (scene +0xb60) | Passed to `pass_depth_probes` and `pass_wet_mask`; other reads in the pipeline were not followed | hr draws neither pass |
| Sun occlusion (+0xb50) | `pass_scene_dispatch` writes the result; who reads it is not found | hr only clears the buffer |
| Stars (+0xc38) | `pass_stars` | hr does not draw stars |
| GPU cull camera (+0xc80) | `cull_gpu_dispatch` (light probes) | hr has its own probe step; whether it needs the camera is not checked |
| Item camera, view requests (+0xc40), `EnvAf8` (+0xaf8) | No reader found | Not proven unused |
| Water volumes' fall boxes | They go into the shadow boxes | No reader, as the shadow boxes |

The view handler (`0x80ad5850`) runs in hr on a scene of its own (`hr/scene_view_jobs.h`) for the jobs hr has a reader for
and the inputs of: depth of field, screen-space shadow, water volumes. SSAO's block comes from the renderer; the local
shadows' cameras from `hr/local_shadow_draw.cpp`.

The frame handler (`0x831f25a0`) does not run in hr. Of its jobs hr uses the white balance (computed by hr with
`EnvWhiteBalance`), the cube frame (`hr/env_cube_port.cpp`) and the water volumes' bodies (`hr/water_port.cpp`, from the
game's physics). The other jobs are game state (actors, the shading readback) or have no reader.

### Views and frame

"Ported, not tested" rows are in libs, but no test runs them: `gsys_SceneActors.cpp`, `gsys_SceneActorFades.cpp`,
`gsys_WaterVolumeUpdate.cpp`. The same is true of `0x803521d0` with `0x8034bb40` (`gsys_LightElements.cpp`), `0x83572370`
(`gsys_GpuDebug.cpp`) and `0x831e4400` (`gsys_ShadowBoxes.cpp`).

| Function | Size | Unported callees (2 largest) | What it does | Kind | Needs first | Difficulty | Need: evidence | Owner | Chunk |
|---|---|---|---|---|---|---|---|---|---|
| `0x8002b300`  | 1026 | 4 (8002c370, water_volume_register_actor) | Walks the actors, registers their water volumes and environment objects | per frame | view records | M: 1026 | ported, not tested | - | C13 |
| `0x80356530`  | 714 | 10 (800370a0, 807857f0) | Registers actors with environment objects and fades the objects' values by the time of day | per frame | locks | M: 714 | ported, not tested | - | C13 |
| `0x80357ec0`  | 595 | 6 (80358820, 80f29b20) | Water volumes' frame step: a ray query, shadow boxes, material parameters | per frame | locks | M: 595 | ported, not tested | - | C13 |
| `0x80358820`  | 624 | 1 (80359200) | Its look-up of material parameters by name | logic | - | M | ported, not tested | - | C13 |
| `0x8034f440` dynres_gpu_timing_read | 285 | 0 (-) | Read the GPU timing | per frame | timings | L | dead / unused: label: no reads at 60 fps in Kokiri or Market | - | C13 |
| `0x835afcb0` group_calc_job | 28 | 2 (802d0ca0, group_anim_apply_job) | Group calc job: animations, nodes | per frame | model groups | L, but its callees (1300) are animations | game logic: injection.md: the pose crosses the seam here | - | skip |
| `0x8034dac0` dynres_a | 1255 | 30 (8002b300, 80356530) | The frame's jobs | per frame | - | - | needed: - | agent-cull (done, unmerged) | in work |
| `0x807ce270` view_bias_table_update | 238 | 2 (807ce630, 807ce1f0) | View bias table | per frame | - | - | needed: - | agent-cull (done, unmerged) | in work |
| `0x800ad2b0` job_calc_once_a | 356 | 3 (836d3640, 836c06d0) | Effects' single calc | per frame | - | - | needed: - | agent-cull (done, unmerged) | in work |
| `0x807f6960`  | 572 | 1 (835b3300) | Dynamic resolution update | per frame | - | - | needed: - | agent-cull (in work) | in work |
| `0x806dc520` ubo_view_camera_write | 1532 | 0 (-) | View camera block, rest | per frame | - | - | needed: row 48 | agent-viewdata (done, unmerged) | in work |
| `0x80364ee0` ubo_model_scene_view_write | 661 | 0 (-) | View scene block | per frame | - | - | needed: row 48 | agent-viewdata (done, unmerged) | in work |
| `0x8007b3c0` ubo_view_m19_write | 84 | 0 (-) | View block member 19 | per frame | - | - | needed: row 48 | agent-viewdata (done, unmerged) | in work |
| `0x8007fe60` job_scheduler | 3338 | 35 (render_job_record, 80130600) | Job scheduler, rest | per frame | every job | H: 3338, 36 unported callees | hr replaces: hr owns its frame: only view words and job cut are needed and ported | - | skip |
| `0x80083960` job_scheduler_virtual | 1286 | 28 (render_job_record, layer_list_record_post) | Job scheduler, other copy, rest | per frame | every job | H | hr replaces: same | - | skip |

### Effects

| Function | Size | Unported callees (2 largest) | What it does | Kind | Needs first | Difficulty | Need: evidence | Owner | Chunk |
|---|---|---|---|---|---|---|---|---|---|
| `0x812f5340`  | 5484 | 1950 (81327dc0, 813290c0) | Channel update: generated call table | logic | channel table | M: 5484, but its 1950 targets are copies of small readers | nothing left: the scan below shows that the list it updates holds only curves by emitter time, and libs has all 61 of them | - | C15 |
| `0x812c9aa0`  | 976 | 155 (812eafc0, 812ebac0) | Lifespan channel, rest | logic | - | L | nothing left: the scan below shows constants and curves by emitter time only, and libs has both | - | C15 |
| `0x81464fd0`  | 31276 | 0 (-) | Find a curve by its id | logic | - | L: a 31276 instruction switch, replace by a table | hr replaces: libs vfx_Curve looks up by id | - | skip |
| `0x812ef8c0` vfx_boot_effect_hot_b | 167 | 3 (812f2f40, 8087f940) | Set up an effect file's channels | setup | - | M | done for the kinds files use: `vfx_Channel.cpp`, test `vfx_channels` | - | C15 |
| `0x812f2f40`  | 1261 | 3 (812f4620, 812f4d40) | Channel set up, recursive step | setup | - | M: 1261 | done for the kinds files use: `vfx_Channel.cpp`, test `vfx_channels` | - | C15 |
| `0x812efb80` vfx_attr_buffer_init | 252 | 9 (vfx_attr_channel_defaults, 812ef2a0) | Fill a particle attribute buffer | setup | channel layout | L | done for the kinds files use: `vfx_Channel.cpp`, test `vfx_channels` | - | C15 |
| `0x81337e80` vfx_attr_channel_defaults | 1207 | 62 (81348200, 813581e0) | Default values of each channel | setup | channel layout | M: 1207 | done for the kinds files use: `vfx_Channel.cpp`, test `vfx_channels` | - | C15 |
| `0x812ef2a0`  | 307 | 46 (812f2320, 812f1890) | Attribute buffer helper | setup | - | L | done for the kinds files use: `vfx_Channel.cpp`, test `vfx_channels` | - | C15 |
| `0x81269280` vfx_emitter_channel_hashes | 375 | 2 (cityhash64, vfx_channel_path_join) | Names of an emitter's channels | setup | - | L | done: `EmitterOwner::CalcChannelIds` with the real name hash (`CalcNameHash`), test `vfx_channels` | - | C15 |
| `0x8128e0c0` vfx_particle_renderer_res_init | 1323 | 42 (80442be0, cityhash64) | Particle renderer: set up from channels | setup | channels | - | done: libs vfx_ParticleResource.cpp, test vfx_particle_resource (the drivers' states are stubs; cb3: only its slot is found here) | - | C16 |
| `0x812964a0`  | 1123 | 35 (81297730, cityhash64) | Renderer set up, another kind | setup | channels | M: 1123 | not needed: the StripeConnection renderer, which no file uses | - | C16 |
| `0x81272760` vfx_resource_load | 1320 | 35 (812a9700, 81271340) | Load an effect file | setup | file | - | done: libs vfx_ResourceFile.cpp with the look-ups, test vfx_resource_load. Stubs, not ported: a set owner's setup 0x81271340 (717), a mesh's 0x812a9700, a shader file's, the release 0x81273c00, the textures (the driver) | - | C16 |
| `0x81273c00`  | 605 | 12 (81271f80, 812aa760) | Effect textures from a file | setup | textures | M: 605 | hr replaces: hr makes its textures | - | skip |

### What the effect files use

Counted on 2026-12-02 by reading all 1,432 `Effect/*.vsetb.byml.zs` files with `tools/dump/ptcl.py` (none failed): every
channel and every module or renderer name in 6,888 effect sets with 23,797 emitters. A count is the number of uses, then
(of files).

**Channel kinds (C15).** The owners' 10.9 million channels are all constants. Of the 125 kinds the engine has, files use:

- constants: kinds 0 to 2, 3 to 12, 13 to 34, 40 and 47 to 49, and 50 (empty);
- curves, only for values of an emitter or a particle: 69 (float, 23,608), 75 (float2, 141), 81 (float3, 51,203),
  108 (int, 73);
- 80 (pick from a list with a random number, 1,598).

Curves read the emitter's time (input 3), the particle's age (5) or its life (8). Int curves read only the time. Every
used curve has 2 to 21 keys. **The other kinds are not needed.**

Curve functions: the files name 61 of them for the emitter's time, and libs has all 61. They name more for the particle's
age (40), its life (51) and for picking (6). libs only finds those that are also used for time. A curve by age or life is
never in the list that the CPU updates each frame (`IsAnimated`). Not checked: whether other CPU code calls one.

**Renderers.** Vfx2Particle 21,723 (1,397), LightRenderer 1,758 (525), HistoricalStripe2 184 (43), VolumeRenderer 68 (33),
RadialBlur 48 (25), HistoricalStripe1 16 (11). StripeConnection: none.

**Modules (C17).** Every emitter has: Acceleration, BasicChannels, CustomParticleChannels, EmitterMatrixPerParticle,
EmitterTransform, FadeIn, FadeOut, InitialVelocitySetting, ParticleFollowType, ParticleLifetime, RandomMomentum, Randomness,
SimulationSettings, Vfx2Physics. All but one have UserDefinedChannel. 21,257 have InheritEmitterVelocity. The other modules
that the files use:

| Module | Emitters (files) | Module | Emitters (files) |
|---|---|---|---|
| EmissionTimeBased | 22,521 (1,411) | EmissionDistanceBased | 1,276 (308) |
| EmitterShapePoint | 9,513 (1,032) | EmitterShapeCircleEvenlyDivided | 3,906 (636) |
| EmitterShapeSphereVolume | 1,964 (452) | EmitterShapeCircleVolume | 1,682 (367) |
| EmitterShapeSphereEvenlyDivided64 | 1,387 (308) | EmitterShapeMesh | 1,229 (251) |
| EmitterShapeLineEvenlyDivided | 807 (218) | EmitterShapeSphere | 727 (259) |
| EmitterShapeCylinderVolume | 586 (109) | EmitterShapeCubeVolume | 560 (131) |
| EmitterShapeLine | 347 (107) | EmitterShapeCircle | 311 (127) |
| EmitterShapeSphereEvenlyDivided | 261 (107) | EmitterShapeCylinder | 255 (45) |
| EmitterShapeRectangle | 150 (55) | EmitterShapeCube | 112 (39) |
| EmissionSettings | 2,468 (317) | GpuNoise | 2,004 (503) |
| GlobalWind | 1,330 (440) | CurlNoise | 1,037 (308) |
| Spin | 963 (186) | WindWaterSurfaceInteraction | 299 (113) |
| AddToPosition | 270 (44) | Convergence | 250 (83) |
| WaterFlow | 139 (15) | FluidInteraction | 123 (82) |
| MagneticForce | 81 (17) | Vfx2Random | 68 (8) |
| ParticleDirection | 49 (5) | Confetti | 34 (18) |
| WeaponBlurEmitter | 26 (19) | SimpleCollision | 18 (13) |
| Accumulation | 17 (3) | AttachParticlesOnCrowd | 4 (4) |

Not checked: which of these also have work on the CPU (a module can be pure shader input). That decides C17's size.

## Weak stand-ins and declared functions

`git grep '__attribute__((weak))' libs/src` finds 71 stand-ins in these files:

- `gsys_Env.cpp`: 29, mostly parameter handles, the murmur hash, mutexes and lists that other libs files already
  define. Real gaps: `GatherEnvLights` and `EnvWaterSurface::Update` (its address was not looked up).
  `EnvFluid::Update` is done on a branch. `RmSkyGround::UpdateAtmosphere`, the height map words and the fog have definitions in libs
  that hr does not bind yet (guess: check before deleting the stand-ins).
- `gsys_Foliage.cpp`: 23, mostly getters of game singletons. Real gaps: C6 and `FoliageCtxObject` and `GetWind` (virtual
  game objects: keep as input).
- `tera_*`, `agl_DrawContext.cpp`, `gsys_ModelViews.cpp`: memory flushes, thread numbers, heaps (driver class).

A link check of the built libs shows 395 undefined symbols of the engine's namespaces. Nearly all are operating system,
heap, program, render target and game singletons that hr's hosts answer.

## What hr needs per area, and the smallest chain to connect

Every area needs the same three Vulkan pieces, which already exist in small form in `hr/renderer.cpp`:
`ClusterBackend` (compute: program, blocks, dispatch, barrier) and `PassDraws` (the same plus draws, textures, queries and
render targets). Both are written for one caller each. Making `PassDraws` a file of its own, with a texture table
and a program table, is the one piece of shared work to do first (call it C0: about 600 lines of hr code, no engine code).

| Area | Inputs per frame | State across frames | Load-time set-up | hr resources and draws | Smallest chain |
|---|---|---|---|---|---|
| Shadows and post | post context values, depth, colour | exposure, focus | post parameters | temporary textures with mip levels | `DofStage::Draw` with DofContext: five passes, all in libs, after agent-shadow's final pass |
| Environment, fog, water | palette, player and wind words, clock | fog history, wind clocks, fluid field | parameter objects | blocks of c6 | `UpdateSceneEnv` runs already: bind `UpdateVolumeFog` and `GatherEnvLights` in place of the feeds |
| Light probes | model points, probe block bytes | probe streams | `gpu_calc_block_create` | one compute program | `LightProbePoints::Dispatch` on `ClusterBackend` |
| Terrain | eye, views, stage name | node tree, residency | scene and material files | tile uploads exist | Load by name, residency update, tile upload: `terrain_stream_load` after C5 |
| Foliage | camera, wind, occlusion block | GPU list copies, unit lists | parameter blocks | compute dispatches, indirect draws | Cull context update (already runs), cull dispatch on `ClusterBackend`, then compare the counts |
| Models and textures | bfres, model calls | block rings | model unit set-up | hr has textures and geometry | `SetupModelInstance` on hr's own model unit (takeover.md package 2) |
| Visibility and pre-actors | actors, boxes, save values | judge state | actor tables | none | `game::ActorJudge::JudgeDisplay` against the engine's draw set |
| Effects | emitters, wind, view | particles, random state | effect files | buffers for particle data | One emitter: calc, then draw list, checked against the mirrored particles |
| Views and frame | camera, clock | previous camera, resolution | view records | none | `RunCalcJobs` on hr's copies of the registration objects (N0 exists), without the cull |

Link these to the mirror: N0's delta copy already brings the registration objects each frame. The rest of the state in
"across frames" must be owned by hr or handed over; takeover.md lists it.

## Chunks

Size is the tables' remaining instructions. The header names say where two agents would collide.

| Chunk | Functions | Instructions | Needs | Main headers | Difficulty |
|---|---|---|---|---|---|
| C0 | Turn `PassDraws` into a shared hr adapter | no engine code | - | `hr/renderer.cpp` | medium |
| C1a | `scene_env_wm_apply` itself | 5,272 | palette words as input | `gsys_Env.h` | high |
| C1b | Its colour helpers (`0x803dfcd0`, `0x803e2380`, ...) | 3,300 | - | new `gsys_EnvPalette.h` | medium |
| C2 | `scene_env_wm_update` and `0x834378d0` | 6,500 | the seam decision | `gsys_Env.h` | high |
| C3 | Light gathering, small view block, pool block, flag map | 1,700 | - | `gsys_EnvObjects.h` | low |
| C4 | Bake choice and probe streaming, without the sort | 3,750 | the loader's interface | new `gsys_BakeStream.h` | high |
| C5 | Terrain scene load and residency change | 4,500 | agent-terrain merged | `tera_SceneSetup.h`, `tera_Node.h` | medium |
| C6 | Environment block, mesh record binds | 3,100 | - | `gsys_Foliage.h` | medium |
| C7 | Foliage GPU list frame steps, default leaf parameters | 3,600 | - | `gsys_Foliage.h` (same as C6: run after it) | medium |
| C8 | Build of the pipeline and its modules (rest) | 4,700 | C9 and a choice of what hr really owns | `gsys_RenderPipeline.h` | high |
| C9 | Done but for skeletal animations' retarget modes 1 to 3 | 2,250 (estimate) | nothing | `g3d_AnimObj.h` | low |
| C10a | `texres_request`, file registration, release | 2,400 | agent-texstream merged; name locks | `agl_DrawContext.h` | medium |
| C10b | Path builder and file tag test | 2,800 | - | `gsys_ResourceName.h` | low |
| C11 | Record draw, system textures, noise slices, local shadow rest | 4,200 | C0 | `gsys_PassKeyDraw.h` | high |
| C12 | Pre-actor model side, bake entry binds, load steps | 3,600 | - | `game_PreActorRenderer.h` | medium |
| C13 | Scene job handlers, white balance, water registration, per-view steps | 5,500 (split at 2,700) | agent-cull merged | `gsys_View.h`, `gsys_RenderPipeline.h` | medium |
| C14 | The other per-view steps, bias callee | 3,600 | agent-cull merged | `gsys_RenderPipeline.h` | medium |
| C15 | Effect channels: defaults, file set-up, channel kinds the files use | 4,500 (and 5,484 generated) | data scan | `nn/vfx` | high |
| C16 | Effect file load, particle renderer set-up | 3,800 | C15 | `nn/vfx` | medium |
| C17 | Effect modules the files use | 0 to 21,800 | which modules do work on the CPU | `nn/vfx` | unclear |

Order:

1. C0, C3, C6, C10b and C12 at once: different headers, no waiting.
2. C1b, C7 (after C6), C9. (The data scan for C15 and C17 is done: "What the effect files use".)
3. When the four agents in work have merged: C5, C10a, C13 and C14. C13 and C14 share `gsys_RenderPipeline.h`: run them
   one after the other, or split the file first. C8 comes after both and after C9.
4. C1a, C4 and C11. C2 only when the lead decides the seam.
5. C15, C16 and C17 in this order (one agent).

Skip: bloom and depth of field helpers as drawn (hr has them, the open question is their parameter values), the precompiled
shape lists, the job schedulers' rest, the pool creation of the terrain, curve look-up by switch, game logic
(`model_component_calc`, player and wind writers, foliage contacts, group animations), animation events.

Data questions that decide a lot (answer by scanning the game's files, not by reading code):

- Does any scene have a local shadow light? (the local shadow rest in C11; no sample scene does)
- Which files override `after_g_buffer` and `draw_timing`? (row 38)

## Not looked at

- Whole bodies of large functions.
- Rows with no known engine function ("U" in the README: 16, 38, 61, 62, 67, 68), and the inputs behind `[scene]` fields.
- Callees deeper than two levels (the pipeline build and the effect file load spread out fast: 22,000 and 48,000).
- Virtual call targets: the counts name direct calls only.
- Shader code, dkb, and whether hr's own passes match the engine's.

## Tests that no longer build

- `hr/port/tests/dof_final`, `dof_passes`, `dof_stage` and `post_stage`. Their `host_libs.cpp` still passes `agl::JobHolder`; libs' functions
  now record through `agl::record`. Not built again after that change; fixing them is more than a few lines.
- `camera_alpha`, `cull_dispatch`, `foliage_bind`, `mesh_placement`, `occlusion_depth` and `occlusion_queries`, for the same
  reason.
- `hr/port/tests/sun_shadow_vsm_pass`: its `host_libs.cpp` defines the variance map's old helpers, which are gone.
- `hr/port/tests/vfx_pass_water` (the libs variant). Its `host_libs.cpp` uses the type `VfxWaterPreDrawFunction`, which is gone:
  the function that runs before the water pass is now a function of the game (`VfxWaterDrawer::pPreDraw`).

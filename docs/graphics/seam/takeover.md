# Taking over the engine state hr reads

This page is the plan for the libs migration's next phase: hr computes, on its own objects, the engine state it still copies out of the running game each frame. It is a survey of hr's inputs as of 2026-12-02 (engine blocks in `hrhost/engine_blocks.h`, SNAP tags in `hr/guest_objects.h`, the `hr_host_*` API in `hrhost/hr_host.h`), not a description of implemented behaviour. Line numbers are as of that date.

Two phases:
1. **Mirror draw (now).** Take over what hr can compute from this frame's inputs (B-now). What needs registration at load or set-up (R) or past-frame state (P) stays mirrored (B-later) and is read as input.
2. **Wholesale (next).** Replace the engine, including initial data registration and interframe management; see the last section.

Classes: **A** a game-logic input that crosses the seam ([seam](README.md)); **B** engine-internal state hr computes; **C** a comparison or diagnostic path that goes once hr is self-sufficient.

## Inventory

### Engine blocks (`hrhost/engine_blocks.h:41-96`; sent by `model_mirror.c`, dispatched in `hrhost/mirror_draw.cpp`)

| Id | Carries | hr consumer and use | Class | Producer |
|---|---|---|---|---|
| 3 | main view gsys_context (c3) | overwrites hr's c3 except +0x940..+0x99c (`scene_inputs.cpp:579-583`) | B | `ubo_view_camera_write`: hr/port/view/view_camera*, libs `gsys_View` (WriteViewBlockClocks, CopyViewBlockMembers). Needs the camera (A) and the clocks |
| 0x21a00 \| b[E+8] | other views' c3, cascades included | `engine_c3_view` (`mirror_draw.cpp:1656`) | B | same, plus the cascade cameras (shadow work) |
| 0x23200 \| k | view slots' own c3 | check only (`scene_inputs.h:832`) | C | |
| 6 | env item [scene+0x990] | c6 +0x210.. (`scene_inputs.cpp:869`) | B | `scene_env_procedural_update`: **port only** (hr/port/env/env_update). Needs the palette, player/wind and clock (A) |
| 0x818 | occluder O and its depth cells | dropped (N1): hr's O (`hr/cull_port.cpp` BuildGridOccluder on 0x22000) is `engine_occluder` | done | libs `gsys_Occluder` BuildGridOccluder |
| 0x819 | O's guest address | diagnostic | C | |
| 0x22000 \| v | GridDepthBuffer, O state, samples | `cull_port.h:15` | B | the depth grid read (job_calc_runner) |
| 0x22f00, 0x23300 | O after the build; the m23 staging grid | check (`cull_port.h:17-24`) | C | |
| 0x20000 \| v | water-volume list (exit) | dropped (N6): the port's list (`hr/water_port.cpp` on libs gsys_Water) drives the draws | done | libs `gsys_Water` BuildWaterVolumeViewList |
| 0x21e00 | that list's inputs | `water_port.h` | B | items from model setup and placement. CIRCULAR on vfunc +0x78 (`scene_inputs.h:235`) |
| 0x21900 \| shape | water primitives (file-like) | dropped (N6): `hr::water_primitive_build` from agl_PrimitiveShape | done | libs `agl_PrimitiveShape` |
| 0x20100 | SS shadow settings [[scene+0xc08]+0x318] | `ss_shadow` (`renderer.cpp:5693`) | B | GameBancParam (A) through the rendering-mode apply |
| 0x23900 | rendering-mode apply regions and calls | sky ground colour, cube cull far (`rendering_mode_port.h`) | B, inputs A | libs `gsys_Env` ApplySceneRenderingMode. Seam inputs: mode byte, banc params |
| 0x23901 | skies and cube far at the compared present | check | C | |
| 0x20200, 0x20300 \| k | cascade skip words; cascade cameras | `pass_culls[i]` (`mirror_draw.cpp:1547-1572`) | B | hr/port/shadow cascade_cameras_bind, sun_shadow_cascades |
| 0x20500 \| v | sun shadow record F | `sun_shadow`, cascade test (`mirror_draw.cpp:2780`) | B | hr/port/shadow (libs `gsys_SunShadow` partial) |
| 0x20600, 0x20700, 0x20800, 0x23500-0x23800 | ranges, split, focus, view update, light dirs, bind, cascade words | `shadow_port.h:1-14` → c3 m7/m8/m9/m25 | B | port only: sun_shadow_view_update, split_update, view_focus_smooth, shadow_cascade_words. Needs the camera and the sun direction (A) |
| 0x20400 \| v | cascade masks per unit/shape | `Instance::cascade_*` (`mirror_draw.cpp:835-878`) | B | port/model/cascade_mask; libs BuildModelCascadeMask |
| 0x20900, 0x20c00 | view records VR; shape-loop e+4/e+5/e+8 | `Instance::vr_*`, `shape_*` (`:879-930, 1011-1030`) | B | `cull_cpu_shapes` view loop: libs gsys_ShapeCull/ModelViews, hr/port/render/cull_cpu_shapes |
| 0x21300, 0x21400, 0x21500 | instance cull, drawer index, view-loop index inputs | `Instance::inst_*`, `drawer_inputs`, `view_index_*` (`:942-1010`) | B | same; libs gsys_InstanceDraw ComputeDrawerIndex |
| 0x21310 | view 0 instance records | check | C | |
| 0x21f00 | model setup inputs per unit | `model_setup_port.h` | B | hr/port/model/* (shape_item_create/init, instance_setup_*); **port only** apart from libs BuildModelShapePassBits. Needs bfres plus unit_info and model_call (A) |
| 0x23000 | cascade setup inputs per unit | `ModelSetupInputs::cascade` (`:1777`) | B | f_80513080 / model_instance_setup step 4 (port/model) |
| 0x23100 | the same, re-read at the compared present | drift diagnostic | C | |
| 0x21000, 0x21100, 0x21200, 0x21c00, 0x21d00, 0x22200, 0x22400, 0x22800, 0x22c00, 0x22d00, 0x22e00 | terrain stage, masks, mask/select inputs, Ground binds | `terrain_selections` (`mirror_draw.cpp`); `terrain_port.h`. Masks and select output: check values since N7 | B | libs `tera_Height` ViewMaskBuild, `tera_GroundSelect`, `tera_GroundDraw`. Needs terrain_scene/view/centre (A), cameras, occluder |
| 0x22300 | normal map blocks | check (`:1994`) | C | |
| 0x20e00 \| k | foliage manager parameter blocks | foliage tables (`:2519`) | B | hr/port/foliage shoot_params, tex_params (pure functions of the param files) |
| 0x23400 \| v | `vegetation_ctx_update` inputs | `foliage_ctx_port.h` | B | libs gsys_Foliage `UpdateCtxBlocks` (N9; the port retired). Needs foliage_frame wind (A), lights, player |
| 0x20f00 | game UboCtx copies | check (`:2552`) | C | |
| 0x21b00, 0x21b01 | foliage placement state; dispatch state | `foliage_port.h:3` | B | libs `gsys_Foliage` plus port/foliage mesh_placement, cull_dispatch. Needs the m23 grid |
| 0x21700 | local depth shadow pass inputs | `local_shadow_in` (`:2126`) | A/B | lights are A; the pass list and casters are hr's (N11: libs gsys::SubmitModelShadowLists on 0x23d00), 0x21700 their check value |
| 0x21800 | effect system per-frame state | `vfx_state_in` (`:2249`) | A/B | esets and emitters are A (effects.md "Where hr takes the effect state"); masks and renderers are B |
| 0x40000000 \| pass,view,w21 | render job culls (volumes, draw context) | `pass_culls` decide every hr layer's draws (`:1491-1545`) | B | render_job_record and job_context: hr/port/render, libs `gsys_JobRecord` partial |
| 0x22100 | the guest-object container (next table) | | — | |

### SNAP tags (`hr/guest_objects.h:18-128`, `model_mirror.c:1499-1603`)

| Tags | Consumer | Class | Producer, dependency |
|---|---|---|---|
| 1-24, 55, 56, 59, 73, 74, 78 (model, cull params, LOD blocks, instance set, views, cameras, context, shape items and slots, fshp, material copy) | `cull_shapes_port.cpp` regions A, E1, E2, G; draws at the compared present (`renderer.cpp:2970, 3381, 4746`) | B | libs gsys_ShapeCull, ModelViews, InstanceDraw; g3d ShapeObj and MaterialObj. Needs the model setup and occluder work first |
| 25-27, 33-41, 45, 68-71, 87 (queues, shadow module, pass slots, view element, recorded jobs, pipeline, view passes, draw_shape) | `queue_jobs_port.cpp`, `job_record_port.cpp` | B | hr/port/render draw_queue_build, pass_setup, pass_jobs, job_record (**port only**); libs gsys_JobRecord partial |
| 30-32, 34, 35 (sun shadow, shadow settings, cascade records) | cull cascade tests | B | shadow work |
| 50 (param chain, anim controller [m+0x168]) | material view params | B; the animation is A (models.md:375) | port/model/view_param_set |
| 46-48 (foliage bind, gather query and ring) | foliage | B | answers.md "foliage gather lists" needs a producer |
| 51 (tera keep) | terrain | B | |
| 28, 29, 42-44, 62-65, 67, 72 (emitters, emitter buffers, vfx calls/methods/outputs/sort) | `vfx_port.cpp`, `renderer.cpp:1711, 1833` | A (esets) / B (draw path) | libs gsys_VfxDraw, nn::vfx (Renderer, EmitterBuffer, Compute) |
| 80 (descriptor to texture names) | vfx | A, resource identity | |
| 60 (skeleton, poses, world) | region G | A (poses); the world is B (bit 3 world pass) | |
| 81, 82, 83 (cluster, occlusion depth, camera alpha "game-logic inputs" plus block copies) | `renderer.cpp:1931`, `occlusion_inputs`, `camera_alpha_inputs` | A plus B blocks | libs agl_ViewFrustumCluster, agl_OcclusionDepth, gsys_CameraAlpha |
| 84, 86 (env cube memory, cube face set) | `env_cube_port.cpp` | B | libs gsys_EnvCubeCapture, agl_CubeMap. Must own the face cursor (retiring:108ff) |
| 49, 52-54, 57, 58, 61, 66, 75-77, 79 (vtables, default pointers, image base, drawer table, code addresses) | adapter plumbing | C | they disappear once hr runs on its own objects |

### hr_host_* API (`hrhost/hr_host.h`; 68 entries in HR_HOST_API)

| Family | Class |
|---|---|
| model_created/destroyed/grouped, group_*, walk_add/frame, model_call, instance(s), model_views, model_view_bit0, instance_shown, model_skeleton, pose_record, resource_model, model_resource, unit_info, unit_lod_coef, unit_seed, instance_seed, material_param, shape_param, instance_bake, stream_position, camera_view/projection/bind, env_set, env_palette, world_param, probe_folder, foliage_scene/frame, terrain_* (5), player_wind (some STOPGAP words) | A |
| model_sphere, model_cull_flags, model_shape_flags (engine-computed at cull or `model_unit_init`, `mirror.h:259-273`), scene_clocks (ours to sum: libs AdvanceSceneClocks), probe_point (ours to allocate: port/model/probe_point_update), unit_lod Q words (port/model/lod_table_write), engine_block (the carrier) | B |
| check_* (7), frame_begin, group_state, frame_end, cmp_config, cmp_game_target, cmp_game_done (`hrhost/cmp_check.cpp`, `hr/compare.cpp`) | C |
| init, status, mirror_log, mirror_draw, shown_groups | infrastructure |

## (1) Totals

| Source | A | B | C | Mixed A/B | Other |
|---|---|---|---|---|---|
| Engine blocks (56) | 0 | 45 | 9 | 2 | |
| SNAP tags (86) | | 66 | 12 (adapter plumbing) | 8 | |
| hr_host entries (68) | 43 | 7 | 13 | | 5 infrastructure |

Overall: 43 A, 118 B, 34 C, 10 mixed.

## (2) Takeover plan (one agent session each)

Verification in every package works the same way: run hr's own result next to the still-arriving engine block through `hr::port_check`. Then drop the block once it has stayed equal over the HF, Water Temple and Death Mountain compared presents.

1. **Typed seam values.** Turn the 43 A entries into typed structs (model, pose, camera, env, foliage, terrain, effects). No engine dependency. Check: equality with today's mirror state.
2. **hr-owned ModelUnit and setup.** Covers 0x21f00, 0x23000, 0x23100, model_shape_flags, model_cull_flags, model_sphere, the unit_lod table, probe_point, and tag 50. Move hr/port/model → libs gsys_ModelUnit and run it on hr objects from bfres, unit_info and model_call. Check: the `fin` e4/e5/e8 values and the shape flags.
3. **Views and c3.** Covers block 3, 0x21a00, 0x23200, scene_clocks. Uses libs gsys_View and hr/port/view on hr's own camera and clock. Check: block 3 word by word (`scene_inputs.cpp:597`).
4. **Environment.** Covers block 6, 0x23900, 0x23901, 0x20100. Port env_update → libs; ApplySceneRenderingMode on hr-held banc params. Inputs: palette, player/wind. Check: c6 and the rm_now values.
5. **Occluder and depth grid.** Covers 0x22000, 0x818, 0x22f00, 0x23300. BuildGridOccluder on hr's own depth readback. Check: 0x22f00 and m23.
6. **Sun shadow.** Covers 0x20200-0x20800, 0x23500-0x23800, tags 30-35. Move hr/port/shadow → libs gsys_SunShadow. Needs packages 3 and 4 (sun direction). Check: the bind block and the c3 shadow words.
7. **CPU cull on hr objects.** Covers 0x20400, 0x20900, 0x20c00, 0x21300-0x21500, 0x21310, tags 1-24, 55, 56, 59, 73, 74, 78. Run libs ShapeCull and ModelViews every frame, not just at the compared present. Needs packages 2, 3, 5 and 6. Check: the vr and e5 values against the engine, while bit 3 still runs.
8. **Passes and jobs.** Covers 0x40000000 and tags 25-27, 36-41, 45, 68-71, 75-77, 87. One open question here: does hr reproduce draw_queues_build and render_job_record, or only their draw decisions (PassCull)? Needs package 7.
9. **Terrain.** Covers the 0x21000-0x22e00 terrain ids and tag 51. libs tera_* is already ported; it needs inputs from packages 3, 5 and 6.
10. **Foliage.** Covers 0x20e00, 0x23400, 0x21b00, 0x21b01 and tags 46-48; the check is 0x20f00. Port ctx_update → libs. Needs package 5 (the occlusion depth data is the m23 grid).
11. **Water.** Covers 0x20000, 0x21e00, 0x21900. Needs package 2 to answer the vfunc +0x78 CIRCULAR input.
12. **Effects.** Covers 0x21800 and tags 28, 29, 42-44, 62-67, 72, 80. Builds the libs vfx draw path on esets (A). This is the largest package and may need splitting.
13. **Small passes.** Env cube (84, 86), camera alpha, occlusion and cluster (81-83), local shadow (0x21700).
14. **Retire the C rows.** Remove the 34 C paths, `snap_flush`, and the compared-present branches.

## (3) Constraints from the seam docs

**models.md "The interface hr implements"**
- An hr-owned ModelUnit with its own vtable fails all 30 inlined guards, so every setter call reaches hr (`models.md:362-369`). That makes package 2 the base: the A inputs arrive through slot calls, and the setup fields have to exist on hr's object.
- The inlined copies freeze a field layout that hr's objects must keep exactly: [mu+0xf8] skeleton, h[mu+0x12] and +0x14, [mu+0x48], +0xe0, +0xf4/+0x158, +0x100/+0x108/+0x110, +0x2d0..+0x2fc (`models.md:375-387`). These are exactly what tags 2-13, 21 and 59-60 snapshot, so package 2 settles their shape before package 7.
- Bone world reads (+0x78) must stay answered, so the world pass stays the engine's or becomes hr's.

**retiring-the-engine-frame.md**
- **Keep bit 3** (`:104`). job_calc_runner hosts cull_cpu_shapes and the depth-grid read (`:34`), so the cull and occluder blocks (packages 5 and 7) keep arriving as references even after the 3D cut. Taking them over has no deadline.
- **The replacement set and bits 5/6/8/9 stop the pass functions** (`:56, :97-106`). Everything sourced there must be hr-owned before the cut: c3's previous-frame copy (package 3), the env blocks (4), view_slots_shadow_bind's bind block (6), render_job_record's 0x40000000 culls and the queues (8), vfx draw lists (12), the env cube face cursor (13), and the water sim timer (11) (`:108-121`). So packages 3, 4, 6, 8, 11, 12 and 13 gate step 1 of the recommended order.
- **GPU results that game logic reads need producers** once the frame stops (`:38`): the grass cut and gather lists (tags 46-48), the occlusion queries, and the depth picks. Packages 10 and 13 must provide them.

# B-now and B-later

**How I split it.** A row is B-now when hr can run the engine function this frame on entry state that is still mirrored, and every mirrored input is a value from this frame. hr already does this for the environment item (`hr/scene_inputs.cpp:849-856`). A row is B-later when the value itself is bookkeeping from load or setup, or is carried from earlier frames. Those rows stay mirrored and the B-now packages read them as inputs. Several rows are an output (B-now) computed from an input (B-later).

## The split

R means it needs registration or setup at load. P means it needs past-frame state.

| Row | B-now (computed in hr) | B-later (stays mirrored) |
|---|---|---|
| 3, 0x21a00 c3 | view and projection members from the camera; cascade views | **P**: the previous-frame copy and copy flip (`hr/port/view/view_camera.h:14`); the m3 clocks are summed over frames (scene_clocks) |
| 6 c6 | `scene_env_procedural_update` run each frame on the mirrored entry image | **P**: the eased wind speed, the wind and caustics clocks, the fluid and water-sim feeds (`PlayerWind`, `EnvHandover::fluid_2860`) |
| 0x818 occluder O | built from 0x22000 | 0x22000 is **P**: grid samples from the GPU depth read back from an earlier frame, O's state before the build, `stat_pairs` holding last frame's values (`hr/port/cull/occluder_build.h:220`) |
| 0x20200, 0x20300, 0x20500, 0x23500-0x23800, 0x20600, 0x20700 (shadow) | the view update, split, ranges, bind and cascade words | 0x20800 is **P**: the focus eases toward its target (`hr/port/shadow/view_focus_smooth.h:8`), and the focus is measured from depth; tags 31-32 (shadow settings) are **R** |
| 0x20400, 0x20900, 0x20c00, 0x21300, 0x21400, 0x21500; model_sphere, model_cull_flags | cull_cpu_shapes' view loop, instance cull and cascade mask | the c4/c5 block-ring writes are **P** (`hr/port/render/cull_cpu_shapes.h:33,348`) |
| 0x21f00, 0x23000, model_shape_flags, the unit_lod table | none | **R**: written by model_unit_init and model_instance_setup |
| probe_point | none | **R**: slot allocation history |
| scene_clocks | none | **P** |
| 0x20000 water list | built from 0x21e00 | 0x21e00's item set is **R**; the volume table's copy flip is **P** (`hr/port/water/water_volume_list.h:24`) |
| 0x21900 water primitives | agl_PrimitiveShape (constants only) | none |
| 0x20100, 0x23900 (rendering mode, SS shadow) | none | **R**: applied at stage setup; the outputs stand until the next call |
| Terrain masks 0x21000, 0x22400, 0x22d00; the select output; mask inputs 0x21c00, 0x22800, 0x22c00; pass 0x21100 | ViewMaskBuild and GroundSelect | **R/P**: the stages 0x21200 and 0x22200, select inputs 0x21d00 (node tree, streaming residency), binds 0x22e00, tag 51, the mask cache |
| Foliage UboCtx; dispatch choice; 0x21b00's occlusion data (it is the m23 grid) | ctx_update on the mirrored entry state; cull_dispatch | 0x23400's rings and nibble flips are **P** (the copies' +0x4a and UboBindless's, `hr/foliage_ctx_port.cpp`); the 0x21b01 rings (`libs/include/gsys/gsys_Foliage.h` FoliageMeshObjects, FoliageScene) and fluid velocity texture are **P**; 0x20e00 parameter blocks are **R** |
| 0x21700 local shadow | pass list and casters | the shadow target's allocation is **R** |
| 0x40000000 render job culls; tags 25-27, 36-41, 45, 68-71, 75, 87 (queue and job contents) | draw_queues_build, view passes, job contexts | the managers, view elements and pipeline objects are **R** |
| Tags 1-24, 55, 56, 59, 73, 74, 78 (the model and item object graph) | the per-frame fields: views, cameras, context, readback | the objects, items, slots, precompiled LOD lists and fshp are **R**; the readback (tag 18) is **P** |
| Tag 60 skeleton | the world matrices from this frame's poses | none |
| Tag 50 | view params | the animation controller is **P** |
| Tags 62-65, 67, 72 (vfx draw path) | draw_method_dispatch on the mirrored emitters | tags 28, 29, 42-44 and the 0x21800 emitter and particle state are **P** (simulation) |
| Tags 46-48 (gather) | none | **P**: the query rings and readback |
| Tags 84, 86 (env cube) | the face cameras, the gate's plan | the face cursor (+0x1b8) and the sky bake request are **P**; the cube manager is **R** |
| Tags 81-83 (cluster, occlusion depth, camera alpha) | the plans | the blocks' current copies are **P** |

**Totals:** of the 118 B rows, 38 are B-now and 52 are B-later. The other 28 are split rows counted on both sides: c3, c6, the cull blocks, the terrain masks and select inputs, the foliage context, the vfx path, and the job culls.

## Plan, reordered around B-now

One cross-cutting fact first. The object snapshot (0x22100) is only taken at the compared present (`model_mirror.c:1494`). Every package that needs it must first make the B-later objects arrive every frame, either as a cheaper incremental mirror or by keeping an hr-side copy of them refreshed at their setup events. Package N0 does this.

N0 (landed) uses the incremental mirror. At every present, the snapshot walks (ccs_snapshot, snap_shadow_module) take the objects of the registration tags (`fs_tag`). Each present's fence sends the delta as engine block 0x22101 (`EB_GUEST_DELTA`, `struct guest_delta_head`). The delta holds the objects whose bytes hash differently from the last sent present, the objects not taken this time (gone), and the hook records. hr keeps the copy in `Mirror::frame_objects` (`GuestObjects::apply_delta`). At the compared present, `frame_objects_check` (`hrhost/mirror_draw.cpp`) checks the copy against the snapshot.

In Hyrule Field child at present 1500, the copy held about 38,500 objects (37 MB), level across presents. Each present sent about 2,100 changed objects (1.9 MB), and about 640 per-frame objects alternated (tags 4 and 74, the per-view block flags and lists). The copy matched the snapshot except for 5 garbage item pointers (0x2, 0x4, ...): the snapshot's dedup key folds bit 0 of the address, so it drops them.

N2 (landed) works in two steps:

1. hr builds the main view's record from the camera game logic hands over (`MirrorCamera`). It uses sead::PerspectiveProjection and sead::UpdateCameraView, which give the view, the frustum and the cull volume.
2. libs `gsys::WriteViewCameraMembers` writes c3 m0, m1, m18, m22 and m24 from that record. This is ubo_view_camera_write's own-view part, and tests/view_camera_write@libs checks it against the engine with 0 differences on 3 seeds.

These members replace engine_c3's (`hr/view_camera_port.h`, `BlankScene::view_camera_c3`). Some inputs are still taken from the engine's record. Engine block 0x23a00 (`EB_VIEW_CAMERA_IN`) sends them every present:

- the registration fields: the plane flags, the m18 parameter and the user data;
- the pipeline mask;
- the range flag;
- the graphics system's depth mode.

The same record is the check value. In Hyrule Field child at present 1500, every member and every record field was within tolerance. The side and world planes are judged as planes: they come from far-minus-near corner differences, and the engine's fused multiply-adds leave noise near 1e-3 in their words. m4 (the previous frame's copy), m3 (the clocks) and the members other writers own stay as the engine wrote them. m2 is ubo_target_size_write's and also stays mirrored for now. The comparison-only check of view slot 0's copy against block 3 was removed.

| # | Package (one session each) | Takes over (B-now) | Reads mirrored (B-later) | Libs or port | Verify |
|---|---|---|---|---|---|
| N0 | Snapshot every frame, plus delta registration | none | tags 1-24, 31-32, 55-59, 73-74, 78, R-objects | model_mirror snap | the object count and bytes stay stable across presents |
| N1 | Occluder | 0x818 | 0x22000 | libs gsys_Occluder (ready) | 0x22f00, 0x23300 |
| N2 | c3 current members | block 3 except the previous-frame copy and m3 | scene_clocks, the previous copy | libs gsys_View, port/view | block 3 word by word |
| N3 | Env update each frame | block 6 | the history words in the entry image | port/env (move to libs) | engine_c6 |
| N4 | Shadow chain without smoothing | 0x20200, 0x20300, 0x20500, c3 m7/m8/m9/m25 | 0x20800, settings | port/shadow; libs gsys_SunShadow partial | the bind block, the shadow words |
| N5 | Cull every frame | 0x20400, 0x20900, 0x20c00, 0x21300-0x21500, model_sphere, cull_flags | N0 objects, 0x21f00, 0x23000, the rings | libs ShapeCull and ModelViews | 0x21310, vr_*, e5 |
| N6 | Water list | 0x20000, 0x21900 | 0x21e00 items | libs gsys_Water, agl_PrimitiveShape | 0x20000 |
| N7 | Terrain mask and select | the terrain masks, the select output | stages, select inputs, binds | libs tera (ready) | the engine masks |
| N8 | Job culls and queues | 0x40000000, the queue and job contents | the managers (R) | port/render; libs gsys_JobRecord | pass_culls against the blocks |
| N9 | Foliage context and dispatch | the UboCtx copies, the dispatch choice | 0x23400 rings, 0x21b01, 0x20e00 | libs gsys_Foliage | 0x20f00 |
| N10 | Vfx draw path | tags 62-65, 67, 72 | the emitters and particles | libs gsys_VfxDraw, nn::vfx | vfx outputs (tag 64) |
| N11 | Small plans | env cube cameras, cluster, occlusion, camera alpha, local shadow list | the cursor, block copies, allocations | libs agl and gsys | the tag records |

Dependencies: N1 must come before N5 and N7. N2 and N4 must come before N5, N7 and N8. N5 must come before N8, N6 and N9. N3 can run in parallel with all of them.

When each package lands, delete its check paths (C rows) unless they also serve as the B-later references.

**N4 status (2026-12-02):** hr computes the sun shadow from its entry state (`hrhost/mirror_draw.cpp`, `hr/shadow_port.cpp` on libs gsys_SunShadow): the cascade transforms, c3 m7/m8/m9/m25 and the cascade cull's record F drive the draws. The map size comes from hr's split update. Still read as input: the focus (0x20800, **P**), the cull's caster boxes in the bind block (N5's), the module's set-up words (map divisor, the skip limits past the split update's count, K+0xd58 without it), the light directions and E's views. `hr::port_check` compares the outputs with 0x20500, 0x20200, 0x20300 | k and engine-c3 at each present. Removed: the port's internal check counters, the 0x20200 / 0x20300 reads into PassCull, the Player_Child cascade diagnostics and `shadow_words_engine_equal`. Drop those blocks once the checks have stayed equal over the HF, Water Temple and Death Mountain presents.

**N3 status (2026-12-02):** hr runs libs `gsys::UpdateSceneEnv` every present on the mirrored entry state of the engine's phase 0 call for the main view, and c6 +0x210.. comes from hr's item. The patch (`model_mirror.c` mirror_env_* / mirror_eu_*) sends engine block 0x23b00 (`EB_ENV_UPDATE_IN`, layout in `hrhost/engine_blocks.h`) with block 6: the objects the update follows as libs' structs lay them out (the scene, model scene, view and what they point at, the parameter objects with their `$parent` chains and lists, the flag table's slots and found entry, the release queue), and the results of the calls libs declares (the parameter casts at their 80 call sites, the hash seed, the ready count, the release filter, the murmur hash). The fluid, water surface, volume fog and height map words are read at the call's return as feeds. `hr/env_port.cpp` rebuilds the objects and relocates each followed pointer by named field. `hr::port_check` compares the item (+0x20..) with block 6 of the same present, and a second line splits the differing words into those within 4 ulps and the rest. Block 6 is the item only when no hand-over arrived. Still not handed over: the caster floats (phase 1 only), the light set and `sky_atmosphere_update`'s writes (STOPGAP(env-hook-words); no item word reads them in phase 0). Not run against the game yet.

**N4 in game (2026-12-02):** the bind and the words run (the box-function check covered unfitted records). HF child and DMT child, present 1500: class functions, counts, K+0xd58, skip limits, skip words, m9 equal; record planes, cascade cameras, m7/m8/m25 within 1-4 ulps (fma; DMT camera word 12 -0 vs +0). The Water Temple has no sun shadow record. 0x20200 and 0x20300 are dropped; 0x20500 stays (the module's set-up words).

**N6 status (2026-12-02):** the water list port's list drives the draws; 0x20000 (equal over HF, WT, DMT) and 0x21900 (equal over HF and WT; the cylinder's vertices within 1 half-float ulp) are dropped. Still input: 0x21e00 (the items, **R**; a model item's world rows CIRCULAR until vfunc +0x78 is ported). gsys::WaterGpuBlock's pool is agl::detail::MemoryPool.

**N7 status (2026-12-02):** hr computes the terrain selection and record masks itself (`hr/terrain_port.cpp` `terrain_stage_run` on libs `tera::GroundSelect` and `tera::ViewMaskBuild`): per hr layer and stage, the select runs on the stage's handed entry snapshot (0x21d00 | k), the mask on hr's own records with the mask call's inputs (0x22800 | slot << 8 | camera << 4 | tera view; pass 7 0x22c00 | slot << 4 | tera view) and the main view's occluder (0x818 as given), and both drive the record patches. `hr::port_check` compares them with the engine's at the stage's present: "terrain layer L stage k: ground select records / z seams / x seams / post block" against the stage block 0x22200 | slot, "terrain layer L stage k: view mask" against 0x22400 | ... (0x22d00 for pass 7). The engine's mask is no longer required for a selection (taken as the check value when it is the same present's and stage's); the mask inputs are matched by the stage's present and S. Still read as input: the stage block's nodes and extra-descriptor slots, the pass block 0x21100, the binds 0x22e00, tag 51, and the select snapshot's node tree, residency, descriptors and work-state capacities (**R/P**: streaming, the tscb load, the persistent work state). The select snapshot (up to 48 MB a stage), the binds and pass 7's mask inputs come at the compared present only; hr draws at that present, so they cover every present hr draws; a missing one falls back to the engine's part, logged ("ground select not run (...)", "view mask not run (...)"). Removed: `terrain_mask_check`, the port's own record/seam/post comparison, the drawn-leaves cross-check against hr's tile set and the per-slot "terrain stages" listing. Not run against the game yet. Drop 0x22400 / 0x22d00 (and 0x21000 / 0x21200, which hr no longer reads) once the checks have stayed equal over the HF, Water Temple and Death Mountain presents.

**N5 status (2026-12-02):** hr runs the cull (`hr/cull_shapes_port.cpp` on libs gsys_ShapeCull / gsys_ModelViews: prepare, the view loop, the instance cull, region E2's lists and runs, region E1) at every present on the registration objects' copy (N0, `SceneInputs::frame_objects`), the compared present still on the snapshot. `fs_tag` / `registration_tag` now also take the records and objects the cull reads (tags 49, 50, 52, 53, 54, 61, 86). Its results select the draws (`hr/renderer.cpp`: view 0's record and LOD, the instance records, region E2's per-queue lists and cascade masks, the view 0 runs); a unit it leaves out keeps the engine's values (0x20900, 0x20400, 0x20c00, 0x21300-0x21500, model_sphere, cull_flags), which are also the check values. The occlusion query pool's part the cull reads comes every present as tag 88 (`SNAP_QUERY_FRAME`: the pool slot, the pool, its flags, the block the present's first allocation takes and the blocks the walked view records name; the whole ring stays tag 25, compared present only); region G's skeletons (60) and material records (79) come every present too, so its per-unit blocks (c4 world words, palettes, c5 copies) run every present. Watch the delta's size: animated skeletons are resent each present, and records (79) are not deduplicated. The main view's occluder is N1's (`SceneInputs::engine_occluder`); a present without it leaves view 0's units out. `HR_CULL_FRAME_OFF` restores the snapshot-only run. Not run against the game yet. In the game, look for, per present:
- `model mirror: registration objects of present P: ... dropped` (the patch; 0 dropped, the bytes level across presents), and at the compared present `registration objects (EB_GUEST_DELTA, ...) against the snapshot` without MISMATCH (now covering tags 49, 50, 52-54, 61, 86);
- `hr: draw selection at present P (the registration objects' copy): N instances by the port's view loop` (N > 0 at presents other than the compared one);
- `hr port check: cull prepare (view 0's e+4 / e+5 / e+8 per shape) at present P` (against 0x20c00 / 0x20400), `hr port check: cull view loop (view 0's record R+0x10..+0x1b; membership) at present P` (against 0x20900 / 0x20400), `hr port check: cull instance records (view 0's mask, LOD) at present P` (against 0x21310): equal counts, and the `port_check` items `cull prepare: pass bits ...`, `cull view loop: view 0's record ...`, `cull instance record (view 0's mask, LOD) ...` for the differing units;
- `hr: cull prepare port: left out:` / `hr: cull view loop port: left out:` / `hr: cull shape lists port: left out:`: the reasons (expected: the occluder on presents N1 did not build it; a query block outside the taken set shows as a differing record, not a left-out unit);
- `hr: cull unit blocks (region G) on the port at present P: N models run` with N > 0 at every present, and `hr: cull unit blocks port: left out:` / `materials not handed over:` near empty.

Drop 0x20400, 0x20900, 0x20c00 and 0x21310 once these stay equal over the HF, Water Temple and Death Mountain presents; 0x21300 / 0x21400 / 0x21500 feed only hr's own tests for left-out units.

**N1 status (2026-12-02):** hr builds the main view's occluder O from 0x22000 (libs BuildGridOccluder) and it is `engine_occluder` (the terrain mask's and the cull's); 0x818 / 0x819 are dropped. Checked against 0x22f00 and m23 (0x23300) in the Water Temple and DMT child at present 1500: the frustums' setups, the current frustum, O+0x670.., the levels and the staging header are equal; the producer frustum's side planes differ (-0.7742 against -0.7718, y 0 against 0.0035): the engine's frustum_corners_set takes cross products whose terms cancel (far 25000), and its fma leaves their rounding as the y component; hr's float math gives the exact planes. The depth cells, pyramid cells and m23 cells reprojected through them differ by 1 ulp (WT) to about 12 ulps (DMT).

**N9 status (2026-12-02):** hr computes the foliage UboCtx copies through libs (`gsys::FoliageCullContext::UpdateCtxBlocks`, `libs/src/gsys/gsys_Foliage.cpp`; tests/ctx_update LIBS=1: 3000 cases, seeds 1..3, 0 differ). `hr/foliage_ctx_port.cpp` builds the context, the view, its copies (agl::UniformBlock with their member tables, memory blocks on host bytes), the stage parameters and LodSettings, the light lists, the scene's unit and grid words and the singletons (the system's flags, the LOD switch, the bands, the scene's +0xef4, the wind source's results, a flag table with the two probed values, the environment value) from 0x23400 | view, runs the update, and copy 0 drives the foliage draws (`Foliage::Given::ctx`) when nothing the update read is missing. `hr::port_check` compares each copy with 0x20f00 | copy of the same present ("foliage UboCtx copy k"). The dispatch choice was already libs on the state hand-over (`hr/foliage_port.cpp` `foliage_plan`, every present the state arrives); its texture binds go to the sampler entry's location in the bound variation (`Sharcb::compute_sampler_location` on the names foliage_shader_setup 0x80b68480 gives), none when the variation lacks it, as shader_program_texture_bind 0x802a67c0. Still read as input: the copies' current-copy nibbles and UboBindless's (**P**), the probes' results (the gamedata flags, the environment value) and the wind vfunc's words (**P**), 0x21b01's rings and the fluid velocity texture (**P**), 0x20e00 (**R**). The update list's objects are not updated (the engine's; no UboCtx word). The stage parameter's and LodSettings' `$parent` chains come with 0x23400 (struct fol_ctx_in `node_addr` / `parent_*`: the objects the nodes' live links reach and a stage parameter's +0x40 / +0x48 LodSettings, at most 8, 0x100 bytes each after the nodes); `hr/foliage_ctx_port.cpp` builds each as its libs object, points its parent link and LodSettings at the host objects of the guest addresses, and answers the walks' casts (`agl::utl::CastParameterObject`, through `hr::g_foliage_ctx_cast`) for an object of the kind asked whose class (guest vtable) is the first node's of that kind (**A**: the engine's virtual cast is not run). Reported as INPUTS INCOMPLETE, leaving the draws on zeros: an inherited value whose `$parent` is past the 8 objects or of another class, and the wind without a source (U). 0x23400 comes at the compared present only, as N7's inputs. Removed: the port (`hr/port/foliage/ctx_update.*`) and the word-count comparison in `hrhost/mirror_draw.cpp`. Not run against the game yet. Drop 0x20f00 once the checks have stayed equal over the HF, Water Temple and Death Mountain presents.

**N10 status (2026-12-02):** the effects port (`hr/vfx_port.cpp`, libs gsys::VfxManager::DrawMethodDispatch on the handed-over tags 62-67) now computes the view parameters (libs nn::vfx::ViewParam::Build / Finish, with nn::util::CalculateFarmHash64), the draw list's order (libs SortDrawEntries, libc++'s introsort as the engine's f_812afcc0) and the particle sort runs (libs ParticleRenderer::SortParticles) itself instead of taking the engine's (tags 63, 67). `hr::port_check` compares, per dispatch, "effects dispatch N view parameters" with the engine's block after vfx_view_param_finish and "draw list order" / "draw list keys" with the list std::sort left. Still read as input: the hook outputs of tag 64 (resource readiness and type, the sub-module slots, the switch parameter, the index), the core number and tick, the emitters and particles (**P**). The depth sort's per-particle matrix is libs ParticleRenderer::CalcParticleMatrix (f_81291390, `libs/src/vfx/vfx_ParticleMatrix.cpp`): the renderer's follow type word [+0x200] and the emitter's scale and rotation vectors ([+0x530] / [+0x538] / [+0x540]) are handed over in tag 65; the sine / cosine tables and the identity it reads are nn::util constants. The particle storage the sort reads comes in tag 65 for an emitter one of whose renderers sorts (`mirror_vfx_walk`): the attribute records (Emitter +0x1f8's data, its stride +0x208 x n), the life slots (+0x970, 8 x n) and the CPU slots (+0x988, 0x34 x n), n the larger of the ring's record count (+0x7c) and the live count (+0xd0); the Builder relocates the three by named field (`Emitter::AttributeBufferRef` / `LifeSlotsRef` / `CpuSlotsRef`), and a sorting draw whose emitter's storage did not arrive leaves the dispatch out ("a sorting emitter's particle storage"). The system's particle sort callback (+0x938) is a host trampoline counted as a foreign call. `hr::port_check` compares, per (renderer, emitter) in draw order, "effects dispatch N particle sort runs (renderer R, emitter E)": the port's run buffer after SortParticles (taken in the host particle renderer's draw; the live count's entries) against the record's count x 8 bytes (tag 67, at most 8192 entries); a run on one side only shows as a size difference. Not run against the game yet.

**N11 status (2026-12-02):** W3 and W4 run libs agl::DepthBufferEx::DrawOcclusionDepth (with agl::OcclusionQueryContext::DrawQueries as its callback) and gsys::CameraAlphaRenderer::Draw on hr's objects built from the tag 82 / 83 records (`hr/renderer.cpp` PassDraws; the declared engine calls in `hr/pass_draw_sink.cpp`); the plan functions and the occlusion_depth, camera_alpha and primitive_shapes ports are retired. W1 (the cluster) already ran libs. The env cube's face cameras: the patch (`model_mirror.c` mirror_env_cube_frame, at scene_view_frame_reset's call of env_cube_frame_setup 0x8035ca3c) sends engine block 0x23c00 (`EB_ENV_CUBE_FRAME_IN`, layout in `hrhost/engine_blocks.h`): the frame constants (device rotation, depth scale / offset, depth mode, the +0x470 source, the face table) and, as at the call's entry, the manager and what SetupFrame follows (entries, units and their raw cubes, the pool's targets and request ring, target refs, targets, surfaces, views and their member tables, face records). `hr/env_cube_port.cpp` env_cube_frame_run relocates each followed pointer by named field, runs libs `agl::env::CubeManager::SetupFrame` (its declared engine calls defined there: the SH counter decremented, f_8353f470 not run) and checks with `hr::port_check` faceCount / cameraCount / the camera list, the entries, the face records' written words, the face cameras (the view given to view_camera_set against the view's +0x00) and the view blocks' screen members (the gate record now carries them) against the gate's record (tag 84 kind 0) of the same present; differing words are split into rounding (4 ulps), NaN payloads, zeros' signs and the rest. The port's faces (`hr/renderer.cpp`, the ec_port_ ops) take hr's face camera for their entry and face, else the mirrored entry's (logged). A scratch harness over env_cube_frame_setup's emu cases (the engine's post-state as the gate record) gave 0 differing cases on seeds 1-3 (1000 cases each; the rest equal, float rounding / NaN payloads, singular projections, or random non-axis face tables whose translations cancel). The cube's clusters (M+0x12b0, one a face camera) are hr's: the gate record now carries them (0x600 each, at most 64) with their blocks [C+0x420] / [C+0x428], light counters and index list's current copy; env_cube_frame_run builds hr's agl::ViewFrustumCluster array from them (the setup fields; `hr/env_cube_port.h` EnvCubeClusters), gives it to SetupFrame, whose agl::BeginViewFrustumClusterFrame (hr's definition of view_frustum_cluster_frame_begin 0x80365cf0: the gate, the grid bit, the frustum copy, the frame bit; a scratch emu harness of the function gave 0 differing flags / frustum copies in 3 x 3000 random cases) begins each face's frame on hr's frustum, then runs ubo_view_small_block_write's part (job_phase_per_list case 8) as libs agl::BuildViewFrustumClusterHeader / WriteViewFrustumClusterUbo with the gather's depth range and counters. `hr::port_check` items "env cube frame: cluster frames" (frustum copy +0x78..+0x2d9) and "cluster headers" (flags, slice count, header +0x390) against the gate's objects. The capture's manager takes hr's clusters: each face's view_frustum_cluster_dispatch that passes its gates is a kCluster op, at which the renderer runs libs agl::DispatchViewFrustumCluster (W1's dispatch_cluster) on hr's object into hr's own faces' ClusterData buffer (the engine's faces share the main view's block, job_list_build_b 0x80c7dfd4; hr keeps W1's apart because its faces draw after the main view), bound as gsys_view_proj_data for the face's draws. Not checked: the light gather's results (engine inputs: counters, depth range, index list) and the faces' ClusterData (not read back). Not dispatched (logged "hr: env cube cluster k: not dispatched"): a cluster whose EnvObjBoundingData is not W1's block, or with an occlusion depth [C+0x5e8] (not handed over). The faces' gsys_context m21 (+0x940): ubo_view_camera_write 0x806dc520 (layer_step_kind1 its only caller) walks the pipeline's views, not the cube's; the cube's views get the header from ubo_view_pool_write 0x80354ac0 instead, which SetupFrame calls per face (WriteViewPool, w5 = 1 passes its gate): when [view+0x2d8] is set it copies that cluster's header +0x390 (0x90 bytes) into the view block's member +0x100 (0x80354ff4..0x803552d4), over ubo_model_scene_view_write's 1x1x1 default (WriteSceneView, earlier in SetupFrame). The manager's init f_80c5e790 sets view k's +0x2d8 to cluster k when the cluster parameters' +0x18 byte is 1 (0x80c5ea2c..0x80c5ea70, libs CubeView::pCluster). The copy runs in env_cube_frame_setup (calc, scheduler bit 3), before job_phase_per_list's ubo_view_small_block_write (bit 8) builds the frame's header, so a face draws with the header its cluster held from the previous build, not the frame's. hr: env_cube_frame_run points each view's pCluster at hr's object, seeds the objects' headers with what the previous present left (hr's build, else the engine's at that present's gate; present - 1 only), and hr's WriteViewPool records the face's cluster and header (EnvCubeFaceCamera cluster / m21 / header); the renderer's cluster_m21 puts it in the face's draws' m21 when hr dispatched that cluster for the face, else keeps the default (logged "m21 the default"). Not checked: the faces' m21 against the engine's (the gate record does not carry the view blocks' m21); the first present after a gap keeps the default. Not run against the game yet. The local shadows' lists: the patch (`model_mirror.c` mirror_lsl_*) sends engine block 0x23d00 (`EB_LOCAL_SHADOW_LISTS_IN`, layout in `hrhost/engine_blocks.h`) with 0x21700, for the presents 0x21700 is sent for: the scene's two local shadows as at the present's first region F of cull_cpu_shapes (0x8009fa6c; the manager, its slots and lights' list words, the cull camera, the pass list and its queues' record counts), each model as at its own region F (or model_mgr_shadow_lists_submit 0x8051a9a0, its out-of-line copy: the pass flags, the LOD nibble, the shape parameters [[m+0x78]+0x18], each shape's item, material index, flags, pass flags and its own material's state class) and cull_occluder_aabb_test's answers per light. `hr/local_shadow_port.cpp` local_shadow_lists_run rebuilds the managers (every pointer field relocated by name), runs libs `gsys::SubmitModelShadowLists` (`libs/src/gsys/gsys_LocalShadowCasters.cpp`; tests/model_shadow_lists@libs: 10000 cases, seeds 1-3, 0 differ) per model in the order they reached region F (declared engine calls defined there: model_scene_b90_update as its sign value write from the sign source's +0xc, the occluder test as the engine's answer for the light), and checks with `hr::port_check` the pass lists' record counts, the casters' models (count, then sorted: the cull jobs run in parallel, so the records' order is not the game's) and the drawn lights' kDrawDepth / sign bits against 0x21700 of the same present. Its lists go to `BlankScene::local_shadow_lists` (per light view slot its shape items, the casters' items and models); hr draws no local shadow yet (shadows.md "RE-2"), so they drive nothing. Still read as input: the shadow target's allocation and the lights' boxes and words (light_local_shadow_update's, N3's env update), the occluder's answers, the scene's shape and material lists ([S+0xc18], [S+0xb08]: not handed over, they do not feed the local shadows). U: whether a cull job can pass its own region F while the first one copies the lists (the copy would show its records).

## What the wholesale phase must own

1. **Registration and setup:** model_unit_init and model_instance_setup on hr's own ModelUnit (0x21f00, 0x23000, shape flags, the LOD table, the precompiled lists and slots). This is the same object the models.md interface requires, keeping its frozen layout (`models.md:375`). It also owns probe-slot allocation, water and foliage item registration, the rendering-mode apply at stage setup, foliage parameter blocks, the shadow module init, the cube manager, queue managers and view elements, local-shadow targets, and terrain scene, node-tree and residency streaming.
2. **Interframe state:**
   - the block rings and copy flips (c4/c5, c3's previous frame, UboCtx, the water table);
   - the scene, wind and caustics clocks and the eased wind speed;
   - the shadow focus smoothing and the depth-measured focus;
   - GPU depth readback into the GridDepthBuffer and the occluder statistics;
   - the terrain mask cache;
   - the foliage rings and gather lists, the fluid and water simulations;
   - vfx particle simulation and the emitter buffers;
   - the env cube face cursor and the sky bake request.
3. **GPU results game logic reads back** (answers.md): the grass cut, gather lists, occlusion queries and depth picks.

The registration code item 1 ports, as hr/port units that hr no longer links (hr's model setup runs libs gsys_ModelSetup.cpp) and that have no libs equivalent yet:
- hr/port/model/shape_item_create.cpp: the shape item creators, model_unit_instanced_items_create, model_unit_init's unit flags (model_unit_items_finish itself is libs gsys::FinishModelUnitItems)
- hr/port/model/shape_item_init.cpp, instance_set_create.cpp, shape_item_lod.cpp: the item init, the instance set, the item's submesh count
- hr/port/model/instance_setup_entry.cpp (with variant_flag.cpp): model_instance_setup's entry and f_80519aa0 (test: instance_setup_entry)
- hr/port/model/instance_setup_tail.cpp: the scene overrides (its f_80513080 and step 4 are libs; test: instance_setup_tail)
- hr/port/model/instance_setup_options.cpp, instance_setup_user_data.cpp, view_param_set.cpp, unit_info_create.cpp, lod_table_write.cpp (test: lod_table_write)
- hr/port/model/instance_setup_path_flags.cpp, cascade_mask.cpp, shape_pass_bits.cpp: their behaviour is libs' (SetupModelOccluderFlags, BuildModelCascadeMask, BuildModelShapePassBits) but no emulator test checks the libs side, so the ports stay as the reference (instance_setup_path_flags: libs and port agreed on 200000 random units in an uncommitted comparison)

Item 2 is almost exactly retiring-the-engine-frame.md's "State the pass functions advance" (`:108-121`). So the wholesale phase is the phase that can take the replacement-set cut. The B-now packages can all land while the engine frame still runs, because each one leaves its mirrored inputs as they are.
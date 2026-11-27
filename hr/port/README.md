# hr/port

Exact C++ ports of the engine functions that decide what a pass is fed: each float op, its order, each `std::fma`,
and the A64 NaN compare rules. Each file's first header line states its line-by-line verification against the asm.
Files are grouped by the engine's original translation unit (address adjacency, see work/re-scratch/p2/tu/tumap.py).
The readable versions live in the subsystem directories (cull/, lod/, param/, block/, view/, model/, render/, draw/).
The top-level files are the literal forms they were proven object-code identical to, kept for one wiring batch.

Exactness is the tool for reaching parity with the game, not a permanent requirement. It holds strictly until
everything matches in the game. After that, a final readability pass may un-inline, use ordinary shared math (a
glm-like library) and idiomatic types. That pass is judged on the picture (the comparator within tolerance), not on
identical bits, and the tests in hr/port/tests/ guard it. This file holds the registers that pass needs.

## Inlined duplicates

Each entry is one engine function or code shape that the engine inlines or instantiates more than once, with every
known copy. Un-inlining later is a lookup in this table. C means traced, I means inferred.

| Shape | Out-of-line original | Inlined / duplicated copies | Port today |
|---|---|---|---|
| Parameter node parent walk | model_param_node_parent 0x831c3360 (through model_param_inherited_f54 0x831c2e70 / _f40 0x831c2f60) | cull_instance_lod_choose 0x836b87cc..0x836b8b6c, the MaxLevelDistScale walk (C) | param/param_node.cpp; inline copy in lod/instance_lod.cpp |
| Occluder box test (rectangle, pyramid, depth cells) | f_800a7f00 cull_occluder_rect_points (rectangle part only) | cull_cpu_shapes 0x800a0980 and 0x800a0a7c (C, bitwise-tested); render_job_record 0x80087e14..0x80088298 and 0x80088a38..0x800893b4, the same instructions as ccs_submesh_occluded (C) | ccs_submesh_runs.cpp and rjr_occluder_runs.cpp, two copies |
| Occluder rectangle test (pyramid levels, then depth cells) | cull_occluder_rect_test 0x834bcd60 (its box form cull_occluder_box_test 0x834bcf00: 8 corners through cull_occluder_rect_points) | tera_view_mask_build 0x8043def4..0x8043e020 (after the inline perspective rectangle of the record box 0x8043dde8..0x8043dee0, frecpe and fminp / fmaxp) (C); cull_occluder_sphere_test 0x834bca90's tail has the same shape (I, not compared by line) | terrain/view_mask.cpp: cull_occluder_rect_test and the inline copy in inline_box_test; cull_occluder.cpp |
| Record box against a plane (near corner by fcsel gt, fmul then two fmadd) | none (inline only) | tera_view_mask_build 0x8043dc1c..0x8043dc44 (the volume's planes) and 0x8043dcd0..0x8043dcf8 (a cascade's planes) (C) | terrain/view_mask.cpp box_plane_dot (both) |
| Env cube sphere test | model_cube_cull 0x8366c1d0 (the test at 0x8366c254) | cull_cpu_shapes 0x8009fbe0..0x8009fc5c (C) | model_cube_cull.cpp and ccs_cascades.cpp |
| Per-view instance cull | template instances; cull_instances_view 0x8363c470 is one of them | 190 call sites of the LOD choice in the instances (C); the variants in ccs_view_cull_variants (C) | cull_instances_view.cpp, ccs_view_cull_variants.cpp |
| Single-view instance cull entries | template entries 79 / 111 of table 0x84c2f838 | 79 at 0x812342c0..0x81236088 and 111 at 0x83647b20..0x83649a5c inline cull_query_rotate_pair 0x8366cdc0, cull_query_block_alloc 0x8366d570, cull_occluder_sphere_test 0x834bca90, cull_instance_lod_choose 0x836b82e0, cull_instance_lod_nibble_store 0x835b2190, cull_instance_lod_flush 0x835b21f0 (twice), cull_visible_list_add 0x8366d170; 111 also cull_cascade_mask_instance 0x835c2550 (0x83648450..0x83648564) and cull_arena_commit (0x83647cc0..0x83647d98) (C) | the template in cull/instances_view.cpp, ccs_view_cull_variants.cpp |
| Per-view model cull | template instances cull_model_views_0 0x8364f5d0 .. _31 0x8365d720 | the inline copies in cull_cpu_shapes, including 0x8009bd3c..0x8009bdd4 (C); the region-B verifier counted three, checked by operation counts | ccs_model_views.cpp |
| sincos table head | ubo_param_texsrt_mode0 0x814ec580..0x814ec5bc | ubo_param_convert_srt2d 0x814ebbc0, texsrt_mode1 0x814ec640, texsrt_mode2 0x814ec6f0 (C) | sincos_table.h |
| Ring copy refresh (dirty spread over the instance's block copies) | none out of line found (C) | model_world_matrix_set_full 0x8082881c..0x80828e0c and 0x80829250..0x808294ac; cull_cpu_shapes instance_slot_copy 0x8009cd1c..0x8009d2d8, flush 0x8009d22c..0x8009d2a0 (C) | model/world_matrix.cpp ring_copies_refresh; render/cull_cpu_shapes.cpp, ccs_entry.cpp |
| Submesh range draw (triangles) | draw_mesh_submesh_range_tris 0x83607840 | render_job_record's run loop 0x80088374..0x80088454, the same instructions (C) | rjr_run_loop.cpp, rjr_submesh_draw.cpp |
| Local-depth-shadow casters add | model_lds_casters_add_a 0x80521420 | model_lds_casters_add_b 0x80b96390: same body, different gates (C) | lds_casters_add.cpp |
| c3 block address computation | ubo_block_member_copy 0x80355380 (8 call sites) | ubo_view_camera_write 0x806dc9c4..0x806dcac4; job_scheduler B693 0x80082c60..0x80082d28; job_scheduler_virtual B258 0x80084b1c..0x80084be0 (C) | view/view_pool.cpp, view/view_camera.cpp, render/job_scheduler.cpp |
| Block alignment getter (vfunc slot vs ubo_alignment_get 0x8002a580) | ubo_alignment_get 0x8002a580 | ubo_block_member_copy B0..B1, B7..B8 (re-read at 0x80355528 / 0x803555a0); ubo_view_camera_write 0x806dc9e0..0x806dc9f4, 0x806dca2c..0x806dca40; job_scheduler 0x80082ca8 / 0x80082cb8 (results dropped) (C) | view/ |
| Element claim loop | none known | job_scheduler 0x80081140..0x80081210; job_scheduler_virtual 0x80083c60..0x80083d00 (C) | render/job_scheduler.cpp |
| gfx buffer map / flush | gfx_buffer_map 0x800a8df0, gfx_buffer_flush_cached 0x800a9510 | ubo_material_copy_write 0x8009b7b0; shape_world_write_billboard 0x8009b8a0; shape_world_write_units 0x8009ba60 (C); called out of line from ubo_shape_block_write 0x8150022c / 0x81500540 (C) | render/cull_cpu_shapes.cpp; local copies in block/skeleton_palette_block.cpp |
| Model unit default block update (vfunc +0x320) | f_835b9b00 model_unit_block_update_default | cull_cpu_shapes 0x800a1d14..0x800a1d54 (when vtable +0x320 == [g_84ca3160]); f_835b8550 0x835b8604..0x835b8644 (C) | not ported as such; its callee block/skeleton_palette_block.cpp |
| Rigid-row transpose (zip / st2 of a 3x4 matrix) | none | shape_world_block_write 0x814e8728..0x814e8754; ubo_shape_block_write 0x81500440..0x8150047c (C) | block/shape_world_block.cpp, block/skeleton_palette_block.cpp |
| Instance uniform bind (member slot of the current copy, stage binds by mode byte) | related to ubo_object_bind_uniform 0x8029f590, not identical | draw_occlusion_gated_b 0x80095738..0x80095860, 0x80095b34..0x80095cac, 0x80095ff0..0x80096124, out-of-line blocks 0x800962bc.., 0x80096d20.. (C) | render/occlusion_gated_draw.cpp instance_uniform_bind |
| Geometry mode + flag before the first draw | record_loop_inline 0x80087578 / 0x800882cc (render_job_record) | draw_occlusion_gated_b 0x80095a00 / 0x8009661c, 0x80095f08 / 0x8009667c, 0x800961d8 / 0x800966e4 (C) | render/job_record.cpp, render/occlusion_gated_draw.cpp |
| Query report (flag mark, GetAddress, ReportCounter) | model_block_bind in render_job_record 0x80087640..0x800876dc | draw_occlusion_gated_b 0x80095924..0x800959a8, 0x80095e40..0x80095ec8 (C) | render/job_record.cpp, render/occlusion_gated_draw.cpp |
| Precompiled list call (inline list copy) | command_call_list, job_record 0x80088590.. | draw_occlusion_gated_b 0x80096d6c.., 0x800969c4.., 0x80096a48.., 0x8009684c.. (C) | render/job_record.cpp, render/occlusion_gated_draw.cpp |
| Cull-volume box outside test | cull_frustum_aabb 0x80029240..0x80029278 | cull_submesh_next_visible 0x800a8238..0x800a8270, the same instructions (C) | cull/frustum_aabb.cpp, cull_submesh_next_visible |
| Camera AABB test (5 planes) | cull_camera_aabb_test5 0x8356d490 | every cull_model_views entry with index bit 4 (entry 31: 0x8365da8c..0x8365dba8) (C); cull_camera_aabb_test 0x8356d390 has the same plane-corner shape | cull/camera_aabb.cpp, cull/model_views.cpp |
| Model views entries inlined | cull_model_views template, entries 19 / 27 / 51 (table 0x84c30038) | cull_cpu_shapes from 0x8009be88, 0x8009bfb8, 0x8009be0c; they include cull_model_sphere_view_test 0x835c1d10, choose_instance_lod 0x836b82e0, cull_query_rotate_pair 0x8366cdc0 (twice), and in entry 27 cull_cascade_mask_sphere 0x835c21b0 / _box 0x835c2370 (C) | cull/model_views.cpp (template serves both) |
| Instance cull entries with inlined callees | cull_instances_view template (table 0x84c2f838) | entries 79 0x812342c0 and 111 0x83647b20 are separate code with callees inlined (C; not ported) | hooks |
| Query rotate | cull_query_rotate 0x8366cb40, cull_query_rotate_pair 0x8366cdc0 (same operations, other block order) | the zero/alloc tails in each template entry, e.g. 0x8363cff8, 0x8364fa54 (C) | cull/visible_list.cpp |
| Read-back request | none | cull_instances_view B35..B37 (kind 1); model views 0x8365dea8..0x8365df20 (kind 0) (C) | cull/instances_view.cpp, cull/model_views.cpp |
| Near test + 4 side planes | cull_model_sphere_view_test 0x835c1d10 | cull_instances_view's two paths, with different fma nesting (C) | cull/model_sphere.cpp, cull/instances_view.cpp |
| Cube record add | cull_cube_record_add 0x8360aa50 | cull_cpu_shapes 0x8009fd04..0x8009fde0 (C) | cull/cube_record.cpp, render/cull_cpu_shapes.cpp |
| Camera AABB test (inline) | cull_camera_aabb_test 0x8356d390 | cull_cpu_shapes 0x800a1efc..0x800a1fe4 (C) | cull/camera_aabb.cpp, render/cull_cpu_shapes.cpp |
| Shape sphere merge | shape_sphere_merge 0x800a8000 | shape_sphere_world_update 0x800a8400 (C) | render/cull_cpu_shapes.cpp |
| Model manager shadow-list submit | model_mgr_shadow_lists_submit 0x8051a9a0 | cull_cpu_shapes region F 0x8009fa10..0x8009fffc, wholly (C); model_scene_b08_shapes_add's body appears in both | render/cull_cpu_shapes.cpp, model/scene_b08_shapes.cpp |
| Model default vfuncs inlined | the shape spheres update (vfunc +0x2e8), the anim step (vfunc +0x2a0) | cull_cpu_shapes region A (C) | render/cull_cpu_shapes.cpp |
| View block scheduler pass | job_scheduler 0x8007fe60 region | job_scheduler_virtual 0x80083960, the m3 twin (listed by the view_block verifier) | view_block.cpp |
| Env update helpers (index clamp, NaN test, fmaxnm / fminnm, 16-byte copy, pair store, fmsub, vec4 scale) | math_vec4_scale 0x834a5280 (vec4 scale); the rest have no out-of-line original found (I) | scene_env_procedural_update 0x80494700..0x80499790, inline throughout (C) | anonymous helpers in env/env_update.cpp |
| Env update item / ocarina event check | none out of line found (I) | scene_env_procedural_update phase 0 0x80494700.. (C) | env/env_update.cpp update_item, ocarina_event_check |
| Env camera record / water fog node walk | the param getters beside the update (0x80494300, 0x804946a0, 0x80499730) | inline in the update's water fog and tail sections (C) | env/param_walk.cpp, env/env_update.cpp |
| Cascade sphere test | none (inline only) | cull_cpu_shapes 0x800a054c..0x800a069c (C) | cull/cascade_sphere.cpp (called by render/cull_cpu_shapes.cpp) |
| Vfx signed qword bitmap bit test ((k < 0 ? k + 63 : k) >> 6, lsr by k mod 64) | f_81252430 (renderer slot +0x2e0) | vfx_renderer_draw_setup 0x805e5a30..0x805e5a58 (the DrawPass bit of ri+0x28); f_812ac580 0x812ac5c0.. (the pass draw callbacks' masks); the 32-bit form f_82bea440 (slot +0x300) (C) | vfx/renderer_module.h vfx_bitmap64_test, vfx_renderer_has_variation |
| Vfx core number (TLS slot [g_84ca78d0] - 1, else GetCurrentCoreNumber) | none out of line found (C) | vfx_draw_by_method 0x8027c0d8 / 0x8027c118 / 0x8027c2b4; vfx_draw_scene_method 0x8027c498 / 0x8027c4b8; draw_method_dispatch 0x8027ca38 / 0x8027ca74 / 0x8027ccec (C) | the VfxHooks::core_number hook |
| Vfx info block copies (method -> eset / emitter -> render info, bind caches written back) | none (inline only) | vfx_draw 0x81270de0..0x81270e2c, 0x81270e78..0x81270eec, write-back 0x81270f7c; vfx_emitter_draw 0x81261388..0x812613f0, write-back 0x81261560; the callback block f_812adae0 / f_812ae1e0 (C) | vfx/eset_draw.cpp, vfx/emitter_draw.cpp, vfx/system_callbacks.cpp vfx_callback_draw_args |
| Vfx renderer slot-inline compares (vtable slot == default getter, else blr) | f_808387d0 (+0x2d0), f_80559f60 (+0x3b0) | f_8002e240 0x8002e264..0x8002e270, 0x8002e2d0..0x8002e2dc, 0x8002e2e4..0x8002e2ec (g_84ca2cb0 / g_84ca2cb8); f_8003bf90 (the DrawPass 7 read) (C) | vfx/gsys_callback.cpp reads the fields (all ten renderer vtables hold the defaults) |
| Vec3 normalise (0 under 9.09e-14, infinite length rescaled by 3.13e-20) | math_vec3_normalize 0x8002b0a0 (1966 callers) | light_local_shadow_update B225..B228 / B365, B232..B235 / B390, B273..B276 / B392, each with its own square order (C) | shadow/local_shadow_sources.cpp normalise_8002b0a0 and three inline copies |
| Vfx camera block eye (fneg, fmul, fmls twice per axis) | none (inline only) | vfx_draw_scene_method 0x8027c58c..0x8027c5c4; vfx_draw_view_kind_method 0x8027b974..0x8027b9a0, the same operations (C) | vfx/draw_method.cpp and vfx/view_kind_method.cpp, two copies |
| Vfx view group gate (each group word of [view+0x5f8], then the last group, vfx_group_has_emitters) | none (inline only) | vfx_draw_scene_method 0x8027c3a0..; vfx_draw_view_kind_method 0x8027b7b0..0x8027b80c and again 0x8027b88c..0x8027ba9c (C) | vfx/draw_method.cpp inline; vfx/view_kind_method.cpp view_has_emitters |
| Vfx kind-method pair (colour writes off, two vfx_draw_view_kind_method calls on [view+0x18], back on) | none | f_802795c0 0x802795c0..0x80279724 and f_80279730 0x80279730..0x80279898 (the same code but methods / kind) (C); pass_water 0x802794e8..0x80279578 is a variant (C) | vfx/pass_water.cpp draw_method_pair (the two), pass_water inline |
| Gfx buffer map / cached flush (port copies, phase 2; the vfx copies verified by line and by tests/vfx_bind) | gfx_buffer_map 0x800a8df0, gfx_buffer_flush_cached 0x800a9510 (out of line; vbuf_dynamic_map 0x80105e80 and f_812bcd00 call them) | none inlined in the engine: the port has two local copies | block/skeleton_palette_block.cpp gfx_buffer_map, block/shape_world_block.cpp (through the integration); vfx/agl_bind.cpp vbuf_dynamic_map and vfx/gfx_bind.cpp vfx_ring_buffer_flush call hook_nvn_buffer_map / hook_nvn_buffer_flush_mapped_range directly |

## Recurring math shapes

The shapes the shared math types will cover, and where the engine's float order or fma use differs from a library
call. While parity is open, each port keeps the engine's form. In the final pass, these are the places where results
may move by a rounding.

| Shape | Engine form | Where |
|---|---|---|
| Sphere (x, y, z, r) in view space | Row times vector as an fmla chain: `fma(r2, z, fma(r1, y, r0 * x)) + t`. The term order is per site. | cull_instances_view, ccs_model_sphere, cull_occluder |
| Plane (n, d) distance | `fma(nz, z, fma(ny, y, nx * x)) + d`, the side tested with b.mi / b.pl NaN rules. The engine cull-volume plane is 0x20 bytes apart; the port's CullVolumePlane is 0x14. | cull_frustum_aabb, camera_aabb_test, cascade_box_test |
| AABB against planes | The corner is picked per plane by sign (fcmlt + bsl), then an fmla chain. Some sites use 8 explicit corners. | ccs_camera_aabb, cull_frustum_aabb, model80 light box |
| mat34 (3 view rows) times point | fmla per row in a fixed column order. | ccs_submesh_runs, rjr_occluder_runs (row 2's y product is R21·t16 in the code but t16·R21 in the port; equal except for NaN payloads) |
| Reciprocal square root | `frsqrte` + `frsqrts` Newton steps, exact A64 semantics (NaN rule, single rounding at overflow), not `1/sqrtf`. | shape_billboard_matrix |
| Min / max | `fmaxnm` / `fminnm` (FPMaxNum: a quiet NaN against a number gives the number) and `fmaxv` / `fminp` / `fmaxp` reductions. | env_procedural_*, model_cube_cull, ccs_submesh_runs |
| Float to int | `fcvtzs` (saturating, NaN to 0), not a C cast. | a64.h `fcvtzs_w`, instance_lod |
| sin / cos | The engine's table lookup (sincos_table.h), not libm. | param_convert texsrt modes |
| libm sinf / cosf | The sdk libm's sincosf (optimized-routines: double polynomial, round() reduction, fixed-point 2/pi for large x), not the host's. | math/sincosf.cpp |

## Magic numbers

Constants stay named, with the image address they load from (`kDeviationEpsilon = f32_from_bits(0x33d6bf95u); //
g_83e61094`). Bit masks are named by meaning. If the meaning is unknown, they are named by what the code does with
them, and the comment says so.

Constants named so far with their image addresses (the full list is in each file's comments): the sincos table
[g_84cb4dc8] = 0x85b711b4; the converter tables 0x8489a438 (by type) and 0x8489a420 (texsrt by mode); the billboard
mode table g_8489ab30 and its vectors g_83e414a0 / g_83e40ba0; the srt2d vectors g_83ca33e0, g_83ca3138, g_83e3ff70,
g_83e412b0 and polynomial [g_84ca2be8] / [g_84ca2bf0]; the LOD epsilon g_83e61094 and ramp g_83e610ec; the clock
periods 600 / 3600 / 216000 (immediates at 0x80dd91a8 / 0x80dd91b0 / 0x80dd91bc) and 120 (job_list_build_b
0x80c7dbc0); the cull code addresses kDefaultCascadeBoxTest 0x83565d60, kModelCubeCullDefault 0x8366c1d0,
kQueryGateOff 0x8366cb30; QueryGlobals::pool g_84ea2cc8, the frame [[g_84ca6db8]+0xc].

## Split views of one engine object

Two port structs can describe the same engine object, each with the fields its readers use. The final pass merges
them, because a merge changes the port struct offsets and with them the object code.

- The sun shadow object: `cull::SunShadow` (cull/cascade_box.h) and `cull::CascadeSet` (cull/model_sphere.h).
- The shape item SI (`[model+0x100][i]`):
  - `block::ShapeItem` (block/types.h) is the block writers' view: res, flags, copies, slots, staging.
  - `render::ShapeListItem` (render/cull_cpu_shapes_types.h) is the shape-list view (E2).
  - `render::ShapeItem` (render/job_record_types.h) is the draw path's view: drawer, model, shape index, path flags,
    instance count, entries, view lists, occlusion query.

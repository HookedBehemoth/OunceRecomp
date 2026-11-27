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
| Vfx core number (TLS slot [g_84ca78d0] - 1, else GetCurrentCoreNumber) | none out of line found (C) | vfx_draw_by_method 0x8027c0d8 / 0x8027c118 / 0x8027c2b4; vfx_draw_scene_method 0x8027c498 / 0x8027c4b8; draw_method_dispatch 0x8027ca38 / 0x8027ca74 / 0x8027ccec; draw_deformable_model 0x80436d8c..0x80436da4 / 0x80437e38 (the mask cache's miss slot) (C) | the VfxHooks::core_number hook; terrain/mask_cache.cpp through os_core.h os_core_index (UNVERIFIED) |
| Vfx info block copies (method -> eset / emitter -> render info, bind caches written back) | none (inline only) | vfx_draw 0x81270de0..0x81270e2c, 0x81270e78..0x81270eec, write-back 0x81270f7c; vfx_emitter_draw 0x81261388..0x812613f0, write-back 0x81261560; the callback block f_812adae0 / f_812ae1e0 (C) | vfx/eset_draw.cpp, vfx/emitter_draw.cpp, vfx/system_callbacks.cpp vfx_callback_draw_args |
| Vfx renderer slot-inline compares (vtable slot == default getter, else blr) | f_808387d0 (+0x2d0), f_80559f60 (+0x3b0) | f_8002e240 0x8002e264..0x8002e270, 0x8002e2d0..0x8002e2dc, 0x8002e2e4..0x8002e2ec (g_84ca2cb0 / g_84ca2cb8); f_8003bf90 (the DrawPass 7 read) (C) | vfx/gsys_callback.cpp reads the fields (all ten renderer vtables hold the defaults) |
| Vec3 normalise (0 under 9.09e-14, infinite length rescaled by 3.13e-20) | math_vec3_normalize 0x8002b0a0 (1966 callers) | light_local_shadow_update B225..B228 / B365, B232..B235 / B390, B273..B276 / B392, each with its own square order (C) | shadow/local_shadow_sources.cpp normalise_8002b0a0 and three inline copies |
| Vfx camera block eye (fneg, fmul, fmls twice per axis) | none (inline only) | vfx_draw_scene_method 0x8027c58c..0x8027c5c4; vfx_draw_view_kind_method 0x8027b974..0x8027b9a0, the same operations (C) | vfx/draw_method.cpp and vfx/view_kind_method.cpp, two copies |
| Vfx view group gate (each group word of [view+0x5f8], then the last group, vfx_group_has_emitters) | none (inline only) | vfx_draw_scene_method 0x8027c3a0..; vfx_draw_view_kind_method 0x8027b7b0..0x8027b80c and again 0x8027b88c..0x8027ba9c (C) | vfx/draw_method.cpp inline; vfx/view_kind_method.cpp view_has_emitters |
| Vfx kind-method pair (colour writes off, two vfx_draw_view_kind_method calls on [view+0x18], back on) | none | f_802795c0 0x802795c0..0x80279724 and f_80279730 0x80279730..0x80279898 (the same code but methods / kind) (C); pass_water 0x802794e8..0x80279578 is a variant (C) | vfx/pass_water.cpp draw_method_pair (the two), pass_water inline |
| Gfx buffer map / cached flush (port copies, phase 2; the vfx copies verified by line and by tests/vfx_bind) | gfx_buffer_map 0x800a8df0, gfx_buffer_flush_cached 0x800a9510 (out of line; vbuf_dynamic_map 0x80105e80 and f_812bcd00 call them) | none inlined in the engine: the port has two local copies | block/skeleton_palette_block.cpp gfx_buffer_map, block/shape_world_block.cpp (through the integration); vfx/agl_bind.cpp vbuf_dynamic_map and vfx/gfx_bind.cpp vfx_ring_buffer_flush call hook_nvn_buffer_map / hook_nvn_buffer_flush_mapped_range directly |
| Foliage program variation choice (option strides, stride(d) = d < count ? table[d] : table[0], idx 0 the default, idx - 1 past the count the first variation) | none out of line found (I) | vegetation_draw_list_dispatch 0x82c223d4..0x82c224c4; vegetation_grid_draw_list_dispatch 0x82c22934..0x82c22988; cull_grass_cut_dispatch 0x80582c78..0x80582d40; cull_dispatch_lists 0x80584010..0x80584438 (Ornament) and 0x805840f8..0x8058419c (LowTree); vegetation_mesh_placement 0x80883520..0x808835bc, 0x808839b4..0x80883a60 (smaddl), 0x80883a9c..0x80883b4c, 0x80883b7c..0x80883c24 (C) | foliage/types.h option_stride, variation_select (verified 2026-11-27) |
| Storage block barrier / flush for read (vfunc +0x10 default calls +0x58 with {0, 2}; +0x58 default Barrier by the pair's second word when +0x30) | f_834bc090 (+0x10), f_834bc040 (+0x58) | cull_dispatch_lists 0x80583f84..0x80583fd8; vegetation_mesh_placement B19..B21, B25..B28, B89..B91, B95..B98, B109..B111, B120..B122 (C); called virtually (not inlined) in vegetation_grid_draw_list_dispatch 0x82c229c4 with {0, 1} | foliage/types.h block_barrier, block_flush_for_read (verified 2026-11-27) |
| Storage block current-copy address ([+0x80] or pool offset + (copies >> 4) * count * ((size + a - 1) & -b), the alignment slot read twice) | none out of line found (I) | cull_dispatch_lists B54..B61, B87..B98; cull_task_block_fill 0x80cb2e6c..0x80cb2f58 (the flush range); f_80cabe50 0x80cad8f8..0x80cad9c0; vegetation_mesh_placement B30..B32 (C) | foliage/types.h block_copy_address; foliage/task_block_fill.cpp inline (verified 2026-11-27) |
| Strided member words write | f_80cb30c0 | cull_task_block_fill m7 0x80cb2d10..0x80cb2d7c and m9 0x80cb2e08..0x80cb2e68 (C) | foliage/task_block_fill.cpp block_member_words_write and two inline copies (verified 2026-11-27) |
| Foliage unit kind gate ((dynamic filled and non-empty) or (file filled and non-empty)) | none (inline only) | cull_dispatch_lists B12..B15 / B20..B23 with B69..B77; vegetation_mesh_placement B38..B40 / B62..B66, B48..B50 / B73..B77 (C) | foliage/cull_dispatch.cpp and foliage/mesh_placement_variation.cpp kind_has_units, two copies (verified 2026-11-27) |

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

## What hr still takes from the engine or derives itself

The port queue. Each row is one input that hr takes from the engine (a hand-over) or computes by its own rule (a
STOPGAP), with the engine functions that compute it. Sources: docs/graphics/zoo-inputs.md (engine-computed rows and
STOPGAP ids, in backticks) and the hand-over sections of work/handover/compare.md. Rows are in wiring order: terrain,
water, model setup, cull, shadows, effects, view / env, then the rest.

- **Size** is the function's instruction count from `tools/re/re --game games/oot fn` (4 bytes each). Over 6000, the
  count is from the tool's limit message.
- **Status:** "ported + verified" means a file here whose header says "Verified against … by line on <date>". "Ported
  in part" says what is missing. "Hook" means the port calls the engine function instead of porting it.
- **U:** the computing function is not found. A row with U needs RE before it can be ported.
- A ported function is not always wired in. hr may still take the hand-over.

| # | Input | Engine function (address, size) | Status | hr/port file |
|---|---|---|---|---|
| 1 | Terrain record mask per (camera, tera view): `tera-view-mask`, `terrain-view-select`, `terrain-occluder`, `terrain-deformer-y`; compare.md "Terrain selection" `mask` | tera_view_mask_build 0x8043d720 (598); its per-camera cache f_83a741c0 0x83a741c0 (307) | Ported in part: 0x8043d720 verified; draw_deformable_model's mask cache 0x80435ffc..0x80436140 (which calls it per drawer view, tera view and camera) ported, UNVERIFIED; f_83a741c0 (which calls it per camera, with which arguments) not ported. The deformer list scene+0x2d58's writer: U | terrain/view_mask.cpp, terrain/mask_cache.cpp |
| 2 | Terrain selection: records, z / x seams, LOD rows S+0x230..+0x3f8 (`terrain-lod`, `terrain-class` node walk); compare.md "Terrain hand-over" | tera_ground_select 0x807f75e0 (3567), tera_ground_node_test 0x807fb000 (1095) | Ported + verified (the header names the ported parts) | terrain/ground_select.cpp, ground_select_post.cpp, work_heap.cpp |
| 3 | Terrain view parameters: f10 (`[g_84e5e258]`+0x2e9), view +0x37 / +0x39 (`terrain-lod`, `terrain-class`) | tera_scene_view_setup 0x80a39c40 (147), tera_view_select 0x80a3c1e0 (299) | Not ported (types only in ground_select.h). The 0x2e9 byte's writer: U | – |
| 4 | Terrain normal map scale (`terrain-normal-k`) | tera_normalmap_draw 0x809f1e80 (880) | Not ported. The input's +0x40 writer: U | – |
| 5 | Terrain words with no known writer: `terrain-cube-far` (G+0xf00), `terrain-material`, `terrain-fade`, `terrain-morph-y`, `terrain-bake-category` | U | Not ported | – |
| 6 | Water-volume list per view: `engine-water-list`, `water-view-test`, `water-volume-index`; the plain items' rows, sphere and shape (compare.md "Water Temple plain items") | water_volume_view_list_build 0x8034cea0 (499) | Ported + verified. Item+8's writer: U. The model's world matrix vfunc [model]+0x78: not ported | water/water_volume_list.cpp |
| 7 | Water primitives (engine block 0x21900 \| shape: the surface quad, shapes 0xb / 0xd) | Read by pass_closest_surface 0x80299510 (6175) from V = [[g_84ca9c38]], X = [[g_84ca9c30]]; their builder at module setup: U | Not ported | – |
| 8 | Water surface sim texture (`water-sim`) | view_system_slots_env_write 0x803503c0 (146); water_surface_sim_update 0x8048d9a0 (999) | Not ported (water_surface_sim_update is a hook of the env update) | env_hooks.h (hook) |
| 9 | Shape item path flags w[SI+0x54], h[model+0x2fc]: `engine-shape-flags`, `path-flags-derived` | model_unit_init 0x8051c740 (887); model_instance_setup 0x805134c0 (3303) | Ported in part: model_unit_init's shape item and unit flag parts; model_instance_setup's option and path flag fragments (its material loop, `record_bit9_set`, not). Bit 3's writer: U | model/shape_item_create.cpp, model/instance_setup_path_flags.cpp, model/instance_setup_options.cpp |
| 10 | Instanced items and the instance set: `engine-instanced-items`, `submesh-runs-instanced` | model_unit_instanced_items_create 0x8051a4e0 (42), instance_set_create 0x8050f200 (70), model_unit_shape_item_set 0x8051dd50 (117) | Ported + verified | model/shape_item_create.cpp, model/instance_set_create.cpp |
| 11 | Cascade mask and view-record inputs (R+0x1b, R+0x10, e+5, e+4, e+8, D+0x2c): `engine-cascade-mask`, `engine-view-records`, `cascade-mask-t`, `cull-inputs` (the material setup) | model_cascade_mask_build 0x805100d0 (511), model_shape_pass_bits_build 0x8051f560 (908) | Ported + verified, not wired in | model/cascade_mask.cpp, model/shape_pass_bits.cpp |
| 12 | Model LOD table T+0 / +8 and the Q words (`lod-table`) | model_lod_table_write 0x80516d50 (108); Q's constructor f_8051a590 (121) | Not ported (hr/renderer.cpp has its own copy of the T rule). The writers of Q+0x38, +0x3c, b+0x84, Q+0x88 bit 5: U | – |
| 13 | Shape seed c4 +0x34 and the LOD coefficients Q+0x40 / +0x44 (compare.md "Seeds"; `lod-table`) | shape_unit_seed_write 0x800a87a0 (123); shape_block_lod_seed_write 0x800a9540 (2762) | Ported in part: 0x800a87a0 whole; of 0x800a9540 only the instance seed store (0x800a95d8, 0x800a97c4..0x800a9904) | shape_block.cpp |
| 14 | Material params c5, +0x35c p_world_wind_affect_ratio (`world-wind-affect-ratio`; compare.md "c5") | model_component_calc 0x82dfa8a0 (2601); model_unit_material_param_set 0x80513400 (38), _by_name 0x809856a0 (41) | Ported in part: the two setters whole; of model_component_calc only the wind ratio part. The unit's material value store stays a hand-over (game logic) | model/wind_params.cpp, model/unit_material_param.cpp, model/material_param_by_name.cpp |
| 15 | Scene clocks for c3 m3 (compare.md "Fields needed") | dynres_a 0x8034dac0 (1255) | Ported in part: job 2 (0x8034de54..0x8034def4) only | view/scene_clocks.h, view_clocks.cpp |
| 16 | World offset c4 +0x40 (`world-offset-full`) | model_world_matrix_set_full 0x80828170 (1274) | Ported + verified. The [[model+0x48]+0x70] byte's writer: U | model/world_matrix.cpp |
| 17 | Model and shape spheres, submesh boxes: `model-sphere`, `engine-model-sphere`, `submesh-runs-skinned` | shape_sphere_world_update 0x800a8400 (217), submesh_boxes_world_update 0x800acd20 (158), cull_cpu_shapes region A | Ported + verified. The skinned shape's box writer: U | shape_sphere_world_update.cpp, submesh_boxes_world_update.cpp, ccs_entry.cpp |
| 18 | Skeleton palette block kept across frames (`palette-skip-first`) | ubo_shape_block_write 0x81500200 (215) | Ported + verified; the skip is history (the block's last write) | block/skeleton_palette_block.cpp |
| 19 | Probe slot and point (`probe-slot-owner`) | model_probe_point_update 0x8050d9f0 (1217) | Not ported. The model box +0x3b8's writer: U | – |
| 20 | Per-model CPU cull: `cull-cpu-shapes`, `engine-cull-flags`, `submesh-runs-list`, `cascade-no-view-record`, `cascade-cull-instanced`, `cull-inputs` (shape loop, view index, instance records 0x21300) | cull_cpu_shapes 0x8009bb80 (12451) | Ported in part: regions A, E1, E2, F, the submesh runs and the view index verified; the dispatch 0x8009bdd8..0x8009c108 and region G (0x800a1c60..) not; the item vfuncs that are not the defaults are hooks. The writer of h[model+0x10] and the caller's w1: U | ccs_*.cpp, render/cull_cpu_shapes.cpp |
| 21 | Per-view model and instance cull, instance LOD (`occluder`, `lod-table` rule) | cull_instances_view 0x8363c470 (319), cull_instance_lod_choose 0x836b82e0 (595), cull_model_views_0 0x8364f5d0 (374) and its template twins | Ported in part: the template verified; the inlined entries cull_cpu_occlusion_reader 0x812342c0 (1896) and cull_instances_view_e111 0x83647b20 (1987) not | cull/instances_view.cpp, lod/instance_lod.cpp, cull/model_views.cpp |
| 22 | The cull view V (camera records, flags, V+0x818) | cull_view_setup 0x807cd670 (375) | Not ported (read from guest memory) | – |
| 23 | The occluder O = V+0x818: `engine-o818`, `occluder`, `submesh-runs-occluder` ([VR+0x2d0], w[VR+0x2e8]) | job_calc_runner 0x800998a0 (1969) stores it; built by report_reader_a 0x80365f00 (446), cull_grid_occluder 0x80822260 (282), cull_cpu_objects 0x808226e0 (1466), cull_occluder_proj_setup 0x80823e00 (478) | Not ported (the test cull_occluder_sphere_test 0x834bca90 (180) is verified). L+0x3b14 bit 16's writer: U | cull/occluder_sphere.cpp (the test only) |
| 24 | Pass cull volume [P+0x18] + 0x480·k + 0x2f0 and the camera records: `submesh-runs-volume` (volume), `engine-cascade-culls` (camera F, near / far), `camera-main-binding` | view_main_records_set 0x8035a240 (113), view_camera_set 0x8035a410 (192); sead_persp_proj_inline_b 0x8035a8c0 (1422) | Ported in part: the first two verified; sead_persp_proj_inline_b (the frustum F+0x1f0..+0x264) not. h[view+0x468]'s writer and the cascade slots' (5..7) camera writer: U | view/camera_volume.cpp |
| 25 | Job draw flags w21 and pass keys (`submesh-runs-volume`) | render_job_record 0x80084de0 (6516) | Ported in part: the draw path from 0x80085bac; the context setup 0x80085560..0x80085ba8 not. K+0x18 bits 29 / 30, P+0xc bit 5: U | rjr_*.cpp, render/job_record.cpp |
| 26 | Instanced drawer inputs (engine block 0x21400) | draw_occlusion_gated_b 0x800955a0 (3752) | Ported + verified. The pass setup's ctx flags and queue byte: U | render/occlusion_gated_draw.cpp |
| 27 | Main view mask V+0x3b2c (`main-view-mask`) | U (the view setup's setter) | Not ported | – |
| 28 | Sun shadow record F, its cascade records and planes: `engine-sun-shadow-record`, `cascade-planes-hr` | sun_shadow_cascade_setup 0x80733120 (312), cascade_planes_build 0x80731c40 (816); sun_shadow_cascade_ranges 0x80732f40 (114) | Ported in part: sun_shadow_cascade_ranges verified; setup and planes not. The pointer-to-member words' writer: U | shadow/sun_shadow_cascade_ranges.cpp |
| 29 | F+0x2b0, the cascade calc type (`cascade-2b0`) | shadow_module_init 0x809ccbc0 (534) | Ported + verified | shadow/shadow_module_init.cpp |
| 30 | Cascade skip limits f[K+0xd88 + 8k] (`cascade-cull-skip`, `engine-cascade-culls` skip) | U | Not ported | – |
| 31 | Split distances and the shadow focus (`shadow-focus`) | sun_shadow_split_update 0x80492370 (680), view_focus_smooth 0x8035d270 (88); the depth grid (row 23) | Not ported (sun_shadow_split_update is a hook of the env update) | env_hooks.h (hook) |
| 32 | Local depth shadow box, camera and sources (`local-shadow-state`; compare.md "Local depth shadows: inputs") | light_local_shadow_update 0x8049dd00 (2691); frustum_from_projection 0x80360a60 (577) | Ported in part: the box, the default camera path and the sources verified; the L+0x5f8 bits 7 / 13 / 24 and M+0xc08 == 1 paths not; frustum_from_projection is a hook. L+0x6a4's writer: U | shadow/light_camera.cpp, shadow/local_shadow_sources.cpp |
| 33 | Local depth shadow pass entry and map draw (compare.md "Local depth shadows") | pass_local_shadow 0x80255be0 (5961) | Ported + verified (its engine calls are hooks) | shadow/local_shadow_entry.cpp, shadow/local_shadow_pass.cpp |
| 34 | Local depth shadow config L+0x7b0.., L+0x698 bit 12, the pad L+0x6c4 | local_depth_shadow_component_setup 0x82e73160 (1654), f_82e74cc0 (62), f_82e750f0 (25) | Not ported (config: take from captures). The file defaults: U | – |
| 35 | Rendering mode: cascades on, env 0x4cc, sky mode (`rendering-mode-links`, `mirror-rendering-mode`) | scene_rendering_mode_apply 0x80ea2840 (237) | Not ported | – |
| 36 | Projection shadows: item 0 weight, scroll / rotation / BiasTrans, sampler (`proj-a-weight`, `proj-anim-state`, `proj-sampler-filter`, `fog-projection`) | proj_shadow_bias_animate 0x80528860 (102), env_cloud_scroll_update 0x803d2500 (137), proj_shadow_item_init 0x80cf8f30 (233), ubo_projection_tex_write 0x80426710 (104); weight in scene_env_wm_apply (row 49) | Not ported. The sampler filter's writer: U | – |
| 37 | Screen-space shadow settings and fade (`engine-ss-shadow`, `ss-shadow-params`) | U ([scene+0xc08]+0x318.., camera +0x1e8, the merge's c5) | Not ported | – |
| 38 | Shadow words with no known writer: `shadow-mode`, `static-shadow-gate`, `static-fade-words`, `scene-e20-bits`, `cascade-bias`, `static-bias`, `shadow-sampler`, `env-set-switch` | U | Not ported | – |
| 39 | Vfx view parameters c13 (`vfx-c13-30`; compare.md "Effects: inputs") | vfx_view_param_build 0x8027d040 (477), vfx_view_param_finish 0x8027cde0 (12) | Not ported (hooks). [[sys+0x1030]+0x22d0]'s writer: U | vfx/hooks.h (hook) |
| 40 | Vfx draw list and its order (`vfx-tie`) | vfx_draw_list_build 0x8027ce80 (111); std_sort_vfx_draw_entries 0x812afcc0 (683) | Ported in part: the list build verified; the sort is a hook (not stable: port as libc++ does) | vfx/draw_method.cpp |
| 41 | Vfx particle order | vfx_particle_sort_runs 0x81291800 (373) | Not ported (hook) | vfx/hooks.h (hook) |
| 42 | Vfx eset cull | vfx_gsys_eset_cull 0x82bf1020 (356) | Not ported (hook) | vfx/hooks.h (hook) |
| 43 | Vfx DrawPass 7 -> 6 switch | vfx_gsys_renderer_pass_switch 0x8003bf90 (273) | Not ported (hook) | vfx/hooks.h (hook) |
| 44 | GPU emitters' particle records | vfx_compute_pass 0x80664620 (130), vfx_compute_2x1 0x81260fc0 (215) | Not ported | – |
| 45 | Vfx blend state k (`vfx-blend-flag`) | vfx_gsys_blend_override 0x80038110 (47) | Ported + verified. Which file channel sets the renderer flags 5 / 6: U | vfx/gsys_blend.cpp |
| 46 | Vfx state and config: esets, emitters, renderers, particles, selectors (`vfx-state`, `vfx-time`, `vfx-wind`, `vfx-camera-area`, `vfx-u16`, `vfx-cb3`, `cube-vfx-set`, `cube-vfx-depth`) | Game logic: vfx_manager_init 0x8087c1d0 (204) (selectors), f_832c4c40 (6387) (wind), vfx_particle_renderer_res_init 0x8128e0c0 (1323) (cb3's binding); the cb3 and u16 writers: U | Not ported (game logic: take from captures) | – |
| 47 | c3 m3 / m15 (`engine-c3`) | job_scheduler 0x8007fe60 (3338) B693, job_scheduler_virtual 0x80083960 (1286) | Ported in part: the m3 / m15 writes and the element loop verified; the rest of both schedulers not | view_block.cpp, render/job_scheduler.cpp |
| 48 | c3 m0, m1, m4..m25 (`engine-c3`, `capture-camera`, `cam-range-sign`, `m20-zero`, `m19-default`; compare.md "other views' c3" 0x21a00) | ubo_view_camera_write 0x806dc520 (1532); ubo_model_scene_view_write 0x80364ee0 (661) (m14, m16, m19, m21); ubo_view_m19_write 0x8007b3c0 (84) | Ported in part: of ubo_view_camera_write only the m3 copy (0x806dc9c4..0x806dcac4); the other two not. g_84e9f6c0's and m20's writers: U. `c3-tail-words` +0x940..+0x99c: U | view/view_camera.cpp |
| 49 | wm environment words: `wm-env-words`, `exposure-tint`, `rain-exposure-weather`, `proj-a-weight` | scene_env_wm_apply 0x803da7d0 (5272) | Not ported. W's writers: U | – |
| 50 | c6, the environment item (`engine-c6`, `env-b68-words`, `shadow-env-words`, `rain-fall-intensity`, `fog-water-sets`) | scene_env_procedural_update 0x80494700 (5131) | Ported + verified (phase 0; its callees are rows 8, 31, 32, 51, 52 and hooks) | env/env_update.cpp, env_procedural_*.cpp |
| 51 | The env update's unported callees (`env-hook-words`) | scene_env_procedural_lights 0x80493480 (307), scene_env_height_map_params 0x8048ea60 (562), _b 0x8048f4e0 (216), sky_atmosphere_update 0x80499fc0 (61), f_8048fee0 (818), fluid_update 0x8048b8a0 (1682), f_80492e10 (410), f_80493950 (269), f_80493d90 (161), f_80494020 (134), f_80499dd0 (122), f_80499c70 (88), f_831b0320 (22) | Not ported (hooks) | env_hooks.h (hooks) |
| 52 | Volume fog run-time state and areas (`fog-state`, `fog-history`, `mirror-fog-state`, `mirror-fog-areas`) | volume_fog_update 0x80491580 (889); volume_fog_area_set_fill 0x80df8aa0 (743) | Not ported (volume_fog_update is a hook) | env_hooks.h (hook) |
| 53 | Volume flags env 0x440 / 0x444 (`volume-flags`) | gfx_volume_flags_read 0x80b021e0 (378) | Not ported. The flag map's filler: U | – |
| 54 | Adapted exposure EV' (`ev-adapted`) | exposure_light_readback 0x80357060 (910), scene_env_value_adjusted 0x803d94b0 (103) | Not ported | – |
| 55 | Foliage UboCtx (`foliage-ctx`; compare.md "Foliage UboCtx") | vegetation_ctx_update 0x80587c80 (4790) | Not ported | – |
| 56 | Foliage parameter blocks (`foliage-blocks`, `forest-params`, `moss-user3`) | vegetation_shoot_param_register 0x80cb5d30 (4368), f_80cabe50 (1759), vegetation_tex_record_pack 0x80cae3f0 (871), f_80caf250 (1012), vegetation_tex_param_block_pack 0x80cb3c40 (403); moss user3: U | Not ported | – |
| 57 | Foliage state: mode word, occlusion depth data, fluid velocity texture (engine block 0x21b00) | vegetation_mesh_placement 0x808833e0 (1418) reads them; the depth data is GPU output | Not ported (foliage/types.h names the fields, unverified) | – |
| 58 | Env cube face cameras (`cube-eye`, `cube-near-far`) | env_cube_frame_setup 0x8035d6a0 (673), env_cube_unit_position 0x8034d860 (69) | Not ported. The unit position's and entry +0x184 / +0x188 writers: U | – |
| 59 | Light probes: `lpi-view`, `lpi-inner-mask`, `probe-reference`, `sky-light-w` | cull_gpu_dispatch 0x80364080 (649) binds mgr+0x2a0; f_802a67c0 (320) binds the inner mask; gpu_calc_block_create 0x80c5c5a0 (1082). The writers of mgr+0x2a0, the inner mask pass and P+0xaf0: U | Not ported | – |
| 60 | Bake streaming: `bake-ref-player`, `bake-stream-base`, `bake-load-order`, `bake-material-check`, `bake-record-layout` | bake_scene_stream_update 0x8083fba0 (1771), bake_entry_material_check 0x80431090 (195), storage_block_create 0x80c4e250 (198) | Not ported. The loader's completion order and `[g_84cd9270]`'s writer: U | – |
| 61 | Player and wind words: `env-eb4`, `player-g2ac`, `player-param-word`, `wind-direction` | Game logic: f_832c4c40 (6387), player_param_env_words_set 0x80a634d0 (33), f_803e9130 (525) | Not ported (game logic: take from captures). The copy into c6 is in row 50 | env_procedural_player_wind.cpp (the copy) |
| 62 | Palette and sky defaults, weather, light intensities: `wm-global-defaults`, `worldparam-defaults`, `palette-defaults`, `weather`, `world-param-default`, `light-palette-intensity`, `add-spec-blend` | f_8083b100 (82) (the WorldParam name); the constructors, the weather blend and the +0x178, [scene+0x1530] writers: U | Not ported | – |
| 63 | Post chain registers: `dof-params`, `bloom-near-far`, `tonemap-kp`, `post-sampler`, `occlusion-divide` | pass_dof_stage 0x8027f550 (99), pass_bloom_stage 0x8027e6c0 (93) own them; the register writers: U | Not ported | – |
| 64 | Cellular noise in BC4 (`noise-bc4`) | texdata_noise_cellular_ctor 0x80cff070 (37); the encoder: U | Not ported | – |
| 65 | Pre-actor, presence and precomputed culling: `preactor-slot-state`, `preactor-info-scale`, `preactor-single-instanced`, `presence-gates`, `presence-height`, `real-actor-draw`, `pcc-gate-state`, `pcc-player-base-tests`, `judge-point-look-at` | actor_preactor_render_update 0x83b0a9e0 (1566), actor_slot_preactor_bind 0x83b044d0 (70), actor_display_judge 0x8036e940 (1310), actor_presence_judge 0x800bca80 (192), actor_presence_distance 0x800bcd80 (840), cull_precomputed 0x82bde830 (1629) | Not ported (game logic: the mirror takes the draw set) | – |
| 66 | Missing texture fallback (`missing-texture`) | g3d_res_bind_textures 0x80380230 (399), texres_request_retry_dummy 0x831ded30 (301) | Not ported. The setter of [bindarg+0x1d]: U | – |
| 67 | Game state with no engine function: `euler-order`, `save-flags`, `skeleton-calculator`, `terrain-offset-host` (f_80b0c4e0 (585) builds the load), `mirror-snapshot-point`, `mirror-draw-env`, `local-shadow-program-strides` | Game logic or U | Not ported | – |
| 68 | hr's own order and paths with no known engine rule: `xlu-order`, `half-copy`, `lightmap-slots`, `meshlet-decoded-path` (needs rows 23 and 48) | U | Not ported | – |

// Verified against 0x8009b7b0 .. 0x8009b89c, 0x8009b8a0 .. 0x8009ba58, 0x8009ba60 .. 0x8009bb44, 0x800a87a0 .. 0x800a898c,
//   0x800a8df0 .. 0x800a8e00, 0x800a9510 .. 0x800a952c, 0x800a95d8, 0x800a97c4 .. 0x800a9904, 0x800ab350 .. 0x800ab368,
//   0x800abeac .. 0x800abec8, 0x80021a00 by line on 2026-11-27: 0 deviations fixed (on the literal form,
//   hr/port/material_block.cpp and shape_block.cpp; this file is its readability pass, object code identical:
//   work/handover/tools/port_neutral.py)
//   (hygiene, no behaviour change: ubo_material_copy_write's words * copy products done in uint32 so they wrap as
//   mul w does.) Checked: f_83c62360 / f_83c62370 are libc_memset / libc_memcpy; shape_unit_seed_write ends at
//   0x800a898c (the per-view slot and the non-default count blocks 0x800a893c..0x800a8988 lie past 0x800a893c).
//   f_80021a00 (the tail call at 0x8009b88c) is a bare ret: nothing to port.
// Verified against 0x8009bb80 .. 0x8009bdd8, 0x8009c1e8 .. 0x8009c354, 0x8009c510 .. 0x8009da08 (region A, the index
//   0x8009bd3c .. 0x8009bdd4), 0x8009f9f8 .. 0x8009fdf8, 0x800a1e9c .. 0x800a2008, 0x800a2754 .. 0x800a2768,
//   0x800a2c84 .. 0x800a2c90, 0x800a34cc .. 0x800a34e0, 0x800a37b0 .. 0x800a382c, 0x800a38dc .. 0x800a3950 (E1),
//   0x8009fa10 .. 0x8009fffc, 0x800a2740 .. 0x800a2750, 0x800a2ba4 .. 0x800a2ba8, 0x800a2c3c .. 0x800a2c44,
//   0x800a2cb0 .. 0x800a2d90, 0x800a2f28 .. 0x800a2f2c, 0x800a2f68 .. 0x800a3284 (F), 0x800a0004 .. 0x800a1c60,
//   0x800a1de4 .. 0x800a1e9c, 0x800a2784 .. 0x800a27e8, 0x800a2a88 .. 0x800a2ba4, 0x800a2bac .. 0x800a2c1c,
//   0x800a2c48 .. 0x800a2c84, 0x800a2c94 .. 0x800a2cb0 (E2), 0x800a0880 .. 0x800a177c, 0x800a1a6c .. 0x800a1b88,
//   0x800a1c14 .. 0x800a1c2c, 0x800a34a0 .. 0x800a3508 (the submesh runs), 0x800a7f00 .. 0x800a7ff8,
//   0x800a8000 .. 0x800a8104, 0x800a8120 .. 0x800a83e4, 0x800a8400 .. 0x800a8764, 0x800a8780,
//   0x800acd20 .. 0x800acf98 by line on 2026-11-27 (on the literal form, hr/port/ccs_entry.cpp,
//   ccs_model_views.cpp (the index), ccs_cascades.cpp, ccs_model80.cpp, ccs_shapes.cpp, ccs_submesh_runs.cpp,
//   cull_occluder_rect_points.cpp, cull_submesh_next_visible.cpp, shape_sphere_world_update.cpp and
//   submesh_boxes_world_update.cpp; this file is its readability pass, object code identical:
//   work/handover/tools/port_neutral.py). The view loop's 64 entries are cull/model_views.
//
// Translation unit: 0x8009b7b0..0x800acf98, the third file of the render/ neighbourhood 0x8007fe60..0x800acf98 (one
// engine unit split at its big functions: render/job_scheduler, render/job_record, this file). This file covers
// ubo_material_copy_write, shape_world_write_billboard, shape_world_write_units, the cull_cpu_shapes function
// 0x8009bb80 and its leaves (cull_occluder_rect_points, shape_sphere_merge, cull_submesh_next_visible,
// shape_sphere_world_update), shape_unit_seed_write, gfx_buffer_map, gfx_buffer_flush_cached,
// shape_block_lod_seed_write and submesh_boxes_world_update. Likely original unit (I): the
// engine's CPU-side render preparation of model units (gsys's model scene: the per-frame cull and block updates).
//
// The block writers of this unit bring a model unit's uniform blocks up to date for one copy of the frame ring:
//   ubo_material_copy_write     0x8009b7b0  a material's c5 copy: spread the shared dirty bits, map the copy's
//                                           buffer, write its dirty parameters (block/param_dirty.h), flush
//   shape_world_write_billboard 0x8009b8a0  per view, every per-view shape's c4 world rows: the bone world, or the
//                                           billboard matrix (block/billboard.h), times the bone world for a child
//   shape_world_write_units     0x8009ba60  every other shape's c4 world rows from its bone world
//   shape_unit_seed_write       0x800a87a0  c4 +0x34 (member 2, the seed) in every shape's next copy
//   gfx_buffer_map              0x800a8df0  nvnBufferMap of a buffer record
//   gfx_buffer_flush_cached     0x800a9510  nvnBufferFlushMappedRange when the memory is CPU cached
//   shape_block_lod_seed_write  0x800a9540  here its +0x34 store only (an instance's seed from its placement hash);
//                                           the whole function: block/lod_seed_write.h
//
// Callers: cull_cpu_shapes 0x8009bb80 calls ubo_material_copy_write at 0x800a2728 (the copy from the model's +0x14
// low bits), shape_world_write_billboard at 0x800a1c8c (x0 = unit + 0xd8, view, &view matrix, u57 & 3) and
// shape_world_write_units (via f_8002a5a0 / the unit pass); ubo_material_copy_write also from f_800ac5d0 (every
// copy), f_814ff480, f_835b8550; shape_unit_seed_write from f_80516bf0+0x13c (the RNG g_84c9df08), f_80984c60+0x35c,
// f_82e3dd00+0x6fc / +0x8d8 (the placement hash), f_83b2f800+0x638 / f_83b36330+0x1a88. The objects and their owners
// are in block/types.h.
//
// What each word is, and why hr differs (the comparator report, mirror_draw_48 frame 1500): c5 +0x20..+0x34 (a
// texsrt) is ubo_param_texsrt_mode0 of the stored value, the game's words (hr's srt_matrix takes std::sin / std::cos);
// c5 +0x35c (p_world_wind_affect_ratio) is the bfres value until model_component_calc writes the actor's ratio
// (model/wind_params.h; hr keeps the bfres value, STOPGAP(world-wind-affect-ratio)). c4 +0x34: hrhost/mirror_draw.cpp
// never sets Instance::shape_seed (0); the zoo path has it (hr/map.cpp:715). The billboard path: hr has no per-view
// billboard matrix for per-view shapes (hr uses the bone world).
#pragma once

#include <cstdint>

#include "port/block/types.h"
#include "port/cull/model_views.h"
#include "port/render/cull_cpu_shapes_types.h"

namespace hr::port::render {

using block::Mat44;
using block::Material;
using block::MemberTable;
using block::ShapeInstance;
using block::ShapeModel;
using block::ShapeUnit;

/// The integration: pfn_nvnBufferMap (gfx_buffer_map's call), the CPU address of the buffer's memory
uint8_t* nvn_buffer_map(uint64_t nvn_buffer);

/// The integration: pfn_nvnBufferFlushMappedRange (gfx_buffer_flush_cached's call)
void nvn_buffer_flush_mapped_range(uint64_t nvn_buffer, uint64_t offset, uint64_t size);

/// The integration: shape_weights_write 0x814e7dc0 (item, copy): the key shape blend into the item's per-copy vertex
/// buffers (not c4). Ported as block::shape_weights_write (block/shape_weights.h, its ShapeWeightsItem read from the
/// same item)
void shape_weights_write(block::ShapeItem* item, uint32_t copy);

/// ubo_material_copy_write 0x8009b7b0: copy `copy` of the material's c5 brought up to date
void ubo_material_copy_write(Material& mat, uint32_t copy);

/// shape_world_write_billboard 0x8009b8a0 (model, view, V, copy)
void shape_world_write_billboard(ShapeModel& model, uint32_t view, const Mat44& v, uint32_t copy);

/// shape_world_write_units 0x8009ba60 (model, copy)
void shape_world_write_units(ShapeModel& model, uint32_t copy);

/// shape_unit_seed_write 0x800a87a0 (s0 the seed, unit)
void shape_unit_seed_write(float s0, ShapeUnit& unit, const MemberTable& tab);

/// shape_block_lod_seed_write 0x800a9540, the +0x34 store for one instance: (float)hash * 2^-32 into member 2 of the
/// instance's next ring copy
void shape_instance_seed_store(ShapeInstance& inst, const MemberTable& tab);

// =====================================================================================================================
// cull_cpu_shapes 0x8009bb80 and its leaves (the types: render/cull_cpu_shapes_types.h)
// =====================================================================================================================
//
// cull_cpu_shapes (0x8009bb80, 9236 instructions with its out-of-line blocks) culls one model for a set of views and
// puts its shapes into the views' draw lists. Callers: the cull job's model walk (not traced here). Arguments: x0 the
// model, w1 the cull flags, x2 the views (0x830 bytes each), w3 the view count, x4 the calc context, w5 the arena
// slot. The port splits it by region, in the order the code runs:
//   A   cull_cpu_shapes_prepare       0x8009bb80..0x8009bd3c (+ out-of-line blocks): the event, the pass bits, the
//                                     animation step, the shape spheres, the instance set, the view records
//       cull_cpu_shapes_views_index   0x8009bd3c..0x8009bdd4: the view loop's table entry (cull/model_views.h runs it)
//   E1  cull_cpu_shapes_cube_faces    0x8009f9f8..0x8009fdf8 (+ blocks): the env cube faces' cull
//   F   cull_cpu_shapes_model_lists   0x8009fa10..0x8009fff8 (+ blocks): the model manager's shadow lists
//   E2  cull_cpu_shapes_shape_lists   0x800a0004..0x800a1c60 (+ blocks): the per-view shape queues and their copy
//       into the views' lists, with the submesh runs (cull_cpu_shapes_submesh_runs, 0x800a0880..)
//   G   cull_cpu_shapes_blocks        0x800a1c60..0x800a1de0 (+ blocks), 0x8009fa30: the unit blocks
// The dispatch 0x8009bdd8..0x8009c128 is cull::cull_model_views_call(index, model, x28 views, [sp+0x158] count,
// sp+0x188 records, [sp+0x148] calc, w27 mask, F, [sp+0x104] arena) with the index of cull_cpu_shapes_views_index; its
// result goes to w27 and region E1 stores it (0x8009f9fc). When the table entry is cull_model_views_19 / _27 / _51 the
// engine runs an inlined copy instead (C, by reachability): 19 from 0x8009be88 (its view loop 0x8009dadc..), 27 from
// 0x8009bfb8 (its loop 0x800a3d54..), 51 from 0x8009be0c (via 0x8009c130); each first builds the visible view list at
// sp+0x8c0. The three copies are disjoint (2147 / 2335 / 2136 instructions up to 0x8009f9f8) but for 0x8009c1e0..
// 0x8009c1e4 and the tail 0x8009f9dc..0x8009f9f4, which stores the records' terminator (the table entries store their
// own; the call path 0x8009c124 skips the tail). That the copies equal the table entries is I: not read line by line;
// a differential emulation (dispatch 0x8009bd3c to 0x8009f9f8, inline against the table entry forced at 0x8009bddc, on
// lazily generated memory, every non-stack write, the records and the call log compared; work/re-scratch/p2/gm/g/
// inl.py) gave 0 differences in 181 runs, covering about 70% of the entries' instructions but 18% of the copies'.

// ---- the integration: engine functions region A calls (not ported) --------------------------------------------------

/// The event sink's vfunc +0x10 at fn (model+0x90 as this); returns w0 (bit 0: has listeners)
uint32_t event_sink_has_listeners(uint64_t fn, Model* owner);
/// The event sink's vfunc +0x00 at fn (model+0x90 as this, x1 = rec)
void event_sink_invoke(uint64_t fn, Model* owner, const EventRecord* rec);
/// The inline sink's virtual member function: [[obj] + off] (guest memory, 0x8009d820)
uint64_t member_function_virtual_target(uint64_t obj, uint64_t off);
/// The inline sink's member function fn(obj, rec) (0x8009d830)
void member_function_call(uint64_t fn, uint64_t obj, const EventRecord* rec);
/// f_800ac0c0 (145 instructions; the member function the inline sink calls directly when it is g_84cd98e0) (obj, rec)
void event_listener_default(uint64_t obj, const EventRecord* rec);
/// model_shape_pass_bits_build 0x8051f560 (908 instructions): (R, model), R's per-entry pass bits
void model_shape_pass_bits_build(ShapePassBits* r, Model* model);
/// vfunc +0x2a0 when not g_84ca3148: (model, ctx, F, view mask, views, view count)
void model_anim_step_call(uint64_t fn, Model* model, CullContext* ctx, uint32_t flags, uint32_t view_mask,
                          const FirstView* views, uint32_t count);
/// The animation parameter's function: s0 = fn(s0, s1, s2, x0 = arg)
float anim_param_function_call(uint64_t fn, float s0, float s1, float s2, uint64_t arg);
/// An animation item's vfunc +0x18 (item)
void anim_item_owner_step(uint64_t fn, AnimItem* item);
/// An animation item's vfunc +0x38 (item, x1 = model + 0xd8)
void anim_item_apply(uint64_t fn, AnimItem* item, Model* model);
/// vfunc +0x2e8 when not g_84ca3158: (model)
void model_shape_spheres_update_call(uint64_t fn, Model* model);
/// vfunc +0x1f0 when not g_84ca3100: (model, w1 = the shape list entry) -> the shape def
const ShapeDef* model_shape_def_get_call(uint64_t fn, Model* model, uint32_t entry);
/// The instance set model's vfunc +0x68: (M, x1 = the rows, x2 = out (the scale x, y, z), w3 = 0)
void model_instance_set_scale_call(uint64_t fn, Model* m, float* rows, float out[3], uint32_t w3);
/// The instance set model's vfunc +0x00 when not g_84ca3010: (M, x1 = &g_84ca3050) -> the cast (null: none)
const Model* model_cast_call(uint64_t fn, Model* m, uint64_t type_addr);
/// std_cxa_guard_acquire 0x83c61ca0 / its release 0x83c61cb0 on the guard g_84ca3058
int32_t cxa_guard_acquire(uint8_t* guard);
void cxa_guard_release(uint8_t* guard);
/// model_world_matrix_set_full 0x80828170 (1274 instructions): (I, x1 = M's sphere, x2 = the set's rows, w3 the mode,
/// s0 = the sphere's radius); writes I's world matrix and its world sphere (docs/graphics/shadows.md "Recipe:
/// instanced models")
void model_world_matrix_set_full(SetInstance* inst, const float* m_sphere, float* rows, uint32_t w3, float s0);
/// The instance buffer's vfunc +0x28 (B) -> the alignment (w0)
uint32_t instance_buffer_alignment(uint64_t fn, InstanceBuffer* b);
/// f_80a3dfc0 (164 instructions): (view, 0, g_84c9dee0), I: writes member 0 of the current slot
void instance_member0_write(InstanceBufferView* view, uint32_t w1, uint64_t x2);
/// f_835b2450 (147 instructions): (view, member, x2, slot), I: writes the member of the slot and its dirty bits
void instance_member_write(InstanceBufferView* view, uint32_t member, uint64_t x2, uint32_t slot);
/// [g_84cad820] (pool) -> flags (I: nvnMemoryPoolGetFlags; NvnPoolFlag)
uint32_t nvn_memory_pool_get_flags(uint64_t fn, uint64_t pool);
/// [g_84cadbd0] (pool, offset, size) (I: nvnMemoryPoolFlushMappedRange)
void nvn_memory_pool_flush_mapped_range(uint64_t fn, uint64_t pool, uint64_t offset, uint64_t size);

// ---- region A -------------------------------------------------------------------------------------------------------

/// The stack view records' init, 0x8009bc84..0x8009bd38: in each of the 11 records, each of its 3 sub-records (0x38
/// bytes, cull::ViewCullRecord) gets +0x00..+0x23 zero but flags (+0x1b) = 4, +0x24 = 0, fade (+0x28) = 1, +0x2c = 0,
/// +0x30 = 0 (+0x2d..+0x2f and +0x34..+0x37 not written).
void cull_cpu_shapes_view_records_init(uint8_t (&rec)[11][0xa8]);

/// cull_cpu_shapes region A: everything the function does before the dispatch. Returns the dispatch index (0..63;
/// the view loop's entry is [0x84c30038 + 16 · index]).
///
/// The model's event goes to its event sink; the pass bits are rebuilt when asked (and every view cache marked for
/// a rebuild); the cycle counter steps; the animation step runs (inlined when it is the default); the shape spheres
/// are brought up to date when dirty and the model sphere is its own; the instance set is updated; the model's view
/// flags are cleared; the view records are initialised; the dispatch flags are stored and the index returned.
/// Where hr/ differs: hr/model.cpp takes every shape of the model in index order for the model sphere (here the shape
/// list and the linked shapes, with the placement offset); the instance spheres come from model_world_matrix_set_full
/// only when an instance or the set is marked (else the earlier frame's); the set's AABB and sphere have no hr/
/// counterpart.
uint32_t cull_cpu_shapes_prepare(Model& model, uint32_t flags, const FirstView* views, uint32_t view_count,
                                 CullContext& ctx, uint32_t arena_slot, EntryGlobals& g, EntryFrame& fr);

/// The view loop's index (0x8009bd3c..0x8009bdd4) from the flags F (the cull flags & the model's), the model and the
/// first view: bit 5 kViewTestsNoCascade with no instance set, bit 4 the view tests, bit 3 the view tests with the
/// model's cascade bit and the first view's cascade index bit, bits 2..0 the near flag, the query alloc and the query
/// rotate bits. The entry is [0x84c30038 + 16 · index].
uint32_t cull_cpu_shapes_views_index(uint32_t F, const cull::ViewsModel& model, const cull::CullView* views);

// ---- region E1 --------------------------------------------------------------------------------------------------

/// cull_cpu_shapes region E1, the env cube faces: the model's cull against the env cube capture's face cameras.
///
/// Runs when the model's params ask for it (flags bit 5) and the capture runs; the model's vfunc +0x258 is called
/// unless it is model_cube_cull, which is inlined (devirtualized: the query gate, the shape getter). With view_tests
/// (region A's flags & CullFlag::kViewTests) clear every face passes; else the model sphere or the instance set's box
/// is tested per face, after the query object's adjust when the gate and the model's query flag allow it. Each shape
/// whose material casts into the cube gets a record (cull_cube_record_add) and the model its list bits.
/// views_result: w27, the views' result (written to the model first).
CubeFacesResult cull_cpu_shapes_cube_faces(cull::CubeModel& model, uint32_t views_result,
                                           const CubeCaptureContext& ctx, uint32_t view_tests,
                                           const cull::CubeGlobals& g);

// ---- the integration: engine functions regions E2 and the submesh runs call (not ported) ---------------------------

/// The model's vfunc +0x1f0 at fn when not g_84ca3100 (model_shape_item_get 0x80517340): (model, w1 = the index)
ShapeListItem* model_shape_item_get_call(uint64_t fn, const ShapeListModel& model, uint16_t idx);
/// The item's vfunc +0x30 when not g_84cb5d60: (SI, LOD) -> the part count
int32_t item_part_count(const ShapeListItem& si, int32_t lod);
/// The item's vfunc +0x38 (always called; shape_item_part_box_get 0x83607670 in the image): (SI, w1, part, x3 = the box
/// (min x, y, z, max x, y, z)) -> w0: [entry+0x40] != 0. It overwrites the box with part p's box from [entry+0x40]
/// (entry = [[SI+8]+0x100] + 0x70·h[SI+0x18]; the 0x20-byte box at index p, plus the parts of the LODs before w1 when
/// w1 >= 1), each axis sorted into min / max; it does not accumulate a union. A null [entry+0x40] leaves the box as it
/// was (C, 0x83607670..0x836076fc)
void item_part_box(const ShapeListItem& si, uint32_t a1, int32_t part, float box[6]);
/// The item's vfunc +0x40 when not g_84cb5d80: (SI, x1 = the sphere out)
void item_sphere_get(const ShapeListItem& si, float sph[4]);
/// The item's vfunc +0x50 when not g_84cb5d90: (SI, x1 = &locals) -> w0 bit 0: drawn
uint32_t item_lod_test(const ShapeListItem& si, ShapeViewLocals& locals);
/// The item's vfunc +0x60 when not shape_item_pass_word: (SI, k) -> the pass word
uint32_t item_pass_word_call(const ShapeListItem& si, int32_t k);
// cascade_sphere_bits and call_cascade_sphere_function: in cull/cascade_box.h (a light unit for hr's link)
/// cull_geometry_slot_alloc 0x8361fde0: (the slot context, SI+0x80's object, view, LOD, 1, w5 = drawn)
void cull_geometry_slot_alloc(const void* slot, const void* obj, uint32_t view, int32_t lod, uint32_t one, uint32_t b44);
// index_buffer_address: in render/submesh_types.h (the draw side calls it too)
/// draw_elements_instanced 0x8008f840 (cmd = 8, primitive, index format, the index address, count, base vertex,
/// instances, base instance); the same declaration as render/job_record.h's, which defines it
void draw_elements_instanced(uint64_t cmd, uint32_t prim, uint32_t fmt, const uint64_t address[2], int32_t count,
                             int32_t base_vertex, int32_t instances, int32_t base_instance);

// ---- region F ---------------------------------------------------------------------------------------------------

/// [[model+0x80]]+0x10 when not model_mgr_shadow_lists_submit 0x8051a9a0: (obj, model) -> w0 (region F's result)
uint32_t model_mgr_shadow_lists_submit_call(const model::ModelUnk80& obj, const model::ShadowModel& model);
/// model_scene_b90_update 0x8051b050: (the scene's +0xb90 object, model); writes ModelShadowParams::sign_value
void model_scene_b90_update(void* o, const model::ShadowModel& model);
/// cull_occluder_aabb_test 0x8051b130: (the shadow's occluder, the box min x, y, z, max x, y, z) -> w0 bit 0: visible
uint32_t cull_occluder_aabb_test(const cull::Occluder& o, float minx, float miny, float minz, float maxx, float maxy,
                                 float maxz);

/// cull_cpu_shapes region F, the model manager's shadow lists (model_mgr_shadow_lists_submit 0x8051a9a0 inlined):
/// returns w23, or-ed into the result after the region.
///
/// Nothing for a model whose materials have no pass flags or that has no shadow-lists object; the object's vfunc
/// +0x10 is called unless it is the default. Else: model_scene_b90_update runs for kSceneB90Update; when the model's
/// local depth shadow (the first or, with kSecondShadow, the second) is enabled, the local light's list and the
/// casters' list (model_lds_casters_add_a / _b by the shadow's mode bytes) take the model's caster shapes; then the
/// scene's [+0xc18] list every shape (kSceneC18ListBit) and its [+0xb08] list the kMaterialSceneListBit shapes.
uint32_t cull_cpu_shapes_model_lists(const model::ShadowModel& model, const model::ShadowListsEnv& env);

// ---- region E2 --------------------------------------------------------------------------------------------------

/// cull_cpu_shapes region E2: the model's shapes into its views' lists.
///
/// For each view record (vrs, ended by a null view) the view's record cache is rebuilt when its flag asks, the view
/// record's rebuild bits are set, or the record masks or bytes differ from those it was built for. Per shape whose
/// material is in the view: the cascade record (the cascade test, shape_cascade_bits), the LOD test (the default inlined:
/// the sphere against the camera's near distance and side planes, then the submesh runs), the camera record, the
/// second camera record and the third record, each into its queue. Then the queues are appended to the view's lists;
/// last the model's push object (or its instances') goes to the context's push list. a5: passed to the cascade tests
/// (meaning unknown).
void cull_cpu_shapes_shape_lists(ShapeListModel& model, const ShapeViewRecord* vrs, const ShapeListContext& ctx,
                                 const ShapeListGlobals& g, uint32_t a5);

/// The occluder test of a submesh's world box (inlined at 0x800a0980.. and 0x800a0a7c..): the box's view depth and
/// extent give its nearest depth; nearer than the occluder's skip depth is visible. Else its cell rectangle (the 8
/// corners through cull_occluder_rect_points when the occluder asks, else the inline perspective rectangle) against
/// the pyramid and depth cells; true (occluded) when that gives 1. render/job_record.cpp has its own copy
/// (submesh_box_occluded), as the engine has.
bool shape_submesh_occluded(const SubmeshOccluder& o, const cull::CullBox& b);

/// The item's submesh runs for the view at LOD lod (0x800a0880..): with ShapeItemFlag::kOccluderTest and an occluder,
/// each submesh box through the cull volume and the occluder (a submesh with index count bit 31 skips the occluder);
/// else cull_submesh_next_visible. The runs go into lr's list (ended by {0, 0, 0}) or, with no list, are drawn
/// directly. Returns whether the list's first run is non-empty (false for no list: the engine faults there).
bool cull_cpu_shapes_submesh_runs(ItemSubmeshRuns& lr, const ShapeCullEntry& entry, int32_t lod, uint32_t draw_flags,
                                  const SubmeshOccluder* o, const cull::CullVolume& cv);


// ---- region G -------------------------------------------------------------------------------------------------------
//
// cull_cpu_shapes region G, 0x800a1c60..0x800a1de0 with its out-of-line blocks (0x800a200c..0x800a2a84,
// 0x800a2c1c..0x800a2c38, 0x800a2d94..0x800a2f64, 0x800a3150..0x800a3480, 0x800a36f0..0x800a370c,
// 0x800a3830..0x800a38d8, 0x800a3954, 0x800a3aac..0x800a3c68) and the end 0x8009fa30: the model's unit blocks for the
// frame, reached when the earlier regions' result has bit 0. The model's vfunc +0x2a8 is inlined when it is the
// default g_84ca3150: the per-view billboard worlds (with no instance set and a billboard model), the view LOD mask
// word +0x2f8, the unit update (vfunc +0x320, inlined when g_84ca3160: the placement members 5 / 7 / 8 into every slot
// of the current copy, then the skeleton palette and the unit worlds), the shapes' instance lists and the refresh of
// the current ring copy's stale c4 members from the other copies, and the materials' c5 copies. Then the model event.
// Verified against 0x800a1c60..0x800a1de0, 0x800a200c..0x800a2a84, 0x800a2c1c..0x800a2c38, 0x800a2d94..0x800a2f64,
// 0x800a3150..0x800a3480, 0x800a36f0..0x800a370c, 0x800a3830..0x800a38d8, 0x800a3954, 0x800a3aac..0x800a3c68 and
// 0x8009fa30 by line on 2026-11-27: 1 deviation fixed (the billboard matrix is built at sp+0x8c0, the event record's
// place: the record's unwritten words +0x04 / +0x24 keep its c[0][1] / c[2][1]; the port left them). Differential
// test: tests/cull_shapes_blocks (its masking of those two words removed).

/// The model's vtable slots region G reads (guest code addresses)
struct BlocksVtable {
    uint64_t material_count = 0;   // +0x0c8
    uint64_t shape_count = 0;      // +0x1e8
    uint64_t blocks_update = 0;    // +0x2a8
    uint64_t pre_update = 0;       // +0x2b0
    uint64_t unit_update = 0;      // +0x320
};

/// Bits of BlocksModel::state (h[model+0x12])
namespace BlocksState {
constexpr int kEventBit = 5;          // report a kind-5 event at the end
constexpr int kPreUpdateBit = 6;      // call vfunc +0x2b0 first (cleared after)
constexpr uint16_t kEndClear = 0xff7f;   // bit 7 cleared at the end (0x8009fa30)
}  // namespace BlocksState

/// Bits of BlocksModel::placement_flags (h[model+0x2fc])
namespace BlocksPlacement {
constexpr int kOffsetBit = 9;         // member 5 (ShapeMember::kOffset) from BlocksModel::offset
constexpr int kTranslationBit = 11;   // member 7 (ShapeMember::kTranslation) from BlocksModel::translation
constexpr int kLodMaskBit = 12;       // member 8 from BlocksModel::lod_mask
constexpr uint16_t kAny = 0x1a00;
constexpr uint16_t kClear = 0xe5ff;
}  // namespace BlocksPlacement

/// One shape's ring record ([model+0x160] + 0x10 s; engine)
struct BlocksShapeRecord {
    uint64_t dirty = 0;     // +0x00: member_dirty_bit(member, copy): stale in that copy
    uint8_t pending = 0;    // +0x08: one bit per copy: its instance list needs a build
};

/// The model as region G reads it (the model is also Model; port / game logic)
struct BlocksModel {
    const BlocksVtable* vtable = nullptr;          // +0x000
    uint32_t view_result = 0;                      // +0x00c: the view loop's result (a bit per view index)
    uint16_t state = 0;                            // +0x012: see BlocksState
    uint16_t ring = 0;                             // +0x014: see block::RingState (bits 4..6 the copies to write)
    uint32_t frame = 0;                            // +0x018: the context's frame word
    uint8_t camera_index = 0;                      // [+0x038]+0x22: the views' camera record (cull::ModelCullParams)
    const uint8_t* lod_blocks = nullptr;           // +0x040: 0x100 bytes per view index; the LOD byte at +0x64
    const void* instance_set = nullptr;            // +0x048 (only tested for null)
    void* shape_model = nullptr;                   // +0x0d8 (block::ShapeModel for the hooks)
    uint8_t billboard = 0;                         // +0x0f1 (ShapeModel +0x19): block::kBillboardModel
    uint16_t shape_count = 0;                      // +0x0f4 (vfunc +0x1e8's default)
    uint16_t material_count = 0;                   // +0x0f6 (vfunc +0xc8's default)
    block::ShapeItem* items = nullptr;             // +0x100: 0x70 each in the engine
    uint8_t* materials = nullptr;                  // +0x108: 0x80 bytes each (when material_ptrs is null)
    void* const* material_ptrs = nullptr;          // +0x110
    void* const* shapes = nullptr;                 // +0x158: the shapes' instance lists (null: none)
    BlocksShapeRecord* records = nullptr;          // +0x160
    uint32_t offset[3] = {};                       // +0x2d0..+0x2d8 (copied as words)
    uint32_t translation[3] = {};                  // +0x2ec..+0x2f4
    uint32_t lod_mask = 0;                         // +0x2f8: per view index (& 7) a nibble, the half by the frame
    uint16_t placement_flags = 0;                  // +0x2fc: see BlocksPlacement
    uint64_t event_has_listeners = 0;              // [[+0x90]+0x10]
    uint64_t event_invoke = 0;                     // [[+0x90]+0x00]
};

/// The system values region G reads
struct BlocksGlobals {
    uint64_t default_blocks_update = 0;    // g_84ca3150
    uint64_t default_unit_update = 0;      // g_84ca3160
    uint64_t default_shape_count = 0;      // g_84ca30f8
    uint64_t default_material_count = 0;   // g_84ca30c8
    uint32_t frame_half = 0;               // [[g_84ca6db8]+0xc]: bit 0 picks the lod_mask half
    MemberTable members;                   // [[g_84cb5a08]+0xa0]
};

/// The integration: the model's vfuncs and the callees region G calls (not ported here: the adapter binds the ports
/// shape_world_write_billboard / shape_world_write_units / ubo_material_copy_write / skeleton_palette_block_write)
///
/// The ModelUnit vtables (static scan of the image for vtables holding the ModelUnit defaults, 2026-11-27): 0x84c28cc8
/// (model_unit_construct 0x811c9fe0), 0x84b41960 (made in f_80df0000 at 0x80df01b4) and 0x84c772e0 (f_809dc6a0 at
/// 0x809dc9b0). All three hold the defaults at +0xc8 (0x80519830), +0x1e8 (0x80517330), +0x2a8 (0x835b8550) and +0x320
/// (0x835b9b00): blocks_update_call, blocks_count_call and blocks_unit_update_call are not reached by them (I: no
/// other vtable with a ModelUnit default at these slots was found; a class overriding every one would be missed).
/// +0x2b0 is model_unit_pre_update 0x835b8540 in all three: when b[model+0x300] bit 0, a tail call of
/// model_unit_material_textures_update 0x80519dc0 (model, ctx) (239 instructions with f_8051a180 and f_8359f710:
/// the materials' scene textures [ME+0x68]+0x18 / +0x20, the shapes' instance list rebuild bits, b[list+0x5a]; not
/// ported).
void blocks_pre_update_call(uint64_t fn, BlocksModel& m, void* ctx);                          // vfunc +0x2b0 (m, ctx)
void blocks_update_call(uint64_t fn, BlocksModel& m, void* ctx, const cull::CullView* views, int32_t count);
int32_t blocks_count_call(uint64_t fn, BlocksModel& m);                                       // vfuncs +0x1e8 / +0xc8
void blocks_unit_update_call(uint64_t fn, BlocksModel& m);                                    // vfunc +0x320
/// shape_world_write_billboard 0x8009b8a0 (model + 0xd8, view, &V, copy)
void blocks_world_write_billboard(void* shape_model, uint32_t view, const Mat44& v, uint32_t copy);
/// f_8002a5a0 0x8002a5a0 (shape_model_skeleton_palette_write: model + 0xd8, copy)
void blocks_skeleton_palette_write(void* shape_model, uint32_t copy);
/// shape_world_write_units 0x8009ba60 (model + 0xd8, copy)
void blocks_world_write_units(void* shape_model, uint32_t copy);
/// shape_list_build_instance 0x806002e0 (shape, copy)
void blocks_shape_list_build(void* shape, uint32_t copy);
/// ubo_material_copy_write 0x8009b7b0 (material, copy)
void blocks_material_copy_write(void* material, uint32_t copy);
/// The event sink's vfunc +0x10 (model + 0x90) -> w0, and its vfunc +0 (model + 0x90, the record)
uint32_t blocks_event_has_listeners(uint64_t fn, BlocksModel& m);
void blocks_event_invoke(uint64_t fn, BlocksModel& m, const EventRecord* rec);

/// cull_cpu_shapes region G (see above). ctx: x25 (passed to the vfuncs; frame_word = w[ctx+0x3bf8]); views / count:
/// x2 / w3 of the function. rec: the frame's record at sp+0x8c0 (the event record; unk_24 the frame's).
void cull_cpu_shapes_blocks(BlocksModel& m, void* ctx, uint32_t frame_word, const cull::CullView* views, int32_t count,
                            const BlocksGlobals& g, EventRecord& rec);

// ---- the leaves -----------------------------------------------------------------------------------------------------

/// cull_occluder_rect_points 0x800a7f00 (61 instructions, a leaf): the occluder's cell rectangle of n view-space
/// points. Each point is projected by 1 / max(depth_floor, -z) (fcsel gt), the extremes through the projection scale
/// and offset (fmadd) to cells (fcvtzs), y flipped against the grid height and the rectangle clamped to the grid.
void cull_occluder_rect_points(const cull::Occluder& o, cull::OccluderRect& rect, const float (*points)[3], int32_t n);

/// shape_sphere_merge 0x800a8000 (65 instructions): the smallest sphere around a and b into out (out may be a). A gap
/// below 1e-4 or one sphere inside the other keeps the larger; a NaN distance takes the merge path.
void shape_sphere_merge(ShapeSphere& out, const ShapeSphere& a, const ShapeSphere& b);

/// cull_submesh_next_visible 0x800a8120 (179 instructions, a leaf but for the volume tests): the next run of
/// submeshes of LOD lod whose world boxes pass the cull volume, from the cursor's next. Returns false when there is
/// none (the cursor then past the end); else the cursor's start and count are the run and next the submesh after it.
bool cull_submesh_next_visible(const ShapeCullEntry& entry, SubmeshCursor& c, const cull::CullVolume& v, int32_t lod);

/// shape_sphere_world_update 0x800a8400 (217 instructions): entry.world_sphere from the local spheres through the
/// matrix buffer. A rigid shape takes local sphere 0 through its matrix (the radius scaled by the longest column);
/// a skinned one merges every local sphere through its own matrix (the merge inlined).
/// Where hr/ differs: hr/model.cpp's sphere_through takes the 3x4 matrix with an implied w row (here the 4x4 as
/// stored) and sphere_union keeps the larger sphere on a NaN distance (here the merge path).
void shape_sphere_world_update(const ShapeWorldEntry& entry, const MatrixBuffer& mb);

/// shape_item_pass_word 0x800a8780 (the item's default vfunc +0x60; 8 instructions): the item's pass word k from its
/// slots (stride 0x40 in the engine), or the vfunc when the item's is not the default.
uint32_t shape_item_pass_word(const ShapeListItem& si, int32_t k, const ShapeListGlobals& g);

/// submesh_boxes_world_update 0x800acd20 (158 instructions): LOD lod's submesh boxes in world space, for a rigid
/// shape with world boxes. Box j of the LOD is the source box (index offset + lod + j: the LOD number is added,
/// 0x800ace1c) through the rigid matrix: centre c' = fma(col2, z, fma(col1, y, col0 · x)) + col3, extent
/// e' = |col2| · ez + (|col0| · ex + |col1| · ey), stored as (c' - e', c' + e').
void submesh_boxes_world_update(const ShapeWorldEntry& entry, const MatrixBuffer& mb, int32_t lod);

}  // namespace hr::port::render

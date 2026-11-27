// Verified against render_job_record 0x80085bac .. 0x80085d68, 0x80086c58, 0x80086fe8, 0x80086f68 .. 0x80086fb8,
//   0x800865a8 .. 0x800865b4, 0x800865e8, 0x80087000, 0x800873cc .. 0x800873e0, 0x80086634 .. 0x80086690 (the job mask),
//   0x80087460 .. 0x80087704, 0x80087cb4 .. 0x80087dc0 (exit only), 0x800882b0 .. 0x80088308, 0x800884a4 .. 0x800884ac,
//   0x80088568 .. 0x8008858c (the record loop), 0x80087590 .. 0x80087624, 0x80087708 .. 0x8008773c, 0x80087dc4 ..
//   0x80087e10, 0x80088458 .. 0x8008845c, 0x80088534 .. 0x80088564, 0x800885e8 .. 0x8008860c (the path choice),
//   0x800875c0 .. 0x80087624, 0x80088468 .. 0x800884a0, 0x80088590 .. 0x800885e4, 0x80088a08 .. 0x80088a34, 0x80089458 ..
//   0x80089480 (the whole mesh), 0x80087740 .. 0x8008780c, 0x80088610 .. 0x800886c4 (the view list), 0x80087e14 ..
//   0x80088298, 0x8008831c .. 0x80088368, 0x80088a38 .. 0x800893dc, 0x80089484 .. 0x800894e4 (the occluder path),
//   0x80088374 .. 0x80088454 (the run loop); draw_elements_instanced 0x8008f840 .. 0x8008f8dc; draw_material_bind
//   0x8008fc00 .. 0x8008fc60, 0x80090478 .. 0x80090480, 0x80093cbc .. 0x80093cc8, 0x8008fd50 .. 0x8008fd94 by line on
//   2026-11-27: 1 deviation fixed (draw_material_bind's e == -1 takes the entry [g_84cb5d10], zeroed: the same no
//   draw, I) (on the literal form, hr/port/rjr_job_mask, rjr_record_loop, rjr_draw_path, rjr_whole_mesh, rjr_list_draw,
//   rjr_occluder_runs, rjr_run_loop, rjr_submesh_draw, rjr_program .{h,cpp}; this file is its readability pass, object
//   code identical: work/handover/tools/port_neutral.py)
//   Checked (draw path): the draw flags are stored once ([sp+0xa4], 0x80085d48) and every later read reloads them;
//   they are in {0, 0x80, 0x82, 0xc1, 0xc3} | {0, 8}: never PathFlag::kStoredList, so the stored-list path and the
//   nothing-drawn exit are unreachable (I). ShapeItem::path_flags bits 3, 4 can be set (draw_binding_entries_init
//   0x80521e0c). The occluder path's two inline box tests were checked instruction by instruction against cull_cpu_shapes'
//   (hr/port/ccs_submesh_runs.cpp): the same fma / fmsub operands, the fcsel lt absolute value, the b.mi / b.pl NaN
//   sides, fminp / fmaxp, fmla, the 8 corners in the same order. Note only (NaN payloads): row 2's y product is
//   R21·t16 here (t16·R[2][1] in the C++).
//
// Translation unit: render/ is one engine neighbourhood, 0x8007fe60..0x800acf98 (render/job_scheduler,
// render/job_record, render/cull_cpu_shapes: the functions in it lie 0-8 apart, the gaps are the huge functions). This
// file covers 0x80084de0..0x8009b7b0: render_job_record 0x80084de0, draw_elements_instanced 0x8008f840 and
// draw_material_bind 0x8008fc00. Likely original unit (I): the render job recorder of the engine's graphics system
// (gpu/legacy/vk/eng_job.h names the same jobs).
//
// render_job_record records one render job: for its chunk of the sorted draw queue it binds each record's state group
// and class, the model's per-view uniform block, the material (draw_material_bind) and draws the shape item by one of
// four paths (the whole mesh, the per-view submesh list, the occluder-tested submeshes, the visible runs). The port
// covers the draw path after the job's context setup (0x80085560..0x80085b8c: render/job_context.h; DrawContext is its result).
// docs/graphics/injection.md "Step 1".."Step 4" is the prose.
#pragma once

#include <cstdint>

#include "port/draw/nvn_types.h"
#include "port/render/job_record_types.h"

namespace hr::port::render {

// ---- hooks: engine functions the integration defines ------------------------------------------------------------

/// [[g_84cadae0]](cmd, f) (0x80085be8): sets a state value of the job (RenderPass::state_a; meaning unknown)
void command_set_pass_state_a(uint64_t cmd, float f);
/// [[g_84cae818]](cmd, f) (0x80085c00): sets a state value of the job (RenderPass::state_b; meaning unknown)
void command_set_pass_state_b(uint64_t cmd, float f);
/// The pass key's object's function +0x10 (0x800873d4) when it is neither MaskFunctions entry: (K+0x50)
uint64_t pass_key_mask_function(const PassKey* key);
/// The job loops other than mask kInlineLoop: the clones 0 (0x800865a8), 0x80 (0x80085d6c), g_84c29878[mask]
/// (records, count, ctx, PassKey::item_mask, PassKey::unk_0c, draw flags)
void record_loop_specialised(uint32_t mask, const QueueRecord* const* records, int32_t count, DrawContext* ctx,
                             uint32_t item_mask, uint32_t unk_0c, uint32_t draw_flags);
/// 0x80087cb4..0x80087dc0: binds the state group's state (group = RecordState bit 4); stores ctx+0x5b = group and
/// writes ctx+0x58, +0x5a, +0x60, +0x5c (which bits: unknown), ctx+0x135 (sp+0x25d)
void bind_state_group(DrawContext& ctx, const QueueRecord& record, uint32_t group);
/// 0x80087810..0x80087cb0: binds the state class's state (its low byte compared); stores ctx+0x5a
void bind_state_class(DrawContext& ctx, const QueueRecord& record, uint32_t state_class);
/// [[M]+0x1e8](M) (0x80088300) when not the default: the model's block count per view
uint32_t model_blocks_per_view(const DrawModel* model);
/// [[g_84cadad0]](cmd, 1) (0x80087524), or the inline word 0x80010e2a - 0x8de (0x800884b0) when w[[g_84ca2dd8]] != 0
/// and room; cmd+0x10 = 1 stored first. [[g_84cadad0]] is nvnCommandBufferResetCounter, counter 1 (the samples
/// passed report): the occlusion query's start (C, its GOT slot)
void command_reset_counter(uint64_t cmd);
/// [[SI]+0x58](SI, ctx, L, draw flags) (0x800876f8) when not the default: the item draws itself
void item_draw_self(const ShapeItem* item, DrawContext* ctx, uint32_t lod, uint32_t draw_flags);
/// [[g_84cae798]](cmd, mode) (0x800882cc): sets the geometry mode
void command_set_geometry_mode(uint64_t cmd, uint8_t mode);
/// draw_material_bind 0x8008fc00 (ctx, SI, 0): bit 0 set: draw (its entry choice: draw_material_bind_entry below)
uint32_t draw_material_bind(DrawContext* ctx, const ShapeItem* item, uint32_t zero);
/// [[g_84ca9c40]](&X+0x50) (0x800876a0): the block buffer's GPU address
uint64_t block_buffer_gpu_address(const uint64_t* buffer);
/// [[g_84cadad8]](cmd, 1, address) (0x800876d8), or the inline 8 words 0x800884d8.. when w[[g_84ca2dd8]] != 0,
/// w[cmd+0x18] == 0 and room; cmd+0x10 = 1 stored first. [[g_84cadad8]] is nvnCommandBufferReportCounter, counter 1,
/// into the query block's report slot at `address` (C, its GOT slot)
void command_report_counter(uint64_t cmd, uint64_t address);
/// occl_gating_a 0x83607fc0 (query, a1, view slot, 0): bit 0 set: draw
uint32_t occl_gating_a(const void* query, const JobHolder* job, uint8_t view_slot, uint32_t zero);
/// occl_gating_b 0x83607730 (SI, ctx): the query begin (result not read)
void occl_gating_b(const ShapeItem* item, const DrawContext* ctx);
/// occl_gating_c 0x83607e80 (query, a1, view slot): result not read
void occl_gating_c(const void* query, const JobHolder* job, uint8_t view_slot);
/// [[g_84cadab0]] (0x80087614), or its inline copy 0x80088590.. when w[[g_84ca2dd8]] != 0: cmd+0x10 = 1 is stored
/// first (0x800875f4); calls the precompiled list at &list+0x50 (count 1)
void command_call_list(uint64_t cmd, const uint64_t* command_list);
/// [[g_84cae7a0]] (0x80088a30 / 0x8008947c): the mesh-task draw (cmd, 0, count)
void command_draw_mesh_tasks(uint64_t cmd, uint32_t first, uint32_t count);
/// nvnCommandBufferDrawElementsInstanced ([[g_84ca9c48]], tail-called at 0x8008f8dc): (cmd, mode, type, count, index
/// address, base vertex, base instance, instance count)
void nvn_command_buffer_draw_elements_instanced(uint64_t cmd, uint32_t mode, uint32_t type, int32_t count,
                                                uint64_t index_address, int32_t base_vertex, int32_t base_instance,
                                                int32_t instance_count);

// ---- the job mask ---------------------------------------------------------------------------------------------

/// The guest function addresses the mask compares the pass key's function with
struct MaskFunctions {
    uint64_t gives_zero = 0;   // g_84cb5da8
    uint64_t gives_one = 0;    // g_84ca9d48
};

/// Bits of the job mask: the specialisation of the record loop the job runs
namespace JobMask {
constexpr uint32_t kFunction = 0x01;     // the pass key's mask function gave 1
constexpr uint32_t kFirstView = 0x02;    // the key's view is the pass's first view and PassWord::kFirstView
constexpr uint32_t kUnk0c = 0x04;        // PassKey::unk_0c != kNoUnk0c
constexpr uint32_t kPassBit33 = 0x08;    // the pass word's bit 33
constexpr uint32_t kQueue = 0x10;        // the pass forces it, or the queue's QueueFlag::kMaskQueue
constexpr uint32_t kSel20 = 0x20;
constexpr uint32_t kSel40 = 0x40;
constexpr uint32_t kSel80 = 0x80;
constexpr uint32_t kInlineLoop = kSel40; // the clone render_job_record inlines (record_loop_inline): kSel40 alone
}  // namespace JobMask

/// The job's mask and draw flags
struct JobMaskResult {
    uint32_t mask = 0;          // x9 at 0x80085d1c
    uint32_t draw_flags = 0;    // see PathFlag
};

/// The guest function addresses the record loop compares the model's and the item's functions with
struct RecordLoopDefaults {
    uint64_t blocks_per_view_function = 0;   // g_84ca30f8: the default block count function
    uint64_t item_drawer = 0;                // g_84cb5dc0: the default item drawer
};

/// 0x80085bac..0x80085d1c: the mask, the draw flags, the context's mask selects, RenderPass::first_view, the two state
/// calls
JobMaskResult job_mask_compute(DrawContext& ctx, RenderPass& pass, const PassKey& key, const DrawQueue& queue,
                               const MaskFunctions& functions);

/// 0x80085d20..0x80086690: the range and the dispatch
void job_records_dispatch(DrawContext& ctx, const PassKey& key, const DrawQueue& queue, const QueueRange& range,
                          const JobMaskResult& mask, const RecordLoopDefaults& defaults);

/// 0x80087460..0x80087704: the kInlineLoop clone's loop over the records [first, end)
void record_loop_inline(DrawContext& ctx, const QueueRecord* const* records, int64_t first, int64_t end,
                        uint32_t item_mask, uint32_t draw_flags, const RecordLoopDefaults& defaults);

/// 0x80087590..: the path choice. Returns false when occl_gating_a refuses (no count added); else true with
/// *triangles = the triangles drawn.
bool draw_path_choose(const DrawContext& ctx, const ShapeItem& item, uint32_t lod, uint32_t draw_flags,
                      int32_t* triangles);

/// 0x800875c0..: the whole mesh in one draw; returns the triangles counted
int32_t draw_whole_mesh(const DrawContext& ctx, const ShapeItem& item, uint32_t lod);

/// 0x80087740..: the per-view submesh list; returns the triangles drawn
int32_t draw_view_list(const DrawContext& ctx, const ViewSubmeshList& list, const ShapeResource& shape, uint32_t lod);

/// 0x80087e14..: the occluder path; returns the triangles drawn
int32_t draw_unoccluded_runs(const DrawContext& ctx, const CullVolume& volume, const ShapeEntry& entry, uint32_t lod);

/// 0x80088374..: the run loop; returns the triangles drawn
int32_t draw_visible_runs(const DrawContext& ctx, const CullVolume& volume, const ShapeEntry& entry, uint32_t lod);

// ---- draw_elements_instanced 0x8008f840 ------------------------------------------------------------------------

/// draw_elements_instanced's body: the primitive and the index type through the g3d -> NVN tables, the address
/// through 0x812c3500 (the identity), then a tail call of nvnCommandBufferDrawElementsInstanced. The arguments: NVN's
/// base instance = arg7 (w7), its instance count = arg6 (w6) (0x8008f8b4 / 0x8008f8b8). cmd = [holder + 0xd0].
/// Header-inline so draw_mesh_submesh_range(_tris) (hr/port/draw/) compile it in place as the literal form did; the
/// engine calls it there (bl), the behaviour is the same.
inline void draw_elements_instanced_inline(uint64_t cmd, uint32_t prim, uint32_t fmt, const uint64_t address[2],
                                           int32_t count, int32_t base_vertex, int32_t instances,
                                           int32_t base_instance) {
    const uint32_t mode = draw::nvn_primitive_from_g3d(prim);     // 0x8008f87c
    const uint32_t type = draw::nvn_index_type_from_g3d(fmt);     // 0x8008f888
    const uint64_t index_address = address[0];                    // 0x8008f894 0x812c3500(x0, x1): x0
    nvn_command_buffer_draw_elements_instanced(cmd, mode, type, count, index_address, base_vertex, base_instance,
                                               instances);
}

/// draw_elements_instanced 0x8008f840 (40 instructions), out of line
void draw_elements_instanced(uint64_t cmd, uint32_t prim, uint32_t fmt, const uint64_t address[2], int32_t count,
                             int32_t base_vertex, int32_t instances, int32_t base_instance);

// ---- draw_material_bind 0x8008fc00 -------------------------------------------------------------------------------

/// draw_material_bind 0x8008fc00..0x8008fc60: the program entry the draw binds, nullptr for no draw
const ProgramEntry* draw_material_bind_entry(const DrawContext& ctx, const ShapeItem& item);

}  // namespace hr::port::render

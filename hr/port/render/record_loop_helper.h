// Verified against render_job_record 0x80085d58..0x80085f44, 0x80086ab0..0x80086abc, 0x80086b4c..0x80086b60,
//   0x80086b88..0x80086ba0, 0x80087038..0x80087054, 0x80087058..0x800870d8, 0x800870dc..0x800870ec, 0x800873ac..0x800873c0
//   (the clone for job mask 0x80) and draw_occlusion_helper 0x80078fc0 (1329 instructions) by line on 2026-11-27:
//   0 deviations
//
// Translation unit: a part of render_job_record (render/job_record.{h,cpp}, the render/ neighbourhood 0x8007fe60..
// 0x800acf98) and draw_occlusion_helper 0x80078fc0 just below it (its own file, draw_occlusion_helper.cpp: an engine
// function of its own, which the tests stub). Separate file because job_record.cpp is the verified inline clone; same
// likely unit (I): the render job recorder.
//
// A job whose mask is 0x80 (JobMask::kSel80 alone) runs this clone of the record loop (0x80085d58: x9 == 0x80). It is
// the inline clone's loop (record_loop_inline, render/job_record.cpp) with four differences, all read here:
// - the default item drawer is called: draw_occlusion_helper (the default [g_84cb5dc0]'s function, shape items of
//   vtable 0x84c2a130), where the inline clone has the same code inlined;
// - a non-default drawer equal to [g_84cb5d50] runs that function inlined (0x80086ac0..), otherwise it is called
//   (0x80086b9c); both are item_draw_self here: the inline copy sits under the pointer test, so it is that function;
// - the block count function equal to [g_84ca3468] is inlined as w[m+0xc8] (0x80086b5c), otherwise called;
// - after the counter reset the view's block list takes the context's +0x4c (X+0x28, 0x80085e5c), and the report's
//   index adds the view's base word [[m+0x40] + 0x100 v + 0x78] (0x80085e1c, 0x80085ec4).
// The state group and class binds are the inline clone's hooks (bind_state_group / bind_state_class: their copies at
// 0x80085f48.. and 0x80086054..).
//
// draw_occlusion_helper is the same sequence of operations as the inline clone's draw (read operation by operation
// against record_loop_inline's draw and draw_path_choose with its callees on 2026-11-27): the LOD limit (0x80078fc0, a
// return), the geometry mode (0x8007901c..0x8007986c), draw_material_bind (0x80079038), gates A / B (0x80079044,
// 0x8007904c), the whole mesh (0x8007905c..0x800790c8, 0x80079b44..0x80079cac: the instance count, the precompiled list
// and its inline copy 0x80079bb4.., the mesh kinds; the LOD list's triangle count 0x800790d4), the stored list
// (0x80079cc4), no draw without kPerSubmesh (0x80079d14), the view list (0x80079120..0x80079208, 0x80079ce4..
// 0x80079e50: the runs, the run-list bound against the scratch and the intersection), the visible runs
// (0x80079d1c..0x80079dfc) and the occluder path (0x80079218..0x80079b38, 0x80079e58..0x8007a47c: cull_frustum_aabb, the
// index threshold, the box's nearest depth against O+0x6a0, the corner points (O+0x6df == 1) or the frecpe rectangle,
// the pyramid walk from level b[O+0x6da] and the depth cells, the run extension and the draw of [i, e)), the
// triangles added to ctx+0x50 (0x800790d8). The callees it calls out of line (cull_frustum_aabb, cull_submesh_next_visible,
// cull_occluder_rect_points, draw_run_list_bound / intersect, draw_mesh_submesh_range(_tris)) are those the inline
// clone's port calls, so the port calls draw_path_choose.
#pragma once

#include <cstdint>

#include "port/render/job_record.h"
#include "port/render/occlusion_gated_draw_types.h"

namespace hr::port::render {

/// The guest function addresses the 0x80 clone inlines when a model's or an item's function is one of them
struct HelperLoopDefaults {
    uint64_t blocks_per_view_function = 0;   // [g_84ca3468]: its result is w[m+0xc8] (DrawModel::unk_c8)
    uint64_t item_drawer = 0;                // [g_84cb5d50]: an item drawer the clone inlines (item_draw_self here)
};

/// draw_occlusion_helper 0x80078fc0 (SI, ctx, LOD, draw flags): the default item drawer. Below the item's LOD limit:
/// the geometry mode, the material bind, the path choice, the triangles added to the context.
void draw_occlusion_helper(const ShapeItem& item, DrawContext& ctx, uint32_t lod, uint32_t draw_flags);

/// render_job_record's clone for job mask 0x80 (0x80085d6c..0x80085f44): the loop over the job's records (count: the
/// job's range)
void record_loop_helper(InstanceDrawContext& ctx, const QueueRecord* const* records, int32_t count, uint32_t item_mask,
                        uint32_t draw_flags, const RecordLoopDefaults& defaults, const HelperLoopDefaults& more);

}  // namespace hr::port::render

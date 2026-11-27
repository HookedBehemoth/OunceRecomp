// Verified against draw_occlusion_gated 0x8008d640..0x8008f350 (2159 instructions) by line on 2026-11-27: 0 deviations
//
// Translation unit: render/ (the neighbourhood 0x8007fe60..0x800acf98), next to render_job_record (render/job_record.h)
// and draw_occlusion_gated_b (render/occlusion_gated_draw.h). Likely original unit (I): the render job recorder.
//
// draw_occlusion_gated(records, count, ctx, item mask, -, draw flags) is the record loop of a job whose mask is 0xa0
// (render_job_record's table g_84c29878[0xa0], called at 0x80086690). It is the 0x80 clone's loop
// (render/record_loop_helper.h) with the conditional render of the model's query slot:
// - a state group change first ends the conditional render (0x8008efb0..0x8008efd4: when ctx+0xc0 or ctx+0xc8 is set,
//   SetRenderEnable(cmd, 1) if there is a block, then no block and index -1); the rest of the group bind
//   (0x8008efd8..0x8008f0b8) and the class bind (0x8008ea28..0x8008eebc) are render_job_record's copies: the hooks
//   bind_state_group / bind_state_class;
// - the block count is the default h[m+0xf4] or the call (no [g_84ca3468] inline);
// - with the record's pass in the class mask, the conditional render moves to the model's block X and the slot
//   index = per_view · view + shape when either differs from ctx+0xc0 / ctx+0xc8 (0x8008d7b0..0x8008d878): the
//   current one ended (SetRenderEnable(cmd, 1)), then SetRenderEnableConditional(cmd, 1, the slot's report address)
//   when X is set (its address: GetAddress(X+0x50) + (unk_0c · unk_0f + index) · 32; no base word), and ctx+0xc0 = X,
//   ctx+0xc8 = index (-1 without X);
// - the default drawer is draw_occlusion_helper inlined (0x8008d8b4..0x8008d988: the same operations, read against
//   draw_occlusion_helper 0x80078fc0 on 2026-11-27), any other is called (0x8008da40, item_draw_self);
// - the query report adds the base word (0x8008d998..0x8008da34), as the 0x80 clone.
// The model's per-view block X (ViewBlockList) is the object the instanced drawers know as QueryReportBlock (the same
// fields at +0xc, +0xf, +0x18, +0x20, +0x28, +0x50): ctx+0xc0 holds it under that name here.
#pragma once

#include <cstdint>

#include "port/render/job_record.h"
#include "port/render/occlusion_gated_draw.h"
#include "port/render/occlusion_gated_draw_types.h"
#include "port/render/record_loop_helper.h"

namespace hr::port::render {

/// draw_occlusion_gated 0x8008d640: the loop over the job's records (count: the job's range) for job mask 0xa0
void record_loop_gated(InstanceDrawContext& ctx, const QueueRecord* const* records, int32_t count, uint32_t item_mask,
                       uint32_t draw_flags, const RecordLoopDefaults& defaults);

}  // namespace hr::port::render

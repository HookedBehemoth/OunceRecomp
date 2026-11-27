// Verified against 0x806dc9c4 .. 0x806dcac4 by line on 2026-11-27: 0 deviations fixed (on the literal form,
//   hr/port/view_block.cpp; this file is its readability pass, object code identical:
//   work/handover/tools/port_neutral.py)
//
// Translation unit: ubo_view_camera_write 0x806dc520, one function (no ported neighbour within 1983 functions).
// Likely original unit (I): the engine's model-scene camera view (the per-view c3 camera block writer).
//
// The c3 m3 copy of ubo_view_camera_write (0x806dc9c4..0x806dcac4): for a view of index != 0 (with
// SceneViewFlag::kWritten, the loop 0x806dc5a0..0x806dc5b8), view 0's current-copy m3 (the clock phases, which
// job_scheduler writes into view 0: render/job_scheduler.h) into this view's current copy, the block address
// computation inlined. Only this segment of the function is ported (the rest writes m0, m1, m4, m5..m13, m15, m18,
// m19, m21..m25: not m3).
//
// Order in the frame (I): ubo_model_scene_view_write flips the copy (+0x42a high nibble), then ubo_view_camera_write.
#pragma once

#include <cstdint>

#include "port/view/types.h"

namespace hr::port::view {

/// ubo_view_camera_write 0x806dc9c4..0x806dcac4: view `index`'s m3 = view 0's (index != 0; the caller's gate)
void view_camera_m3_copy(const ViewArray& v, int64_t index);

}  // namespace hr::port::view

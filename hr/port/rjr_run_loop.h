// Verified against 0x80088374 .. 0x80088454, 0x80087dc4 .. 0x80087e10, 0x80088458 .. 0x8008845c by line on 2026-11-27: 0 deviations fixed
//   No deviation. The draw is inline here (not f_83607840) with the same instructions: holder [sp+0x30] + 8 = a1 + 8,
//   instances 1, base instance 1, w22 += count / 3.
// render_job_record's run loop: the LOD's visible submesh runs from cull_submesh_next_visible, one draw each.
//
// Ranges: render_job_record 0x80088374..0x80088454 (and 0x80088458 / 0x80087dd4..0x80087e10, the way in).
//
// Callers: rjr_draw_path (0x80087dc4: w9 bit 7 clear, or the occluder ctx+0xe8 null).
//
// Fields read: the view's cull volume V+0x2f0 (V = [P+0x18] + 0x480·b[ctx+0x63], unclamped); the entry
// [[SI+8]+0x100] + 0x70·h[SI+0x18] (re-read on each call, 0x80088434..0x80088444; the port takes it once, the
// fields are not written between: I); the mesh S.q18[L] (+0, +0x10, +0x24, +0x28, +0x30).
//
// The cursor starts {w00 0, w04 -1, w08 0, w0c 0, w10 0} (0x80088374..0x80088388). Each true return draws the submeshes
// [c.w08, c.w08 + c.w0c) (sxtw), instances 1, base instance 1, and adds the index count / 3 (C).
#pragma once

#include <cstdint>

#include "port/rjr_types.h"

namespace hr::port {

/// The run loop; returns the triangles drawn (w22)
int32_t rjr_run_loop(const RjrCtx& ctx, const CullVolume& volume, const CcsShapeEntry& entry, uint32_t L);

}  // namespace hr::port

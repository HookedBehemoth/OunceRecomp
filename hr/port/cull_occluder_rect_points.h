// Verified against 0x800a7f00 .. 0x800a7ff8 by line on 2026-11-27: 0 deviations fixed
//   Also run bitwise from the image under qemu-aarch64 inside cull_cpu_shapes' box test (the 8-corner mode, 200000
//   cases): work/re-scratch/p2/verify/ccs_shapes/.
// The occluder's cell rectangle of n view-space points: f_800a7f00(P, rect, points, n), 0x800a7f00..0x800a7ff8
// (63 instructions). P = O+0x5a0 (O the occluder, hr/port/cull_occluder.h).
//
// For each point (x, y, z) (12 bytes each): w = max(f[P+0x28], −z) (fcsel gt: an unordered compare takes −z),
// (x, y)·(1 / w) (fdiv), the running min / max (fcsel mi / gt: an unordered compare takes the point). n < 1 leaves
// (FLT_MAX, FLT_MAX, −FLT_MAX, −FLT_MAX). Then the cell rectangle as cull_occluder_sphere_test's mode 0:
// Xmin = fcvtzs(fma(P+0x34, minx, P+0x3c)), Ymax = fcvtzs(fma(P+0x38, maxy, P+0x40)), ...; rect = (max(Xmin, 0),
// max(H − Ymax, 0), min(Xmax, W), min(H − Ymin, H)), W = h[P+0x30], H = h[P+0x32].
//
// Callers: 16 bl sites (render_job_record, draw_occlusion_helper, draw_state_polygon, draw_occlusion_gated,
// f_836063a0, cull_occluder_rect_mode1 0x834bc250, f_834bcf00, cull_cpu_shapes 0x800a0cfc / 0x800a12f0 with the 8
// corners of a submesh box: hr/port/ccs_submesh_runs.cpp).
//
// Fields read (O, game logic: the occlusion read-back): f[O+0x5c8] (P+0x28), h[O+0x5d0] W, h[O+0x5d2] H,
// f[O+0x5d4..+0x5d8] the scale, f[O+0x5dc..+0x5e0] the offset.
#pragma once

#include <cstdint>

#include "port/cull_occluder.h"

namespace hr::port {

/// f_800a7f00 (the label: cull_occluder_rect_points)
void cull_occluder_rect_points(const Occluder& o, OccluderRect& rect, const float (*points)[3], int32_t n);

}  // namespace hr::port

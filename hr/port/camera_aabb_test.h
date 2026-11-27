// Verified against 0x8356d390 .. 0x8356d48c by line on 2026-11-27: 0 deviations fixed
// An AABB against a camera record's world box and world planes: camera_aabb_test(c, min, max), f_8356d390,
// 0x8356d390..0x8356d48c (64 instructions, a leaf). True (w0 = 1) when the box (min x1, max x2) overlaps the record's
// box and is not wholly outside one of its six planes; false (w0 = 0) otherwise.
//
// The steps (C, 0x8356d390..0x8356d47c):
//   1. min over (c+0x25c.. - min, lane 3 = 0) < 0: false (fminv, NaN-propagating: a NaN lane passes).
//   2. min over (max - c+0x250.., lane 3 = 0) < 0: false.
//   3. planes 0..3 (c+0x1f0, 16 bytes each, (nx, ny, nz, d)): the corner with max where n < 0, else min (fcmlt / bsl);
//      d + n·corner (fmul, fmla, fmla, fadd); fmaxv > 0: false.
//   4. planes 4..5 (c+0x230..+0x24f): the same in two lanes, fmaxp > 0: false.
//
// Callers: model_cube_cull 0x8366c1d0 (bl at +0x18c, +0x330, +0x388), cull_cpu_shapes (0x800a3a18, 0x800a3a7c; and an
// inline copy at 0x800a1efc..0x800a1fe4, the same instructions, ported as a call in hr/port/ccs_cascades.cpp),
// f_8298b270, f_8324abd0, f_835a92a0 (not read).
//
// Fields read (owner: game logic, the camera record's world bounds; for the env cube faces the writer is not traced, U):
//   f[c+0x1f0..+0x24f]  six planes (nx, ny, nz, d), world space (I: the n-vertex test reads them as outward planes)
//   f[c+0x250..+0x258]  the record's box min;  f[c+0x25c..+0x264]  its box max
//   the box: min[0..2] (x1), max[0..2] (x2)                                       the caller's (instance set X+0x74 / +0x80, or
//                                                                                 a copy the query hook may have changed)
#pragma once

#include <cstdint>

namespace hr::port {

/// c+0x1f0..+0x267 of a camera record (only these offsets are read)
struct CameraWorldBounds {
    float f1f0[6][4] = {};   // c+0x1f0: planes (nx, ny, nz, d)
    float f250[3] = {};      // c+0x250: box min
    float f25c[3] = {};      // c+0x25c: box max
};

/// f_8356d390
bool camera_aabb_test(const CameraWorldBounds& c, const float mn[3], const float mx[3]);

}  // namespace hr::port

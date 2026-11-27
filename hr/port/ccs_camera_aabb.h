// Verified against 0x8356d490 .. 0x8356d590 by line on 2026-11-27: 0 deviations fixed
//   Also: the inline copy in the model view loop (0x8365da8c..0x8365dba8 of entry 31) is the same instructions with
//   b.le for the last test (the same NaN behaviour as this function's b.gt).
// The camera record's box test of an axis-aligned box: f_8356d490(C, lo, hi), 0x8356d490..0x8356d594 (65 instructions).
// cull_cpu_shapes's view loop (hr/port/ccs_model_views.cpp) inlines the same operations for the instance set's box
// against the view's camera (0x8365abd0-style entries at +0x370..+0x494 of the template); with R+0x24 bit 3 it calls
// this function for the box against the view's second camera [V+0x30].
//
// It is f_8356d390 (camera_aabb_test, hr/port/camera_aabb_test.h) with one instruction more, `mov v6.s[3], wzr` at
// 0x8356d534: the plane C+0x220 does not count here (a word diff of the two listings, C).
//
// Callers: 10 bl sites, the model view loop's template instances with index bit 4 (0x83655a10 +0x770 etc., C).
//
// Result (w0): 1 when the box may be in the camera's volume, 0 when it is outside (C):
//   1. the box's overlap with the camera's own box [C+0x250..+0x258, C+0x25c..+0x264]: min over (Chi - lo, 0) and
//      min over (hi - Clo, 0) (fminv, the 4th lane 0) not negative (b.mi: a NaN passes);
//   2. three planes (C+0x1f0, +0x200, +0x210; the ld4 loads C+0x220 too and its lane is set to 0): for each, the box's
//      corner nearest the plane's negative side (hi where the normal component < 0, else lo), d + n · corner; the max
//      over the three and 0 (fmaxv) not above 0 (b.gt);
//   3. two planes (C+0x230, +0x240) the same; their max (fmaxp) not above 0.
//
// Fields read (owner: game logic, the camera record's writer cull_view_setup, U for these words):
//   C+0x1f0..+0x24f  6 planes (nx, ny, nz, d), the 4th (C+0x220) unused
//   C+0x250..+0x258  the camera volume's box low corner;  C+0x25c..+0x264  its high corner
#pragma once

#include <cstdint>

namespace hr::port {

/// The words of a camera record f_8356d490 reads (CameraRecord in hr/port/cull_types.h has the others)
struct CcsCameraBox {
    float f1f0[6][4] = {};   // C+0x1f0 + 0x10·i: (nx, ny, nz, d)
    float f250[3] = {};      // C+0x250: the volume's low corner
    float f25c[3] = {};      // C+0x25c: its high corner
};

/// f_8356d490 (cull_camera_aabb_test5): 1 unless the box [lo, hi] is outside the camera's volume
uint32_t cull_camera_aabb_test5(const CcsCameraBox& c, const float lo[3], const float hi[3]);

}  // namespace hr::port

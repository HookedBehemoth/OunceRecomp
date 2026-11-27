// Verified against 0x8356d390 .. 0x8356d48c and 0x8356d490 .. 0x8356d590 by line on 2026-11-27: 0 deviations fixed (on
//   the literal form, hr/port/camera_aabb_test.{h,cpp} and hr/port/ccs_camera_aabb.{h,cpp}; this file is its
//   readability pass, object code identical: work/handover/tools/port_neutral.py)
//   Also: the inline copy in the model view loop (0x8365da8c..0x8365dba8 of entry 31) is the same instructions as
//   cull_camera_aabb_test5 with b.le for the last test (the same NaN behaviour as its b.gt).
//
// Translation unit: 0x8356d390..0x8356d590, two neighbouring functions (0 functions between), both reading the same
// camera-record words. Likely original unit (I): the camera's world-bounds class (an AABB against the camera volume).
//
// The camera record's world-bounds box tests. cull_camera_aabb_test (0x8356d390, 64 instructions, a leaf): an AABB
// against the record's world box and its six world planes; callers model_cube_cull 0x8366c1d0, cull_cpu_shapes
// (0x800a3a18, 0x800a3a7c, and an inline copy at 0x800a1efc..0x800a1fe4). cull_camera_aabb_test5 (0x8356d490, 65
// instructions) is the same function with one instruction more, `mov v6.s[3], wzr` at 0x8356d534: plane 3 (C+0x220)
// does not count. Its callers are the model view loop's template instances with index bit 4 (the second camera).
#pragma once

#include <cstdint>

namespace hr::port::cull {

/// C+0x1f0..+0x267 of a camera record (game logic: the camera record's writer cull_view_setup; for the env cube
/// faces the writer is not traced). Only these words are read.
struct CameraWorldBounds {
    float planes[6][4] = {};   // +0x1f0 + 0x10·i: (nx, ny, nz, d), world space (I: outward planes, an n-vertex test)
    float box_min[3] = {};     // +0x250: the camera volume's box
    float box_max[3] = {};     // +0x25c
};

/// cull_camera_aabb_test 0x8356d390: true unless the box [mn, mx] is outside the camera's world bounds
bool cull_camera_aabb_test(const CameraWorldBounds& c, const float mn[3], const float mx[3]);

/// cull_camera_aabb_test5 0x8356d490: 1 unless the box [lo, hi] is outside the bounds, plane 3 left out
uint32_t cull_camera_aabb_test5(const CameraWorldBounds& c, const float lo[3], const float hi[3]);

}  // namespace hr::port::cull

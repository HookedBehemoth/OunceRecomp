// Verified against ubo_view_camera_write 0x806dd35c..0x806dd47c with 0x806ddae4..0x806ddb10 by line on 2026-11-27:
// 0 deviations fixed (x11 at 0x806dd374 is g_84cb56e0 / &ubo_alignment_get, 0x8002a580). Also tested by
// hr/port/tests/occluder_build (kind 6: the segment emulated to 0x806dd3a8, every block reached)
//
// Ports: ubo_view_camera_write 0x806dc520, the segment 0x806dd35c..0x806dd474 with 0x806ddae4..0x806ddb10 (the c3
// member m23, the depth grid). Only this member is ported here (view/view_camera.h has m3; the others are not).
// Translation unit: ubo_view_camera_write's (view/view_camera.h).
//
// m23 of a camera record VR (the view, 0x480 bytes): when VR+0x2d0 (the view's occluder O) and VR+0x2e0 (the
// staging grid vd+0xd40, cull/depth_grid.h; both stored by job_calc_runner for records 0..2) are set, the 0x2420
// staging bytes are copied to the current copy at member 23's offset (the block's alignment slot called twice,
// unconditionally, results dropped); otherwise a 1 x 1 grid of depth 0: (1, 1, 1.0, 1.0) and 0x2410 zero bytes (the
// alignment slot called up to twice when it is not ubo_alignment_get).
#pragma once

#include <cstdint>

#include "port/view/types.h"

namespace hr::port::view {

/// The c3 member the depth grid is
inline constexpr int32_t kDepthGridMember = 23;
/// The grid's size (cull/depth_grid.h DepthGridStaging)
inline constexpr int64_t kDepthGridBytes = 0x2420;

/// The integration: a CPU store of n bytes at a guest address (the stp of the 1 x 1 header)
void guest_store(uint64_t dst, const void* src, uint32_t n);
/// The integration: libc_memset(dst, c, n) on guest memory
void guest_memset(uint64_t dst, int32_t c, int64_t n);

/// ubo_view_camera_write 0x806dd35c..0x806dd474: m23 of the view whose block is b; occluder = [VR+0x2d0],
/// depth_grid = [VR+0x2e0] (guest addresses, 0 when unset)
void view_camera_m23_write(const ViewBlock& b, uint64_t occluder, uint64_t depth_grid);

}  // namespace hr::port::view

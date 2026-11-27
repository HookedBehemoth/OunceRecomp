// Verified against 0x834bca90 .. 0x834bcd60 by line on 2026-11-27: 0 deviations fixed (on the literal form,
//   hr/port/cull_occluder.{h,cpp}; this file is its readability pass, object code identical:
//   work/handover/tools/port_neutral.py)
//   (b.mi not taken on NaN, b.pl taken, fcsel gt picks the second operand, as ported)
//
// Translation unit: 0x834bca90..0x834bcd60, one ported function; its two unported neighbours just below,
// cull_occluder_rect_mode1 0x834bc250 and cull_occluder_rect_mode2 0x834bc460, are the hooks it calls (the next
// ported function, cull_camera_aabb_test 0x8356d390, lies 3359 functions away). Likely original unit (I): the
// occlusion system's CPU occluder (a depth pyramid read back from the GPU).
//
// The occluder test of a view-space sphere, cull_occluder_sphere_test(O, v, r, near) (180 instructions). Its 64 call
// sites are the per-view instance cull's template instances (cull_instances_view at 0x8363c78c) and cull_cpu_shapes.
// O is the view's occluder [V+0x818]; game logic, the occlusion system's CPU read-back (the writers are unknown).
#pragma once

#include <cstdint>

namespace hr::port::cull {

/// A depth cell of the occluder's full-resolution grid (8 bytes in the engine)
struct OccluderDepthCell {
    float far_depth = 0;   // +0x00: the cell's farthest depth (I); a sphere nearer than it is visible
    uint8_t bits = 0;      // +0x07: bits 0..1 go into the result's bits 1..2 (meaning unknown)
};

/// A cell of the depth pyramid (12 bytes in the engine)
struct OccluderPyramidCell {
    float far_depth = 0;      // +0x00 (I): a sphere nearer than it is visible
    float near_depth = 0;     // +0x04 (I): a sphere at or beyond it (or unordered) leaves the level below to decide
    uint8_t undecided = 0;    // +0x08: bits 0..1: the level below decides
};

/// A level of the depth pyramid (6 bytes in the engine)
struct OccluderLevel {
    uint16_t row_stride = 0;   // +0x00: cells per row
    uint16_t first_cell = 0;   // +0x04: the level's first cell in OccluderPyramid's cell array
};

/// How the occluder projects a sphere to its cell rectangle (Occluder::projection_mode, b[O+0x6de])
enum class OccluderProjection : uint8_t {
    kPerspective = 0,   // inline: the sphere's view-space box through 1 / depth
    kMode1 = 1,         // cull_occluder_rect_mode1 (meaning unknown)
    kMode2 = 2,         // cull_occluder_rect_mode2 (meaning unknown)
};

/// Bits of Occluder::flags (w[O+0])
namespace OccluderFlag {
constexpr int kNoUndecidedBit = 1;   // set: the result's bit 0 (not proven visible) stays clear (meaning unknown)
}  // namespace OccluderFlag

/// The view's occluder O ([V+0x818]; game logic: the occlusion system's CPU read-back)
struct Occluder {
    uint32_t flags = 0;                            // +0x000: see OccluderFlag
    const void* projection = nullptr;              // &O+0x5a0: the projection the mode 1 / 2 hooks take
    int32_t depth_row_stride = 0;                  // +0x5c0: cells per row of depth_cells (read ldrsw)
    float depth_floor = 0;                         // +0x5c8: the nearest depth's floor (perspective mode)
    uint16_t grid_nx_minus_1 = 0;                  // +0x5d0: the current projection setup's (O+0x5a0) +0x30, nx - 1
    uint16_t grid_ny_minus_1 = 0;                  // +0x5d2: its +0x32, ny - 1 (the y flip and clamp bound; the cell row
                                                   // count is w[O+0x5c4], the setup's ny)
    float projection_scale[2] = {};                // +0x5d4: (x, y)
    float projection_offset[2] = {};               // +0x5dc: (x, y)
    const OccluderDepthCell* depth_cells = nullptr;   // +0x668
    float skip_depth = 0;                          // +0x6a0: read by cull_instances_view: a nearest depth that skips the test
    uint32_t pyramid_cell_count = 0;               // +0x6b0
    const OccluderPyramidCell* pyramid_cells = nullptr;   // +0x6b8
    uint32_t level_count = 0;                      // +0x6c0
    const OccluderLevel* levels = nullptr;         // +0x6c8
    uint8_t top_level = 0;                         // +0x6da: read signed; < 0: no pyramid
    OccluderProjection projection_mode = OccluderProjection::kPerspective;   // +0x6de
};

/// The sphere's cell rectangle (sp+0x10..+0x1c): x0, y0, x1, y1 (inclusive)
struct OccluderRect {
    int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};

/// Hook: cull_occluder_rect_mode1 0x834bc250 (77 instructions, 13 callers): mode 1's rectangle of the sphere v (x2)
/// into rect (x1) from the projection at O+0x5a0 (x0). Not yet ported.
void cull_occluder_rect_mode1(const void* projection, OccluderRect& rect, const float v[3]);

/// Hook: cull_occluder_rect_mode2 0x834bc460 (134 instructions, 13 callers): mode 2's rectangle of the sphere v (x2)
/// with the radii rxyz (x3, the caller stores r, r, r) into rect (x1). Not yet ported.
void cull_occluder_rect_mode2(const void* projection, OccluderRect& rect, const float v[3], const float rxyz[3]);

/// Result bits of cull_occluder_sphere_test
namespace OccluderResult {
constexpr uint32_t kNotProvenVisible = 1u << 0;   // no pyramid level decided (and OccluderFlag::kNoUndecidedBit clear)
constexpr uint32_t kCellBits = 3u << 1;           // bits 1..2: the depth cells' bits over the rectangle
}  // namespace OccluderResult

/// cull_occluder_sphere_test: v = (x, y, z) the sphere's view-space centre (x1), r its radius (s0), nearest its nearest
/// depth -z - r (s1, the caller's). 0: proven visible, else OccluderResult bits. stale: the rectangle a projection mode
/// other than 0, 1, 2 leaves (the stack's prior contents, unknown).
uint32_t cull_occluder_sphere_test(const Occluder& o, const float v[3], float r, float nearest,
                                   const OccluderRect& stale = {});

}  // namespace hr::port::cull

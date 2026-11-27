// Verified against 0x834bca90 .. 0x834bcd60 by line on 2026-11-27: 0 deviations fixed
//   (b.mi not taken on NaN, b.pl taken, fcsel gt picks the second operand, as ported)
// The occluder test of a view-space sphere: cull_occluder_sphere_test(O, v, r, near), 0x834bca90..0x834bcd60
// (180 instructions). v = (x, y, z) the sphere's view-space centre (x1), r its radius (s0), near the sphere's nearest
// depth -z - r (s1, the caller's).
//
// Result (w0): bit 0 set when the sphere is not proven visible (w[O+0] bit 1 clear and no pyramid level decided);
// bits 1..2: the depth cells' b+7 bits 0..1 over the sphere's rectangle. 0: proven visible.
//
// Callers: 64 bl sites (the per-view instance cull's template instances, cull_instances_view at 0x8363c78c,
// hr/port/cull_instances_view.cpp; cull_cpu_shapes).
//
// Fields read (O = the view's occluder [V+0x818]; owner game logic, the occlusion system's CPU read-back, U for the
// writers):
//   w[O+0]       bit 1: the result's bit 0 is clear
//   O+0x5a0      the projection's base (modes 1 / 2: f_834bc250 / f_834bc460 take it)
//   w[O+0x5c0]   the depth cells' row stride (cells, ldrsw)
//   f[O+0x5c8]   the nearest depth's floor (mode 0)
//   h[O+0x5d0]   the cell grid's width W;  h[O+0x5d2] its height H
//   f[O+0x5d4..+0x5d8]   the projection scale (x, y);  f[O+0x5dc..+0x5e0]  the offset (x, y)
//   q[O+0x668]   the depth cells (8 bytes: f+0 the farthest depth, b+7 the bits)
//   w[O+0x6b0]   the pyramid cell count;  q[O+0x6b8]  the pyramid cells (12 bytes: f+0, f+4, b+8 bits 0..1)
//   w[O+0x6c0]   the pyramid level count;  q[O+0x6c8]  the levels (6 bytes: h+0 the row stride, h+4 the first cell)
//   b[O+0x6da]   the top level (signed; < 0: no pyramid)
//   b[O+0x6de]   the projection mode: 0 perspective (inline), 1 f_834bc250, 2 f_834bc460
//   f[O+0x6a0]   (read by the caller, cull_instances_view: the nearest depth that skips the test)
#pragma once

#include <cstdint>

namespace hr::port {

struct OccluderDepthCell {
    float f00 = 0;      // the cell's farthest depth (I)
    uint8_t b07 = 0;    // bits 0..1 into the result's bits 1..2
};

struct OccluderPyramidCell {
    float f00 = 0;      // the cell's far depth (I): nearer than it, the sphere is visible
    float f04 = 0;      // the cell's near depth (I): at or beyond it (or unordered), the level below decides
    uint8_t b08 = 0;    // bits 0..1: the level below decides
};

struct OccluderLevel {
    uint16_t h00 = 0;   // the row stride (cells)
    uint16_t h04 = 0;   // the level's first cell
};

struct Occluder {
    uint32_t w000 = 0;
    const void* p5a0 = nullptr;               // &O+0x5a0, for the mode 1 / 2 hooks
    int32_t w5c0 = 0;
    float f5c8 = 0;
    uint16_t h5d0 = 0, h5d2 = 0;
    float f5d4[2] = {}, f5dc[2] = {};
    const OccluderDepthCell* q668 = nullptr;
    float f6a0 = 0;
    uint32_t w6b0 = 0;
    const OccluderPyramidCell* q6b8 = nullptr;
    uint32_t w6c0 = 0;
    const OccluderLevel* q6c8 = nullptr;
    uint8_t b6da = 0;
    uint8_t b6de = 0;
};

/// The sphere's cell rectangle (sp+0x10..+0x1c): x0, y0, x1, y1 (inclusive)
struct OccluderRect {
    int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};

/// HOOK f_834bc250 0x834bc250 (77 instructions, 13 callers): mode 1's rectangle of the sphere v (x2) into rect (x1)
/// from the projection at O+0x5a0 (x0). Not yet ported.
void hook_occluder_rect_mode1(const void* o5a0, OccluderRect& rect, const float v[3]);

/// HOOK f_834bc460 0x834bc460 (134 instructions, 13 callers): mode 2's rectangle of the sphere v (x2) with the radii
/// rxyz (x3, the caller stores r, r, r) into rect (x1). Not yet ported.
void hook_occluder_rect_mode2(const void* o5a0, OccluderRect& rect, const float v[3], const float rxyz[3]);

/// cull_occluder_sphere_test. stale: the rectangle a mode other than 0, 1, 2 leaves (the stack's prior contents, U)
uint32_t cull_occluder_sphere_test(const Occluder& o, const float v[3], float r, float nearest,
                                   const OccluderRect& stale = {});

}  // namespace hr::port

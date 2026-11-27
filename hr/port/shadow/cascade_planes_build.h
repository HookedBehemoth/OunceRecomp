// Verified against 0x80731c40..0x807328fc (cascade_planes_build, whole) by line on 2026-11-27: 0 deviations fixed
// cascade_planes_build 0x80731c40 (816 instructions, 0x80731c40..0x807328fc, whole; a leaf)
// Test: hr/port/tests/cascade_planes_build/ (emu.py runs the engine under unicorn, host.cpp compares).
//
// A cascade's cull planes: R+0x490 the count, R+0x494 up to 24 (nx, ny, nz, d) with n·p <= d inside. The eight
// corners of the NDC box x, y = ±1, z = z0 (corners 2, 3, 6, 7) or z1 (0, 1, 4, 5) go through proj's inverse
// (4x4 by cofactors, the w divide per term) and view's inverse (3x4); each of the six faces (kPlaneFaceCorners) gives
// the plane through its corners a, b, c (n = (c - a) x (b - a), unit; turned away from the centre of corners 0 and 6).
// A face plane is kept when there is no light or n·L > -0.001; a kept plane whose normal is within 1.19e-6 of an
// existing one's (|n·n' - 1|) only raises that one's d. With a light and extrude bit 0, each face also gives the edge
// plane m = unit((unit(L x n)) x L) through the face's farthest corner along m, dropped when any box corner lies
// beyond it, merged as above. A count at or past 24 (unsigned: a negative count too) writes plane 0 (the engine's
// csel lo); the merge scans run only for a count >= 1 (signed, b.lt). n·L NaN drops the face plane (b.le) but not
// its edge plane. The infinite-length rescale of n (0x80732828) is unreachable (n = u x v of unit vectors); the port
// keeps it in plane_unit.
//
// Callers: sun_shadow_cascade_setup 0x80733120 (twice: 0x807332e0 with the cascade's z range, light and 1;
// 0x80733550 with -1, 1, no light, 0) and sun_shadow_record_refit f_807318b0 (at 0x80731980: the fitted box R+0x238 / R+0x268, its light, 0, -1, 1).
// A singular proj or view (det == 0: b.eq 0x80731d30 / 0x80731f30) skips the divide; the corners then go through the
// cofactor sums / minors left in the registers. B0 / B2 define every register the corner loop reads, so the
// transcription reproduces it exactly (C).
#pragma once

#include <bit>
#include <cstdint>

#include "port/cull/cascade_box.h"

namespace hr::port::shadow {

/// A face of the box: the corner indices at +0, +4, +8, +0xc of g_83f498ac's 16-byte rows
struct PlaneFace {
    int32_t a, b, c, d;
};
/// g_83f498ac
inline constexpr PlaneFace kPlaneFaceCorners[6] = {
    {3, 7, 6, 2}, {1, 5, 4, 0}, {0, 4, 7, 3}, {2, 6, 5, 1}, {7, 4, 5, 6}, {2, 1, 0, 3},
};
constexpr int kPlaneFaces = 6;
constexpr int kMaxCascadePlanes = 24;
/// 0x29cccccd (g_83e604ac's value, here a mov / movk pair): a length at or below it is zero
inline constexpr float kPlaneEpsilon = std::bit_cast<float>(0x29cccccdu);
/// 0x35a00000: |n·n - 1| above it drops the plane; the same bound merges equal normals
inline constexpr float kPlaneUnitTolerance = std::bit_cast<float>(0x35a00000u);
/// 0xba83126f (-0.001): n·L at or below it drops the face plane
inline constexpr float kPlaneLightFacing = std::bit_cast<float>(0xba83126fu);
/// g_83e60ccc / g_83e610e0: the rescale of an infinite length
inline constexpr float kPlaneRescaleDown = std::bit_cast<float>(0x1f13cd3bu);
inline constexpr float kPlaneRescaleUp = std::bit_cast<float>(0x5fddb3d6u);

/// cascade_planes_build (x0 = R, x1 view (3x4, 12 floats), x2 proj (4x4), x3 light (3 floats) or null, w4 extrude,
/// s0 z0, s1 z1)
void cascade_planes_build(cull::ShadowCascadePlanes& out, const float view[12], const float proj[16],
                          const float* light, uint32_t extrude, float z0, float z1);

}  // namespace hr::port::shadow

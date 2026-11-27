// Verified against 0x8366c1d0 .. 0x8366c580 by line on 2026-11-27: 0 deviations fixed
// The model's env cube cull: model_cube_cull(model, set, box), f_8366c1d0, 0x8366c1d0..0x8366c580 (237 instructions),
// the default model vfunc +0x258. Tests the model against each face camera of the set and, when some face (or every
// face without w2 bit 0) is kept, gives each shape whose material casts into the cube (b+0 & 0xc) a record
// (cull_cube_record_add) and sets bit 5 + sel of [[model+0x38]+0x18]. Returns 1 then, else 0.
//
// The faces' mask (C):
//   - w2 bit 0 clear: every face of the count, ~(-1 << count) (B20).
//   - no instance set: the sphere [model+0x60] per face (cube_sphere_in); under (the gate & h[model+0x12] bit 2) the
//     query gets a kind 2 record first and the test reads its copy (B3..B10, B29).
//   - an instance set X: X's AABB per face (camera_aabb_test); under (the gate & h[model+0x12] bit 3) the box is copied
//     once and each face's query (kind 3) gets the copies before the test (B15..B19, B30..B33).
// The gate is [[model+0x90]+0x10] (called, never devirtualized here).
//
// Callers: 12 vtable pointers (0x84b41bb8, 0x84b44ce8, 0x84bab818, 0x84babb38, 0x84c28f20, 0x84c295b0, 0x84c2a640,
// 0x84c2f788, 0x84c36fc8, 0x84c77538, 0x84c78da8, 0x84c790c8). cull_cpu_shapes inlines it at 0x8009fb70..0x8009fdf4
// and its far blocks (hr/port/ccs_cascades.cpp), where the inline copy devirtualizes the gate and the shape getter.
//
// Fields read (offset, owner):
//   w[set+0] the count, w[set+4] the LOD limit, [set+8+8k] the face cameras            game logic (the cube manager)
//   c+0x08 planes, c+0x108 the view columns, f[c+0x1c8] near, f[c+0x1cc] far, c+0x1f0.. world bounds
//                                                                                     game logic (the face camera)
//   model+0 vtable (+0x1f0), h+0x12 bits 2, 3, b+0x17, h+0x24, +0x30 the indices, +0x38 (+8 materials, w+0x18),
//   +0x48 X, +0x60 the sphere, +0x90 the query object                                  port (the model)
//   X+0x74..+0x88 the AABB                                                             port (the instance set)
// Written: [[model+0x38]+0x18] bits 5, 6; the records and lists (cull_cube_record_add).
#pragma once

#include <cstdint>

#include "port/ccs_cube_types.h"

namespace hr::port {

/// The sphere s (x, y, z, r) against face camera c: in the view (c+0x108 columns), not nearer than near - r, not
/// farther than far + r, and the max over the four view planes of n·p - d below r. The same instructions at
/// 0x8366c254..0x8366c2cc (model_cube_cull) and 0x8009fbe0..0x8009fc5c (cull_cpu_shapes).
bool cube_sphere_in(const CcsCubeCamera& c, const float s[4]);

/// f_8366c1d0; box: w2 bit 0
uint32_t model_cube_cull(CcsModel& model, CcsCubeSet& set, bool box, const CcsCubeGlobals& g);

}  // namespace hr::port

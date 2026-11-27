// Verified against 0x835c1d10 .. 0x835c21a0, 0x834bca90 .. 0x834bcd5c by line on 2026-11-27: 0 deviations fixed, 1 listed
//   The inlined occluder test 0x835c1efc..0x835c2148 compared with cull_occluder_sphere_test 0x834bca90 instruction by
//   instruction: the same operations (its in-function -z - r is this caller's s8, the nearest depth); mode 2's s0 is
//   f[O+0x6a0] here and r there, not read by f_834bc460 / f_834bc390.
//   Listed: an occluder mode other than 0, 1, 2 leaves the rectangle at fp-0x18 (the stack's prior contents, U);
//     the port passes cull_occluder_sphere_test's default (zeros).
// The model-level view test of a sphere: f_835c1d10(z, R, s, flags), 0x835c1d10..0x835c21a4 (293 instructions).
// z (s0) the sphere's view depth (the caller's T+0x60), R (x0) the view record, s (x1) the sphere (x, y, z, r) in world
// space, flags (w2) the cull flags (bit 4: the occluder path). w3 (the caller passes the LOD count) is not read.
//
// Callers: 10 bl sites, the model view loop's template instances with index bit 4 (ccs_model_views.cpp: the model
// without an instance set, after its record; 0x83655a10 +0x570 etc.; inlined in cull_cpu_shapes's copies of entries
// 19 / 27 / 51).
//
// What it does (C, addresses below):
//   - C = [V + 0x18 + 8·b[m38+0x22]]; O = [V+0x818] when flags bit 4, else none.
//   - Without O: the near test f[C+0x1c8] - r > -z culls (b.gt); else the view x / y by the rows C+0xa8 / +0xb8 (the
//     x product, y and z fused, then + w) and the 4 side planes C+0x08..+0x47 (fmaxv) culls unless max < r (b.pl).
//   - With O: the near test f[C+0x1c8] > r - z culls (b.hi: also unordered); the view x / y (the y product, x and z
//     fused, then + w); the planes as above; then the nearest depth -z - r below f[O+0x6a0] passes; else the inlined
//     occluder test, the same operations as cull_occluder_sphere_test 0x834bca90 (checked instruction by instruction:
//     the rectangle, the pyramid walk, the depth cells; modes 1 / 2 through f_834bc250 / f_834bc460 with v = (x, y, z),
//     mode 2's radii (r, r, r)), here called as the port: result bit 0 clear passes, bits 1..2 set pass and are OR-ed
//     into R+0x30, else culled.
//   - Culled: R+0x10 &= b22 == 0 ? ~3 : ~(1 << b22) (b22 re-read).
//   - Then, with b[R+0x24] bit 3: the second camera C2 = [V+0x30]: p = C2+0x138 + C2+0x128·z + C2+0x118·y +
//     C2+0x108·x (by columns, each lane fused: fmul x, fmla y, fmla z, fadd); the near test f[C2+0x1c8] - r > -p.z
//     and the 4 planes C2+0x08 (max < r passes, b.mi) clear R+0x10 bit 3 when either fails.
//
// Fields read (owner):
//   R+0 V, R+8 m38 → b+0x22, R+0x10 w, b[R+0x24] bit 3, R+0x30 w (written)        port (ccs_model_views)
//   V+0x18 + 8k, V+0x30, V+0x818                                                  game logic (cull_view_setup)
//   C+0x08..+0x47, C+0xa8..+0xc7, C+0x1c8; C2+0x08..+0x47, C2+0x108..+0x147, C2+0x1c8   game logic (the cameras)
//   the occluder's fields (hr/port/cull_occluder.h)                               game logic (occlusion read-back)
#pragma once

#include <cstdint>

#include "port/ccs_types.h"

namespace hr::port {

/// f_835c1d10 (cull_model_sphere_view_test)
void cull_model_sphere_view_test(float z, CcsViewRecord& r, const float s[4], uint32_t flags);

}  // namespace hr::port

// Verified against 0x800a0880 .. 0x800a177c, 0x800a1a6c .. 0x800a1b88, 0x800a2bac .. 0x800a2c1c, 0x800a1c14 .. 0x800a1c2c, 0x800a2784 .. 0x800a279c, 0x800a34a0 .. 0x800a3508 by line on 2026-11-27: 0 deviations fixed, 1 listed
//   ccs_submesh_occluded: both copies of the box test (0x800a0980.. and 0x800a0a7c..) run from the image under
//   qemu-aarch64 agree with the port on 400000 cases (both rectangle modes, NaN / inf / denormal rows and boxes, the
//   pyramid and the cells): work/re-scratch/p2/verify/ccs_shapes/ (arm.c, host.cpp).
//   The run's LOD (h+4, b[Lr+0x10]) is the locals' lod ([x29-0xb8] / [sp+0xa8]); the caller passes loc.lod.
//   Listed: with [Lr+0] null the engine reads h[2] (faults); the port returns false.
// cull_cpu_shapes 0x8009bb80, the submesh run builder of one shape item for one view: 0x800a0880..0x800a0920,
// 0x800a0940..0x800a1778 (the occluder path), 0x800a1a6c..0x800a1b88 and 0x800a2bac..0x800a2c18 (the
// cull_submesh_next_visible path), with the out-of-line blocks 0x800a1c14..0x800a1c28, 0x800a2784..0x800a2798,
// 0x800a34a0..0x800a3508. docs/graphics/shadows.md "Recipe: per-submesh selection" is the prose (its step 3's
// precomputed list is what this builds).
//
// Reached from hr/port/ccs_shapes.cpp (0x800a0880) when the item's LOD L (the view record's b+0x1a) is below its
// LOD limit, its sphere passes the view's near and side planes, its LOD mesh has n(L) >= 2 submeshes, w[SI+0x54] & 3
// == 3 and [SI+0x78] != 0. For the view's list record Lr = [SI+0x78] + 0x18·view:
//   - w[SI+0x54] bit 7 and an occluder O = [V+0x818]: each submesh i < n(L) is tested by cull_frustum_aabb against
//     the cull volume CV = [V+0xf8 + 8·b[[model+0x38]+0x22]] and, unless T[i]'s index count has bit 31 set, by the
//     occluder box test below. Adjacent passing submeshes make one run {h start, h count, h L} in [Lr+0]
//     (6 bytes each), in ascending order.
//   - otherwise: the runs cull_submesh_next_visible(entry, c, CV, L) returns, into [Lr+0].
//   The list ends with a {0, 0, 0} entry. b[Lr+0x10] = L. The result (the caller's b44 / b48) is h[[Lr+0]+2] != 0: the
//   first run's count.
//   With [Lr+0] null the runs are drawn at once instead (draw_elements_instanced with the command holder 8: I, a
//   template's null context; the end then reads h[[Lr+0]+2] from address 2, so this path faults in the engine).
//
// The occluder box test (0x800a0980..0x800a0a2c with 0x800a1120..0x800a16ec for a run's first submesh;
// 0x800a0a7c..0x800a0b28 with 0x800a0b2c..0x800a10ec for the next ones; the two copies compute the same values in
// the same order, checked by expanding both: work/re-scratch/p2/E2/trace.py, expand.py):
//   centre c = (min + max)·0.5, half extent e = (max − min)·0.5 (x, y, z); zc = O+0x354 + fma(O+0x350, cz,
//   fma(O+0x348, cx, O+0x34c·cy)) the view depth; extent = |O+0x350·ez| + (|O+0x348·ex| + |O+0x34c·ey|) (|v| =
//   fcsel lt of v and −v: NaN takes −v); nearest = −zc − extent. nearest < f[O+0x6a0]: visible. Else the cell
//   rectangle: b[O+0x6df] == 1: the 8 corners c ± e in O's view rows (O+0x328.., +0x338.., +0x348..; row r's corner
//   = fma(±R2, ez, fma(±R0, ex, ±(R1·ey))) + centre_r) through f_800a7f00 (hr/port/cull_occluder_rect_points.h);
//   else the inline perspective rectangle (frecpe of extent − zc and of max(f[O+0x5c8], nearest)), as
//   cull_occluder_sphere_test's mode 0 with the box's row extents. Then the pyramid and the depth cells as
//   cull_occluder_sphere_test (hr/port/cull_occluder.cpp B2..B23). Occluded when the result is 1.
//
// Fields read:
//   Lr+0 the run list (6-byte entries), Lr+0x10 b (written: L)          port (the shape item's per-view lists; U: the
//                                                                        list's allocator)
//   entry+0 S, entry+0x40 the world boxes; S+0x18 the LOD meshes, h[mesh+0x34] n; [mesh+0] T (8 bytes: w offset,
//   w count), mesh+0x10 the index buffer, w+0x24 primitive, w+0x28 index format, w+0x30 base vertex
//                                                                        file (the FSHP) / port (the boxes)
//   O (hr/port/cull_occluder.h) and O+0x328..+0x357 (the occluder's view rows, 3 × vec4), b[O+0x6df] (the rectangle
//   mode)                                                                game logic (the occlusion read-back)
//   CV (hr/port/cull_frustum_aabb.h)                                     game logic (the camera's cull volume, U)
//
// Callees: cull_frustum_aabb (ported), cull_submesh_next_visible (ported), f_800a7f00 (ported), f_8002a5f0 (hook),
// draw_elements_instanced (hook).
#pragma once

#include <cstdint>

#include "port/cull_frustum_aabb.h"
#include "port/cull_occluder.h"
#include "port/cull_submesh_next_visible.h"

namespace hr::port {

/// The occluder with the fields the box test reads beyond hr/port/cull_occluder.h's
struct CcsOccluder : Occluder {
    float f328[3][4] = {};   // O+0x328..+0x357: the view rows (x, y, z); row r = (R0, R1, R2, t)
    uint8_t b6df = 0;        // 1: the 8 corners through f_800a7f00; else the inline rectangle
};

/// A run (6 bytes)
struct CcsRun {
    uint16_t h00 = 0;   // the first submesh
    uint16_t h02 = 0;   // the submesh count
    uint16_t h04 = 0;   // the LOD
};

/// Lr = [SI+0x78] + 0x18·view
struct CcsSubmeshList {
    CcsRun* q00 = nullptr;   // the run list (written up to its {0, 0, 0} end; U: its capacity)
    uint8_t b10 = 0;         // the LOD the list is for; 0xff: culled for the view (cull_cpu_shapes 0x800a06ec)
    uint8_t b11 = 0;         // bit 0: build the list (else the item is only marked culled, 0x800a0700)
};

/// HOOK f_8002a5f0 0x8002a5f0 (14 instructions): out = {the index buffer's GPU address ([buffer+8] through
/// [[g_84ca9c40]]), 0}
void hook_ccs_buffer_address(const void* buffer, uint64_t out[2]);

/// HOOK draw_elements_instanced 0x8008f840: (cmd holder, primitive, index type, &address, count, base vertex,
/// instances, base instance)
void hook_ccs_draw_elements_instanced(uint64_t cmd, uint32_t prim, uint32_t fmt, const uint64_t address[2],
                                      uint32_t count, uint32_t base_vertex, uint32_t instances, uint32_t base_instance);

/// The occluder box test: true when the submesh box is occluded (w8 == 1 at 0x800a10e8 / 0x800a16e8)
bool ccs_submesh_occluded(const CcsOccluder& o, const CullBox& b);

/// The run builder (0x800a0880..): the runs of LOD lod into lr; returns h[[lr+0]+2] != 0. w54 = w[SI+0x54], o =
/// [V+0x818] (nullptr: none), cv = the camera's cull volume
bool ccs_submesh_runs(CcsSubmeshList& lr, const CcsShapeEntry& entry, int32_t lod, uint32_t w54, const CcsOccluder* o,
                      const CullVolume& cv);

}  // namespace hr::port

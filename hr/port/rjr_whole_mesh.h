// Verified against 0x800875c0 .. 0x80087624, 0x80088468 .. 0x800884a0, 0x80088590 .. 0x800885e4, 0x80088a08 .. 0x80088a34, 0x80089458 .. 0x80089480 by line on 2026-11-27: 0 deviations fixed
//   No deviation. The inline list copy 0x80088590..0x80088748 stays in hook_rjr_call_list. The ctx+0x5c bit 5 origin
//   (0x800855b8..) is outside these ranges and not checked.
// render_job_record's whole-mesh path: the LOD drawn in one call (the precompiled command list, the indexed mesh, or
// the mesh tasks), counted as the LOD list's stored triangle count.
//
// Ranges: render_job_record 0x800875c0..0x80087624 (the instance count, the precompiled list), 0x80088468..0x800884a0
// (b[SR+0x69f] 0: the mesh), 0x80088a08..0x80088a34 (2), 0x80089458..0x80089480 (1; other values: no draw), the inline
// list copy 0x80088590..0x80088748 when w[[g_84ca2dd8]] != 0 (folded into the hook: the same command list call).
//
// Callers: rjr_draw_path (0x800875bc: (w[SI+0x54] & draw flags & 0x51) == 0).
//
// Fields read:
//   h[SI+0x5c] the instance count (owner port: the shape item, U for its writer);
//   SR = [SI+0x68]: [SR+0x638] + 0x270·L the LOD's list (+0x50 the list, b58 bit 0 valid, w268 the triangles),
//     b[SR+0x69f] the mesh kind, w[SR+0x6a4] the mesh-task count, [SR+8] S (+0x18 the meshes) (file + load);
//   b[ctx+0x5c] bit 5 (= !(K+0x18 bit 32) && !(P+0xa bit 2), 0x800855b8..): lists allowed;
//   a1+0xd8 the command buffer (game logic).
//
// The rules (C): inst = h > 1 ? h : 1 (csinc hi). With h <= 1, a valid list and ctx bit 5: cmd+0x10 = 1, the list is
// called. Else kind 0: f_8029fef0(S.q18[L], a1 + 8, 0, its h34, inst, 0) (instances inst, base instance 0); kind 2:
// [[g_84cae7a0]](cmd, 0, (w6a4 + 31) >> 5); kind 1: the same with w6a4. The triangle count is the list's w268 in
// every case (0x80087618..0x80087624).
#pragma once

#include <cstdint>

#include "port/rjr_types.h"

namespace hr::port {

/// HOOK [[g_84cadab0]] (0x80087614), or its inline copy 0x80088590.. when w[[g_84ca2dd8]] != 0: cmd+0x10 = 1 is
/// stored first (0x800875f4); calls the precompiled list at &list+0x50 (count 1)
void hook_rjr_call_list(uint64_t cmd, const uint64_t* list_handle);

/// HOOK [[g_84cae7a0]] (0x80088a30 / 0x8008947c): the mesh-task draw (cmd, 0, count)
void hook_rjr_draw_mesh_tasks(uint64_t cmd, uint32_t first, uint32_t count);

/// The whole-mesh path; returns the triangles counted (w22)
int32_t rjr_whole_mesh(const RjrCtx& ctx, const RjrItem& si, uint32_t L);

}  // namespace hr::port

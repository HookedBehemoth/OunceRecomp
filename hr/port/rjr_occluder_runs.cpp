// Verified against 0x80087e14 .. 0x80088258, 0x8008825c .. 0x80088298, 0x8008831c .. 0x80088368, 0x80088a38 .. 0x800890e0, 0x800890e4 .. 0x800893b4, 0x800893c8 .. 0x800893dc, 0x80089484 .. 0x800894e4 by line on 2026-11-27: 0 deviations fixed
// (notes: the header)
#include "port/rjr_occluder_runs.h"

#include "port/rjr_submesh_draw.h"

namespace hr::port {

int32_t rjr_occluder_runs(const RjrCtx& ctx, const CullVolume& volume, const CcsShapeEntry& entry, uint32_t L) {
    const CcsMesh* meshes = entry.q00->q18;                   // 0x80087e08
    const CcsMesh& mesh = meshes[L];                          // x25 (0x80087e0c)
    const CcsOccluder& O = *ctx.qe8;
    const CullBox* boxes = entry.q40;                         // 0x80087e14
    for (uint32_t l = 0; l < L; l++) boxes += meshes[l].h34;  // 0x80087e28 (lsl #5)
    const int32_t n = mesh.h34;                               // 0x80087e40
    if (n == 0) return 0;                                     // 0x80087e44 -> 0x800885e8
    const int32_t thr = ctx.w54;                              // [sp+0x15c] -> [sp+0x3c]
    const uint64_t cmd = ctx.q28->q0d8;
    int32_t tris = 0;
    int32_t i = 0;
    do {
        // 0x80087e6c: x23 = i, w24 = i + 1
        int32_t e = i + 1;
        bool draw = false;
        if (cull_frustum_aabb(volume, boxes[(int64_t)i])) {                       // 0x80087e88
            if (mesh.q00[(int64_t)i].w04 < thr) draw = true;                       // 0x80087eac b.lt
            else draw = !ccs_submesh_occluded(O, boxes[(int64_t)i]);              // 0x800881ac w8 == 1: skip
        }
        if (draw) {
            // 0x800881b0: the extension while e < n
            while (e < n) {                                                       // 0x800881b8 / 0x80088b40
                const int64_t j = e;                                              // x24
                if (!cull_frustum_aabb(volume, boxes[j])) break;                  // 0x80088a64 -> 0x800890d4
                if (!(thr > mesh.q00[j].w04)) {                                   // 0x80088a7c b.gt: no test
                    if (ccs_submesh_occluded(O, boxes[j])) break;                 // 0x800890cc
                }
                e = e + 1;                                                        // 0x80088b3c (0x800893b0: e = n)
            }
            // 0x800881bc: [i, e)
            tris = rjr_mesh_draw_tris(mesh, cmd, i, e - i, 1, 1) + tris;          // 0x80088220, 0x80088244
            e = e + 1;                                                            // 0x8008822c
        }
        i = e;                                                                    // 0x80088248
    } while (i < n);                                                              // 0x80088254
    return tris;
}

}  // namespace hr::port

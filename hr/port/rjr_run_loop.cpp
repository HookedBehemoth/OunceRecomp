// Verified against 0x80088374 .. 0x80088454, 0x80087dc4 .. 0x80087e10, 0x80088458 .. 0x8008845c by line on 2026-11-27: 0 deviations fixed
// (notes: the header)
#include "port/rjr_run_loop.h"

#include "port/rjr_submesh_draw.h"

namespace hr::port {

int32_t rjr_run_loop(const RjrCtx& ctx, const CullVolume& volume, const CcsShapeEntry& entry, uint32_t L) {
    const CcsMesh& mesh = entry.q00->q18[L];                  // x25 (0x80087e0c)
    const uint64_t cmd = ctx.q28->q0d8;
    CullSubmeshCursor c;                                      // 0x80088374..0x80088388
    c.w00 = 0, c.w04 = -1, c.w08 = 0, c.w0c = 0, c.w10 = 0;
    int32_t tris = 0;                                         // 0x80088390
    while (cull_submesh_next_visible(entry, c, volume, (int32_t)L)) {   // 0x8008838c / 0x80088448
        tris = rjr_mesh_draw_tris(mesh, cmd, c.w08, c.w0c, 1, 1) + tris; // 0x80088408, 0x80088438
    }
    return tris;
}

}  // namespace hr::port

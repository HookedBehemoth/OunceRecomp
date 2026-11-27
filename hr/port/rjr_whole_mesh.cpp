// Verified against 0x800875c0 .. 0x80087624, 0x80088468 .. 0x800884a0, 0x80088590 .. 0x800885e4, 0x80088a08 .. 0x80088a34, 0x80089458 .. 0x80089480 by line on 2026-11-27: 0 deviations fixed
// (notes: the header)
#include "port/rjr_whole_mesh.h"

#include "port/rjr_submesh_draw.h"

namespace hr::port {

int32_t rjr_whole_mesh(const RjrCtx& ctx, const RjrItem& si, uint32_t L) {
    const RjrShapeRes& sr = *si.q68;                          // x22 (0x800875a8)
    const uint64_t cmd = ctx.q28->q0d8;
    const uint32_t h = si.h5c;                                // 0x800875c0
    const int32_t inst = (int32_t)(h > 1 ? h : 1);            // csinc w4, w8, wzr, hi
    bool listed = false;
    if (!(h > 1)) {                                           // 0x800875cc b.hi
        const RjrDrawList& list = sr.q638[L];                 // 0x800875d8
        if ((list.b58 & 1) && (ctx.w5c >> 5 & 1)) {           // 0x800875e0, 0x800875e8
            hook_rjr_call_list(cmd, &list.q50);               // 0x800875f4..0x80087614
            listed = true;
        }
    }
    if (!listed) {
        const uint8_t kind = sr.b69f;                         // 0x80088468
        if (kind == 0) {
            const CcsMesh& mesh = sr.q08->q18[L];             // 0x80088488
            rjr_mesh_draw(mesh, cmd, 0, mesh.h34, inst, 0);   // 0x80088490
        } else if (kind == 2) {
            hook_rjr_draw_mesh_tasks(cmd, 0, (sr.w6a4 + 0x1f) >> 5);   // 0x80088a30
        } else if (kind == 1) {
            hook_rjr_draw_mesh_tasks(cmd, 0, sr.w6a4);        // 0x8008947c
        }
    }
    return sr.q638[L].w268;                                   // 0x80087624
}

}  // namespace hr::port

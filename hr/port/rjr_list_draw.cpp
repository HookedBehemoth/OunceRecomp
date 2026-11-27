// Verified against 0x80087740 .. 0x8008780c, 0x80088610 .. 0x800886c4, 0x80088640 .. 0x80088654 by line on 2026-11-27: 0 deviations fixed
// (notes: the header)
#include "port/rjr_list_draw.h"

#include "port/rjr_run_intersect.h"
#include "port/rjr_submesh_draw.h"

namespace hr::port {

int32_t rjr_list_draw(const RjrCtx& ctx, const RjrSubmeshList& lr, const RjrShapeRes& sr, uint32_t L) {
    const CcsFshp& S = *sr.q08;                               // 0x80087748
    const uint64_t cmd = ctx.q28->q0d8;                       // the holder a1 + 8 (its +0xd0)
    const CcsRun* runs = lr.q00;                              // 0x80087750
    int32_t tris = 0;
    if (lr.q08 == nullptr) {
        if (runs->h02 == 0) return 0;                         // 0x8008775c -> 0x80088650
        for (const CcsRun* r = runs; r->h02 != 0; ++r) {      // 0x80087804 ldrh [x24], #6
            const CcsMesh& mesh = S.q18[r->h04];              // 0x80087778 umaddl w9, 0x38
            uint32_t f = 0;
            const int32_t n = rjr_range_index_count(mesh, r->h00, r->h02, &f);
            uint64_t addr[2] = {0, 0};                        // 0x80087798
            hook_ccs_buffer_address(mesh.q10, addr);          // 0x800877ac f_8002a5f0
            addr[0] = addr[0] + f;
            rjr_draw_elements_instanced(cmd, mesh.w24, mesh.w28, addr, n, (int32_t)mesh.w30, 1, 1);   // 0x800877e4
            tris = rjr_div3(n) + tris;                        // 0x80087800
        }
        return tris;
    }
    // 0x80088610
    const int32_t n = rjr_run_bound(S.b5b, S.q18[L].h34);
    if (!((uint64_t)((int64_t)n * 6) <= (uint64_t)ctx.w170)) return 0;   // 0x8008863c b.ls
    CcsRun* out = reinterpret_cast<CcsRun*>(ctx.q168);
    rjr_run_intersect(out, runs, lr.q08);                     // 0x80088674
    if (out->h02 == 0) return 0;                              // 0x8008867c
    for (const CcsRun* r = out; r->h02 != 0; ++r)             // 0x800886b8
        tris = rjr_mesh_draw_tris(S.q18[r->h04], cmd, r->h00, r->h02, 1, 1) + tris;   // 0x800886b4
    return tris;
}

}  // namespace hr::port

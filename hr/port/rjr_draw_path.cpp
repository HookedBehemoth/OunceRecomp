// Verified against 0x80087590 .. 0x80087624, 0x80087708 .. 0x8008773c, 0x80087dc4 .. 0x80087e10, 0x80088458 .. 0x8008845c, 0x80088534 .. 0x80088564, 0x800885e8 .. 0x8008860c by line on 2026-11-27: 0 deviations fixed
// (notes: the header)
#include "port/rjr_draw_path.h"

#include "port/rjr_list_draw.h"
#include "port/rjr_occluder_runs.h"
#include "port/rjr_run_loop.h"
#include "port/rjr_whole_mesh.h"

namespace hr::port {

bool rjr_draw_path(const RjrCtx& ctx, const RjrItem& si, uint32_t L, uint32_t w21, int32_t* tris) {
    uint32_t w8 = si.w54;                                                     // 0x80087594
    if (w21 & 8 & w8) {                                                       // 0x8008759c tst [sp+0x78]
        if (!(hook_rjr_occl_gating_a(si.q80, ctx.q28, ctx.b38, 0) & 1)) return false;   // 0x80088548
        w8 = si.w54;                                                          // 0x8008854c
    }
    if (w8 >> 5 & 1) {                                                        // 0x800875a4
        hook_rjr_occl_gating_b(&si, &ctx);                                    // 0x8008855c
        w8 = si.w54;                                                          // 0x80088560
    }
    const RjrShapeRes& sr = *si.q68;                                          // 0x800875a8
    const uint32_t w9 = w8 & w21;                                             // 0x800875ac
    if ((w9 & 0x51) == 0) {                                                   // 0x800875bc
        *tris = rjr_whole_mesh(ctx, si, L);
        return true;
    }
    if (w9 >> 4 & 1) {                                                        // 0x80087708
        hook_rjr_occl_gating_c(si.q80, ctx.q28, ctx.b38);                     // 0x800885fc
        *tris = sr.q638[L].w268;                                              // 0x80088600..0x80087624
        return true;
    }
    if ((w9 & 0x41) == 0) {                                                   // 0x80087714
        *tris = 0;                                                            // 0x800885e8
        return true;
    }
    if ((w9 >> 1 & 1) && si.q78 != nullptr) {                                 // 0x8008771c, 0x80087724
        const RjrSubmeshList& lr = si.q78[ctx.b38];                           // 0x80087730
        if ((int32_t)L == (int32_t)lr.b10) {                                  // 0x80087734 ldrsb; cmp w24
            *tris = rjr_list_draw(ctx, lr, sr, L);
            return true;
        }
    }
    // 0x80087dc4
    const bool no_occluder = ctx.qe8 == nullptr;                              // cset w10, eq
    const RjrView& view = ctx.q18->q18[ctx.b63];                              // 0x80087de8 (unclamped)
    const CcsShapeEntry& entry = si.q08->q100[si.h18];                        // 0x80087dfc
    if (!(w9 >> 7 & 1) || no_occluder)                                        // 0x80087dd0 -> 0x80088458; 0x80087e10
        *tris = rjr_run_loop(ctx, *view.v2f0, entry, L);
    else
        *tris = rjr_occluder_runs(ctx, *view.v2f0, entry, L);
    return true;
}

}  // namespace hr::port

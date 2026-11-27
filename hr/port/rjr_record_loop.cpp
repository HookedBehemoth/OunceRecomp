// Verified against 0x80087460 .. 0x800876e4, 0x800876e8 .. 0x80087704, 0x80087cb4 .. 0x80087dc0 (exit only), 0x800882b0 .. 0x80088308, 0x800884a4 .. 0x800884ac, 0x80088568 .. 0x8008858c by line on 2026-11-27: 0 deviations fixed
// (notes: the header)
#include "port/rjr_record_loop.h"

#include "port/rjr_draw_path.h"

namespace hr::port {

namespace {

// 0x80087640..0x800876dc: the block's dirty mark and bind
void block_tail(const RjrCtx& ctx, RjrBlockList* X, const RjrModel& M, uint32_t c0, uint32_t v, uint32_t b8) {
    if (X == nullptr) return;                                                 // 0x80087640
    if (M.q48 != 0) return;                                                   // 0x80087650
    const uint32_t w19 = c0 * v + b8;                                         // 0x80087664 madd
    uint32_t w9 = (uint32_t)X->h0c * X->b0f + w19;                            // 0x80087674
    w9 = w9 < X->w18 ? w9 : 0;                                                // 0x80087680 csel lo
    X->q20[(int64_t)(int32_t)w9] |= 1;                                        // 0x8008768c sxtw
    const uint64_t cmd = ctx.q28->q0d8;                                       // 0x80087690
    const uint64_t base = hook_rjr_block_address(&X->h50);                    // 0x800876a0
    const uint32_t w8 = (uint32_t)X->h0c * X->b0f + w19;                      // 0x800876ac
    hook_rjr_block_bind(cmd, base + ((uint64_t)w8 << 5));                     // 0x800876b0..0x800876d8
}

}  // namespace

void rjr_record_loop(RjrCtx& ctx, const RjrRecord* const* recs, int64_t first, int64_t end, uint32_t kmask, uint32_t w21,
                     const RjrGlobals& g) {
    int64_t i = first;
    if (i == end) return;                                                     // (the clone's entry test: the caller's)
    while (true) {
        const RjrRecord& rec = *recs[i];                                      // 0x8008746c
        if ((rec.w08 & kmask) == 0) {                                         // 0x80087478
            ++i;                                                              // 0x80087460
            if (i == end) return;                                             // 0x80087468
            continue;
        }
        const uint32_t h0e = rec.h0e;
        const uint32_t group = h0e >> 4 & 1;                                  // 0x80087484
        if ((int32_t)group != (int32_t)ctx.b5b) hook_rjr_state_group(ctx, rec, group);   // 0x8008748c
        uint32_t w20 = h0e & 0xf;                                             // 0x80087494
        if (ctx.w68 & rec.w08) {                                              // 0x8008749c
            if (h0e >> 10 & 1) w20 |= (ctx.w5c >> 13) & 0x40;                 // 0x80088568
            else w20 |= 0xffffff80u;                                          // 0x800884a8
        }
        if (ctx.b5a != (uint8_t)w20) hook_rjr_state_class(ctx, rec, w20);     // 0x800874a8
        const RjrItem& si = *rec.q10;                                         // 0x800874ac
        const uint32_t v = ctx.b38;                                           // 0x800874b0
        const RjrModel& M = *si.q08;
        RjrBlockList* X = M.q40_68[v];                                        // 0x800874c4
        const uint32_t c0 = M.vt1e8 == g.g_84ca30f8 ? M.hf4 : hook_rjr_block_count(&M);   // 0x800874d4 / 0x80088300
        const uint32_t b8 = si.h18;                                           // 0x800874e4
        if (X != nullptr && M.q48 == 0) hook_rjr_block_begin(ctx.q28->q0d8);  // 0x800874ec..0x80087524
        ++i;                                                                  // 0x80087528
        const uint32_t L = h0e >> 6 & 0xf;                                    // 0x80087540
        if (si.vt58 != g.g_84cb5dc0) {                                        // 0x80087554
            hook_rjr_item_draw(&si, &ctx, L, w21);                            // 0x800876f8
        } else if (L < (uint32_t)(si.h1e >> 4 & 0xf)) {                       // 0x80087564 b.hs: the tail
            const uint8_t mode = si.q68->b69e;                                // 0x8008756c
            if (mode != ctx.b3b) {                                            // 0x80087578
                ctx.b3b = mode;                                               // 0x800882b4
                hook_rjr_geometry_mode(ctx.q28->q0d8, mode);                  // 0x800882cc
                if (mode == 1 || (ctx.w5c & 0x4000))                          // 0x800882dc ccmp
                    ctx.w5c = (ctx.w5c & 0xffffbfffu) | (mode == 1 ? 0x4000u : 0u);   // 0x800882f8
            }
            if (hook_rjr_draw_material_bind(&ctx, &si, 0) & 1) {              // 0x8008758c / 0x80087590
                int32_t tris = 0;
                if (rjr_draw_path(ctx, si, L, w21, &tris)) ctx.w50 = ctx.w50 + tris;   // 0x80087628..0x8008763c
            }
        }
        block_tail(ctx, X, M, c0, v, b8);                                     // 0x80087640 / 0x800876fc
        if (i == end) return;                                                 // 0x800876dc (x28 == x22: 0x80086694)
    }
}

}  // namespace hr::port

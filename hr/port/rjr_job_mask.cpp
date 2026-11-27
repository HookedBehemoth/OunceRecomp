// Verified against 0x80085bac .. 0x80085d68, 0x80086c58, 0x80086fe8, 0x80086f68 .. 0x80086fb8, 0x800865a8 .. 0x800865b4, 0x800865e8, 0x80087000, 0x800873cc .. 0x800873e0, 0x80086634 .. 0x80086690 by line on 2026-11-27: 0 deviations fixed
// (notes: the header)
#include "port/rjr_job_mask.h"

namespace hr::port {

RjrJobMask rjr_job_mask(RjrCtx& ctx, RjrPass& P, const RjrKey& K, const RjrQueue& Q, const RjrMaskGlobals& g) {
    const uint64_t x20 = ctx.q00;
    uint32_t w22;
    if (P.h0c >> 5 & 1) {                                                     // 0x80085bb4
        w22 = 0;                                                              // 0x80086c58
    } else {
        const uint32_t w8 = (x20 >> 29 & 1) ? 0x80u : 0xc1u;                  // 0x80085bb8 / 0x80086fe8
        w22 = (uint32_t)ctx.b63 == (uint32_t)(int32_t)P.b0b ? (w8 | 2) : w8;  // 0x80085bd0 (ldrb vs ldrsb)
    }
    const uint64_t cmd = ctx.q28->q0d8;
    hook_rjr_side_a(cmd, P.f560);                                             // 0x80085be8
    hook_rjr_side_b(cmd, P.f564);                                             // 0x80085c00
    const uint64_t bit30 = x20 & 0x40000000u;                                 // 0x80085c04
    const uint32_t w23 = (x20 >> 30 & 1) ? 8u : 0u;                           // 0x80085c08 / 0x80086f68
    uint32_t w8 = (uint8_t)P.b0e;                                             // 0x80085c10
    if (bit30 && w8 == 0xff) {                                                // 0x80086f70
        w8 = K.w08;                                                           // 0x80086f78
        P.b0e = (int8_t)(uint8_t)w8;                                          // 0x80086f7c
    }
    uint64_t x24 = 0;
    if ((int32_t)K.w08 == (int32_t)(int8_t)(uint8_t)w8)                       // 0x80085c1c sxtb
        x24 = (x20 & 0x80000000u) >> 30;                                      // 0x80086f84
    const uint32_t p6 = P.h0c >> 6 & 1;                                       // 0x80085c38
    const uint32_t w27 = p6 & (uint32_t)(x20 >> 24 & 1);                      // 0x80085c3c
    const uint32_t w19 = p6 & (uint32_t)(x20 >> 25 & 1);                      // 0x80085c48
    const uint32_t w28 = (uint32_t)(x20 >> 26 & 1) & ((uint32_t)P.h0c >> 7);  // 0x80085c58
    ctx.w5c = (ctx.w5c & 0xfff8ffffu) | (w27 ? 0x10000u : 0u) | ((w19 ? 0x20000u : 0u) | (w28 ? 0x40000u : 0u));   // 0x80085c78
    uint64_t x25 = 0;
    if (x20 >> 23 & 1) {                                                      // 0x80085c7c
        if (P.b0a & 1) x25 = 0x10;                                            // 0x80087000
        else x25 = (uint64_t)(Q.b08 & 1) << 4;                                // 0x80085c8c
    }
    uint64_t x8;
    if (K.vt50_10 == g.g_84cb5da8) x8 = 0;                                    // 0x80085cac
    else if (K.vt50_10 == g.g_84ca9d48) x8 = 1;                               // 0x80086f9c
    else x8 = hook_rjr_key_object(&K) & 1;                                    // 0x800873d4
    const uint64_t x9 = K.w0c != 0xffff ? 4 : 0;                              // 0x80085cbc / 0x80086fa8
    RjrJobMask m;
    m.w21 = w22 | w23;                                                        // 0x80085cd8
    uint64_t x10 = x24 | ((x20 >> 30) & 8);                                   // 0x80085d04
    x10 |= (w19 & 1) ? 0x20 : 0;
    x10 |= (w27 & 1) ? 0x40 : 0;
    x10 = x10 | (((w28 & 1) ? 0x80 : 0) | x25);                               // 0x80085d18
    m.mask = (uint32_t)(x10 | (x9 | x8));                                     // 0x80085d1c
    return m;
}

void rjr_job_dispatch(RjrCtx& ctx, const RjrKey& K, const RjrQueue& Q, const RjrRange& range, const RjrJobMask& m,
                      const RjrGlobals& g) {
    const int32_t start = range.w00;                                          // 0x80085d30
    int32_t count = range.w04;
    const RjrRecord* const* recs = Q.q20 + (int64_t)start;                    // 0x80085d38
    if (count == -1) count = (int32_t)((uint32_t)Q.w2c - (uint32_t)start);    // 0x80086fb4
    const uint32_t kmask = K.w00;                                             // 0x80085d50
    if (m.mask == 0x40) {                                                     // 0x80086634
        if (count < 1) return;                                                // 0x80086640
        rjr_record_loop(ctx, recs, 0, (int64_t)(uint32_t)count, kmask, m.w21, g);   // 0x8008664c..0x80086668
        return;
    }
    hook_rjr_job_clone(m.mask, recs, count, &ctx, kmask, K.w0c, m.w21);       // 0x800865a8 / 0x80085d6c / 0x80086690
}

}  // namespace hr::port

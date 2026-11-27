// Verified against 0x80521420 .. 0x805215ac, 0x80b96390 .. 0x80b9651c by line on 2026-11-27: 0 deviations fixed
// The local depth shadow's casters' list (header: hr/port/lds_casters_add.h). Addresses are f_80521420's; f_80b96390
// is the same body from 0x80b963cc on (the gate differs, the blocks are the same instruction for instruction).
#include "port/lds_casters_add.h"

namespace hr::port {

namespace {

/// 0x80521460..0x8052158c: the body after the gate
uint32_t casters_add(CcsLds& sb, const CcsM80Model& model, uint32_t bit) {
    const uint32_t n = model.h24;                                          // 0x80521460 ldrh
    if (n == 0) return 0;                                                  // cbz -> 0x80521588
    const uint32_t mask = (1u << (bit & 31)) & 0xffffu;                    // 0x80521480 lsl w8, w23, w2; and
    bool any = false;                                                      // w27
    for (uint32_t k = 0; k != n; k++) {                                    // x22
        const CcsM80Shape* shape = hook_model_shape_get(model, model.q30[k]); // 0x80521488..0x8052149c blr [[model]+0x1f0]
        const CcsMaterial& mat = model.q38->q08[shape->h1a];              // 0x805214a0..0x805214ac umaddl 0x14
        if (!(mat.h0e & mask)) continue;                                   // 0x805214b4 tst; b.eq -> 0x805214cc
        const int32_t idx = sb.wb48++;                                     // 0x805214c0 ldadd
        if (!(idx < 0x2000)) continue;                                     // 0x805214c4 cmp; b.lt (signed)
        const CcsRecordPool& pool = *sb.qb40;                              // 0x805214dc
        any = true;                                                        // 0x805214e0 w27 = 1
        const int32_t i = (uint32_t)idx < pool.w08 ? idx : 0;             // 0x805214ec cmp; csel lo
        CcsShapeRecord& rec = pool.q10[i];                                 // 0x805214f8 smaddl 0x18
        rec.q10 = shape;                                                   // 0x805214fc
        rec.w08 = 0xffffffffu;                                             // 0x80521500
        rec.h0c = 0;                                                       // 0x80521504
        rec.q00 = 0;                                                       // 0x80521508
        const CcsMaterial& own = shape->q08->q38->q08[shape->h1a];       // 0x8052150c..0x80521528
        rec.h0c = 0;                                                       // 0x8052152c
        rec.h0e = (uint16_t)((own.b10 & 0xfu) | ((uint32_t)(shape->h1e >> 2) & 1u) << 4);   // and; bfi #4, #1
        CcsRecordList& list = *sb.qb28;                                    // 0x8052153c
        const int32_t j = list.w2c++;                                      // 0x80521548 ldadd
        list.q20[j] = &rec;                                                // 0x8052154c str sxtw
        // (0x80521550: after the last shape this branches straight to 0x80521564, the same as the loop's end with
        // w27 = 1)
    }
    if (!any) return 0;                                                    // 0x80521560 tbz w27 -> 0x80521588
    const int32_t j = sb.wb30++;                                           // 0x8052156c ldadd
    if (j < sb.wb34) sb.qb38[j] = &model;                                  // 0x80521574 cmp; b.ge; str
    // (0x8052158c: ldr wzr, [sb+0xb48], a load without a use)
    return 1;
}

}  // namespace

uint32_t lds_casters_add_a(CcsLds& sb, const CcsM80Model& model, uint32_t bit) {
    if (!(sb.bbfc & 1) && !(sb.bbfd & 1)) return 0;                        // 0x80521440..0x8052145c
    return casters_add(sb, model, bit);
}

uint32_t lds_casters_add_b(CcsLds& sb, const CcsM80Model& model, uint32_t bit) {
    if (sb.bbfe != 1) return 0;                                            // 0x80b963b4..0x80b963c0
    if (sb.bbff & 1) return 0;                                             // 0x80b963c4..0x80b963c8
    return casters_add(sb, model, bit);
}

}  // namespace hr::port

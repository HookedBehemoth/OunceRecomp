// Verified against 0x8051a860 .. 0x8051a994 by line on 2026-11-27: 0 deviations fixed
// [scene+0xb08]'s shape list (header: hr/port/scene_b08_shapes_add.h).
#include "port/scene_b08_shapes_add.h"

namespace hr::port {

uint32_t scene_b08_shapes_add(CcsSceneB08& o, const CcsM80Model& model) {
    const uint32_t n = model.h24;                                          // 0x8051a880 ldrh
    if (n == 0) return 0;                                                  // cbz -> 0x8051a990 (w22 = 0)
    const uint32_t lod = (uint32_t)(model.q40->b64 & 0xf) << 6;            // 0x8051a888, 0x8051a8ac ubfiz #6, #4
    uint32_t any = 0;                                                      // w22
    for (uint32_t k = 0; k != n; k++) {                                    // x21 (byte offset 2k)
        const CcsM80Shape* shape = hook_model_shape_get(model, model.q30[k]); // 0x8051a8b4..0x8051a8c8 blr
        const CcsMaterial& mat = model.q38->q08[shape->h1a];              // 0x8051a8cc..0x8051a8d8
        if (!(mat.h0e >> 5 & 1)) continue;                                 // 0x8051a8e0 tbz #5
        const CcsRecordPool& pool = *o.q10;                                // 0x8051a8e4
        any = 1;                                                           // 0x8051a8ec
        const uint32_t idx = o.w08++;                                      // 0x8051a8f0 ldadd
        const int32_t i = idx < pool.w08 ? (int32_t)idx : 0;              // 0x8051a8fc cmp; csel lo
        CcsShapeRecord& rec = pool.q10[i];                                 // 0x8051a904 smaddl 0x18
        rec.q10 = shape;                                                   // 0x8051a908
        rec.w08 = 0xffffffffu;                                             // 0x8051a90c
        rec.h0c = 0;                                                       // 0x8051a910
        rec.q00 = 0;                                                       // 0x8051a914
        const CcsMaterial& own = shape->q08->q38->q08[shape->h1a];       // 0x8051a918..0x8051a93c
        rec.h0c = 0;                                                       // 0x8051a940
        rec.h0e = (uint16_t)(((uint32_t)shape->h1e << 2 & 0x10u) | lod | (own.b10 & 0xfu));   // 0x8051a928..0x8051a94c
        CcsRecordList& list = *o.q18;                                      // 0x8051a950
        const int32_t j = list.w2c++;                                      // 0x8051a95c ldadd
        list.q20[j] = &rec;                                                // 0x8051a960 str sxtw
    }
    return any & 1;                                                        // 0x8051a970 and w0, w22, #1
}

}  // namespace hr::port

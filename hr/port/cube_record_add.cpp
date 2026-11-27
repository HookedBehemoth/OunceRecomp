// Verified against 0x8360aa50 .. 0x8360ab90 by line on 2026-11-27: 0 deviations fixed
// cull_cube_record_add (header: hr/port/cube_record_add.h). Blocks as `re fn 0x8360aa50` prints them.
#include "port/cube_record_add.h"

namespace hr::port {

int32_t cull_cube_record_add(CcsCubeSet& set, const CcsShape& shape, uint32_t mask, uint32_t lod,
                             const CcsCubeGlobals& g) {
    // B0
    const int32_t old = *set.q208;                                      // ldadd w9 (1), w8, [x8]
    *set.q208 = (int32_t)((uint32_t)old + 1u);
    CcsRecordBuffer& buf = *set.q210;
    const int32_t cap = buf.w08;
    if (cap <= old) return -1;                                          // b.le -> B5
    // B1
    const int32_t idx = (uint32_t)old < (uint32_t)cap ? old : 0;        // csel lo
    CcsShadowRecord* rec = buf.q10 + (int64_t)idx;                      // smaddl ·0x18
    const uint64_t h22 = shape.h22;
    int32_t key;
    if (shape.q00->vf60 == g.g_84cb5d88) key = shape.q68->w1f8;         // B2
    else key = hook_ccs_shape_key(shape, 7);                            // B6
    // B3
    const uint32_t b20 = shape.b20;
    rec->q10 = &shape;
    rec->w08 = mask;
    rec->h0c = 0;
    const uint32_t mid = b20 | (uint32_t)key << 8;                      // orr w8, w11, w8, lsl #8
    rec->q00 = h22 << 48 | (uint64_t)mid << 12;                         // orr x8, x10, x8, lsl #12
    const uint8_t* mat = shape.q08->q38->q08;
    uint32_t h = ((uint32_t)shape.h1e << 2) & 0x10u;
    h = (h & ~0x3c0u) | (lod & 0xfu) << 6;                              // bfi w8, w3, #6, #4
    const uint8_t nib = mat[(uint64_t)shape.h1a * 0x14 + 0x10];         // umaddl
    h = (h & ~0xfu) | (nib & 0xfu);                                     // bfxil w8, w10, #0, #4
    rec->h0e = (uint16_t)h;
    const uint8_t nib2 = shape.q08->q38->q08[(uint64_t)shape.h1a * 0x14 + 0x10];   // reloaded
    const uint32_t sel = (nib2 & 6) != 0;                               // cset ne
    CcsKeyList& L = *set.q218[sel];
    CcsShadowRecord** entries = L.q20;
    const int32_t slot = L.w2c;                                         // ldadd
    L.w2c = (int32_t)((uint32_t)slot + 1u);
    entries[(int64_t)slot] = rec;                                       // str x9, [x11, w10, sxtw #3]
    return (int32_t)sel;                                                // B4
}

}  // namespace hr::port

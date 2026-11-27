// Verified (see normalmap_draw.h) by line on 2026-11-27.
// tera_normalmap_draw 0x809f1e80 (880): the uniform block values and slot choice only (0x809f1ed8..0x809f1ee0,
// 0x809f2138..0x809f218c, the six slot selections); see normalmap_draw.h for the rest. Exactness: ucvtf, then fdiv /
// fsub / fmul / fmul / fdiv in the code's order, no fusing.
#include "port/terrain/normalmap_draw.h"

namespace hr::port::terrain {

TeraNormalmapBlocks tera_normalmap_blocks(float s, uint16_t output_w, uint16_t input_w) {
    const uint32_t ow = output_w > 1u ? output_w : 1u;                  // cmp w8, #1; csinc w28, w8, wzr, hi
    const uint32_t iw = input_w > 1u ? input_w : 1u;                    // csinc w8, w8, wzr, hi
    const float fo = (float)ow;                                         // ucvtf s0, w28
    const float fi = (float)iw;                                         // ucvtf s1, w8
    const float r = fo / fi;                                            // fdiv s0, s0, s1
    float off = 1.0f - r;                                               // fsub s3, s2, s0
    const float sn = s * fi;                                            // fmul s0, s8, s1
    off = off * 0.5f;                                                   // fmul s3, s3, s4
    const float k = 1.0f / sn;                                          // fdiv s0, s2, s0
    TeraNormalmapBlocks b{};
    b.block[0][0] = b.block[0][1] = 1.0f;                               // stp x8 (1, 1), xzr, [sp, #0x28]
    b.block[1][0] = b.block[1][1] = r;                                  // stp s0, s0, [sp, #0x18]
    b.block[1][2] = b.block[1][3] = off;                                // stp s3, s3, [sp, #0x20]
    b.block[4][1] = fi;                                                 // str wzr, [sp, #0x48]; stp s1, s0, [sp, #0x4c]
    b.block[4][2] = k;                                                  // str wzr, [sp, #0x54]
    for (float& v : b.block[5]) v = 1.0f;                               // stp x8, x8, [sp, #0x38]
    return b;                                                           // blocks 2 / 3: zeros (0x809f2a08 / 0x809f2148)
}

uint32_t tera_normalmap_block_slot_offset(uint32_t block_count, uint32_t block) {
    return block_count > block ? 0x10u * block : 0u;                    // cmp w8, #k; csel hi (block 0: offset 0 always; block 1: cset; ubfiz)
}

}  // namespace hr::port::terrain

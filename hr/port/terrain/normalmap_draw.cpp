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

// ---- the pass (UNVERIFIED) ------------------------------------------------------------------------------------------

void tera_normalmap_pass(const TeraNormalmapPassInput& in, TeraNormalmapPassHooks& h) {
    const uint32_t out_w = in.output_w > 1u ? in.output_w : 1u;                  // csinc w28 (0x809f1ee0)
    void* target = in.output;                                                    // x21
    if (in.format_flag == 1) {                                                   // 0x809f1ee4
        TeraNormalmapTargetDesc d;
        d.width = d.height = out_w;
        target = h.alloc_target(d);                                              // 0x809f26e0
    }
    h.set_target(target);                                                        // 0x809f1f48
    h.bind_program();                                                            // 0x809f1f68
    h.bind_input(in.input);                                                      // 0x809f2130
    const TeraNormalmapBlocks b = tera_normalmap_blocks(in.s, in.output_w, in.input_w);
    for (uint32_t k : kTeraNormalmapBlockOrder) {                                // 0x809f2198.., one per block
        const int32_t w = in.slot_words[tera_normalmap_block_slot_offset(in.block_count, k) / 4];
        if (w != -1) h.update_block(k, w, b.block[k]);
    }
    h.draw_quad();                                                               // 0x809f23d8..0x809f2504
    h.unbind();                                                                  // 0x809f2514
    if ((in.format_flag & 1) || !(in.g_aa8 & 1)) {                             // 0x809f2520
        if (in.output_levels != 1) {                                             // b[output +0x49] (0x809f2534)
            h.barrier((in.device_flags & 2) ? 0x19bu : 0x9bu);
            h.build_mips(target);                                                // 0x809f257c
        }
        if (in.format_flag != 0) {                                               // 0x809f2580
            h.copy_target(target, in.output);                                    // 0x809f2774
            h.free_target(target);                                               // 0x809f2788
        }
    }
}

uint32_t tera_mip_levels(uint16_t w, uint16_t h, uint16_t d, uint8_t levels, uint16_t type, TeraMipLevel* out) {
    if (levels < 2) return 0;                                                    // 0x809f13d0
    uint32_t n = 0;
    for (uint32_t l = 1; l != levels; l++) {
        uint32_t lw = (uint32_t)w >> (l & 31);
        if (lw < 2) lw = 1;
        uint32_t lh = type != 3 ? 1u : h;
        const uint32_t hs = (uint32_t)h >> (l & 31);
        if (lh <= hs) lh = hs;
        const bool array = type < 10 && ((1u << (type & 31)) & 0x350u);
        uint32_t layers = array ? d : 1u;
        const uint32_t ds = (uint32_t)d >> (l & 31);
        if (layers <= ds) layers = ds;
        out[n++] = {l, lw, lh, layers, (float)(l - 1)};
    }
    return n;
}

}  // namespace hr::port::terrain

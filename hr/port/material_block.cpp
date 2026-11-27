// The material block writer (material_block.h).
#include "port/material_block.h"

#include <cstring>

#include "port/param_convert.h"
#include "port/param_copy_plain.h"

namespace hr::port {

namespace {

/// clz w
uint32_t clz32(uint32_t v) {
    uint32_t n = 0;
    while (n < 32 && !(v & (0x80000000u >> n))) n++;
    return n;
}

}  // namespace

void ubo_param_dirty_write(const Material& mat, uint8_t* dst, const uint32_t* copy_mask) {
    const MatShading* m = mat.q00;                                    // ldr x8, [x0]           0x814f2ca4
    const MatParamTable* const* t = m->q10;                           // ldr x9, [x8, #0x10]    0x814f2cac
    if (!t) return;                                                   // cbz                    0x814f2cb0
    const MatParamTable* x = *t;                                      // ldr x9, [x9]           0x814f2cb4
    if (!x) return;                                                   // cbz                    0x814f2cb8
    const uint32_t count = x->h4a_count;                              // ldrh w9, [x9, #0x4a]   0x814f2cbc
    if (!count) return;                                               // cbz                    0x814f2cc0
    const uint32_t* shared = m->q80_mask;                             // ldr x10, [x8, #0x80]   0x814f2cc4
    const uint64_t words = ((uint64_t)count + 0x1f) >> 5;             // add; lsr #5            0x814f2cc8, 0x814f2ce4
    for (uint64_t j = 0; j != words; j++) {                           // B4 / B5                0x814f2d00..0x814f2d20
        uint32_t bits = copy_mask[j] | shared[j];                     // orr w25, w9, w8        0x814f2d1c
        if (!bits) continue;
        const uint64_t top = 0x1f | j << 5;                           // orr x19, x8, x22, lsl #5  0x814f2d28
        for (;;) {                                                    // B8                     0x814f2d60
            const MatShading* mm = mat.q00;                           // ldr x9, [x21]
            const uint32_t lead = clz32(bits);                        // clz w23, w25
            const uint64_t i = top - lead;                            // sub x8, x19, x23
            const int64_t off = mm->q60_dst[i];                       // ldrsw x24, [x10, x8, lsl #2]  0x814f2d78
            const MatParamRecord& rec = (*mm->q10)->q20_records[i];   // madd x8, x8, #0x18, x9  0x814f2d80
            const uint8_t* src = mat.q48_values + rec.h10_src;        // ldr x9, [x21, #0x48]; ldrh w10, [x8, #0x10]
            if (!rec.q00_convert) {                                   // cbz x11                0x814f2d90
                param_copy_plain(rec.b12_type, dst + off, src);       // bl f_814ebae0          0x814f2d4c
            } else {
                uint8_t tmp[0x80];                                    // sp+0x20 (the frame has 0x40 bytes up to x29)
                const uint32_t ret = param_convert_call(rec.q00_convert, tmp, src, &rec, mat.q68);   // blr x11  0x814f2da4
                // add x8, x28(0xc0000000), x0, lsl #30; asr x8, #30; and #~3 (0x814f2da8..0x814f2db8): (ret + 3) & ~3
                const uint64_t sum = 0xc0000000ull + ((uint64_t)ret << 30);
                const uint64_t n = (uint64_t)((int64_t)sum >> 30) & ~3ull;
                std::memcpy(dst + off, tmp, n);                       // bl memcpy              0x814f2dbc
            }
            const uint32_t bit = 0x80000000u >> lead;                 // lsr w8, w27, w23
            const bool last = bit == bits;                            // cmp w8, w25
            bits ^= bit;                                              // eor w25, w8, w25
            if (last) break;                                          // b.eq B4 / b.ne B8
        }
    }
}

void ubo_material_copy_write(Material& mat, uint32_t copy) {
    if (!mat.q60) return;                                             // ldr x8, [x0, #0x60]; cbz  0x8009b7c4
    param_dirty_spread(mat.s10);                                      // bl f_814f1400(mat + 0x10)  0x8009b7d8
    const uint32_t bit = 1u << (copy & 31);                           // lsl w22, w8, w20       0x8009b7e0
    if (!(bit & mat.s10.b1d_copy_dirty) && mat.q00->ha4 == 0) return; // 0x8009b7e4..0x8009b7f8
    const int32_t c = (int32_t)copy;                                  // sxtw x21, w20
    const MatBuffer& buf = mat.q40_buffers[c];                        // smaddl x0, w20, #0x48, x8  0x8009b808
    uint8_t* dst = hook_nvn_buffer_map(buf.q08_nvn);                  // bl f_800a8df0          0x8009b80c
    mat.s10.b1d_copy_dirty = (uint8_t)(mat.s10.b1d_copy_dirty & ~bit);   // bic; strb [x19, #0x2d]  0x8009b820, 0x8009b828
    const int32_t words = mat.s10.w14_words;                          // ldr w9, [x19, #0x24]   0x8009b814
    uint32_t* mask = mat.s10.q08_copies + (int64_t)(int32_t)((uint32_t)words * (uint32_t)c);   // mul; add x2, x8, w9, sxtw #2  0x8009b830
    ubo_param_dirty_write(mat, dst, mask);                            // bl                     0x8009b834
    const int32_t w = mat.s10.w14_words;                              // ldr w8, [x19, #0x24]   0x8009b838
    if (w >= 1)                                                       // cmp #1; b.lt           0x8009b83c
        std::memset(mat.s10.q08_copies + (int64_t)(int32_t)((uint32_t)w * (uint32_t)c), 0, (uint64_t)(uint32_t)w << 2);   // 0x8009b858
    // f_800a9510(buffer, 0, mat+0x60): nvnBufferFlushMappedRange only for b+0x01 bit 1 (0x800a9510..0x800a952c)
    if (buf.b01 & 2) hook_nvn_buffer_flush_mapped_range(buf.q08_nvn, 0, mat.q60);   // bl 0x8009b870
    // b f_80021a00 (0x8009b88c): ret
}

}  // namespace hr::port

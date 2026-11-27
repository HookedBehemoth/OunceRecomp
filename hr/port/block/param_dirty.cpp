// The material's dirty-mask spread and dirty-parameter write, 0x814f1400..0x814f2df0 in address order; the overview
// is in block/param_dirty.h.
#include "port/block/param_dirty.h"

#include <cstring>

#include "port/block/param_convert.h"

namespace hr::port::block {

namespace {

/// clz w
uint32_t clz32(uint32_t v) {
    uint32_t n = 0;
    while (n < 32 && !(v & (0x80000000u >> n))) n++;
    return n;
}

}  // namespace

// 0x814f1400..0x814f14b0
void ubo_param_dirty_spread(MaterialDirty& d) {
    uint8_t flags = d.flags;                                      // ldrb w8, [x0, #0x1c]
    if (!(flags & DirtyFlag::kSharedPending)) return;             // tbz w8, #0
    // cmp w9(+0x10), #2; ccmp w10(+0x18), #1, #8, ge; b.lt (0x814f1410..0x814f1418); cmp w9(+0x14), #1; b.lt
    if (d.copy_count >= 2 && d.unk_18 >= 1 && d.words >= 1) {
        for (int64_t i = 0; i < (int64_t)d.words; i++) {          // ldrsw x9, [x0, #0x14]  0x814f1448
            if (d.copy_count >= 1) {                              // 0x814f145c
                const uint32_t bits = d.shared[i];
                for (int32_t c = 0; c < d.copy_count; c++) {      // 0x814f146c..0x814f1490
                    const int32_t at = (int32_t)((uint32_t)d.words * (uint32_t)c + (uint32_t)i);   // madd w12, w12, w9, w8 (32-bit wrap)
                    d.copies[at] |= bits;
                }
            }
            d.shared[i] = 0;                                      // str wzr                0x814f1440
        }
        flags = d.flags;                                          // 0x814f149c: re-read
    }
    d.copy_dirty = kAllCopiesDirty;                               // 0x814f14a8
    d.flags = flags & (uint8_t)~DirtyFlag::kSharedPending;        // 0x814f14ac
}

// 0x814f2c80..0x814f2df0
void ubo_param_dirty_write(const Material& mat, uint8_t* dst, const uint32_t* copy_mask) {
    // 0x814f2ca4..0x814f2ce4: the table, the parameter count and the mask's word count
    const MaterialShading* m = mat.shading;                           // ldr x8, [x0]
    const ParamTable* const* t = m->table;                            // ldr x9, [x8, #0x10]
    if (!t) return;
    const ParamTable* x = *t;
    if (!x) return;
    const uint32_t count = x->count;                                  // ldrh w9, [x9, #0x4a]
    if (!count) return;
    const uint32_t* shared = m->shared_mask;                          // ldr x10, [x8, #0x80]
    const uint64_t words = ((uint64_t)count + 0x1f) >> 5;             // add; lsr #5
    // B4..B5 (0x814f2d00..0x814f2d20): per word, the copy's bits with the shading's
    for (uint64_t j = 0; j != words; j++) {
        uint32_t bits = copy_mask[j] | shared[j];                     // orr w25, w9, w8        0x814f2d1c
        if (!bits) continue;
        const uint64_t top = 0x1f | j << 5;                           // orr x19, x8, x22, lsl #5: the word's highest index
        // B8 (0x814f2d60..): the highest set bit first; the shading and the table re-read per parameter
        for (;;) {
            const MaterialShading* mm = mat.shading;                  // ldr x9, [x21]
            const uint32_t lead = clz32(bits);                        // clz w23, w25
            const uint64_t i = top - lead;                            // sub x8, x19, x23
            const int64_t off = mm->block_offsets[i];                 // ldrsw x24, [x10, x8, lsl #2]  0x814f2d78
            const ParamRecord& rec = (*mm->table)->records[i];        // madd x8, x8, #0x18, x9  0x814f2d80
            const uint8_t* src = mat.values + rec.value_offset;       // ldr x9, [x21, #0x48]; ldrh w10, [x8, #0x10]
            if (!rec.converter) {                                     // cbz x11                0x814f2d90
                ubo_param_copy_plain(rec.type, dst + off, src);       // bl                     0x814f2d4c
            } else {
                uint8_t tmp[0x80];                                    // sp+0x20 (the frame has 0x40 bytes up to x29)
                const uint32_t ret = call_param_converter(rec.converter, tmp, src, &rec, mat.unk_68);   // blr x11  0x814f2da4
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

}  // namespace hr::port::block

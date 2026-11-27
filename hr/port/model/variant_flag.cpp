// Verified against 0x80518e00 .. 0x80518f64 by line on 2026-11-27: 0 deviations fixed
#include "port/model/variant_flag.h"

namespace hr::port::model {

namespace {

/// The material's rebuild marks (0x80518e98.., 0x80518ed4.., 0x80518f40..)
void mark_changed(PassMaterialSet& set, int32_t material) {
    set.flags |= kMaterialSetRebuild;
    set.materials[(int64_t)material].flags |= MaterialFlag::kRebuild;   // smaddl w1, 0x14
}

}  // namespace

void model_variant_flag_set(PassMaterialSet& set, int32_t material, uint32_t flag, uint32_t value, int32_t view) {
    const uint32_t bit = 1u << (flag & 31);                                 // lsl w, w2
    // 0x80518e08..0x80518e38, 0x80518f28..0x80518f60: one view
    if (view != kAllViews) {
        const int32_t index = (int32_t)((uint32_t)material * set.view_count + (uint32_t)view);   // madd w (32-bit)
        MaterialViewEntry& e = set.views[(int64_t)index];                   // smaddl 0xc
        const uint32_t word = e.flags;
        const bool want = (value & 1) != 0;
        if (want == ((word & bit) != 0)) return;                            // cmp w12, w11; b.ne
        e.flags = want ? (word | bit) : (word & ~bit);                      // csel orr / bic
        mark_changed(set, material);
        return;
    }
    // 0x80518e40..0x80518f24: every view (the count re-read after each change)
    uint32_t count = set.view_count;
    if (count == 0) return;
    for (uint64_t v = 0; (uint32_t)v < count; v++) {                        // cmp w11, w10; b.lo
        const int64_t index = (int64_t)v + (int64_t)(int32_t)(count * (uint32_t)material);   // add x, w sxtw
        MaterialViewEntry& e = set.views[index];
        const uint32_t word = e.flags;
        if (value & 1) {                                                    // tbz w3, #0
            if (word & bit) continue;                                       // 0x80518f14 b.eq B11 when clear
            e.flags = word | bit;
        } else {
            if (!(word & bit)) continue;                                    // 0x80518e8c b.eq B9 when clear
            e.flags = word & ~bit;
        }
        mark_changed(set, material);
        count = set.view_count;                                             // 0x80518eb8 / 0x80518ef4 ldrb
    }
}

}  // namespace hr::port::model

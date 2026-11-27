// Verified against 0x8366d170 .. 0x8366d20c, 0x835b2190 .. 0x835b21e8 by line on 2026-11-27: 0 deviations fixed
// The visible list append and the per-view LOD nibble (header: hr/port/cull_visible.h)
#include "port/cull_visible.h"

namespace hr::port {

// cull_visible_list_add 0x8366d170..0x8366d20c
void cull_visible_list_add(VisibleList& list, const Instance& inst, int32_t view, uint32_t mask, uint8_t lod) {
    if (list.q08) {                                                       // 0x8366d174
        VisibleEntry& e = list.q08[(int64_t)list.w00];                    // 0x8366d180
        e.w1c = mask;
        e.b26 = lod;
        e.w20 = inst.w80;
        e.q00 = inst.q10;
        const uint32_t h88 = inst.h88;
        e.h24 = (uint16_t)((h88 >> 2 & 3) * (uint32_t)inst.h84 + (h88 & 3));   // 0x8366d1ac (madd)
        e.q08 = (inst.h86 & 0x200) ? inst.q90 : 0;                        // 0x8366d1c0
        e.q10 = inst.q08[(int64_t)view].q18;                              // 0x8366d1d4
        e.w18 = inst.q08[(int64_t)view].w28;                              // 0x8366d1e4
    }
    list.w00 = (int32_t)((int64_t)list.w00 + 1);                          // 0x8366d1fc (then a prefetch)
}

// f_835b2190 0x835b2190..0x835b21e8
void instance_lod_nibble_store(Instance& inst, uint8_t lod, uint32_t view, uint32_t parity) {
    const uint32_t sh = ((parity & 1) << 4) + (view << 2);                // 0x835b21a4 (ubfiz), 0x835b21a8
    const uint32_t m = 0xfu << (sh & 31);
    const uint32_t v = (uint32_t)(lod & 0xf) << (sh & 31);
    const uint32_t w = inst.w6c;
    if ((m & w) != v) {                                                   // 0x835b21c4
        inst.w6c = (w & ~m) | v;
        inst.h86 = (uint16_t)(inst.h86 | 0x20);
    }
}

}  // namespace hr::port

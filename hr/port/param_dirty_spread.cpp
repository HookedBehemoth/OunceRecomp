// f_814f1400 (param_dirty_spread.h)
#include "port/param_dirty_spread.h"

namespace hr::port {

void param_dirty_spread(MatDirty& d) {
    uint8_t flags = d.b1c_flags;                                  // ldrb w8, [x0, #0x1c]   0x814f1400
    if (!(flags & 1)) return;                                     // tbz w8, #0            0x814f1404
    // cmp w9(+0x10), #2; ccmp w10(+0x18), #1, #8, ge; b.lt (0x814f1410..0x814f1418); cmp w9(+0x14), #1; b.lt
    if (d.w10_copies >= 2 && d.w18 >= 1 && d.w14_words >= 1) {
        for (int64_t i = 0; i < (int64_t)d.w14_words; i++) {      // ldrsw x9, [x0, #0x14]  0x814f1448
            if (d.w10_copies >= 1) {                              // 0x814f145c
                const uint32_t bits = d.q00_shared[i];            // 0x814f1464
                for (int32_t c = 0; c < d.w10_copies; c++) {      // 0x814f146c..0x814f1490
                    const int32_t at = (int32_t)((uint32_t)d.w14_words * (uint32_t)c + (uint32_t)i);   // madd w12, w12, w9, w8 (32-bit wrap)
                    d.q08_copies[at] |= bits;
                }
            }
            d.q00_shared[i] = 0;                                  // str wzr                0x814f1440
        }
        flags = d.b1c_flags;                                      // 0x814f149c
    }
    d.b1d_copy_dirty = 0xff;                                      // 0x814f14a8
    d.b1c_flags = flags & 0xfe;                                   // 0x814f14ac
}

}  // namespace hr::port

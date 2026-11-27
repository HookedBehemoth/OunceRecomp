// f_814ebae0 (param_copy_plain.h)
#include "port/param_copy_plain.h"

#include <cstring>

namespace hr::port {

void param_copy_plain(uint8_t type, uint8_t* dst, const uint8_t* src) {
    const uint32_t t = type;                                   // ldrb w8, [x0, #0x12]   0x814ebaf4
    if (t <= 0xf) {                                            // cmp #0xf; b.hi        0x814ebb00
        std::memcpy(dst, src, (t & 3) * 4 + 4);                // ubfiz; add #4; b memcpy  0x814ebb08..0x814ebb28
        return;
    }
    if (t > 0x1b) return;                                      // cmp #0x1b; b.hi       0x814ebb2c
    const uint32_t u = t - 0x10;                               // sub w22               0x814ebb34
    const uint32_t n = (t & 3) * 4 + 4;                        // 0x814ebb38, 0x814ebb44
    std::memcpy(dst, src, n);                                  // 0x814ebb4c
    src += n;
    std::memcpy(dst + 0x10, src, n);                           // 0x814ebb60
    if (u < 4) return;                                         // cmp w22, #4; b.lo      0x814ebb64
    src += n;
    std::memcpy(dst + 0x20, src, n);                           // 0x814ebb7c
    if ((u & ~3u) == 4) return;                                // and; cmp #4; b.ne      0x814ebb80..0x814ebb88
    std::memcpy(dst + 0x30, src + n, n);                       // 0x814ebb9c..0x814ebbb8
}

}  // namespace hr::port

// A material float parameter set on a ModelUnit (material_param_set.h)
#include "port/material_param_set.h"

#include <cstring>

namespace hr::port {

void model_unit_material_param_set(MatModelUnit& mu, float value, int32_t material, int32_t param) {
    const uint32_t h = mu.h14;                                             // ldrh w8, [x0, #0x14]  0x80513400
    const uint32_t copies = ~(0xffffffffu << ((h >> 2) & 3));              // ubfx; lsl w8, w10(-1), w8; mvn
    mu.h14 = (uint16_t)((h & 0xfffffc7fu) | copies << 7);                  // and; orr lsl #7; strh  0x8051341c
    Material* mat = mu.q110_materials ? mu.q110_materials[material]        // ldr x8, [x8, w1, sxtw #3]  0x80513490
                                      : mu.q108_materials + material;      // add x8, x8, sxtw(w1) lsl #7 0x80513430
    const MatShading* m = mat->q00;                                        // ldr x10, [x8]
    const MatParamRecord* recs = (*m->q10)->q20_records;                   // 0x80513438..0x80513448
    if (m->q60_dst[param] >= 0) {                                          // ldr w10, [x10, w2, sxtw #2]; tbnz #31
        mat->s10.q00_shared[param >> 5] |= 1u << (param & 31);             // asr w12, w2, #5; lsl w10, w10, w2
        mat->s10.b1c_flags |= 1;                                           // 0x8051346c..0x80513474
    }
    std::memcpy(mat->q48_values + recs[param].h10_src, &value, 4);         // smaddl; ldrh +0x10; str s0  0x80513488
}

void model_unit_material_param_set_by_name(MatModelUnit& mu, float value, uint64_t name) {
    const int32_t n = hook_mu_material_count(mu);                          // blr [vt+0xc8]         0x809856cc
    if (n < 1) return;                                                     // cmp w0, #1; b.lt
    for (int32_t i = 0; i != n; i++) {                                     // 0x809856e0..0x8098572c
        const int32_t p = hook_mu_material_param_index(mu, i, name);       // blr [vt+0xe0]         0x809856fc
        if (p == -1) continue;                                             // cmn w0, #1; b.eq
        if (mu.vf128 == 0x80513400) model_unit_material_param_set(mu, value, i, p);   // blr [vt+0x128] 0x80985720
        else hook_mu_material_param_set_call(mu.vf128, value, mu, i, p);
    }
}

}  // namespace hr::port

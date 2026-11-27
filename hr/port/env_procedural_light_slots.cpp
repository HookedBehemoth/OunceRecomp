#include "port/env_procedural_light_slots.h"

#include <cmath>

#include "port/env_hooks.h"
#include "port/env_param_walk.h"

namespace hr::port {

void env_procedural_light_slots(EnvItem& it, const EnvParamGroup* head) {
    constexpr EnvParamType T = EnvParamType::Dbd8;                 // g_84ca99f0 (C: 0x80494f90)
    env_param_groups_last_to_first(head, [&](const EnvParamGroup* g) {
        int32_t k = 0;                                             // 0x80494da0: the first node before the test
        do {
            const EnvParamNode* n = g->q10[k];
            const int64_t i2 = (int64_t)env_param_walk(n, 0x90, T)->sw(0x8c) << 1;   // lsl x23, x8, #1
            const int64_t i2b = (int64_t)(int32_t)i2 | 1;                              // sxtw w23; orr #1

            const EnvParamNode* a = env_param_walk(n, 0x92, T);
            float c1r = a->f(0x3c), c1g = a->f(0x40), c1b = a->f(0x44), c1w = a->f(0x48);
            float p1 = hook_powf(10.0f, std::fma(c1w, 8.0f, -7.0f)); // fmadd s1, s3, s12(8), s0(-7)
            float s15 = c1r * p1, s11 = c1g * p1, s14 = c1b * p1;

            const EnvParamNode* b = env_param_walk(n, 0x91, T);
            float c2r = b->f(0x70), c2g = b->f(0x74), c2b = b->f(0x78), c2w = b->f(0x7c);
            float p2 = hook_powf(10.0f, std::fma(c2w, 8.0f, -7.0f));
            uint8_t* s0 = it.b + 0xe0 + i2 * 0x10;                 // add x8, x22, x23, lsl #4
            float z = 0;
            std::memcpy(s0 + 0xc, &z, 4);
            float r = std::fma(1.0f - c2r, p2, s15);               // fmadd s1, s1, s0, s15
            float gg = std::fma(1.0f - c2g, p2, s11);
            float bb = std::fma(1.0f - c2b, p2, s14);
            std::memcpy(s0 + 0, &r, 4);
            std::memcpy(s0 + 4, &gg, 4);
            std::memcpy(s0 + 8, &bb, 4);

            float s8 = env_param_walk(n, 0x9b, T)->f(0x68);       // 0x80494e6c..0x80494e80
            float v38 = env_param_walk(n, 0x9c, T)->f(0x38);      // 0x80494e84..0x80494e98
            uint8_t* s1 = it.b + 0xe0 + i2b * 0x10;
            std::memset(s1 + 8, 0, 8);
            std::memcpy(s1 + 0, &s8, 4);
            std::memcpy(s1 + 4, &v38, 4);
            ++k;
        } while (k < (int32_t)g->w08);                             // 0x80494eac..0x80494eb4 (count reloaded)
    });
}

}  // namespace hr::port

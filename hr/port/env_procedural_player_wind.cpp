#include "port/env_procedural_player_wind.h"

#include <cmath>

#include "port/a64.h"

namespace hr::port {

void env_procedural_player_wind(EnvScene& scene, const EnvFrame& frame, EnvItem& it, const EnvPlayerEarly& g) {
    const float k24 = f32_from_bits(0x3d2aaaabu);                   // g_83e6094c (0x804982ac)
    const float k120 = f32_from_bits(0x3c088889u);                  // g_83e61430 (0x804982b4)
    it.setf(0x30, scene.f(0xddc));                                  // 0x804982c0
    it.setf(0x34, scene.f(0xde0));
    it.setf(0x70, scene.f(0xdf8));                                  // 0x804982d0
    it.setf(0x74, scene.f(0xdec));
    it.setf(0x78, scene.f(0xdf0));
    it.setf(0x7c, scene.f(0xdf4));
    it.setf(0x304, scene.f(0xeb0));
    {
        float s0 = scene.f(0xeb4);                                  // 0x804982f8
        float s1 = s0 * k24;
        it.setf(0xb0, s0);
        it.setf(0xb4, s1);
    }
    {
        float s1 = scene.f(0xdf8);                                  // 0x80498304
        float s0 = scene.f(0xeb8);
        float s2 = frame.f(0x3b40);
        s1 = s1 * k120;
        s0 = std::fma(s1, s2, s0);                                  // fmadd s0, s1, s2, s0
        float w = s0 + f32_from_bits(0xc61c4000u);                  // g_83e60144 (-10000)
        s2 = s0 > f32_from_bits(0x461c4000u) ? w : s0;              // g_83e61388 (10000); fcsel gt
        scene.setf(0xeb8, s2);
        it.setf(0xb8, s2);
        it.setf(0xbc, g.g2ac);                                      // stp s2, s0(sp+0x48), [x28, #0xb8]
    }
    it.setq(0x40, g.g->q(0x29c));                                   // 0x80498324..0x8049834c
    it.setf(0x48, g.g->f(0x2a4));
    it.setf(0x4c, g.g2a8);                                          // stp s1, s0(sp+0x4c), [x28, #0x48]
}

}  // namespace hr::port

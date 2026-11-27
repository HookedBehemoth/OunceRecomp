#include "port/env_procedural_inputs.h"

#include "port/a64.h"
#include "port/env_hooks.h"
#include "port/env_param_walk.h"

namespace hr::port {

EnvPlayerEarly env_procedural_inputs(EnvScene& scene, EnvItem& it, const EnvGlobals& globals) {
    EnvPlayerEarly e;
    e.g = globals.player;                                          // 0x80494bbc..0x80494bc4
    e.g2a8 = e.g->f(0x2a8);
    e.g2ac = e.g->f(0x2ac);

    it.setf(0x3d0, scene.f(0xd94));                                // 0x80494bd8
    float v3d4 = scene.u8(0x1544) == 1                             // b[x21+0x59c] (C: 0x80494be0)
                     ? scene.f(0x1540)                             // 0x80495a0c
                     : env_param_f(scene.q0d28_q150, 0x1b0, 0x134); // f_80494300 (0x80494bf4)
    it.setf(0x3d4, v3d4);
    it.setf(0x3d8, 1.0f / hook_powf(v3d4, 4.0f));                  // 0x80494c08..0x80494c14
    it.setf(0x3dc, scene.f(0xef0));
    it.setf(0x3e0, scene.f(0xd78));
    it.setf(0x3e4, scene.f(0xd7c));
    if (scene.w(0xe34) & 0x200) {                                  // tbnz w8, #9 → 0x80495b24 (s1 = 1.0 from 0x80494c0c)
        it.setf(0x3e0, (scene.w(0xe34) & 0x400) == 0 ? 0.0f : 1.0f);
        it.setf(0x3e4, (scene.w(0xe34) & 0x800) == 0 ? 0.0f : 1.0f);  // e34 reloaded (0x80495b34)
    }

    it.setq(0xa0, scene.q0c58->q(0x1c0));                          // 0x80494c44..0x80494c4c
    it.setq(0xa8, scene.q0c58->q(0x1c8));
    it.setq(0x50, scene.q0b68->q(0x2860));                         // 0x80494c50..0x80494c6c
    it.setq(0x58, scene.q0b68->q(0x2868));
    it.setq(0x60, scene.q0b68->q(0x2870));
    it.setq(0x68, scene.q0b68->q(0x2878));

    it.setf(0x90, scene.q0b90->f(0x18) * scene.q0b90->f(0x28));    // 0x80494c70..0x80494c80
    {
        float a = scene.q0b90->f(0x18) * scene.q0b90->f(0x28);     // reloaded (0x80494c84..0x80494c9c)
        double ad = (double)a;
        float inv = 1.0f / a;
        it.setf(0x94, ad > 1e-5 ? inv : 1e6f);                     // g_83ca3510, g_83e60c64; fcsel gt
    }
    float s8;
    {
        float s0 = scene.f(0xe58) * scene.f(0xe5c);                // 0x80494cc8
        s0 = s0 * f32_from_bits(0x3a72b9d6u);                      // g_83e61318 (1/1080)
        float s1 = s0 > 1.0f ? 1.0f : s0;
        s8 = s0 < 0.5f ? 0.5f : s1;                                // fcsel s8, s2, s1, mi (on s0)
    }
    it.setf(0x180, scene.f(0xdcc));
    it.setf(0x184, scene.f(0xdd0));
    float n15c = env_param_walk(scene.q0d28_q150, 0x1f1, EnvParamType::Dbd8)->f(0x15c);  // 0x80494cf4..0x80494d30
    it.setw(0x18c, 0);
    it.setf(0x188, n15c * s8);
    return e;
}

}  // namespace hr::port

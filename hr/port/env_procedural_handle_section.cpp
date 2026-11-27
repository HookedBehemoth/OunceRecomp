#include "port/env_procedural_handle_section.h"

#include "port/env_hooks.h"
#include "port/env_param_handle.h"
#include "port/env_param_walk.h"
#include "port/env_procedural_light_slots.h"

namespace hr::port {

uint32_t env_hash_lookup_aae0bd8b(const EnvHashTable* t) {
    constexpr uint32_t K = 0xaae0bd8bu;                             // mov w21, #0xbd8b; movk #0xaae0, lsl #16
    if (t->q20 && t->w2c) {                                         // 0x80495d84..0x80495d90
        const uint32_t n = t->w2c;
        const uint32_t start = K % n;                               // udiv / msub
        uint32_t s = start;
        for (;;) {
            const int64_t si = (int32_t)s;                          // sxtw x12, w13; sbfiz
            const uint32_t key = t->q20[si * 2];
            if (key == K) {                                         // 0x80495e2c
                uint32_t vi = t->q20[si * 2 + 1];
                vi = vi < t->w10 ? vi : 0;                          // csel lo
                return t->q18[(int64_t)(int32_t)vi * 0x18 + 0x16];  // smaddl; ldrb w20, [x8, #0x16]
            }
            if (key == 0) break;                                    // cbz w13 → table 2
            const uint32_t nx = (uint32_t)(int32_t)si + 1;
            s = ((int32_t)nx >= (int32_t)n) ? 0 : nx;               // cmp w13, w9; csinc w13, wzr, w12, ge
            if (s == start) break;
        }
    }
    if (t->q80 && t->w8c) {                                         // 0x80495dd4..0x80495de0
        const uint32_t n = t->w8c;
        const uint32_t start = K % n;
        uint32_t s = start;
        for (;;) {
            const uint32_t key = t->q80[(int64_t)(int32_t)s * 2];   // sbfiz x13, x12, #3, #32
            if (key == 0) return 0;                                 // cbz w13 → 0x80495e24
            const int64_t si = (int32_t)s;
            if (key == K) {                                         // 0x80497580
                const uint32_t* vw = &t->q80[si * 2 + 1];
                uint32_t vi = *vw < t->w70 ? *vw : 0;
                const EnvHashObj* obj = &t->q78[(int64_t)(int32_t)vi];
                if (hook_table2_ready(obj) < 1) return 0;           // cmp w0, #1; b.lt → 0x804975e0
                vi = *vw < t->w70 ? *vw : 0;                        // reloaded (0x804975b4..0x804975c4)
                return *t->q78[(int64_t)(int32_t)vi].q28;           // ldr x8, [x8, #0x28]; ldr w20, [x8]
            }
            const uint32_t nx = (uint32_t)si + 1;
            s = ((int32_t)nx >= (int32_t)n) ? 0 : nx;
            if (s == start) return 0;
        }
    }
    return 0;                                                       // 0x80495e24
}

float env_procedural_handle_section(EnvScene& scene, EnvItem& it, const EnvGlobals& globals,
                                    const EnvMem<0x300>* g) {
    float s8 = 0.0f;                                                // movi d8, #0 (0x80495424)
    EnvHandle* h = env_param_handle_acquire(globals);
    if (!h) return s8;                                              // → 0x80495f10
    if (h->q150) {                                                  // cbz x0 → 0x80495eec (the release)
        env_procedural_light_slots(it, env_param_list_200(h->q150));  // loop 2 (0x80495484..)

        constexpr EnvParamType E = EnvParamType::E848;
        s8 = env_param_walk(h->q150, 0x3ab, E)->u8(0x346) != 0 ? 1.0f : 0.0f;  // 0x80495cdc..0x80495d04
        const EnvParamNode* n = env_param_walk(h->q150, 0x3c5, E);  // 0x80495d08 (f_80839480 on the cold path)
        const void* src = n->q168;
        uint32_t w3 = scene.q0b68 ? scene.q0b68->h(0x2895) : 0;     // 0x80495d18..0x80495d24, 0x80497100
        hook_scene_env_height_map_params(g->f(0x2a0), it.b + 0x1a0, it.b + 0x1b0, src, w3);  // 0x80495d44
        alignas(16) uint8_t a[16], b[16];
        hook_scene_env_height_map_params_b(g->f(0x2a0), a, b, src); // 0x80495d58 (G f+0x2a0 reloaded)
        std::memcpy(scene.c50_q1250->b + 0x1d0, a, 16);  // 0x80495d5c..0x80495d68
        std::memcpy(scene.c50_q1250->b + 0x1e0, b, 16);             // 0x80495d6c..0x80495d74

        const uint32_t w20 = env_hash_lookup_aae0bd8b(globals.e180);
        const EnvParamNode* m = env_param_walk(h->q150, 0x3cc, E);  // 0x80495e50..0x80495e64
        uint32_t i = scene.w(0x153c);
        if (i == 4) {                                               // 0x80495e6c
            uint32_t v = m->w(0x334);
            uint32_t bit = w20 | ((globals.e898->u8(0x4d2) & 8u) >> 3);
            i = (bit & 1) ? 3 : v;
        }
        EnvMem<0x40>* c10 = scene.q0c10;
        c10->set8(0x20, i != 1);
        c10->set8(0x25, i == 2);
        c10->set8(0x26, i != 3);
        const uint32_t e34 = scene.w(0xe34);
        const uint64_t e20 = scene.q(0xe20);
        c10->set8(0x2c, (e34 & 0x20) == 0 ? (uint8_t)((e20 >> 23) & 1) : (uint8_t)((e34 >> 6) & 1));  // csel eq
    }
    env_param_handle_release(h, globals);                           // 0x80495eec
    return s8;
}

}  // namespace hr::port

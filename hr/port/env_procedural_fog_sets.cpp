#include "port/env_procedural_fog_sets.h"

#include <cmath>

#include "port/a64.h"
#include "port/env_hooks.h"
#include "port/env_param_walk.h"

namespace hr::port {

namespace {
constexpr EnvParamType T = EnvParamType::Dbd8;

inline float fmsub(float n, float m, float a) { return std::fma(-n, m, a); }  // a - n * m, one rounding

const EnvParamNode* fog_node(const EnvScene& scene) {
    return env_param_walk(scene.q0d28_q150, 0x1d6, T)->q38;        // f_831c8970 parent (0x804970d4), ldr x23, [x20, #0x38]
}

void copy16(EnvFogRecord& r, uint32_t o, const EnvParamNode* n, uint32_t src) { std::memcpy(r.b + o, n->b + src, 16); }
}  // namespace

void env_procedural_fog_light(EnvScene& scene, EnvItem& it) {
    const EnvParamNode* f = fog_node(scene);
    const EnvParamNode* a = env_param_walk(f, 0x92, T);             // 0x80495f2c..0x80495f70
    float c1r = a->f(0x3c), c1g = a->f(0x40), c1b = a->f(0x44), c1w = a->f(0x48);
    float p1 = hook_powf(10.0f, std::fma(c1w, 8.0f, -7.0f));
    float s11 = c1r * p1, s13 = c1g * p1, s12 = c1b * p1;
    const EnvParamNode* b = env_param_walk(f, 0x91, T);             // 0x80495f6c..0x80495fa4
    float c2r = b->f(0x70), c2g = b->f(0x74), c2b = b->f(0x78), c2w = b->f(0x7c);
    float p2 = hook_powf(10.0f, std::fma(c2w, 8.0f, -7.0f));

    float s4 = it.f(0x160);                                         // 0x80495fa8..0x80496004
    float s5 = scene.f(0xdd4);
    float s2 = 1.0f - c2r, s3 = 1.0f - c2g, s1 = 1.0f - c2b;
    s3 = std::fma(s3, p2, s13);
    s1 = std::fma(s1, p2, s12);
    float s6 = s11 - s4;
    float s0 = std::fma(s2, p2, s6);
    it.setf(0x160, std::fma(s0, s5, s4));
    s0 = it.f(0x164);
    it.setf(0x164, std::fma(s3 - s0, s5, s0));
    s0 = it.f(0x168);
    it.setf(0x168, std::fma(s1 - s0, s5, s0));
    s0 = it.f(0x16c);
    it.setf(0x16c, fmsub(s0, s5, s0));                              // fmsub s0, s0, s5, s0

    float s8 = env_param_walk(f, 0x9b, T)->f(0x68);                 // 0x80496008..0x8049601c
    float v38 = env_param_walk(f, 0x9c, T)->f(0x38);                // 0x80496020..0x8049603c
    float k = scene.f(0xdd4);
    float t = it.f(0x178);
    it.setf(0x178, fmsub(t, k, t));
    t = it.f(0x17c);
    it.setf(0x17c, fmsub(t, k, t));
    t = it.f(0x170);
    it.setf(0x170, std::fma(s8 - t, k, t));
    t = it.f(0x174);
    it.setf(0x174, std::fma(v38 - t, k, t));
}

void env_procedural_fog_defaults(EnvFogRecord rec[5]) {
    // 0x80496044..0x80496248 (the stores interleave across the records; each ends with the same 0x74 bytes)
    for (int k = 0; k < 5; ++k) {
        EnvFogRecord& r = rec[k];
        r.setw(0x00, 0x01010101u);
        r.set8(0x04, 1);
        r.set8(0x05, 0);
        r.set8(0x06, 0);
        r.setq(0x08, 0x3f80000040e00000ull);  // 7, 1
        r.setq(0x10, 0x3f8000003f800000ull);  // 1, 1
        r.setq(0x18, 0x40e000003f800000ull);  // 1, 7
        r.setq(0x20, 0x3f8000003f800000ull);
        r.setq(0x28, 0x3f8000003f800000ull);
        r.setq(0x30, 0x40e000003ecccccdull);  // 0.4, 7
        r.setq(0x38, 0x0000000040e00000ull);  // 7, 0
        r.setq(0x40, 0);
        r.setq(0x48, 0x3f0000003f800000ull);  // 1, 0.5
        r.setq(0x50, 0x0000000042c80000ull);  // 100, 0
        r.setq(0x58, 0x404000003f800000ull);  // 1, 3
        r.setq(0x60, 0x3f80000040800000ull);  // 4, 1
        r.setq(0x68, 0x42c8000041f00000ull);  // 30, 100
        r.setw(0x70, 0x3f800000u);            // 1
    }
}

void env_procedural_fog_records(EnvFogRecord rec[5], const EnvParamGroup* head) {
    env_param_groups_last_to_first(head, [&](const EnvParamGroup* g) {
        int32_t k = 0;
        do {
            const EnvParamNode* n = g->q10[k];
            const uint32_t i = env_param_walk(n, 0x90, T)->w(0x8c); // ldr w20, [x20, #0x8c]
            EnvFogRecord& r = i < 5 ? rec[i] : rec[0];              // cmp w20, #5; csel lo
            copy16(r, 0x3c, env_param_walk(n, 0x91, T), 0x70);     // 0x804962f0..0x80496304
            r.setf(0x38, std::fma(r.f(0x48), -8.0f, 7.0f));         // fmadd s0, s0, s9(-8), s8(7)
            copy16(r, 0x20, env_param_walk(n, 0x92, T), 0x3c);
            r.setf(0x1c, std::fma(r.f(0x2c), -8.0f, 7.0f));
            r.setf(0x30, env_param_walk(n, 0x93, T)->f(0x6c));
            copy16(r, 0x0c, env_param_walk(n, 0x94, T), 0x4c);
            r.setf(0x08, std::fma(r.f(0x18), -8.0f, 7.0f));
            float s10 = env_param_walk(n, 0x95, T)->f(0x80);
            float s11 = env_param_walk(n, 0x96, T)->f(0x88);
            float s0 = env_param_walk(n, 0x97, T)->f(0x84);
            r.setf(0x58, s10);
            r.setf(0x5c, s11);
            r.setf(0x60, s0);
            s10 = env_param_walk(n, 0x98, T)->f(0x5c);
            s11 = env_param_walk(n, 0x99, T)->f(0x64);
            s0 = env_param_walk(n, 0x9a, T)->f(0x60);
            r.setf(0x64, s10);
            r.setf(0x68, s11);
            r.setf(0x6c, s0);
            ++k;
        } while (k < (int32_t)g->w08);                              // 0x804964bc..0x804964c4
    });
}

void env_procedural_fog_blend(EnvScene& scene, EnvFogRecord rec[5]) {
    EnvFogRecord& r = rec[4];                                       // sp+0x270
    const EnvParamNode* f = fog_node(scene);                        // 0x80497c8c..0x80497ca0
    const EnvParamNode* n91 = env_param_walk(f, 0x91, T);
    const float a70 = n91->f(0x70), a74 = n91->f(0x74), a78 = n91->f(0x78), a7c = n91->f(0x7c);
    const float sp70 = a7c * 8.0f;
    const EnvParamNode* n92 = env_param_walk(f, 0x92, T);
    const float b3c = n92->f(0x3c), b40 = n92->f(0x40), b44 = n92->f(0x44), b48 = n92->f(0x48);
    const float sp68 = b48 * 8.0f;
    const float c6c = env_param_walk(f, 0x93, T)->f(0x6c);
    const EnvParamNode* n94 = env_param_walk(f, 0x94, T);
    const float d4c = n94->f(0x4c), d50 = n94->f(0x50), d54 = n94->f(0x54), d58 = n94->f(0x58);
    const float sp24 = d58 * 8.0f;
    const float e80 = env_param_walk(f, 0x95, T)->f(0x80);
    const float e88 = env_param_walk(f, 0x96, T)->f(0x88);
    const float e84 = env_param_walk(f, 0x97, T)->f(0x84);
    const float s15 = env_param_walk(f, 0x98, T)->f(0x5c);
    const float s9 = env_param_walk(f, 0x99, T)->f(0x64);
    const float s10 = env_param_walk(f, 0x9a, T)->f(0x60);

    auto clamp01 = [](float x) {                                    // fcmp x, 1; fcsel 1, x, gt; fcmp x, 0; fcsel 0, ., mi
        float s3 = x > 1.0f ? 1.0f : x;
        return x < 0.0f ? 0.0f : s3;
    };
    auto density = [](float old_neg_log, float w8, float k) {      // -log10(fma(10^(8w - 7) - 10^-old, k, 10^-old))
        float a = hook_powf(10.0f, -old_neg_log);
        float b = hook_powf(10.0f, w8 + -7.0f);                     // fadd s1, s0, s14(-7): not fused with the * 8
        return -hook_log10f(std::fma(b - a, k, a));
    };

    // 0x80497e3c..0x80497edc
    float s12 = scene.f(0xdd4);
    float k = clamp01(s12);
    float o = r.f(0x48);
    r.setf(0x48, std::fma(k, a7c - o, o));                          // fmadd s1, s3, s1, s2
    o = r.f(0x3c);
    r.setf(0x3c, std::fma(a70 - o, k, o));
    o = r.f(0x40);
    r.setf(0x40, std::fma(a74 - o, k, o));
    o = r.f(0x44);
    r.setf(0x44, std::fma(a78 - o, k, o));
    r.setf(0x38, density(r.f(0x38), sp70, s12));

    // 0x80497ed0..0x80497f7c
    s12 = scene.f(0xdd4);
    k = clamp01(s12);
    o = r.f(0x2c);
    r.setf(0x2c, std::fma(k, b48 - o, o));
    o = r.f(0x20);
    r.setf(0x20, std::fma(b3c - o, k, o));
    o = r.f(0x24);
    r.setf(0x24, std::fma(b40 - o, k, o));
    o = r.f(0x28);
    r.setf(0x28, std::fma(b44 - o, k, o));
    r.setf(0x1c, density(r.f(0x1c), sp68, s12));

    // 0x80497f70..0x80498014
    s12 = scene.f(0xdd4);
    k = clamp01(s12);
    o = r.f(0x30);
    r.setf(0x30, std::fma(c6c - o, s12, o));                        // fmadd s0, s1, s12, s0: the raw weight
    o = r.f(0x18);
    r.setf(0x18, std::fma(d58 - o, k, o));
    o = r.f(0x0c);
    r.setf(0x0c, std::fma(d4c - o, k, o));
    o = r.f(0x10);
    r.setf(0x10, std::fma(d50 - o, k, o));
    o = r.f(0x14);
    r.setf(0x14, std::fma(d54 - o, k, o));
    r.setf(0x08, density(r.f(0x08), sp24, s12));

    // 0x80498018..0x80498094 (the raw weight, reloaded)
    const float s1 = scene.f(0xdd4);
    o = r.f(0x58);
    r.setf(0x58, std::fma(e80 - o, s1, o));
    o = r.f(0x5c);
    r.setf(0x5c, std::fma(e88 - o, s1, o));
    o = r.f(0x60);
    r.setf(0x60, std::fma(e84 - o, s1, o));
    o = r.f(0x64);
    r.setf(0x64, std::fma(s15 - o, s1, o));
    o = r.f(0x68);
    r.setf(0x68, std::fma(s9 - o, s1, o));
    o = r.f(0x6c);
    r.setf(0x6c, std::fma(s10 - o, s1, o));
}

void env_procedural_fog_store(EnvScene& scene, const EnvFogRecord rec[5]) {
    static constexpr uint32_t kDst[5] = {0xe30, 0xea4, 0xf18, 0xf8c, 0x1000};  // 0x80498098..0x804980ec
    for (int k = 0; k < 5; ++k) hook_memcpy(scene.q0c50->b + kDst[k], rec[k].b, 0x74);
}

}  // namespace hr::port

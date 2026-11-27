#include "port/env_procedural_phases.h"

#include <cmath>

#include "port/a64.h"
#include "port/env_hooks.h"
#include "port/env_param_walk.h"

namespace hr::port {

namespace {
inline uint32_t clamp_index(uint32_t count, uint32_t idx) { return count > idx ? idx : 0; }

/// fminnm s (FPMinNum): a quiet NaN against a non-quiet-NaN operand becomes +inf, then fmin (a signalling NaN
/// still propagates, quieted); min(-0, +0) = -0
inline bool is_qnan(float v) { return std::isnan(v) && (f32_bits(v) & 0x400000u); }
inline float fminnm_a64(float a, float b) {
    const bool qa = is_qnan(a), qb = is_qnan(b);
    if (qa && !qb) a = INFINITY;
    else if (qb && !qa) b = INFINITY;
    return fmin_a64(a, b);
}

/// 0x804953d4..0x80495414 with the cold 0x80495734..0x80495a08, 0x80497814..0x8049785c, 0x80499474..0x80499488,
/// 0x80495c14..0x80495c28: the event check
void event_check(EnvScene& scene, const EnvFrame& frame, const EnvGlobals& g) {
    EnvMem<0x40>* c10 = scene.q0c10;
    uint32_t w8;
    if (!g.e090) {                                                  // 0x80495c14
        if (!(c10->u8(0x24) & 1)) c10->set8(0x27, 0);
        w8 = 0;
    } else {
        bool match = false;
        if (g.e090_q68) {                                           // 0x804953e4
            g.e090_q68_q08[g.e090_q68_w10 - 1] = 0;                 // sturb wzr, [x9, #-1] (0x80495740)
            if (g.name_is_literal) {
                match = true;                                       // 0x80495754 → 0x804959fc
            } else {
                static const char kName[] = "Dm_SY_Ocarina";        // g_83cb8b71; the bytes compared inline
                const char* p = g.e090_q68_q08;
                match = true;
                for (int i = 0; i < 14; ++i)
                    if (p[i] != kName[i]) { match = false; break; }
            }
        }
        if (match && frame.q1a58) {                                 // 0x804959fc → 0x80497814
            const EnvMem<0x1200>* a = frame.q1a58;
            if (a->u8(0x10e0) != 1 || !(a->f(0x268) >= 2.0f)) {     // b.ne / b.lt (NaN: taken) → 0x80499474
                if (!(c10->u8(0x24) & 1)) c10->set8(0x27, 0);
            } else if (!(c10->u8(0x24) & 1)) {
                float s0 = a->f(0x208);
                c10->set8(0x27, 1);
                c10->setw(0x34, 0x47c35000u);                       // 100000
                c10->setf(0x30, s0);
            }
            w8 = 0x2000;                                            // 0x80499484
        } else {
            if (!(c10->u8(0x24) & 1)) c10->set8(0x27, 0);           // 0x804953ec
            w8 = match ? 0x2000u : 0u;                              // match with no 1a58: w8 = 1 → 0x80499484
        }
    }
    EnvMem<0x2900>* b68 = scene.q0b68;                              // 0x80495404
    b68->setw(8, (b68->w(8) & 0xffffdfffu) | w8);
}
}  // namespace

void env_procedural_phase1(EnvScene& scene, EnvFrame& frame, EnvView& view, uint32_t idx, const EnvGlobals& g) {
    hook_scene_env_procedural_lights(&scene, &scene.q0990[clamp_index(scene.w0988, idx)], idx);  // 0x80495100
    const uint32_t ri = clamp_index(frame.w130, idx);
    uint8_t* ls = frame.q138_ptrs[ri].q5f8_q100;                    // 0x80495104..0x80495120
    if (ls) {
        auto put = [&](uint32_t o, float v) { std::memcpy(ls + o, &v, 4); };
        auto putw = [&](uint32_t o, uint32_t v) { std::memcpy(ls + o, &v, 4); };
        const EnvMem<0x1b0>* l = scene.q09a8;
        float s0;
        if (!l) {                                                   // 0x80495b8c
            putw(0, 0);
            putw(4, 0);
            putw(8, 0x3f800000u);
            putw(0xc, 0);
            putw(0x20, 0x3f800000u);
            putw(0x24, 0x3f800000u);
            s0 = 1.0f;
        } else {
            put(0, l->f(0x198));
            put(4, l->f(0x19c));
            putw(0xc, 0);
            put(8, l->f(0x1a0));
            float k = l->f(0x178);
            put(0x20, l->f(0x128) * k);
            put(0x24, l->f(0x12c) * k);
            s0 = l->f(0x130) * k;
        }
        put(0x28, s0);                                              // 0x80495184
        putw(0x1c, 0);
        putw(0x2c, 0x3f800000u);
        put(0x48, scene.q0c98->f(0xad0));
        put(0x4c, scene.q0c98->f(0xaf0));
    }
    hook_f_8048fee0(g.e870, idx, ls, &view);                        // 0x804951c0
    if (scene.q0ef8) hook_f_831b0320(scene.q0ef8, &frame, &view);   // 0x80495ba4

    // the split distances (0x804951cc..0x80495370)
    const EnvMem<0x7408>& cr = scene.b28_q18[clamp_index(scene.b28_w10, idx)];
    const float s10 = cr.f(0x7358);
    float s8 = cr.f(0x7364);
    float s9 = s10;
    const EnvFrame::ShadowRecPtrs& rp = frame.q138_ptrs[ri];
    if (rp.q5f0) {
        const uint16_t h = rp.q5f0_mem->h(0x8a);
        const void* obj;
        bool have = true;
        if ((h & 0x21) && (h & 2)) {                                // ccmp; b.ne 0x80495bb8
            if (rp.q5f0_q1f0) obj = rp.q5f0_q1f0_q160;              // 0x80495bc0
            else obj = rp.q5f0_q80 ? rp.q5f0_q80 : g.cb5848;
        } else {
            obj = rp.q5f0_q80 ? rp.q5f0_q80 : g.cb5848;             // 0x80495248..0x80495258
        }
        if (!obj) have = false;                                     // cbz x0 → 0x80495af4
        if (have) {
            const void* c = hook_caster_cast(obj);                  // vfunc 0 with g_84c9fea0
            if (c) {
                s9 = hook_caster_f30(c);
                s8 = hook_caster_f20(c);
            }
        }
    }
    {
        float s0 = s10 / s9;                                        // 0x804952b4
        float s16 = fminnm_a64(s8, 1.0f) * scene.f(0xd98);
        s0 = s0 + -1.0f;
        s9 = s0 < 0.0f ? 0.0f : s0;                                 // fcsel s9, zero, s0, mi
        float s6 = fminnm_a64(s9, 4.0f);
        float s7 = scene.f(0xd9c) * s6;
        s6 = s6 * s16;
        const EnvMem<0x1100>* L = frame.q168;
        EnvMem<0x5548>& R = frame.q138[ri];
        R.setf(0x4d4, L->f(0x1028) - s7);
        R.setf(0x4d0, L->f(0x1008) - s6);
        R.setf(0x4dc, L->f(0x1068) - s7);
        R.setf(0x4d8, L->f(0x1048) - s6);
        R.setf(0x4e4, L->f(0x10a8));
        R.setf(0x4e0, L->f(0x1088));
    }
    {
        float d84 = scene.f(0xd84);                                 // 0x80495374..0x804953c4
        float n = env_param_walk(scene.q0d50_q150, 0x5a, EnvParamType::Dbd8)->f(0x54);  // type g_84ca99b8
        float s0 = n + d84;
        scene.setf(0xd8c, -std::fma(scene.f(0xd88), s9, s0));      // fnmadd s0, s1, s9, s0
    }
    if (frame.u8(0x190c) & 3) {                                     // 0x804953c8 → 0x80495a2c
        view.setq(0x4e8, 0x40e0000040c00000ull);                    // 6, 7
        view.setw(0x5d0, (view.w(0x5d0) & 0xffffffefu) | 0x180u);
        hook_f_8007b3c0(&view, g.c9dee0, g.ca9d50);
    }
    event_check(scene, frame, g);
}

void env_procedural_phase2(EnvScene& scene, EnvFrame& frame, EnvView& view, uint32_t idx) {
    constexpr uint32_t kFlags = 0x2ee2;
    uint32_t a = 0, b = 0;                                          // w9, w10
    if (view.q600) {                                                // 0x80494fa8
        const EnvMem<0x130>& v = view.v600;
        if ((int32_t)v.w(0x2c) >= 1 && (v.w(0x14) & 0x100))        // → 0x80495b5c
            a = (int32_t)v.w(0x2c) <= 0 ? 0 : (v.w(0x14) >> 22) & 1;
        if ((int32_t)v.w(0x12c) >= 1 && (v.w(0x114) & 0x400))      // else 0x80495864
            b = (int32_t)v.w(0x12c) <= 0 ? 0 : (v.w(0x114) >> 22) & 1;
    }
    uint8_t f = frame.u8(kFlags);
    if (((a & 1) || (b & 1)) && (scene.u8(0xe23) & 4)) f |= 1;      // 0x80495ad8
    else f &= 0xfe;
    frame.set8(kFlags, f);                                          // 0x80495000
    uint32_t c = 0, d = 0;                                          // w10, w11
    if (view.q600) {
        const EnvMem<0x130>& v = view.v600;
        if ((int32_t)v.w(0x2c) >= 1 && (v.w(0x14) & 8))            // → 0x80495a18
            c = (int32_t)v.w(0x2c) <= 0 ? 0 : (v.w(0x14) >> 23) & 1;
        if ((int32_t)v.w(0x12c) >= 1 && (v.w(0x114) & 1))          // → 0x80495b78
            d = (int32_t)v.w(0x12c) <= 0 ? 0 : (v.w(0x114) >> 23) & 1;
    }
    if ((scene.u8(0x15f1) & 1) || ((d | c | scene.u8(0x15f2)) & 1)) f |= 2;  // 0x80495044..0x80495058
    else f &= 0xfd;
    frame.set8(kFlags, f);

    EnvFrame::ViewRecs* vr = frame.q1b70;                           // 0x80495064..0x8049509c
    EnvMem<0x53d8>* rec = vr->w08 <= idx ? vr->q10 : vr->q10 + idx; // csel ls
    rec->setw(4, (rec->w(4) & 0xfffffdffu) | 0x16u);

    const int64_t i = (int8_t)view.u8(0x54df);                      // ldrsb x8, [x20, #0x4df]
    const int64_t j = frame.w3278 > (uint32_t)i ? i : 0;            // cmp w9, w8; csel hi
    frame.q3280[j].set8(0x810, frame.q3280[j].u8(0x810) & 0xfe);
}

}  // namespace hr::port

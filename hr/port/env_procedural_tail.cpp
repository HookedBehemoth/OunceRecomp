#include "port/env_procedural_tail.h"

#include <cmath>

#include "port/a64.h"
#include "port/env_hooks.h"
#include "port/env_param_walk.h"

namespace hr::port {

namespace {
constexpr EnvParamType T = EnvParamType::Dbd8;

/// fmaxnm s (FPMaxNum): a quiet NaN against a non-quiet-NaN operand becomes -inf, then fmax (a signalling NaN
/// still propagates, quieted)
inline bool is_qnan(float v) { return std::isnan(v) && (f32_bits(v) & 0x400000u); }
inline float fmaxnm_a64(float a, float b) {
    const bool qa = is_qnan(a), qb = is_qnan(b);
    if (qa && !qb) a = -INFINITY;
    else if (qb && !qa) b = -INFINITY;
    return fmax_a64(a, b);
}

/// math_vec4_scale 0x834a5280 (8 instructions): v[0..3] * s
void vec4_scale(const EnvParamNode* n, uint32_t o, float s, float out[4]) {
    out[0] = n->f(o) * s;
    out[1] = n->f(o + 4) * s;
    out[2] = n->f(o + 8) * s;
    out[3] = n->f(o + 12) * s;
}

inline uint32_t clamp_index(uint32_t count, uint32_t idx) { return count > idx ? idx : 0; }  // cmp w8, w26; csel hi
}  // namespace

void env_procedural_tail_a(EnvScene& scene, EnvItem& it, float handle_flag) {
    const EnvParamNode* P = scene.q0d28_q150;
    it.setf(0x300, scene.q0c60->f(0x29c));                          // 0x804980f0
    it.setf(0x3c, handle_flag);                                     // sp+0x44 (0x804980fc)
    const EnvMem<0x1300>* c50 = scene.q0c50;
    it.setf(0x400, c50->f(0x1258));                                 // f_831fad80
    it.setf(0x404, c50->f(0x125c));
    it.setf(0x408, c50->f(0x11a8));
    it.setf(0x40c, c50->f(0x1170));
    it.setf(0x410, c50->f(0x1168));                                 // f_831fada0
    it.setf(0x414, c50->f(0x116c));
    it.setf(0x418, c50->f(0x1170));
    it.setf(0x41c, 0.0f);

    float s11 = 0.0f;                                               // d11 = 0 since 0x80497e48
    if (scene.u8(0x11a3) == 1) {                                    // b[x9+0x1fb] (0x80498138)
        scene.setw(0x14f0, 0);                                      // 0x80498f64
    } else if (scene.u8(0x11a1) == 1) {
        scene.setw(0x14f0, 0x3f800000u);
        s11 = 1.0f;
    } else if (scene.u8(0x1178) & 0x20) {                           // 0x80498f6c
        scene.setw(0x14f0, 0x3f800000u);                            // 0x80499018
        s11 = 1.0f;
    } else {
        scene.setw(0x14f0, 0);                                      // 0x80498f78
    }
    it.setf(0x250, s11);                                            // 0x8049815c
    {
        float s0 = scene.u8(0x11a2) != 0 ? 0.0f : 1.0f;             // fcsel s1, s0, ne
        s0 = scene.u8(0x11a0) != 0 ? s0 : 0.0f;
        it.setf(0x254, s0);
    }
    it.setw(0x25c, 0);
    it.setf(0x258, scene.f(0x14f8));

    const EnvParamNode* nbc = env_param_walk(P, 0x1b9, T);          // f_8049aed0
    float s8 = nbc->f(0xbc), s9 = nbc->f(0xc0), s10 = nbc->f(0xc4);
    const EnvParamNode* nc8 = env_param_walk(P, 0x1b8, T);          // f_8049a730
    if (scene.u8(0xe80) == 1) {                                     // 0x80498f80
        s8 = scene.f(0xe88);
        s9 = scene.f(0xe8c);
        s11 = (float)scene.w(0xe84);                                // ucvtf s11, s0 (the word as unsigned)
        s10 = scene.f(0xe90);
    } else {
        s11 = nc8->f(0xc8);
    }
    float v[4];
    vec4_scale(env_param_walk(P, 0x1b3, T), 0xa4, scene.f(0xe78), v);  // f_80499790; math_vec4_scale
    it.setf(0x2d0, v[0]);
    it.setf(0x2d4, v[1]);
    it.setf(0x2d8, v[2]);
    it.setf(0x2dc, v[3]);
    {
        float a = scene.f(0xdc4), b = scene.f(0xdc8);
        it.setf(0x2dc, a < b ? a : b);                              // fcsel s0, s0, s1, mi
    }
    vec4_scale(env_param_walk(P, 0x1b3, T), 0xa4, scene.f(0xe7c), v);
    it.setf(0x2f0, v[0]);
    it.setf(0x2f4, v[1]);
    it.setf(0x2f8, v[2]);
    it.setf(0x2fc, v[3]);
    {
        float s0 = scene.f(0xd80) / s11;                            // 0x80498228
        float r8 = s0 * s8, r9 = s0 * s9, r10 = s0 * s10;
        float e0 = env_param_f(P, 0x1b6, 0xe0);                     // f_804997f0
        it.setf(0x2c0, r8);
        it.setf(0x2c4, r9);
        it.setf(0x2c8, r10);
        it.setf(0x2cc, e0);
    }
    {
        float d80 = scene.f(0xd80);
        float k = d80 / env_param_f(P, 0x1ba, 0xd8);                // f_8049af90
        const EnvParamNode* ncc = env_param_walk(P, 0x1bb, T);      // f_8049af30
        float r9 = ncc->f(0xcc) * k, r10 = ncc->f(0xd0) * k, r8 = ncc->f(0xd4) * k;
        float dc = env_param_f(P, 0x1b7, 0xdc);                     // f_80499850
        it.setf(0x2e0, r9);
        it.setf(0x2e4, r10);
        it.setf(0x2e8, r8);
        it.setf(0x2ec, dc);
    }
}

void env_procedural_tail_b(EnvScene& scene, EnvFrame& frame, EnvView& view, EnvItem& it, uint32_t idx,
                           const EnvGlobals& globals) {
    const EnvParamNode* P = scene.q0d28_q150;
    it.setf(0x1d0, scene.f(0x1508));                                // 0x80498354
    it.setf(0x1d4, scene.f(0x150c));
    if (frame.q0cf8) {                                              // 0x80498364
        float s8 = frame.q0cf8->f(0x528);
        float s0 = s8 - env_param_f(P, 0x1d2, 0x180);               // f_804998b0
        it.setf(0x1d8, s0 < 0.0f ? 0.0f : s0);
        const float k = f32_from_bits(0x3c23d70au);                 // g_83e60aac 0.01
        it.setf(0x1dc, s8 < k ? k : s8);
    }
    it.setf(0x218, (scene.q(0xe20) & 0x20000000000ull) == 0 ? 0.0f : 1.0f);
    it.setf(0x21c, (scene.q(0xe20) & 0x10000000000ull) == 0 ? 0.0f : 1.0f);
    it.setf(0x238, scene.f(0xe68) * env_param_f(P, 0x1ea, 0x174));  // gfx_msep_shadow_offset_viewz_scale; fmul s1(e68), s0
    it.setf(0x23c, env_param_walk(P, 0x1eb, T)->f(0x170));
    it.setf(0x240, env_param_f(P, 0x1ec, 0x128));                   // f_80499970
    it.setf(0x244, env_param_f(P, 0x1ed, 0x124));                   // f_804999d0
    it.setf(0x248, env_param_f(P, 0x1ee, 0x12c));                   // f_80499a30
    it.setf(0x24c, env_param_f(P, 0x1ef, 0x120));                   // f_80499a90
    {
        const uint32_t d = clamp_index(frame.w0d58, idx);           // 0x80498484..0x804984b8
        const float* p = frame.q0d60_q378[d];
        it.setf(0x220, p[0]);
        it.setf(0x224, p[1]);
        it.setf(0x228, p[2]);
    }
    {
        float s8 = env_param_f(P, 0x1db, 0x19c);                    // gfx_msep_static_shadow_end_dist
        const EnvParamNode* nb = env_param_walk(P, 0x1dc, T);       // gfx_msep_bake_shadow_start_dist
        const float k7 = f32_from_bits(0x33d6bf95u);                // g_83e61094 1e-7
        float s0, s1;
        if (scene.u8(0x11d5) == 1 && (scene.u8(0xe35) & 0x60) == 0) {  // 0x804984e0..0x804984f4
            s0 = fmaxnm_a64(nb->f(0xa0), 0.0f);
            s1 = fmaxnm_a64(s8, k7);
        } else {                                                    // 0x80498b44
            s1 = k7;
            s0 = 0.0f;
        }
        it.setf(0x1f4, s1);
        it.setf(0x1f8, s0);
        float s2 = fmaxnm_a64(s0, 0.0f);
        it.setf(0x1fc, s1);
        it.setf(0x1f0, s2);
        scene.q0ba8->setf(0xc20, s1);
    }
    {
        EnvMem<0xc30>* l = scene.q0ba8;                             // 0x80498530..0x80498568
        float s0 = l->f(0xb88) * f32_from_bits(0x38aaaaabu);        // g_83e60944
        float s3 = l->f(0xc20);
        float s4 = l->f(0xc24) + s3;
        float s2 = l->f(0xba8);
        float s1 = l->f(0xba4);
        it.setf(0x20c, s2);
        it.setf(0x210, s3);
        it.setf(0x214, s4);
        it.setf(0x200, s0);
        it.setf(0x204, s0);
        it.setf(0x208, s1);
    }
    if (!(scene.w(0xe30) & 4)) {                                    // tbz w8, #2 → 0x80498b50
        if ((scene.w(0xe30) & 1) || (scene.w(0xe30) & 2)) it.setq(0x210, 0x3a83126f00000000ull);  // 0, 0.001
    }
    it.setf(0x80, scene.f(0xebc));                                  // 0x80498574
    it.setf(0x84, scene.f(0xec0));
    it.setf(0x88, scene.f(0xec4));
    it.setf(0x8c, scene.f(0xec8));
    if (scene.u8(0xe35) & 0x10) {                                   // 0x80498f98
        it.setq(0x80, 0);
        it.setq(0x88, 0);
    }
    it.setq(0x2a8, scene.q(0xd60));                                 // 0x804985a0..0x804985c0
    it.setq(0x2a0, scene.q(0xd58));
    it.setq(0x2b8, scene.q(0xd70));
    it.setq(0x2b0, scene.q(0xd68));
    it.setf(0x1e0, scene.f(0x1528));
    it.setf(0x1e4, 1.0f / scene.f(0x152c));
    it.setf(0x1c0, scene.u8(0x1555) != 0 ? 1.0f : 0.0f);            // b[x10+0x5ad]
    it.setf(0x260, scene.f(0x1534));
    it.setf(0x264, globals.player->u8(0x2e5) == 0 ? f32_from_bits(0x3e4ccccdu) : 0.5f);  // g_83e60998 0.2
    {
        uint64_t a = scene.q(0xed4), b = scene.q(0xedc);            // ldp x9, x8, [x8]
        it.setq(0x278, b);
        it.setq(0x270, a);
    }
    it.setf(0x38, scene.f(0xed0));
    {
        const EnvSky* s = scene.q0c98;
        float z = s->f(0x6c8);
        uint64_t xy = s->q(0x6c0);
        it.setw(0x3fc, 0);
        it.setq(0x3f0, xy);
        it.setf(0x3f8, z);
    }
    {
        const EnvCamera* cam = view.q18;                            // [x25+0x18]
        float s0 = cam->f(0x3c), s1 = cam->f(0x4c), s2 = cam->f(0x5c);
        it.setw(0x2c, 0x3f800000u);
        it.setf(0x20, s0);
        it.setf(0x24, s1);
        it.setf(0x28, s2);
    }
    {
        float s8 = scene.q0b30->f(0xb0), s9 = scene.q0b30->f(0xb4); // 0x8049866c
        float n = env_param_walk(P, 0x1f0, T)->f(0xf0);
        float s1 = s8 - s9;
        uint64_t q648 = it.q(0x648);
        float s0 = n + s1;
        s0 = fmaxnm_a64(s0, 1.0f);
        float s2 = s8 - s0;
        s0 = 1.0f / s0;
        it.setf(0x230, s0);
        it.setf(0x234, s2 * s0);
        uint32_t w = frame.q30f0->w(0xb30);                         // 0x804986dc
        it.setq(0x498, q648);
        it.setq(0x448, 0);
        it.setq(0x440, 0);
        it.setq(0x438, 0);
        it.setq(0x430, 0);
        it.setf(0x420, (float)(uint32_t)(w - 1));                   // sub; ucvtf
        it.setq(0x450, it.q(0x600));
        it.setq(0x458, it.q(0x608));
        it.setq(0x460, it.q(0x620));
        it.setq(0x468, it.q(0x628));
        it.setq(0x470, it.q(0x610));
        it.setq(0x478, it.q(0x618));
        it.setq(0x480, it.q(0x630));
        it.setq(0x488, it.q(0x638));
        it.setq(0x490, it.q(0x640));
    }
    it.setf(0x510, env_param_f(P, 0x1e6, 0x168));                   // f_804942a0
    it.setf(0x514, env_param_f(P, 0x1e7, 0x164));                   // f_80499bb0
    it.setf(0x518, env_param_f(P, 0x1e8, 0x16c));                   // f_80494240
    it.setf(0x51c, env_param_f(P, 0x1e9, 0x160));                   // f_80499c10
    {
        const EnvMem<0x1300>* v = scene.q0c50;                      // [c50] + 0x1000
        if (v->u8(0x1274) == 1) it.setw(0x49c, 0);
        if (v->u8(0x1275) == 1) it.setw(0x478, 0);                  // 0x80498b70
        if (frame.q1b28) frame.q1b28->set8(0x2b0, v->u8(0x1276) ^ 1);  // 0x80498fa0
    }

    // the sun record (0x804987cc..0x80498874)
    {
        const EnvMem<0x1b0>* l = scene.q09a8;
        EnvMem<0x100>* s = scene.q0b30;
        s->setw(0x94, l->w(0x1a0));
        s->setq(0x8c, l->q(0x198));                                 // stur x10, [x8, #0x8c]
        float v = scene.b78_q10[clamp_index(scene.b78_w08, idx)].f(0);  // records 0x28
        scene.b30_q18[clamp_index(s->w(0x10), idx)].setf(0, v);
        scene.b30_q18[clamp_index(s->w(0x10), idx)].setw(8, 0x3f800000u);
        const uint8_t fl = frame.q1a58->u8(0x148);
        EnvMem<0x10>& r = scene.b30_q18[clamp_index(s->w(0x10), idx)];
        uint8_t b = r.u8(0xe);
        b = fl == 1 ? (uint8_t)(b | 2) : (uint8_t)(b & 0xfd);        // 0x80498fb0 / 0x80498870
        r.set8(0xe, b);
    }
    const uint32_t ri = clamp_index(frame.w130, idx);
    EnvMem<0x5548>& R = frame.q138[ri];
    const EnvCamera* cam = view.q18;                                // sp+0x58 = [view+0x18]
    hook_sun_shadow_split_update(scene.q0b30, idx, cam->b + 0x60, R.b + 0x608,
                                 &scene.b28_q18[clamp_index(scene.b28_w10, idx)], frame.q1b28);  // 0x804988c0
    if (!(scene.u8(0xe21) & 0x20)) hook_f_80494020(frame.q0d60[clamp_index(frame.w0d58, idx)].b + 0x398);
    {
        float s0 = scene.q09a8->f(0x178);                           // 0x804988ec..0x80498908
        scene.q0c00->setf(0x310, s0 > 1.0f ? 1.0f : s0);
    }
    float pos[3];
    const float* lt = frame.q138_ptrs[ri].q5f0_q78;                 // [[R+0x5f0]+0x78]
    if (lt) {                                                       // 0x8049892c..0x8049896c
        float s0 = lt[2], s1 = lt[3], s3 = lt[4], s2 = lt[5];       // +8, +0xc, +0x10, +0x14
        float s4 = lt[6], s5 = lt[7], s7 = lt[8], s6 = lt[9];       // +0x18, +0x1c, +0x20, +0x24
        float s18 = lt[12], s17 = lt[13];                           // +0x30, +0x34
        s0 = s2 * s0;
        s1 = s1 * s2;
        s2 = s3 * s2;
        s0 = std::fma(s6, s4, s0);
        s4 = lt[10];                                                // +0x28
        float s16 = lt[11];                                         // +0x2c
        s1 = std::fma(s5, s6, s1);
        s2 = std::fma(s7, s6, s2);
        s2 = -std::fma(s18, s17, s2);                               // fnmadd: -(a + n * m)
        s0 = -std::fma(s17, s4, s0);
        s1 = -std::fma(s16, s17, s1);
        pos[0] = s0;
        pos[1] = s1;
        pos[2] = s2;
    } else {                                                        // 0x80498fb8
        const EnvItem& it0 = scene.q0990[clamp_index(scene.w0988, idx)];
        if (it0.q08) {
            pos[0] = it0.q08_f38[0];
            pos[1] = it0.q08_f38[1];
            pos[2] = it0.q08_f38[2];
        } else {                                                    // 0x80499030
            pos[0] = pos[1] = pos[2] = 0.0f;
        }
    }
    hook_light_local_shadow_update(scene.q0ba8, &view, idx, cam->b + 0x60, R.b + 0x608, pos,
                                   frame.f(0x3b40) * 0.5f, scene.f(0xef4));  // 0x80498998
    hook_memcpy(scene.b + 0xf08, cam->b + 0x68, 0x40);
    hook_memcpy(scene.b + 0xf48, cam->b + 0xa8, 0x60);
    std::memcpy(scene.b + 0xfa8, cam->b + 0x108, 0x120);            // 18 q copies (0x804989c8..0x80498a5c)
    hook_memcpy(scene.b + 0x10c8, cam->b + 0x228, 0xa2);

    if (scene.q0ca8) {                                              // 0x80498a64
        if (frame.q1a70) {
            float v = frame.q1a70_rec[clamp_index(frame.q1a70->w(0x1c0), idx)].f(0x128);
            scene.ca8_q1c8[clamp_index(scene.ca8_mem->w(0x1c0), idx)].setf(0x380, v);
            uint32_t w = frame.q1a70->w(0x278);
            w = (w & ~0x1000u) | ((uint32_t)(scene.ca8_mem->u8(0x1e8) & 1) << 12);  // bfi w10, w9, #12, #1
            frame.q1a70->setw(0x278, w);
        }
        hook_f_80493950(scene.q0ca8, idx);
    }
    hook_f_80499c70(scene.q0c18, &view, scene.q0ba0);               // a2/a3 = [ba0]+0x1c830 / +0x1c8c0
    if (view.u8(8) == 0) hook_f_80366e00(scene.q0ba0);
    hook_mutex_lock(scene.q0c18);
    {
        int64_t bytes = (int64_t)scene.c18_w18 * 8;                 // ldrsw; lsl #3
        if (scene.c18_w18 != 0) {
            void* const* p = scene.c18_q20;
            do {
                hook_ubo_view_small_block_write(*p++);
                bytes -= 8;
            } while (bytes != 0);
        }
    }
    hook_mutex_unlock(scene.q0c18);
}

}  // namespace hr::port

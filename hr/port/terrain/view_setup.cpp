// Verified against tera_scene_view_setup 0x80a39c40..0x80a39e8c and tera_view_select 0x80a3c1e0..0x80a3c68c by line on 2026-11-27: 1 deviation fixed (and by differential test, hr/port/tests/terrain_height_view/)
// tera_scene_view_setup 0x80a39c40 (147 instructions) and tera_view_select 0x80a3c1e0 (299), see view_setup.h.
// Exactness: the compares are the code's (hi and pl taken on NaN, gt / ge / ls / lt not), shifts mod 32, the
// conversions fcvtzs / scvtf / ucvtf, no fused operations in either function. The stored products (the ground range
// r[0], V+0x44) are math/a64_arith.h's fmul in the code's operand order (A64's NaN choice: a signalling NaN first;
// x86 kept the first operand's NaN, 2 of 20000 cases a seed); the rest feed only compares and conversions.
#include "port/terrain/view_setup.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"
#include "port/math/a64_arith.h"
#include "port/math/logf.h"
#include "port/terrain/ground_select.h"

namespace hr::port::terrain {
namespace {

template <typename T>
T rd(const uint8_t* p, uint32_t o) {
    T v;
    std::memcpy(&v, p + o, sizeof(T));
    return v;
}
template <typename T>
void wr(uint8_t* p, uint32_t o, T v) {
    std::memcpy(p + o, &v, sizeof(T));
}

// the drawer S
constexpr uint32_t kSLevels = 0x07;          // b: the level count
constexpr uint32_t kSRootSize = 0x20;
constexpr uint32_t kSWorldScale = 0x24;
constexpr uint32_t kSTextureCount = 0x80;    // ldrsw
constexpr uint32_t kSTextures = 0x88;
constexpr uint32_t kSViewCount = 0x1e28;
constexpr uint32_t kSViews = 0x1e30;
constexpr uint32_t kSDistanceObject = 0x3438; // f[+0x24]: the view +0x44 scale
constexpr uint32_t kViewEntrySize = 0xf8;
// the tera view
constexpr uint32_t kVParams = 0x0c;
constexpr uint32_t kVStageCount = 0xf0;      // ldrsw
constexpr uint32_t kVStages = 0xf8;
constexpr uint32_t kVLevelBase = 0x560;
constexpr uint32_t kVDistanceScale = 0x564;
constexpr uint32_t kVProbe = 0x568;
constexpr uint32_t kVRect = 0x56c;           // min x, min z, max x, max z
constexpr uint32_t kVFlags = 0x5a0;          // h

/// fmaxnm (s10 = fmaxnm(s0, s10)): a quiet NaN operand loses to a number; a signalling NaN wins (quieted, FPCR.DN =
/// 0, the A64 rule a64_nan2); +0 over -0
float fmaxnm_a64(float a, float b) {
    const auto signalling = [](float x) { return std::isnan(x) && (f32_bits(x) & 0x00400000u) == 0; };
    float n;
    if ((signalling(a) || signalling(b)) && a64_nan2(a, b, n)) return n;
    if (std::isnan(a)) return std::isnan(b) ? a : b;
    if (std::isnan(b)) return a;
    if (a == b) return std::signbit(a) ? b : a;
    return a > b ? a : b;
}

}  // namespace

void tera_scene_view_setup(uint8_t* s, uint32_t mode) {
    const float w = rd<float>(s, kSWorldScale) * rd<float>(s, kSRootSize);    // fmul s0, s1, s0
    const bool mode1 = mode == 1;                                              // cmp w2, #1
    const uint8_t params_kind = mode1 ? 4 : 3;                                 // cinc w22, w8(3), eq
    const bool large = !(w <= 8000.0f);                                        // fcmp s0, 8000; hi (NaN too)
    const float far_class = large ? 15.0f : 0.0f;                              // fcsel s8, s2(15), s1(0), hi
    if (rd<uint32_t>(s, kSViewCount) == 0) return;                             // cbz w8
    const uint8_t b34 = mode1 ? 0 : 2;                                         // csel w25, wzr, w8(2), eq
    const float ground_k = (large ? (mode1 ? 2.5f : 0.75f) : (mode1 ? 1.5f : 0.75f)) * 0.75f;   // s11
    const uint8_t* dobj = rd<const uint8_t*>(s, kSDistanceObject);
    const float distance_k = a64::fmul(rd<float>(dobj, 0x24), 0.75f);         // fmul s12, s4, s1
    const bool wide = w > 499.0f;                                              // g_83e6115c; gt
    const float c1 = wide ? 40.0f : 70.0f;                                     // s9
    const float c0 = wide ? 32.0f : 60.0f;                                     // s10
    for (uint32_t i = 0; i < rd<uint32_t>(s, kSViewCount); ++i) {              // b.lo
        const uint8_t* entry = rd<uint8_t*>(s, kSViews) + (int64_t)(int32_t)i * kViewEntrySize;   // smaddl
        uint8_t* v = rd<uint8_t*>(entry, 0x08);
        const uint8_t b35 = v[0x35];                                           // ldrb w26 (before the call)
        tera_view_set_size(v, s, 16.0f);
        const uint32_t keep_0d = rd<uint32_t>(v, 0x0d);                        // ldr w8, [x27, #0xd]!
        const float keep_28 = rd<float>(v, 0x28);
        const uint32_t keep_10 = rd<uint32_t>(v, 0x10);
        const int32_t n = rd<int32_t>(v, kVStageCount);
        void* const* stages = rd<void* const*>(v, kVStages);
        for (int32_t k = 0; k < n; ++k) {
            void* st = stages[k];
            float* r = tera_stage_ranges(st);                                  // vfunc +0x20
            const char* name = rd<const char*>(static_cast<const uint8_t*>(st), 0x08);
            if (std::strcmp(name, "Ground") == 0) {                            // pointer or byte compare
                const float r0 = r[0];
                r[1] = 16.0f;                                                  // str w8 (16.0), [x0, #4]
                r[0] = a64::fmul(ground_k, r0);                                // fmul s0, s11, s0
            }
        }
        const float f44 = rd<float>(v, 0x44);
        wr<float>(v, 0xcc, far_class);
        wr<float>(v, 0x14, 5.0f);
        v[0x0c] = params_kind;
        wr<float>(v, 0x18, c0);
        wr<float>(v, 0x1c, c1);
        wr<uint32_t>(v, 0x0d, keep_0d);
        wr<uint32_t>(v, kVLevelBase, 2);
        wr<float>(v, 0x28, keep_28);
        wr<float>(v, kVDistanceScale, 2.5f);
        wr<float>(v, kVProbe, 25.0f);
        v[0x34] = b34;
        v[0x35] = b35;
        wr<uint32_t>(v, 0x10, keep_10);
        wr<float>(v, 0x44, a64::fmul(distance_k, f44));                        // fmul s0, s12, s0
        wr<float>(v, 0x20, 300.0f);
        wr<float>(v, 0x24, 350.0f);
        wr<uint16_t>(v, kVFlags, (uint16_t)(rd<uint16_t>(v, kVFlags) | 0x10));
        tera_view_ranges_update(v, 1);
    }
}

void tera_view_select(uint8_t* v, const uint8_t* s, const float eye[3]) {
    tera_view_lock(v);
    const int32_t tex_count = rd<int32_t>(s, kSTextureCount);
    const uint8_t* const* tex = rd<const uint8_t* const*>(s, kSTextures);
    // B3: a kind-0 entry
    bool any = false;
    if (rd<uint32_t>(v, kVLevelBase) != 0)
        for (int32_t i = 0; i < tex_count; ++i)
            if (tex[i][0] == 0) { any = true; break; }
    if (any) {
        // B4, B32, B33: L = the rounded log2 of the root size
        const float lg = math_logf(rd<float>(s, kSRootSize)) * 1.44269502f;    // g_83e61090
        const int32_t t = fcvtzs_w(lg);
        const float frac = lg - (float)t;
        int32_t level = t;
        if (frac >= 0.5f) level = lg >= 2147483648.0f ? 0x7fffffff : (int32_t)((uint32_t)t + 1u);
        else if (frac <= -0.5f) level = lg <= -2147483648.0f ? (int32_t)0x80000000 : (int32_t)((uint32_t)t - 1u);
        // B6..B9
        const float w = rd<float>(s, kSRootSize) * rd<float>(s, kSWorldScale);   // fmul s8, s0, s1
        const float probe = rd<float>(v, kVProbe);                             // s9
        int32_t k = (int32_t)s[kSLevels] + 1;                                  // w24
        const uint8_t* e = tera_default_texture_entry();                        // [g_84cac5c8]
        for (int32_t i = 0; i < tex_count; ++i)
            if (tex[i][0] == 0) { e = tex[i]; break; }
        const uint16_t texels = rd<uint16_t>(e, 2);                            // ldr h1, [x11, #2]
        float q = w / (float)(int32_t)(1u << ((uint32_t)level & 31u));        // lsl w8, w25, w22; scvtf; fdiv
        q = q / (float)texels;                                                 // ucvtf; fdiv
        q = probe / q;
        const int32_t qt = fcvtzs_w(q);
        const uint32_t up = (!(q == (float)qt) && q >= 0.0f) ? 1u : 0u;      // fccmp s0, #0, #8, ne; cset ge
        const uint32_t patch = (uint32_t)qt + up;
        const int32_t bits = 32 - (patch == 0 ? 32 : __builtin_clz(patch));   // clz; sub w23, #0x20, w8
        // the five height queries
        float result = 0.0f;                                                   // str wzr, [sp, #0xc]
        float best = 0.0f;                                                     // movi d10
        const float pts[5][2] = {
            {eye[0], eye[2]},
            {eye[0] - probe, eye[2] - probe},
            {eye[0] - probe, probe + eye[2]},
            {probe + eye[0], eye[2] - probe},
            {probe + eye[0], probe + eye[2]},
        };
        tera_height_query(&result, pts[0], s, level, bits);
        best = fmaxnm_a64(result, best);                                       // fmaxnm s10, s0, s10
        for (int j = 1; j < 5; ++j) {
            tera_height_query(&result, pts[j], s, level, bits);
            best = result > best ? result : best;                              // fcsel gt
        }
        const float d = eye[1] - best;                                         // fsub s0, s1, s0
        const float dscale = rd<float>(v, kVDistanceScale);
        // B10, B37: count down while d >= dscale x W / 2^(k - 1)
        for (;;) {
            const int32_t km = (int32_t)((uint32_t)k - 1u);
            const float lim = dscale * (w / (float)(int32_t)(1u << ((uint32_t)km & 31u)));
            if (d < lim) break;                                                // b.pl (NaN: count down)
            k = km;
            if (km == 0) break;
        }
        // B11
        const uint8_t top = (uint8_t)((uint32_t)k - rd<uint32_t>(v, kVLevelBase) + 1u);
        v[0x37] = top;
        int32_t cls = (int32_t)s[kSLevels] - (int32_t)(int8_t)top;             // sub w8, w9, w8, sxtb
        if (cls < 0) cls = 0;                                                  // bic w8, w8, w8, asr #31
        v[0x39] = (uint8_t)(cls < 2 ? cls : 2);
    }
    // B12..B14: the stages' selection
    TeraViewContext ctx;
    ctx.view = reinterpret_cast<TeraViewParams*>(v + kVParams);
    ctx.eye[0] = eye[0];
    ctx.eye[1] = eye[1];
    ctx.eye[2] = eye[2];
    ctx.resolution = tera_view_resolution(v);                                  // [[v+0x128]] vfunc +0x60
    ctx.record_base = 0;
    {
        const int32_t n = rd<int32_t>(v, kVStageCount);
        void* const* stages = rd<void* const*>(v, kVStages);
        for (int32_t i = 0; i < n; ++i)
            tera_stage_select(stages[i], s, &ctx, (uint32_t)i, rd<uint16_t>(v, kVFlags) & 1u);
    }
    // B15..B28: the rectangle's records lose bit 3 of +5
    if (rd<uint16_t>(v, kVFlags) & 0x8) {
        const int32_t n = rd<int32_t>(v, kVStageCount);
        void* const* stages = rd<void* const*>(v, kVStages);
        for (int32_t i = 0; i < n; ++i) {
            if (stages[i] == nullptr) continue;                                // cbz x21
            const uint8_t* c = static_cast<const uint8_t*>(tera_stage_cast(stages[i]));
            if (c == nullptr) continue;
            const int32_t rn = rd<int32_t>(c, 0xa0);
            uint8_t* const* recs = rd<uint8_t* const*>(c, 0xa8);
            for (int32_t j = 0; j < rn; ++j) {
                uint8_t* r = recs[j];
                const float half = rd<float>(r, 0x10) * 0.5f;
                const float x = rd<float>(r, 0x08);
                // fcmp s3, s1; fccmp s2, s4, #2, ls; b.hi
                if (!(rd<float>(v, kVRect + 0x0) <= x + half)) continue;
                if (!(x - half <= rd<float>(v, kVRect + 0x8))) continue;
                const float z = rd<float>(r, 0x0c);
                if (!(rd<float>(v, kVRect + 0x4) <= half + z)) continue;
                if (!(z - half <= rd<float>(v, kVRect + 0xc))) continue;
                r[5] = (uint8_t)(r[5] & 0xf7u);
            }
        }
    }
    tera_view_unlock(v);
}

}  // namespace hr::port::terrain

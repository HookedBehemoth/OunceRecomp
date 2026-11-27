// The per-actor wind words (model_wind_params.h)
#include "port/model_wind_params.h"

#include <cmath>
#include <cstring>

namespace hr::port {

namespace {

float bits_f(uint32_t u) {
    float v;
    std::memcpy(&v, &u, 4);
    return v;
}

uint32_t f_bits(float v) {
    uint32_t u;
    std::memcpy(&u, &v, 4);
    return u;
}

constexpr uint32_t kDefaultNaN = 0x7fc00000u;

}  // namespace

WindVector wind_vector_average(const WindListElement* const* elements, int count) {
    WindVector v;                                                          // mov w26, #0x7fc00000  0x82dfb638
    v.y = 0.0f, v.z = 0.0f;                                                // (s11, s10 not set before the first)
    for (int k = 0; k < count; k++) {                                      // 0x82dfb66c..0x82dfbcb8
        const WindListElement& e = *elements[k];
        const int32_t b = e.b261;                                          // ldrsb x8, [x19, #0x261]
        const WindListRecord& r = *((uint32_t)b < 2 ? e.r70[b] : e.r70[0]);   // umaddl; cmp w8, #2; csel lo
        if (v.x_bits == kDefaultNaN) {                                     // cmp w26, w16          0x82dfb68c
            const uint32_t x = r.w28_x;                                    // ldr w9, [x8, #0x28]
            const bool have = x != kDefaultNaN;                            // cmp w9, w16
            v.y = have ? r.f2c_y : 0.0f;                                   // fcsel s11, s0, s14(0), ne
            v.z = have ? r.f30_z : 0.0f;                                   // fcsel s10, s1, s14, ne
            v.x_bits = have ? x : 0u;                                      // csel w26, w9, wzr, ne
        } else {
            const float x0 = bits_f(v.x_bits);
            const float rx = bits_f(r.w28_x);
            v.x_bits = f_bits(std::fma(rx - x0, 0.5f, x0));                // fsub; fmadd s0, s1, s15(0.5), s0  0x82dfb6bc
            v.y = std::fma(r.f2c_y - v.y, 0.5f, v.y);                      // fsub; fmadd s11       0x82dfb6c8
            v.z = std::fma(r.f30_z - v.z, 0.5f, v.z);                      // fsub; fmadd s10       0x82dfb6d4
        }
    }
    return v;                                                              // (empty list: 0x82dfbd28, w26 = NaN)
}

void model_wind_params_update(const WindInputs& in, const WindVector& v, float& cache_15c, float& cache_160) {
    if (!in.have_a || !in.have_u) return;                                  // 0x82dfc094, 0x82dfc09c
    WindModelList* ml = in.u_vf_f8 == in.default_vf_f8 ? in.u_q18 : hook_model_list_get(in.u_vf_f8);   // 0x82dfc0b0, 0x82dfcd3c
    if (!ml) return;                                                       // cbz x21 0x82dfc0bc / cbnz 0x82dfcd44
    if (!in.system_e740) return;                                           // 0x82dfc0d0

    // The node chain (0x82dfc0f8..0x82dfc174)
    const WindParamNode* n = in.node;
    for (;;) {
        if (n->b69 & 1) break;                                             // tbnz w8, #0           0x82dfc100
        if (!n->q10) break;                                                // 0x82dfc108
        const WindParamLink* r = n->q18;
        if (!r) break;                                                     // 0x82dfc110
        if (r->w0c_generation != n->w20) break;                            // 0x82dfc11c
        if (!r->q00_object) break;                                         // 0x82dfc128
        const WindParamNode* p = hook_chemical_param_cast(r->q00_object, in.chemical_type_id);   // blr 0x82dfc140
        if (!p) break;                                                     // cbnz x0 → 0x82dfc0f8
        n = p;
    }
    float ratio = n->f64_ratio;                                            // ldr s9, [x20, #0x64]  0x82dfc17c
    if (in.have_a && in.d && (in.d->wa8 & 0x4000)) ratio = in.d->f11c4 * ratio;   // fmul s9, s0, s9  0x82dfc1a0

    float mag = 0.0f;                                                      // movi d8               0x82dfc1a4
    if (v.x_bits != kDefaultNaN) {                                         // cmp w26, w9           0x82dfc1ac
        const float x = bits_f(v.x_bits);
        float s = v.y * v.y;                                               // fmul s1, s11, s11
        s = std::fma(x, x, s);                                             // fmadd s0, s0, s0, s1
        s = std::fma(v.z, v.z, s);                                         // fmadd s0, s10, s10, s0
        mag = std::sqrt(s);                                                // fsqrt s8              0x82dfc1c4
    }
    if (in.have_a && in.have_g && (in.g_w154 & 2)) ratio = 0.0f, mag = 0.0f;   // tst #2; fcsel x2  0x82dfc1dc..0x82dfc1e4

    const float eps = bits_f(0x34000000u);                                 // movi v1.2s, #0x34, lsl #24 (2^-23)
    {
        const uint32_t c = f_bits(cache_15c);
        // b.ls skips when |c - ratio| <= eps (an unordered compare writes)  0x82dfc1fc..0x82dfc204
        const bool skip = c != kDefaultNaN && std::fabs(bits_f(c) - ratio) <= eps;
        if (!skip) {
            const int32_t count = ml->w20_count;                           // ldr w19, [x21, #0x20] (once) 0x82dfc208
            for (int32_t i = 0; i < count; i++)                            // cmp #1; b.lt; .. cmp x19, x20 0x82dfc20c..0x82dfc240
                model_unit_material_param_set_by_name(*ml->q28_units[i], ratio, in.name_ratio);   // bl f_809856a0
            if (f_bits(ratio) == kDefaultNaN) ratio = 0.0f;                // 0x82dfc24c, 0x82dfcb1c
            cache_15c = ratio;                                             // str s9, [x27, #0x15c] 0x82dfc258
        }
    }
    {
        const uint32_t c = f_bits(cache_160);
        // fccmp s0, s1, #2, ne: with c the default NaN the flags say "above" (write)   0x82dfc270
        const bool skip = c != kDefaultNaN && std::fabs(bits_f(c) - mag) <= eps;
        if (!skip) {
            const int32_t count = ml->w20_count;                           // ldr w19, [x21, #0x20] (once) 0x82dfc278
            for (int32_t i = 0; i < count; i++)                            // 0x82dfc27c..0x82dfc2b0
                model_unit_material_param_set_by_name(*ml->q28_units[i], mag, in.name_local);    // bl f_809856a0
            if (f_bits(mag) == kDefaultNaN) mag = 0.0f;                    // 0x82dfc2bc, 0x82dfcb24
            cache_160 = mag;                                               // str s8, [x27, #0x160] 0x82dfc2c8
        }
    }
}

}  // namespace hr::port

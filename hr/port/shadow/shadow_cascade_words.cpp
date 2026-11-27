// UNVERIFIED. ubo_shadow_cascade_write 0x80425950's cascade words; see the header.
#include "port/shadow/shadow_cascade_words.h"

#include <bit>
#include <cstring>

#include "port/math/a64_arith.h"
#include "port/shadow/cascade_record_fit.h"

namespace hr::port::shadow {

void shadow_cascade_words(const SunShadowModuleView& a, uint8_t view, const float view0_inverse[12],
                          const ShadowCascadeWordDefaults& defaults, ShadowCascadeWords& out) {
    using namespace hr::port::a64;
    const float kMax = std::bit_cast<float>(0x7f7fffffu);
    const DepthShadowConfig& cfg = *a.config;
    if (cfg.create_depth_shadow != 1 || cfg.unk_4e0 != 1 || (cfg.unk_19f8 & 1) ||
        !((a.view_enable >> (view & 31)) & 1)) {                       // B9..B12 -> B40
        for (auto& m : out.matrices) std::memcpy(m, defaults.identity, 64);
        std::memcpy(out.texel, defaults.texel, 16);                    // x23 / x24 from B0
        out.splits[0] = 0.0f, out.splits[1] = out.splits[2] = out.splits[3] = kMax;
        out.bias[0] = out.bias[1] = 0.0f;
        return;
    }
    // B13
    const SunShadowView& f = a.shadows[a.shadow_count > view ? view : 0];
    const float offset = (a.override_on & 1) ? a.split_offset : 0.0f;  // fcsel s9, s1 (+0), s0, eq
    const float kSplits[4] = {0.0f, kMax, kMax, kMax};                 // g_83e400f0
    std::memcpy(out.splits, kSplits, 16);
    for (int64_t k = 0; k < 4; k++) {                                   // B14..B23
        if (k < static_cast<int64_t>(f.cascade_count)) {                // ldrsw; b.ge B25
            const CascadeFitRecord& r = f.records[static_cast<uint64_t>(k) < f.record_count ? k : 0];
            if (cfg.unk_1bd8 == 1) proj_times_view(out.matrices[k], r.tex_matrix, view0_inverse);   // B16
            else std::memcpy(out.matrices[k], r.tex_matrix, 64);       // B57
            out.splits[k] = fsub(f.cascade_near[k + 1], offset);       // B19
        } else {
            std::memcpy(out.matrices[k], defaults.identity, 64);       // B25
        }
    }
    // B26
    const float w = static_cast<float>(f.unk_408), h = static_cast<float>(f.unk_428);   // scvtf
    out.bias[0] = fdiv(cfg.shadow_bias, w);
    out.bias[1] = fdiv(cfg.shadow_bias, h);
    out.texel[0] = w, out.texel[1] = h;
    out.texel[2] = fdiv(1.0f, w), out.texel[3] = fdiv(1.0f, h);
}

}  // namespace hr::port::shadow

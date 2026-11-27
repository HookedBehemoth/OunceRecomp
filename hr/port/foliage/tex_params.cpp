// UNVERIFIED vegetation_tex_param_block_pack 0x80cb3c40 (403) and vegetation_tex_record_pack 0x80cae3f0 (871).
// Inputs and the U item: tex_params.h.
#include "port/foliage/tex_params.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"

namespace hr::port::foliage {

namespace {

void put_u32(uint8_t* p, uint32_t off, uint32_t v) { std::memcpy(p + off, &v, 4); }
void put_f32(uint8_t* p, uint32_t off, float v) { std::memcpy(p + off, &v, 4); }

/// fcvtzu w, s: toward zero, saturating; NaN and negatives give 0
uint32_t fcvtzu_w(float v) {
    if (std::isnan(v) || v <= 0.0f) return 0;
    if (v >= 4294967296.0f) return 0xffffffffu;
    return (uint32_t)v;
}

}  // namespace

void vegetation_tex_record_pack(const TexRecordSource& s, uint8_t out[0x80]) {
    if (!s.present) {                                              // 0x80cae8d8..0x80cae8f4
        put_u32(out, 0, 0x3f800000u);
        put_u32(out, 4, 0x3f800000u);
        put_u32(out, 8, 0x3f800000u);
        std::memset(out + 0xc, 0, 0x74);
        return;
    }
    std::memcpy(out, s.head, 8);                                   // 0x80cae448..0x80cae458
    put_u32(out, 8, s.head[2]);
    put_u32(out, 0xc, 0);
    for (int k = 0; k < 4; ++k) {                                  // fmadd s, x, 2.0, -1.0
        put_f32(out, 0x10 + 8 * k, std::fma(s.a_x[k], 2.0f, -1.0f));
        put_u32(out, 0x14 + 8 * k, s.a_y[k]);
    }
    for (int k = 0; k < 3; ++k) {
        put_f32(out, 0x30 + 8 * k, std::fma(s.b_x[k], 2.0f, -1.0f));
        put_u32(out, 0x34 + 8 * k, s.b_y[k]);
    }
    std::memset(out + 0x48, 0, 0x38);                              // 0x80cae860..0x80cae86c
}

void vegetation_tex_param_block_pack(const TexBlockInputs& in, const std::vector<BlockMember>& members,
                                     uint8_t* data) {
    uint8_t e[0x50];                                               // the stack entry sp+0x28 (carried, U)
    std::memset(e, 0, sizeof e);
    std::memcpy(e + 0xc, in.entry_carry, 0x44);

    for (uint32_t k = 0; k < 0x40; ++k) {
        const TexSetEntry* t = (k < in.entries.size()) ? &in.entries[k] : nullptr;   // k < [mgr+0xbd0] (b.lo)
        const bool full = t && t->present && !t->elements.empty();
        if (!full) {                                               // B2: {1, 0, 0xff}, colour 0 (1, 1, 1, 0)
            put_u32(e, 0, 1);
            put_u32(e, 4, 0);
            put_u32(e, 8, 0xff);
            put_u32(e, 0x10, 0x3f800000u);
            put_u32(e, 0x14, 0x3f800000u);
            put_u32(e, 0x18, 0x3f800000u);
            put_u32(e, 0x1c, 0);
        } else {
            const uint32_t total = (uint32_t)t->elements.size();
            const uint32_t n = ((int32_t)total < 4) ? total : 4u;  // cmp w0, #4; csel lt
            put_u32(e, 0, n);
            uint32_t ids = 0;
            for (uint32_t i = 0; i < n; ++i) {                     // 0x80cb3d54..0x80cb3ddc
                int32_t id = t->elements[i].texture_id;
                id = id < 0 ? 0 : id;                              // bic w8, w24, w24, asr #31
                id = id < 0xff ? id : 0xff;
                ids |= (uint32_t)id << ((i << 3) & 31);
            }
            put_u32(e, 4, ids);
            float mx = 0.0f, sum = 0.0f;
            for (uint32_t i = 0; i < n; ++i) {                     // 0x80cb3e04..0x80cb3e3c
                const float w = t->elements[i].weight;
                sum = w + sum;
                mx = (mx > w) ? mx : w;                            // fcsel gt
            }
            if (sum <= 0.0f) {                                     // b.ls
                put_u32(e, 8, 0xffffffffu);
                put_f32(e, 0xc, (float)n * 255.0f);                // ucvtf
            } else {
                put_f32(e, 0xc, (sum * 255.0f) / mx);
                const float inv = 1.0f / mx;
                uint32_t ws = 0;
                for (uint32_t i = 0; i < n; ++i) {
                    const float q = t->elements[i].weight * (255.0f * inv);
                    const float c = (q > 255.0f) ? 255.0f : q;     // fcsel gt
                    const float r = (q < 0.0f) ? 0.0f : c;         // fcsel mi
                    ws |= fcvtzu_w(r) << ((i << 3) & 31);
                }
                put_u32(e, 8, ws);
            }
            for (uint32_t i = 0; i < n; ++i) {                     // 0x80cb3ed4..0x80cb3f24
                const float* col = t->elements[i].color;
                put_f32(e, 0x10 + 16 * i, col[3] * col[0]);
                put_f32(e, 0x14 + 16 * i, col[3] * col[1]);
                put_f32(e, 0x18 + 16 * i, col[3] * col[2]);
                put_u32(e, 0x1c + 16 * i, 0);
            }
        }
        std::memcpy(data + members[0].offset + (uint64_t)k * 0x50, e, 0x50);   // madd x0, x25, x22(0x50), x8
    }

    if (in.record_count != 0) {                                    // 0x80cb3fd0..0x80cb4050
        uint8_t rec[0x80];
        for (uint64_t k = 0;; ++k) {
            const size_t tcount = in.records.size();
            const size_t idx = (k < tcount) ? (size_t)k : 0;       // the record pack's own clamp (w2 < [+0x18])
            if (tcount) vegetation_tex_record_pack(in.records[idx], rec);
            else vegetation_tex_record_pack(TexRecordSource{}, rec);
            std::memcpy(data + members[1].offset + k * 0x80, rec, 0x80);
            if (k + 1 >= in.record_count) break;                   // b.hs
            if (!(k < 0x7f)) break;                                // cmp x20, #0x7f; b.lo
        }
    }
}

}  // namespace hr::port::foliage

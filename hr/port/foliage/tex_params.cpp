// Verified against vegetation_tex_param_block_pack 0x80cb3c40..0x80cb4288, vegetation_tex_record_pack
// 0x80cae3f0 (871 instructions, whole), f_80caf250 0x80caf250..0x80cb0220 by line on 2026-11-27: 0 deviations fixed.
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

    tex_record_loop(in.records, in.record_count, members[1].offset, data);   // 0x80cb3fd0..0x80cb4050
}

void tex_record_loop(const std::vector<TexRecordSource>& records, uint32_t count, uint32_t offset, uint8_t* data) {
    if (count == 0) return;
    uint8_t rec[0x80];
    for (uint64_t k = 0;; ++k) {
        const size_t tcount = records.size();
        const size_t idx = (k < tcount) ? (size_t)k : 0;           // the record pack's own clamp (w2 < [+0x18])
        vegetation_tex_record_pack(tcount ? records[idx] : TexRecordSource{}, rec);
        std::memcpy(data + offset + k * 0x80, rec, 0x80);
        if (k + 1 >= count) break;                                 // b.hs
        if (!(k < 0x7f)) break;                                    // cmp #0x7f; b.lo
    }
}

const ResParamNode& res_param_owner(const ResParamNode& n, uint32_t own_byte) {
    const ResParamNode* p = &n;
    while (!(p->bytes[own_byte] & 1) && p->parent) p = p->parent;
    return *p;
}

uint32_t res_param_u32(const ResParamNode& n, uint32_t own_byte, uint32_t field) {
    uint32_t v;
    std::memcpy(&v, res_param_owner(n, own_byte).bytes.data() + field, 4);
    return v;
}

uint8_t res_param_u8(const ResParamNode& n, uint32_t own_byte, uint32_t field) {
    return res_param_owner(n, own_byte).bytes[field];
}

float res_param_f32(const ResParamNode& n, uint32_t own_byte, uint32_t field) {
    float v;
    std::memcpy(&v, res_param_owner(n, own_byte).bytes.data() + field, 4);
    return v;
}

const ResParamNode* res_param_ptr(const ResParamNode& n, uint32_t own_byte, uint32_t field) {
    for (const auto& [off, p] : res_param_owner(n, own_byte).pointers)
        if (off == field) return p;
    return nullptr;
}

void vegetation_flower_param_pack(const FlowerBlockInputs& in, const std::vector<BlockMember>& members,
                                  uint8_t* data) {
    if (in.count != 0) {
        for (uint64_t k = 0;; ++k) {                               // 0x80caf2bc..0x80caf7d4
            const FlowerEntry* e = (k < in.entries.size()) ? &in.entries[k] : nullptr;   // ldrsw [mgr+0x900]; b.ge (signed)
            if (e && e->present) {
                const ResParamNode& r = *e->res;
                const uint32_t id = e->texture_id;
                const uint32_t w44 = res_param_u32(r, 0x57, 0x44);
                const uint32_t w40 = res_param_u32(r, 0x58, 0x40);
                const uint32_t w50 = res_param_u32(r, 0x56, 0x50);
                const uint32_t w4c = res_param_u32(r, 0x59, 0x4c);
                const uint32_t w48 = res_param_u32(r, 0x5a, 0x48);
                const uint8_t b54 = res_param_u8(r, 0x5b, 0x54);
                const size_t ri = (id < (uint32_t)in.records.size()) ? id : 0;   // cmp w20, w8; csel lo
                const TexRecordSource& rec = in.records[ri];
                uint8_t* o = data + members[0].offset + (k << 6);
                put_u32(o, 0, id);
                put_u32(o, 4, w44);
                put_u32(o, 8, w40);
                put_u32(o, 0xc, w50);
                put_u32(o, 0x10, w4c);
                put_u32(o, 0x14, w48);
                put_u32(o, 0x18, b54);
                for (int i = 0; i < 4; ++i) {                      // fmadd x, 2.0, -1.0 (0x80caf6f8..)
                    put_f32(o, 0x20 + 8 * i, std::fma(rec.a_x[i], 2.0f, -1.0f));
                    put_u32(o, 0x24 + 8 * i, rec.a_y[i]);
                }
            }
            if (k + 1 >= in.count) break;                          // b.hs
            if (!(k <= 0x7e)) break;                               // cmp x25, #0x7e; b.ls
        }
    }
    tex_record_loop(in.records, (uint32_t)in.records.size(), members[1].offset, data);   // [mgr+0x738]
}

}  // namespace hr::port::foliage

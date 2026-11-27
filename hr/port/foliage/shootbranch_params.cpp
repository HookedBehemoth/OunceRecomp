// Verified against vegetation_shootbranch_params 0x80cabe50..0x80cad9c8 (1759, whole) by line on 2026-11-27: 0
// deviations fixed. Inputs: shootbranch_params.h.
#include "port/foliage/shootbranch_params.h"

#include "port/a64.h"

#include <cmath>
#include <cstring>

namespace hr::port::foliage {

namespace {

void put_u16(uint8_t* p, uint32_t off, uint16_t v) { std::memcpy(p + off, &v, 2); }
void put_u32(uint8_t* p, uint32_t off, uint32_t v) { std::memcpy(p + off, &v, 4); }
void put_f32(uint8_t* p, uint32_t off, float v) { std::memcpy(p + off, &v, 4); }

void pack(const ShootBranchInputs& in, ShootBranchTargets& out, uint64_t i, const ShootBranchSource& s) {
    const ResParamNode& r = *s.res;
    const int32_t nt = s.node_tree_value;
    const uint16_t node_tree = (uint16_t)(nt & ~(nt >> 31));            // bic w8, w8, w8, asr #31 (0x80cac1e4)
    const int32_t lk = s.leaf_lookup;
    const uint32_t leaf_id = (uint32_t)(lk & ~(lk >> 31));               // 0x80cac158
    const ResParamNode* leaf = (leaf_id < in.leaves.size()) ? in.leaves[leaf_id] : nullptr;   // cmp; b.le (signed)

    // The flags word 0x80cac344..0x80cac8a0
    uint32_t flags = res_param_u8(r, 0xcd, 0xb6);
    flags |= (uint32_t)res_param_u8(r, 0xce, 0xb0) << 1;
    flags |= (uint32_t)res_param_u8(r, 0xba, 0xb5) << 2;
    flags |= (uint32_t)res_param_u8(r, 0xbe, 0xb1) << 3;
    const uint32_t b6 = (uint32_t)res_param_u8(r, 0xbc, 0xb4) << 6;
    const uint32_t b5 = (uint32_t)res_param_u8(r, 0xbd, 0xb2) << 5;
    flags |= b6;
    flags = flags | b5 | ((uint32_t)res_param_u8(r, 0xb9, 0xae) << 7);
    if (leaf && res_param_u8(*leaf, 0x167, 0x111) == 1) flags |= 0x10u;   // orr #0x10
    else flags &= 0xffffffefu;                                           // and #0xffffffef

    const uint8_t b03 = param_unit_byte(s.f_81039000 * 0.25f);
    const uint8_t b04 = param_unit_byte(res_param_f32(r, 0xc3, 0xa8) * 0.25f);
    const uint8_t b05 = param_unit_byte(res_param_f32(r, 0xc4, 0x7c) * 0.25f);
    const uint8_t b06 = param_unit_byte(res_param_f32(r, 0xc5, 0x94) * 10.0f);
    const uint8_t b07 = param_unit_byte(std::fma(res_param_f32(r, 0xca, 0x78), 0.5f, 0.5f));   // fmadd s0, s0, s1, s1
    const uint8_t b08 = param_unit_byte(res_param_f32(r, 0xcb, 0x98) * 0.25f);
    const uint8_t b0a = param_unit_byte(res_param_f32(r, 0xc7, 0x80) * 0.25f);
    const uint8_t b0b = param_unit_byte(res_param_f32(r, 0xc8, 0x84) * 0.25f);
    const uint8_t b0e = param_unit_byte(res_param_f32(r, 0xc6, 0x88));
    const float num = res_param_f32(r, 0xc9, 0x90);
    const uint8_t b0f = param_unit_byte(num / res_param_f32(r, 0xc5, 0x94));   // fdiv s0, s11, s0

    uint32_t w10 = 0x3f800000u, w14 = 0, w18 = 0x3f800000u, w1c = 0;    // 0x80cad21c / 0x80cad224, 0x80cad2ac
    if (s.extra.present) {
        w10 = s.extra.w30;
        w14 = s.extra.w34;
        w18 = s.extra.w38;
        w1c = s.extra.w3c;
    }
    const float v8c = res_param_f32(r, 0xc2, 0x8c);
    const float hi = f32_from_bits(0x3f333333u);                         // g_83e612a4 (0.7)
    const float c8c = (v8c > hi) ? hi : v8c;                             // fcsel gt
    const float f20 = (v8c < 0.0f) ? 0.0f : c8c;                         // fcsel mi

    uint8_t* o = out.params + out.params_members[0].offset + i * 0x30;   // madd x8, x25, #0x30 (0x80cad3a4)
    o[0xa] = b0a;
    o[0xb] = b0b;
    o[0xe] = b0e;
    o[0xf] = b0f;
    put_u32(o, 0x10, w10);
    put_u32(o, 0x14, w14);
    put_u32(o, 0x18, w18);
    put_u32(o, 0x1c, w1c);
    put_f32(o, 0x20, f20);
    put_u16(o, 0, node_tree);
    o[2] = (uint8_t)flags;
    o[3] = b03;
    o[4] = b04;
    o[5] = b05;
    o[7] = b07;
    o[6] = b06;
    o[8] = b08;
    o[9] = (uint8_t)s.tex_id;
    put_u16(o, 0xc, (uint16_t)leaf_id);

    // SsboVegeBehaviour_LowTree 0x80cad404..0x80cad5c4
    const uint32_t word = (uint32_t)res_param_u8(r, 0xb7, 0xaf) | ((uint32_t)res_param_u8(r, 0xb8, 0xac) << 1);
    const BlockMember& m = out.lowtree_members[0];
    const uint64_t stride = kElementStrides[m.type * 4 + (out.lowtree_stride_col3 ? 3 : 2)];
    put_u32(out.lowtree + m.offset, (uint32_t)((i * stride) << 2), word);
}

}  // namespace

void vegetation_shootbranch_params(const ShootBranchInputs& in, ShootBranchTargets& out) {
    if (in.count == 0) return;                                           // cbz w8 (0x80cabe90)
    for (uint64_t i = 0;; ++i) {                                         // 0x80cabee0..0x80cad890
        const ShootBranchSource* s = (i < in.branches.size()) ? &in.branches[i] : nullptr;   // ldrsw [+0x840]; b.ge
        if (s && s->present) pack(in, out, i, *s);
        if (i + 1 >= in.count) break;                                    // b.hs
        if (!(i < 0x7f)) break;                                          // cmp x25, #0x7f; b.lo
    }
}

}  // namespace hr::port::foliage

// Verified against vegetation_shoot_param_register 0x80cb5d30 (4368 instructions, whole) and
// vegetation_undergrowth_leaf_params 0x80cb56e0..0x80cb5d24 by line on 2026-11-27: 0 deviations fixed.
// Inputs and U items: shoot_params.h.
#include "port/foliage/shoot_params.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"

namespace hr::port::foliage {

namespace {

void put_u32(uint8_t* p, uint32_t off, uint32_t v) { std::memcpy(p + off, &v, 4); }
void put_f32(uint8_t* p, uint32_t off, float v) { std::memcpy(p + off, &v, 4); }

/// The packers' 0..1 -> byte: c = v > 1 ? 1 : v (fcsel gt); s = v < 0 ? 0 : c * 255 (fcsel mi); floor (fcvtzs, minus
/// 1 when s is not integral and lt 0 or unordered: fccmp ..., ne; cset lt); then bic (>= 0) and min 0xff
/// (e.g. 0x80cb6588..0x80cb65d0)
uint8_t unit_byte(float v) {
    const float c = (v > 1.0f) ? 1.0f : v;
    const float m = c * 255.0f;
    const float s = (v < 0.0f) ? 0.0f : m;
    int32_t w = fcvtzs_w(s);
    const float t = (float)fcvtzs_w(s);                    // fcvtzs s2, s1; scvtf
    const bool ne = !(s == t);
    const bool lt = ne && !(s >= 0.0f);                    // lt: N != V, true when unordered
    w -= lt ? 1 : 0;
    w = w < 0 ? 0 : w;
    return (uint8_t)(w < 0xff ? w : 0xff);
}

/// (b & ~mask) | (v << shift), the full byte v (orr w, w, w, lsl #n)
void set_bit(uint8_t* p, uint32_t off, uint32_t shift, uint8_t v) {
    p[off] = (uint8_t)((p[off] & ~(1u << shift)) | ((uint32_t)v << shift));
}

struct ExtraSlot {
    uint32_t cond_own, cond_byte, ptr_own, ptr_field;   // condition byte == 1; node = [owner(ptr_own) + ptr_field]
    uint32_t sq, word, flag_bit, inv;                   // record offsets: squares (3), word, +0x40 word, bit, +0x3c, inv
};

// The four ShapeParamExtra slots in the engine's order (0x80cb8c44.., 0x80cb9048.., 0x80cb954c.., 0x80cb994c..)
constexpr ExtraSlot kSlots[4] = {
    {0x151, 0x108, 0x152, 0x38, 0x58, 0x64, 0, 0x70},
    {0x153, 0x109, 0x154, 0x48, 0x74, 0x80, 1, 0x8c},
    {0x156, 0x120, 0x157, 0x58, 0x20, 0x2c, 2, 0x38},
    {0x158, 0x122, 0x159, 0x68, 0x3c, 0x48, 3, 0x54},
};

void extra_slot(const ResParamNode& r, const ExtraSlot& k, uint8_t* rec) {
    if (res_param_u8(r, k.cond_own, k.cond_byte) != 1) {   // 0x80cb8db0: movi d0, 0; the word slot
        put_f32(rec, k.word, 0.0f);
        return;
    }
    const ResParamNode& x = *res_param_ptr(r, k.ptr_own, k.ptr_field);
    const float a = res_param_f32(x, 0x55, 0x44), b = res_param_f32(x, 0x55, 0x48), c = res_param_f32(x, 0x55, 0x4c);
    const uint32_t w50 = res_param_u32(x, 0x55, 0x50);
    put_f32(rec, k.sq + 0, a * a);
    put_f32(rec, k.sq + 4, b * b);
    put_f32(rec, k.sq + 8, c * c);
    put_u32(rec, k.word, w50);
    put_u32(rec, k.word + 4, res_param_u32(x, 0x56, 0x40));
    set_bit(rec, 0, k.flag_bit, res_param_u8(x, 0x57, 0x54));
    put_u32(rec, k.word + 8, res_param_u32(x, 0x58, 0x3c));
    const float t0 = res_param_f32(x, 0x59, 0x38);
    const float t = t0 + t0;                                // fadd
    const float lo = f32_from_bits(0x3a83126fu);            // g_83e6140c (0.001)
    const float d = (t < lo) ? lo : t;                      // fcsel mi
    put_f32(rec, k.inv, 1.0f / d);
}

}  // namespace

uint8_t param_unit_byte(float v) { return unit_byte(v); }

void vegetation_shoot_param_register(const ShootLeafSource& s, uint8_t* p, uint8_t* rec) {
    if (!s.present) {                                       // 0x80cb61b0
        p[0] = 0;
        p[1] = 0;
        rec[4] = 0;
        rec[5] = 0;
        p[0xb] = 0;
        p[4] = 0;
        return;
    }
    const ResParamNode& r = *s.res;
    const int32_t nt = s.node_tree_value;
    const uint16_t node_tree = (uint16_t)(nt & ~(nt >> 31));   // 0x80cb61cc
    uint32_t lod = 0xff;
    if (s.lod_name_set) {
        lod = s.lod_value;
        if (lod > 0x7fffffffu) lod = 0xffffffffu;           // 0x80cb613c
    }
    std::memcpy(p, &node_tree, 2);                          // 0x80cb64b8
    rec[4] = (uint8_t)s.tex_id_b;
    rec[5] = (uint8_t)s.tex_id_a;
    p[2] = 0;
    p[0xb] = (uint8_t)lod;

    p[0x17] = unit_byte(res_param_f32(r, 0x14d, 0xa8) * 0.25f);
    put_u32(p, 0x2c, res_param_u32(r, 0x14e, 0xac));
    {
        const int32_t v = (int32_t)res_param_u32(r, 0x135, 0x104);
        p[2] = (uint8_t)((p[2] & 0xfe) + (v > 0 ? 1 : 0));  // cinc gt
    }
    // The flag bits (own byte, field, byte, bit), 0x80cb6748..0x80cb7814
    struct Bit { uint16_t own, field; uint8_t off, bit; };
    static constexpr Bit kBits[] = {
        {0x15a, 0x10d, 2, 6}, {0x12b, 0x11c, 2, 1}, {0x143, 0x11b, 2, 7}, {0x130, 0x113, 2, 5},
        {0x168, 0x116, 2, 3}, {0x169, 0x10f, 2, 4}, {0x12c, 0x119, 3, 0}, {0x12d, 0x11a, 2, 2},
        {0x12e, 0x11d, 3, 1}, {0x14a, 0x11f, 3, 2}, {0x133, 0x10b, 3, 3}, {0x12a, 0x125, 3, 4},
        {0x166, 0x110, 3, 5}, {0x12f, 0x123, 3, 6}, {0x167, 0x111, 3, 7}, {0x16a, 0x11e, 9, 0},
        {0x15f, 0x112, 9, 1}, {0x14b, 0x121, 9, 2}, {0x161, 0x117, 9, 3}, {0x131, 0x115, 9, 4},
        {0x128, 0x114, 9, 5},
    };
    for (const Bit& b : kBits) set_bit(p, b.off, b.bit, res_param_u8(r, b.own, b.field));
    set_bit(rec, 0, 4, res_param_u8(r, 0x12c, 0x119));
    set_bit(rec, 0, 5, res_param_u8(r, 0x12d, 0x11a));

    p[4] = unit_byte(res_param_f32(r, 0x136, 0xf0) * 0.25f);
    p[0x10] = unit_byte(res_param_f32(r, 0x14f, 0xec));
    p[0x11] = unit_byte(res_param_f32(r, 0x150, 0xe8));
    p[5] = unit_byte(res_param_f32(r, 0x139, 0x84));
    p[6] = unit_byte(res_param_f32(r, 0x13a, 0xa0) * 10.0f);
    {
        const float num = res_param_f32(r, 0x13e, 0x9c);
        const float den = res_param_f32(r, 0x13a, 0xa0);
        p[0x15] = unit_byte(num / den);                     // fdiv s0, s8, s0
    }
    p[7] = unit_byte(std::fma(res_param_f32(r, 0x13f, 0x80), 0.5f, 0.5f));   // fmadd s0, s0, s1, s1
    p[8] = unit_byte(res_param_f32(r, 0x140, 0xa4) * 0.25f);
    p[0x16] = unit_byte(res_param_f32(r, 0x141, 0x88) * 0.5f);
    {
        const ResParamNode& o = res_param_owner(r, 0x146);
        uint32_t w[3];
        std::memcpy(w, o.bytes.data() + 0xd4, 12);
        put_u32(p, 0x20, w[0]);
        put_u32(p, 0x24, w[1]);
        put_u32(p, 0x28, w[2]);
        put_u32(rec, 0x10, w[0]);
        put_u32(rec, 0x14, w[1]);
        put_u32(rec, 0x18, w[2]);
    }
    p[0xc] = unit_byte(res_param_f32(r, 0x144, 0xe0) * 0.5f);
    p[0xd] = unit_byte((res_param_f32(r, 0x144, 0xe0) * 0.5f) * s.f_80cad9d0);   // fmul s1, s8, 0.5; fmul s0, s1, s0
    rec[6] = unit_byte(s.f_80cadbb0);
    p[0xe] = unit_byte(std::fma(res_param_f32(r, 0x148, 0xcc), 0.5f, 0.5f));
    rec[7] = unit_byte(std::fma(res_param_f32(r, 0x148, 0xcc), 0.5f, 0.5f));
    p[0xf] = unit_byte(res_param_f32(r, 0x149, 0xe4) * 0.25f);
    p[0x12] = unit_byte(res_param_f32(r, 0x13c, 0x8c) * 0.25f);
    p[0x13] = unit_byte(res_param_f32(r, 0x13d, 0x90) * 0.25f);
    p[0x14] = unit_byte(res_param_f32(r, 0x13b, 0x94));
    {
        const float v = res_param_f32(r, 0x138, 0x98);     // 0x80cb8c20: min(v, 0.7), 0 when v < 0
        const float hi = f32_from_bits(0x3f333333u);        // g_83e612a4
        const float c = (v > hi) ? hi : v;
        put_f32(rec, 0x1c, (v < 0.0f) ? 0.0f : c);
    }
    extra_slot(r, kSlots[0], rec);
    extra_slot(r, kSlots[1], rec);
    p[10] = unit_byte(res_param_f32(r, 0x155, 0xc4));
    extra_slot(r, kSlots[2], rec);
    extra_slot(r, kSlots[3], rec);

    if (!s.extra.present) {                                 // 0x80cb9e34..0x80cb9e44
        put_u32(p, 0x30, 0x3f800000u);
        put_u32(p, 0x34, 0);
        put_u32(p, 0x38, 0x3f800000u);
        put_u32(p, 0x3c, 0);
    } else {
        put_u32(p, 0x30, s.extra.w30);
        put_u32(p, 0x34, s.extra.w34);
        put_u32(p, 0x38, s.extra.w38);
        put_u32(p, 0x3c, s.extra.w3c);
    }
    p[0x18] = unit_byte(res_param_f32(r, 0x160, 0xb8));
    p[0x19] = unit_byte(res_param_f32(r, 0x162, 0xc0));
    p[0x1a] = unit_byte(res_param_f32(r, 0x127, 0xb0));
}

void vegetation_undergrowth_leaf_params(const UndergrowthInputs& in, UndergrowthTargets& out) {
    out.mgr_240 = 0;
    out.mgr_244 = in.count;
    uint8_t p[0x40], rec[0x90];
    std::memcpy(p, in.carry_param, sizeof p);
    std::memcpy(rec, in.carry_record, sizeof rec);
    for (uint64_t i = 0; i < in.count; ++i) {               // 0x80cb572c..0x80cb59c0
        const uint32_t slot = out.mgr_240 + (uint32_t)i;
        if (slot > 0x11f) break;
        const ShootLeafSource* s = (i < in.leaves.size()) ? &in.leaves[i] : nullptr;
        if (!s || !s->present) continue;
        std::memset(p + 2, 0, 9);                           // 0x80cb5810..0x80cb5830
        std::memset(p + 0xc, 0, 0x14);
        rec[0] = 0;
        rec[6] = 0;
        rec[7] = 0;
        vegetation_shoot_param_register(*s, p, rec);
        std::memcpy(out.leaf_param + out.leaf_param_members[1].offset + (uint64_t)slot * 0x40, p, 0x40);
        std::memcpy(out.leaf_record + out.leaf_record_members[1].offset + (uint64_t)slot * 0x90, rec, 0x90);
        const ResParamNode& r = *s->res;
        const uint32_t word = (uint32_t)res_param_u8(r, 0x126, 0x10c) | ((uint32_t)res_param_u8(r, 0x132, 0x10a) << 1);
        const BlockMember& m = out.ornament_members[0];
        const uint64_t stride = kElementStrides[m.type * 4 + (out.ornament_stride_col3 ? 3 : 2)];
        put_u32(out.ornament + m.offset, (uint32_t)((i * stride) << 2), word);
    }
    tex_record_loop(in.records, (uint32_t)in.records.size(), out.tex_record_members[0].offset, out.tex_records);
}

}  // namespace hr::port::foliage

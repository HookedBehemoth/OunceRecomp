// Verified against 0x8051f560 .. 0x805203e0 by line on 2026-11-27: 2 deviations fixed
#include "port/model/shape_pass_bits.h"

#include <cstring>

namespace hr::port::model {

namespace {

/// The material classes (MaterialSetEntry::state_class & 7) the pass bits switch on (0x8051f648..0x8051f738); their
/// meaning is unknown beyond what the code does with them
constexpr uint32_t kClassMask = 7;
constexpr uint32_t kClassPerView = 2;     // 0, 1: the per-view class (draw flag 0x8, cast bytes always)
constexpr uint32_t kClassCasterEnd = 6;   // 2..5: the caster classes (cast bytes with kCasterClassBit); 6, 7: neither
constexpr uint32_t kClass3 = 3;
constexpr uint32_t kClass4 = 4;

/// The pass bit 31 every material's bits start with (0x8051f5ec)
constexpr uint32_t kPassBase = 0x80000000u;
constexpr uint32_t kPassBit31Clear = 0x7fffffffu;

/// MaterialSetEntry::state bits 15 and 18 together (0x8051f710 mov / movk: 0x48000)
constexpr uint32_t kStatePair = 0x48000;

/// bfi w, src, #lsb, #1
inline uint32_t bfi1(uint32_t dst, uint32_t src, int lsb) {
    return (dst & ~(1u << lsb)) | ((src & 1u) << lsb);
}

/// What the material's pass bits decide for its view entries and shapes
struct MaterialPass {
    uint32_t pass_bits = 0;
    bool per_view = false;      // w25: class 0/1
    bool caster = false;        // [sp+4]: class 2..5
    uint16_t shape_kind = 0;    // [fp-4]: PassShape::flags bits 14..15
};

/// 0x8051f5e8..0x8051f6b8 (with the out-of-line blocks 0x8051fe24.., 0x8051ff80.., 0x8051ffbc.., 0x805200e4..): the
/// material's pass bits from its flags, class and state. The engine stores each step into the entry; only the last
/// store is seen (no reads of it between).
MaterialPass material_pass(const MaterialSetEntry& m) {
    MaterialPass out;
    uint32_t p = kPassBase;
    // 0x8051f60c..0x8051f63c, 0x8051ffbc..0x805200d0: flags bits 6..17 to pass bits 17..28
    for (int b = MaterialFlag::kPassFirstBit; b <= MaterialFlag::kPassLastBit; b++)
        if (m.flags >> b & 1) p |= 1u << (b + 11);
    const uint32_t cls = m.state_class & kClassMask;                       // 0x8051f64c ldrb; and #7
    const uint32_t s = m.state;
    if (cls < kClassPerView) {
        // 0x8051f65c..0x8051f6ac
        p = bfi1(p, s >> 13, 6);
        p = bfi1(p, s >> 14, 15);
        p = bfi1(p, s >> MaterialState::kSummary2Bit, 29);
        if (s >> 7 & 1) p = (p & 0x7ffffeffu) | 0x100;                     // 0x805200e4
        else if (s >> 8 & 1) p = (p & kPassBit31Clear) | 0x8;              // 0x805200fc
        else if (s >> 5 & 1) p |= 0x2;                                     // 0x8051fe24
        else if (s >> 15 & 1) p |= 0x200;                                  // 0x80520284
        out.per_view = true;                                               // 0x8051f6a8 w25 = 1
        out.caster = false;                                                // str wzr, [sp, #4]
        out.shape_kind = (uint16_t)(0x4000u & ~(s >> 10));                 // bic: 0x4000 unless state bit 24
    } else if (cls >= kClassCasterEnd) {
        // 0x80520294: neither
        out.shape_kind = 0x4000;
    } else {
        // 0x8051f6e8..0x8051f770: classes 2..5
        p = bfi1(p, s >> 14, 15);
        p = bfi1(p, s >> MaterialState::kSummary2Bit, 29);
        if (s >> 16 & 1) {                                                 // 0x805202a0
            const uint32_t hi = (s & 0x20000) ? 0x2000 : 0x1000;
            p = (p & kPassBit31Clear) | ((s & 0x40000) ? hi : 0x800);
        }
        const bool pair = (s & kStatePair) == kStatePair;                  // 0x8051f718
        out.caster = true;
        out.shape_kind = 0x4000;
        if (cls == kClass3) {                                              // 0x8051fe70
            p &= kPassBit31Clear;
            p |= pair ? 0x200 : 0x100;
        } else if (cls == kClass4) {                                       // 0x8051ff80
            if (!pair && (s >> 7 & 1)) p = (p & 0x7ffffbffu) | 0x400;
        } else if (pair) {                                                 // 0x805202d0: classes 2, 5
            p |= (s >> 19 & 1) ? 0x60 : 0x20;
            if (s >> 8 & 1) p |= 0x80;
        } else {                                                           // 0x8051f73c
            if (s >> 23 & 1) p = (p & kPassBit31Clear) | 0x4000;
            if (s >> 8 & 1) p = (p & 0x7ffffffeu) | 0x1;
            if (s >> 9 & 1) p = (p & 0x7ffffffdu) | 0x2;
            if (s >> 10 & 1) p = (p & 0x7ffffffbu) | 0x4;
            if (s >> 11 & 1) p = (p & kPassBit31Clear) | 0x8;
            if ((s & 0x1100) == 0x1000) p = (p & 0x7fffffefu) | 0x10;      // 0x8051fe40
        }
    }
    if (s >> MaterialState::kSummaryExcludedBit & 1) p |= 0x40000000;      // 0x8051f6b4 ldrb; tbnz #6
    out.pass_bits = p;
    return out;
}

/// The unit's view parameter for (material k, view v): the default inlined, else the virtual call
float view_param(PassUnit& unit, int32_t k, int32_t v) {
    if (unit.view_param_fn != kUnitViewParamDefault)                      // 0x8051f82c cmp; b.ne
        return call_unit_view_param(unit.view_param_fn, unit, k, v);
    return unit_view_param_default(unit, k, v);
}

/// One view entry (0x8051f804..0x8051f9c4)
void view_entry_build(PassMaterialSet& set, PassUnit& unit, uint64_t k, uint32_t v, const MaterialPass& mp,
                      uint8_t cascade_any) {
    MaterialSetEntry& m = set.materials[k];
    MaterialViewEntry& e = set.views[(k * set.view_count + v)];           // madd x21, w9, x22; madd 0xc
    const uint32_t ef = e.flags;                                           // w27
    const float param = view_param(unit, (int32_t)k, (int32_t)v);          // s0
    // 0x8051f8dc..0x8051f90c, 0x8051fc30..0x8051fc4c, 0x8052026c: the draw flags' base
    const uint32_t p = m.pass_bits;
    e.draw_flags = 0;
    e.cast_bits = 0;                                                       // strh wzr, [x24, #4]
    e.pass_bits = p;
    const uint8_t base = (uint8_t)((p >> 29) & 2);                         // pass bit 30 -> draw bit 1
    uint8_t df = base;
    e.draw_flags = df;
    if (mp.per_view) {
        df = base | 0x8;
        e.draw_flags = df;
        if (p >> 9 & 1) df = 0x18 | base;                                  // ldrb [x16, #9] bit 1
    } else if ((uint16_t)p & 0x220) {
        df = 0x10 | base;
    }
    e.draw_flags = df;
    uint32_t pass = p;                                                     // w8
    bool cast_path_per_view;                                               // B65 (true) or B148 (false)
    // 0x8051f914..0x8051f944, 0x8051f774..0x8051f7ec, 0x8051fca4.., 0x80520364..: the parameter
    if (param >= 1.0f) {                                                   // fcmp s0, s8; b.ge (NaN: not taken)
        df |= 0x1;
        e.draw_flags = df;
        if (p & kPassBase) {                                               // tbz w8, #0x1f
            if (mp.per_view) {
                uint32_t w10 = bfi1(p, ef >> ViewEntryFlag::kPassBit2Bit, 2);   // 0x8051f784
                e.pass_bits = w10;
                if (!(ef >> ViewEntryFlag::kTranslucentBit & 1)) {         // 0x805200dc
                    pass = w10 & kPassBit31Clear;
                    e.pass_bits = pass;
                } else {
                    const uint32_t s = m.state;                            // 0x8051f798 ldr w11, [x18]
                    if (((p & 0x108) | (s & 0x200000)) == 0) {
                        w10 |= (s & 0x100000) ? 0x20 : 0x10;
                        e.pass_bits = w10;
                    }
                    if (ef >> ViewEntryFlag::kPass0Bit & 1) w10 |= 0x1;    // 0x8052028c
                    const uint32_t low = w10 & 0x203;
                    pass = low == 0 ? w10 : (w10 & kPassBit31Clear);       // ands; csel eq
                    if ((low | (ef & 4)) != 0) e.pass_bits = pass;         // cbz w10 -> no store
                }
                cast_path_per_view = true;
            } else {
                if (p >> 5 & 1) {                                          // 0x80520364
                    pass = p & kPassBit31Clear;
                    e.pass_bits = pass;
                } else if (!(ef >> ViewEntryFlag::kTranslucentBit & 1)) {  // 0x8051fca8 -> 0x8052036c
                    pass = p & kPassBit31Clear;
                    e.pass_bits = pass;
                }
                cast_path_per_view = false;
            }
        } else {
            cast_path_per_view = mp.per_view;                              // 0x8051f944
        }
    } else {
        // 0x8051f91c..0x8051f940: fcmp s0, #0.0; ccmp w10, #0, #0, le; b.eq (NaN: le taken)
        if (ef >> ViewEntryFlag::kTranslucentBit & 1) {
            const uint32_t positive = set.materials[(int64_t)(int32_t)k].flags & MaterialFlag::kPositiveParam;
            if (param > 0.0f || positive != 0) {
                df |= 0x4;
                e.draw_flags = df;
            }
        }
        cast_path_per_view = mp.per_view;
    }
    // 0x8051f948..0x8051f96c, 0x8051f7f0.., 0x8051fc14..0x8051fc2c: the cast byte (e+5)
    if (cast_path_per_view) {
        if (m.state & MaterialState::kCastMask) e.cast_bits = CastBits::kStaticCast;   // 0x8051f7f4
        if (ef & ViewEntryFlag::kCastMask)
            e.cast_bits = (uint8_t)((cascade_any & m.cascade_mask) | CastBits::kCascades);   // 0x8051f95c
    } else if (mp.caster && (m.state >> MaterialState::kCasterClassBit & 1) && (ef & ViewEntryFlag::kCastMask)) {
        e.cast_bits = (uint8_t)((cascade_any & m.cascade_mask) | CastBits::kCascades);
    }
    // 0x8051f970..0x8051f984, 0x8051fe60: the draw flags' clear
    const bool clear = (m.state & MaterialState::kDrawClear) ? true : (ef >> ViewEntryFlag::kDrawClearBit & 1) != 0;
    if (clear) e.draw_flags = (uint8_t)(df & 0x1a);
    // 0x8051f988..0x8051f9c4, 0x805201c4..0x8052021c: the entry's flags bits 5..16 to pass bits 17..28
    for (int b = ViewEntryFlag::kPassFirstBit; b <= ViewEntryFlag::kPassLastBit; b++)
        if (ef >> b & 1) pass |= 1u << (b + 12);
    if (ef & 0x1ffe0) e.pass_bits = pass;
}

/// 0x8051f9e0..0x8051faac: the shapes of material k get the kind bits; their models' view caches are marked
void shapes_mark(PassUnit& unit, uint64_t k, uint16_t kind) {
    const int32_t n = unit.shape_count_fn == kUnitShapeCountDefault       // 0x8051f9f0 cmp; b.ne
                          ? (int32_t)unit.shape_count
                          : call_unit_shape_count(unit.shape_count_fn, unit);
    if (n < 1) return;                                                     // cmp w0, #1; b.lt
    const uint64_t count = (uint32_t)n;                                    // mov w23, w0
    for (uint64_t i = 0; i != count; i++) {
        PassShape* shape = unit.shape_get_fn == kUnitShapeGetDefault      // 0x8051fa28 cmp x8, x24
                               ? unit.shapes[i]
                               : call_unit_shape_get(unit.shape_get_fn, unit, (int32_t)i);
        if (!shape || k != shape->material) continue;                      // cbz; cmp x21, x8
        shape->flags = (uint16_t)((shape->flags & kShapeKindKeep) | kind); // 0x8051fa58..0x8051fa64
        if (!shape->unit) continue;
        PassMaterialSet* other = shape->unit->material_set;                    // [[shape+8]+0x38]
        if (!other || other->view_count == 0) continue;
        uint64_t off = kViewCacheRebuildOffset;
        uint64_t j = 0;
        do {                                                               // 0x8051fa88..0x8051faa8
            j++;
            other->view_caches[off] |= 1;
            off += kViewCacheStride;
        } while (j < other->view_count);                                   // ldrb; cmp; b.hs
    }
}

/// g_83e7fcb0 .. 0x83e803d0 (main's rodata 0x83c67000..0x8486c080, no relocations in it): the 8-byte words
/// param_type_size reads for types 0x1c..0xff. Only 0x1c..0x1e are the table (srt2d, srt3d, texsrt); the rest is the
/// following rodata, read as is for an out-of-table type byte.
constexpr uint32_t kTypeSizeTableCount = 0x100 - 0x1c;
constexpr uint64_t kTypeSizeTable[kTypeSizeTableCount] = {
    0x0000000000000018ull, 0x0000000000000030ull, 0x0000000000000018ull, 0x3f8000003f800000ull,
    0x7f8000003f800000ull, 0x0000000300000001ull, 0x3838383800000002ull, 0x3838383838383838ull,
    0x3838383838383838ull, 0x0808080808080808ull, 0x0808080808080808ull, 0x0000383838383808ull,
    0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull,
    0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull,
    0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull,
    0x0400000000000000ull, 0x0404040404040404ull, 0x0404040000000404ull, 0x0404040400000004ull,
    0x0404040000040404ull, 0x0404040404000400ull, 0x0404040404040404ull, 0x0404000004040404ull,
    0x0404040404040404ull, 0x0404040404040404ull, 0x0202020202020404ull, 0x0202020202020202ull,
    0x0202020202020202ull, 0x0202020202020202ull, 0x0202020202020202ull, 0x0202020202020202ull,
    0x0202020202020202ull, 0x0202020202020202ull, 0x0202020202020202ull, 0x1010101002020202ull,
    0x0e0e0e0e371e1e10ull, 0x06060606060e0e0eull, 0x0606060606060606ull, 0x0606060606060606ull,
    0x0606060606060606ull, 0x0606060606060606ull, 0x0606060606060606ull, 0x0a06060606060606ull,
    0x0a0a0a0a0a0a0a0aull, 0x0c0c0c0a0a0a0a0aull, 0x120c0c0c0c0c0c0cull, 0x0000000812121212ull,
    0x8000000000000000ull, 0x4000000020000000ull, 0x0000008060000000ull, 0x0000020000000100ull,
    0x0000080000000400ull, 0x0000002000001000ull, 0x0002000000000800ull, 0x2000000000800000ull,
    0xfffff7ffffffffdfull, 0xff7ffffffffdffffull, 0x0000000ddfffffffull, 0x324640002b223915ull,
    0x0000000000001b4bull, 0x0000000000000004ull, 0x0000000000000008ull, 0x000000000000000cull,
    0x0000000000000010ull, 0x0000000000000004ull, 0x0000000000000004ull, 0x0000000000000008ull,
    0x0000000000000008ull, 0x000000000000000cull, 0x0000000000000010ull, 0x0000000000000004ull,
    0x0000000000000004ull, 0x0000000000000004ull, 0x0000000000000004ull, 0x0000000000000004ull,
    0x0000000000000004ull, 0x0000000000000008ull, 0x0000000000000004ull, 0x0000000000000004ull,
    0x0000000000000004ull, 0x0000000600000007ull, 0x0000000100000005ull, 0x0000000300000002ull,
    0x0000000300000004ull, 0x0000000600000004ull, 0x0000000900000008ull, 0x000001840000000aull,
    0x0000018700000186ull, 0x0000018500000188ull, 0x0000000000000000ull, 0x0000000000000000ull,
    0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull,
    0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull,
    0x0000000b0000000bull, 0x0000000b0000000bull, 0x0000000b0000000bull, 0x0000000b0000000bull,
    0x0000000b0000000bull, 0x0000000b0000000bull, 0x0000000b0000000bull, 0x0000000b0000000bull,
    0x000000000000000bull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000100000001ull,
    0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull,
    0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull,
    0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull,
    0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull,
    0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull,
    0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull,
    0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull,
    0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull,
    0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull,
    0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull,
    0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull,
    0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull,
    0x0000000100000001ull, 0x0000000100000001ull, 0x0000000100000001ull, 0x0000000200000001ull,
    0x0000000200000002ull, 0x0000000200000002ull, 0x0000000200000002ull, 0x0000000200000002ull,
    0x0000000200000002ull, 0x0000000100000001ull, 0x0000000200000001ull, 0x0000000200000002ull,
    0x0000000100000002ull, 0x0000000100000001ull, 0x0000000200000002ull, 0x0000000200000002ull,
    0x0000000200000002ull, 0x0000000100000002ull, 0x0000000200000001ull, 0x0000000200000002ull,
    0x0000000200000001ull, 0x0000000200000001ull, 0x0000000200000002ull, 0x0000000200000002ull,
    0x0000000200000002ull, 0x0000000200000002ull, 0x0000000200000002ull, 0x0000000200000002ull,
    0x0000000200000002ull, 0x0000000200000002ull, 0x0000000100000001ull, 0x0000000200000002ull,
    0x0000000200000002ull, 0x0000000200000002ull, 0x0000000200000002ull, 0x0000000200000002ull,
    0x0000000200000002ull, 0x0000000200000002ull, 0x0000000200000002ull, 0x0000000200000002ull,
    0x0000000200000002ull, 0x0000000300000003ull, 0x0000000300000003ull, 0x0000000300000003ull,
    0x0000000300000003ull, 0x0000000300000003ull, 0x0000000300000003ull, 0x0000000300000003ull,
    0x0000000300000003ull, 0x0000000300000003ull, 0x0000000300000003ull, 0x0000000300000003ull,
    0x0000000300000003ull, 0x0000000300000003ull, 0x0000000300000003ull, 0x0000000300000003ull,
    0x0000000300000003ull, 0x0000000300000003ull, 0x0000000300000003ull, 0x0000000300000003ull,
};

}  // namespace

uint64_t param_type_size(uint32_t type) {
    if ((int32_t)type <= 0xf) return ((type & 3) << 2) + 4;               // cmp #0xf; b.gt; ubfiz; add
    if (type <= 0x1b) return (uint64_t)(((type - 0x10) >> 2) + 2) << 4;   // b.hi; ubfiz x0, x8, #4
    const uint32_t i = type - 0x1c;                                        // ldr x0, [x9, w8, uxtw #3]
    return i < kTypeSizeTableCount ? kTypeSizeTable[i] : 0;                // past 0xff: not reached (a byte)
}

float unit_view_param_default(const PassUnit& unit, int32_t material, int32_t view) {
    const int64_t k = material;                                            // sxtw x14
    const ViewParamMaterial& mat = unit.material_pointers ? *unit.material_pointers[k] : unit.materials[k];
    const int16_t index = mat.shading->params->view_param;                 // ldrh [[[mat]+0x88]+0xc]
    if (index == -1) return 1.0f;                                          // cmp w8, #0xffff
    const block::ParamRecord& rec = (*mat.shading->table)->records[index]; // sxth; smaddl 0x18
    const uint64_t size = param_type_size(rec.type);
    const uint32_t words = (uint32_t)(size >> 2);                          // lsr x11, x0, #2
    // f_80d12740: cmp w19, w8; csel lt; ldr s0, [x9, w8, sxtw #2] (the inlined copy: b.ge, uxtw; the same for the
    // build's views 0..255)
    const int32_t component = view < (int32_t)words ? view : 0;
    float value;
    const uint8_t* at = mat.values + rec.value_offset + (int64_t)component * 4;
    std::memcpy(&value, at, 4);
    return value;
}

void model_shape_pass_bits_build(PassMaterialSet& set, PassUnit& unit) {
    const uint32_t n = set.material_count;                                 // 0x8051f588 ldrh
    set.summary = 0;
    set.pass_flags_any = 0;
    set.cull_bits = 0;
    if (n == 0) return;
    for (uint64_t k = 0; k != n; k++) {
        MaterialSetEntry& m = set.materials[k];
        // 0x8051f5dc..0x8051facc: the rebuild
        if (m.flags & MaterialFlag::kRebuild) {
            const uint8_t cascade_any = set.cascade_mask_any & CastBits::kCascadeMask;   // 0x8051f600, 0x8051f6c4
            const MaterialPass mp = material_pass(m);
            m.pass_bits = mp.pass_bits;
            const uint32_t views = set.view_count;                         // 0x8051f6bc
            for (uint32_t v = 0; v != views; v++) view_entry_build(set, unit, k, v, mp, cascade_any);
            shapes_mark(unit, k, mp.shape_kind);
            m.flags &= ~MaterialFlag::kRebuild;                            // 0x8051fac4
        }
        // 0x8051fad0..0x8051fb30: the material's summary bits
        if (!(m.state >> MaterialState::kSummaryExcludedBit & 1)) {
            if (m.flags & MaterialFlag::kSummary8) set.summary |= 0x8;
            if (m.flags & MaterialFlag::kSummary10) set.summary |= 0x10;
            if (m.state & MaterialState::kSummary20) set.summary |= 0x20;
            if (m.state >> MaterialState::kSummary2Bit & 1) set.summary |= 0x2;
            if (m.state >> MaterialState::kSummary40Bit & 1) set.summary |= 0x40;
            for (int b = MaterialFlag::kPassFirstBit; b <= MaterialFlag::kPassLastBit; b++)   // 0x8051fb04..
                if (m.flags >> b & 1) set.summary |= 1u << (b + 1);
        }
        // 0x8051fb34..0x8051fb8c: the view entries' summary bits and the cast bytes' OR (R+0x2c)
        const uint32_t views = set.view_count;
        const MaterialViewEntry* e = set.views + k * views;                // madd x28, x9
        for (uint32_t c = views; c != 0; c--, e++) {
            set.cull_bits |= e->cast_bits;
            if (e->draw_flags >> 1 & 1) set.summary |= 0x4;
            if (e->draw_flags >> 2 & 1) set.summary |= 0x100000;
            if ((e->draw_flags & 9) == 1 && ((e->pass_bits >> 8) & 0x30) != 0) set.summary |= 0x1;   // ldrb [x12, #5]
        }
        // 0x8051fb90..0x8051fbd4: every pass flag bit tested and ORed in turn
        set.pass_flags_any |= m.pass_flags;
    }
}

}  // namespace hr::port::model

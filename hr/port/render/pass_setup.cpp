// The pass setup: render_pass_desc_init with its key builders, and f_80553cd0; the overview is in
// render/pass_setup.h. The key is kept as its 0xc0 engine bytes; every store is the code's (its offset is the key's,
// sp - 8 in render_pass_desc_init). Stores to the same bytes are kept in the code's order where they overlap.
#include "port/render/pass_setup.h"

#include <bit>
#include <cstring>

#include "port/math/a64_arith.h"
#include "port/render/pass_jobs.h"
#include "port/shadow/cascade_pass_key.h"

namespace hr::port::render {

namespace {

using shadow::CascadePassKey;
using shadow::ViewElement;

constexpr uint64_t kMax2 = 0x7f7fffff7f7fffffull;      // FLT_MAX, FLT_MAX
constexpr uint64_t kNegMax2 = 0xff7fffffff7fffffull;   // -FLT_MAX, -FLT_MAX
constexpr uint64_t kOnes2 = 0x3f8000003f800000ull;     // 1, 1
constexpr uint64_t kZeroOne = 0x3f80000000000000ull;   // 0, 1
constexpr uint64_t kOne32 = 0x3f800000ull;             // 1, 0
constexpr uint64_t kWordAll = 0xffffffffull;           // mov w, #-1
constexpr uint64_t kMaskVtableLiteral = 0x84c2a0c8ull; // &g_84c2a0b8 + 0x10 (f_80555f00, f_80b659c0, f_80555c30)
constexpr uint64_t kKeyVtableLiteral = 0x84baa218ull;  // &g_84baa208 + 0x10 (f_80555f00, f_834a7d10, f_80555c30)
constexpr uint32_t kCascadeName = 0x83e1754au;         // "Model(DepthShadow/ZOnly)" (pass_key_depth_shadow_cascade)
constexpr uint8_t kReflectionByte8 = 0x5c;             // f_8360c100's x2

// The names (string addresses in the image)
namespace Name {
constexpr uint64_t kStaticDepthShadow = 0x83cd6c0d;    // "Model(StaticDepthShadow/ZOnly)"
constexpr uint64_t kZPrePass = 0x83d95531, kZPrePassSelectable = 0x83da1b0a;
constexpr uint64_t kZPrePassBlend = 0x83ccae37;
constexpr uint64_t kGBufferOpa = 0x83dd5689, kGBufferXluSeal = 0x83dd56a6, kGBufferOpaBlend = 0x83dae54d;
constexpr uint64_t kGBufferXluToOpa = 0x83e1743d, kGBufferXlu = 0x83d214a7;
constexpr uint64_t kPreDeferred = 0x83d61954, kPreDeferredXlu = 0x83d47992, kDeferred = 0x83cfc8ce;
constexpr uint64_t kReflectionOpa = 0x83cf0783, kReflectionZOpa = 0x83de2c9a, kReflectionXlu = 0x83d14c21;
constexpr uint64_t kReflectionZXlu = 0x83def7fc;
constexpr uint64_t kDepthSilhouette = 0x83dfcafd, kAfterDepthSilhouette = 0x83d7b9f1, kOpa = 0x83cfc8e5;
constexpr uint64_t kXluDepthFill = 0x83e324fe, kXluSeal = 0x83def81e, kOpaWater = 0x83ccadfc, kXluWater = 0x83ce3b0b;
constexpr uint64_t kXlu = 0x83d2149c, kOpaIndirect = 0x83d6e7f6, kXluIndirect = 0x83def82d;
constexpr uint64_t kXluIndirectPtcl = 0x83d14c37, kReducedBuffer = 0x83cf07a3, kReducedBufferQuat = 0x83e3ee64;
constexpr uint64_t kAfterToneMapping = 0x83dd561e, kOutlineZOnly = 0x83d085a6, kOutlineOpa = 0x83d95514;
}  // namespace Name

/// The key's bytes
struct Key {
    uint8_t* b;
    template <class T> void st(uint32_t o, T v) const { std::memcpy(b + o, &v, sizeof v); }
    void st8(uint32_t o, uint64_t v) const { st<uint8_t>(o, (uint8_t)v); }
    void st16(uint32_t o, uint64_t v) const { st<uint16_t>(o, (uint16_t)v); }
    void st32(uint32_t o, uint64_t v) const { st<uint32_t>(o, (uint32_t)v); }
    void st64(uint32_t o, uint64_t v) const { st<uint64_t>(o, v); }
    void copy(uint32_t o, const void* p, size_t n) const { std::memcpy(b + o, p, n); }
    uint32_t ld32(uint32_t o) const { uint32_t v; std::memcpy(&v, b + o, 4); return v; }
};

uint32_t max0(int32_t w) { return (uint32_t)w & ~(uint32_t)(w >> 31); }   // bic w, w, w, asr #31
int32_t min0(int32_t w) { return (int32_t)((uint32_t)w & (uint32_t)(w >> 31)); }   // and w, w, w, asr #31
uint32_t f32_bits(float f) { return std::bit_cast<uint32_t>(f); }

uint32_t fcvtzu_s(float v) {                           // fcvtzu s, s: saturating, NaN 0
    if (a64::is_nan(v) || v <= -1.0f) return 0;
    if (v >= 4294967296.0f) return 0xffffffffu;
    return v < 0.0f ? 0u : (uint32_t)v;
}

/// The view's configuration entry (C+0x10 + 0x53d8 · (slot below C+8, else 0))
const PassConfigEntry& config_entry(const PassConfig& c, const ViewElement& e) {
    const uint32_t slot = e.view_slot;
    return c.entries[c.entry_count > slot ? slot : 0u];                    // cmp; csel hi; umaddl
}

/// The defaults (0x805544a8..0x8055455c): every byte but +0x58..+0x6f, +0xac..+0xaf, +0xba, +0xbb
void key_defaults(const Key& k, const PassKeyImage& img) {
    k.st32(0x38, 0);                                                       // str wzr, [sp, #0x40]
    k.st32(0x4c, 0);
    k.st64(0x00, 0x1700000000ull);                                         // stp x14, x15, [sp, #8]
    k.st64(0x08, 0xffff00000000ull);
    k.st64(0x20, kWordAll);                                                // stp x17, x18, [sp, #0x28]
    k.st64(0x28, 1);
    k.st64(0x30, ~0ull);
    k.st64(0x3c, kOnes2);
    k.st64(0x44, kOnes2);
    k.st64(0x10, 0xffffffff00000000ull);                                   // stp x16, xzr, [sp, #0x18]
    k.st64(0x18, 0);
    k.st64(0x80, kNegMax2);
    k.st64(0x70, img.default_name);                                        // stp x13, x14, [sp, #0x78]
    k.st64(0x78, kMax2);
    k.st64(0x50, img.mask_vtable + 0x10);
    k.st64(0xa4, kZeroOne);
    k.st64(0x88, img.key_vtable + 0x10);                                   // stp x12, x14, [sp, #0x90]
    k.st64(0x90, kMax2);
    k.st64(0x98, kNegMax2);
    k.st64(0xb0, 0);
    k.st16(0xb8, 0);
    k.st32(0xbc, 0);
    k.st32(0xa0, img.unk_a0);                                              // w[[g_84cb4c38]]
}

/// The inlined cases' common fields (their stp at sp+8 .. sp+0x54)
void key_head(const Key& k, uint64_t w00, uint64_t w08, uint64_t w10, uint64_t w18) {
    k.st32(0x38, 0);
    k.st32(0x4c, 0);
    k.st64(0x00, w00);
    k.st64(0x08, w08);
    k.st64(0x10, w10);
    k.st64(0x18, w18);
    k.st64(0x20, kWordAll);
    k.st64(0x28, 1);
    k.st64(0x30, ~0ull);
    k.st64(0x3c, kOnes2);
    k.st64(0x44, kOnes2);
}

/// The inlined cases' common tail (B46 / B23 / B14 / B94 ...): the name, unbounded rectangles, hint
void key_tail(const Key& k, uint64_t name, const PassKeyImage& img, uint32_t hint) {
    k.st64(0xb0, 0);
    k.st16(0xb8, 0);
    k.st64(0x70, name);
    k.st64(0x78, kMax2);
    k.st64(0x80, kNegMax2);
    k.st64(0x88, img.key_vtable + 0x10);
    k.st64(0xa4, kZeroOne);
    k.st64(0x50, img.mask_vtable + 0x10);
    k.st64(0x58, 0);
    k.st64(0x90, kMax2);
    k.st64(0x98, kNegMax2);
    k.st64(0x60, 0);
    k.st64(0x68, 0);
    k.st32(0xa0, img.unk_a0);
    k.st32(0xbc, hint);
}

/// A rectangle block: scissor 16 bytes to +0x78, viewport 16 to +0x90, depth 8 to +0xa0 and 4 to +0xa8
void key_rects(const Key& k, const uint32_t* scissor, const uint32_t* viewport, const uint32_t* depth) {
    k.copy(0x78, scissor, 16);
    k.copy(0x90, viewport, 16);
    k.copy(0xa8, depth + 2, 4);
    k.copy(0xa0, depth, 8);
}

/// B51 / B52 / B98: byte +0xb0 = b0, +0xb1..+0xb7 = 0, +0xb8 = b8, +0xb9 = 0
void key_bytes(const Key& k, uint32_t b0, uint32_t b8) {
    k.st8(0xb0, b0);
    k.st32(0xb1, 0);
    k.st32(0xb4, 0);
    k.st8(0xb8, b8);
    k.st8(0xb9, 0);
}

void key_out(const Key& k, const uint8_t out[10]) {
    k.copy(0xb0, out, 8);
    k.copy(0xb8, out + 8, 2);
}

/// f_80555f00 (key, &name, w2..w7, [sp]): f_80555e40's base
void key_base_static(const Key& k, uint64_t name, uint32_t w2, uint32_t w3, uint32_t w4, uint32_t w5, uint32_t w6,
                     uint32_t w7, uint32_t s0, const PassKeyImage& img) {
    k.st32(0x00, w2);
    k.st32(0x04, w3);
    k.st32(0x08, w4);
    k.st32(0x0c, w6);
    k.st64(0x18, w5);
    k.st64(0x20, kWordAll);
    k.st64(0x38, kZeroOne);
    k.st64(0x40, kOnes2);
    k.st64(0x28, 1);
    k.st64(0x30, ~0ull);
    k.st64(0x48, kOne32);
    k.st64(0x50, kMaskVtableLiteral);
    k.st32(0x10, w7);
    k.st32(0x14, s0);
    k.st64(0xa4, kZeroOne);
    k.st64(0xb0, 0);
    k.st16(0xb8, 0);
    k.st32(0xbc, 0);
    k.st64(0x60, 0);
    k.st64(0x68, 0);
    k.st64(0x90, kMax2);
    k.st64(0x98, kNegMax2);
    k.st64(0x58, 0);
    k.st64(0x80, kNegMax2);
    k.st64(0x88, kKeyVtableLiteral);
    k.st64(0x70, name);
    k.st64(0x78, kMax2);
    k.st32(0xa0, img.unk_a0);                                              // w[[g_84cb4c38]]
}

/// f_80b659c0 (key, &name, w2, w3, w4, w5, w6)
void key_base(const Key& k, uint64_t name, uint32_t w2, uint32_t w3, uint32_t w4, uint32_t w5, uint32_t w6,
              const PassKeyImage& img) {
    k.st32(0x00, w2);
    k.st32(0x04, w3);
    k.st32(0x08, w4);
    k.st32(0x14, w6);
    k.st64(0x0c, 0xffff);
    k.st64(0x18, w5);
    k.st64(0x20, kWordAll);
    k.st64(0x28, 1);
    k.st64(0x30, ~0ull);
    k.st64(0x38, kZeroOne);
    k.st64(0x40, kOnes2);
    k.st64(0x48, kOne32);
    k.st64(0x50, kMaskVtableLiteral);
    k.st64(0x70, name);
    k.st64(0x78, kMax2);
    k.st64(0x80, kNegMax2);
    k.st64(0x88, img.key_vtable + 0x10);                                   // [g_84ca9cf0] + 0x10
    k.st64(0xa4, kZeroOne);
    k.st64(0x90, kMax2);
    k.st64(0x98, kNegMax2);
    k.st64(0xb0, 0);
    k.st16(0xb8, 0);
    k.st32(0xbc, 0);
    k.st64(0x60, 0);
    k.st64(0x68, 0);
    k.st64(0x58, 0);
    k.st32(0xa0, img.unk_a0);                                              // w[g_84e9f6b8]
}

/// f_80555e40 (A, key, E): index 0, the static depth shadow
void key_static_depth_shadow(const Key& k, const shadow::ShadowModule& a, const PassKeyImage& img) {
    key_base_static(k, Name::kStaticDepthShadow, 0x10, 8, 9, 0x400000, 0xffff, 0x10, 0, img);
    int32_t w = a.unk_e14;
    float s0 = (float)max0(w), s1 = (float)min0(w);                        // ucvtf, scvtf
    k.st32(0x78, f32_bits(s1));
    k.st32(0x7c, f32_bits(s1));
    k.st32(0x80, f32_bits(s0));
    k.st32(0x84, f32_bits(s0));
    w = a.unk_e14;
    s1 = (float)min0(w);
    s0 = (float)max0(w);
    k.st32(0x90, f32_bits(s1));
    k.st32(0x94, f32_bits(s1));
    k.st32(0x98, f32_bits(s0));
    k.st32(0x9c, f32_bits(s0));
    k.st32(0xa0, img.unk_a0);
    k.st64(0xa4, kZeroOne);
    k.st64(0xb0, 0);
    k.st8(0xb9, 0);
    k.st8(0xb8, a.unk_e08);
}

/// f_80555c30 (L+0x1b58, key, E): index 5, the z pre-pass
void key_zprepass(const Key& k, const PassPipeline& l, const ViewElement& e, const PassKeyImage& img) {
    const PassConfig& c = *l.config;
    const PassConfigEntry& entry = config_entry(c, e);
    const TargetFormat& x = *entry.format;
    const uint32_t bit6 = e.unk_54dc & 0x40;
    uint64_t flags = (l.unk_2ef9 & 2) ? 0x101 : 1;                         // csinc
    if (l.deferred->unk_5c0 & (bit6 >> 6)) flags |= 0x40000000;
    uint64_t name;
    uint32_t kind, item;
    if (l.deferred->unk_1188 & 1) {                                        // B5
        name = Name::kZPrePassSelectable;
        kind = 2;
        item = 0x40;
    } else {                                                               // B1
        flags |= 0x1800000;
        kind = 3;
        item = 0x10;
        name = Name::kZPrePass;
    }
    k.st32(0x00, item);
    k.st32(0x38, 0);
    k.st32(0x4c, 0);
    k.st64(0x04, 2);
    k.st64(0x0c, 0xffff);
    k.st32(0x14, 4);
    k.st64(0x18, flags);
    k.st64(0x20, kWordAll);
    k.st32(0x30, kWordAll);
    k.st64(0x28, 1);
    k.st64(0x3c, kOnes2);
    k.st64(0x44, kOnes2);
    k.st64(0x70, name);
    k.st64(0x78, kMax2);
    k.st64(0x80, kNegMax2);
    k.st64(0x88, kKeyVtableLiteral);
    k.st32(0xa0, img.unk_a0);                                              // w[g_84e9f6b8]
    k.st64(0xa4, kZeroOne);
    k.st64(0xb0, 0);
    k.st64(0x90, kMax2);
    k.st64(0x98, kNegMax2);
    k.st16(0xb8, 0);
    k.st32(0xbc, 0);
    k.st64(0x60, 0);
    k.st64(0x68, 0);
    k.st32(0x34, kind);
    k.st64(0x50, kMaskVtableLiteral);
    k.st64(0x58, 0);
    k.copy(0x78, entry.scissor, 16);
    k.copy(0x90, entry.viewport, 16);
    k.copy(0xa8, entry.depth + 2, 4);
    k.copy(0xa0, entry.depth, 8);
    uint8_t out[10];
    if ((x.flags_510 | x.flags_aa8) & 0x1f) {
        target_channels(x, c, 0, out);
    } else {                                                               // B3
        std::memset(out, 0, sizeof out);
        out[0] = (uint8_t)c.unk_20;
        out[8] = (uint8_t)c.unk_24;
    }
    key_out(k, out);
}

/// f_8360e5f0 / e740 / e870 / e9a0 (L+0x1b58, key, E): indices 7..0xa, the G-buffer passes
void key_gbuffer(const Key& k, const PassPipeline& l, const ViewElement& e, int32_t index, const PassKeyImage& img) {
    const PassConfig& c = *l.config;
    const PassConfigEntry& entry = config_entry(c, e);
    const TargetFormat& x = *entry.format;
    switch (index) {
    case 7: {
        const bool b = l.deferred->unk_700 & ((e.unk_54dc & 0x40) >> 6);
        key_base(k, Name::kGBufferOpa, 0x10, 3, 0, b ? 0x46800001u : 0x06800001u, 7, img);
        k.st32(0x34, 4);
        break;
    }
    case 8:
        key_base(k, Name::kGBufferXluSeal, 0x200, 3, 0, 0x4c00000, 8, img);
        k.st32(0x34, 5);
        break;
    case 9:
        key_base(k, Name::kGBufferOpaBlend, 0x20, 3, 0, 0x4800001, 9, img);
        k.st32(0x34, 6);
        break;
    default:
        key_base(k, Name::kGBufferXluToOpa, 0x40, 0, 0, 0x4841000, 0xa, img);
        k.st32(0x34, 7);
        break;
    }
    if (index == 10)
        key_rects(k, entry.scissor_b, entry.viewport_b, entry.depth_b);
    else
        key_rects(k, entry.scissor, entry.viewport, entry.depth);
    uint8_t out[10];
    target_channels(x, c, 0, out);
    key_out(k, out);
    if (index == 7 || index == 8) {
        k.st64(0x20, x.unk_15a8);
        k.st32(0x28, x.unk_15b0);
    } else if (index == 9) {
        k.st64(0x20, x.unk_15b4);
        k.st32(0x28, x.unk_15bc);
    }
    if (index != 7) k.st32(0xbc, 2);
}

/// f_8360e4d0 (L+0x1b58, key, E, outline_zonly): indices 0x21 (1), 0x22 (0)
void key_outline(const Key& k, const PassPipeline& l, const ViewElement& e, bool zonly, const PassKeyImage& img) {
    if (zonly)
        key_base(k, Name::kOutlineZOnly, 4, 1, 0, 0x800002, 0xf, img);
    else
        key_base(k, Name::kOutlineOpa, 4, 5, 0, 0x801000, 0x10, img);
    const PassConfig& c = *l.config;
    const PassConfigEntry& entry = config_entry(c, e);
    key_rects(k, entry.scissor, entry.viewport, entry.depth);
    k.st32(0xb1, 0);
    k.st32(0xb4, 0);
    k.st8(0xb9, 0);
    k.st8(0xb0, c.unk_20);
    k.st8(0xb8, c.unk_24);
    k.st32(0xbc, 2);
}

/// B103 / B104: indices 0xf..0x12, the reflection passes
void key_reflection(const Key& k, const PassPipeline& l, const ViewElement& e, uint64_t name,
                    const PassKeyImage& img) {
    key_head(k, 0x620000000ull, 0xffff00000003ull, 0x300000000ull, 0);
    key_tail(k, name, img, 1);
    const ReflectionTarget* r = l.reflection;
    if (r == nullptr) return;
    const PassConfigEntry& entry = config_entry(*l.config, e);
    const float x0 = std::bit_cast<float>(entry.scissor[0]), y0 = std::bit_cast<float>(entry.scissor[1]);
    const float x1 = std::bit_cast<float>(entry.scissor[2]), y1 = std::bit_cast<float>(entry.scissor[3]);
    float w = (float)fcvtzu_s(a64::fsub(x1, x0));                          // fsub; fcvtzu; ucvtf
    float h = (float)fcvtzu_s(a64::fsub(y1, y0));
    w = a64::fmul(std::bit_cast<float>(r->scale_x), w);
    h = a64::fmul(std::bit_cast<float>(r->scale_y), h);
    const float zero = 0.0f;
    const float minx = w > 0.0f ? zero : w, maxx = a64::fmaxnm(w, zero);   // fcsel gt; fmaxnm
    const float miny = h > 0.0f ? zero : h, maxy = a64::fmaxnm(h, zero);
    k.st32(0x78, f32_bits(minx));
    k.st32(0x7c, f32_bits(miny));
    k.st32(0x80, f32_bits(maxx));
    k.st32(0x84, f32_bits(maxy));
    // f_834a7d10 (out, rect): out+8 the rectangle, out+0x18 w[g_84e9f6b8], 0, 1
    k.st32(0x90, f32_bits(minx));
    k.st32(0x94, f32_bits(miny));
    k.st32(0x98, f32_bits(maxx));
    k.st32(0x9c, f32_bits(maxy));
    k.st64(0xa0, img.unk_a0);
    k.st32(0xa8, 0x3f800000u);
    // f_8360c100 (R) -> f_8353a260 (out, table[R+0x2e8], 0x5c)
    uint8_t out[10] = {};
    out[0] = (uint8_t)img.format_table[(int64_t)r->format_index];
    out[8] = kReflectionByte8;
    key_out(k, out);
}

/// B28..B44: index 0x20, after tone mapping
void key_after_tone_mapping(const Key& k, const PassPipeline& l, const ViewElement& e, const PassSetupHooks& hooks,
                            const PassKeyImage& img) {
    key_head(k, 0x4000, 0xffff00000000ull, 0x1a00000000ull, 0);
    key_tail(k, Name::kAfterToneMapping, img, 3);
    const DeferredSettings& d = *l.deferred;
    bool gate = d.unk_9a0 == 1 && l.unk_27c0 == 1 && std::bit_cast<float>(l.unk_29f8) > 0.0f;   // B79, B80
    if (!gate && d.unk_9c0 == 1 && l.tone_gate->on == 1 &&
        (l.tone_gate->view_mask & (1u << (e.view_slot & 31))) != 0)        // B29..B31
        gate = true;
    if (!gate && (l.unk_2ee1 & 8)) gate = true;                            // B107
    if (!gate && tone_target_gate(l, e, hooks)) gate = true;               // B108
    const PassConfigEntry& entry = config_entry(*l.config, e);
    const bool high = gate && (entry.flags & 2);                           // B32
    k.copy(0x78, high ? entry.scissor : entry.scissor_50, 16);             // B34
    k.copy(0x90, high ? entry.viewport : entry.viewport_20, 16);
    const uint32_t* depth = high ? entry.depth : entry.depth_30;
    k.copy(0xa8, depth + 2, 4);
    k.copy(0xa0, depth, 8);
    const ChannelObject* const* ch = high ? entry.channels : entry.channels_60;
    for (int j = 0; j < 9; j++) k.st8(0xb0 + j, ch[j] ? ch[j]->unk_c0 : 0);   // B35..B44
}

}  // namespace

void target_channels(const TargetFormat& x, const PassConfig& c, uint32_t set, uint8_t out[10]) {
    const uint32_t b10 = set == 0 ? c.unk_20 : c.unk_44;                   // ldp w10, w9 / B9
    const uint32_t b9 = set == 0 ? c.unk_24 : c.unk_30;
    std::memset(out, 0, 10);
    const uint32_t flags = set == 0 ? x.flags_510 : x.flags_aa8;           // [X + 0x598 set + 0x510]
    auto put = [&](int8_t slot, uint32_t v) {
        if (slot >= 0 && slot < 10) out[slot] = (uint8_t)v;                // (slots outside 0..9: not modelled)
    };
    if (flags & 1) put(x.slot_c60, x.value_b40);
    if (flags & 2) put(x.slot_d88, x.value_c68);
    if (flags & 4) put(x.slot_eb0, x.value_d90);
    if (flags & 8) put(x.slot_fd8, b10);
    if (flags & 0x10) put(x.slot_1100, x.value_fe0);
    out[8] = (uint8_t)b9;
}

bool tone_target_gate(const PassPipeline& l, const ViewElement& e, const PassSetupHooks& hooks) {
    if (l.unk_2ef9 & 1) return true;                                       // B7
    if (l.unk_2ee1 & 4) return true;                                       // B8
    bool b = hooks.vfx_view_has_emitters ? hooks.vfx_view_has_emitters(e, 0x13) : false;
    // E+0x5228 bit 0: pass entry 0x20's on bit (+0x3828 + 0xd0 · 0x20)
    if (!b && !(e.passes[0x20].flags & shadow::PassEntry::kOn)) return false;   // B4
    return (l.config->flags >> 12) & 1;                                    // B6: byte +0x19 bit 4
}

void render_pass_desc_init(PassPipeline& l, ViewElement& e, int32_t index, const PassKeyImage& img,
                           const PassSetupHooks& hooks, const CascadePassKey* residue) {
    if (index < 0 || index >= shadow::kPassEntries) return;                // (not modelled: see the header)
    QueueLayer& layer = *l.layer;
    // B0..B3, B6..B9, B110: the queue
    const uint32_t q = shadow::pass_queue_index(index, e.unk_54dc);
    const int64_t s = e.queue_set;                                         // ldrsb
    const int64_t set = layer.view_limit > (uint32_t)s ? s : 0;            // cmp w11, w9; csel hi
    ViewQueue& queue = layer.views[set].queues[q];
    CascadePassKey key;
    if (residue)
        std::memcpy(&key, residue, sizeof key);
    else
        std::memset(&key, 0, sizeof key);
    const Key k{reinterpret_cast<uint8_t*>(&key)};
    key_defaults(k, img);
    // B4: the cases
    const shadow::ShadowModule& a = *l.shadow;
    switch (index) {
    case 0:                                                                // B83
        key_static_depth_shadow(k, a, img);
        break;
    case 1: case 2: case 3: case 4: {                                      // B5
        const shadow::PassKeyConstants pc{kCascadeName, img.mask_vtable, img.key_vtable, img.unk_a0};
        shadow::pass_key_depth_shadow_cascade(a, key, e, (uint32_t)(index - 1), 0, pc);
        break;
    }
    case 5:                                                                // B20
        key_zprepass(k, l, e, img);
        break;
    case 6: {                                                              // B24..B27
        const PassConfig& c = *l.config;
        const PassConfigEntry& entry = config_entry(c, e);
        const TargetFormat& x = *entry.format;
        key_head(k, 0x200000020ull, 0xffff00000000ull, 0x400000000ull, 0x1800001);
        k.st32(0x34, 6);
        key_tail(k, Name::kZPrePassBlend, img, 0);
        key_rects(k, entry.scissor, entry.viewport, entry.depth);
        uint8_t out[10];
        if ((x.flags_510 | x.flags_aa8) & 0x1f) {
            target_channels(x, c, 0, out);                                 // B111
        } else {                                                           // B25
            std::memset(out, 0, sizeof out);
            out[0] = (uint8_t)c.unk_20;
            out[8] = (uint8_t)c.unk_24;
        }
        key_out(k, out);
        k.st32(0xbc, 2);
        break;
    }
    case 7: case 8: case 9: case 10:                                       // B88..B91
        key_gbuffer(k, l, e, index, img);
        break;
    case 11: case 12: {                                                    // B92..B95, B27
        key_head(k, index == 11 ? 0x1000 : 0x2000, 0xffff00000001ull,
                 index == 11 ? 0xb00000000ull : 0xc00000000ull, 0);
        key_tail(k, index == 11 ? Name::kPreDeferred : Name::kPreDeferredXlu, img, 0);
        const ShadingSet* sh = l.shading;
        if (sh == nullptr) {
            k.st32(0xbc, 2);
            break;
        }
        const uint32_t slot = e.view_slot;
        const ShadingRecord& rec = sh->records[sh->record_count > slot ? slot : 0u];
        k.st64(0x20, (uint64_t)rec.unk_294 | 0x100000000ull);
        k.st32(0xbc, 2);
        const PassConfigEntry& entry = config_entry(*l.config, e);
        key_rects(k, entry.scissor_b, entry.viewport_b, entry.depth_b);
        k.copy(0xb0, rec.bytes_02, 8);                                     // ldur x8, [x8, #2]
        k.copy(0xb8, rec.bytes_02 + 8, 2);                                 // ldrh [x8, #0xa]
        break;
    }
    case 13: {                                                             // B21
        const PassConfig& c = *l.config;
        const PassConfigEntry& entry = config_entry(c, e);
        const TargetFormat& x = *entry.format;
        key_head(k, 0x300000020ull, 0xffff00000000ull, 0xd00000000ull, 0x4000000);
        key_tail(k, Name::kGBufferXlu, img, 0);
        k.st32(0x34, 8);
        key_rects(k, entry.scissor, entry.viewport, entry.depth);
        uint8_t out[10];
        target_channels(x, c, 0, out);
        k.st32(0xbc, 2);
        key_out(k, out);
        k.st64(0x20, x.unk_15b4);
        k.st32(0x28, x.unk_15bc);
        break;
    }
    case 15: case 16: case 17: case 18:                                    // B100..B104
        key_reflection(k, l, e,
                       index == 15 ? Name::kReflectionOpa : index == 16 ? Name::kReflectionZOpa
                       : index == 17 ? Name::kReflectionXlu : Name::kReflectionZXlu, img);
        break;
    case 24: case 25: {                                                    // B13, B12, B14
        key_head(k, index == 24 ? 0x100 : 0x400, 0xffff00000000ull, 0x1300000000ull, 0x4800000);
        key_tail(k, index == 24 ? Name::kOpaWater : Name::kXluWater, img, 2);
        const PassConfig& c = *l.config;
        const PassConfigEntry& entry = config_entry(c, e);
        if (l.settings->unk_1588 != 0)
            key_rects(k, entry.scissor_b, entry.viewport_b, entry.depth_b);
        else
            key_rects(k, entry.scissor, entry.viewport, entry.depth);
        key_bytes(k, c.unk_44, c.unk_30);
        break;
    }
    case 30: case 31: {                                                    // B96, B97, B98
        key_head(k, index == 30 ? 4 : 8, 0xffff00000001ull, index == 30 ? 0x1600000000ull : 0x1700000000ull,
                 0x4800000);
        key_tail(k, index == 30 ? Name::kReducedBuffer : Name::kReducedBufferQuat, img, 3);
        const PassConfig& c = *l.config;
        const PassConfigEntry& entry = config_entry(c, e);
        if (index == 30)
            key_rects(k, entry.scissor_b, entry.viewport_b, entry.depth_b);
        else
            key_rects(k, entry.scissor_c, entry.viewport_c, entry.depth_c);
        key_bytes(k, c.unk_44, index == 30 ? c.unk_30 : c.unk_3c);
        break;
    }
    case 32:                                                               // B28
        key_after_tone_mapping(k, l, e, hooks, img);
        break;
    case 33: case 34:                                                      // B85..B87
        key_outline(k, l, e, index == 33, img);
        break;
    default: {
        // The cases B48..B52 end in: 14, 19..23, 26..29 (main rectangles, bytes PassConfig +0x20 / +0x24)
        uint64_t w00, w10, w18 = 0x4800000, name;
        uint32_t hint = 2;
        switch (index) {
        case 14: w00 = 0x800; w10 = 0xe00000000ull; w18 = 0; name = Name::kDeferred; break;   // B99
        case 19: w00 = 0x400000001ull; w10 = 0xf00000000ull; w18 = 0x1002; name = Name::kDepthSilhouette; break;
        case 20: w00 = 3; w10 = 0xf00000000ull; w18 = 0x800000; name = Name::kAfterDepthSilhouette; break;
        case 21: w00 = 0; w10 = 0xf00000000ull; name = Name::kOpa; hint = 0; break;          // B15 (below)
        case 22: w00 = 0x10; w10 = 0xf00000000ull; name = Name::kXluDepthFill; break;          // B18
        case 23: w00 = 0x100; w10 = 0x1200000000ull; w18 = 0x4c00000; name = Name::kXluSeal; break;   // B17
        case 26: w00 = 0x80000000ull; w10 = 0x1400000000ull; name = Name::kXlu; hint = 0; break;   // B11
        case 27: w00 = 8; w10 = 0x1500000000ull; name = Name::kOpaIndirect; break;             // B45
        case 28: w00 = 1; w10 = 0x1500000000ull; name = Name::kXluIndirect; hint = 3; break;   // B10, B23
        default: w00 = 2; w10 = 0x1500000000ull; name = Name::kXluIndirectPtcl; hint = 3; break;   // 29: B22
        }
        if (index == 21) {                                                 // B15
            w18 = (l.config->flags & 0x2000) == 0 ? 0x86800000ull : 0x286800000ull;
            w00 = (l.unk_3b24 & 0x20000) == 0 ? 0x80000000u : 0x80000200u;
        }
        key_head(k, w00, 0xffff00000000ull, w10, w18);
        if (index == 21) k.st32(0x34, 1);
        key_tail(k, name, img, hint);
        const PassConfig& c = *l.config;
        const PassConfigEntry& entry = config_entry(c, e);
        key_rects(k, entry.scissor, entry.viewport, entry.depth);          // B48..B50
        key_bytes(k, c.unk_20, c.unk_24);                                  // B51, B52
        break;
    }
    }
    // B53..B57, B70, B82: the registration
    const uint32_t registered = queue.registered_mask;
    const uint32_t item = k.ld32(0x00);
    k.st32(0x4c, registered);
    bool present = (queue.present_mask & item) != 0;
    if (queue.record_count <= 0) present = false;
    if (!present) return;
    if (!(l.pass_enable[index] & 1)) return;
    if (key.pass_flags & 1) queue.registered_mask = registered | item;     // ldrb [sp, #0x20] bit 0
    shadow::PassEntry& entry = e.passes[index];
    std::memcpy(&entry.key, &key, sizeof key);
    entry.flags |= shadow::PassEntry::kOn;
    // B57..B68: the job entries
    if (!((layer.jobs.unk_3b15 >> JobList::kJobsOnBit3b15) & 1)) return;
    if (!(l.pass_enable[index] & 2)) return;
    queue_jobs_cut(layer.jobs, &e, &queue, &entry.key);
}

void view_passes_create(PassPipeline& l, ViewElement& e, const PassKeyImage& img, const PassSetupHooks& hooks,
                        const CascadePassKey* residue) {
    const shadow::ShadowModule& a = *l.shadow;
    const shadow::ShadowSettings& ss = *a.settings;
    const PassConfig& c = *l.config;                                       // x23, read once
    auto pass = [&](int32_t i) { render_pass_desc_init(l, e, i, img, hooks, residue); };
    // B0..B12: the cascades
    if (ss.create_depth_shadow == 1 && ss.unk_4e0 == 1 && !(ss.unk_19f8 & 1)) {
        const uint32_t slot = e.view_slot;
        if (a.view_enable & (1u << (slot & 31))) {
            const uint32_t count = a.shadow_count;
            int64_t first;
            if ((a.override_on & 1) && (int32_t)slot == (int32_t)a.override_view) {   // B5, B92
                const int32_t o = a.override_shadow;
                first = count > (uint32_t)o ? (int64_t)o : 0;
            } else {
                first = count > slot ? (int64_t)slot : 0;
            }
            const int64_t own = count > slot ? (int64_t)slot : 0;
            if (first == own) {
                const shadow::SunShadowPass& f = a.shadows[own];
                if (f.cascade_count >= 1) {
                    int64_t i = 0;
                    do {
                        i++;
                        pass((int32_t)i);
                    } while (i < (int64_t)f.cascade_count);
                }
            }
        }
    }
    // B13..B16, B74: index 0
    if ((e.unk_54dc & 4) && (a.flags & 1) && ss.unk_520 == 1 && (a.unk_e2c & 3)) pass(0);
    // B17, B77..B79
    if (l.reflection != nullptr && l.probe_settings->unk_560 == 1 && ((e.unk_54d8 >> 14) & 1)) {
        pass(0xf);
        pass(0x11);
    }
    // B18..B22
    if (l.deferred->unk_580 == 1 && (e.unk_54dc & 0x10)) {
        pass(5);
        if (!(l.settings->unk_5a0 & 1)) pass(6);
        if (e.unk_54dc & 0x800) {
            QueueLayer& layer = *l.layer;
            const int64_t s = e.queue_set;
            const int64_t set = layer.view_limit > (uint32_t)s ? s : 0;
            QueueView& v = layer.views[set];
            v.queues[0].registered_mask = v.queues[5].registered_mask;     // +0x1f4 = +0x6f4
        }
    }
    // B23, B80
    {
        const TargetFormat& x = *config_entry(c, e).format;
        if ((x.flags_510 | x.flags_aa8) & 0x1f) {
            pass(7);
            pass(8);
            pass(9);
        }
    }
    // B24, B81..B85
    if (l.deferred->unk_6e0 == 1 && l.unk_2ee8 >= 1 && l.shading != nullptr && ((l.shading->flags_8 >> 1) & 1)) {
        if (l.settings->unk_7e0 == 1) pass(0xa);
        pass(0xb);
        pass(0xc);
    }
    if (l.settings->unk_7e0 == 1) pass(0xd);                               // B25
    if (l.deferred->unk_6e0 == 1 && l.unk_2ee8 >= 1) pass(0xe);            // B27, B86
    if (l.settings->unk_720 == 1) {                                        // B28
        pass(0x15);
        pass(0x14);
    }
    if (l.unk_2ed0 != 0 && l.deferred->unk_740 == 1) {                     // B30, B87
        pass(0x21);
        pass(0x22);
    }
    if (l.settings->unk_760 == 1) pass(0x13);                              // B31
    if (l.settings->unk_7c0 == 1) {
        pass(0x18);
        pass(0x19);
    }
    if (l.settings->unk_7e0 == 1) {
        pass(0x16);
        pass(0x1a);
    }
    if (l.settings->unk_780 == 1) pass(0x17);
    if (l.settings->unk_800 == 1) {
        pass(0x1b);
        pass(0x1c);
        pass(0x1d);
    }
    // B41..B44, B89, B90
    if ((c.flags & 4) && (config_entry(c, e).flags_6 & 2)) pass(0x1e);
    if ((~c.flags & 0xc) == 0 && (config_entry(c, e).flags_6 & 4)) pass(0x1f);
    pass(0x20);                                                            // B45
    // B45..B71: the probe set
    ProbeSet* x = l.probes;
    if (x != nullptr && l.probe_settings->unk_540 == 1 && (e.unk_54dc & 4)) {
        const int32_t n = x->entry_count;                                  // ldrsw
        x->list_count = 0;
        if (n != 0) {
            int32_t index = 0;                                             // w12
            for (int32_t j = 0; j < n; j++) {                              // (a negative count: not modelled)
                const ProbeEntry& p = x->entries[j];
                if (p.unk_160 == 0) continue;
                int32_t b = p.first;
                if (b > 5) continue;
                const int32_t last = p.last;
                const int32_t end = last < 6 ? last : 6;
                if (last <= b) continue;
                do {                                                       // B54
                    const uint32_t ctr = (uint32_t)x->list_count;
                    x->list_count = (int32_t)(ctr + 1);
                    const uint32_t at = ctr < x->list_limit ? ctr : 0u;   // csel lo
                    x->list[(int32_t)at] = index;                          // sxtw
                    index++;
                    b++;
                } while (b < end);
            }
            // B56..B71 (the bound 2 · X+0xf10: re-read only after a cut; nothing in between writes it)
            const int32_t bound = x->list_count;
            if (bound >= 1) {
                for (int32_t i = 0; i < (int32_t)((uint32_t)bound << 1); i++) {
                    const uint32_t ki = (uint32_t)i < x->key_limit ? (uint32_t)i : 0u;
                    queue_jobs_cut(l.layer->jobs, x->pass, &x->queues[i & 1], &x->keys[ki]);
                }
            }
        }
    }
    // B72, B73: the listener
    if (l.listener != 0 && hooks.listener_event) hooks.listener_event(l, e, 3);
}

}  // namespace hr::port::render

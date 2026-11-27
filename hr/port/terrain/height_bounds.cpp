// Verified against 0x83a71270..0x83a712f8, 0x802fa780..0x802fa900, 0x802fa900..0x802fa9f4, 0x83a71300..0x83a7167c
// (the format 0x14 path; the hand-over at 0x83a71490), 0x83a72dc0..0x83a72e48 and 0x83a72a40..0x83a72d90 by line on
// 2026-11-27: 0 deviations fixed (and by differential test, hr/port/tests/terrain_height_bounds/).
// f_83a71270, f_802fa780, f_802fa900, f_83a71300 (format 0x14), f_83a72dc0, f_83a72a40: see height_bounds.h.
// Exactness: the integer arithmetic is the code's 32-bit (wrapping, zero-extended where the code adds a w register to
// an x register); the compares are its fcsel / fcmp conditions (ge, mi, gt and b.gt / b.mi: false on NaN); the
// conversions fcvtzs (saturating, NaN 0), ucvtf / scvtf; the two fdivs through port/math/a64_arith.h (0 / 0 the default
// NaN 0x7fc00000); no fused operations. The other float results (the pyramid's x 65535, the q14 ends) only reach
// fcvtzs, where a NaN's sign does not matter.
#include "port/terrain/height_bounds.h"

#include <cstring>

#include "port/a64.h"
#include "port/math/a64_arith.h"

namespace hr::port::terrain {
namespace {

template <typename T>
T rd(const uint8_t* p, uint64_t o) {
    T v;
    std::memcpy(&v, p + o, sizeof(T));
    return v;
}
template <typename T>
void wr(uint8_t* p, uint64_t o, T v) {
    std::memcpy(p + o, &v, sizeof(T));
}

// the descriptor (TeraDescriptor)
constexpr uint32_t kDTexels = 0x02;    // h: n
constexpr uint32_t kDBorder = 0x04;    // b
constexpr uint32_t kDFormat = 0x05;    // b
constexpr uint32_t kDFlags = 0x06;     // w (unaligned): bits 12..14 the layer count - 1
constexpr uint32_t kDSlot = 0x01;      // b
// the data object
constexpr uint32_t kDataTexels = 0x4c0;
constexpr uint32_t kDataBounds = 0x4c8;
// the type object
constexpr uint32_t kTypeOffsets = 0x08;    // 15 words
constexpr uint32_t kTypeTotal = 0x40;      // offsets[14]

/// g_83f8ce48 (42 words): the formats 0x30..0x59 as f_802fa780 maps them
constexpr uint32_t kHeaderFormatMap[42] = {
    0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x01, 0x03, 0x0a, 0x0c, 0x2c, 0x2f, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e,
    0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22};
/// g_83f8d1e8 (42 bytes): the formats 0x30..0x59 as f_83a71300 maps them (the same values)
constexpr uint8_t kBuildFormatMap[42] = {
    0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x01, 0x03, 0x0a, 0x0c, 0x2c, 0x2f, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e,
    0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22};
/// g_83f8d214 (57 words): bytes per texel of format i + 1
constexpr int32_t kBuildTexelBytes[57] = {
    1, 0, 1, 0, 2, 0, 2, 0, 2, 2, 0, 2, 0, 2, 2, 2, 2, 0, 0, 4, 4, 0, 4, 0, 4, 4, 0, 0, 0, 4, 0, 4, 0, 4, 4, 0, 0, 0, 8,
    8, 0, 8, 0, 8, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1};

/// popcount(mask & ~(-1 << slot)) as the code computes it (lsl by the register: the slot mod 32)
uint32_t below(uint32_t mask, uint32_t slot) {
    uint32_t v = mask & ~(0xffffffffu << (slot & 31));
    v = v - ((v >> 1) & 0x55555555u);
    v = (v & 0x33333333u) + ((v >> 2) & 0x33333333u);
    v = (v + (v >> 4)) & 0x0f0f0f0fu;
    return (v * 0x01010101u) >> 24;
}

/// f_83a72dc0 / f_83a72a40's conversion of a range end to int16 fixed point (2^14): the low end rounds down, the high
/// end up, both saturated. The low: w = fcvtzs(v, #14) - (s != t && !(s >= 0)) with s = v x 16384, t =
/// scvtf(fcvtzs(s)) (fcmp s, t; movi 0; fccmp s, 0, #0, ne; cset lt: NaN counts as below); the high: w + (s != t &&
/// s >= 0) (fccmp s, 0, #8, ne; cset ge).
/// (the sub / add wrap: a saturated 0x7fffffff + 1 is -0x80000000, so the high end of a value past 2^17 is -0x8000)
int32_t q14_saturate(uint32_t u) {
    int32_t w = (int32_t)u;
    w = w > -0x8000 ? w : -0x8000;    // cmn #0x8000; csel gt
    return w < 0x7fff ? w : 0x7fff;   // csel lt
}
int32_t q14_low(float v) {
    const float s = v * 16384.0f;
    const float t = (float)fcvtzs_w(s);
    const uint32_t below_zero = (s != t) ? !(s >= 0.0f) : 0;
    return q14_saturate((uint32_t)fcvtzs_w(s) - below_zero);
}
int32_t q14_high(float v) {
    const float s = v * 16384.0f;
    const float t = (float)fcvtzs_w(s);
    const uint32_t at_or_above = (s != t) ? (s >= 0.0f) : 0;
    return q14_saturate((uint32_t)fcvtzs_w(s) + at_or_above);
}

/// One of f_83a71300's level 0 ends: 1 above 1, 0 below 0 (the fmul skipped), else x 65535; fcvtzs, the low 16 bits
uint16_t unit_u16(float v) {
    float s = 1.0f;
    if (!(v > 1.0f)) s = v;                     // b.gt
    if (v < 0.0f) s = 0.0f;                     // b.mi: movi, the fmul skipped
    else s = s * 65535.0f;                      // w12 = 0x477fff00
    return (uint16_t)fcvtzs_w(s);
}

}  // namespace

// ============================================================================================================
// f_83a71270
// ============================================================================================================

void tera_height_bounds_layout(uint8_t* type, TeraBoundsLayout* layout, const uint8_t* desc) {
    uint32_t n = rd<uint16_t>(desc, kDTexels);
    layout->align = 4;                                                  // str x8 (4): +0 = 4, +4 = 0
    layout->size = 0;
    uint32_t k = 0, offset = 0;
    if (n >= 2) {
        bool more;
        do {
            wr<uint32_t>(type, kTypeOffsets + 4 * k, offset);
            k++;
            more = n >= 4;                                              // cmp w11, #4; b.hs
            n >>= 1;
            const uint32_t align = layout->align, size = layout->size;
            offset = (size + (n * n << 2) + align - 1) & (0u - align);
            layout->size = offset;
        } while (more);
        if (k - 1 > 0xd) return;                                        // cmp x10, #0xd; b.hi
    }
    for (; k < 15; k++) wr<uint32_t>(type, kTypeOffsets + 4 * k, offset);
}

// ============================================================================================================
// f_802fa780 / f_802fa900
// ============================================================================================================

uint32_t tera_cpu_image_header(uint8_t* header, const uint8_t* data, const uint8_t* desc) {
    uint32_t format = desc[kDFormat];
    if (format - 0x30 < 0x2a) format = kHeaderFormatMap[(format - 0x30) & 0xff];
    const uint32_t n = rd<uint16_t>(desc, kDTexels);
    const uint32_t b = desc[kDBorder];
    const uint32_t stride = tera_texture_format_info(format)[8];
    // ucvtf s0, w10; ucvtf s1, w9; fdiv: n = 0 gives +inf, or with b = 0 the default NaN (0x7fc00000)
    const float offset = hr::port::a64::fdiv((float)b, (float)n);
    const uint32_t dim = n + (b << 1);
    // the stores of zero (0x802fa7f0..0x802fa8b4), in the code's ranges: each level's bytes +0x0..+0xe and
    // +0x10..+0x1f (its byte +0xf is kept), byte +1, half-word +2
    header[1] = 0;
    wr<uint16_t>(header, 2, 0);
    for (uint32_t k = 0; k < 15; k++) {
        uint8_t* l = header + 8 + 0x20 * k;
        std::memset(l, 0, 0xf);
        std::memset(l + 0x10, 0, 0x10);
    }
    const uint32_t size = dim * stride * dim;
    const uint32_t flags = rd<uint32_t>(desc, kDFlags);
    wr<uint16_t>(header, 0x1c, (uint16_t)n);                            // level 0 scale
    wr<uint16_t>(header, 0x1e, (uint16_t)n);
    wr<uint16_t>(header, 0x14, (uint16_t)format);                       // level 0 format
    wr<uint64_t>(header, 0x08, rd<uint64_t>(data, kDataTexels));        // level 0 texels
    wr<uint16_t>(header, 0x18, (uint16_t)dim);                          // level 0 dims
    wr<uint16_t>(header, 0x1a, (uint16_t)dim);
    header[0x16] = (uint8_t)stride;
    wr<uint16_t>(header, 2, 1);
    header[1] = 1;
    wr<uint32_t>(header, 0x10, size);
    wr<float>(header, 0x20, offset);
    wr<float>(header, 0x24, offset);
    header[0] = (uint8_t)(((flags >> 12) & 7) + 1);
    return size;
}

void tera_height_bounds_header(const uint8_t* type, uint8_t* header, const uint8_t* data, const uint8_t* desc) {
    tera_cpu_image_header(header, data, desc);
    uint32_t n = rd<uint16_t>(desc, kDTexels);
    if (n < 2) return;
    uint32_t mask = rd<uint16_t>(header, 2);
    uint32_t count = header[1];
    uint32_t level = 2;
    for (uint32_t k = 0;; k++) {
        uint8_t* l = header + 0x20 * k;                                 // x1 (level k + 1 at +0x28)
        const uint64_t texels = rd<uint64_t>(data, kDataBounds) + (uint64_t)rd<uint32_t>(type, kTypeOffsets + 4 * k);
        const uint32_t flags = rd<uint32_t>(desc, kDFlags);
        wr<uint16_t>(l, 0x34, 0x15);
        l[0x36] = 4;
        wr<uint64_t>(l, 0x28, texels);
        const float half = (float)((n >> 1) & 0xffff);
        mask |= 1u << ((level - 1) & 31);
        wr<uint16_t>(header, 2, (uint16_t)mask);
        const float offset = hr::port::a64::fdiv(0.0f, half);           // movi d0; fdiv s1, s0, s1 (half >= 1: +0)
        header[0] = (uint8_t)(((flags >> 12) & 7) + 1);
        const uint32_t c = level > count ? level : count;               // cmp w13, w11; csel hi
        level++;
        count = c & 0xff;
        header[1] = (uint8_t)c;
        wr<float>(l, 0x40, offset);
        wr<float>(l, 0x44, offset);
        const bool more = n > 3;                                        // cmp w12, #3; b.hi
        n >>= 1;
        wr<uint16_t>(l, 0x38, (uint16_t)n);
        wr<uint16_t>(l, 0x3a, (uint16_t)n);
        wr<uint16_t>(l, 0x3c, (uint16_t)n);
        wr<uint16_t>(l, 0x3e, (uint16_t)n);
        wr<uint32_t>(l, 0x30, n * n << 2);
        if (!more) break;
    }
}

// ============================================================================================================
// f_83a71300
// ============================================================================================================

uint32_t tera_height_bounds_build(const uint8_t* type, uint8_t* out, uint32_t size, const uint8_t* texels,
                                  uint32_t cpu_size, const uint8_t* desc) {
    uint32_t format = desc[kDFormat];
    if (format - 0x30 <= 0x29) format = kBuildFormatMap[(format - 0x30) & 0xff];
    const uint32_t n = rd<uint16_t>(desc, kDTexels);
    if (n < 2) return 1;
    if (format != 0x14) return tera_height_bounds_build_engine(type, out, size, texels, cpu_size, desc);
    uint32_t dim = n >> 1;          // w14
    uint32_t prev_dim = 0;          // w6
    uint64_t prev_offset = 0;       // x18
    for (uint64_t k = 0;; k++) {
        const uint32_t offset = rd<uint32_t>(type, kTypeOffsets + 4 * k);   // w15
        uint8_t* level = out + offset;                                     // x16
        if (k == 0) {
            const uint32_t texel = (format - 1) <= 0x38 ? (uint32_t)kBuildTexelBytes[(format - 1) & 0xff] : 0;   // w17
            if (dim == 0) return 1;
            const uint32_t b = desc[kDBorder];                             // w0
            const uint32_t row = rd<uint16_t>(desc, kDTexels) + (b << 1);  // w2
            for (uint64_t y = 0; y != dim; y++) {
                const uint32_t r = b + ((uint32_t)y << 1);
                const uint32_t r0 = row * r;                               // w20
                const uint32_t r1 = row + r0;                              // w21
                const uint32_t r2 = (r + 2) * row;                         // w22
                for (uint64_t x = 0; x != dim; x++) {
                    const uint32_t c = b + ((uint32_t)x << 1);             // w24
                    auto at = [&](uint32_t i) { return rd<float>(texels, (uint32_t)(i * texel)); };
                    const float s1 = at(r0 + c), s10 = at(c + 1 + r0), s11 = at(c + 2 + r0);
                    const float s12 = at(r1 + c), s13 = at(c + 1 + r1), s14 = at(c + 2 + r1);
                    const float s15 = at(r2 + c), s8 = at(c + 1 + r2), s0 = at(c + 2 + r2);
                    // the largest (fcsel ge)
                    float a = s1 >= s10 ? s1 : s10;
                    a = a >= s11 ? a : s11;
                    float m = s12 >= s13 ? s12 : s13;
                    m = m >= s14 ? m : s14;
                    float z = s15 >= s8 ? s15 : s8;
                    z = z >= s0 ? z : s0;
                    a = a >= m ? a : m;
                    const float hi = a >= z ? a : z;
                    // the smallest (fcsel mi)
                    float lo = s1 < s10 ? s1 : s10;
                    lo = lo < s11 ? lo : s11;
                    float lm = s12 < s13 ? s12 : s13;
                    lm = lm < s14 ? lm : s14;
                    float lz = s15 < s8 ? s15 : s8;
                    lz = lz < s0 ? lz : s0;
                    lo = lo < lm ? lo : lm;
                    lo = lo < lz ? lo : lz;
                    const uint64_t at_out = (x + y * dim) << 2;
                    wr<uint16_t>(level, at_out, unit_u16(hi));
                    wr<uint16_t>(level + 2, at_out, unit_u16(lo));
                }
            }
        } else {
            if (dim == 0) return 1;
            // the 2 x 2 texels of the level below: the largest of the maxima, the smallest of the minima (unsigned)
            const uint8_t* src = out + prev_offset;
            for (uint64_t y = 0; y != dim; y++) {
                const uint8_t* p0 = src + y * ((uint64_t)prev_dim << 3);
                const uint8_t* p1 = p0 + ((uint64_t)prev_dim << 2);
                uint8_t* o = level + y * ((uint64_t)dim << 2);
                for (uint64_t x = 0; x != dim; x++) {
                    const uint8_t* a = p0 + 8 * x;
                    const uint8_t* c = p1 + 8 * x;
                    uint16_t h0 = rd<uint16_t>(a, 0), h1 = rd<uint16_t>(a, 4), h2 = rd<uint16_t>(c, 0), h3 = rd<uint16_t>(c, 4);
                    uint16_t l0 = rd<uint16_t>(a, 2), l1 = rd<uint16_t>(a, 6), l2 = rd<uint16_t>(c, 2), l3 = rd<uint16_t>(c, 6);
                    uint16_t h = h0 > h1 ? h0 : h1;
                    const uint16_t hc = h2 > h3 ? h2 : h3;
                    h = h > hc ? h : hc;
                    uint16_t l = l0 < l1 ? l0 : l1;
                    const uint16_t lc = l2 < l3 ? l2 : l3;
                    l = l < lc ? l : lc;
                    wr<uint16_t>(o, 4 * x, h);
                    wr<uint16_t>(o, 4 * x + 2, l);
                }
            }
        }
        prev_dim = dim;
        prev_offset = offset;
        const bool more = dim > 1;
        dim >>= 1;
        if (!more) return 1;
    }
}

// ============================================================================================================
// f_83a72dc0 / f_83a72a40
// ============================================================================================================

uint32_t tera_height_range_from_record(TeraResource* res, const uint8_t* record) {
    res->height_lo = (int16_t)q14_low(rd<float>(record, 0x20));
    res->height_hi = (int16_t)q14_high(rd<float>(record, 0x24));
    return 1;
}

void tera_height_range_merge(const uint8_t* type, TeraNode* node, const uint8_t* desc, uint8_t* x3) {
    const uint32_t slot = desc[kDSlot];
    const uint32_t bit = 1u << (slot & 31);
    TeraResource* own = node->resources[below(node->resource_mask, slot)];
    const uint8_t* top = rd<const uint8_t*>(reinterpret_cast<const uint8_t*>(own->data), kDataBounds) +
                         (uint32_t)(rd<uint32_t>(type, kTypeTotal) - 4);
    float hi = (float)rd<uint16_t>(top, 0) / 65535.0f;                  // g_83e614b0
    float lo = (float)rd<uint16_t>(top, 2) / 65535.0f;
    for (TeraNode* child : node->children) {
        if (!child || !(child->resource_mask & bit)) continue;
        const TeraResource* r = child->resources[below(child->resource_mask, slot)];
        if (!r) continue;
        const float clo = (float)r->height_lo / 16384.0f;               // scvtf #14
        const float chi = (float)r->height_hi / 16384.0f;
        lo = clo < lo ? clo : lo;                                       // fcsel mi
        hi = chi > hi ? chi : hi;                                       // fcsel gt
    }
    const uint32_t packed = ((uint32_t)q14_low(lo) & 0xffff) | ((uint32_t)q14_high(hi) << 16);
    std::memcpy(&own->height_lo, &packed, 4);
    if (rd<uint64_t>(x3, 0x10) == 0) return;
    if (tera_resident_test(rd<uint64_t>(x3, 0) + rd<uint64_t>(rd<const uint8_t*>(x3, 0x18), 8)) & 1) return;
    uint8_t block[0x20] = {};
    wr<uint64_t>(block, 0, rd<uint64_t>(x3, 0));
    wr<uint32_t>(block, 8, rd<uint32_t>(x3, 8));
    std::memcpy(block + 0x10, x3 + 0x10, 0x10);
    tera_range_job_post(block);
}

}  // namespace hr::port::terrain

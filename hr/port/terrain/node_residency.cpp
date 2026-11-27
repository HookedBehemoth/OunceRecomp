// STATUS: verified against f_808c3880 0x808c3880..0x808c3984 and f_808c3990 0x808c3990..0x808c3d38 by line on
// 2026-11-27: 0 deviations fixed (operand order through a64_arith, fmadd only at the four fused sites, the fcsel
// conditions, ldrsb / ldrsh / ldrh / ldrb widths); tests/terrain_node_residency seeds 1..3: 0 differ, coverage 299 /
// 299, mutations 8 / 8 caught bitwise (the unfused fmadd by the fused cases).
// f_808c3880 0x808c3880..0x808c3984 (65 instructions) and f_808c3990 0x808c3990..0x808c3d38 (234), see
// node_residency.h. Exactness: the float operations through a64_arith.h in the code's operand order (fmadd where the
// code fuses); the compares are the code's (le taken on NaN; mi, gt, ls not); the shifts mod 32 (lsr / lsl w) and
// mod 64 (lsl x); the w-register arithmetic wraps; ldrsw / ldrsb sign-extend.
#include "port/terrain/node_residency.h"

#include <bit>
#include <cstring>

#include "port/math/a64_arith.h"

namespace hr::port::terrain {
namespace {

namespace a = hr::port::a64;

template <typename T>
T rd(const uint8_t* p, uint32_t o) {
    T v;
    std::memcpy(&v, p + o, sizeof(T));
    return v;
}

// the tera view (the functor's +8)
constexpr uint32_t kVRootX = 0x00;            // the root square: centre x, z, size
constexpr uint32_t kVRootSize = 0x08;
constexpr uint32_t kVHeights = 0x2c;          // lo, hi
constexpr uint32_t kVSpan = 0x34;             // s8
constexpr uint32_t kVSpanSecond = 0x35;       // u8
constexpr uint32_t kVMaxLevel = 0x36;         // s8
constexpr uint32_t kVVertical = 0x3a;
constexpr uint32_t kVLevelOffset = 0x40;      // s32
constexpr uint32_t kVMinSize = 0x48;
constexpr uint32_t kVRanges = 0x4c;
constexpr uint32_t kVDistanceBias = 0xcc;
constexpr uint32_t kVDescriptorId = 0xe8;
constexpr uint32_t kMinSizeFloor = 0x35a00000u;

const float* at(const float* base, int64_t bytes) {
    return reinterpret_cast<const float*>(reinterpret_cast<uintptr_t>(base) + static_cast<uint64_t>(bytes));
}

const TeraNode* ancestor(const TeraNode* node, uint32_t steps) {
    while (steps != 0) {                                                 // ldr x9, [x9, #0x18]; subs; b.ne
        node = node->parent;
        steps--;
    }
    return node;
}

void set_bit(uint64_t* bits, uint64_t byte_offset, uint16_t id) {
    uint64_t* w = reinterpret_cast<uint64_t*>(reinterpret_cast<uint8_t*>(bits) + byte_offset);
    *w = (1ull << (id & 63)) | *w;                                       // lsl x; ldr; orr; str
}

}  // namespace

TeraResidencyContext tera_residency_context(const uint8_t* view, uint64_t* bits, const TeraScene* scene,
                                            const float eye[3]) {
    TeraResidencyContext c;
    std::memset(&c, 0, sizeof(c));
    c.bits = bits;                                                       // str x1, [sp, #8]
    // B0..B2, B8, B9: the descriptor
    const TeraDescriptor* d = tera_default_descriptor();                 // B9: &g_84eb0920
    const int64_t count = scene->descriptor_count;                       // ldrsw x11, [x8, #0x80]
    if (static_cast<uint32_t>(count) != 0) {                             // cbz w11
        TeraDescriptor* const* p = scene->descriptors;
        const uint8_t want = view[kVDescriptorId];
        uint64_t left = static_cast<uint64_t>(count) << 3;               // lsl x12, x11, #3
        for (;;) {
            const TeraDescriptor* e = *p++;                              // ldr x11, [x10], #8
            if (e->id == want) { d = e; break; }                         // cmp w14, w13; b.ne
            left -= 8;                                                   // subs x12, x12, #8
            if (left == 0) break;
        }
    }
    // B3
    const int32_t level_cap = static_cast<int8_t>(view[kVMaxLevel]);     // ldrsb w10, [x2, #0x36]
    const int32_t scene_levels = scene->max_level;                       // ldrb w9, [x8, #7]
    c.max_level = scene_levels < level_cap ? scene_levels : level_cap;   // cmp; csel lt
    c.min_size = rd<float>(view, kVMinSize);                             // str s0, [sp, #0x14]
    c.ranges = reinterpret_cast<const float*>(view + kVRanges);
    c.descriptor = d;
    c.height_lo = rd<float>(view, kVHeights);                            // ldur x9, [x2, #0x2c]
    c.height_hi = rd<float>(view, kVHeights + 4);
    std::memcpy(c.eye, eye, 12);                                         // ldr x11, [x3]; ldr w10, [x3, #8]
    const uint8_t b34 = view[kVSpan];
    c.span = static_cast<int8_t>(b34);                                   // ldrsb w9, [x2, #0x34]
    const uint8_t b35 = view[kVSpanSecond];
    c.span_second = static_cast<int8_t>(b35 < b34 ? b35 : b34);          // cmp w10, w9, uxtb; csel lo; sxtb
    int32_t v40 = rd<int32_t>(view, kVLevelOffset);
    v40 = v40 > -1 ? v40 : -1;                                           // cmn w9, #1; csinv w9, w9, wzr, gt
    c.unk_3c = static_cast<int32_t>(static_cast<uint32_t>(v40) + 1u);
    c.distance_bias = rd<float>(view, kVDistanceBias);
    c.vertical_clamp = view[kVVertical];
    const float floor = std::bit_cast<float>(kMinSizeFloor);
    if (c.min_size <= floor) c.min_size = floor;                         // fcmp s0, s1; b.ls B7 (NaN: kept)
    return c;
}

void tera_residency_fill(const uint8_t* view, uint64_t* bits, const TeraScene* scene, const float eye[3]) {
    const TeraResidencyContext c = tera_residency_context(view, bits, scene, eye);
    // B4, B5
    const TeraNode* root = scene->root;                                  // ldr x1, [x8, #8]
    if (root == nullptr) return;
    int32_t v40 = rd<int32_t>(view, kVLevelOffset);
    v40 = v40 > -1 ? v40 : -1;
    tera_residency_mark(rd<float>(view, kVRootSize), &c, root, reinterpret_cast<const float*>(view + kVRootX),
                        static_cast<int32_t>(~static_cast<uint32_t>(v40)));   // mvn w3, w9
}

void tera_residency_mark(float size, const TeraResidencyContext* ctx, const TeraNode* node, const float centre[2],
                         int32_t index) {
    uint32_t k;
    if (index < 1) {                                                     // cmp w3, #1; b.lt B25
        k = 1;
    } else {
        // B1..B4: the node's height range
        const uint32_t mask = node->resource_mask;                       // ldr w9, [x1, #0xc]
        const uint32_t slot = ctx->descriptor->slot;                     // ldrb w8, [x8, #1]
        const TeraResource* res = nullptr;
        if (((mask >> (slot & 31)) & 1u) != 0) {                         // lsr w10, w9, w8; tbz
            uint32_t m = mask & ~(0xffffffffu << (slot & 31));           // lsl w8, w11, w8; bic
            m = m - ((m >> 1) & 0x55555555u);
            m = (m & 0x33333333u) + ((m >> 2) & 0x33333333u);
            m = (m + (m >> 4)) & 0x0f0f0f0fu;
            m = (m * 0x01010101u) >> 24;
            res = node->resources[m];                                    // ldr x8, [x10, w8, uxtw #3]
        }
        const float lo = ctx->height_lo;
        float range, t0, t1;
        if (res != nullptr) {                                            // B3
            t0 = static_cast<float>(res->height_lo) * (1.0f / 16384.0f); // scvtf s1, w9, #0xe (exact)
            t1 = static_cast<float>(res->height_hi) * (1.0f / 16384.0f);
            range = a::fsub(ctx->height_hi, lo);
        } else {                                                         // B4
            range = a::fsub(ctx->height_hi, lo);
            t0 = 0.0f;
            t1 = 1.0f;
        }
        // B5: the box
        const float ylo = a::fmadd(range, t0, lo);
        const float yhi = a::fmadd(range, t1, lo);
        const float half = a::fmul(size, 0.5f);
        const float x0 = a::fsub(centre[0], half);
        const float x1 = a::fadd(half, centre[0]);
        const float z0 = a::fsub(centre[1], half);
        const float z1 = a::fadd(half, centre[1]);
        const bool xm = x0 < x1;                                         // fcmp s6, s2; fcsel mi
        const float minx = xm ? x0 : x1, maxx = xm ? x1 : x0;
        const bool ym = ylo < yhi;
        const float miny = ym ? ylo : yhi, maxy = ym ? yhi : ylo;
        const bool zm = z0 < z1;
        const float minz = zm ? z0 : z1, maxz = zm ? z1 : z0;
        const float ex = ctx->eye[0], ey = ctx->eye[1], ez = ctx->eye[2];
        float cx = ex > maxx ? maxx : ex;                                // fcsel gt
        cx = ex < minx ? minx : cx;                                      // fcsel mi
        float cz = ez > maxz ? maxz : ez;
        cz = ez < minz ? minz : cz;
        float cy = ey;                                                   // fmov s16, s4
        if (ctx->vertical_clamp == 1) {                                  // B26
            const float t = ey > maxy ? maxy : ey;
            cy = ey < miny ? miny : t;
        }
        // B6
        if (size < ctx->min_size) {                                      // fcmp s0, s2; b.mi B24
            k = 0;
        } else {
            // B7: the distance
            const float dy = a::fsub(ey, cy);
            const float dx = a::fsub(ex, cx);
            const float* ranges = ctx->ranges;
            const int64_t n = ctx->span;                                 // ldrsw x8, [x0, #0x34]
            const uint64_t iz = static_cast<uint32_t>(index);            // mov w10, w3
            float sum = a::fmul(dy, dy);
            const float dz = a::fsub(ez, cz);
            sum = a::fmadd(dx, dx, sum);
            sum = a::fmadd(dz, dz, sum);
            const float dist = a::fadd(a::fsqrt(sum), ctx->distance_bias);
            const float prev_end = *at(ranges, static_cast<int64_t>(iz << 3) - 4);   // ldur s2, [x11, #-4]
            if (dist > prev_end) return;                                 // b.gt B19 (B8 / B27)
            if (static_cast<uint32_t>(n) == 0) {                         // cbz w8
                const float end = *at(ranges, static_cast<int64_t>(iz << 3) + 4);    // B28
                k = !(dist > end) ? 1u : 0u;                             // cset le
            } else {                                                     // B9..B11, B20
                const float* p = at(ranges, static_cast<int64_t>((static_cast<uint64_t>(n) << 3) + (iz << 3)) - 4);
                int64_t j = n;
                for (;;) {
                    const float e = *p;                                  // ldr s2, [x9], #-8
                    p = at(p, -8);
                    if (dist < e) {                                      // b.mi B20
                        if (j < 0) return;                               // tbz x8, #63
                        k = static_cast<uint32_t>(j);
                        break;
                    }
                    j = static_cast<int64_t>(static_cast<uint64_t>(j) - 1);   // subs x8, x8, #1
                    if (j == 0) { k = 0; break; }
                }
            }
        }
    }
    // B12..B18: the marks
    const uint32_t level = node->bits & 0xfu;
    const uint32_t s = static_cast<uint32_t>(index) - level + k;
    int32_t a0 = static_cast<int32_t>(static_cast<uint32_t>(ctx->span) - s);
    int32_t a1 = static_cast<int32_t>(static_cast<uint32_t>(ctx->span_second) - s);
    a0 = a0 < 0 ? 0 : a0;                                                // bic w13, w11, w11, asr #31
    a1 = a1 < 0 ? 0 : a1;
    const uint32_t up0 = a0 < static_cast<int32_t>(level) ? static_cast<uint32_t>(a0) : level;   // csel lt
    const TeraNode* n0 = ancestor(node, up0);
    const uint32_t up1 = static_cast<uint32_t>(a1) < level ? static_cast<uint32_t>(a1) : level;  // csel lo
    const TeraNode* n1 = ancestor(node, up1);
    const uint16_t id0 = n0->id;
    set_bit(ctx->bits, (static_cast<uint64_t>(id0) >> 2) & 0x3ff0u, id0);
    const uint16_t id1 = n1->id;
    set_bit(ctx->bits, ((static_cast<uint32_t>(id1) >> 2) | 8u) & 0x3ff8u, id1);
    if (k == 0) return;                                                  // cbnz w8, B22
    // B22, B23: the children
    if (!(static_cast<uint32_t>(ctx->max_level) > level)) return;       // cmp w9, w8; b.ls B19
    const float h = a::fmul(size, 0.5f);
    const float m = a::fmul(h, -0.5f);
    const float cx = centre[0], cz = centre[1];
    float c[2];
    const TeraNode* child = node->children[0] != nullptr ? node->children[0] : node;
    c[0] = a::fadd(m, cx);
    c[1] = a::fadd(m, cz);
    tera_residency_mark(h, ctx, child, c, static_cast<int32_t>(static_cast<uint32_t>(index) + 1u));
    const float p = a::fmul(h, 0.5f);
    child = node->children[1] != nullptr ? node->children[1] : node;
    c[0] = a::fadd(p, centre[0]);
    c[1] = a::fadd(m, centre[1]);
    tera_residency_mark(h, ctx, child, c, static_cast<int32_t>(static_cast<uint32_t>(index) + 1u));
    child = node->children[2] != nullptr ? node->children[2] : node;
    c[0] = a::fadd(m, centre[0]);
    c[1] = a::fadd(p, centre[1]);
    tera_residency_mark(h, ctx, child, c, static_cast<int32_t>(static_cast<uint32_t>(index) + 1u));
    child = node->children[3] != nullptr ? node->children[3] : node;
    c[0] = a::fadd(p, centre[0]);
    c[1] = a::fadd(p, centre[1]);
    tera_residency_mark(h, ctx, child, c, static_cast<int32_t>(static_cast<uint32_t>(index) + 1u));
}

}  // namespace hr::port::terrain

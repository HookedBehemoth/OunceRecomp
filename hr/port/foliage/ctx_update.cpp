// Verified against vegetation_ctx_update 0x80587c80..0x8058c690, f_82c24cc0, f_82c24d30, f_82c1f8c0 by line on 2026-11-27:
// 2 deviations fixed. f_82c24cc0 / f_82c24d30 / f_82c1f8c0 are inlined as helpers. Inputs, hooks and the U items:
// ctx_update.h.
#include "port/foliage/ctx_update.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"

namespace hr::port::foliage {

namespace {

constexpr float kFltMax = 3.4028235e+38f;   // 0x7f7fffff

float f(uint32_t bits) { return f32_from_bits(bits); }
uint32_t u(float v) { return f32_bits(v); }

template <class T>
T rd(const uint8_t* p, uint32_t off) {
    T v;
    std::memcpy(&v, p + off, sizeof(T));
    return v;
}
template <class T>
void wr(uint8_t* p, uint64_t off, T v) {
    std::memcpy(p + off, &v, sizeof(T));
}

// ---- the parameter walk (own byte bit 0, else the parent through the link and the cast) ----

const VegeParamNode* param_parent(const VegeParamNode* n, VegeParamCast type, CtxUpdateHooks& h) {
    if (n->has_parent == 0) return nullptr;                       // ldr x8, [x19, #0x10]; cbz
    const VegeParamLink* l = n->link;                             // [x19+0x18]; cbz
    if (!l) return nullptr;
    if (l->generation != n->generation) return nullptr;           // w[link+0xc] != w[node+0x20]
    if (!l->object) return nullptr;                               // [link]; cbz
    return h.param_cast(l->object, type);                         // vfunc 0 (object, &type static)
}

const VegeParamNode* walk(const VegeParamNode* n, uint32_t own, VegeParamCast type, CtxUpdateHooks& h) {
    for (;;) {
        if (n->bytes[own] & 1) return n;                          // tbnz w8, #0
        const VegeParamNode* p = param_parent(n, type, h);
        if (!p) return n;
        n = p;
    }
}

template <class T>
T stage_field(const VegeParamNode* a, uint32_t own, uint32_t off, CtxUpdateHooks& h) {
    return rd<T>(walk(a, own, VegeParamCast::kStage, h)->bytes, off);
}
template <class T>
T child_field(const VegeParamNode* b, uint32_t own, uint32_t off, CtxUpdateHooks& h) {
    return rd<T>(walk(b, own, VegeParamCast::kChild, h)->bytes, off);
}

// ---- blocks ----

/// The alignment as the code gets it: kUboAlignmentGet's 0x100, kSsbAlignmentGet's +0x88, else the vfunc
uint32_t block_align(const GpuBlock& b, CtxUpdateHooks& h) {
    const GuestAddr slot = b.vtable ? b.vtable->alignment : kUboAlignmentGet;
    if (slot == kUboAlignmentGet) return 0x100;
    if (slot == kSsbAlignmentGet) return b.storage_alignment;
    return h.block_alignment(b);
}

/// The current copy's offset: ((size + a - 1) & -a) * (n * count) (umaddl of the 32-bit product)
uint64_t copy_offset(const GpuBlock& b, uint32_t a) {
    const uint32_t n = (uint32_t)(b.copies >> 4);
    const uint32_t per = (uint32_t)(b.size + a - 1u) & (0u - a);
    return (uint64_t)per * (uint64_t)(uint32_t)((uint64_t)b.element_count * n);
}

/// A: flip the copy nibble and recompute +0x18 (C: 0x80587ccc..0x80587d60, UboBindless 0x80587d70..0x80587df8)
void copy_flip(UboCopy& c, CtxUpdateHooks& h) {
    const uint8_t b = c.block.copies;
    const uint32_t n = 1u - (uint32_t)(b >> 4);                   // sub w27, w26(1), w8, lsr #4
    c.block.copies = (uint8_t)((b & 0x0f) | (n << 4));            // bfi w8, w27, #4, #0x1c; strb
    const uint32_t a = block_align(c.block, h);
    if (c.cpu_base == 0) {                                        // B8 / B14: csel 0
        c.data = 0;
        return;
    }
    const uint32_t per = (uint32_t)(c.block.size + a - 1u) & (0u - a);
    const uint32_t k = (n & 0xf) * (uint32_t)c.block.element_count;   // and w11, w27, #0xf; mul w11, w11, w28
    c.data = c.pool_offset + (uint64_t)per * k + c.cpu_base;      // umaddl; add
}

/// The copy's flush (C: 0x80589f08..0x8058a378; UboBindless 0x8058a820..0x8058a9e8)
void copy_flush(const UboCopy& c, CtxUpdateHooks& h) {
    const uint32_t a = block_align(c.block, h);
    if (c.block.pool == 0) return;
    if (!(h.memory_pool_flags(c.block.pool) & 4u)) return;        // tbnz w0, #2
    const uint64_t off = c.pool_offset + copy_offset(c.block, a);
    const uint64_t lo = off & ~0x3full;
    const uint64_t hi = (c.block.size + off + 0x3f) & ~0x3full;
    h.memory_pool_flush(c.block.pool, lo, hi - lo);
}

uint32_t member_stride(const UboCopy& c, int m) {
    return kElementStrides[(size_t)c.members[(size_t)m].type * 4 + ((c.flags_4b & 8u) ? 3 : 2)];
}

/// `count` vec4 to member m: element k at offset + stride * 4 * k (the contiguous form when stride is 4 is the same
/// bytes)
void write_vec4s(uint8_t* d, const UboCopy& c, int m, const uint32_t* src, uint32_t count) {
    const uint64_t stride = (uint64_t)member_stride(c, m) * 4;
    uint64_t at = c.members[(size_t)m].offset;
    for (uint32_t k = 0; k < count; ++k, at += stride) std::memcpy(d + at, src + 4 * k, 16);
}

void write_word(uint8_t* d, const UboCopy& c, int m, uint32_t v) { wr<uint32_t>(d, c.members[(size_t)m].offset, v); }

// ---- the far-band helpers ----

/// f_82c1f8c0 (x): round-half-away of x+0x3c * ef4 (frintz / fcvtzs / the 0.5 checks, saturating)
void band_round(float x3c, float x40, float x34, float ef4, uint32_t out[4]) {
    const float v = x3c * ef4;
    const float t = std::trunc(v);                                // frintz
    int32_t i = fcvtzs_w(v);
    const float fr = v - t;
    if (fr >= 0.5f) {                                             // b.ge (NaN: not taken)
        i = (v >= 2147483648.0f) ? 0x7fffffff : (int32_t)((uint32_t)i + 1u);
    } else if (fr <= -0.5f) {                                     // b.ls (NaN: not taken)
        i = (v <= -2147483648.0f) ? (int32_t)0x80000000u : (int32_t)((uint32_t)i - 1u);
    }
    out[0] = u((float)i);                                         // scvtf
    out[1] = u(x40);
    out[2] = 0;
    out[3] = u(x34);
}

/// The reciprocal band rule (C: 0x80588ca8..0x80588d24, 0x80588e40..0x80588e70): x <= 0 -> FLT_MAX, else
/// 2.144507 / x; then <= 0 -> FLT_MAX, == FLT_MAX -> 0, else 1 / (clamp * t) (or t * clamp: `swap`)
float band_recip(float x, float clamp, bool swap) {
    const float k = f(0x40093f9au);
    const float t = (x <= 0.0f) ? kFltMax : k / x;
    if (t <= 0.0f) return kFltMax;
    if (t == kFltMax) return 0.0f;
    return 1.0f / (swap ? t * clamp : clamp * t);
}

// ---- the light lists ----

/// The in-place insertion sort of the list (C: 0x8058a264..0x8058a2f8 for points, 0x805897e0..0x80589884 for lines):
/// the node moves back when `moves(prev, cur)`, past every earlier node whose dist2 is > (gt) its own
template <class L, class Moves>
void list_sort(std::vector<L>& v, Moves moves) {
    if (v.size() < 2) return;
    for (size_t i = 1; i < v.size(); ++i) {
        const L cur = v[i];
        if (!moves(v[i - 1].dist2, cur.dist2)) continue;
        size_t j = i - 1;                                         // the previous node is past
        while (j > 0 && v[j - 1].dist2 > cur.dist2) --j;          // fcmp; b.gt
        for (size_t k = i; k > j; --k) v[k] = v[k - 1];
        v[j] = cur;
    }
}

/// The visibility test both lists use (C: 0x80589ff4..0x8058a044): the centre through the view matrix (+0x148), the
/// depth band (+0x208 near, +0x20c far), the four planes (+0x48, ld4) in view space
bool light_visible(const CtxView& view, float cx, float cy, float cz, float r) {
    const uint8_t* vb = view.bytes;
    float v[3];
    for (int l = 0; l < 3; ++l) {
        const float m0 = rd<float>(vb, 0x148 + 4 * l), m1 = rd<float>(vb, 0x158 + 4 * l);
        const float m2 = rd<float>(vb, 0x168 + 4 * l), m3 = rd<float>(vb, 0x178 + 4 * l);
        v[l] = std::fma(m2, cz, std::fma(m1, cy, std::fma(m0, cx, m3)));   // fmla x, y, z onto M3
    }
    const float nz = -v[2];
    const float near_d = rd<float>(vb, 0x208) - r;
    const float far_d = nz - r;
    // fcmp near_d, nz; fccmp far, far_d, #8, le; b.mi: hidden when near_d > nz (ordered: the fccmp's #8), else when
    // far < far_d. `le` holds for unordered, so a NaN near_d / nz falls through to the far test.
    if (near_d > nz) return false;
    if (rd<float>(vb, 0x20c) < far_d) return false;
    float e[4];
    for (int p = 0; p < 4; ++p) {
        const float a = rd<float>(vb, 0x48 + 16 * p), b = rd<float>(vb, 0x4c + 16 * p);
        const float c = rd<float>(vb, 0x50 + 16 * p), d = rd<float>(vb, 0x54 + 16 * p);
        e[p] = std::fma(c, v[2], std::fma(a, v[0], std::fma(b, v[1], -d)));   // fneg d; fmla y, x, z
    }
    return fmaxv4(e) < r;                                         // fcmp; b.pl hides (NaN too)
}

uint32_t ring_slot32(uint32_t index, uint32_t count) { return index < count ? index : 0u; }

const GpuBlock& ring_block(const BlockRing& r) { return r.blocks[(size_t)(int64_t)(int32_t)ring_slot32(r.index, r.count)]; }
const BlockRing& ring_list(const BlockListRing& r) { return r.lists[(size_t)(int64_t)(int32_t)ring_slot32(r.index, r.count)]; }

/// E's address: [+0x80] + (count * n) * ((size + a - 1) & -a), the product's low 32 bits (umull; umaddl w8)
uint64_t block_gpu_address(const GpuBlock& b, CtxUpdateHooks& h) {
    const uint32_t a = block_align(b, h);
    const uint32_t per = (uint32_t)(b.size + a - 1u) & (0u - a);
    const uint32_t k = (uint32_t)((uint64_t)b.element_count * (uint64_t)(b.copies >> 4));
    return b.gpu_address + (uint64_t)k * per;
}

}  // namespace

void band_far(const BandParam& p, float view_38, float out[2]) {
    if (p.enable != 1) {
        out[0] = 0.0f;
        out[1] = -1.0f;
        return;
    }
    float s1 = p.f4 + f(0xbc23d70au);                             // fadd s1, s0, -0.01
    if (!(p.f0 > s1)) s1 = p.f0;                                  // b.gt keeps s1
    const float a = s1 * s1;
    const float s3 = p.f4 * f(0x3eeebfe1u);
    const float den = std::fma(p.f4, p.f4, -a);                   // fnmsub s0, s0, s0, s1
    const float s2 = s3 / view_38;
    const float r = a / den;
    out[0] = (s2 * s2) * r;
    out[1] = r;
}

void band_near(uint8_t enable, float f4, float f8, float view_38, float out[2]) {
    if (enable != 1) {
        out[0] = 0.0f;
        out[1] = -1.0f;
        return;
    }
    const float k = f(0x3af2b9d6u);                               // g_83e603d8
    const float s3 = f4 * k, s1 = f8 * k;
    const float s0 = (s3 < s1) ? s1 : s3;                         // fcsel mi
    const float s2 = (s0 + s1) * (s0 - s1);
    if (s2 < f(0x34000000u)) {                                    // b.mi
        out[0] = 0.0f;
        out[1] = 0.0f;
        return;
    }
    out[1] = (s1 * s1) / s2;
    out[0] = 1.0f / ((view_38 * view_38) * s2);
}

void vegetation_ctx_update(CtxState& ctx, CtxView& view, CtxArgs& args, const CtxScene& scene,
                           const CtxGlobals& g, CtxUpdateHooks& h) {
    std::vector<UboCopy>& copies = *view.copies;
    const uint8_t* vb = view.bytes;

    // ---- A: the copies and UboBindless ----
    for (UboCopy& c : copies) copy_flip(c, h);
    copy_flip(ctx.bindless, h);

    // ---- B: the context's objects (C: 0x80587e00..0x80587e70) ----
    for (const CtxObject& o : ctx.objects) {
        if ((3u & ~o.flags_c) != 0) continue;                     // bics wzr, w24(3), w8
        if (!o.ready_default && !h.object_ready(o.address)) continue;
        h.object_update(o.address, view.word0);
    }

    // ---- C: the parameters ----
    const bool b16 = (g.flags_2b0 & 0x40000u) != 0;
    const bool b17 = g.w_2e00_20 != 0;
    const bool w24 = !(b16 || b17);                               // cset w24, eq

    VegeParamNode def;                                            // the stack node (x29-0xb0): no parent
    const uint32_t def_words[9] = {0x43070000u, 0x42200000u, 0x41f00000u, 0x420c0000u, 0x42200000u,
                                   0x42700000u, 0x41200000u, 0x42340000u, 0x3e99999au};
    for (int i = 0; i < 9; ++i) wr<uint32_t>(def.bytes, 0x38 + 4 * i, def_words[i]);

    const VegeParamNode* A = ctx.stage;
    const VegeParamNode* B = &def;
    uint8_t c40 = 0;
    uint32_t u53 = 0;
    if (A) {
        if (!w24) {
            // f_82c0bf10's walk (type kStage) to own 0xb2, then +0x40
            B = walk(A, 0xb2, VegeParamCast::kStage, h)->child_40;
        } else {
            B = walk(A, 0xb3, VegeParamCast::kStage, h)->child_48;      // 0x80587f1c..0x80587f50
        }
        c40 = stage_field<uint8_t>(A, 0xab, 0x92, h);
        u53 = stage_field<uint32_t>(A, 0xad, 0x80, h);
    }

    // the flags word (C: 0x80587fc0..0x8058801c)
    uint32_t i22 = args.w08;
    uint32_t u38 = ctx.w118 & ~1u;
    if (i22 != kArgUnset) u38 += 1;
    if (i22 == kArgUnset) i22 = 0;
    uint32_t fl = (args.b30 != 0) ? (u38 & 0xfffffff5u) : u38;
    fl |= (uint32_t)args.b31 << 5;
    if (ctx.b139 & 0x18) fl = (fl & 0xffffefffu) | 0x10000u;
    u38 = w24 ? (fl | 0x100u) : fl;

    // the gamedata flag 0xcea220d3 (C: 0x8058802c..0x80588130)
    {
        bool clear = false;
        bool ask = true;
        const int32_t t1 = h.gamedata_table1(0xcea220d3u);
        if (t1 >= 0) {
            if (t1 & 1) {
                clear = true;
                ask = false;
            }
        } else {
            const int32_t t2 = h.gamedata_table2(0xcea220d3u);
            if (t2 == 1) {
                clear = true;
                ask = false;
            }
        }
        if (ask) clear = h.gamedata_get_bool_81f4c6b5();
        if (clear) u38 &= 0xfffdffffu;
        else u38 |= 0x20000u;
    }

    if (A) {   // own 0x9f -> +0x78 into C+0x2a74 (C: 0x80588134..0x80588188)
        const float v = stage_field<float>(A, 0x9f, 0x78, h);
        if (ctx.f2a74 != v) {
            const float prev = ctx.f2a74;
            ctx.f2a74 = v;
            h.stage_param_78_changed(v, prev);
        }
    }

    const uint32_t b2 = args.b1c;
    // the band {x, y, byte 1} (x29-0xbc)
    uint32_t bx = 0x41000000u, by = 0x42820000u;                  // 8.0, 65.0
    if (args.w0c == kArgUnset) {
        if (A) {
            bx = stage_field<uint32_t>(A, 0xb0, 0x7c, h);
            by = 0x42820000u;
        }
    } else {
        bx = args.w0c;
        by = args.w10;
        if (by == kArgUnset) {
            by = 0;
            args.w10 = 0;                                         // str wzr, [x28, #0x10]
        }
    }
    uint32_t i5c4 = args.w14;
    if (i5c4 == kArgUnset) i5c4 = child_field<uint32_t>(B, 0x64, 0x58, h);

    float near_f4 = 12.0f, near_f8 = 4.0f;                        // auStack_128 {1, 12, 4}
    if (A && stage_field<uint8_t>(A, 0xac, 0x93, h) == 1) {
        near_f4 = 6.0f;
        near_f8 = 2.0f;
    }
    const uint32_t u5b8 = h.environment_value();

    uint32_t u5c8 = 0, u5cc = 0, u5d0 = 0x3f000000u;
    float f5b4 = f(0x3dcccccdu);                                  // g_83e60fb4
    if (A) {
        u5c8 = stage_field<uint32_t>(A, 0xae, 0x60, h);
        u5cc = stage_field<uint32_t>(A, 0xaf, 0x64, h);
        u5d0 = stage_field<uint32_t>(A, 0xa1, 0x58, h);
        f5b4 = stage_field<float>(A, 0xa2, 0x5c, h);
    }
    const uint32_t g9c = c40 ? 0x41f00000u : 0x41b00000u;
    const float k90 = c40 ? f(0x3b17b426u) : f(0x3b642991u);      // g_83e60b00 / g_83e60d20
    const float k94 = c40 ? f(0x3b97b426u) : f(0x3bd070deu);      // g_83e60124 / g_83e60608

    // the wind words carried across iterations (U before the first)
    uint32_t wind[8];
    std::memcpy(wind, g.wind_carry, sizeof wind);

    // ---- D: the five copies ----
    for (uint32_t it = 0; it < 5; ++it) {
        const uint32_t count = (uint32_t)(int32_t)copies.size();
        const uint32_t idx = it < count ? it : 0u;               // b.hs -> 0
        UboCopy& c = copies[(size_t)(int64_t)(int32_t)idx];
        uint8_t* d = h.cpu_map(c.data, c.block.size);
        if (!d) return;                                           // the engine would write through a null pointer

        // m0: A * B (fmla onto (0, 0, 0, B.w))
        {
            uint32_t out[16];
            for (int j = 0; j < 4; ++j) {
                const float* bj = view.mat_b + 4 * j;
                for (int l = 0; l < 4; ++l) {
                    const float init = (l == 3) ? bj[3] : 0.0f;
                    const float r = std::fma(view.mat_a[8 + l], bj[2],
                                             std::fma(view.mat_a[4 + l], bj[1], std::fma(view.mat_a[l], bj[0], init)));
                    out[4 * j + l] = u(r);
                }
            }
            write_vec4s(d, c, 0, out, 4);
        }
        // m9: six planes (+0x230.. 0x10 apart)
        {
            uint32_t pl[24];
            std::memcpy(pl, vb + 0x230, sizeof pl);
            write_vec4s(d, c, 9, pl, 6);
        }
        // m10: 0x120 bytes from +0x2bc
        {
            uint32_t blk[0x48];
            std::memcpy(blk, vb + 0x2bc, sizeof blk);
            write_vec4s(d, c, 10, blk, 18);
        }
        write_word(d, c, 3, 0);
        // m11: the sun dots of planes 0x230, 0x240, 0x270, 0x280, negative -> 0 (one vec4, no stride)
        {
            const float sx = rd<float>(vb, 0x3dc), sy = rd<float>(vb, 0x3e0), sz = rd<float>(vb, 0x3e4);
            const uint32_t planes[4] = {0x230, 0x240, 0x270, 0x280};
            uint32_t o[4];
            for (int k = 0; k < 4; ++k) {
                const uint32_t p = planes[k];
                float dd = rd<float>(vb, p) * sx;
                dd = std::fma(rd<float>(vb, p + 4), sy, dd);
                dd = std::fma(rd<float>(vb, p + 8), sz, dd);
                o[k] = u(dd < 0.0f ? 0.0f : dd);                  // fcsel mi
            }
            std::memcpy(d + c.members[11].offset, o, 16);
        }
        std::memcpy(d + c.members[1].offset, vb + 0x10, 12);     // the eye
        std::memcpy(d + c.members[2].offset, vb + 0x1c, 12);
        {
            const uint32_t ones[4] = {0x3f800000u, 0x3f800000u, 0x3f800000u, 0x3f800000u};
            std::memcpy(d + c.members[12].offset, ones, 16);
        }
        write_word(d, c, 4, u38 | (b2 << 18));
        // m7: the wind (C: 0x80588a18..0x80588adc)
        if (g.has_wind) {
            if (g.wind_default) {
                std::memcpy(wind, g.wind, sizeof wind);
            } else {   // vfunc +0x148(X, 0); the slot compared again (still not the default): vfunc(X, 1)
                h.wind_words(0, wind);
                h.wind_words(1, wind + 4);
            }
        }
        write_vec4s(d, c, 7, wind, 2);

        // ---- G (0x430 bytes) ----
        uint32_t G[0x10c] = {};
        const float v38 = rd<float>(vb, 0x38);
        const float clamp38 = (v38 < f(0x3e7b5003u)) ? f(0x3e7b5003u) : v38;   // fcsel mi
        const float f34 = rd<float>(vb, 0x34);

        // G+0x14: args +4, or the gamedata flag 0xebaec07f
        uint32_t g14;
        if (args.w04 != kArgUnset) {
            g14 = args.w04;
        } else {
            float s12 = 0.0f;
            const int32_t t1 = h.gamedata_table1(0xebaec07fu);
            if (t1 >= 0) {
                if (t1 == 1) s12 = 1.0f;
            } else if (h.gamedata_table2(0xebaec07fu) == 1) {
                s12 = 1.0f;
            }
            g14 = u(s12);
        }
        const float g8 = A ? stage_field<float>(A, 0xa3, 0x54, h) : 4.0f;
        const uint32_t b48 = child_field<uint32_t>(B, 0x5c, 0x48, h);
        const float b4c = child_field<float>(B, 0x5d, 0x4c, h);
        const float gc = A ? stage_field<float>(A, 0xa0, 0x50, h) : 0.333f;

        const float pw1 = std::pow(f(0x3f5db22du), ctx.f2a3c);    // math_powf
        const float pw2 = std::pow(f(0x3f7d70a4u), ctx.f2a3c);
        const float g7c = (args.b1d & 1) ? args.f2c : 100.0f;
        const float g0 = band_recip(f(by), clamp38, false);
        const float g4 = band_recip(g.d611e8.f4, clamp38, true);

        auto C = [&](uint32_t off) { return f(ctx.w348[(off - 0x348) / 4]); };
        auto CW = [&](uint32_t off) { return ctx.w348[(off - 0x348) / 4]; };
        auto G_f = [&](uint32_t off, float v) { G[off / 4] = u(v); };
        auto G_w = [&](uint32_t off, uint32_t v) { G[off / 4] = v; };
        auto G_8 = [&](uint32_t off, const uint8_t* src) { std::memcpy(&G[off / 4], src, 8); };

        G_f(0x0, g0);
        G_f(0x4, g4);
        G_f(0x8, g8);
        G_f(0xc, gc);
        G_w(0x10, u5b8);
        G_w(0x14, g14);
        G_f(0x18, 1.0f - pw1);
        G_f(0x1c, pw2);
        G_f(0x20, f34);
        G_f(0x28, f34 * k94);
        G_f(0x2c, f34 * k90);
        G_w(0x30, CW(0x348));
        G_w(0x34, CW(0x34c));
        G_w(0x38, CW(0x350));
        G_f(0x40, (C(0x36c) + C(0x354)) * 0.5f);
        G_f(0x44, (C(0x370) + C(0x358)) * 0.5f);
        G_f(0x48, (C(0x374) + C(0x35c)) * 0.5f);
        G_f(0x50, (C(0x378) + C(0x360)) * 0.5f);
        G_f(0x54, (C(0x37c) + C(0x364)) * 0.5f);
        G_f(0x58, (C(0x380) + C(0x368)) * 0.5f);
        G_w(0x60, CW(0x354));
        G_w(0x64, CW(0x358));
        G_w(0x68, CW(0x35c));
        G_f(0x6c, clamp38 * (f(0x3af2b9d6u) * ctx.f11c));
        G_w(0x70, CW(0x360));
        G_w(0x74, CW(0x364));
        G_w(0x78, CW(0x368));
        G_f(0x7c, g7c);
        G_w(0x80, CW(0x36c));
        G_w(0x84, CW(0x370));
        G_w(0x88, CW(0x374));
        G_f(0x8c, band_recip(b4c, clamp38, true));
        G_w(0x90, CW(0x378));
        G_w(0x94, CW(0x37c));
        G_w(0x98, CW(0x380));
        G_w(0x9c, g9c);

        // the scene band values (C: 0x80588e78..0x80588ef4)
        float c20 = scene.c20, c24 = scene.c24;
        if (c20 == 0.0f && scene.c24 == 0.0f) c20 = c24 = f(0x3e8f5c29u);
        float c28 = scene.c28, c2c = scene.c2c;
        float c30 = scene.c30, c34 = scene.c34;
        const bool both = (scene.c34 == 0.0f) && (c30 == 0.0f);
        if (c28 == 0.0f && c2c == 0.0f) {
            c28 = 0.5f;
            c2c = f(0x3e4ccccdu);
        }
        if (both) c30 = c34 = f(0x3e4ccccdu);
        float s14 = 50.0f, g_c4 = 0.0f;
        if (A) {
            // f_8058c770: own 0x9c -> +0x68; own 0x9d -> +0x70 (an int)
            s14 = stage_field<float>(A, 0x9c, 0x68, h);
            g_c4 = ((float)stage_field<int32_t>(A, 0x9d, 0x70, h) + f(0x38d1b717u)) / s14;
        }
        G_f(0xa4, s14);
        G_f(0xa8, c20);
        G_f(0xac, c24);
        G_f(0xb0, c28);
        G_f(0xb4, c2c);
        G_f(0xb8, c30);
        G_f(0xbc, c34);
        G_f(0xc0, 200.0f / s14);
        G_f(0xc4, g_c4);
        G_w(0xc8, i5c4);
        G_f(0xcc, clamp38 * f(0x3b72b9d6u));
        G_8(0xd0, vb + 0x28);
        G_w(0xd8, rd<uint32_t>(vb, 0x30));
        G_w(0xdc, u5c8);
        uint32_t ge0 = args.w18;
        if (ge0 == kArgUnset) ge0 = A ? stage_field<uint32_t>(A, 0xb1, 0x6c, h) : 0x3f800000u;
        G_w(0xe0, ge0);
        G_w(0xe4, A ? stage_field<uint32_t>(A, 0x9e, 0x74, h) : 0u);
        float o2[2];
        band_near(1, near_f4, near_f8, v38, o2);
        G_f(0xe8, o2[0]);
        G_f(0xec, o2[1]);
        band_far(BandParam{f(bx), f(by), 1}, v38, o2);
        G_f(0xf0, o2[0]);
        G_f(0xf4, o2[1]);
        band_far(g.d611f4, v38, o2);
        G_f(0xf8, o2[0]);
        G_f(0xfc, o2[1]);
        band_far(BandParam{f(b48), b4c, 1}, v38, o2);
        G_f(0x100, o2[0]);
        G_f(0x104, o2[1]);
        band_far(g.d611dc, v38, o2);
        G_f(0x108, o2[0]);
        G_f(0x10c, o2[1]);
        G_w(0x110, CW(0x384));
        G_w(0x114, CW(0x388));
        G_w(0x118, CW(0x38c));
        G_f(0x11c, C(0x39c) * C(0x39c));
        G_w(0x120, CW(0x390));
        G_w(0x124, CW(0x394));
        G_w(0x128, CW(0x398));
        G_f(0x130, clamp38 * f(0x3c72b9d6u));
        G_f(0x134, clamp38 * f(0x3bb60b60u));
        G_w(0x138, u53);
        G_w(0x13c, u5cc);
        float d50 = scene.d50, d54 = scene.d54;
        if (d54 == 0.0f && d50 == 0.0f) {
            d50 = f(0x3ca3d70au);
            d54 = f(0x3dcccccdu);
        }
        G_f(0x140, d50);
        G_f(0x144, d54);
        band_far(g.d611e8, v38, o2);
        G_f(0x148, o2[0]);
        G_f(0x14c, o2[1]);
        G_8(0x150, vb + 0x3dc);
        G_w(0x158, rd<uint32_t>(vb, 0x3e4));
        G_w(0x15c, i22);
        {
            uint32_t r4[4];
            band_round(ctx.f2a48_3c, ctx.f2a48_40, ctx.f2a48_34, g.ef4, r4);
            std::memcpy(&G[0x160 / 4], r4, 16);
        }

        // G+0x170..0x18c: the child's band values with the args / F+0x2b8 overrides (C: 0x805891f4..0x80589344)
        {
            float s8 = child_field<float>(B, 0x5e, 0x44, h);
            float s9 = child_field<float>(B, 0x5f, 0x40, h);
            float s11 = child_field<float>(B, 0x61, 0x38, h);
            float s12 = child_field<float>(B, 0x60, 0x3c, h);
            const float s13 = child_field<float>(B, 0x62, 0x50, h);
            const float s0 = child_field<float>(B, 0x63, 0x54, h);
            if (args.b1d & 1) {
                s8 = args.f20;
                s9 = args.f24;
                s11 = args.f28;
            }
            const uint64_t x = g.flags_2b8;
            const float k1e4 = f(0x461c4000u);                    // g_83e61388
            const bool on22 = (x >> 22 & 1) ? true : (args.mode != 0);
            const bool bit23 = (x & 0x800000u) != 0;
            if (on22) {
                if (!bit23) s8 = k1e4;
            } else if (bit23) {
                s8 = 0.0f;
            }
            const bool on24 = (x >> 24 & 1) ? true : (args.mode != 0);
            if (on24) {
                if ((x & 0x6000000u) == 0) {
                    s9 = k1e4;                                    // B863
                } else if ((x & 0x2000000u) == 0) {
                    s9 = s11;
                } else {
                    s12 = k1e4;
                    s11 = k1e4;
                }
            } else if (x >> 25 & 1) {
                s9 = 0.0f;
                if ((x & 0x4000000u) == 0) {
                    s12 = k1e4;
                    s11 = k1e4;
                }
            } else if (x >> 26 & 1) {
                s12 = s11 = s9 = 0.0f;
            }
            const float s1 = s9 + f(0x3c23d70au);
            if (!(s11 > s1)) s11 = s1;                            // fcmp s11, s1; b.le (taken for unordered too)
            const float s1b = (s12 > s1) ? s12 : s1;              // fcsel gt
            G_f(0x170, s8);
            G_f(0x174, s9);
            G_f(0x178, s11);
            G_f(0x17c, s1b);
            G_f(0x180, s13);
            G_f(0x184, s0);
            G_w(0x188, u5d0);
            G_f(0x18c, f5b4);
        }
        write_word(d, c, 5, ctx.w2a40);
        write_word(d, c, 6, u(ctx.f2a3c));

        G_w(0x190, scene.e88[0]);
        G_w(0x194, scene.e88[1]);
        G_w(0x198, scene.e88[2]);
        G_w(0x19c, scene.e88[3]);
        {   // the view's +0x3ec..+0x468 runs (8 bytes + two words each)
            const uint32_t runs[8][4] = {{0x1a0, 0x3ec, 0x3f4, 0x3f8}, {0x1b0, 0x3fc, 0x404, 0x408},
                                         {0x1c0, 0x40c, 0x414, 0x418}, {0x1d0, 0x44c, 0x454, 0x464},
                                         {0x1e0, 0x41c, 0x424, 0x428}, {0x1f0, 0x42c, 0x434, 0x438},
                                         {0x200, 0x43c, 0x444, 0x448}, {0x210, 0x458, 0x460, 0x468}};
            for (const auto& r : runs) {
                G_8(r[0], vb + r[1]);
                G_w(r[0] + 8, rd<uint32_t>(vb, r[2]));
                G_w(r[0] + 0xc, rd<uint32_t>(vb, r[3]));
            }
        }

        // the point lights (C: 0x80589494..0x8058a0b4)
        const float ex = rd<float>(vb, 0x10), ey = rd<float>(vb, 0x14), ez = rd<float>(vb, 0x18);
        uint32_t na = 0;
        {
            std::vector<PointLight>& L = ctx.point_lists[ctx.point_select < 2 ? ctx.point_select : 0];
            for (PointLight& p : L) {
                const float dx = p.pos[0] - ex, dy = p.pos[1] - ey, dz = p.pos[2] - ez;
                p.dist2 = std::fma(dz, dz, std::fma(dy, dy, dx * dx));
            }
            list_sort(L, [](float prev, float cur) { return prev > cur; });   // b.gt
            for (const PointLight& p : L) {
                if (na >= 8) break;                               // the sqrt < 10 check after this has no effect
                if (!light_visible(view, p.pos[0], p.pos[1], p.pos[2], p.radius)) continue;
                const float s17 = p.radius * f(0x3dcccccdu);
                const float s18 = (s17 > 1.0f ? 1.0f : s17) * f(0x477fff00u);
                const float q = (s17 < 0.0f) ? 0.0f : s18;        // fcsel mi
                const uint32_t bits = (uint32_t)p.b0 | ((uint32_t)p.b1 << 1) | ((uint32_t)p.b2 << 2);
                const uint32_t e = 0x220 / 4 + 4 * na;
                G[e] = u(p.pos[0]);
                G[e + 1] = u(p.pos[1]);
                G[e + 2] = u(p.pos[2]);
                G[e + 3] = bits | ((uint32_t)fcvtzs_w(q) << 16);
                ++na;
            }
        }
        // the line lights (C: 0x8058975c..0x80589a2c)
        uint32_t nb = 0, mask = 0;
        {
            std::vector<LineLight>& L = ctx.line_lists[ctx.line_select < 2 ? ctx.line_select : 0];
            for (LineLight& p : L) {
                const float dx = p.p[0] - ex, dy = p.p[1] - ey, dz = p.p[2] - ez;
                p.dist2 = std::fma(dz, dz, std::fma(dy, dy, dx * dx));
            }
            list_sort(L, [](float prev, float cur) { return !(prev <= cur); });   // b.le stays (NaN moves)
            for (const LineLight& p : L) {
                if (nb >= 12) break;
                const float cx = (p.q[0] + p.p[0]) * 0.5f;
                const float cy = (p.q[1] + p.p[1]) * 0.5f;
                const float cz = (p.q[2] + p.p[2]) * 0.5f;
                const float lx = p.p[0] - p.q[0], ly = p.p[1] - p.q[1], lz = p.p[2] - p.q[2];
                const float len = std::sqrt(std::fma(lz, lz, std::fma(ly, ly, lx * lx)));
                const float rad = std::fma(len, 0.5f, p.radius);
                if (!light_visible(view, cx, cy, cz, rad)) continue;
                const uint32_t e = (0x2b + 2 * nb) * 4;
                G[e] = u(p.p[0]);
                G[e + 1] = u(p.p[1]);
                G[e + 2] = u(p.p[2]);
                G[e + 3] = u(p.radius);
                G[e + 4] = u(p.q[0]);
                G[e + 5] = u(p.q[1]);
                G[e + 6] = u(p.q[2]);
                G[e + 7] = u((p.negate & 1) ? -len : len);
                mask |= (p.mask & 1) ? (1u << nb) : 0u;
                ++nb;
            }
        }
        G_w(0x2a0, na);
        G_w(0x2a4, nb);
        G_w(0x2a8, mask);

        write_vec4s(d, c, 8, G, 0x43);
        write_word(d, c, 3, it);

        // m13: the prefix sums of the unit / grid counts in 32-bit words (C: 0x80589d4c..0x80589ef4)
        {
            uint32_t cnt[10];
            cnt[0] = (scene.units[0][0].flags & 1) ? (scene.units[0][0].count + 0x1f) >> 5 : 0;
            cnt[1] = (scene.units[0][1].flags & 1) ? (scene.units[0][1].count + 0x1f) >> 5 : 0;
            cnt[2] = (scene.units[1][0].flags & 1) ? (scene.units[1][0].count + 0x1f) >> 5 : 0;
            cnt[3] = (scene.units[1][1].flags & 1) ? (scene.units[1][1].count + 0x1f) >> 5 : 0;
            cnt[4] = (scene.grids[0].loaded & 1) ? (scene.grids[0].cell_count + 0x1f) >> 5 : 0;
            for (int k = 1; k < 6; ++k)
                cnt[4 + k] = (scene.grids[k].loaded == 1) ? (scene.grids[k].cell_count + 0x1f) >> 5 : 0;
            const uint64_t stride = (uint64_t)member_stride(c, 13) * 4;
            uint64_t at = c.members[13].offset;
            uint32_t sum = 0;
            for (int k = 0; k < 10; ++k, at += stride) {
                sum += cnt[k];
                wr<uint32_t>(d, at, sum);
            }
        }
        copy_flush(c, h);
    }

    // ---- E: UboBindless (C: 0x8058a3e8..0x8058a8c8) ----
    uint8_t* bd = h.cpu_map(ctx.bindless.data, ctx.bindless.block.size);
    if (bd) {
        for (int k = 0; k < 2; ++k) {
            const uint64_t base = (uint64_t)k * 0x20;
            for (int kind = 0; kind < 2; ++kind) {
                const CtxUnitRecord& r = scene.units[k][kind];
                if (!(r.flags & 1)) continue;
                const uint64_t o = base + (uint64_t)kind * 0x10;
                wr<uint64_t>(bd, o, block_gpu_address(ring_block(r.headers), h));
                wr<uint64_t>(bd, o + 0x40, block_gpu_address(ring_block(ring_list(r.lists)), h));
                wr<uint64_t>(bd, o + 0xe0, block_gpu_address(ring_block(scene.draw_lists[kind]), h));
            }
        }
        for (int gi = 0; gi < 6; ++gi) {
            const CtxGridRecord& r = scene.grids[gi];
            if (r.loaded != 1) continue;
            wr<uint64_t>(bd, 0x80 + 0x10 * (uint64_t)gi, block_gpu_address(r.header, h));
            wr<uint64_t>(bd, 0x120 + 0x10 * (uint64_t)gi, block_gpu_address(ring_block(r.draw_list), h));
        }
    }
    copy_flush(ctx.bindless, h);
}

}  // namespace hr::port::foliage

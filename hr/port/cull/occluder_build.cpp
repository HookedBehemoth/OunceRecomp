// The CPU occluder build; the overview is in cull/occluder_build.h. Verified by line (see the header) and by
// tests/occluder_build.
#include "port/cull/occluder_build.h"

#include <cfloat>
#include <cmath>
#include <cstring>

#include "port/a64.h"
#include "port/math/logf.h"

namespace hr::port::cull::grid {

namespace {

/// fcsel d, b, a, gt after fcmp a, b: the running minimum (an unordered b leaves a; a NaN a stays)
inline float min_gt(float a, float b) { return a > b ? b : a; }
/// fcsel d, b, a, mi after fcmp a, b: the running maximum (same NaN rule)
inline float max_mi(float a, float b) { return a < b ? b : a; }

inline bool is_qnan(float v) { return std::isnan(v) && (f32_bits(v) & 0x400000u); }
/// fminnm s (FPMinNum): a quiet NaN against a non-quiet-NaN operand becomes +inf, then fmin
inline float fminnm_a64(float a, float b) {
    const bool qa = is_qnan(a), qb = is_qnan(b);
    if (qa && !qb) a = INFINITY;
    else if (qb && !qa) b = INFINITY;
    return fmin_a64(a, b);
}
/// fmaxnm s (FPMaxNum): a quiet NaN against a non-quiet-NaN operand becomes -inf, then fmax
inline float fmaxnm_a64(float a, float b) {
    const bool qa = is_qnan(a), qb = is_qnan(b);
    if (qa && !qb) a = -INFINITY;
    else if (qb && !qa) b = -INFINITY;
    return fmax_a64(a, b);
}

/// sdiv w: toward zero; by 0 gives 0; INT_MIN / -1 gives INT_MIN
inline int32_t sdiv_w(int32_t a, int32_t b) {
    if (b == 0) return 0;
    if (b == -1) return (int32_t)(0u - (uint32_t)a);
    return a / b;
}

/// clz w (32 for 0)
inline uint32_t clz32(uint32_t v) { return v == 0 ? 32u : (uint32_t)__builtin_clz(v); }

/// The bound check of every array index here: cmp idx, count; csel idx, idx, xzr, lo
inline uint64_t clamp_index(uint64_t idx, uint32_t count) { return idx < count ? idx : 0; }

/// 0x83e60ccc: the scale an infinite length is renormalised with
constexpr float kInfiniteLengthScale = 3.1298223e-20f;
/// 0x29cccccd (mov / movk w10): the length at or below which a normal is zero
const float kNormalEpsilon = f32_from_bits(0x29cccccdu);
/// 0x83e60ac4: the factor of the far depth a full cell is compared against
constexpr float kFarFactor = 0.999f;

/// The normalise blocks of cull_occluder_proj_setup: (x, y, z) at length len = sqrt(fma(z, z, fma(x, x, y * y))).
/// len <= eps (ordered): zeros; len == inf: scaled by kInfiniteLengthScale, the length recomputed, then 1 / len;
/// else times 1 / len. Every caller computes len in the order (y, x, z) as below.
struct Normal { float x, y, z; };
inline Normal normalise(float x, float y, float z) {
    const float len = std::sqrt(std::fma(z, z, std::fma(x, x, y * y)));
    if (len <= kNormalEpsilon) return {0.0f, 0.0f, 0.0f};
    if (len == INFINITY) {
        const float sy = y * kInfiniteLengthScale, sx = x * kInfiniteLengthScale, sz = z * kInfiniteLengthScale;
        const float r = 1.0f / std::sqrt(std::fma(sz, sz, std::fma(sx, sx, sy * sy)));
        return {sx * r, sy * r, sz * r};
    }
    const float r = 1.0f / len;
    return {x * r, y * r, z * r};
}

/// The store of an entry's plane (B10..B18 / B29..B37): the normal renormalised; a zero-length normal stores
/// (0, 0, 0) (the str xzr and the movi); d = fma(pz, n.z, fma(py, n.x, px * n.y)) with the first normal n
inline void store_plane(float out[4], const Normal& n, float px, float py, float pz) {
    const Normal m = normalise(n.x, n.y, n.z);
    out[0] = m.x;
    out[1] = m.y;
    out[2] = m.z;
    out[3] = std::fma(pz, n.z, std::fma(py, n.x, px * n.y));
}

/// One corner of a producer cell's slab through the current camera (cull_cpu_objects B20..B21, B61..B74): the
/// D-dependent parts first (fmsub), then x, then y. X, Y, Q are the transform's rows (T * the projection's rows 0,
/// 1, 3) and Z the transform's row 2.
struct Rows {
    float xx, xy, xz, xw;   // X
    float yx, yy, yz, yw;   // Y
    float qx, qy, qz, qw;   // Q
    float zx, zy, zz, zw;   // Z (T row 2)
};

/// A running (min, max) box of the projected corners
struct Box {
    float min_x, min_y, min_z;   // s1, s11, s14
    float max_x, max_y, max_z;   // s8, s15, s13
};

/// The four corners of one slab face at depth parameter u (D = fma(f - n, u, n)): columns (c0, c8) and (c4, cc),
/// rows (r0, r8) and (r4, rc), each point at fma(b - a, u, a). Order 00, 01, 10, 11 (x first index). with_z: the
/// z extent too (g < 1); first_nm: the very first corner enters through fminnm / fmaxnm against +-FLT_MAX (g >= 1).
void slab_face(const Rows& r, const ProjEntry& col, const ProjEntry& row, float near_a, float range_a, float u,
               bool with_z, bool first_nm, Box& b) {
    const float d = std::fma(range_a, u, near_a);
    const float xd = std::fma(-r.xz, d, r.xw);
    const float yd = std::fma(-r.yz, d, r.yw);
    const float qd = std::fma(-r.qz, d, r.qw);
    const float zd = std::fma(-r.zz, d, r.zw);
    const float y0 = std::fma(row.t[2] - row.t[0], u, row.t[0]);
    const float y1 = std::fma(row.t[3] - row.t[1], u, row.t[1]);
    for (int c = 0; c < 2; ++c) {
        const float cx = c == 0 ? std::fma(col.t[2] - col.t[0], u, col.t[0])
                                : std::fma(col.t[3] - col.t[1], u, col.t[1]);
        const float xp = std::fma(r.xx, cx, xd);
        const float yp = std::fma(r.yx, cx, yd);
        const float qp = std::fma(r.qx, cx, qd);
        const float zp = std::fma(r.zx, cx, zd);
        for (int k = 0; k < 2; ++k) {
            const float y = k == 0 ? y0 : y1;
            const float rq = 1.0f / std::fma(r.qy, y, qp);
            const float px = std::fma(r.xy, y, xp) * rq;
            const float py = std::fma(r.yy, y, yp) * rq;
            if (first_nm) {
                b.min_x = fminnm_a64(px, FLT_MAX);
                b.max_x = fmaxnm_a64(px, -FLT_MAX);
                b.min_y = fminnm_a64(py, FLT_MAX);
                b.max_y = fmaxnm_a64(py, -FLT_MAX);
                first_nm = false;
            } else {
                b.min_x = min_gt(b.min_x, px);
                b.min_y = min_gt(b.min_y, py);
                b.max_x = max_mi(b.max_x, px);
                b.max_y = max_mi(b.max_y, py);
            }
            if (with_z) {
                const float pz = std::fma(-r.zy, y, -zp);   // fnmadd
                b.min_z = min_gt(b.min_z, pz);
                b.max_z = max_mi(b.max_z, pz);
            }
        }
    }
}

/// The merge of a pyramid cell with a (min, max) pair (B90, B112): kept when the cell is valid (min >= 0, max not
/// < 0) and on the right side; the flags OR'd
inline void pyramid_merge(PyramidCell& p, float lo, float hi, uint8_t flags) {
    const float s2 = p.min_depth, s3 = p.max_depth;
    const bool valid = (s2 >= 0.0f) && !(s3 < 0.0f || std::isnan(s3));
    const bool w3 = s2 < lo;
    const bool w4 = s3 > hi;
    const float nlo = (valid && w3) ? s2 : lo;
    const float nhi = (valid && w4) ? s3 : hi;
    p.min_depth = nlo;
    p.max_depth = nhi;
    p.flags = (uint8_t)(p.flags | flags);
}

/// A sub-sample's write (B39 / B47 / B54 / B145): the mask bit, the flags, the depth max'd (the slab's depth stored
/// when the cell's is below it: b.pl / b.mi skip on NaN)
inline void cover(Cell& c, uint32_t bit_value, uint8_t flags, float depth) {
    c.mask = (uint16_t)(c.mask | bit_value);
    const float s2 = c.depth;
    c.flags = (uint8_t)(c.flags | flags);
    if (s2 < depth) c.depth = depth;   // b.pl skips (also on NaN)
}

}  // namespace

// ---- cull_occluder_proj_setup 0x80823e00 ----------------------------------------------------------------------------

void cull_occluder_proj_setup(ProjSetup& p, const Frustum& f, float a) {
    // The frustum's corners as the loops read them (byte offsets): +0x4c, +0x54, +0x58, +0x5c, +0x60 (near corners
    // 0.y, 1.x, 1.y, 1.z, 2.x), +0x7c, +0x84, +0x88, +0x8c, +0x90 (far corners 0.y, 1.x, 1.y, 1.z, 2.x)
    const auto F = [&f](uint32_t off) {
        float v;
        std::memcpy(&v, reinterpret_cast<const uint8_t*>(&f) + off, 4);
        return v;
    };
    const int32_t nx = p.nx;   // w13
    const int32_t ny0 = p.ny;  // w9
    int32_t ny = ny0;          // w14
    if (nx >= 1) {
        // B1
        const float inv = 1.0f / (float)nx;   // s2
        const float s3 = a * inv;
        float s7 = 0.0f;                      // the previous step
        float s6 = inv;
        const float s4 = 0.0f;
        for (int64_t i = 0;;) {
            // B2
            const float s19 = s3 + s7;
            float s16 = F(0x4c);
            const float s23 = F(0x54);
            float s7r = F(0x58);
            const float s25 = F(0x7c);
            float s17 = s7r - s16;
            const float s27a = F(0x84), s20a = F(0x88), s22a = F(0x8c), s21a = F(0x90);
            const float s28 = s20a - s25;
            const float s30 = s21a - s27a;
            const float s7p = s16 + s17;
            s17 = std::fma(s17, s4, s16);
            s16 = F(0x5c);
            const float s18a = F(0x60);
            const float s20b = std::fma(s28, s4, s25);
            const float s26 = std::fma(s30, s19, s27a);
            float s9 = s17 - s20b;
            const float s20c = s7p - s20b;
            const float s24 = s18a - s23;
            const float s29 = s16 - s22a;
            const float s18 = std::fma(s24, s19, s23);
            const float s31 = std::fma(s9, s29, -(s20c * s29));
            const float s21 = s18 - s26;
            const float s8 = std::fma(s29, s21, -(s29 * s21));
            s9 = std::fma(s21, s20c, -(s21 * s9));
            const Normal n1 = normalise(s31, s8, s9);   // (x s31, y s8, z s9)
            // B5
            float u1 = s6 - s3;
            u1 = u1 - s19;
            u1 = s19 + u1;
            const float s19b = std::fma(s24, u1, s23);
            const float s27 = std::fma(s30, u1, s27a);
            const float s23b = s25 + s28;
            const float s31b = s17 - s23b;
            const float s30b = s7p - s23b;
            const float s28b = s19b - s27;
            const float nx2 = std::fma(s30b, s29, -(s31b * s29));
            const float ny2 = std::fma(s29, s28b, s28b * -s29);
            const float nz2 = std::fma(s28b, s31b, -(s28b * s30b));
            const Normal n2 = normalise(nx2, ny2, nz2);
            // B9..B18
            ProjEntry& e = p.columns[clamp_index((uint64_t)i, p.column_count)];
            e.t[0] = s18;
            e.t[1] = s19b;
            e.t[2] = s26;
            e.t[3] = s27;
            store_plane(e.plane_a, n1, s17, s18, s16);
            store_plane(e.plane_b, n2, s7p, s19b, s16);
            ++i;
            s7 = s6;
            s6 = inv + s6;
            if (!(i < (int64_t)p.nx)) break;
        }
        ny = p.ny;   // B19 (w14)
    }
    // B20
    if (ny >= 1) {
        // B21 (scvtf of w9, the value loaded at entry)
        const float inv = 1.0f / (float)ny0;   // s1
        const float s0 = a * inv;
        float s4 = 1.0f;
        for (int64_t j = 0;;) {
            // B22
            float s5 = s4 - s0;
            s4 = s4 - inv;
            const float s18a = F(0x4c);
            const float s19a = F(0x54);
            const float s6a = F(0x58);
            const float s25a = F(0x7c);
            const float s7 = 0.0f;
            const float s22 = s0 + s4;
            s5 = s5 - s22;
            const float s23 = s6a - s18a;
            const float s20 = s22 + s5;
            const float s16 = std::fma(s23, s20, s18a);
            const float s5b = F(0x5c);
            float s6 = F(0x60);
            s6 = s6 - s19a;
            const float s17 = std::fma(s6, s7, s19a);
            s6 = s19a + s6;
            const float s26 = F(0x84);
            const float s27 = F(0x88) - s25a;
            const float s24 = std::fma(s27, s20, s25a);
            const float s20b = F(0x8c);
            const float s31 = s16 - s24;
            const float s29 = F(0x90) - s26;
            const float s28 = s5b - s20b;
            const float s19 = std::fma(s29, s7, s26);
            const float s8 = std::fma(s31, s28, -(s31 * s28));
            const float s21 = s17 - s19;
            const float s19c = s6 - s19;
            const float s30 = std::fma(s28, s19c, -(s28 * s21));
            const float s31b = std::fma(s21, s31, -(s19c * s31));
            const Normal n1 = normalise(s8, s30, s31b);   // (x s8, y s30, z s31)
            // B25
            const float s18 = std::fma(s23, s22, s18a);
            const float s25 = std::fma(s27, s22, s25a);
            const float s22b = s26 + s29;
            const float s27b = s6 - s22b;
            const float s22c = s17 - s22b;
            const float s23b = s18 - s25;
            const float s26b = std::fma(s28, s22c, -(s28 * s27b));
            const float s29b = std::fma(s23b, s28, -(s23b * s28));
            const float s27c = std::fma(s27b, s23b, -(s22c * s23b));
            const Normal n2 = normalise(s29b, s26b, s27c);   // (x s29, y s26, z s27)
            // B28..B37
            ProjEntry& e = p.rows[clamp_index((uint64_t)j, p.row_count)];
            e.t[0] = s16;
            e.t[1] = s18;
            e.t[2] = s24;
            e.t[3] = s25;
            store_plane(e.plane_a, n1, s16, s17, s5b);
            store_plane(e.plane_b, n2, s18, s6, s5b);
            ++j;
            if (!(j < (int64_t)p.ny)) break;
        }
    }
    // B39
    const int32_t w13 = p.nx;
    const int32_t w14 = p.ny;
    const float half_nx = (float)w13 * 0.5f;   // scvtf s0, w13, #1
    const float half_ny = (float)w14 * 0.5f;   // scvtf s2, w14, #1
    p.nx_minus_1 = (uint16_t)(w13 - 1);
    p.ny_minus_1 = (uint16_t)(w14 - 1);
    p.scale_x = f.projection[0][0] * half_nx;
    p.scale_y = half_ny * F(0x15c);
    p.offset_x = half_nx * (1.0f - F(0x150));
    p.offset_y = half_ny * (1.0f - F(0x160));
    std::memcpy(p.projection, f.projection, sizeof p.projection);
    p.near_z = f.near_z;
    p.far_z = f.far_z;
    float step = f.tan_half_fovy + f.tan_half_fovy;
    step = step / (float)w14;
    p.step = step;
    const float base = step + 1.0f;
    p.log_base = base;
    p.neg_inv_near = -1.0f / f.near_z;
    p.inv_log_base = 1.0f / math::math_logf(base);
}

// ---- cull_cpu_objects 0x808226e0 ------------------------------------------------------------------------------------

void cull_cpu_objects(GridOccluder& o, const Frustum& camera) {
    uint32_t w22 = o.flags;
    // B0 / B164
    if (w22 & (1u << GridFlag::kStatsBit)) {
        for (int k = 0; k < 6; ++k) {
            o.stat_pairs[k][0] = o.stat_pairs[k][1];
            o.stat_pairs[k][1] = 0;
        }
        o.time_us = 0;
        if ((w22 & 0x21u) != 1u) goto disabled;
        o.start_tick = os_get_system_tick();   // B165
        w22 = o.flags;
    } else if ((w22 & 0x21u) != 1u) {
        goto disabled;
    }
    {
        // B2: the current frustum
        std::memcpy(reinterpret_cast<uint8_t*>(&o.current) + kFrustumCopyBegin,
                    reinterpret_cast<const uint8_t*>(&camera) + kFrustumCopyBegin, kFrustumCopyEnd - kFrustumCopyBegin);
        if (w22 & GridFlag::kRebuildLevels) {
            // B126: the level table
            uint64_t x9;
            std::memcpy(&x9, &o.current_proj.nx, 8);
            o.level_count = 0;
            o.flags = w22 & ~GridFlag::kRebuildLevels;
            o.grid_size = x9;
            const uint32_t w = (uint32_t)x9;
            uint32_t pw;
            if (w > 0x80000000u) pw = 0x80000000u;
            else if (w == 0) pw = 1;
            else pw = 0x80000000u >> ((clz32(w - 1u) - 1u) & 31u);
            uint64_t ph64;
            if (x9 > 0x80000000ffffffffull) ph64 = 0x8000000000000000ull;
            else {
                const uint32_t h = (uint32_t)(x9 >> 32);
                if (h == 0) ph64 = 0x100000000ull;
                else ph64 = (uint64_t)(0x80000000u >> ((clz32(h - 1u) - 1u) & 31u)) << 32;
            }
            // B132
            const uint64_t packed = ph64 | pw;
            std::memcpy(&o.pyramid_width, &packed, 8);
            int32_t lw = (int32_t)pw;
            int32_t lh = (int32_t)(uint32_t)(ph64 >> 32);
            if (lw > 3 || lh >= 4) {
                // B134
                uint32_t w13 = 0;
                uint32_t first = 0;
                for (;;) {
                    const int32_t old_h = lh;
                    const int32_t old_w = lw;
                    lh = (int32_t)((uint32_t)lh + ((uint32_t)lh >> 31)) >> 1;
                    lw = (int32_t)((uint32_t)lw + ((uint32_t)lw >> 31)) >> 1;
                    Level& l = o.levels[clamp_index(w13 & 0xffu, o.level_capacity) ];
                    l.first = (uint16_t)first;
                    l.width = (uint16_t)lw;
                    l.height = (uint16_t)lh;
                    first = (uint32_t)lh * (uint32_t)lw + first;
                    o.level_count = (uint8_t)(o.level_count + 1);
                    w13 = o.level_count;
                    if (old_w > 7) continue;
                    if (old_h > 7) continue;
                    break;
                }
            }
        }
        // B3: the cells cleared
        Cell* const cells = o.cells;   // x20
        {
            const int32_t n = (int32_t)((uint32_t)o.current_proj.ny * (uint32_t)o.current_proj.nx);
            if (n >= 1) std::memset(static_cast<void*>(cells), 0, (uint64_t)(uint32_t)n << 3);
        }
        // B5..B11, B122..B124: level 0 of the pyramid emptied
        if (o.level_count != 0) {
            const uint32_t n = (uint32_t)o.levels[0].width * (uint32_t)o.levels[0].height;
            if (n != 0) {
                const uint64_t total = (uint64_t)(n & 0x7ffffffcu) + (n & 3u);
                for (uint64_t k = 0; k < total; ++k) {
                    PyramidCell& p = o.pyramid[clamp_index(k, o.pyramid_count)];
                    p.flags = 0;
                    p.min_depth = -1.0f;
                    p.max_depth = -1.0f;
                }
            }
        }
        // B12 / B167..B170: the debug rectangles reset
        if (((o.flags >> 8) & 0xffffu) & 0x802u) {
            const int32_t n = (int32_t)((uint32_t)o.producer_proj.nx * (uint32_t)o.producer_proj.ny);
            if (n >= 1) {
                for (int64_t k = 0;;) {
                    DebugRect& r = o.rects[clamp_index((uint64_t)k, o.rect_count)];
                    ++k;
                    r.min[0] = FLT_MAX;
                    r.min[1] = FLT_MAX;
                    r.min[2] = FLT_MAX;
                    r.max[0] = -FLT_MAX;
                    r.max[1] = -FLT_MAX;
                    r.max[2] = -FLT_MAX;
                    r.zero[0] = 0;
                    r.zero[1] = 0;
                    if (!(k < (int64_t)o.producer_proj.ny * (int64_t)o.producer_proj.nx)) break;
                }
            }
        }
        // B13: the rows the loop needs, read before the two setups
        const float (*bview)[4] = o.current.view;                    // O+0x328 rows 0..2
        float r0[4], r1[4], r2[4];
        std::memcpy(r0, bview[0], 16);
        std::memcpy(r1, bview[1], 16);
        std::memcpy(r2, bview[2], 16);
        float ai0[4], ai1[4], ai2[4];
        std::memcpy(ai0, o.producer.inverse_view[0], 16);            // O+0xe8
        std::memcpy(ai1, o.producer.inverse_view[1], 16);
        std::memcpy(ai2, o.producer.inverse_view[2], 16);
        float p0[4], p1[4], p3[4];
        std::memcpy(p0, o.current.projection[0], 16);                // O+0x3c8
        std::memcpy(p1, o.current.projection[1], 16);
        std::memcpy(p3, o.current.projection[3], 16);
        const int32_t W = o.current_proj.nx;    // w22
        const int32_t H = o.current_proj.ny;    // w23
        const uint32_t sub_b = o.sub;           // w21
        cull_occluder_proj_setup(o.producer_proj, o.producer, 0.0f);
        cull_occluder_proj_setup(o.current_proj, o.current, 0.0f);
        const float near_b = o.current.near_z;                       // s3 (O+0x448)
        float s0 = o.producer.far_z - o.producer.near_z;
        const uint32_t w13f = o.flags;
        int32_t w1 = o.producer_proj.ny;
        const float inv_range = s0 > 0.0f ? 1.0f / s0 : 1.0f;
        const float cull_near = (o.cull_near < 0.0f || std::isnan(o.cull_near)) ? near_b : o.cull_near;   // [sp+0x20]
        const float mark_near = (o.mark_near < 0.0f || std::isnan(o.mark_near)) ? near_b : o.mark_near;   // [sp+0x18]
        const float depth_floor = (o.depth_floor >= 0.0f && (w13f & GridFlag::kDepthFloor)) ? o.depth_floor : near_b;
        const uint32_t sub = o.sub;             // w14 (b[O+0x6dd] reloaded)
        const float thickness = (o.thickness < 0.0f || std::isnan(o.thickness)) ? 1.0f : inv_range * o.thickness;
        const bool sub_gt1 = sub > 1;
        uint32_t count = 0;                     // w8: the covered sub-samples
        if (w1 >= 1 && o.producer_proj.nx >= 1) {
            // B15: the transform T = B view * A inverse view (rows), then X, Y, Q = T * projection rows 0, 1, 3
            const auto trow = [&](const float r[4], float out[4]) {
                for (int k = 0; k < 4; ++k) {
                    float v = ai0[k] * r[0];
                    v = std::fma(ai1[k], r[1], v);
                    v = std::fma(ai2[k], r[2], v);
                    out[k] = (k == 3 ? r[3] : 0.0f) + v;
                }
            };
            float t0[4], t1[4], t2[4];
            trow(r2, t2);   // v31
            trow(r1, t1);   // v2
            trow(r0, t0);   // v3
            const auto prow = [&](const float pr[4], float out[4]) {
                for (int k = 0; k < 4; ++k) {
                    float v = t0[k] * pr[0];
                    v = std::fma(t1[k], pr[1], v);
                    v = std::fma(t2[k], pr[2], v);
                    out[k] = (k == 3 ? pr[3] : 0.0f) + v;
                }
            };
            float q[4], y[4], x[4];
            prow(p3, q);    // v9
            prow(p1, y);    // v12
            prow(p0, x);    // v7
            const Rows rows{x[0], x[1], x[2], x[3], y[0], y[1], y[2], y[3], q[0], q[1], q[2], q[3],
                            t2[0], t2[1], t2[2], t2[3]};
            const uint32_t mark_bit = (w13f >> GridFlag::kMarkShift) & 2u;   // [sp+0x10]
            const uint32_t neg_mask = (w13f >> GridFlag::kMarkShift) & 3u;   // [sp+0xc]
            const bool fill = sub_gt1 && ((w13f >> GridFlag::kFillBit) & 1u);
            const uint32_t full = ~(0xffffffffu << ((sub * sub) & 31u));      // w12
            const int32_t Hs_i = (int32_t)((uint32_t)H * sub_b);              // w10
            const int32_t Ws_i = (int32_t)((uint32_t)W * sub_b);              // w15
            const float Ws = (float)Ws_i;
            const float Ws_m1 = Ws + -1.0f;
            const float Hs = (float)Hs_i;
            const float Hs_m1 = Hs + -1.0f;
            int32_t gw = o.producer_proj.nx;   // w3
            for (int64_t j = 0;;) {
                // B16
                if (gw >= 1) {
                    const uint32_t row_base = (uint32_t)gw * (uint32_t)j;   // w2
                    for (int64_t i = 0;;) {
                        // B18
                        const uint64_t idx = (uint64_t)i + row_base;
                        const float g = o.grid_abs[idx];
                        const uint8_t negative = o.grid_negative[idx];
                        const float u2 = thickness + g;   // s27
                        const ProjEntry& col = o.producer_proj.columns[clamp_index((uint64_t)i, o.producer_proj.column_count)];
                        const ProjEntry& row = o.producer_proj.rows[(uint64_t)j < o.producer_proj.row_count ? j : 0];
                        const float near_a = o.producer.near_z;
                        const float range_a = o.producer.far_z - near_a;
                        Box b;
                        if (g >= 1.0f) {
                            // B61..B74: the far plane; the corners at u = g, then g + thickness
                            slab_face(rows, col, row, near_a, range_a, g, false, true, b);
                            slab_face(rows, col, row, near_a, range_a, u2, false, false, b);
                            b.min_z = fminnm_a64(o.current.far_z, FLT_MAX);
                            b.max_z = fmaxnm_a64(o.current.far_z, -FLT_MAX);
                        } else {
                            // B19..B22, B138
                            b = {FLT_MAX, FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX, -FLT_MAX};
                            slab_face(rows, col, row, near_a, range_a, g, true, false, b);
                            slab_face(rows, col, row, near_a, range_a, u2, true, false, b);
                        }
                        // B23
                        if (!(b.min_z < cull_near)) {
                            // B24
                            const uint32_t w5f = (b.min_z > mark_near || std::isnan(b.min_z) || std::isnan(mark_near))
                                                     ? 0u : mark_bit;
                            const float dw = depth_floor > b.max_z ? depth_floor : b.max_z;
                            const float m = o.margin;
                            // B26..B34: the rectangle in sub-samples (y flipped)
                            const float x0f = std::fma((b.min_x + 1.0f) * 0.5f, Ws, m);
                            float x0 = x0f > Ws_m1 ? Ws_m1 : x0f;
                            if (x0f < 0.0f) x0 = 0.0f;
                            const float yaf = std::fma((b.max_y + 1.0f) * 0.5f, Hs, -m);
                            float ya = yaf > Hs_m1 ? Hs_m1 : yaf;
                            if (yaf < 0.0f) ya = 0.0f;
                            const float x1f = std::fma((b.max_x + 1.0f) * 0.5f, Ws, -m);
                            float x1 = x1f > Ws_m1 ? Ws_m1 : x1f;
                            if (x1f < 0.0f) x1 = 0.0f;
                            const float ybf = std::fma((b.min_y + 1.0f) * 0.5f, Hs, m);
                            float yb = ybf > Hs_m1 ? Hs_m1 : ybf;
                            if (ybf < 0.0f) yb = 0.0f;
                            const int32_t xe = fcvtzs_w(x1);                                   // w7
                            const uint8_t flags4 = (uint8_t)(w5f | (neg_mask & negative));    // w4
                            const int32_t xs = fcvtzs_w(x0);                                   // w5
                            const int32_t ys = (int32_t)((uint32_t)Hs_i + ~(uint32_t)fcvtzs_w(ya));   // w6
                            const int32_t yb_i = fcvtzs_w(yb);                                 // w14
                            const int32_t ye = (int32_t)((uint32_t)Hs_i + ~(uint32_t)yb_i);    // w27
                            const int32_t y_end = (int32_t)((uint32_t)Hs_i - (uint32_t)yb_i);  // w25 / w23
                            const int32_t x_end = (int32_t)((uint32_t)xe + 1u);                // w23 / w21
                            const auto cell_at = [&](int32_t cell_index) -> Cell& {
                                return cells[(int64_t)cell_index];
                            };
                            if (fill) {
                                // B35: the whole cells
                                const int32_t sb = o.sub;
                                const int32_t cx_end = sdiv_w(x_end, sb);                                    // w24
                                const int32_t cy_end = sdiv_w(y_end, sb);                                    // w26
                                const int32_t cx_begin = sdiv_w((int32_t)((uint32_t)(sb - 1) + (uint32_t)xs), sb);   // w21
                                const int32_t cy_begin = sdiv_w((int32_t)((uint32_t)(sb - 1) + (uint32_t)ys), sb);   // w0
                                if (cy_begin < cy_end) {
                                    // subs w28, w24, w21; b.le: the signed compare, not the wrapped difference's sign
                                    const int32_t ncx = (int32_t)((uint32_t)cx_end - (uint32_t)cx_begin);   // w28
                                    if (cx_end > cx_begin) {
                                        const int64_t n = (int64_t)cx_end - (int64_t)cx_begin;   // x15
                                        for (int32_t cy = cy_begin;;) {
                                            const int32_t rb = (int32_t)((uint32_t)o.current_proj.nx * (uint32_t)cy);
                                            Cell* c = cells + (int64_t)cx_begin + (int64_t)rb;
                                            for (int64_t k = n;;) {
                                                cover(*c, full, flags4, dw);
                                                ++c;
                                                if (--k == 0) break;
                                            }
                                            count += (uint32_t)ncx;
                                            ++cy;
                                            if (cy == cy_end) break;
                                        }
                                    }
                                }
                                // B43: the sub-samples of the partial cells
                                if (ys <= ye) {
                                    const uint32_t width = (uint32_t)x_end - (uint32_t)xs;   // w27
                                    for (int32_t yy = ys;;) {
                                        if (xs <= xe) {
                                            const int32_t s = o.sub;
                                            const int32_t cy = sdiv_w(yy, s);
                                            const int32_t yrem = (int32_t)((uint32_t)yy - (uint32_t)cy * (uint32_t)s);
                                            const int32_t rb = (int32_t)((uint32_t)o.current_proj.nx * (uint32_t)cy);
                                            if (cy_end > cy && cy >= cy_begin) {
                                                // B53: skip the whole cells
                                                for (int32_t xx = xs;;) {
                                                    const int32_t s2 = o.sub;
                                                    const int32_t cx = sdiv_w(xx, s2);
                                                    if (!(cx >= cx_begin && cx_end > cx)) {
                                                        Cell& c = cell_at((int32_t)((uint32_t)cx + (uint32_t)rb));
                                                        const uint32_t bit = ((uint32_t)yrem - (uint32_t)cx) * (uint32_t)s2 + (uint32_t)xx;
                                                        cover(c, 1u << (bit & 31u), flags4, dw);
                                                        ++count;
                                                    }
                                                    ++xx;
                                                    if (x_end == xx) break;
                                                }
                                            } else {
                                                // B47
                                                for (int32_t xx = xs;;) {
                                                    const int32_t s2 = o.sub;
                                                    const int32_t cx = sdiv_w(xx, s2);
                                                    Cell& c = cell_at((int32_t)((uint32_t)cx + (uint32_t)rb));
                                                    const uint32_t bit = ((uint32_t)yrem - (uint32_t)cx) * (uint32_t)s2 + (uint32_t)xx;
                                                    cover(c, 1u << (bit & 31u), flags4, dw);
                                                    ++xx;
                                                    if (x_end == xx) break;
                                                }
                                                count += width;
                                            }
                                        }
                                        ++yy;
                                        if (yy == y_end) break;
                                    }
                                }
                            } else if (ys <= ye) {
                                // B139, B142..B149: every sub-sample
                                const uint32_t width = (uint32_t)x_end - (uint32_t)xs;   // w22
                                for (int32_t yy = ys;;) {
                                    if (xs <= xe) {
                                        const int32_t s = o.sub;
                                        const int32_t cy = sdiv_w(yy, s);
                                        const int32_t rb = (int32_t)((uint32_t)o.current_proj.nx * (uint32_t)cy);
                                        const int32_t yrem = (int32_t)((uint32_t)yy - (uint32_t)cy * (uint32_t)s);
                                        for (int32_t xx = xs;;) {
                                            const int32_t s2 = o.sub;
                                            const int32_t cx = sdiv_w(xx, s2);
                                            Cell& c = cell_at((int32_t)((uint32_t)cx + (uint32_t)rb));
                                            const uint32_t bit = ((uint32_t)yrem - (uint32_t)cx) * (uint32_t)s2 + (uint32_t)xx;
                                            cover(c, 1u << (bit & 31u), flags4, dw);
                                            ++xx;
                                            if (x_end == xx) break;
                                        }
                                        count += width;
                                    }
                                    ++yy;
                                    if (yy == y_end) break;
                                }
                            }
                            // B58 / B141
                            if ((o.flags >> 9) & 1u) {
                                DebugRect& r = o.rects[clamp_index(idx, o.rect_count)];
                                r.min[0] = b.min_x;
                                r.min[1] = b.min_y;
                                r.min[2] = b.min_z;
                                r.max[0] = b.max_x;
                                r.max[1] = b.max_y;
                                r.max[2] = b.max_z;
                            }
                        }
                        // B59
                        ++i;
                        gw = o.producer_proj.nx;
                        if (!(i < (int64_t)gw)) break;
                    }
                    w1 = o.producer_proj.ny;   // B75
                }
                // B76
                ++j;
                if (!(j < (int64_t)w1)) break;
            }
        }
        // B77 / B78: the cells marked; O's depth range; level 0 of the pyramid
        o.cell_flags = 0;
        std::memset(o.stats, 0, sizeof o.stats);
        o.min_depth = -1.0f;
        o.max_depth = -1.0f;
        int32_t hh = o.current_proj.ny;   // w16
        int32_t ww = o.current_proj.nx;   // w0
        float c_full_far = 0.0f, c_partial = 0.0f, c_clear = 0.0f;   // s0, s1, s8
        if (hh >= 1 && ww >= 1) {
            // B80
            const uint32_t sub2 = o.sub;
            const uint32_t not_full = 0xffffffffu << ((sub2 * sub2) & 31u);   // w13
            const float far_limit = o.current.far_z * kFarFactor;              // s0
            int32_t n_partial = 0, n_full_far = 0, n_clear = 0;                // w9, w11, w10
            for (int32_t yy = 0;;) {
                // B81
                if (ww >= 1) {
                    Cell* c = cells + (uint64_t)((uint32_t)ww * (uint32_t)yy);
                    for (int64_t xx = 0;;) {
                        // B83
                        float d;
                        if ((not_full ^ c->mask) != 0xffffffffu) {
                            // B94
                            c->marks = (uint8_t)(c->marks | 2u);
                            d = o.current.far_z;
                            ++n_partial;
                            c->depth = d;
                        } else {
                            d = c->depth;
                            if (far_limit <= d) {   // b.ls (not on NaN)
                                c->marks = (uint8_t)(c->marks | 1u);
                                ++n_full_far;
                            }
                            if ((c->flags & 3u) == 0) ++n_clear;
                        }
                        const uint8_t cf = c->flags;
                        // B86..B89
                        float s3 = o.max_depth, s2 = o.min_depth;
                        bool w1b = s3 >= 0.0f;
                        if (s2 < 0.0f || std::isnan(s2)) w1b = false;
                        const bool w2b = (s2 < d) ? w1b : false;
                        if (!w2b) s2 = d;
                        const bool w1c = (s3 > d) ? w1b : false;   // csel le (taken on NaN)
                        if (!w1c) s3 = d;
                        o.min_depth = s2;
                        o.max_depth = s3;
                        o.cell_flags = (uint8_t)(o.cell_flags | cf);
                        if (o.level_count != 0) {
                            // B90
                            const uint32_t pi = ((uint32_t)yy >> 1) * o.levels[0].width + ((uint32_t)xx >> 1);
                            PyramidCell& p = o.pyramid[pi < o.pyramid_count ? pi : 0];
                            pyramid_merge(p, c->depth, c->depth, c->flags);
                        }
                        // B91
                        ++xx;
                        ++c;
                        ww = o.current_proj.nx;
                        if (!(xx < (int64_t)ww)) break;
                    }
                    hh = o.current_proj.ny;   // B95
                }
                ++yy;
                if (!(yy < hh)) break;
            }
            c_full_far = (float)n_full_far;
            c_partial = (float)n_partial;
            c_clear = (float)n_clear;
        }
        // B102
        const float inv_n = 1.0f / (float)(int32_t)((uint32_t)hh * (uint32_t)ww);
        o.stats[0] = c_full_far * inv_n;
        o.stats[1] = c_partial * inv_n;
        o.stats[2] = inv_n * 0.0f;
        o.stats[3] = c_clear * inv_n;
        uint32_t lc = o.level_count;   // w14
        if (lc >= 2) {
            // B103..B117: each level from the one below
            for (int64_t k = 0;;) {
                const Level& src = o.levels[clamp_index((uint64_t)k, o.level_capacity)];
                const Level& dst = o.levels[clamp_index((uint64_t)k + 1, o.level_capacity)];
                ++k;
                uint32_t h16 = src.height;
                if (h16 != 0) {
                    uint32_t w0 = src.width;
                    for (uint32_t yy = 0;;) {
                        if (w0 != 0) {
                            const uint32_t drow = (yy >> 1) * dst.width + dst.first;   // w17
                            const uint32_t srow = yy * w0 + src.first;                 // w18
                            for (uint64_t xx = 0;;) {
                                const uint64_t si = clamp_index((uint64_t)srow + xx, o.pyramid_count);
                                uint32_t di = drow + ((uint32_t)xx >> 1);
                                di = di < o.pyramid_count ? di : 0;
                                PyramidCell& d = o.pyramid[di];
                                if ((((uint32_t)yy | (uint32_t)xx) & 1u) == 0) {
                                    // B113
                                    d.flags = 0;
                                    d.min_depth = -1.0f;
                                    d.max_depth = -1.0f;
                                }
                                const PyramidCell& s = o.pyramid[si];
                                const float lo = s.min_depth;
                                if (!(lo < 0.0f || std::isnan(lo))) {
                                    const float hi = s.max_depth;
                                    if (!(hi < 0.0f || std::isnan(hi))) pyramid_merge(d, lo, hi, s.flags);
                                }
                                // B108
                                w0 = src.width;
                                ++xx;
                                if (xx >= w0) break;
                            }
                            h16 = src.height;   // B114
                        }
                        ++yy;
                        if (!(yy < (h16 & 0xffffu))) break;
                    }
                    lc = o.level_count;   // B116
                }
                // B117
                if (!((int64_t)k < (int64_t)(lc & 0xffu) - 1)) break;
            }
        }
        // B118
        const uint32_t mx = o.max_levels;
        o.top_level = (uint8_t)((mx < (lc & 0xffu) ? mx : (lc & 0xffu)) - 1u);
        if ((o.flags >> GridFlag::kStatsBit) & 1u) {
            // B171: ldadd w8, w8, [O+0x704] and (below) ldadd w0, w8, [O+0x6f8], atomic adds in the engine; plain
            // adds here are exact while one thread runs the build (the engine runs it on one job thread too, the
            // result registers unused)
            o.stat_pairs[0][1] += count;
            const int64_t ticks = (int64_t)(os_get_system_tick() - o.start_tick);
            o.time_us += (uint32_t)os_ticks_to_microseconds(ticks);
        }
        return;
    }
disabled:
    // B166
    o.cell_flags = 0;
    o.max_depth = camera.far_z;
    o.min_depth = camera.far_z;
}

// ---- cull_grid_occluder 0x80822260 ----------------------------------------------------------------------------------

void cull_grid_occluder(const GridDepthBuffer& dbx, GridOccluder& o) {
    if (!(dbx.state & kGridStateValid)) {
        o.flags &= ~GridFlag::kGridValid;
    } else {
        o.flags |= GridFlag::kGridValid;
        o.producer_proj.nx = dbx.grid_width;    // O+0x510 = q[DBX+0x37bc]
        o.producer_proj.ny = dbx.grid_height;
        // The stack frustum (sp+8): [g_84c9e7d8] = (1, 0, 0), [g_84c9dee0] = the 3x4 identity, [g_84ca7930] = the
        // 4x4 identity
        Frustum f;
        f.vtable = 0x84b4a8f8u;
        for (auto& pl : f.side_planes) { pl[0] = 1.0f; pl[1] = 0.0f; pl[2] = 0.0f; pl[3] = 0.0f; }
        std::memset(reinterpret_cast<uint8_t*>(&f) + 0x44, 0, 100);   // +0x44..+0xa8 (corners)
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 4; ++c) f.inverse_view[r][c] = (r == c) ? 1.0f : 0.0f;
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c) {
                const float v = (r == c) ? 1.0f : 0.0f;
                f.view44[r][c] = v;
                f.projection[r][c] = v;
                f.inverse_projection[r][c] = v;
            }
        std::memcpy(f.view, dbx.view, sizeof f.view);
        f.near_z = 1.0f;
        f.far_z = 1000.0f;
        f.fovy = f32_from_bits(0x3f490fdbu);     // pi / 4
        f.aspect = f32_from_bits(0x3fe38e39u);   // 16 / 9
        f.unk_1d8 = 1.0f;
        f.tan_half_fovy = 1.0f;
        f.inv_tan_half_fovy = 1.0f;
        f.inv_depth_range = f32_from_bits(0x3a833405u);
        f.offset[0] = 0.0f;
        f.offset[1] = 0.0f;
        for (auto& pl : f.world_planes) { pl[0] = 1.0f; pl[1] = 0.0f; pl[2] = 0.0f; pl[3] = 0.0f; }
        f.aabb_min[0] = f.aabb_min[1] = f.aabb_min[2] = FLT_MAX;
        f.aabb_max[0] = f.aabb_max[1] = f.aabb_max[2] = -FLT_MAX;
        f.unk_268 = 0;
        mtx34_inverse(f.inverse_view, dbx.view);   // 0x80822374
        // +0x108: the view transposed with (0, 0, 0, 1)
        for (int c = 0; c < 4; ++c) {
            f.view44[c][0] = dbx.view[0][c];
            f.view44[c][1] = dbx.view[1][c];
            f.view44[c][2] = dbx.view[2][c];
            f.view44[c][3] = c == 3 ? 1.0f : 0.0f;
        }
        frustum_from_projection(dbx.near_z, dbx.far_z, dbx.fovy, dbx.aspect, f, dbx.projection_arg, dbx.offset_arg);
        std::memcpy(reinterpret_cast<uint8_t*>(&o.producer) + kFrustumCopyBegin,
                    reinterpret_cast<const uint8_t*>(&f) + kFrustumCopyBegin, kFrustumCopyEnd - kFrustumCopyBegin);
        // 0x8082255c..: |g| and g < 0 per sample (fcsel mi: NaN and -0 kept; cset mi)
        const int32_t n = (int32_t)((uint32_t)dbx.grid_height * (uint32_t)dbx.grid_width);
        const GridSample* s = dbx.grid;
        for (int64_t i = 0; i < (int64_t)n; ++i) {
            const float g = s[i].depth;
            o.grid_abs[i] = g < 0.0f ? -g : g;
            o.grid_negative[i] = g < 0.0f ? 1 : 0;
        }
    }
    cull_cpu_objects(o, *dbx.camera);
}

}  // namespace hr::port::cull::grid

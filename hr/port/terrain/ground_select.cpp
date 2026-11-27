// Verified against 0x807f75e0 .. 0x807fad78 (ported parts), 0x807fb000 .. 0x807fc118 by line on 2026-11-27: 2 deviations fixed; work parts edit checked on 2026-11-27: 0 deviations
//   tera_ground_node_test: the half bit's range is read through args->context (+0x28), as the engine does
//   tera_ground_select: the level bias's log is the engine's math_logf (PLT 0x83c61db0, port/math/logf.h), not std::log
//   wiring (2026-11-27): the post-walk calls go to ground_select_post.h's tera_ground_link_neighbours_grid /
//   tera_ground_leaf_textures_grid, the grid handed between them (x24, live 0x807f8b4c / 0x807f9c6c .. 0x807f9a8c)
// The Ground stage's patch selection (tera_ground_select 0x807f75e0, tera_ground_node_test 0x807fb000); the
// overview is in terrain/ground_select.h. Exactness: std::fma exactly at the engine's fmadd / fmsub / fmla, the A64
// NaN rule at every branch (taken on NaN for ne, lt, le, hi, pl; not for eq, ge, gt, ls, mi), the engine's own
// round-half-away and float-to-half code, stores in the engine's order.
#include "port/terrain/ground_select.h"
#include "port/terrain/ground_select_post.h"

#include <bit>
#include <cmath>
#include <cstring>

#include "port/a64.h"

namespace hr::port::terrain {

namespace {

constexpr uint8_t bit(NodeBits b) { return (uint8_t)b; }
constexpr uint8_t bit(RecordFlag f) { return (uint8_t)f; }
constexpr uint8_t bit(StageFlag f) { return (uint8_t)f; }
constexpr uint32_t bit(ResourceFlag f) { return (uint32_t)f; }
constexpr uint32_t bit(SceneFlag f) { return (uint32_t)f; }

/// g_84cd9038: a child's corner in its parent's uv (by child index)
constexpr float kChildUv[8][2] = {{0.0f, 0.0f},   {1.0f, 0.0f},  {0.0f, 1.0f},  {1.0f, 1.0f},    // 0x83f8c8d8: indexed by
                                   {-0.5f, -0.5f}, {0.5f, -0.5f}, {-0.5f, 0.5f}, {0.5f, 0.5f}};   // bits >> 4 & 7 (4..7: I, unreached)
/// g_84cd9030: a child's centre offset in parent sizes
constexpr float kChildOffset[4][2] = {{-0.5f, -0.5f}, {0.5f, -0.5f}, {-0.5f, 0.5f}, {0.5f, 0.5f}};
/// 0x83e7a680 (read at 0x83e7a684 - 4): a virtual quarter's uv centre
constexpr float kQuarterUv[4][2] = {{0.25f, 0.25f}, {0.75f, 0.25f}, {0.25f, 0.75f}, {0.75f, 0.75f}};
/// g_83e61090: log2(e)
constexpr float kLog2e = 1.4426950216293335f;
/// g_83e614b0
constexpr float kBoundsScale = 65535.0f;

/// The node's resource for the descriptor's slot: the packed array indexed by the present slots below it; null when
/// the slot is absent (C: the popcount at 0x807f7774 and its copies)
TeraResource* node_resource(const TeraNode* n, const TeraDescriptor* d) {
    const uint32_t slot = d->slot & 31u;
    const uint32_t mask = n->resource_mask;
    if (!((mask >> slot) & 1u)) return nullptr;
    const uint32_t below = mask & ~(0xffffffffu << slot);
    return n->resources[(uint32_t)std::popcount(below)];
}

/// C: tbnz +0x14 #2, else +8 != 0, +0x18 != 0, +0x18 >> 30 == 0
bool resource_ready(const TeraResource* r) {
    if (r->flags & bit(ResourceFlag::kReady)) return true;
    if (r->data == nullptr) return false;
    if (r->state == 0) return false;
    return (r->state >> 30) == 0;
}

/// The current residency bitset's first word for the node (C: 0x807f7eb4..0x807f7ec8)
bool node_resident(const TeraGroundStage* s, const TeraNode* n) {
    const TeraResidency* r = s->residency;
    const uint64_t* bits = r->bitsets[(r->flags >> 1) & 1u];
    const uint32_t id = n->id;
    return (bits[(id >> 6) * 2] >> (id & 63u)) & 1u;
}

/// The root gate's second word (C: 0x807f7810..0x807f7820)
bool node_resident_second(const TeraGroundStage* s, const TeraNode* n) {
    const TeraResidency* r = s->residency;
    const uint64_t* bits = r->bitsets[(r->flags >> 1) & 1u];
    const uint32_t id = n->id;
    return (bits[(id >> 5) | 1u] >> (id & 63u)) & 1u;
}

/// A resident node whose resource for the stage's descriptor exists and is ready (the walk's ancestor test)
bool node_usable(const TeraGroundStage* s, const TeraNode* n) {
    if (!node_resident(s, n)) return false;
    const TeraResource* r = node_resource(n, s->descriptor);
    if (r == nullptr) return false;
    return resource_ready(r);
}

/// The custom round at 0x807f8dd0 and 0x807f76fc: half away from zero, saturating (the frac compares keep the A64
/// NaN rule: a NaN frac keeps the truncation)
int32_t round_half_away(float x) {
    const int32_t t = fcvtzs_w(x);
    const float frac = x - (float)t;
    if (frac >= 0.5f) return x >= 2147483648.0f ? INT32_MAX : (int32_t)((uint32_t)t + 1u);    // b.ge (not on NaN)
    if (frac <= -0.5f) return x <= -2147483648.0f ? INT32_MIN : (int32_t)((uint32_t)t - 1u);  // b.ls (not on NaN)
    return t;
}

/// floor as fcvtzs; fcmp; fccmp ne; cset lt (a NaN subtracts 1: unordered is ne, then lt)
int32_t floor_a64(float x) {
    const int32_t t = fcvtzs_w(x);
    const bool ne = !(x == (float)t);
    const bool lt = ne && !(x >= 0.0f);
    return t - (lt ? 1 : 0);
}

/// The engine's float-to-half (0x807fbe0c..0x807fbe8c): round to nearest even, overflow and NaN to sign | 0x7fff
uint16_t half_from_float(float f) {
    const uint32_t u = f32_bits(f);
    const uint32_t a = u & 0x7fffffffu;
    uint32_t h = u >> 16;
    if (a > 0x47ffefffu) return (uint16_t)(h | 0x7fffu);
    h &= 0x8000u;
    uint32_t m;
    if ((a >> 23) > 0x70u) {
        m = a + 0x48000000u;
    } else {
        uint32_t sh = 0x71u - (a >> 23);
        sh = sh < 0x17u ? sh : 0x17u;
        m = (0x800000u | (u & 0x7fffffu)) >> sh;
    }
    m = m + ((m >> 13) & 1u);
    m = m + 0xfffu;
    return (uint16_t)(((m >> 13) & 0x7fffu) | h);
}

/// fcsel's choice on fcmp a, b with mi (a < b; NaN takes the second)
inline float sel_mi(float a, float b, float if_true, float if_false) { return a < b ? if_true : if_false; }

/// The view parameter block's float at a byte offset (node_test's promotion reads class ranges past index 2)
float view_float(const TeraViewParams* v, uint32_t offset) {
    float f;
    std::memcpy(&f, (const uint8_t*)v + offset, 4);
    return f;
}

/// The resource's memory pools invalidated, then kInvalidate cleared with a cas loop (0x807fb0d0..0x807fb150)
void resource_invalidate(TeraResource* r) {
    TeraResourceData* d = r->data;
    NvnMemoryPool* p0 = d->map0_pool;
    if (p0 != nullptr) {
        const uint64_t size = d->map0_size;
        const uint64_t off = d->map0_offset;
        if (nvn_memory_pool_get_flags(p0) & 4u) {
            const uint64_t lo = off & ~0x3full;
            const uint64_t hi = (off + size + 0x3f) & ~0x3full;
            nvn_memory_pool_invalidate_mapped_range(p0, (int64_t)lo, (int64_t)(hi - lo));
        }
    }
    NvnMemoryPool* p1 = d->map1_pool;
    if (p1 != nullptr) {
        const uint64_t off = d->map1_offset;
        const uint64_t size = d->map1_size;
        if (nvn_memory_pool_get_flags(p1) & 4u) {
            const uint64_t lo = off & ~0x3full;
            const uint64_t hi = (off + size + 0x3f) & ~0x3full;
            nvn_memory_pool_invalidate_mapped_range(p1, (int64_t)lo, (int64_t)(hi - lo));
        }
    }
    uint32_t expected = r->flags;
    while (!__atomic_compare_exchange_n(&r->flags, &expected, expected & ~bit(ResourceFlag::kInvalidate), false,
                                        __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
    }
}

/// A 4-lane vector (lane 3 is 0 throughout the subdivision)
struct V4 {
    float l[4];
};
V4 vsub(const V4& a, const V4& b) { return {{a.l[0] - b.l[0], a.l[1] - b.l[1], a.l[2] - b.l[2], a.l[3] - b.l[3]}}; }
/// fmla acc, k, d (acc + k * d, fused)
V4 vfmla(const V4& acc, float k, const V4& d) {
    return {{std::fma(k, d.l[0], acc.l[0]), std::fma(k, d.l[1], acc.l[1]), std::fma(k, d.l[2], acc.l[2]),
             std::fma(k, d.l[3], acc.l[3])}};
}
/// fsub; fmul; faddp v.4s; faddp s: (x² + y²) + (z² + w²)
float vdist2(const V4& p, const V4& q) {
    const V4 d = vsub(p, q);
    const float s0 = d.l[0] * d.l[0], s1 = d.l[1] * d.l[1], s2 = d.l[2] * d.l[2], s3 = d.l[3] * d.l[3];
    return (s0 + s1) + (s2 + s3);
}

/// The distance-class step of a leaf (0x807fbdcc..0x807fc000); returns the flags byte as finally stored
uint8_t classify(TeraRecord* rec, uint8_t flags, const TeraViewParams* v, float d, float far) {
    uint32_t c;
    if (!(v->class_ranges[1].end < d)) c = v->class_ranges[0].end < d ? 1u : 0u;   // b.pl (taken on NaN); cset mi
    else c = 2u;
    const uint32_t kept = flags & ~3u;
    rec->flags = (uint8_t)(c | kept);
    const uint32_t m = v->min_class;
    const uint32_t c2 = m > c ? m : c;                                               // csel hi
    uint32_t w = (flags & ~3u) | (c2 & 3u);                                          // bfxil
    const uint32_t c3 = c2 & 3u;
    rec->flags = (uint8_t)w;
    if (c3 == 2u) return (uint8_t)w;
    const float threshold = view_float(v, 8u + (c3 + 1u) * 8u);
    if (far <= threshold || std::isnan(far) || std::isnan(threshold)) return (uint8_t)w;   // b.le (taken on NaN)
    w = ((c3 + 1u) & 3u) | kept;
    rec->flags = (uint8_t)w;
    return (uint8_t)w;
}

}  // namespace

// ============================================================================================================
// tera_ground_node_test 0x807fb000..0x807fc118
// ============================================================================================================

/// One node or virtual quarter. Its box spans the centre ± size / 2 and, in height, the resource's (or the bounds
/// grid's) range within the view's height range. The eye distance is 2D to the box, or in mode 3D the distance to
/// the closest point of the patch surface given by four corner heights. It is a leaf when small, far or deep enough;
/// beyond the cull distance it gets no record. Otherwise its record is filed in the bucket of its level.
bool tera_ground_node_test(float size, float u0, float v0, float uv_scale, float height_u, float height_v,
                           float height_uv_size, TeraNodeTestArgs* args, TeraNode* node, const float* centre,
                           TeraNode* ancestor, uint32_t parent_index, uint32_t level) {
    TeraGroundStage* stage = args->stage;
    TeraResource* res = node_resource(ancestor, stage->descriptor);                  // 0x807fb038..0x807fb0bc
    TeraViewParams* view = args->view;
    const float half_uv = height_uv_size * 0.5f;                                     // s8
    if (res->flags & bit(ResourceFlag::kInvalidate)) resource_invalidate(res);       // 0x807fb0cc..0x807fb150

    // ---- the height range (0x807fb154..0x807fb2cc) ----
    const float hu0 = height_u - half_uv;                                            // s14
    const float hv0 = height_v - half_uv;                                            // s15
    const int32_t depth = (int32_t)(level - (uint32_t)(ancestor->bits & bit(NodeBits::kLevelMask)));
    float t_a, t_b;                                                                  // s0, s1
    if (depth <= 0) {
        t_a = (float)res->height_hi / 16384.0f;                                      // scvtf #14
        t_b = (float)res->height_lo / 16384.0f;
    } else {
        const TeraResourceData* d = res->data;
        int32_t k = (int32_t)d->bounds_level_count + ~depth;
        k = k > 1 ? k : 1;                                                           // csinc gt
        const HeightBoundsLevel& L = d->bounds[k];
        const float x = (hu0 + L.offset_x) * (float)L.scale_x;
        const float z = (hv0 + L.offset_z) * (float)L.scale_z;
        float cx;
        if (x < 0.0f) cx = 0.0f;                                                     // b.mi
        else if (x + 1.0f > (float)L.dim_x) cx = (float)L.dim_x + -1.0f;            // b.gt
        else cx = x;
        const int32_t ix = floor_a64(cx);
        float cz;
        if (z < 0.0f) cz = 0.0f;
        else if (z + 1.0f > (float)L.dim_z) cz = (float)L.dim_z + -1.0f;
        else cz = z;
        const int32_t iz = floor_a64(cz);
        const int32_t zmax = (int32_t)L.dim_z - 1;
        int32_t izc = iz < zmax ? iz : zmax;
        izc = iz < 0 ? 0 : izc;
        const uint32_t bias = d->bounds_layer_count == 0 ? d->bounds[0].size : 0u;   // never 0
        const int32_t xmax = (int32_t)L.dim_x - 1;
        int32_t ixc = ix < xmax ? ix : xmax;
        ixc = ix < 0 ? 0 : ixc;
        const uint32_t cell = (uint32_t)izc * L.dim_x + (uint32_t)ixc;
        const uint32_t off = cell * L.texel_stride - bias;
        const uint8_t* p = L.texels + off;
        uint16_t a, b;
        std::memcpy(&a, p, 2);
        std::memcpy(&b, p + 2, 2);
        t_a = (float)a / kBoundsScale;
        t_b = (float)b / kBoundsScale;
    }

    // ---- the box (0x807fb2d0..0x807fb334) ----
    const float lo = view->height_lo, hi_ = view->height_hi;
    const float half = size * 0.5f;
    const float range = hi_ - lo;
    const float ya = std::fma(range, t_a, lo);                                       // 0x807fb2e8
    const float yb = std::fma(range, t_b, lo);                                       // 0x807fb2ec
    const float cx0 = centre[0], cz0 = centre[1];
    const float xa = cx0 - half, xb = half + cx0, za = cz0 - half, zb = half + cz0;
    const float min_x = sel_mi(xa, xb, xa, xb), max_x = sel_mi(xa, xb, xb, xa);
    const float min_y = sel_mi(yb, ya, yb, ya);                                      // sp+0x54
    const float max_y = sel_mi(yb, ya, ya, yb);                                      // sp+0x48
    const float max_z = sel_mi(za, zb, zb, za), min_z = sel_mi(za, zb, za, zb);

    const float* eye = args->eye;
    TeraSelectContext* sc = *args->context_ref;
    bool leaf;
    float d, far;
    float h0, h1, h2, h3;                                                            // s15, s13, s19, s0

    if (view->mode_3d != 1) {
        // ---- 2D: the eye to the box in x / z (0x807fb394..0x807fb460) ----
        const float ex = eye[0], ez = eye[2];
        float qx = ex > max_x ? max_x : ex;
        qx = ex < min_x ? min_x : qx;
        const float dx = ex - qx;
        float qz = ez > max_z ? max_z : ez;
        qz = ez < min_z ? min_z : qz;
        const float dz = ez - qz;
        d = std::sqrt(std::fma(dx, dx, dz * dz));                                    // 0x807fb3d0
        leaf = true;
        if (!(size < sc->leaf_size)) {                                               // b.mi
            bool far_enough = false;
            if (!(level < sc->range_min_level)) far_enough = d > sc->ranges[level].end;
            if (!far_enough && level <= args->context->max_level) leaf = false;
        }
        if (leaf) {
            const float fx = sel_mi(std::fabs(ex - min_x), std::fabs(ex - max_x), max_x, min_x);
            const float ax = ex - fx;
            const float fz = sel_mi(std::fabs(ez - min_z), std::fabs(ez - max_z), max_z, min_z);
            const float az = ez - fz;
            far = std::sqrt(std::fma(ax, ax, az * az));                              // 0x807fb444
        } else {
            far = 0.0f;
        }
        h0 = h1 = h2 = h3 = eye[1];                                                  // 0x807fb44c
    } else {
        // ---- 3D: corner heights (0x807fb338..0x807fbad0) ----
        TeraResource* r3 = node_resource(ancestor, stage->descriptor);
        if (r3->flags & bit(ResourceFlag::kInvalidate)) resource_invalidate(r3);
        TeraResourceData* data = r3->data;
        TeraHeightSampler sampler;
        sampler.bounds = &data->bounds_layer_count;
        sampler.unk_08 = 0;
        sampler.unk_09 = 1;
        sampler.texel_info = tera_texture_format_info(data->bounds[0].format)[0xd];
        const int32_t nd = (int32_t)(level - (uint32_t)(node->bits & bit(NodeBits::kLevelMask)));
        const int32_t coarse = (int32_t)data->bounds_level_count + ~nd;
        uint32_t bound_level = (uint32_t)(coarse < 0 ? 0 : coarse);
        if (nd > 0) {
            const float hu1 = height_u + half_uv, hv1 = height_v + half_uv;          // 0x807fb990
            if (coarse >= 1) {
                float t = (eye[1] - view->height_lo) / (view->height_hi - view->height_lo);
                TeraHeightSamplerBounded b{&sampler, &bound_level, view, &t};
                h0 = tera_height_sample_bounded(&b, hu0, hv0);
                h1 = tera_height_sample_bounded(&b, hu1, hv0);
                h2 = tera_height_sample_bounded(&b, hu0, hv1);
                h3 = tera_height_sample_bounded(&b, hu1, hv1);
            } else {
                h0 = tera_height_sample(view, &sampler, hu0, hv0);
                h1 = tera_height_sample(view, &sampler, hu1, hv0);
                h2 = tera_height_sample(view, &sampler, hu0, hv1);
                h3 = tera_height_sample(view, &sampler, hu1, hv1);
            }
        } else {
            const float thi = (float)r3->height_hi / 16384.0f;
            const float tlo = (float)r3->height_lo / 16384.0f;
            const float vlo = view->height_lo;
            const float vr = view->height_hi - vlo;
            float t = (eye[1] - vlo) / vr;
            const float t1 = t > thi ? thi : t;
            t = t < tlo ? tlo : t1;
            h0 = h1 = h2 = h3 = std::fma(vr, t, vlo);                                // 0x807fb57c
        }
        // the corners: P0 (x0, h0, z0), P1 (x1, h1, z0), P2 (x0, h2, z1), P3 (x1, h3, z1) (0x807fb5a0..0x807fb5cc)
        const float x0 = std::fma(-size, 0.5f, centre[0]);
        const float z0 = std::fma(-size, 0.5f, centre[1]);
        const float x1 = std::fma(size, 0.5f, centre[0]);
        const float z1 = std::fma(size, 0.5f, centre[1]);
        const float ex = eye[0], ey = eye[1], ez = eye[2];
        float qx, qy, qz;                                                            // s16, s17, s18
        if (nd >= 1) {
            // the patch's bilinear surface: up to 10 halvings toward the quadrant nearest the eye
            // (0x807fb5d8..0x807fb7c4)
            V4 A{{x0, h0, z0, 0.0f}}, B{{x1, h1, z0, 0.0f}}, C{{x0, h2, z1, 0.0f}}, D{{x1, h3, z1, 0.0f}};
            const V4 E{{ex, ey, ez, 0.0f}};
            V4 prev = A;                                                             // v16 before the loop
            V4 mid;
            int32_t n = 9;
            bool again;
            do {
                const V4 last = prev;                                                // v26
                const V4 ab = vsub(B, A);                                            // v27
                const V4 cd = vsub(D, C);                                            // v16
                V4 r1 = vfmla(A, 0.25f, ab);                                         // v29
                V4 r2 = vfmla(C, 0.25f, cd);                                         // v28
                V4 r3v = vfmla(A, 0.75f, ab);                                        // v31
                V4 r4 = vfmla(C, 0.75f, cd);                                         // v8
                r2 = vsub(r2, r1);
                r4 = vsub(r4, r3v);
                const V4 q00 = vfmla(r1, 0.25f, r2);                                 // v30
                const V4 q01 = vfmla(r1, 0.75f, r2);                                 // v29
                const V4 q10 = vfmla(r3v, 0.25f, r4);                                // v12
                const V4 q11 = vfmla(r3v, 0.75f, r4);                                // v31
                const float d00 = vdist2(E, q00);                                    // s8
                const float d01 = vdist2(E, q01);                                    // s29
                const float d11 = vdist2(E, q11);                                    // s30
                const float d10 = vdist2(E, q10);                                    // s28
                const float m = fmin_a64(fmin_a64(d00, d10), fmin_a64(d01, d11));    // fminv
                if (m == d00) {                                                      // near A (b.ne on NaN)
                    C = vfmla(A, 0.5f, vsub(C, A));
                    B = vfmla(A, 0.5f, ab);
                    D = vfmla(A, 0.5f, vsub(D, A));
                } else if (m == d10) {                                               // near B
                    A = vfmla(B, 0.5f, vsub(A, B));
                    C = vfmla(B, 0.5f, vsub(C, B));
                    D = vfmla(B, 0.5f, vsub(D, B));
                } else if (m == d01) {                                               // near C
                    A = vfmla(C, 0.5f, vsub(A, C));
                    B = vfmla(C, 0.5f, vsub(B, C));
                    D = vfmla(C, 0.5f, cd);
                } else {                                                             // near D
                    A = vfmla(D, 0.5f, vsub(A, D));
                    B = vfmla(D, 0.5f, vsub(B, D));
                    C = vfmla(D, 0.5f, vsub(C, D));
                }
                // the new quad's centre and its change (0x807fb754..0x807fb78c)
                const V4 e0 = vfmla(A, 0.5f, vsub(B, A));
                const V4 e1 = vfmla(C, 0.5f, vsub(D, C));
                mid = vfmla(e0, 0.5f, vsub(e1, e0));
                const float c0 = std::fabs(mid.l[0] - last.l[0]), c1 = std::fabs(mid.l[1] - last.l[1]);
                const float c2 = std::fabs(mid.l[2] - last.l[2]), c3 = std::fabs(mid.l[3] - last.l[3]);
                const float change = (c0 + c1) + (c2 + c3);
                again = !(change < 1.0f) && n != 0;                                  // fcmp; ccmp pl
                n--;
                prev = mid;
            } while (again);
            qx = mid.l[0];
            qy = mid.l[1];
            qz = mid.l[2];
        } else {
            // the closest point on the triangle of the three corners other than the farthest (0x807fb7c8..)
            const float P[4][3] = {{x0, h0, z0}, {x1, h1, z0}, {x0, h2, z1}, {x1, h3, z1}};
            const float dy0 = ey - h0, dy1 = ey - h1;
            const float dx0 = ex - x0, dx1 = ex - x1, dz0 = ez - z0;
            const float D0 = std::fma(dz0, dz0, std::fma(dx0, dx0, dy0 * dy0));
            const float D1 = std::fma(dz0, dz0, std::fma(dx1, dx1, dy1 * dy1));
            const float dy2 = ey - h2, dz1 = ez - z1;
            float best = D1 > D0 ? D1 : D0;
            uint32_t far_i = D1 > D0 ? 1u : 0u;
            const float dy3 = ey - h3;
            const float D2 = std::fma(dz1, dz1, std::fma(dx0, dx0, dy2 * dy2));
            const float D3 = std::fma(dz1, dz1, std::fma(dx1, dx1, dy3 * dy3));
            if (D2 > best) far_i = 2u;
            best = D2 > best ? D2 : best;
            if (D3 > best) far_i = 3u;
            const float* a = P[(far_i + 1u) & 3u];
            const float* b = P[far_i ^ 2u];
            const float* c = P[((far_i ^ 2u) + 1u) & 3u];
            // Ericson's ClosestPtPointTriangle with the engine's operand order
            const float apy = ey - a[1], apx = ex - a[0], apz = ez - a[2];
            const float aby = b[1] - a[1], abx = b[0] - a[0], abz = b[2] - a[2];
            const float acy = c[1] - a[1], acx = c[0] - a[0], acz = c[2] - a[2];
            const float d1 = std::fma(abz, apz, std::fma(abx, apx, apy * aby));
            const float d2 = std::fma(acz, apz, std::fma(acx, apx, apy * acy));
            if (!(d1 > 0.0f || std::isnan(d1)) && d2 <= 0.0f) {                      // b.hi; b.ls
                qx = a[0];
                qy = a[1];
                qz = a[2];
            } else {
                const float bpy = ey - b[1], bpx = ex - b[0], bpz = ez - b[2];
                const float d3 = std::fma(abz, bpz, std::fma(abx, bpx, aby * bpy));
                const float d4 = std::fma(acz, bpz, std::fma(acx, bpx, bpy * acy));
                if (d3 >= 0.0f && d4 <= d3) {                                        // fccmp ge; b.ls
                    qx = b[0];
                    qy = b[1];
                    qz = b[2];
                } else {
                    const float cpy = ey - c[1], cpx = ex - c[0], cpz = ez - c[2];
                    const float d6 = std::fma(acz, cpz, std::fma(acx, cpx, acy * cpy));
                    const float d5 = std::fma(abz, cpz, std::fma(abx, cpx, aby * cpy));
                    if (d6 >= 0.0f && d5 <= d6) {
                        qx = c[0];
                        qy = c[1];
                        qz = c[2];
                    } else {
                        const float vc = std::fma(d1, d4, -(d2 * d3));               // fnmul; fmadd
                        const bool hi1 = d3 > 0.0f || std::isnan(d3);                // b.hi
                        const bool lt1 = !(d1 >= 0.0f);                              // b.lt
                        const bool hi2 = vc > 0.0f || std::isnan(vc);
                        if (!hi1 && !lt1 && !hi2) {
                            const float v = d1 / (d1 - d3);
                            qx = a[0] + abx * v;
                            qy = a[1] + aby * v;
                            qz = a[2] + abz * v;
                        } else {
                            const float vb = std::fma(d5, d2, -(d6 * d1));
                            const bool hi3 = d6 > 0.0f || std::isnan(d6);
                            const bool lt2 = !(d2 >= 0.0f);
                            const bool hi4 = vb > 0.0f || std::isnan(vb);
                            if (!hi3 && !lt2 && !hi4) {
                                const float w = d2 / (d2 - d6);
                                qx = a[0] + acx * w;
                                qy = a[1] + acy * w;
                                qz = a[2] + acz * w;
                            } else {
                                const float va = std::fma(d3, d6, -(d4 * d5));
                                const float e43 = d4 - d3;
                                const float e56 = d5 - d6;
                                if (!(va > 0.0f || std::isnan(va)) && e43 >= 0.0f && e56 >= 0.0f) {
                                    const float w = e43 / (e43 + e56);                  // 0x807fc010
                                    qx = b[0] + (c[0] - b[0]) * w;
                                    qy = b[1] + (c[1] - b[1]) * w;
                                    qz = b[2] + (c[2] - b[2]) * w;
                                } else {
                                    const float denom = vc + (va + vb);              // 0x807fbb9c
                                    const float v = vb / denom;
                                    const float w = vc / denom;
                                    qx = acx * w + (a[0] + abx * v);
                                    qy = acy * w + (a[1] + aby * v);
                                    qz = acz * w + (a[2] + abz * v);
                                }
                            }
                        }
                    }
                }
            }
        }
        // the distance and the leaf rule (0x807fbbe8..0x807fbc48)
        const float fy = ey - qy, fx = ex - qx, fz = ez - qz;
        d = std::sqrt(std::fma(fz, fz, std::fma(fx, fx, fy * fy)));
        leaf = true;
        if (!(size < sc->leaf_size)) {
            bool far_enough = false;
            if (!(level < sc->range_min_level)) far_enough = d > sc->ranges[level].end;
            if (!far_enough && level <= args->context->max_level) leaf = false;
        }
        if (leaf) {
            // the farthest corner (0x807fbc4c..0x807fbcec; le is taken on NaN)
            const float ax0 = ex - x0, ay0 = ey - h0, ax1 = ex - x1, ay1 = ey - h1, az0 = ez - z0, az1 = ez - z1;
            const float F0 = std::fma(az0, az0, std::fma(ax0, ax0, ay0 * ay0));
            const float F1 = std::fma(az0, az0, std::fma(ax1, ax1, ay1 * ay1));
            const float ay2 = ey - h2, ay3 = ey - h3;
            const bool le01 = !(F0 > F1);
            const float m01 = le01 ? F1 : F0;
            uint32_t fi = le01 ? 1u : 0u;
            const float F2 = std::fma(az1, az1, std::fma(ax0, ax0, ay2 * ay2));
            const float F3 = std::fma(az1, az1, std::fma(ax1, ax1, ay3 * ay3));
            const bool le2 = !(m01 > F2);
            const float m2 = le2 ? F2 : m01;
            if (le2) fi = 2u;
            if (!(m2 > F3)) fi = 3u;
            const float sel = fi > 1u ? (fi == 2u ? F2 : F3) : (fi == 0u ? F0 : F1);
            far = std::sqrt(sel);
        } else {
            far = 0.0f;
        }
    }

    // ---- the cull and the record (0x807fbcf0..0x807fbf70) ----
    if (!(d <= args->context->cull_distance)) return true;                         // b.le
    TeraRecordSink* sink = args->sink;
    const int32_t idx = sink->counter;
    if (!((int32_t)sink->pool->capacity > idx)) {
        if (!(sink->overflow & 1u)) sink->overflow = 1;
        return true;
    }
    const float half_scale = uv_scale * 0.5f;
    uint8_t flags_new = 0;
    if (level != 0)   // the context itself (+0x28), not through context_ref as the leaf rule reads it
        flags_new = args->context->ranges[level - 1].end < d ? bit(RecordFlag::kHalf) : 0;     // cset mi
    sink->counter = idx + 1;
    const float u_lo = u0 - half_scale;
    TeraRecordPool* pool = sink->pool;
    TeraRecord* rec = pool->records + idx;
    TeraRecord* checked = (uint32_t)idx < pool->capacity ? rec : nullptr;
    rec->index = (uint16_t)idx;
    rec->level = (uint8_t)level;
    flags_new |= leaf ? bit(RecordFlag::kLeaf) : 0;
    rec->parent_index = (uint16_t)parent_index;
    uint8_t fl = (uint8_t)((checked->flags & 0xf3u) | flags_new);
    checked->flags = fl;
    if (leaf && args->lists->classify == 1) {
        classify(checked, fl, view, d, far);
    } else {
        checked->flags = (uint8_t)((fl & 0xfcu) | 2u);
    }
    checked->node = nullptr;
    rec->unk_28 = 0;
    const float v_lo = v0 - half_scale;
    rec->size = size;
    rec->height_min = min_y;
    std::memcpy(rec->centre, centre, 8);
    rec->height_max = max_y;
    rec->u_half = half_from_float(u_lo);
    rec->v_half = half_from_float(v_lo);
    rec->uv_scale = uv_scale;
    checked->node = node;
    rec->distance = d;
    rec->far_distance = far;
    rec->corner_heights[0] = h0;
    rec->corner_heights[1] = h1;
    rec->corner_heights[2] = h2;
    rec->corner_heights[3] = h3;
    rec->neighbours[0] = rec->neighbours[1] = rec->neighbours[2] = rec->neighbours[3] = nullptr;
    checked->unk_78 = 0;

    // ---- the bucket (0x807fbf20..0x807fbf70, 0x807fc0dc..0x807fc118) ----
    TeraBucketStore* store = sink->buckets;
    uint32_t bi = (1u & ~((uint32_t)rec->flags >> 2)) | (uint32_t)rec->level << 1;
    bi = bi < store->bucket_count ? bi : 0u;
    TeraBucket* bucket = store->buckets + bi;
    int32_t n = bucket->page_count;
    if (n == 0 || n == 0x80) {
        if (n == 0x80) bucket->page_count = 0;
        const int32_t pi = store->pages_used;
        TeraBucketStore* pages = store->pool;
        store->pages_used = pi + 1;
        TeraRecord** page = (uint32_t)pi < pages->page_capacity ? pages->pages + (int64_t)pi * 128 : nullptr;
        const int32_t slot = bucket->page_index + 1;
        bucket->page_index = slot;
        bucket->pages[slot] = page;
        n = bucket->page_count;
    }
    TeraRecord** page = bucket->pages[bucket->page_index];
    bucket->page_count = n + 1;
    page[n] = rec;
    return leaf;
}

// ============================================================================================================
// tera_ground_select 0x807f75e0..0x807fad78
// ============================================================================================================

namespace {

/// The free list takes the list's items back; the list is emptied (0x807f7a28..0x807f7a60)
void list_recycle(TeraWorkList* l) {
    TeraWorkItem* head = l->free_head;
    for (int32_t i = 0; i < l->count; i++) {
        TeraWorkItem* it = l->items[i];
        it->node = (TeraNode*)head;
        l->free_head = it;
        head = it;
    }
    l->count = 0;
}

/// The free list's head taken (the engine then stores through it even when null; U: never empty in practice). The
/// callers test count < capacity before the take and again before filing (list_file)
TeraWorkItem* list_take(TeraWorkList* l) {
    TeraWorkItem* it = l->free_head;
    if (it != nullptr) l->free_head = (TeraWorkItem*)it->node;
    return it;
}
void list_file(TeraWorkList* l, TeraWorkItem* it) {
    if (l->count < l->capacity) l->items[l->count++] = it;
}

}  // namespace

/// The stage's selection for one view. It resolves the stage's descriptors, derives the level bias from the tile
/// texel count against the view's resolution, checks that the root and its extra resources are resident, then
/// walks the quadtree breadth first through tera_ground_node_test and flattens the record buckets into the stage's
/// record list. The neighbour links, corner stitching, texture phase, seams and LOD rows follow (not ported).
uint8_t tera_ground_select(TeraGroundStage* stage, TeraScene* scene, TeraViewContext* ctx, uint32_t stage_index,
                           uint32_t frame_parity) {
    const uint8_t stage_flags = stage->flags;
    if (!(stage_flags & bit(StageFlag::kActive))) return (stage_flags >> 1) & 1u;   // 0x807fad74

    // ---- the descriptors (0x807f761c..0x807f76d4) ----
    TeraDescriptor* found = nullptr;
    for (int32_t i = 0; i < scene->descriptor_count && found == nullptr; i++)
        if (scene->descriptors[i]->id == stage->descriptor_id) found = scene->descriptors[i];
    stage->descriptor = found != nullptr ? found : tera_default_descriptor();
    stage->extra_descriptor_count = 0;
    for (int32_t e = 0; e < stage->extra_count; e++) {
        TeraDescriptor* x = nullptr;
        for (int32_t i = 0; i < scene->descriptor_count && x == nullptr; i++)
            if (scene->descriptors[i]->id == stage->extra_ids[e]) x = scene->descriptors[i];
        if (x == nullptr) x = tera_default_descriptor();
        stage->extra_descriptors[stage->extra_descriptor_count++] = x;
    }

    // ---- the level bias: round(log2(texels / resolution)) (0x807f76d4..0x807f7724, 0x807f9c40..) ----
    const uint32_t texels = stage->descriptor->texels;
    const uint32_t q = ctx->resolution == 0 ? 0u : texels / ctx->resolution;          // udiv (0 on /0)
    const float lg = math_logf((float)q) * kLog2e;                                     // bl math_logf 0x807f76e4
    const int32_t bias = round_half_away(lg);

    // ---- the ranges and the root gate (0x807f7728..0x807f794c) ----
    TeraLodRanges* ranges = tera_ground_lod_ranges(stage);
    TeraViewParams* view = ctx->view;
    const uint32_t record_base = ctx->record_base;
    TeraNode* root = scene->root;
    bool walk = root != nullptr;
    if (walk) {
        TeraResource* r = node_resource(root, stage->descriptor);
        walk = r != nullptr && resource_ready(r) && node_resident(stage, root) && node_resident_second(stage, root);
    }
    if (walk) {
        const TeraResidency* rr = stage->residency;
        for (int32_t i = 0; walk && i < rr->list_a_count; i++) {
            const TeraDescriptor* d = rr->list_a[i];
            if (!((root->resource_mask >> (d->slot & 31u)) & 1u)) continue;
            const TeraResource* r = node_resource(root, d);
            walk = r != nullptr && resource_ready(r);
        }
        for (int32_t i = 0; walk && i < rr->list_b_count; i++) {
            const TeraDescriptor* d = rr->list_b[i];
            if (!((root->resource_mask >> (d->slot & 31u)) & 1u)) continue;
            const TeraResource* r = node_resource(root, d);
            walk = r != nullptr && resource_ready(r);
        }
    }

    if (walk) {
        const int32_t bias_pos = bias & ~(bias >> 31);                                // bic w14, w21, w21, asr #31
        const bool heap = (stage->flags & bit(StageFlag::kHeapWork)) != 0;
        const TeraWorkParts work = heap ? tera_ground_work_create(stage)
                                        : TeraWorkParts{stage->work->buckets,
                                                        {&stage->work->lists[0], &stage->work->lists[1]}};
        TeraBucketStore* buckets = work.buckets;

        // ---- the walk's state (0x807f796c..0x807f7a24) ----
        TeraSelectContext sc;
        const int8_t lmin = view->min_level_cap, lmax = view->max_level_cap;
        sc.min_level = (uint8_t)((int32_t)scene->max_level < lmin ? scene->max_level : lmin);
        sc.max_level = (uint8_t)(((int32_t)scene->max_level < lmax ? scene->max_level : lmax) + bias_pos);
        sc.range_min_level = 0;
        sc.unk_03 = 0;
        sc.leaf_size = ranges->leaf_size;
        sc.ranges = ranges->levels;
        sc.cull_distance = view->cull_distance;
        TeraSelectContext* sc_ref = &sc;
        TeraRecordSink sink{&stage->pool, &stage->record_count, buckets, (int32_t)record_base, 0};
        TeraWalkLists wl{{work.lists[0], work.lists[1]}, work.lists[0],
                         (uint8_t)((scene->flags & bit(SceneFlag::kClassify)) ? 1 : 0)};
        uint8_t unk_byte = 0;
        TeraScene* scene_ref = scene;
        TeraNodeTestArgs a{&unk_byte, stage, view, ctx->eye, &sc_ref, &sc, &sink, &scene_ref, &wl};

        // ---- the root item (0x807f7a28..0x807f7aec) ----
        list_recycle(work.lists[0]);
        {
            TeraWorkList* l = wl.current;
            if (l->count < l->capacity) {
                const float s = scene->world_scale;
                const float cx = s * scene->root_x + scene->offset_x;
                const float cz = s * scene->root_z + scene->offset_z;
                const float sz = s * scene->root_size;
                TeraWorkItem* it = l->free_head;
                if (it != nullptr) l->free_head = (TeraWorkItem*)it->node;
                it->node = root;
                it->ancestor = nullptr;
                it->parent_index = 0;
                it->centre[0] = cx;
                it->centre[1] = cz;
                it->size = sz;
                it->uv[2] = 1.0f;
                it->height_uv[2] = 1.0f;
                it->level = root->bits & bit(NodeBits::kLevelMask);
                it->uv[0] = it->uv[1] = 0.5f;
                it->height_uv[0] = it->height_uv[1] = 0.5f;
                list_file(l, it);
            }
        }

        // ---- the breadth-first walk (0x807f7af0..0x807f85b8) ----
        uint32_t side = 0;
        while (wl.current->count != 0) {
            TeraWorkList* in = wl.current;
            side ^= 1u;
            TeraWorkList* out = wl.lists[side];
            wl.current = out;
            list_recycle(out);
            const int32_t n_in = in->count;
            for (int32_t k = 0; k < n_in; k++) {
                TeraWorkItem* item = in->items[k];
                TeraNode* node = item->node;
                const float size = item->size;
                const uint32_t level = item->level;
                const uint8_t nb = node->bits;
                if (level != (uint32_t)(nb & bit(NodeBits::kLevelMask))) {
                    // a virtual item: tested with its own uv, then split in four (0x807f7ba8..0x807f7e34)
                    const float us = item->uv[2];
                    const float hs = item->height_uv[2];
                    TeraNode* anc = item->ancestor;
                    const int32_t this_index = sink.counter;
                    if (tera_ground_node_test(size, item->uv[0], item->uv[1], us, item->height_uv[0],
                                              item->height_uv[1], hs, &a, node, item->centre, anc,
                                              item->parent_index, level))
                        continue;
                    const float h = size * 0.5f, hu = us * 0.5f, hh = hs * 0.5f;
                    const float nh = h * -0.5f, nu = hu * -0.5f, nhh = hh * -0.5f;
                    const float ph = h * 0.5f, pu = hu * 0.5f, phh = hh * 0.5f;
                    const float ox[4] = {nh, ph, nh, ph}, oz[4] = {nh, nh, ph, ph};
                    const float ou[4] = {nu, pu, nu, pu}, ov[4] = {nu, nu, pu, pu};
                    const float oh[4] = {nhh, phh, nhh, phh}, ohv[4] = {nhh, nhh, phh, phh};
                    for (int c = 0; c < 4; c++) {
                        if (!(out->count < out->capacity)) continue;
                        TeraWorkItem* it = list_take(out);
                        it->node = node;
                        it->ancestor = anc;
                        it->parent_index = (uint32_t)this_index;
                        it->level = level + 1u;
                        it->height_uv[2] = hh;
                        it->centre[0] = ox[c] + item->centre[0];
                        it->centre[1] = oz[c] + item->centre[1];
                        it->size = h;
                        it->uv[0] = ou[c] + item->uv[0];
                        it->uv[1] = ov[c] + item->uv[1];
                        it->uv[2] = hu;
                        it->height_uv[0] = oh[c] + item->height_uv[0];
                        it->height_uv[1] = ohv[c] + item->height_uv[1];
                        list_file(out, it);
                    }
                    continue;
                }
                if (!(nb & bit(NodeBits::kHasData))) continue;                         // tbnz #31

                // a real node: its uv in the first usable ancestor (0x807f7e38..0x807f7f48)
                const uint32_t this_parent = item->parent_index;
                const int32_t this_index = sink.counter;
                float u = 0.5f, v = 0.5f, s = 1.0f;
                TeraNode* anc = node;
                while (anc != nullptr && !node_usable(stage, anc)) {
                    TeraNode* p = anc->parent;
                    const uint32_t ci = p == nullptr ? 0u : (anc->bits >> 4) & 7u;
                    s = s * 0.5f;
                    u = std::fma(kChildUv[ci][0], 0.5f, u * 0.5f);                    // 0x807f7ea4
                    v = std::fma(kChildUv[ci][1], 0.5f, v * 0.5f);                    // 0x807f7eac
                    anc = p;
                }
                if (tera_ground_node_test(size, 0.5f, 0.5f, 1.0f, u, v, s, &a, node, item->centre, anc,
                                          this_parent, level))
                    continue;
                const float half = size * 0.5f;                                       // sp+0x80
                uint32_t mask = 0;
                if ((uint32_t)(node->bits & bit(NodeBits::kLevelMask)) < sc.min_level) {
                    // the resident real children (0x807f7f9c..0x807f8188)
                    for (int c = 0; c < 4; c++) {
                        TeraNode* child = node->children[c];
                        if (child == nullptr) continue;
                        const int32_t asc = view->child_ascend;
                        const int32_t cl = child->bits & bit(NodeBits::kLevelMask);
                        int32_t up = asc < cl ? asc : cl;
                        TeraNode* t = child;
                        while (up != 0) {
                            t = t->parent;
                            up--;
                        }
                        if (!node_usable(stage, t)) continue;
                        TeraWorkList* l = wl.current;
                        if (l->count < l->capacity) {
                            const float cx = item->centre[0], cz = item->centre[1];
                            TeraWorkItem* it = l->free_head;
                            if (it != nullptr) l->free_head = (TeraWorkItem*)it->node;
                            it->node = child;
                            it->ancestor = nullptr;
                            it->parent_index = (uint32_t)this_index;
                            it->size = half;
                            it->uv[0] = it->uv[1] = 0.5f;
                            it->uv[2] = 1.0f;
                            it->height_uv[0] = it->height_uv[1] = 0.5f;
                            it->height_uv[2] = 1.0f;
                            it->level = child->bits & bit(NodeBits::kLevelMask);
                            it->centre[0] = half * kChildOffset[c][0] + cx;
                            it->centre[1] = half * kChildOffset[c][1] + cz;
                            list_file(l, it);
                        }
                        mask |= 1u << c;
                    }
                    if (mask == 0xfu) continue;
                }

                // the quarters without a real child: their uv in the first usable ancestor (0x807f8190..0x807f8288)
                float qu = 0.5f, qv = 0.5f, qs = 0.5f;
                TeraNode* qa = node;
                while (qa != nullptr && !node_usable(stage, qa)) {
                    TeraNode* p = qa->parent;
                    const uint32_t ci = p == nullptr ? 0u : (qa->bits >> 4) & 7u;
                    qs = qs * 0.5f;
                    qu = std::fma(kChildUv[ci][0], 0.5f, qu * 0.5f);                  // 0x807f81e4
                    qv = std::fma(kChildUv[ci][1], 0.5f, qv * 0.5f);                  // 0x807f81ec
                    qa = p;
                }
                const float hs2 = qs * 0.5f;                                          // sp+0x68
                const float hh2 = half * 0.5f;                                        // sp+0x6c
                const float n_hh = hh2 * -0.5f, n_hs = hs2 * -0.5f;                   // sp+0x58, sp+0x54
                const float p_hh = hh2 * 0.5f, p_hs = hs2 * 0.5f;                     // sp+0x60, sp+0x5c
                for (int c = 0; c < 4; c++) {
                    if ((mask >> c) & 1u) continue;
                    const float qcx = half * kChildOffset[c][0] + item->centre[0];    // s10
                    const float qcz = half * kChildOffset[c][1] + item->centre[1];
                    const float qhv = qv + qs * kChildOffset[c][1];                   // s14
                    const float qhu = qu + qs * kChildOffset[c][0];                   // s12
                    const float tu = kQuarterUv[c][0], tv = kQuarterUv[c][1];          // s13, s11
                    const int32_t q_index = sink.counter;
                    const float qc[2] = {qcx, qcz};
                    if (tera_ground_node_test(half, tu, tv, 0.5f, qhu, qhv, qs, &a, node, qc, qa,
                                              (uint32_t)this_index, level + 1u))
                        continue;
                    TeraWorkList* l = wl.current;
                    if (!(l->count < l->capacity)) continue;
                    // the quarter's four sub-items at level + 2 (0x807f8398..0x807f859c)
                    const float sx[4] = {n_hh + qcx, p_hh + qcx, n_hh + qcx, p_hh + qcx};
                    const float sz[4] = {n_hh + qcz, n_hh + qcz, p_hh + qcz, p_hh + qcz};
                    const float su[4] = {tu + -0.125f, tu + 0.125f, tu + -0.125f, tu + 0.125f};
                    const float sv[4] = {tv + -0.125f, tv + -0.125f, tv + 0.125f, tv + 0.125f};
                    const float shu[4] = {n_hs + qhu, p_hs + qhu, n_hs + qhu, p_hs + qhu};
                    const float shv[4] = {n_hs + qhv, n_hs + qhv, p_hs + qhv, p_hs + qhv};
                    for (int e = 0; e < 4; e++) {
                        if (!(l->count < l->capacity)) continue;
                        TeraWorkItem* it = list_take(l);
                        it->centre[0] = sx[e];
                        it->centre[1] = sz[e];
                        it->node = node;
                        it->ancestor = qa;
                        it->parent_index = (uint32_t)q_index;
                        it->level = level + 2u;
                        it->uv[2] = 0.25f;
                        it->uv[1] = sv[e];
                        it->height_uv[0] = shu[e];
                        it->height_uv[1] = shv[e];
                        it->size = hh2;
                        it->uv[0] = su[e];
                        it->height_uv[2] = hs2;
                        list_file(l, it);
                    }
                }
            }
        }

        // ---- the records out (0x807f85bc..0x807f8984) ----
        if (sink.overflow == 1) {
            for (int32_t i = 0; i < (int32_t)stage->pool.capacity; i++)
                stage->pool.records[i].flags &= (uint8_t)~bit(RecordFlag::kLeaf);
            stage->record_count = 0;
        } else {
            // deepest bucket first; full pages, then the current page; each bucket reset (0x807f88e8..0x807f897c)
            for (int64_t b = (int64_t)buckets->bucket_count - 1; b >= 0; b--) {
                TeraBucket* bk = buckets->buckets + b;
                if (bk->page_count == 0) continue;
                for (int32_t p = 0; p < bk->page_index; p++) {
                    if (!(stage->record_count < stage->record_capacity)) continue;
                    for (int32_t e = 0; e < 128; e++)
                        if (stage->record_count < stage->record_capacity)
                            stage->records[stage->record_count++] = bk->pages[p][e];
                }
                if (bk->page_count >= 1 && stage->record_count < stage->record_capacity) {
                    for (int32_t e = 0; e < bk->page_count; e++)
                        if (stage->record_count < stage->record_capacity)
                            stage->records[stage->record_count++] = bk->pages[bk->page_index][e];
                }
                bk->pages[0] = nullptr;
                bk->page_index = -1;
                bk->page_count = 0;
            }
            buckets->pages_used = 0;
        }
        if (heap) tera_ground_work_destroy(stage, work);
    }

    // ---- after the walk (0x807f8ac8..0x807fa4c8; I: an unwalked frame keeps the previous records) ----
    if (stage->record_count != 0) {
        TeraNeighbourGrid* grid = tera_ground_link_neighbours_grid(stage, ctx);       // 0x807f8ad0..0x807f9944
        if (view->mode_3d & 1u) tera_ground_stitch_heights(stage);                    // 0x807f9c78..0x807f9f9c
        // the half records drawn one level coarser (0x807f9950..0x807f9b14)
        for (int32_t i = 0; i < stage->record_count; i++) {
            TeraRecord* r = stage->records[i];
            if (r->flags & bit(RecordFlag::kHalf)) r->level = (uint8_t)(r->level - 1);
        }
        tera_ground_leaf_textures_grid(stage, grid);                                  // 0x807f9a54..0x807fa4c8
    }
    tera_ground_seams_and_rows(stage, scene, ctx, stage_index, frame_parity);         // 0x807fa4cc..0x807fad70
    return (stage_flags >> 1) & 1u;
}

}  // namespace hr::port::terrain

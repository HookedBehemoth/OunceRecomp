// Verified against 0x8043d720..0x8043e080, 0x8043e080..0x8043e600, 0x834bcd60..0x834bcefc and 0x834bcf00..0x834bd0d4
// by line on 2026-11-27: 3 deviations fixed (see view_mask.h); the camera planes on math/a64_arith.h (bitwise)
// Sections (see view_mask.h for the unit):
//   tera_view_mask_camera_planes   f_8043e080 (0x8043e080..0x8043e600)
//   cull_occluder_rect_test        f_834bcd60 (0x834bcd60..0x834bcefc)
//   cull_occluder_box_test         f_834bcf00 (0x834bcf00..0x834bd0d4)
//   tera_view_mask_build           0x8043d720..0x8043e080 (the occluder's inline perspective test 0x8043dd3c..0x8043e020)
// NaN: the plane tests' b.le / b.gt continue on an unordered compare (C++ > is false), the box test's fccmp ls chain
// fails on one, the pyramid's b.pl (f4 >= near) is taken on one; fcsel gt / mi pick the second operand on one.
#include "port/terrain/view_mask.h"

#include <cfloat>
#include <cmath>
#include <cstring>

#include "port/a64.h"
#include "port/math/a64_arith.h"
#include "port/math/a64_fused.h"
#include "port/render/cull_cpu_shapes.h"

namespace hr::port::terrain {
namespace {

// The camera planes' stored distances (the only floats the unit writes) on the A64 operations, NaN results A64's
using a64::fadd;
using a64::fmadd;
using a64::fmsub;
using a64::fmul;
using a64::fneg;
using a64::fsub;

/// d = dot(p, n) in the engine's order: fma(pz, nz, fma(px, nx, py * ny)) (f_8043e080)
float camera_plane_distance(const TeraMaskPlane& pl, const float p[3]) {
    return fmadd(p[2], pl.normal[2], fmadd(p[0], pl.normal[0], fmul(p[1], pl.normal[1])));
}

/// Copy the camera's plane `from` into Q's next slot with the distance through p
void put_plane(TeraMaskVolume& q, const TeraMaskCamera& c, int from, const float p[3]) {
    TeraMaskPlane& pl = q.planes[q.plane_count];
    std::memcpy(&pl, &c.planes[from], sizeof pl);
    pl.distance = camera_plane_distance(pl, p);
    q.plane_count++;
}

/// The record box's dot with a plane: per axis the near corner (n > 0: the minimum; fcsel gt, unordered: the maximum),
/// fma(pz, nz, fma(py, ny, px * nx)) (0x8043dc1c..0x8043dc3c, 0x8043dcd0..0x8043dcf0)
float box_plane_dot(const TeraMaskPlane& pl, const float lo[3], const float hi[3]) {
    const float px = pl.normal[0] > 0.0f ? lo[0] : hi[0];
    const float py = pl.normal[1] > 0.0f ? lo[1] : hi[1];
    const float pz = pl.normal[2] > 0.0f ? lo[2] : hi[2];
    return std::fma(pz, pl.normal[2], std::fma(py, pl.normal[1], px * pl.normal[0]));
}

const TeraCascade& cascade_at(const TeraCascadeView& v, uint32_t c) {
    return v.cascades[v.cascade_count > c ? c : 0];                                    // csel hi (c < 0x100 here)
}

/// The occluder's inline test of the view-space box (centre (vx, vy, depth), half extents h, hy, h; radius r on the
/// depth row) for the perspective projection (0x8043dde8..0x8043e020). 0: proven visible.
uint32_t inline_box_test(const TeraMaskOccluder& mo, float vx, float vy, float depth, float r, float h, float hy,
                         float near) {
    const hr::port::cull::Occluder& o = *mo.grid;
    const float (*m)[4] = mo.to_view;
    const float t = (-depth) - r;
    const float nearest = o.depth_floor > t ? o.depth_floor : t;                                     // fcmp, b.gt
    const float rx = (std::fabs(m[0][1] * hy) + std::fabs(m[0][0] * h)) + std::fabs(m[0][2] * h);
    const float ry = (std::fabs(m[1][1] * hy) + std::fabs(m[1][0] * h)) + std::fabs(m[1][2] * h);
    const float rec[2] = {hr::port::frecpe_f32(r - depth), hr::port::frecpe_f32(nearest)};
    auto minp = [&](float v) { return hr::port::fmin_a64(rec[0] * v, rec[1] * v); };   // fmul .2s, fminp
    auto maxp = [&](float v) { return hr::port::fmax_a64(rec[0] * v, rec[1] * v); };
    const float xmin = minp(vx - rx);
    const float ymin = minp(vy - ry);
    const float ymax = maxp(vy + ry);
    const float xmax = maxp(vx + rx);
    const int32_t X0 = hr::port::fcvtzs_w(std::fma(xmin, o.projection_scale[0], o.projection_offset[0]));       // fmla .2s, fcvtzs .2s
    const int32_t Y0 = hr::port::fcvtzs_w(std::fma(ymin, o.projection_scale[1], o.projection_offset[1]));
    const int32_t X1 = hr::port::fcvtzs_w(std::fma(xmax, o.projection_scale[0], o.projection_offset[0]));
    const int32_t Y1 = hr::port::fcvtzs_w(std::fma(ymax, o.projection_scale[1], o.projection_offset[1]));
    const int32_t W = o.grid_nx_minus_1, H = o.grid_ny_minus_1;
    const int32_t x0 = X0 < 0 ? 0 : X0;                                                // bic asr #31
    const int32_t hy1 = (int32_t)((uint32_t)H - (uint32_t)Y1);
    const int32_t row0 = hy1 < 0 ? 0 : hy1;
    const int32_t x1 = X1 < W ? X1 : W;                                                // csel lt
    const int32_t hy0 = (int32_t)((uint32_t)H - (uint32_t)Y0);
    const int32_t row1 = hy0 < H ? hy0 : H;
    uint32_t result = 1u & ~(o.flags >> 1);                                             // bic w0, #1, flags lsr #1
    int32_t L = (int8_t)o.top_level;
    if (L >= 0) {
        for (;;) {                                                                     // 0x8043def4
            const int32_t s = L + 1;
            int32_t r0 = (int32_t)((uint32_t)row0 >> s);                               // lsr
            const int32_t r1 = row1 >> s;                                              // asr
            if (r0 > r1) return result;
            const int32_t c0 = (int32_t)((uint32_t)x0 >> s);
            const int32_t c1 = x1 >> s;
            const uint32_t li = (uint32_t)L < o.level_count ? (uint32_t)L : 0u;               // csel lo
            if (c0 > c1) return result;
            const hr::port::cull::OccluderLevel& lv = o.levels[li];
            const int32_t stride = lv.row_stride;
            int32_t start = r0 * stride + c0 + lv.first_cell;                                 // madd, add
            const int32_t cols = c1 - c0 + 1;
            bool next_level = false;
            for (;;) {
                int32_t idx = start;
                for (int32_t k = cols; k != 0; k--, idx++) {
                    const uint32_t ci = (uint32_t)idx < o.pyramid_cell_count ? (uint32_t)idx : 0u;
                    const hr::port::cull::OccluderPyramidCell& cell = o.pyramid_cells[(int32_t)ci];
                    if (cell.far_depth > near) return 0;                                     // b.gt: visible
                    if ((cell.undecided & 3) != 0 || !(cell.near_depth < near)) {                   // b.ne, b.pl
                        next_level = true;
                        break;
                    }
                }
                if (next_level) break;
                start += stride;
                const bool last = r0 == r1;
                r0++;
                if (last) return result;
            }
            const bool more = L > 0;                                                   // cmp #0, sub, b.gt
            L--;
            if (!more) break;
        }
    }
    uint32_t bits = 0;                                                                 // 0x8043dfac
    if (row0 <= row1 && x0 <= x1) {
        const int64_t stride = o.depth_row_stride;
        const hr::port::cull::OccluderDepthCell* rowp = o.depth_cells + stride * (int64_t)(uint32_t)row0 + (uint32_t)x0;
        for (int32_t row = row0;; ) {
            const hr::port::cull::OccluderDepthCell* p = rowp;
            for (int32_t k = x1 - x0 + 1; k != 0; k--, p++) {
                if (p->far_depth > near) return 0;
                bits |= p->bits;
            }
            row++;
            rowp += stride;
            if (row1 + 1 == row) break;
        }
        bits = (bits & 3u) << 1;                                                       // ubfiz #1, #2
    }
    return result | bits;
}

}  // namespace

// ---- tera_view_mask_camera_planes (f_8043e080) ----

void tera_view_mask_camera_planes(TeraMaskVolume& q, const TeraMaskCamera& c, float far) {
    q.use_planes = 1;
    q.use_box = far < 0.0f;                                                            // cset mi
    std::memcpy(q.box_min, c.box_min, sizeof q.box_min);                               // +0x250..+0x267
    std::memcpy(q.box_max, c.box_max, sizeof q.box_max);
    q.plane_count = 0;
    const float (*a)[4] = c.to_world;
    if (c.flags & (uint8_t)TeraMaskCameraFlag::kPerspective) {                         // 0x8043e0b8
        const float zero = 0.0f;
        const float sx = fmadd(a[0][0], zero, fmul(a[0][1], zero));
        const float sy = fmadd(a[1][0], zero, fmul(a[1][1], zero));
        const float sz = fmadd(a[2][0], zero, fmul(a[2][1], zero));
        const float p0[3] = {fadd(a[0][3], fmadd(a[0][2], zero, sx)), fadd(a[1][3], fmadd(a[1][2], zero, sy)),
                             fadd(a[2][3], fmadd(a[2][2], zero, sz))};
        const float n = c.near_distance;
        const float pn[3] = {fadd(a[0][3], fmsub(a[0][2], n, sx)), fadd(a[1][3], fmsub(a[1][2], n, sy)),
                             fadd(a[2][3], fmsub(a[2][2], n, sz))};
        put_plane(q, c, 0, p0);
        put_plane(q, c, 1, p0);
        put_plane(q, c, 2, pn);
        if (far != 0.0f) {                                                             // b.eq: 5 planes
            const float f = far > 0.0f ? far : c.far_distance;                         // fcsel gt
            const float pf[3] = {fadd(a[0][3], fmsub(a[0][2], f, sx)), fadd(a[1][3], fmsub(a[1][2], f, sy)),
                                 fadd(a[2][3], fmsub(a[2][2], f, sz))};
            put_plane(q, c, 3, pf);
        }
        put_plane(q, c, 4, p0);
        put_plane(q, c, 5, p0);
        return;
    }
    const float (*t)[4] = c.frustum_terms;                                             // 0x8043e30c
    const float s1 = fadd(fsub(fsub(t[0][1], t[0][0]), t[0][2]), t[0][3]);
    const float s2 = fadd(fadd(t[0][2], fsub(t[0][0], t[0][1])), t[0][3]);
    const float s4 = fadd(fsub(fsub(t[1][1], t[1][0]), t[1][2]), t[1][3]);
    const float s7 = fadd(fadd(t[1][2], fsub(t[1][0], t[1][1])), t[1][3]);
    const float s6 = fadd(fsub(fsub(t[2][1], t[2][0]), t[2][2]), t[2][3]);
    const float s16 = far > 0.0f ? fneg(far) : fadd(fadd(t[2][2], fsub(t[2][0], t[2][1])), t[2][3]);   // b.gt: fneg
    float p[3], p2[3];
    for (int k = 0; k < 3; k++) {
        p[k] = fadd(a[k][3], fmadd(a[k][2], s6, fmadd(a[k][0], s1, fmul(s4, a[k][1]))));
        p2[k] = fadd(a[k][3], fmadd(a[k][2], s16, fmadd(a[k][0], s2, fmul(s7, a[k][1]))));
    }
    put_plane(q, c, 0, p);
    put_plane(q, c, 1, p2);
    put_plane(q, c, 2, p);
    if (far != 0.0f) {                                                                 // b.eq 0x8043e49c
        put_plane(q, c, 3, p2);
        put_plane(q, c, 4, p);
        put_plane(q, c, 5, p2);
    } else {
        put_plane(q, c, 4, p);
        put_plane(q, c, 5, p2);
    }
}

// ---- cull_occluder_rect_test (f_834bcd60) ----

uint32_t cull_occluder_rect_test(const hr::port::cull::Occluder& o, const hr::port::cull::OccluderRect& rect, float near) {
    const uint32_t result = 1u & ~(o.flags >> 1);
    int32_t L = (int8_t)o.top_level;
    if (L >= 0) {
        for (;;) {                                                                     // 0x834bcda0
            const int32_t s = L + 1;
            int32_t r0 = rect.y0 >> s;                                                 // asr (both)
            const int32_t r1 = rect.y1 >> s;
            if (r0 > r1) return result;
            const uint32_t li = (uint32_t)L < o.level_count ? (uint32_t)L : 0u;
            const int32_t c0 = rect.x0 >> s;
            const int32_t c1 = rect.x1 >> s;
            if (c0 > c1) return result;
            const hr::port::cull::OccluderLevel& lv = o.levels[li];
            const int32_t stride = lv.row_stride;
            int32_t start = r0 * stride + c0 + lv.first_cell;
            const int32_t cols = c1 - c0 + 1;
            bool next_level = false;
            for (;;) {
                int32_t idx = start;
                for (int32_t k = cols; k != 0; k--, idx++) {
                    const uint32_t ci = (uint32_t)idx < o.pyramid_cell_count ? (uint32_t)idx : 0u;
                    const hr::port::cull::OccluderPyramidCell& cell = o.pyramid_cells[(int32_t)ci];
                    if (near < cell.far_depth) return 0;                                     // b.mi: visible
                    if ((cell.undecided & 3) != 0 || !(cell.near_depth < near)) {                   // b.ne, b.pl
                        next_level = true;
                        break;
                    }
                }
                if (next_level) break;
                start += stride;
                const bool last = r0 == r1;
                r0++;
                if (last) return result;
            }
            const bool more = L > 0;
            L--;
            if (!more) break;
        }
    }
    if (rect.y0 > rect.y1 || rect.x0 > rect.x1) return result;                         // 0x834bce4c
    const int64_t stride = o.depth_row_stride;
    const hr::port::cull::OccluderDepthCell* rowp = o.depth_cells + stride * (int64_t)rect.y0 + (int64_t)rect.x0;  // smull
    uint32_t bits = 0;
    for (int32_t row = rect.y0;; ) {
        const hr::port::cull::OccluderDepthCell* p = rowp;
        for (int32_t k = rect.x1 - rect.x0 + 1; k != 0; k--, p++) {
            if (near < p->far_depth) return 0;
            bits |= p->bits;
        }
        row++;
        rowp += stride;
        if (rect.y1 + 1 == row) break;
    }
    return result | ((bits & 3u) << 1);
}

// ---- cull_occluder_box_test (f_834bcf00) ----

uint32_t cull_occluder_box_test(const TeraMaskOccluder& o, const float centre[3], const float e[3], float near) {
    // Corner k = (sy, sx, sz) in the order (-,-,-), (-,-,+), (+,-,-), (+,-,+), (-,+,-), (-,+,+), (+,+,-), (+,+,+);
    // per row r: fma(+-R2, ez, fma(+-R0, ex, +-(ey * R1))) + centre[r] (fnmul / fmul, fmsub / fmadd, fadd)
    static constexpr int kSigns[8][3] = {{-1, -1, -1}, {-1, -1, 1}, {1, -1, -1}, {1, -1, 1},
                                         {-1, 1, -1},  {-1, 1, 1},  {1, 1, -1},  {1, 1, 1}};
    float corners[8][3];
    for (int k = 0; k < 8; k++) {
        for (int r = 0; r < 3; r++) {
            const float* R = o.to_view[r];
            const float y = e[1] * R[1];
            const float base = kSigns[k][0] > 0 ? y : -y;
            const float t = std::fma(kSigns[k][1] > 0 ? R[0] : -R[0], e[0], base);
            const float u = std::fma(kSigns[k][2] > 0 ? R[2] : -R[2], e[2], t);
            corners[k][r] = u + centre[r];
        }
    }
    hr::port::cull::OccluderRect rect;
    hr::port::render::cull_occluder_rect_points(*o.grid, rect, corners, 8);
    return cull_occluder_rect_test(*o.grid, rect, near);
}

// ---- tera_view_mask_build (0x8043d720) ----

void tera_view_mask_build(uint64_t* mask, const TeraViewMaskArgs& a) {
    std::memset(mask, 0, (a.mask_records * 2u + 7u) >> 3);                            // w arithmetic
    TeraMaskVolume q;
    for (TeraMaskPlane& pl : q.planes) pl = {{1.0f, 0.0f, 0.0f}, 0.0f};                // g_84c9e7d8 -> 0x83f05210
    for (int k = 0; k < 3; k++) {
        q.box_min[k] = FLT_MAX;
        q.box_max[k] = -FLT_MAX;
    }
    const uint32_t ci = a.cascade_pass ? a.camera_index : 0u;                          // tst #1, csel ne
    bool cascade_planes = false;
    if (ci - 5u <= 3u) {                                                               // 0x8043d978
        const TeraCascadeSystem& g = *a.cascades;
        const TeraCascadeSettings& x = *g.settings;
        cascade_planes = x.enabled_a40 == 1 && x.enabled_4e0 == 1 && !(x.flags_19f8 & 1) &&
                         (g.view_mask & (1u << (a.tera_view & 31u))) != 0;             // lsl w (mod 32)
        if (cascade_planes) {
            const uint8_t c = (uint8_t)(ci - 5u);
            q.cascade = (int8_t)c;
            const TeraCascadeView& v = g.views[(int32_t)(a.tera_view < g.view_count ? a.tera_view : 0u)];  // smaddl
            const TeraCascade& cs = cascade_at(v, c);
            const uint32_t n = (uint32_t)cs.plane_count;
            if (n > 12u) {                                                             // b.hi
                q.use_planes = 0;
                q.use_box = 0;
                q.cascade_view = &v;
            } else {
                q.plane_count = (uint8_t)n;
                q.use_planes = 1;
                q.use_box = 0;
                std::memcpy(q.planes, cs.planes, n * sizeof(TeraMaskPlane));
            }
        }
    }
    if (!cascade_planes) tera_view_mask_camera_planes(q, *a.camera, a.far_override);

    // The deformables' height range (0x8043da68..0x8043db44); their boxes go to a local list nothing reads.
    float lo = 0.0f, hi = 0.0f;
    const TeraDeformableList* list = a.deformables;
    if (list->count != 0) {
        for (const TeraListNode* n = list->head.next; n != &list->head; n = n->next) {
            const auto* d = reinterpret_cast<const TeraDeformable*>(reinterpret_cast<const uint8_t*>(n) -
                                                                    list->node_offset);
            const uint32_t need = (uint32_t)TeraDeformableFlag::kActive | (uint32_t)TeraDeformableFlag::kAffectsGround;
            if ((d->flags & need) != need) continue;                                   // bics
            if (d->group != a.deformable_group) continue;
            lo = d->height_lo < lo ? d->height_lo : lo;                                // fcsel mi
            hi = d->height_hi > hi ? d->height_hi : hi;                                // fcsel gt
        }
    }

    mask[0] |= 3u;
    const int64_t count = a.record_count;
    if (count == 0) return;
    for (int64_t i = count - 1; i != -1; i--) {                                        // from the last record down
        const TeraRecord* r = a.records[i];
        const uint32_t parent = r->parent_index;
        if (!((mask[parent >> 5] >> ((parent & 31u) * 2u)) & 1u)) continue;            // tbz #0
        const float h = r->size * 0.5f;
        const float rlo[3] = {r->centre[0] - h, r->height_min + lo, r->centre[1] - h};
        const float rhi[3] = {h + r->centre[0], r->height_max + hi, h + r->centre[1]};
        if (q.use_planes == 1) {
            if (q.use_box == 1) {                                                      // fccmp ls chain
                const bool overlap = rlo[0] <= q.box_max[0] && q.box_min[0] <= rhi[0] && rlo[1] <= q.box_max[1] &&
                                     q.box_min[1] <= rhi[1] && rlo[2] <= q.box_max[2] && q.box_min[2] <= rhi[2];
                if (!overlap) continue;
            }
            bool outside = false;
            for (uint32_t k = 0; k < q.plane_count; k++) {
                if (box_plane_dot(q.planes[k], rlo, rhi) > q.planes[k].distance) {    // b.le continues
                    outside = true;
                    break;
                }
            }
            if (outside) continue;
        } else {
            const TeraCascade& cs = cascade_at(*q.cascade_view, (uint32_t)(int32_t)q.cascade);   // ldrsb, csel hi
            const int32_t n = cs.plane_count;
            bool outside = false;
            for (int32_t k = 0; k < n; k++) {                                          // b.lt #1: none
                const TeraMaskPlane& pl = cs.planes[k < 0x18 ? k : 0];
                if (box_plane_dot(pl, rlo, rhi) > pl.distance) {                       // b.gt
                    outside = true;
                    break;
                }
            }
            if (outside) continue;
        }
        if (a.occluder != nullptr) {                                                   // 0x8043dd3c
            const TeraMaskOccluder& mo = *a.occluder;
            const float (*m)[4] = mo.to_view;
            const float x = r->centre[0], z = r->centre[1];
            const float cy = (rhi[1] + rlo[1]) * 0.5f;
            const float hy = (rhi[1] - rlo[1]) * 0.5f;
            const float depth = std::fma(m[2][2], z, std::fma(m[2][1], cy, std::fma(m[2][0], x, m[2][3])));
            const float rad = (std::fabs(m[2][1] * hy) + std::fabs(m[2][0] * h)) + std::fabs(m[2][2] * h);
            const float near = -(depth + rad);
            if (!(mo.grid->skip_depth > near)) {                                             // b.gt: visible
                const float vx = std::fma(m[0][2], z, std::fma(m[0][1], cy, std::fma(m[0][0], x, m[0][3])));
                const float vy = std::fma(m[1][2], z, std::fma(m[1][1], cy, std::fma(m[1][0], x, m[1][3])));
                uint32_t res;
                if (mo.box_corners == 1) {
                    const float c3[3] = {vx, vy, depth};
                    const float e3[3] = {h, hy, h};
                    res = cull_occluder_box_test(mo, c3, e3, near);
                } else {
                    res = inline_box_test(mo, vx, vy, depth, rad, h, hy, near);
                }
                if ((res & 7u) == 1u) continue;                                        // not proven visible
            }
        }
        const uint32_t index = r->index;
        if (index > 0x7ffu) continue;
        mask[index >> 5] |= 1ull << ((index & 31u) * 2u);
    }
}

}  // namespace hr::port::terrain

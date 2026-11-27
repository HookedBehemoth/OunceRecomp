// The view-record leaf tests (cull_model_sphere_view_test 0x835c1d10, cull_cascade_mask_sphere 0x835c21b0,
// cull_cascade_mask_box 0x835c2370, cull_cascade_mask_instance 0x835c2550); the overview is in cull/model_sphere.h.
// Exactness: every std::fma is an fmadd / fmla of the engine's, in its order; fmaxv keeps a NaN (port/a64.h); the
// compares keep the NaN rule noted at each.
#include "port/cull/model_sphere.h"

#include <cmath>

#include "port/a64.h"

namespace hr::port::cull {

namespace {

/// 0x835c1e4c..0x835c1e68: a culled record loses its view bit(s): bits 0 and 1 for camera index 0, else bit index
void lose_view_bit(ViewCullRecord& r, uint8_t camera_index) {
    const uint32_t keep = camera_index == 0 ? 0xfffffffcu : ~(1u << (camera_index & 31));
    r.mask = keep & r.mask;
}

/// The 4 side planes (ld4 .4s from C+0x08): fmul nx·vx, fmla ny·vy, fmla nz·z, fsub d; fmaxv
float side_planes_max(const CameraRecord& c, float vx, float vy, float z) {
    float m[4];
    for (int i = 0; i < 4; i++)
        m[i] = std::fma(c.side_planes[i][2], z, std::fma(c.side_planes[i][1], vy, c.side_planes[i][0] * vx)) -
               c.side_planes[i][3];
    return fmaxv4(m);
}

/// 0x835c1e70..0x835c1ee4: the second camera's test of the sphere: its view transform (by columns), the near test
/// and the 4 side planes; false clears ViewMask::kSecondCamera
bool second_camera_passes(const ViewCamera& c2, const float s[4]) {
    const float x = s[0], y = s[1], z = s[2], r = s[3];
    float p[4];
    for (int i = 0; i < 4; i++)                                           // fmul, fmla, fmla, fadd (by columns)
        p[i] = c2.view_columns[3][i] +
               std::fma(c2.view_columns[2][i], z, std::fma(c2.view_columns[1][i], y, c2.view_columns[0][i] * x));
    if (c2.record.near_distance - r > -p[2]) return false;               // b.gt
    float m[4];
    for (int i = 0; i < 4; i++)
        m[i] = std::fma(c2.record.side_planes[i][2], p[2],
                        std::fma(c2.record.side_planes[i][1], p[1], c2.record.side_planes[i][0] * p[0])) -
               c2.record.side_planes[i][3];
    return fmaxv4(m) < r;                                                 // b.mi
}

}  // namespace

/// Phases: the camera record by the model's camera index; without the occluder, the near test and the side planes;
/// with it, the occluder path's own near test and view x / y (a different fma nesting, as the engine has it), the
/// planes, then the occluder test unless the sphere is nearer than its skip depth (cell bits 1..2 pass and go into
/// R's occluder bits). A culled record loses its view bit(s); then the second camera, when the full mask has it.
void cull_model_sphere_view_test(float z, ViewCullRecord& r, const float s[4], uint32_t flags) {
    const CullView* V = r.view;                                           // 0x835c1d2c
    const uint8_t camera_index = r.model_params->camera_index;
    const ViewCamera& C = *V->cameras[camera_index];
    const Occluder* O = (flags >> CullFlag::kOccluderBit & 1) ? V->occluder : nullptr;   // 0x835c1d3c, 0x835c1dc0
    const CameraRecord& c = C.record;
    bool culled;
    if (!O) {                                                             // 0x835c1d40..0x835c1d9c
        const float rad = s[3];
        if (c.near_distance - rad > -z) {                                 // b.gt
            culled = true;
        } else {
            // ld4 .2s from C+0xa8: rows 0 and 1 side by side; fmul x, fmla y, fmla z, fadd w
            const float vx = c.view_rows[0][3] +
                             std::fma(c.view_rows[0][2], s[2], std::fma(c.view_rows[0][1], s[1], c.view_rows[0][0] * s[0]));
            const float vy = c.view_rows[1][3] +
                             std::fma(c.view_rows[1][2], s[2], std::fma(c.view_rows[1][1], s[1], c.view_rows[1][0] * s[0]));
            culled = !(side_planes_max(c, vx, vy, z) < rad);              // b.pl
        }
    } else {                                                              // 0x835c1dc8..0x835c1e44
        const float rad = s[3];
        const float d = rad - z;
        if (c.near_distance > d || std::isnan(c.near_distance) || std::isnan(d)) {   // b.hi: greater or unordered
            culled = true;
        } else {
            const float vx =
                std::fma(c.view_rows[0][2], s[2], std::fma(c.view_rows[0][0], s[0], c.view_rows[0][1] * s[1])) +
                c.view_rows[0][3];
            const float vy = c.view_rows[1][3] +
                             std::fma(c.view_rows[1][2], s[2], std::fma(c.view_rows[1][0], s[0], s[1] * c.view_rows[1][1]));
            if (!(side_planes_max(c, vx, vy, z) < rad)) {                 // b.mi to 0x835c1ee8, else culled
                culled = true;
            } else {
                const float nearest = -z - rad;                           // 0x835c1ee8
                if (nearest < O->skip_depth) {                            // b.mi
                    culled = false;
                } else {
                    // 0x835c1efc..0x835c2110: cull_occluder_sphere_test's operations, inlined
                    const float v[3] = {vx, vy, z};
                    const uint32_t t = cull_occluder_sphere_test(*O, v, rad, nearest);
                    if (!(t & OccluderResult::kNotProvenVisible)) {       // 0x835c2114
                        culled = false;
                    } else if (t & OccluderResult::kCellBits) {           // 0x835c2130
                        r.occluder_bits = r.occluder_bits | (t & OccluderResult::kCellBits);
                        culled = false;
                    } else {
                        culled = true;                                    // 0x835c2120 (the camera index re-read)
                    }
                }
            }
        }
    }
    if (culled) lose_view_bit(r, r.model_params->camera_index);
    // 0x835c1da0
    if (r.full_mask >> ViewMask::kSecondCameraBit & 1) {
        if (!second_camera_passes(*V->second_camera, s)) r.mask = r.mask & ~ViewMask::kSecondCamera;   // 0x835c1ed8
    }
}

// ---- the cascade masks -------------------------------------------------------------------------------------------

namespace {

constexpr uint64_t kDefaultBoxTest = 0x83565d60;      // adr at 0x835c2404
constexpr uint64_t kDefaultSphereTest = 0x83565e40;   // adr at 0x835c2244

/// 0x835c21c8..0x835c2230 (sphere) / 0x835c2388..0x835c23f0 (box): the view's cascade set and the skip mask (the
/// cascades the model does not cast into, plus each cascade whose skip limit is at or above s)
const CascadeSet& cascade_set(const ViewCullRecord& r, const CascadeContext& k, uint32_t& mask, float s) {
    const uint32_t view = r.view->view_index;
    const CascadeSet& S = k.sets[k.set_count > view ? view : 0];          // csel hi
    mask = (uint32_t)r.model_params->cull_bits & 0xff;                    // b[m38+0x2c]
    mask = mask ^ 0xff;
    const int32_t n = (int32_t)S.cascade_count;
    if (n >= 1) {
        uint64_t i = 0;
        do {
            const uint32_t bit = (1u << (i & 31)) & 0xff;
            if ((mask & bit) == 0) {
                const float limit = k.skip_limits[2 * i];
                if (s <= limit) mask = mask | bit;                        // b.ls
            }
            i = i + 1;
        } while ((uint64_t)S.cascade_count != i);
    }
    return S;
}

void store_bits(ViewCullRecord& r, uint32_t bits) {                       // ubfiz #5, #8; & 0xfffffe1f; orr
    r.mask = (r.mask & ~ViewMask::kCascades) | (bits & 0xff) << ViewMask::kCascade0Bit;
}

const CascadePlanes& planes_of(const CascadeSet& t, uint32_t c) {
    return t.cascade_planes[c < t.planes_count ? c : 0];                  // csel lo
}

}  // namespace

/// The sphere's cascade bits: nothing unless the record's cascade test flag; the skip mask; the sphere test's
/// pointer to member (a non-default answers through the hook); the default: no bit for no cascade or r <= 0, else per
/// cascade not skipped the sphere against each plane (outside when r < n·c - d), a cascade with no plane outside
/// setting its bit.
void cull_cascade_mask_sphere(float s, ViewCullRecord& r, const CascadeContext& k, const float sph[4], uint32_t a4) {
    if (!(r.flags >> RecordFlag::kCascadeTestBit & 1)) return;            // 0x835c21b0
    uint32_t mask;
    const CascadeSet& S = cascade_set(r, k, mask, s);
    const CascadeSet* self = S.sphere_test_this;                          // 0x835c2234
    uint64_t fn = S.sphere_test_fn;
    if (S.sphere_test_adj & 1) fn = cascade_vtable_slot(self, fn);        // 0x835c233c
    uint32_t bits;
    if (fn != kDefaultSphereTest) {
        bits = call_cascade_test(fn, self, sph, a4, mask);                // 0x835c2348
    } else if ((int32_t)self->cascade_count < 1 || sph[3] <= 0.0f) {
        bits = 0;                                                         // 0x835c232c (b.lt, b.ls)
    } else {
        const float x = sph[0], y = sph[1], z = sph[2], rad = sph[3];
        bits = 0;
        uint32_t c = 0;
        do {                                                              // 0x835c2288
            uint32_t bit = 1u << (c & 31);
            if ((bit & mask) == 0) {
                const CascadePlanes& E = planes_of(*self, c);
                const int32_t n = (int32_t)E.plane_count;
                if (n >= 1) {
                    uint64_t j = 0;
                    for (;;) {                                            // 0x835c22b8
                        const float* P = E.planes[j < 0x18 ? j : 0];
                        const float t5 = y * P[1];
                        float d = std::fma(P[0], x, t5);
                        d = std::fma(P[2], z, d);
                        d = d - P[3];
                        if (rad < d) {                                    // b.mi
                            bit = 0;
                            break;
                        }
                        j = j + 1;
                        if ((uint64_t)E.plane_count == j) break;
                    }
                }
                bits = bit | bits;                                        // 0x835c22f0
            }
            c = c + 1;
        } while (c != self->cascade_count);
    }
    store_bits(r, bits);                                                  // 0x835c2300
}

/// The box's cascade bits: as the sphere's, with the box test's member pointer; the default takes the box's
/// n-vertex per plane (lo where the normal component > 0, else hi) and the box is outside when n·v > d.
void cull_cascade_mask_box(float s, ViewCullRecord& r, const CascadeContext& k, const float box[6], uint32_t a4) {
    if (!(r.flags >> RecordFlag::kCascadeTestBit & 1)) return;            // 0x835c2370
    uint32_t mask;
    const CascadeSet& S = cascade_set(r, k, mask, s);
    const CascadeSet* self = S.box_test_this;                             // 0x835c23f4
    uint64_t fn = S.box_test_fn;
    if (S.box_test_adj & 1) fn = cascade_vtable_slot(self, fn);           // 0x835c2510
    uint32_t bits;
    if (fn != kDefaultBoxTest) {
        bits = call_cascade_test(fn, self, box, a4, mask);                // 0x835c251c
    } else if ((int32_t)self->cascade_count < 1) {
        bits = 0;                                                         // 0x835c2500
    } else {
        const float* lo = box;
        const float* hi = box + 3;                                        // x14 = box + 0xc
        bits = 0;
        uint32_t c = 0;
        do {                                                              // 0x835c2440
            uint32_t bit = 1u << (c & 31);
            if ((bit & mask) == 0) {
                const CascadePlanes& E = planes_of(*self, c);
                const int32_t n = (int32_t)E.plane_count;
                if (n >= 1) {
                    uint64_t j = 0;
                    for (;;) {                                            // 0x835c2470
                        const float* P = E.planes[j < 0x18 ? j : 0];
                        const float sx = P[0] > 0.0f ? lo[0] : hi[0];     // fcsel gt
                        const float* ys = P[1] > 0.0f ? lo : hi;          // csel gt
                        const float* zs = P[2] > 0.0f ? lo : hi;
                        const float t3 = P[1] * ys[1];
                        float d = std::fma(P[0], sx, t3);
                        d = std::fma(P[2], zs[2], d);
                        if (d > P[3]) {                                   // b.gt
                            bit = 0;
                            break;
                        }
                        j = j + 1;
                        if ((uint64_t)E.plane_count == j) break;
                    }
                }
                bits = bit | bits;                                        // 0x835c24cc
            }
            c = c + 1;
        } while (c != self->cascade_count);
    }
    store_bits(r, bits);                                                  // 0x835c24dc
}

/// The per-view instance cull's cascade bits: the view's cascade set itself (no member pointer); no bit for no
/// cascade or r <= 0; cascade c is tested only when the model casts into it and its skip limit is below s (b.pl
/// skips: >= or unordered; cull_cascade_mask_sphere's `s <= limit` differs only for an unordered compare), with the
/// sphere test of cull_cascade_mask_sphere.
void cull_cascade_mask_instance(float s, ViewCullRecord& r, const CascadeContext& k, const float sph[4]) {
    if (!(r.flags >> RecordFlag::kCascadeTestBit & 1)) return;            // 0x835c2550
    const uint32_t view = r.view->view_index;
    const CascadeSet& S = k.sets[k.set_count > view ? view : 0];          // csel hi
    uint32_t bits = 0;
    const int32_t n = (int32_t)S.cascade_count;
    const float rad = sph[3];
    if (n >= 1 && !(rad <= 0.0f)) {                                           // b.lt, b.ls (0x835c2664: none)
        const float x = sph[0], y = sph[1], z = sph[2];
        const uint32_t m = (uint32_t)r.model_params->cull_bits & 0xff;    // b[m38+0x2c]
        uint64_t c = 0;
        do {                                                              // 0x835c25b4
            uint32_t bit = 1u << (c & 31);
            if ((m & bit) != 0 && k.skip_limits[2 * c] < s) {             // tst / b.eq, fcmp limit, s / b.pl
                const CascadePlanes& E = S.cascade_planes[c < S.planes_count ? c : 0];   // csel lo
                const int32_t np = (int32_t)E.plane_count;
                if (np >= 1) {
                    uint64_t j = 0;
                    for (;;) {                                            // 0x835c25fc
                        const float* P = E.planes[j < 0x18 ? j : 0];
                        const float t6 = y * P[1];
                        float d = std::fma(P[0], x, t6);
                        d = std::fma(P[2], z, d);
                        d = d - P[3];
                        if (rad < d) {                                    // b.mi
                            bit = 0;
                            break;
                        }
                        j = j + 1;
                        if ((uint64_t)E.plane_count == j) break;
                    }
                }
                bits = bit | bits;                                        // 0x835c263c
            }
            c = c + 1;
        } while (c != (uint64_t)S.cascade_count);
    }
    r.mask = (r.mask & ~ViewMask::kCascades) | (bits & 0xff) << ViewMask::kCascade0Bit;   // 0x835c264c
}

}  // namespace hr::port::cull

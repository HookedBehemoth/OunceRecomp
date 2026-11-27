// Verified against 0x800d9c5c..0x800d9c74, 0x831e67d0..0x831e68d4 (f_831e65d0), 0x8049f830..0x8049f8b4,
// 0x8049fa68..0x8049fad4, 0x8049dd94..0x8049de54 and 0x8049dfe0..0x8049e170 with B207..B392, B409, f_8002b0a0 by line
// on 2026-11-27: 6 deviations fixed (differential test: hr/port/tests/local_shadow_sources/)
//   g_83e60ccc (kNormaliseRescale) was 0x1f13cd34 from its decimal literal, the image's is 0x1f13cd3b
//   g_83e60634 (kHighOffset) was 0xbedb6db6, the image's is 0xbedb6db8 (all constants now from their bits)
//   light_caster_bounds_add 0x831e6870..: b.le is taken on NaN: a min is stored only when the light's is > it
//   distance fade B25 / B220: b.le taken on NaN (a NaN distance or end keeps 1.0, not 0)
//   type 2 fade B269 / B288: the same
//   intensity B213: b.le taken on NaN: a NaN sun intensity is stored, not 1.0
// See local_shadow_sources.h. Exactness: every float operation is math/a64_arith.h's / math/a64_fused.h's A64
// instruction in the code's operand order (a NaN result is A64's: which operand's NaN, quieted, or the default NaN
// 0x7fc00000), checked against the listings by line on 2026-11-27.
#include "port/shadow/local_shadow_sources.h"

#include <bit>
#include <cfloat>
#include <cmath>
#include <cstring>

#include "port/math/a64_arith.h"
#include "port/math/a64_fused.h"

namespace hr::port::shadow {

namespace {

using a64::fadd;
using a64::fdiv;
using a64::fminnm;
using a64::fmadd;
using a64::fmsub;
using a64::fmul;
using a64::fneg;
using a64::fnmadd;
using a64::fnmul;
using a64::fsqrt;
using a64::fsub;

// The image's words, taken by their bits
constexpr float kNormaliseEpsilon = std::bit_cast<float>(0x29cccccdu);   // g_83e604ac / w21: a length ≤ it is zero
constexpr float kNormaliseRescale = std::bit_cast<float>(0x1f13cd3bu);   // g_83e60ccc (3.1298e-20)
constexpr float kFlatEpsilon = std::bit_cast<float>(0x3727c5acu);        // g_83e6138c (1e-5)
constexpr float kFlatPad = std::bit_cast<float>(0x3dcccccdu);            // g_83e60fb4 (0.1)
constexpr float kLowBlend = std::bit_cast<float>(0x3e99999au);           // g_83e6103c (0.3)
constexpr float kLowSlope = std::bit_cast<float>(0xc0555555u);           // g_83e603f0 (−3.3333333)
constexpr float kHighSlope = std::bit_cast<float>(0x3fb6db6eu);          // g_83e61384 (1.4285715)
constexpr float kHighOffset = std::bit_cast<float>(0xbedb6db8u);         // g_83e60634 (−0.42857146)
constexpr float kBoxHeightScale = std::bit_cast<float>(0x3f555555u);     // g_83e6127c (0.8333333)
constexpr float kBoxHeightSlope = std::bit_cast<float>(0x409ccccdu);     // g_83e60ca8 (4.9)
constexpr float kDirBiasX = std::bit_cast<float>(0x3c23d70au);           // w8 0x3c23d70a / 0xbc23d70a (±0.01)
constexpr float kTypeFourScale = std::bit_cast<float>(0x3ccccccdu);      // w8 0x3ccccccd (0.025)

bool light_flag(const LocalShadowLight& light, uint32_t bit) { return (light.flags & bit) != 0; }

/// |(x, y, z)| as the code computes it: fmul x·x, fmadd y·y, fmadd z·z, fsqrt
float length3(float x, float y, float z) { return fsqrt(fmadd(z, z, fmadd(y, y, fmul(x, x)))); }

/// f_8002b0a0 (pure): v / |v| in place (x² first, then y, z); 0 when |v| ≤ the epsilon (b.ls: a NaN length goes on);
/// an infinite length is rescaled by 3.13e-20 first. The returned length is not used by the callers here.
void normalise_8002b0a0(float v[3]) {
    float x = v[0], y = v[1], z = v[2];
    float len = length3(x, y, z);
    if (len <= kNormaliseEpsilon) {               // b.ls
        v[0] = v[1] = v[2] = 0.0f;
        return;
    }
    if (len == INFINITY) {
        x = fmul(x, kNormaliseRescale);
        y = fmul(y, kNormaliseRescale);
        z = fmul(z, kNormaliseRescale);
        len = length3(x, y, z);
    }
    const float inv = fdiv(1.0f, len);
    v[0] = fmul(inv, x);
    v[1] = fmul(inv, y);
    v[2] = fmul(inv, z);
}

/// The clamped ramp the fades use: t > 1 → 1, then 1 − that (fsub); t < 0 → 1
float fade_ramp(float t) {
    const float c = t > 1.0f ? 1.0f : t;          // fcsel gt
    const float r = fsub(1.0f, c);
    return t < 0.0f ? 1.0f : r;                   // fcsel mi
}

/// The AO fade's clamp: f > 1 → 1; f < 0 → 0
float clamp01_gt_mi(float f) {
    const float c = f > 1.0f ? 1.0f : f;
    return f < 0.0f ? 0.0f : c;
}

}  // namespace

// ---- 0x800d9c5c..0x800d9c74: the bounds reset ---------------------------------------------------------------------

void light_bounds_reset(LocalShadowLight& light) {
    for (int i = 0; i < 3; ++i) {
        light.aabb_min[i] = FLT_MAX;
        light.aabb_max[i] = -FLT_MAX;
    }
}

// ---- 0x831e67d0..0x831e68cc: one caster model -----------------------------------------------------------------------

void light_caster_bounds_add(LocalShadowLight& light, const CasterModelBounds& model) {
    float bmin[3] = {0.0f, 0.0f, 0.0f};           // B53: no shapes, the box is zero
    float bmax[3] = {0.0f, 0.0f, 0.0f};
    if (model.shape_count != 0) {                 // B20: [[m]+0x2f0](m, sp+0x18, 0)
        for (int i = 0; i < 3; ++i) {
            bmin[i] = model.aabb_min[i];
            bmax[i] = model.aabb_max[i];
        }
    }
    const float r = model.sphere_radius;
    const float diameter = fadd(r, r);
    float lo[3], hi[3];
    for (int i = 0; i < 3; ++i) {                 // B21: x, y, z the same way
        const float c = model.sphere_center[i];
        const float s_lo = fsub(c, r);
        const float s_hi = fadd(c, r);
        const float extent = fsub(bmax[i], bmin[i]);
        const bool sphere = extent > diameter;    // fcsel gt
        lo[i] = sphere ? s_lo : bmin[i];
        hi[i] = sphere ? s_hi : bmax[i];
    }
    const float flat = std::fabs(fsub(hi[1], lo[1])) < kFlatEpsilon ? kFlatPad : 0.0f;   // fabd, fcsel mi
    for (int i = 0; i < 3; ++i) {                 // B21..B26: b.le skips (taken on NaN): stored when light > it
        if (light.aabb_min[i] > lo[i]) light.aabb_min[i] = lo[i];
    }
    if (light.aabb_max[0] < hi[0]) light.aabb_max[0] = hi[0];   // B27: b.pl skips
    const float hi_y = fadd(flat, hi[1]);
    if (light.aabb_max[1] < hi_y) light.aabb_max[1] = hi_y;     // B29
    if (light.aabb_max[2] < hi[2]) light.aabb_max[2] = hi[2];   // B31
}

// ---- 0x831e65fc..0x831e68d4: one caster list ------------------------------------------------------------------------

void light_caster_list_bounds(LocalShadowLight& light, const CasterModelBounds* models, int32_t count) {
    if (count < 1) return;                        // b.lt
    for (int32_t k = 0; k < count; ++k) light_caster_bounds_add(light, models[k]);
}

// ---- 0x8049f830..0x8049f8b4, 0x8049fa68..0x8049fad4: types 0xb / 0xc ------------------------------------------------

void light_frustum_bounds(LocalShadowLight& light, const uint8_t* camera_record) {
    float near_z, fovy, aspect;
    std::memcpy(&near_z, camera_record + 0x1c8, 4);   // sp+0x2f8 = F+0x1c8 (copied from a3+0x1c8)
    std::memcpy(&fovy, camera_record + 0x1d0, 4);     // sp+0x300
    std::memcpy(&aspect, camera_record + 0x1d4, 4);   // sp+0x304
    frustum_from_projection_aabb(camera_record, near_z, 30.0f, fovy, aspect, light.aabb_min, light.aabb_max);
}

// ---- 0x8049dfe0..0x8049e170: the fades, D, the intensity and the min depth ------------------------------------------

void light_local_shadow_sources(LocalShadowLight& light, LocalShadowLightWords& words,
                                const LocalShadowSourceFrame& frame) {
    // The prologue's camera terms (0x8049dd94..0x8049de54): Rᵀ t of the camera's view matrix (−eye)
    const float (*m)[4] = frame.camera_view;
    const float neg_eye_x = fmadd(m[2][3], m[2][0], fmadd(m[1][3], m[1][0], fmul(m[0][3], m[0][0])));  // sp+0x1c
    const float neg_eye_y = fmadd(m[2][1], m[2][3], fmadd(m[1][1], m[1][3], fmul(m[0][1], m[0][3])));  // sp+0x2c
    const float neg_eye_z = fmadd(m[2][2], m[2][3], fmadd(m[1][2], m[1][3], fmul(m[0][2], m[0][3])));  // sp+0x18

    // The bounds' centre in x and z (B16: s13, s14; the box section's registers)
    const float center_x = fmul(fadd(light.aabb_max[0], light.aabb_min[0]), 0.5f);
    const float center_z = fmul(fadd(light.aabb_max[2], light.aabb_min[2]), 0.5f);

    // ---- B19..B28: the distance fade (L+0x7c8) ----
    // B18 / B257 / B258 also pick s12 (sp+0x4c = fminnm(the call's s1, 1), or 1.0 with M+0xbc8 == 1, L bit 17 and
    // M+0xab8 != 0) for the camera section's spill sp+0x9c: not ported (not read by the box or the camera port).
    words.distance_fade = 1.0f;                                       // 0x8049dff4
    const uint32_t flags_snapshot = light.flags;                      // w21 (0x8049dff8)
    const int32_t type = light.type;
    const bool fade_type = static_cast<uint32_t>(type) <= 0xa && ((1u << type) & 0x4c2u) != 0;  // 1, 6, 7, 10
    if (fade_type || type == 4 || (flags_snapshot & LocalLightSourceFlag::kForceDistanceFade)) {   // B21
        const float px = frame.focus_position[0];
        const float pz = frame.focus_position[2];
        float start = frame.npc_fade_start;                          // s10
        float end;                                                    // s0
        if (type == 4) {                                              // B250
            const float ex = fsub(light.box_max[0], light.box_min[0]);
            const float ey = fsub(light.box_max[1], light.box_min[1]);
            const float ez = fsub(light.box_max[2], light.box_min[2]);
            const float xz = ex > ez ? ex : ez;
            const float yz = ey > ez ? ey : ez;
            const float extent = ex > ey ? xz : yz;
            const float scale = fmul(extent, kTypeFourScale);
            start = fmadd(fsub(150.0f, frame.npc_fade_start), scale, frame.npc_fade_start);
            end = fmadd(fsub(200.0f, frame.npc_fade_end), scale, frame.npc_fade_end);
        } else {
            end = frame.npc_fade_end;                                 // B22
        }
        if (flags_snapshot & LocalLightSourceFlag::kForceDistanceFade) {   // B281
            start = words.distance_fade_start;
            end = words.distance_fade_end;
        }
        if ((frame.unk_bc8 & frame.unk_ae8) & 1) {                    // B344
            start = frame.unk_aec;
            end = frame.unk_af0;
        }
        const float dx = fsub(px, center_x);
        const float dz = fsub(pz, center_z);
        const float d = fsqrt(fmadd(dz, dz, fmul(dx, dx)));
        if (!(d > end)) {                                             // B25 b.le → B220 (taken on NaN)
            if (d > start) words.distance_fade = fade_ramp(fdiv(fsub(d, start), fsub(end, start)));   // B220, B221
        } else {
            words.distance_fade = 0.0f;                               // B26 with s2 = 0
        }
    }
    if (frame.mode_at_start == 0 && type == 2) {                      // B28 → B269
        const float dx = fsub(frame.focus_position[0], center_x);
        const float dz = fsub(frame.focus_position[2], center_z);
        const float d = fsqrt(fmadd(dz, dz, fmul(dx, dx)));
        const float end2 = fadd(frame.npc_fade_end, frame.npc_fade_end);
        if (!(d > end2)) {                                            // B269 b.le → B288 (taken on NaN)
            const float start2 = fadd(frame.npc_fade_start, frame.npc_fade_start);
            if (d > start2) words.distance_fade = fade_ramp(fdiv(fsub(d, start2), fsub(end2, start2)));   // B288, B289
        } else {
            words.distance_fade = 0.0f;                               // B270 with s1 = 0
        }
    }

    // ---- B29..B31, B222..B236: D ----
    float dx = frame.sun_direction[0], dy = frame.sun_direction[1], dz = frame.sun_direction[2];   // s9, s10, s8
    bool local_y = false;
    if (frame.mode == 1 && type != 0xd) {                             // B222
        float vx, vy, vz;                                             // s2, s0, s1
        if (static_cast<uint32_t>(type) <= 3) {                       // B224
            const float c = frame.z_dir_efficiency_in_dungeon;
            const float zx = words.actor_rotation[0][2];              // L+0x604
            const float zy = words.actor_rotation[1][2];              // L+0x610
            const float zz = words.actor_rotation[2][2];              // L+0x61c
            vx = fnmadd(c, zx, fneg(kDirBiasX));                      // fnmadd s2, s1, s9, s0 (s0 = 0xbc23d70a)
            vy = fnmadd(c, zy, 1.0f);                                 // fnmadd s0, s1, s10, s16
            vz = fnmul(zz, c);                                        // fnmul s1, s11, s1
        } else {                                                      // B256
            vx = kDirBiasX;
            vy = -1.0f;
            vz = 0.0f;
        }
        float len = length3(vz, vy, vx);                              // B225: vz² first
        dx = dy = dz = 0.0f;
        if (!(len <= kNormaliseEpsilon)) {
            if (len == INFINITY) {                                    // B365
                vz = fmul(vz, kNormaliseRescale);
                vx = fmul(vx, kNormaliseRescale);
                vy = fmul(vy, kNormaliseRescale);
                len = length3(vz, vy, vx);
            }
            const float inv = fdiv(1.0f, len);                        // B227 / B365
            dx = fmul(inv, vx);
            dy = fmul(inv, vy);
            dz = fmul(inv, vz);
        }
        local_y = true;   // B229 / B230 re-test M+0xc08 == 1 and the type (the same words here): on to B231
    } else {
        const bool c34_on = frame.unk_c34 > 0.0f;                     // B30 cset gt
        local_y = frame.mode_at_start == 0 && c34_on;                 // B335 / B31
    }
    if (local_y && light_flag(light, LocalLightSourceFlag::kDirLocalY)) {   // B231..B236
        float x = words.actor_rotation[0][1];                         // L+0x600
        float y = words.actor_rotation[1][1];                         // L+0x60c
        float z = words.actor_rotation[2][1];                         // L+0x618
        float len = length3(x, y, z);
        if (len <= kNormaliseEpsilon) {                               // B389
            x = y = z = 0.0f;
        } else {
            if (len == INFINITY) {                                    // B390
                x = fmul(x, kNormaliseRescale);
                y = fmul(y, kNormaliseRescale);
                z = fmul(z, kNormaliseRescale);
                len = length3(x, y, z);
            }
            const float inv = fdiv(1.0f, len);
            x = fmul(inv, x);
            y = fmul(inv, y);
            z = fmul(inv, z);
        }
        dx = fneg(x);
        dy = fneg(y);
        dz = fneg(z);
    }

    // ---- B32..B35, B210..B219, B290..B301, B364, B380..B388, B409: the intensity (L+0x7f8) ----
    const float c34 = frame.unk_c34;
    if (frame.mode_at_start != 0 ||
        (!light_flag(light, LocalLightFlag::kBox14) && !(c34 > 0.0f))) {   // B32 / B33 / B34 → B35
        words.intensity = 1.0f;
    } else {                                                          // B210
        float saved[3] = {dx, dy, dz};                                // sp+0x130..
        if (frame.unk_bc8 == 1 && (frame.unk_ae0 & 1) && light_flag(light, LocalLightFlag::kWindBias)) {   // B381
            if (frame.unk_ae1 == 1) {                                 // B382
                words.intensity = 1.0f;
                saved[0] = -0.0f;
                saved[1] = -1.0f;
                saved[2] = -0.0f;
            } else {                                                  // B387
                const float a = frame.unk_ae4;
                words.intensity = a;
                const float a0 = fmul(a, 0.0f);
                const float b = fsub(1.0f, a);
                saved[1] = fmadd(b, dy, a);
                saved[0] = fmadd(b, dx, a0);
                saved[2] = fmadd(b, dz, a0);
                normalise_8002b0a0(saved);
            }
        } else if (c34 > 0.0f) {                                      // B292
            float v;
            if (type == 0xb) {
                v = fsub(1.0f, c34);                                  // B293
            } else {
                if (c34 > 0.5f) {                                     // B299
                    const float t = fmadd(c34, 2.0f, -1.0f);
                    saved[1] = fmadd(t, fsub(-1.0f, dy), dy);
                    saved[0] = fmsub(t, dx, dx);                      // fmsub s3, s2, s9, s9: dx − t·dx
                    saved[2] = fmsub(t, dz, dz);
                }
                if (c34 < kLowBlend) {                                // B409
                    const float si = frame.sun_intensity;
                    const float s = clamp01_gt_mi(si);
                    v = fmadd(fmul(c34, kLowSlope), s, s);
                } else {
                    v = fmadd(c34, kHighSlope, kHighOffset);          // B301
                }
            }
            words.intensity = v;                                      // B294
            if (!light_flag(light, LocalLightFlag::kBox14) && frame.unk_c34 < kLowBlend) {   // B295: b.pl skips
                words.intensity = 0.0f;                               // B296
            }
        } else {                                                      // B213
            const float si = frame.sun_intensity;
            float v = si > 1.0f ? 1.0f : si;                          // b.le B290 (taken on NaN: v = si)
            if (si < 0.0f) v = 0.0f;                                  // B364
            words.intensity = v;
        }
        if (!light_flag(light, LocalLightSourceFlag::kDirSet) && !light_flag(light, LocalLightFlag::kRangeExtend) &&
            !light_flag(light, LocalLightSourceFlag::kDirLocalY)) {   // B216..B219
            dx = saved[0];
            dy = saved[1];
            dz = saved[2];
        }
    }

    // ---- B36..B40, B272, B280, B354, B355: the overrides and the store ----
    if (frame.unk_bc8 == 1 && (frame.unk_ac4 & 1) && light_flag(light, LocalLightFlag::kWindBias)) {   // B355
        dx = frame.unk_ac8[0];
        dy = frame.unk_ac8[1];
        dz = frame.unk_ac8[2];
    }
    if (light_flag(light, LocalLightSourceFlag::kDirSet)) {           // B280
        dx = words.direction_set[0];
        dy = words.direction_set[1];
        dz = words.direction_set[2];
    } else if (light_flag(light, LocalLightFlag::kRangeExtend)) {     // B272
        dx = -0.0f;
        dy = -1.0f;
        dz = -0.0f;
    }
    light.direction[0] = dx;                                          // B40
    light.direction[1] = dy;
    light.direction[2] = dz;

    // ---- B41, B252..B255, B273..B277, B386, B391, B392: the AO fade above the camera ----
    if (light_flag(light, LocalLightSourceFlag::kAoFadeAboveCamera) && frame.mode == 1) {
        float f;
        if (light_flag(light, LocalLightSourceFlag::kDirLocalY)) {    // B273
            float x = fadd(light.sphere_position[0], neg_eye_x);
            float y = fadd(light.sphere_position[1], neg_eye_y);
            float z = fadd(light.sphere_position[2], neg_eye_z);
            float len = length3(x, y, z);
            if (len <= kNormaliseEpsilon) {                           // B391
                x = y = z = 0.0f;
            } else {
                if (len == INFINITY) {                                // B392
                    x = fmul(x, kNormaliseRescale);
                    y = fmul(y, kNormaliseRescale);
                    z = fmul(z, kNormaliseRescale);
                    len = length3(x, y, z);
                }
                const float inv = fdiv(1.0f, len);
                x = fmul(inv, x);
                y = fmul(inv, y);
                z = fmul(inv, z);
            }
            const float dot = fmadd(x, dx, fmadd(y, dy, fmul(z, dz)));   // B277
            f = clamp01_gt_mi(fmadd(dot, 5.0f, 1.0f));
        } else if (light_flag(light, LocalLightFlag::kRangeExtend)) { // B386
            const float l = words.length;
            const float nz = fmul(l, -0.0f);
            float p[3];
            p[0] = fadd(nz, fadd(neg_eye_x, light.sphere_position[0]));
            p[1] = fadd(fsub(neg_eye_y, l), light.sphere_position[1]);
            p[2] = fadd(nz, fadd(neg_eye_z, light.sphere_position[2]));
            normalise_8002b0a0(p);
            const float dot = fmadd(p[2], dz, fmadd(p[1], dy, fmul(p[0], dx)));
            f = clamp01_gt_mi(fmadd(dot, 5.0f, 1.0f));
        } else {                                                      // B254
            float t = fmul(fsub(light.box_max[1], light.box_min[1]), kBoxHeightScale);
            t = fminnm(t, 1.0f);
            t = fmul(t, t);
            const float den = fmadd(t, kBoxHeightSlope, kFlatPad);
            const float q = fdiv(fadd(light.box_min[1], neg_eye_y), den);
            f = fade_ramp(q);
        }
        words.distance_fade = fmul(f, words.distance_fade);          // B255
    }

    // ---- B42..B45, B248, B249, B271: the min depth ----
    float min_depth;
    if (light_flag(light, LocalLightFlag::kRangeExtend)) {            // B271
        min_depth = fsub(fadd(fadd(words.length, kFlatPad), light.box_max[1]), light.box_min[1]);
    } else if (frame.mode == 1 && light_flag(light, LocalLightSourceFlag::kLengthInDungeon)) {   // B249
        min_depth = words.length_in_dungeon;
    } else {
        min_depth = words.length;                                     // B44
    }
    light.min_depth = min_depth;                                      // 0x8049e170
}

}  // namespace hr::port::shadow

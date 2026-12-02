// UNVERIFIED. The sun shadow's per-view update: sun_shadow_view_update 0x80731040 (538 instructions,
// 0x80731040..0x8073189c, whole), f_80730cc0 (sun_light_fit_set; 127, whole), f_83566020 (sun_shadow_bodies_clip; 28,
// whole) with f_83566660 (18, whole, inlined). Test: hr/port/tests/sun_shadow_view_update/.
//
// sun_shadow_view_update (x0 the shadow module A, x1 the view element; the module's vtable 0x84c2ede0 slot +0x28, per
// frame and view). Nothing unless [A+8]+0xa40 == 1, +0x4e0 == 1, +0x19f8 bit 0 clear and A+0x360 bit (view & 31).
//  1. The camera: the view element's holder O = [V+0x5f0]. The view is [O+0x78] + 8 ([g_84cb5840] = &g_84ea1c80 when
//     null), or the attachment's [O+0x1f0] + 0x10 when O+0x8a & 0x21 and bit 1 (unless A+0x234 bit 3; a null
//     attachment falls back). The projection object is [attachment + 0x160] when O+0x8a & 0x21 and bit 1 and the
//     attachment is set (also with bit 3), else [O+0x80] ([g_84cb5848] = &g_84ea1bd0 when null); its 4x4 through
//     sead_persp_proj_inline_a (a hook).
//  2. F = [A+0x280] + 0x15d0 · (view < A+0x278 ? view : 0); f_807319e0 (F+0x398, clamp(F+0x250, 1, F+0x388)) (a hook);
//     A+0x364 bit (view & 31) = ([A+8]+0x1b98 == 1).
//  3. The override (A+0x370 bit 0, [A+0x378] and [A+0x380] non-null): when view == (int8) A+0x371, F+0x4a8 = 1 and,
//     unless [O+0x8e9] bit 3, pass_sun_shadow_alloc (F+0x398, 0, the clamped count, F+0x270) (a hook); when view ==
//     (int8) A+0x372, A+0x364 bit view is cleared; in either case the view and projection become A+0x430 / A+0x4d0.
//  4. The light direction d = (-0, -1, -0); with the light source [A+0x358]: L = its vfunc +0x58 (the source,
//     [g_84caa448], a static object built once under the guard g_84caa450) (a hook), then L's vfunc +0x88 (L,
//     &{view 3x4, its inverse 3x4 (unwritten when the determinant is 0: U, the port's are 0), projection 4x4},
//     view) (a hook), d = unit(L+0x1e0 [view < L+0x1d8 ? view : 0]), F+0x1528 = 1, f_80730cc0 (F+0x152c, &d).
//  5. Unless A+0x234 bit 1 (the splits are sun_shadow_split_update's): splits [F+0x330][0..n-1] from the config
//     (+0x1db8, +0x1dd8, +0x1df8, +0x1e18; past 4: +0x1db8 again) for n = F+0x250 (unclamped), then [n] = +0x1e38
//     (also for n <= 0: the store at the signed index).
//  6. a = |unit(-view row 2) · d| (the negation by fnmadd, picked by fcsel lt, which an unordered compare takes: a NaN dot's
//     fnmadd form); F+0x2d0 =
//     cfg+0x1e58 · (1 - a), F+0x2f0 = cfg+0x1e78 · a (A+0x234 bit 6: the two config values raw).
//  7. sun_shadow_cascade_ranges (F, view, projection) (shadow/sun_shadow_cascade_ranges.h).
//  8. The clip planes: for k = 0..3 with cfg+0x1a58 bit k, (unit(cfg plane k normal), its d) into
//     sun_shadow_bodies_clip; then each entry of A+0xf00 (count (int32) A+0xef8, 0x14 bytes each; an index at or past
//     the count reads entry 0) whose +0x10 bit 0 is set.
//  9. sun_shadow_record_refit for each record k < F+0x250 (shadow/sun_shadow_record_refit.h).
// 10. With cfg+0x600 == 1, P = [A+0x228] non-null and P+0x248 bit 0: P's record [P+0x1c8] + 0x14d0 · (view < P+0x1c0 ?
//     view : 0) gets d at +0xfc4 and 0 at +0xfd0.
//
// f_80730cc0 (x0 the fit state F+0x152c, x1 the light direction): n = unit(dir); the up vector u = unit(c),
// c = (n.y · 0 + n.z · -0, n.z + n.x · -0, n.x · 0 - n.y) (the cross product with (0, 0, -1) as the code computes it),
// unless |c| <= 9.09e-14, |c| < 2^-23 or |u · n| > 0.9999999 (g_83e60678), then u = (n.y + n.z · -0, n.z · 0 - n.x,
// n.x · 0 + n.y · -0) unnormalised; light_view_look_at (state view, &(0, 0, 0) ([g_84c9ddc0] = 0x83f04f90 in the
// image), dir (the unnormalised one), u); then the state's projection = the identity with -1 at [2][2] and +0x70 = 1.
//
// f_83566020 (F, plane): for each cascade k < F+0x250 (signed, from 1), the record (k < F+0x388 ? k : 0)'s body
// R+0x80 is clipped by -plane (f_83566660: all four components negated, then f_835671e0 (body, &-plane) (a hook)).
//
// Game state read (hr takes it from captures): the config words above, A+0x228 / 0x234 / 0x278 / 0x280 / 0x358 /
// 0x360 / 0x364 / 0x370..0x380 / 0x430 / 0x4d0 / 0xef8 / 0xf00, the view element's index and holder (O+0x78, +0x80,
// +0x8a, +0x1f0, +0x8e9, the camera / attachment matrices, the projection objects), the light source's results (L and
// its direction array) and F's fields the callees read (shadow/sun_shadow_cascade_ranges.h,
// shadow/sun_shadow_record_refit.h).
#pragma once

#include <cstddef>
#include <cstdint>

#include "port/shadow/depth_shadow_types.h"

namespace hr::port::shadow {

/// A matrix object: a 3x4 at +8 (the owner's [O+0x78]; [O+0x1f0] is read from its +8 as the same shape)
struct FocusMatrixObject {
    uint8_t unk_0[8] = {};
    float matrix[3][4] = {};              // +0x08
};
static_assert(offsetof(FocusMatrixObject, matrix) == 0x8);

/// The focus owner O (x2; the same fields as the local shadow's caster record: env::Frame::ShadowRecordLinks)
struct FocusOwner {
    uint8_t unk_0[0x78] = {};
    const FocusMatrixObject* transform = nullptr;   // +0x78
    const void* projection = nullptr;     // +0x80: the projection object (sun_shadow_view_update)
    uint8_t unk_88[2] = {};
    uint16_t flags = 0;                   // +0x8a: & 0x21 and bit 1: the attachment's matrix
    uint8_t unk_8c[0x1f0 - 0x8c] = {};
    const uint8_t* attachment = nullptr;  // +0x1f0: its 3x4 at +0x10 (its projection object at [+0x160]: the view
                                          // update)
    // Read by sun_shadow_view_update only (view_focus_smooth's callers may pass a shorter object):
    uint8_t unk_1f8[0x8e9 - 0x1f8] = {};
    uint8_t unk_8e9 = 0;                  // +0x8e9: bit 3: the view update's override does not allocate
};
static_assert(offsetof(FocusOwner, transform) == 0x78 && offsetof(FocusOwner, projection) == 0x80 &&
              offsetof(FocusOwner, flags) == 0x8a && offsetof(FocusOwner, attachment) == 0x1f0 &&
              offsetof(FocusOwner, unk_8e9) == 0x8e9);


/// The light the source's vfunc +0x58 returns (L): the per-view directions
struct ShadowLight {
    uint32_t direction_count = 0;         // +0x1d8 (ldr w): an index at or past it reads direction 0
    const float (*directions)[3] = nullptr;   // +0x1e0: 12 bytes each
};

/// The light's vfunc +0x88's x1 (the update's stack, sp+0x00..+0x9f)
struct LightViewArgs {
    float view[12] = {};                  // sp+0x00: the camera's 3x4
    float inverse[12] = {};               // sp+0x30: its inverse (B17); unwritten when the determinant is 0 (U)
    float projection[16] = {};            // sp+0x60: the camera's 4x4
};
static_assert(offsetof(LightViewArgs, inverse) == 0x30 && offsetof(LightViewArgs, projection) == 0x60);

/// A clip plane entry of the module (A+0xf00, 0x14 bytes each)
struct ShadowClipPlaneEntry {
    float plane[4] = {};                  // +0x00: passed as is (f_83566020 negates it)
    uint8_t enabled = 0;                  // +0x10: bit 0
    uint8_t unk_11[3] = {};
};
static_assert(sizeof(ShadowClipPlaneEntry) == 0x14);

/// A record of the light direction's receiver ([P+0x1c8] + 0x14d0 · view)
struct LightDirRecord {
    uint8_t unk_0[0xfc4] = {};
    float direction[3] = {};              // +0xfc4 (str x + str s): the update's d
    float unk_fd0 = 0;                    // +0xfd0: 0
    uint8_t unk_fd4[0x14d0 - 0xfd4] = {};
};
static_assert(offsetof(LightDirRecord, direction) == 0xfc4 && sizeof(LightDirRecord) == 0x14d0);

/// The light direction's receiver P ([A+0x228])
struct LightDirReceiver {
    uint32_t record_count = 0;            // +0x1c0
    LightDirRecord* records = nullptr;    // +0x1c8
    uint8_t flags = 0;                    // +0x248 (ldrb): bit 0: the direction is written
};

/// The view element (x1): its index and camera holder
struct SunShadowViewElement {
    uint8_t index = 0;                    // +0x08 (ldrb)
    const FocusOwner* holder = nullptr;   // +0x5f0: O (the projection object at O+0x80, the byte O+0x8e9)
};

/// The shadow module A: the fields the update reads and writes
struct SunShadowModuleView {
    const DepthShadowConfig* config = nullptr;   // +0x008
    LightDirReceiver* light_dir_receiver = nullptr;   // +0x228
    uint16_t flags = 0;                   // +0x234 (ldrh): bit 1 the splits are kept, bit 3 the camera is always
                                          // [O+0x78]'s, bit 6 the LiSPSM offsets raw
    uint32_t shadow_count = 0;            // +0x278
    SunShadowView* shadows = nullptr;     // +0x280 (0x15d0 each)
    int32_t camera_stride = 0;            // +0x288: the cascade cameras (gsys::SunShadowModule::BindCascadeCameras): compared
                                          // unsigned with the view, multiplied 32-bit by the cascade
    uint32_t camera_count = 0;            // +0x28c
    struct ShadowCascadeCamera* cameras = nullptr;   // +0x290 (0x68 each)
    int32_t projection_stride = 0;        // +0x298: the cascade projections, as the cameras
    uint32_t projection_count = 0;        // +0x29c
    struct ShadowCascadeProjection* projections = nullptr;   // +0x2a0 (0xf8 each)
    void* light_source = nullptr;         // +0x358: null: no light (d stays (-0, -1, -0))
    uint32_t view_enable = 0;             // +0x360: bit (view & 31)
    uint32_t view_mask = 0;               // +0x364: written: bit (view & 31) = cfg+0x1b98 == 1 (cleared by the override)
    uint8_t override_on = 0;              // +0x370: bit 0
    int8_t override_shadow = 0;           // +0x371 (ldrsb)
    int8_t override_view = 0;             // +0x372 (ldrsb)
    float split_offset = 0;               // +0x374: subtracted from the m8 splits when override_on bit 0
                                          // (libs gsys::CalcShadowCascadeWords)
    const void* override_a = nullptr;     // +0x378: non-null for the override
    const void* override_b = nullptr;     // +0x380: non-null for the override
    float override_camera[12] = {};       // +0x430: the override's view 3x4
    float override_projection[16] = {};   // +0x4d0: its 4x4
    int32_t clip_plane_count = 0;         // +0xef8 (ldr w; b.le, then unsigned per entry)
    const ShadowClipPlaneEntry* clip_planes = nullptr;   // +0xf00
};

/// The flag bits of SunShadowModuleView::flags read here
namespace ViewUpdateFlag {
constexpr uint16_t kKeepSplits = 1u << 1;
constexpr uint16_t kMainCamera = 1u << 3;
constexpr uint16_t kRawOffsets = 1u << 6;
}

// ---- hooks ----------------------------------------------------------------------------------------------------

/// sead_persp_proj_inline_a 0x8025b910 (x0 the projection object): its 4x4 (+0xc), updated first when dirty
const float* view_update_projection(const void* projection_object);
/// f_807319e0 (x0 F+0x398, w1 the clamped cascade count): the shadow target's descriptor sync (ported as
/// shadow/shadow_target_sync.h shadow_target_sync; an adapter maps this hook to it)
void view_update_target_sync(void* target, int32_t cascades);
/// pass_sun_shadow_alloc 0x80669460 (x0 F+0x398, x1 0, w2 the clamped cascade count, w3 F+0x270)
void view_update_target_alloc(void* target, const void* x1, int32_t cascades, uint32_t x3);
/// The light source's vfunc +0x58 (x0 the source, x1 [g_84caa448]; the guard g_84caa450 and the static object's
/// one-time construction (its vtable g_84caa458 + 0x10) are inside this hook's boundary): L
ShadowLight* view_update_light(void* light_source);
/// L's vfunc +0x88 (x0 L, x1 &args, w2 the view index); its result is not read. L's directions are read after it
void view_update_light_view(ShadowLight* light, LightViewArgs* args, uint32_t view);
/// f_835671e0 (x0 the record's body R+0x80, x1 the negated plane): the body clipped by the plane
void shadow_body_clip(ShadowBody* body, const float plane[4]);

// ---- the ports ------------------------------------------------------------------------------------------------

/// f_80730cc0 (x0 the fit state F+0x152c, x1 the light direction)
void sun_light_fit_set(CascadeFitState& state, const float dir[3]);
/// f_83566020 (x0 F, x1 the plane)
void sun_shadow_bodies_clip(SunShadowView& f, const float plane[4]);
/// sun_shadow_view_update 0x80731040 (x0 A, x1 V). `default_camera` is [g_84cb5840] (&g_84ea1c80, its 3x4 at +8),
/// `default_projection` [g_84cb5848] (&g_84ea1bd0)
void sun_shadow_view_update(SunShadowModuleView& a, const SunShadowViewElement& v,
                            const FocusMatrixObject* default_camera, const void* default_projection);

}  // namespace hr::port::shadow

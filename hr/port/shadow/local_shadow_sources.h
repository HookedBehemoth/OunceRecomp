// Verified bitwise 2026-11-27: every float operation on math/a64_arith.h / a64_fused.h in the code's operand order
// (NaN results A64's; the host gave 0xffc00000 where the engine gives the default NaN 0x7fc00000, 326 / 306 of 20000
// cases); tests/local_shadow_sources seeds 1..3, 20000 sources + 20000 bounds + 5000 rect + 20000 end cases: 0 differ.
// Verified against 0x800d9c5c..0x800d9c74, 0x831e65fc..0x831e68d4, 0x8049f830..0x8049f8b4, 0x8049fa68..0x8049fad4
// and 0x8049dd94..0x8049de54, 0x8049dfe0..0x8049e170 with their out-of-line blocks by line on 2026-11-27: 1 deviation
// fixed
//   light_caster_bounds_add: the min-store rule (b.le is taken on NaN; it said a NaN stores)
// The local depth shadow box's sources: what light_local_shadow_box / light_local_shadow_camera (light_camera.h)
// read as inputs. Spans: the bounds reset in actor_model_state_update 0x800d9c5c..0x800d9c74; the casters' bounds
// f_831e65d0 0x831e67d0..0x831e68cc (per model; the world-bounds update before it is the caller's input); the
// frustum bounds of light types 0xb / 0xc in light_local_shadow_update 0x8049f830..0x8049f8b4 / 0x8049fa68..; and
// the D / intensity / fade / min-depth section 0x8049dfe0..0x8049e170 with its out-of-line blocks (B207..B392,
// B409).
//
// Order in the frame: actor_model_state_update (per actor with a local shadow component) resets L+0x650.. to
// (FLT_MAX, −FLT_MAX) and calls f_831e65d0 on the actor's model unit's caster list ([[[actor+0x270]+8]+0x18]) and
// on each attachment's list ([[actor+0x270]+0x1d0]+0x28 + 0x28 j); then light_local_shadow_update per light: the
// frustum bounds for types 0xb / 0xc, the box (light_camera.cpp), then this file's section, then the camera.
//
// The box pad L+0x6c4 is AabbSizeOffset (config +0x40..+0x48 by f_82e73160; f_82e750f0 sets it at run time, caller
// U); light_local_shadow_box reads it. Config (game::gfx::LocalDepthShadowParam, f_82e73160): Length +0x5c → L+0x7b8
// (100.0 when IsDirBelow), LengthInDungeon +0x60 → L+0x7bc, IsDirBelow +0x8a → bit 7, IsDirLocalYInDungeon +0x8b →
// bit 11 (when !IsDirBelow), IsSetLengthInDungeon +0x92 → bit 13, EnabeAoFadeAboveCamera +0x84 → bit 24 (types 2 and
// 4), IsForceEnableDistanceFade +0x8e → bit 30, DistanceFadeStart +0x58 → L+0x82c, DistanceFadeEnd +0x54 → L+0x830.
#pragma once

#include <cstdint>

#include "port/shadow/local_shadow_frame_types.h"

namespace hr::port::shadow {

// ---- hooks ----------------------------------------------------------------------------------------------------

/// frustum_from_projection 0x80360a60 on a copy of the main camera record a3 (+8 0x40, +0x48 0x60, +0xa8 0x1c2
/// bytes into the 0x270-byte frustum F at sp+0x130) with near = a3+0x1c8, far = 30.0, fovy = a3+0x1d0, aspect =
/// a3+0x1d4; returns F+0x250..+0x264 (its world AABB). A pure engine function (no draws).
void frustum_from_projection_aabb(const uint8_t* camera_record, float near_z, float far_z, float fovy, float aspect,
                                  float out_min[3], float out_max[3]);

// ---- the port -------------------------------------------------------------------------------------------------

/// light_bounds_reset (actor_model_state_update 0x800d9c5c..0x800d9c74): L+0x650.. = (FLT_MAX ×3), L+0x65c.. =
/// (−FLT_MAX ×3). The same block copies the actor's rotation into L+0x5fc.. and the position (s8, s10, s9) into
/// L+0x6a4.. (0x800d9c4c..54; inputs here). Its writer, 0x800d8974..0x800d8a7c (gated on b[D+0x12a] bit 7, D =
/// x28; A = [D+0x18], the actor): (A+0x31c, A+0x320, A+0x324), the actor's world translation; when [[A+0x270]+8]
/// is a model unit and its model ([mu+0x18] for the default vfunc +0xf8 g_84cd9d58, else the vfunc's result) is
/// not null: the model's root position, x and z = the first and third word of [model+0x70]'s 16 bytes (or of
/// f_807e5bb0(model, sp+0x38) when [model+0x70] is null), y = fmadd(A+0x3bc − A+0x3c8, 0.5, the second word).
/// Game state (the actor's and its model's placement): take it from captures.
void light_bounds_reset(LocalShadowLight& light);

/// light_caster_bounds_add (f_831e65d0 0x831e67d0..0x831e68cc): one caster model into L+0x650... Per axis the
/// model's AABB, or its sphere's centre ± radius when the AABB's extent is more than the diameter; the y max gets
/// 0.1 when the result's y extent is under 1e-5. A min is stored when the light's is > it, a max when the light's
/// is < it (a NaN on either side stores neither).
void light_caster_bounds_add(LocalShadowLight& light, const CasterModelBounds& model);

/// light_caster_list_bounds (f_831e65d0 0x831e65fc..0x831e68d4): the models of one caster list in order (count
/// = w[list+0x20]; nothing when < 1). The world-bounds update per model (h[m+0x12] bit 9 with [m+0x60] == m+0x68:
/// vfunc +0x2e8 or its inline copy, the shapes' spheres merged) runs before each model's add and is the caller's:
/// `models` holds its results.
void light_caster_list_bounds(LocalShadowLight& light, const CasterModelBounds* models, int32_t count);

/// light_frustum_bounds (light_local_shadow_update 0x8049f830..0x8049f8b4, 0x8049fa68..0x8049fad4): light types
/// 0xb and 0xc take L+0x650.. from the main camera's frustum to 30.0 instead of their casters.
void light_frustum_bounds(LocalShadowLight& light, const uint8_t* camera_record);

/// light_local_shadow_sources (light_local_shadow_update 0x8049dfe0..0x8049e170 with B207..B392, B409): after the
/// box, per light: the distance fade L+0x7c8 (from the focus position's xz distance to the bounds' centre), D
/// (L+0x2a4: the sun's, the dungeon's z-efficiency one, −local y, the c34 / wind blends, M+0xac8, L+0x698 or
/// (−0, −1, −0)), the intensity L+0x7f8, the AO fade above the camera (bit 24, × L+0x7c8) and the min depth
/// (L+0x2a0). Runs only for lights whose box was updated (B16).
void light_local_shadow_sources(LocalShadowLight& light, LocalShadowLightWords& words,
                                const LocalShadowSourceFrame& frame);

}  // namespace hr::port::shadow

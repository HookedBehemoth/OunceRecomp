// Verified against 0x805100d0 .. 0x805108c8 by line on 2026-11-27: 0 deviations fixed
//
// Translation unit: 0x805100d0..0x805108c8, model_cascade_mask_build alone (511 instructions; the next function,
// 0x805108d0, is a member-pointer thunk, not read). Likely original unit (I): the model unit's shadow setup, with
// model_unit_actor_info_flags 0x80511b90 and model_instance_setup 0x805134c0 after it.
//
// Caller: model_instance_setup 0x805134c0 at 0x80515040, when [env+0xe20] bit 1 is set (env = [[[g_84c9e740]]+0x1e8]):
// q = [env+0xb30] (the shadow quality object), box = the unit's AABB from its vfunc +0x2f0 (unit, &box, 0) at
// 0x805139bc. model_shape_pass_bits_build reads the result (MaterialSetEntry::cascade_mask, cascade_mask_any) into
// each view entry's cast byte.
//
// Inputs (owner): q (game logic; sun_shadow_quality_reset 0x80ea27b0 sets cascade k's min extent / min ratio to
// (0.05, 0.02), (0.05, 0.04), (1.0, 1.0), (50.0, 0.16)); the unit's info flags and per-material shadow options (port:
// model_unit_actor_info_flags, model_instance_setup by option name, not ported); the box (port: the unit's vfunc
// +0x2f0); the shape items and their world spheres (port); the material set (port).
#pragma once

#include <cstdint>

#include "port/model/pass_bits_types.h"

namespace hr::port::model {

// ---- hooks (virtual calls) -----------------------------------------------------------------------------------------

/// [[unit]+0xc8](unit): the material count (w0), called again after each material
int32_t call_unit_material_count(PassUnit& unit);
/// [[unit]+0x238](unit, material, flag, view): bit 0 is flag `flag`'s state for the material in the view
/// (model_instance_setup calls it for flag 0 in every view, 0x805135b8; here for view 0 only). Meaning: I (flag 0: the
/// material casts the dynamic shadow in the view).
uint32_t call_unit_material_view_flag(PassUnit& unit, int32_t material, int32_t flag, int32_t view);
/// [[shape]+0x40](shape, out) when it is not kShapeSphereGetDefault: the shape's sphere (x, y, z, r) into out, which
/// the caller zeroed
void call_shape_sphere_get(uint64_t fn, PassShape& shape, float out[4]);

// ---- the function --------------------------------------------------------------------------------------------------

/// model_cascade_mask_build 0x805100d0 (q, unit, box = lo x, y, z, hi x, y, z). A far actor (UnitInfoFlag::kFarActor)
/// casts nothing unless kShadowQualityFarActors: every view's flags 0 and 1 are cleared. Otherwise cascade k is in
/// the model's mask when the box's largest extent is >= q.min_extent[k]; each material with a cast flag in view 0
/// takes that mask, narrowed by its shadow options: per shape (kModelShading with ShadowQualityFlag::kPerShape) cascade k
/// stays when, over the material's shapes, a diameter (or the union box's largest extent) is >= min_extent[k] or its
/// ratio to the model's extent is >= min_ratio[k]; kAllCascades all, kLastOnly the last, kNotLast not the last. A
/// material left with no cascade loses flag 0 in every view. The set's cascade_mask_any is the OR.
void model_cascade_mask_build(const ShadowQuality& q, PassUnit& unit, const float box[6]);

}  // namespace hr::port::model

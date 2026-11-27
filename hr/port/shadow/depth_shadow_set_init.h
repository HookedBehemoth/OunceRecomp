// Verified against 0x809cdb90 .. 0x809cdee8 by line on 2026-11-27: 0 deviations fixed
// The depth shadow set's init: f_809cdb90 0x809cdb90..0x809cdee8, whole (214 instructions). Its one caller is the
// shadow module's init f_809ccbc0 (0x809ccc14, when the config byte +0xa40 == 1), from job_list_build_b (the scene
// build): it runs once per module, not per frame.
//
// Translation unit: 0x809cda70..0x809ce560 (f_809cda70, this function, f_809cdef0, f_809cdf80, f_809ce060,
// f_809ce180: adjacent, the callees here; only this one is ported). Likely original unit (I): the depth shadow
// set's class (the "aglsdw" depth shadow parameters).
//
// It builds the set's two light parameter objects, allocates the per-view sun shadows and two companion arrays,
// copies the per-cascade reference-value thresholds and matrix calc types out of the config into the set (A+0x2a8 +
// 8k: the skip limits of cull_cpu_shapes' cascade tests), then sets up each sun shadow: its cascade arrays, its
// delegate, its cascade count (the config's, clamped to 1..record count), its cascade records' calc types and its
// splits and margins from the config.
#pragma once

#include <cstdint>

#include "port/shadow/depth_shadow_types.h"

namespace hr::port::shadow {

// ---- hooks ----------------------------------------------------------------------------------------------------

/// f_809cda70 (x0 = the object at set+0x88 / +0xd0, x1 = an empty 32-byte fixed string (sp+0x20), x2 / x3 = the name,
/// x4 = the set): a light parameter object named "light_name" / "light_type"
void depth_shadow_light_param_init(DepthShadowSet* set, uint32_t offset, const char* name);
/// f_809cdef0 (set+0x38, count, heap): allocates count sun shadows (0x15d0 each, sun_shadow_view_params_init each)
/// into shadows / shadow_count (only when count > 0)
void sun_shadow_views_alloc(DepthShadowSet* set, uint32_t count, void* heap);
/// f_809cdf80 (set+0x48, count, cascades, heap) and f_809ce060 (set+0x58, count, cascades, heap): the companion
/// arrays (meaning unknown)
void depth_shadow_array_48_alloc(DepthShadowSet* set, uint32_t count, uint32_t cascades, void* heap);
void depth_shadow_array_58_alloc(DepthShadowSet* set, uint32_t count, uint32_t cascades, void* heap);
/// f_809ce180 (F, &cascades, heap): F's split and margin arrays (cascades + 1 / cascades entries), its records, the
/// cascade parameter nodes ("Cascade Near[%d]" style names) and F+0x250 = cascades
void sun_shadow_view_arrays_init(SunShadowView* f, const int32_t* cascades, void* heap);

// ---- the function ---------------------------------------------------------------------------------------------

/// The engine's table g_84ca2d48 (-> 0x83f0f780: 0, 1, 2): a calc type into the record's
constexpr uint64_t kMatrixCalcTypeTable = 0x83f0f780u;
/// F's delegate (0x809cdd60..0x809cdd74)
constexpr uint64_t kCascadeDelegateVtable = 0x84c2ef48u;
constexpr uint64_t kCascadeJobCall = 0x80668820u;    // sun_shadow_cascade_job_call

/// f_809cdb90 (set = A+0x240, count = the view count, config = [A+8], module = A, heap)
void depth_shadow_set_init(DepthShadowSet& set, uint32_t count, const DepthShadowConfig& config, const void* module,
                           void* heap);

}  // namespace hr::port::shadow

// Verified against 0x8028f770..0x8028f970 by line on 2026-11-27: 0 deviations fixed
// Retired: the functions below are libs' gsys::SunShadow::DrawCascades and gsys::SunShadowTarget::EndCascade
// (gsys_SunShadowCascades.cpp; test hr/port/tests/sun_shadow_cascades/, LIBS=1); the declarations stay for
// sun_shadow_pass.cpp and local_shadow_entry.cpp until they move too.
// The sun shadow's cascade loop. Spans: pass_sun_shadow_cascade_caller 0x8028f770..0x8028f868 and
// sun_shadow_cascade_end 0x8028f870..0x8028f970 (f_8028f870), each whole; pass_sun_shadow_cascade 0x8028f980 (the
// cascade's target and viewport, 260 instructions) follows: shadow/sun_shadow_cascade_target.h.
//
// Translation unit: 0x8028f770..0x8028fd90 (the three adjacent functions). Likely original unit (I): the sun
// shadow's render target class (F+0x398: its depth array, "shadow_map_depth").
//
// Per cascade k (n = min(max(cascade count, 1), record count)): pass_sun_shadow_cascade sets the target to the
// cascade's layer with the cascade record's two sub-objects, then F's delegate is called with {k, F, holder} (for
// the sun shadow: sun_shadow_cascade_job_call, the cascade's render jobs), then sun_shadow_cascade_end pops the
// holder's target stack, issues a barrier when the target asks for one and, after the last layer, points the depth
// texture word at the array's view. With F+0x3e8 == 1 a final pass follows (f_835688b0, hook).
#pragma once

#include <cstdint>

#include "port/shadow/sun_shadow_cascade_target.h"
#include "port/shadow/sun_shadow_pass.h"
#include "port/shadow/types.h"

namespace hr::port::shadow {

// ---- hooks ----------------------------------------------------------------------------------------------------

/// The delegate's vtable slot 0 ([[D]](D, arg); sun_shadow_delegate_invoke for the sun shadow)
void call_cascade_delegate(uint64_t function, const CascadeDelegate* delegate, CascadeArg* arg);
/// f_835688b0 (F+0x398, holder): after the cascades when F+0x3e8 == 1 (1019 instructions): the variance shadow map
/// pass, in libs as gsys::SunShadowTarget::DrawVarianceShadowMap (an adapter maps this hook onto it)
void sun_shadow_cascades_finish(ShadowTarget* target, PassHolder* holder);
/// pass_set_rt_b (T, holder): the default target pop
void pass_set_rt_b(HolderTarget* target, PassHolder* holder);
/// [[T]+0x20](T) when not the default
void call_target_pop(uint64_t function, HolderTarget* target, PassHolder* holder);
/// nvnCommandBufferBarrier (cmd, bits)
void nvn_command_buffer_barrier(uint64_t cmd, uint32_t bits);

// ---- the functions --------------------------------------------------------------------------------------------

/// pass_sun_shadow_cascade_caller 0x8028f770 (F, holder)
void pass_sun_shadow_cascade_caller(SunShadowPass& f, PassHolder& holder, const CascadeEndConstants& constants);

/// sun_shadow_cascade_end 0x8028f870 (F+0x398, holder, k)
void sun_shadow_cascade_end(SunShadowPass& f, PassHolder& holder, int32_t cascade,
                            const CascadeEndConstants& constants);

}  // namespace hr::port::shadow

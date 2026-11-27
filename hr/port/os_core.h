// Verified against draw_deformable_model 0x80436d8c..0x80436da4 / 0x80437e38 by line on 2026-11-27: 0 deviations fixed
// The core index the engine computes inline wherever it picks a per-core slot (render_job_record 0x80085a88..0x80085ab4
// and 0x80086f50 / 0x80086f58, draw_deformable_model 0x80436d8c..0x80436da4 and 0x80437e38, the sun shadow's copies in
// shadow/sun_shadow_pass.cpp): os_get_tls_value on the slot w[[g_84ca78d0]] (w[0x84e9f7ac]), minus 1 (sub w0, w0, #1:
// 32 bits); a value of 0 takes nn::os::GetCurrentCoreNumber 0x83c61f60 instead, unadjusted.
#pragma once

#include <cstdint>

namespace hr::port {

/// HOOK os_get_tls_value (nn::os::GetTlsValue; called at 0x83c61cf0 or 0x851095f0 depending on the caller's unit): the calling thread's value in the slot (also declared in
/// instance_lod.h)
uint64_t hook_os_get_tls_value(uint32_t slot);
/// HOOK nn::os::GetCurrentCoreNumber 0x83c61f60
int32_t hook_os_get_current_core_number();

/// The core index: the TLS value - 1, or the core number when it is 0 (w0, 32 bits)
inline uint32_t os_core_index(uint32_t tls_slot) {
    const uint64_t v = hook_os_get_tls_value(tls_slot);                 // bl os_get_tls_value; cbz x0
    if (v == 0) return (uint32_t)hook_os_get_current_core_number();     // bl GetCurrentCoreNumber
    return (uint32_t)v - 1u;                                            // sub w0, w0, #1
}

}  // namespace hr::port

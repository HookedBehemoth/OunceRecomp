// Verified against pass_sun_shadow_cascade 0x8028f980..0x8028fd90 by line on 2026-11-27: 0 deviations fixed
//
// pass_sun_shadow_cascade 0x8028f980 (260 instructions, 0x8028f980..0x8028fd90, whole): the sun shadow target's
// cascade setup (x0 = the target T = F+0x398, holder, cascade k, the cascade record's +0x618 and +0x620 float
// pairs, w5 = 1 from the cascade caller).
//
//   1. T+0x750 bit 1: reallocate the depth array (f_806546a0 (T+0x5e8) at least h[T+0x62c] layers, f_83567ef0,
//      the two dta blocks +0x3e0 / +0x4e0 freed, pass_sun_shadow_alloc) and clear the bit.
//   2. The layer and slice: with T+0x750 bit 2 and b[T+0x752] = n != 0, layer = k % n and slice = k / n (sdiv);
//      else layer = k and slice = 0. A change sets T+0x6b8 bit 1 (layer) / bit 0 (slice).
//   3. The view size width / (slice + 1), height / (slice + 1) and its bounds (T+0x6f0..+0x704); T+0x708..+0x747
//      cleared, T+0x748 = &T+0x5e0.
//   4. The viewport object (the bounds, swapped for the device rotation 1 or 2; left at {FLT_MAX, -FLT_MAX} for a
//      rotation above 5) to draw_viewport_scissor; when T+0x130 == 1, the scissor rectangle from the record's
//      offset / scale (floor / ceil, widened by T+0x1d0, clamped to the view) to f_8098dc60.
//   5. pass_rt_setup (T+0x6e8, holder, viewport, clear = w5 bit 0 ? 0x100 : 0 twice, the clear values all 1.0).
//
// The draws and the target's GPU objects stay hooks (the engine's graphics calls).
#pragma once

#include <cstdint>

#include "port/shadow/sun_shadow_pass.h"
#include "port/shadow/types.h"

namespace hr::port::shadow {

/// The viewport object on the stack (x29-0x38 / sp+0x10: vtable [g_84ca9cf0]+0x10)
struct ShadowViewport {
    uint64_t vtable = 0;         // +0x00: [g_84ca9cf0] + 0x10
    float x0 = 0, y0 = 0;        // +0x08
    float x1 = 0, y1 = 0;        // +0x10
    int32_t rotation = 0;        // +0x18: [g_84cb4c38]
    float depth_near = 0;        // +0x1c: 0.0
    float depth_far = 0;         // +0x20: 1.0
};

/// pass_rt_setup's clear values (sp+0x10..+0x97: 33 words of 1.0, then 0)
struct ShadowClearValues {
    float values[33] = {};
    uint32_t unk_84 = 0;
};

constexpr uint32_t kCascadeClearFlags = 0x100;   // w5 bit 0: pass_rt_setup's x3 / x4

// ---- hooks ----------------------------------------------------------------------------------------------------

/// [g_84ca9cf0]: the viewport class's vtable base (+0x10 stored)
uint64_t shadow_viewport_vtable_base();
/// [g_84cb4c38]: the device rotation (0..5 known)
int32_t shadow_device_rotation();
/// The engine address of T + offset (T+0x5e0 into T+0x748)
uint64_t shadow_target_address(ShadowTarget* target, uint64_t offset);
/// f_806546a0 (T+0x5e8): the layer count the array needs
int32_t shadow_target_needed_layers(ShadowTarget* target);
/// f_83567ef0 (T): the target's release before reallocation
void shadow_target_release(ShadowTarget* target);
/// dta_free ([g_84ca9c68], block)
void shadow_dta_free(void* block);
/// draw_viewport_scissor (&vp, holder, T+0x6e8)
void shadow_draw_viewport_scissor(const ShadowViewport& vp, PassHolder* holder, ShadowTarget* target);
/// f_8098dc60 (&rect, holder, T+0x6e8): the scissor rectangle
void shadow_draw_scissor(const ShadowViewport& rect, PassHolder* holder, ShadowTarget* target);
/// pass_rt_setup 0x8028f500 (T+0x6e8, holder, &vp, clear, clear, &values)
void shadow_pass_rt_setup(ShadowTarget* target, PassHolder* holder, const ShadowViewport& vp, uint32_t clear_a,
                          uint32_t clear_b, const ShadowClearValues& values);

// ---- the port -------------------------------------------------------------------------------------------------

/// fmaxnm s, s (FPCR = 0): a quiet NaN loses to a number, a signalling NaN gives itself quieted, max(-0, +0) = +0
float fmaxnm_a64(float a, float b);

/// The record's scissor rectangle (0x8028fb54..0x8028fc40): x0 / y0 = max(floor(view · offset - margin), 0),
/// x1 / y1 = x0 + min(view, ceil(view · scale + 2 margin)), each pair ordered
struct ScissorRect {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
ScissorRect cascade_scissor_rect(float view_width, float view_height, float margin, const float offset[2],
                                 const float scale[2]);

/// pass_sun_shadow_cascade 0x8028f980
void pass_sun_shadow_cascade(ShadowTarget* target, PassHolder* holder, int32_t cascade, const uint8_t* record_618,
                             const uint8_t* record_620, uint32_t one);

}  // namespace hr::port::shadow

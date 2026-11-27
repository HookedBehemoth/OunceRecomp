// Verified against 0x80255be0..0x802564a4, 0x80258f0c..0x8025946c with 0x8025a414.., 0x8025aec0, 0x8025b05c..
// 0x8025b098, 0x8025b5d0 by line on 2026-11-27: 0 deviations fixed in the header (see local_shadow_entry.cpp)
// The local depth shadow pass's entry and end: pass_local_shadow (0x80255be0, from f_8065fe30 and
// pass_scene_pipeline 0x806627f4) around its light loop (local_shadow_pass.h). Spans: the entry 0x80255be0..
// 0x802564a4 (B0..B35: the gates, the pass list views, the mutex, the three target objects and the frame buffer,
// the light list walk) and the end B467..B484 with B677..B679, B804, B822..B825, B884 (0x80258f0c..0x8025946c: the
// scissor / viewport, the render targets, the vfx draw, the frame buffer pop, the post pass, the barrier and the
// releases).
//
// The draw order: per pass list entry the casters' view gets the pass's +0xe8 word and its system texture table;
// then under M+0xa68 the mask target's frame buffer is set up; each light of [M+0xab0] in list order runs
// local_shadow_light (its depth map, then the resolve onto the mask); then the frame buffer's scissor / viewport
// (by the device rotation), its render targets, the vfx draw when the vfx system has emitters in group 0x4000, the
// frame buffer pop, f_831e5990 when a6 bit 0 and M+0xc0c bit 15, and a barrier.
#pragma once

#include <cstdint>

#include "port/shadow/local_shadow_frame_types.h"
#include "port/shadow/local_shadow_pass.h"

namespace hr::port::shadow {

/// The pass's inputs besides M and the holder (a2..a6 and the globals it reads)
struct LocalShadowEntryInputs {
    bool renderer_present = false;   // [a3+0xd08] != 0
    uint8_t renderer_state = 0;      // b[[a3+0xd08]+0x248]: the pass runs only when 1
    int32_t renderer_variant = 0;    // w[[a3+0xd08]+0x268] (sp+0x24): 1 selects the second mask (a2+0xc8) and
                                     // record (+0xa18 / +0x480); meaning U
    ViewElement* view = nullptr;     // a2: the pass's view element (+8 the view index)
    uint64_t view_e8 = 0;            // [a2+0xe8]: copied into each pass list view (meaning U)
    uint32_t call_flags = 0;         // a6 (sp+0xc): bit 0 allows the post pass
    LocalShadowTargetWords target;   // the mask target's size words (sp+0x448..)
    int32_t rotation = 0;            // w[[g_84cb4c38]]: the device rotation (0..5)
    uint32_t graphics_unk_9cc = 0;   // w[[[g_84ca2d60]]+0x9cc]: bit 1: barrier 0x192, else 0x92
};

// ---- hooks ----------------------------------------------------------------------------------------------------

/// The pass list view's +0xe8 = value and b[+0x318] &= 0xfe (0x80255c7c..0x80255c88; meaning U)
void pass_list_view_take_e8(ViewElement* view, uint64_t value);
/// os_lock_mutex / os_unlock_mutex (M+0xa68)
void local_shadow_mutex_lock(LocalShadowManager& m);
void local_shadow_mutex_unlock(LocalShadowManager& m);
/// 0x80255cc4..0x80256044: target objects 1 (sp+0x400, vtable [g_84ca9c78]+0x10, copied from [a2+0x48]) and 2
/// (sp+0x2f8, [g_84ca9c80]+0x10, from the view's DepthBufferEx [[a3+0x1b70]+0x10] + 0x53d8 v (+0xa18 when
/// renderer_variant is 1) + 0x2e0): the copies, the descriptor reference counts ([[g_84ca2d60]]+0x9f8, register on
/// 0 → "countup"), the ldset 4 / 2 / 1 flag words and each object's setup vcall [[obj]+0x10]. Fills `target`.
void local_shadow_targets_setup(const LocalShadowEntryInputs& in, LocalShadowTargetWords& target);
/// 0x80256044..0x802564a4 less the size words: the frame buffer object sp+0x290 (vtable [g_84ca9c70]+0x10; colour
/// slot 0 = target object 1, the others 0, depth sp+0x2f0), object 3 (sp+0x198, the mask texture info from a2+0xc0
/// or +0xc8 by renderer_variant), f_802b6720(sp+0x198, w, h), the descriptor swap of sp+0x200 and the ldset 1
/// (sp+0x284). Object 3's size words are the resolve's ResolveTargetSize (local_shadow_resolve_target_begin).
void local_shadow_frame_buffer_setup(const LocalShadowEntryInputs& in, const LocalShadowFrameRect& rect);
/// nvnCommandBufferSetScissor / SetViewport (cmd, x, y, w, h) and SetDepthRange (cmd, 0, 1)
void nvn_command_buffer_set_scissor(uint64_t cmd, int32_t x, int32_t y, uint32_t w, uint32_t h);
void nvn_command_buffer_set_viewport(uint64_t cmd, int32_t x, int32_t y, uint32_t w, uint32_t h);
void nvn_command_buffer_set_depth_range(uint64_t cmd, float near_z, float far_z);
/// f_802aa8f0 (holder, fb, name, w3): the frame buffer's debug label. The name is g_84c9dad0: colour slot 0 is
/// target object 1, so the "Empty" case (no colour slot, no depth) is not taken. No draw.
void local_shadow_frame_buffer_label(PassHolder& holder);
/// draw_set_render_targets (fb, holder, 0, 0)
void local_shadow_set_render_targets(PassHolder& holder);
/// The vfx gate (0x8025918c..0x802591dc): b[[g_84ca2bc8]+0x13ed] bit 6 and vfx_group_has_emitters(
/// [sys+0x1030], 0, 0x4000) or (…, f_8007f690(sys+0x1030), 0x4000). Engine state.
bool local_shadow_vfx_pending();
/// B506..: vfx_core_texture_set (the core from os_get_tls_value([g_84ca78d0]) − 1 or GetCurrentCoreNumber, the
/// DepthBufferEx's descriptor +0x348), the info block at sp+0xde0 from [a2+0x18] (+0x480 when renderer_variant is
/// 1), and draw_method_dispatch (sys, holder, [a2+0x5f8]+0x78, [[a2+0x5f8]+0xf8], 0x4000, info, 1, …).
void local_shadow_vfx_draw(const LocalShadowEntryInputs& in, PassHolder& holder, const LocalShadowFrameRect& rect);
/// [[fb]+0x28](fb, holder): the frame buffer pop
void local_shadow_frame_buffer_pop(PassHolder& holder);
/// B826..B829: the viewport object sp+0xde0 (vtable [g_84ca9cf0]+0x10, the rotation, the rect (0 / W by fcsel,
/// fmaxnm H)), draw_viewport_scissor, f_809ebaf0(fb, holder, vp, 0), f_831e5990(M, holder, a2, M+8, object 3,
/// a3+0x1568) and the frame buffer pop. Meaning U.
void local_shadow_post_pass(LocalShadowManager& m, PassHolder& holder, const LocalShadowEntryInputs& in);
/// B485..: the release of the sampler / descriptor ids the objects hold (sp+0x28a under [g]+0xbd8, sp+0x200,
/// sp+0x368, sp+0x470 under [g]+0x9d0) and the vtable resets. No draw.
void local_shadow_targets_release();

// ---- the port -------------------------------------------------------------------------------------------------

/// local_shadow_frame_rect (0x80256044..0x80256140): the frame buffer's virtual size and viewport from the mask
/// target: w = max(width >> mip, 1); h = max(kind == 3 ? height : 1, height >> mip); viewport (0, 0, w, h).
LocalShadowFrameRect local_shadow_frame_rect(const LocalShadowTargetWords& target);

/// local_shadow_end_viewport (B467..B479, B677..B679, B804, B822..B825, B884: 0x80258f0c..0x8025905c): the
/// scissor / viewport rectangle (x, y, w, h) from the virtual size and the viewport by the device rotation.
struct EndViewport {
    int32_t x = 0, y = 0;
    uint32_t w = 0, h = 0;
};
EndViewport local_shadow_end_viewport(const LocalShadowFrameRect& rect, int32_t rotation);

/// pass_local_shadow (0x80255be0): returns at once unless [a3+0xd08] is set with +0x248 == 1 and M+0xc0c bit 17 is
/// clear; otherwise the pass list views, the targets, local_shadow_light per light list entry in order, and the end
/// (scissor / viewport / depth range, render targets, vfx, pop, post pass, barrier, releases, unlock).
void pass_local_shadow(LocalShadowManager& m, PassHolder& holder, const LocalShadowEntryInputs& in,
                       const LocalShadowMainCamera& cam, const LocalShadowPassConstants& constants);

}  // namespace hr::port::shadow

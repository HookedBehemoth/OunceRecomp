// Verified against 0x80255be0..0x802564a4 (local_shadow_frame_rect 0x80256044..0x80256140), the end 0x80258f0c..
// 0x8025946c with B677/B679 0x8025a414.., B804 0x8025aec0, B822..B825 0x8025b05c..0x8025b098, B884 0x8025b5d0 by
// line on 2026-11-27: 2 deviations fixed (differential test: hr/port/tests/local_shadow_sources/)
//   local_shadow_frame_rect: lsr by a register shifts by the amount mod 32 (mip_shift & 31; was UB from 32)
//   local_shadow_end_viewport B804: b.le is taken on NaN (a NaN W takes x0 = W, x1 = 0)
// See local_shadow_entry.h. Compiled with -ffp-contract=off: every fused operation is an std::fma.
#include "port/shadow/local_shadow_entry.h"

#include <cfloat>
#include <cmath>
#include <cstdint>

#include "port/shadow/sun_shadow_cascades.h"

namespace hr::port::shadow {

namespace {

/// A64 FMAXNM (a NaN operand yields the other; +0 is above −0)
float fmaxnm(float a, float b) {
    if (std::isnan(a)) return b;
    if (std::isnan(b)) return a;
    if (a == 0.0f && b == 0.0f) return std::signbit(a) ? b : a;
    return a > b ? a : b;
}

/// A64 FCVTZS (32-bit): toward zero, saturating, NaN → 0
int32_t fcvtzs32(float x) {
    if (std::isnan(x)) return 0;
    if (x >= 2147483648.0f) return INT32_MAX;
    if (x <= -2147483648.0f) return INT32_MIN;
    return static_cast<int32_t>(x);
}

/// A64 FCVTZU (32-bit): toward zero, saturating, NaN and negatives → 0
uint32_t fcvtzu32(float x) {
    if (std::isnan(x) || x <= 0.0f) return 0;
    if (x >= 4294967296.0f) return UINT32_MAX;
    return static_cast<uint32_t>(x);
}

}  // namespace

// ---- 0x80256044..0x80256140: the frame buffer's size words ---------------------------------------------------------

LocalShadowFrameRect local_shadow_frame_rect(const LocalShadowTargetWords& target) {
    const uint32_t shift = target.mip_shift & 31u;                  // lsr (register): the amount mod 32
    uint32_t w = static_cast<uint32_t>(target.width) >> shift;
    w = w > 1 ? w : 1;                                               // csinc hi
    const uint32_t h_floor = target.kind == 3 ? target.height : 1u;  // csinc eq
    const uint32_t h_shift = static_cast<uint32_t>(target.height) >> shift;
    const uint32_t h = h_floor > h_shift ? h_floor : h_shift;        // csel hi
    LocalShadowFrameRect rect;
    rect.virtual_width = static_cast<float>(w);                      // ucvtf: sp+0x298, +0x2a8
    rect.virtual_height = static_cast<float>(h);                     // sp+0x29c, +0x2ac
    rect.viewport[0] = 0.0f;                                         // sp+0x2a0 (str xzr)
    rect.viewport[1] = 0.0f;
    rect.viewport[2] = rect.virtual_width;
    rect.viewport[3] = rect.virtual_height;
    return rect;
}

// ---- B467..B479: the end's scissor / viewport ---------------------------------------------------------------------

EndViewport local_shadow_end_viewport(const LocalShadowFrameRect& rect, int32_t rotation) {
    const float W = rect.virtual_width;
    const float H = rect.virtual_height;
    float x0, y0, x1, y1;                                            // s2, s3 (x9), s0, s1 at B470
    if (rotation == 0 || static_cast<uint32_t>(rotation - 3) < 3) {  // B468
        if (!(W > 0.0f)) {                                           // b.le B804 (taken on NaN)
            x0 = W;
            x1 = 0.0f;
        } else {
            x0 = 0.0f;
            x1 = W;
        }
        y0 = H > 0.0f ? 0.0f : H;                                    // B469: fcsel gt
        y1 = fmaxnm(H, 0.0f);
    } else if (static_cast<uint32_t>(rotation - 1) < 2) {            // B679
        x0 = H > 0.0f ? 0.0f : H;
        x1 = fmaxnm(H, 0.0f);
        y0 = W > 0.0f ? 0.0f : W;                                    // B469 with s1 = W
        y1 = fmaxnm(W, 0.0f);
    } else {                                                         // B884
        x0 = FLT_MAX;
        y0 = FLT_MAX;
        x1 = -FLT_MAX;
        y1 = -FLT_MAX;
    }
    float a4, a5;                                                    // s4, s5 (the origin terms)
    switch (rotation) {
    case 1: a4 = H - x1; a5 = y0; break;                             // B822
    case 2: a5 = W - y1; a4 = x0; break;                             // B473
    case 3: a5 = W - x1; a4 = H - y1; break;                         // B823
    case 4: a5 = W - x1; a4 = y0; break;                             // B824
    case 5: a4 = H - y1; a5 = x0; break;                             // B825, B478
    default: a4 = y0; a5 = x0; break;                                // B477, B478
    }
    const float rw = x1 - x0;                                        // B479
    const float rh = y1 - y0;
    const bool swapped = static_cast<uint32_t>(rotation - 1) < 2;    // fcsel lo
    const float a2 = swapped ? rw : rh;
    const float a0 = swapped ? rh : rw;
    const float vx0 = rect.viewport[0], vy0 = rect.viewport[1];
    const float vx1 = rect.viewport[2], vy1 = rect.viewport[3];
    const float dy = vy1 - vy0;                                      // s20
    const float dx = vx1 - vx0;                                      // s16
    const float top = std::fma(vy0, -2.0f, vy1);                     // s3
    float s1 = dy * a2;
    float s2 = dy * a4;
    float s5 = dx * a5;
    float s0 = dx * a0;
    s2 = s2 / H;
    s5 = s5 / W;
    s1 = s1 / H;
    s2 = top - s2;
    s5 = s5 + vx0;
    s0 = s0 / W;
    s1 = s2 - s1;
    const float x_trunc = static_cast<float>(fcvtzs32(s5));         // fcvtzs s3, s5; scvtf
    s0 = s5 + s0;
    EndViewport out;
    out.x = fcvtzs32(s5);
    out.y = fcvtzs32(s1);
    const float y_trunc = static_cast<float>(fcvtzs32(s1));
    out.w = fcvtzu32(s0 - x_trunc);
    out.h = fcvtzu32(s2 - y_trunc);
    return out;
}

// ---- 0x80255be0..0x802564a4 and B467..: the pass -------------------------------------------------------------------

void pass_local_shadow(LocalShadowManager& m, PassHolder& holder, const LocalShadowEntryInputs& in,
                       const LocalShadowMainCamera& cam, const LocalShadowPassConstants& constants) {
    // ---- B0..B2: the gates ----
    if (!in.renderer_present) return;                                // B505
    if (in.renderer_state != 1) return;
    if (m.flags & LocalManagerFlag::kOff) return;

    // ---- B3..B8: the pass list views (ldrsw count; a count ≤ 0 other than 0 is U: the loop counts 16 n down) ----
    const int32_t list_count = static_cast<int32_t>(m.pass_list_count);
    for (int32_t i = 0; i < list_count; ++i) {
        ViewElement* view = m.pass_list[i].view;
        if (!(view->view_flags & ViewFlag::kKeepTextures)) pass_list_view_take_e8(view, in.view_e8);   // B6
        system_texture_table_write(view, 0);                         // B7
    }

    // ---- B9..B35: the mutex, the targets, the frame buffer ----
    local_shadow_mutex_lock(m);
    LocalShadowTargetWords target = in.target;
    local_shadow_targets_setup(in, target);
    const LocalShadowFrameRect rect = local_shadow_frame_rect(target);
    local_shadow_frame_buffer_setup(in, rect);

    // ---- the light list in order (each entry's light; local_shadow_pass.cpp) ----
    for (int32_t i = 0; i < m.light_count; ++i) local_shadow_light(m, *m.lights[i], holder, cam, constants);

    // ---- B467..B479: scissor, viewport, depth range ----
    const EndViewport vp = local_shadow_end_viewport(rect, in.rotation);
    nvn_command_buffer_set_scissor(holder.command_buffer, vp.x, vp.y, vp.w, vp.h);
    nvn_command_buffer_set_viewport(holder.command_buffer, vp.x, vp.y, vp.w, vp.h);
    nvn_command_buffer_set_depth_range(holder.command_buffer, 0.0f, 1.0f);

    // ---- 0x802590a0..0x802591dc: the label, the render targets, the vfx draw ----
    local_shadow_frame_buffer_label(holder);
    local_shadow_set_render_targets(holder);
    if (local_shadow_vfx_pending()) local_shadow_vfx_draw(in, holder, rect);   // B506

    // ---- B482..B484: the pop, the post pass, the barrier ----
    local_shadow_frame_buffer_pop(holder);
    if ((in.call_flags & 1) && (m.flags & LocalManagerFlag::kPostPass)) local_shadow_post_pass(m, holder, in);   // B826
    nvn_command_buffer_barrier(holder.command_buffer, (in.graphics_unk_9cc & 2) ? 0x192u : 0x92u);

    // ---- B485..: the releases, the unlock ----
    local_shadow_targets_release();
    local_shadow_mutex_unlock(m);
}

}  // namespace hr::port::shadow

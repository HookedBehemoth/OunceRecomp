// f_835688b0 (1019 instructions, whole); verified by line on 2026-11-27 (see the header)
#include "port/shadow/sun_shadow_vsm_pass.h"

#include "port/math/a64_arith.h"

#include <bit>
#include <cmath>

namespace hr::port::shadow {

namespace {

constexpr uint16_t kTypeArray2D = 4;
constexpr uint32_t kBarrierBits = 2;      // f_809ebc00's x2 = &{2 (64-bit)}

/// The slot cSlice is written through: 1 when the program has more than one, else 0 (cmp #1; cset hi)
uint32_t slice_slot(const VsmProgram& p) { return p.uniform_count > 1u ? 1u : 0u; }

/// One pass's program: bind, the sync, cInvTexSize (when given), the sync again, cSlice, commit
void pass_program(VsmProgram& p, const float* inv_tex_size, float slice, VsmPassHooks& h) {
    h.bind_program(p);
    if (p.sync != 0) h.sync_program(p);                                         // ldapr; cbnz
    if (inv_tex_size != nullptr) {
        if (p.slots[0].location != -1) h.set_uniform(p, 0, 4, inv_tex_size);    // cmn #1; b.eq
        if (p.sync != 0) h.sync_program(p);
    }
    const uint32_t s = slice_slot(p);
    if (p.slots[s].location != -1) h.set_uniform(p, s, 1, &slice);
    h.commit_program(p);
}

/// The variation set's entry k, entry 0 at or past the count (cmp; csel lo; umaddl 0x170)
VsmProgram& variation(VsmProgramSet& set, uint32_t k) {
    return set.variations[k < set.count ? k : 0u];
}

}  // namespace

void sun_shadow_vsm_pass(ShadowTarget& t, const VsmPassInput& in, VsmPassHooks& h) {
    // 0x835688dc..0x8356895c: the "vsm" target
    const ShadowDepthArray* depth = t.depth_array;                               // [x0+0x1e0]
    const int32_t needed = h.layer_count(depth);
    const int32_t have = depth->depth;                                           // ldrh +0x44
    const int32_t layers = needed > have ? needed : have;                        // csel gt
    VsmTargetDesc d;
    d.name = "vsm";
    d.format = 0x27;
    d.type = t.depth_array->type;                                                // ldrh [[x24+0x1e0], #0x4a] (re-read)
    d.width = t.width;
    d.height = t.height;
    d.depth = layers;
    d.mips = 1;
    const uint16_t type = (uint16_t)d.type;
    h.ensure_target(t, t.unk_110, d);
    h.make_view(t);
    t.sampled_view = &t.vsm_view;                                                // str x22, [x24, #0x1d8]

    // 0x83568970..0x835689cc: the temporary
    VsmTargetDesc temp_desc;
    temp_desc.name = "vsm_temp";
    temp_desc.format = 0x27;
    temp_desc.type = 1;
    temp_desc.width = t.width;
    temp_desc.height = t.height;
    temp_desc.depth = 1;
    temp_desc.mips = 1;
    void* const temp = h.alloc_temp(temp_desc, 1u & ~(uint32_t)t.unk_110);       // bic w3, w23, w8
    t.flags_750 = (uint8_t)((t.flags_750 & 0xfe) | t.unk_110);                   // 0x835689d0..0x835689ec

    // 0x83568b38..0x83568be4: the draw state; the framebuffer and viewport words
    const int32_t w = t.width, hh = t.height;                                    // re-read +0x70 / +0x90
    const float fw = (float)w, fh = (float)hh;                                   // scvtf s9 / s10
    VsmFramebuffer fb;
    fb.width = fw;
    fb.height = fh;
    fb.min_x = (float)(w < 0 ? w : 0);                                           // and w, w, asr #31; scvtf
    fb.min_y = (float)(hh < 0 ? hh : 0);
    fb.max_x = (float)(uint32_t)(w < 0 ? 0 : w);                                 // bic; ucvtf
    fb.max_y = (float)(uint32_t)(hh < 0 ? 0 : hh);
    h.set_draw_state();
    VsmViewport vp;
    vp.rect[0] = vp.rect[1] = std::bit_cast<float>(0x7f7fffffu);
    vp.rect[2] = vp.rect[3] = std::bit_cast<float>(0xff7fffffu);
    vp.mode = in.viewport_mode;
    vp.min_depth = 0.0f;
    vp.max_depth = 1.0f;
    const uint32_t mode = in.viewport_mode;
    float x0, x1, ys;                                                            // s8, s11, s0
    bool set = true;
    if (mode == 0 || mode - 3 < 3) {                                             // cbnz; sub #3; cmp #3; b.lo
        if (w <= 0) { x0 = fw; x1 = 0.0f; } else { x0 = 0.0f; x1 = fw; }         // B70 / B1
        ys = fh;
    } else if (mode - 1 < 2) {                                                   // B62 / B63
        x0 = fb.min_y; x1 = fb.max_y; ys = fw;
    } else {
        set = false; x0 = x1 = ys = 0.0f;
    }
    if (set) {                                                                   // B2
        vp.rect[0] = x0;
        vp.rect[1] = ys > 0.0f ? 0.0f : ys;                                      // fcsel gt
        vp.rect[2] = x1;
        vp.rect[3] = std::fmax(ys, 0.0f);                                        // fmaxnm (ys is an int
                                                                                 // converted: never NaN or -0)
    }
    h.set_viewport(vp, fb);                                                      // B3
    h.bind_quad_geometry();

    if ((uint32_t)layers == 0) {                                                 // ldr w8, [sp, #0x1c]; cbnz
        if (temp != nullptr) h.free_temp(temp);                                  // B4 / B5
        h.finish(t);
        return;
    }

    // B7: the uniforms' constants and the variations
    const float inv_w = a64::fdiv(1.0f, fw);                                               // fdiv s8, s0, s9
    const float aspect = a64::fdiv(fh, fw);                                              // fdiv s9, s10, s9
    const float inv_h = a64::fdiv(1.0f, fh);                                               // fdiv s10, s0, s10
    const bool array = type == kTypeArray2D;                                     // cmp w19, #4
    const uint32_t blur_h = array ? 2u : 1u;                                     // cinc eq
    const uint32_t blur_v = array ? 4u : 3u;
    VsmTargetView tv;                                                            // sp+0x2d8: +0xd8 = 0xff, +0xdc = 0
    static constexpr uint8_t kViewMoments[3] = {0, 0, 0};                        // strh wzr / strb wzr +0xdc / +0xde
    static constexpr uint8_t kViewBlur[3] = {1, 1, 0};                           // strh 0x101 / strb wzr

    for (uint32_t k = 0; k != (uint32_t)layers; k++) {
        const float slice = (float)k;                                            // ucvtf s11, w28

        // pass 1: moments, depth array layer k -> vsm layer k
        VsmProgramSet& set1 = *in.programs;
        VsmProgram& p1 = array ? *set1.variations : *set1.base;            // ldr x23, [P, #0x20 / #0x10]
        pass_program(p1, nullptr, slice, h);
        h.bind_texture(p1, t.depth_array, kViewMoments);
        tv.texture = t.vsm_target;                                               // [x25+0x2e0]
        tv.dirty |= 4;                                                           // ldset w26 (4)
        if (k != tv.layer) { tv.dirty |= 2; tv.layer = (uint16_t)k; }            // B40
        if (tv.slice != 0) { tv.dirty |= 1; tv.slice = 0; }                      // B43
        h.set_target(tv, vp, fb);
        h.draw_fullscreen();
        h.end_target();
        h.texture_barrier(t.vsm_target, kBarrierBits);                           // [x21]

        // pass 2: horizontal blur, vsm -> the temporary
        VsmProgram& p2 = variation(*in.programs, blur_h);
        const float v2[4] = {inv_w, 0.0f, aspect, 1.0f};
        pass_program(p2, v2, slice, h);
        h.bind_texture(p2, t.vsm_target, kViewBlur);
        {
            const uint8_t slice_before = tv.slice;                               // ldrb w23 / ldrh w24 before the copy
            const uint16_t layer_before = tv.layer;
            tv.texture = temp;
            tv.dirty |= 4;
            if (layer_before != tv.layer) { tv.dirty |= 2; tv.layer = layer_before; }   // B41 (equal here)
            if (slice_before != tv.slice) { tv.dirty |= 1; tv.slice = slice_before; }   // B44
        }
        h.set_target(tv, vp, fb);
        h.draw_fullscreen();
        h.end_target();
        h.texture_barrier(temp, kBarrierBits);

        // pass 3: vertical blur, the temporary -> vsm layer k
        VsmProgram& p3 = variation(*in.programs, blur_v);
        const float v3[4] = {0.0f, inv_h, aspect, 1.0f};
        pass_program(p3, v3, slice, h);
        h.bind_texture(p3, temp, kViewBlur);
        tv.texture = t.vsm_target;
        tv.dirty |= 4;
        if (k != tv.layer) { tv.dirty |= 2; tv.layer = (uint16_t)k; }            // B42
        if (tv.slice != 0) { tv.dirty |= 1; tv.slice = 0; }                      // B45
        h.set_target(tv, vp, fb);
        h.draw_fullscreen();
        h.end_target();
        h.texture_barrier(t.vsm_target, kBarrierBits);
    }
    h.free_temp(temp);                                                           // B39 -> B5 (no null check)
    h.finish(t);
}

}  // namespace hr::port::shadow

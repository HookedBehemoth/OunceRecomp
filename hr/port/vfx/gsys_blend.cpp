// Verified against 0x80038110..0x800381c8, 0x800381e0..0x80038294 by line on 2026-11-27: 0 deviations fixed (table
//   g_83f0f7e8 read from the image; differential tests hr/port/tests/vfx_bind/ and vfx_draw_list/ walker 11: the
//   image's code under unicorn, the NVN calls logged bitwise)
// Sections (see gsys_blend.h for the unit):
//   vfx_gsys_blend_override 0x80038110..0x800381c8
//   gfx_bind_blend_state 0x800381e0..0x80038294
#include "port/vfx/gsys_blend.h"

#include "port/vfx/renderer_module.h"

namespace hr::port::vfx {

void gfx_bind_blend_state(VfxCmd8 cmd, const VfxBlendStateObject* s, VfxBindHooks& hooks) {
    const uint64_t* state = s->blend_states;                               // read once (0x8003820c)
    for (uint32_t left = s->blend_state_count; left != 0; --left, ++state) hooks.nvn_bind_blend_state(cmd, state);
    hooks.nvn_bind_channel_mask_state(cmd, s->channel_mask_state);
    hooks.nvn_bind_color_state(cmd, s->color_state);
    hooks.nvn_set_blend_color(cmd, s->blend_color);
}

void vfx_gsys_blend_override(VfxRenderer* r, uint64_t pass_bit, const VfxCallbackDrawArgs& args, VfxBindHooks& hooks) {
    const VfxCameraBlock* cb = args.camera;                                // [x5+0x48]
    VfxGfxContext* gfx = cb->gfx;                                          // [CB+0xb0], read before the gate
    if ((pass_bit & kGsysBlendPassMask) == 0) {                            // tst x4, x9
        if (!(pass_bit & kGsysBlendPassGrouped)) return;                   // tbnz w4, #5
        if (load<uint64_t>(cb->groups, 0) == 0) return;                    // [[CB+0xe0]]
    }
    const bool flag5 = vfx_renderer_flag(r, 5);                            // blr [[r]+0x2e0] (r, 5)
    const bool flag6 = vfx_renderer_flag(r, 6);                            // (r, 6), tbnz w0, #0
    const uint64_t index = flag6 ? 4 : (uint64_t)(flag5 & 1);
    const VfxCmd8 cmd = reinterpret_cast<VfxCmd8>(gfx) + 8;                // add x0, x21, #8
    gfx_bind_blend_state(cmd, hooks.gsys_blend_state(kGsysBlendStateOffsets[index]), hooks);
}

}  // namespace hr::port::vfx

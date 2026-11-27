// Verified against 0x80104de0..0x80104e5c, 0x80105e80..0x80105ebc (gfx_buffer_map 0x800a8df0..0x800a8e00),
//   0x80105ec0..0x80105f9c by line on 2026-11-27: 0 deviations fixed (differential test hr/port/tests/vfx_bind/: the
//   image's code under unicorn, the NVN calls logged bitwise)
// Sections (see agl_bind.h for the unit):
//   draw_texture_handle 0x80104de0..0x80104e5c
//   vbuf_dynamic_map 0x80105e80..0x80105ebc (gfx_buffer_map 0x800a8df0 inline)
//   gfx_bind_depth_state (f_80105ec0) 0x80105ec0..0x80105f9c
#include "port/vfx/agl_bind.h"

#include "port/draw/nvn_types.h"
#include "port/render/cull_cpu_shapes.h"

namespace hr::port::vfx {

void draw_texture_handle(VfxCmd8 cmd, int32_t slot, GfxStage stage, const uint64_t* texture_id,
                         const uint64_t* sampler_id, VfxBindHooks& hooks) {
    const uint32_t texture = load<uint32_t>(texture_id, 0);                // ldr w1, [x3]
    const uint32_t sampler = load<uint32_t>(sampler_id, 0);                // ldr w2, [x4]
    const uint64_t handle = hooks.nvn_get_texture_handle(cmd, texture, sampler);
    const uint32_t nvn_stage = draw::nvn_shader_stage_from_g3d((uint32_t)stage);   // after the handle
    hooks.nvn_bind_texture(cmd, nvn_stage, slot, handle);
}

uint8_t* vbuf_dynamic_map(const VfxRingBuffer* buf, int32_t copy) {
    uint8_t* map = render::nvn_buffer_map(buf->buffer.nvn_buffer);            // gfx_buffer_map(buf + 0x20)
    if (!map) return nullptr;                                              // csel xzr, eq
    return map + buf->stride * (uint64_t)(int64_t)copy;                    // madd, sxtw
}

void gfx_bind_depth_state(VfxCmd8 cmd, const VfxDepthStateObject* s, VfxBindHooks& hooks) {
    hooks.nvn_bind_depth_stencil_state(cmd, s->depth_stencil_state);
    hooks.nvn_set_stencil_value_mask(cmd, 3, s->stencil_value_mask);
    hooks.nvn_set_stencil_mask(cmd, 3, s->stencil_mask);
    hooks.nvn_set_stencil_ref(cmd, 2, s->stencil_ref_back);
    hooks.nvn_set_stencil_ref(cmd, 1, s->stencil_ref_front);
    if (s->flags & kDepthKeepBounds) return;                               // ldrh, tbnz w8, #3
    hooks.nvn_set_depth_bounds(cmd, false, 0.0f, 1.0f);                    // w1 = 0, d0 = 0, s1 = 1.0
}

}  // namespace hr::port::vfx

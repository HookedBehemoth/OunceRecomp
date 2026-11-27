// Verified against 0x80104de0..0x80104e5c, 0x80105e80..0x80105ebc (gfx_buffer_map 0x800a8df0..0x800a8e00),
//   0x80105ec0..0x80105f9c by line on 2026-11-27: 0 deviations fixed (differential test hr/port/tests/vfx_bind/: the
//   image's code under unicorn, the NVN calls logged bitwise)
// The engine driver helpers the vfx binds call: span 0x80104de0..0x80105f9c (draw_texture_handle 0x80104de0,
// vbuf_dynamic_map 0x80105e80, gfx_bind_depth_state 0x80105ec0; the gsys renderer bind f_80105170 between them stays a
// hook). Likely original unit: agl's driver layer (agl::driver, the texture / buffer / depth state helpers) (I).
//
// What they do (C): draw_texture_handle makes the NVN handle of a (texture, sampler) descriptor pair on the device
// and binds it at a slot of a g3d stage; vbuf_dynamic_map maps a ring buffer and returns its copy's CPU address;
// gfx_bind_depth_state binds a depth / stencil object (state, value mask and mask for both faces, the back then the
// front reference) and resets the depth bounds unless the object says to keep them.
#pragma once

#include <cstdint>

#include "port/vfx/bind_hooks.h"
#include "port/vfx/bind_types.h"

namespace hr::port::vfx {

/// draw_texture_handle 0x80104de0 (cmd, slot, g3d stage, &texture id, &sampler id): nvnDeviceGetTextureHandle on
/// [[cmd+8]] with the two ids' low words (ldr w), then nvnCommandBufferBindTexture at the NVN stage (f_812c3480)
void draw_texture_handle(VfxCmd8 cmd, int32_t slot, GfxStage stage, const uint64_t* texture_id,
                         const uint64_t* sampler_id, VfxBindHooks& hooks);

/// vbuf_dynamic_map 0x80105e80 (buf, copy): gfx_buffer_map(&buf->buffer) (nvnBufferMap of its +8), then the map +
/// stride * sxtw(copy), or null when the map is null
uint8_t* vbuf_dynamic_map(const VfxRingBuffer* buf, int32_t copy);

/// gfx_bind_depth_state 0x80105ec0 (cmd, state): nvnCommandBufferBindDepthStencilState of the object, the stencil
/// value mask and mask (face 3), the references (face 2 = +0x10, face 1 = +0x14), and SetDepthBounds(false, 0, 1)
/// unless flag kDepthKeepBounds
void gfx_bind_depth_state(VfxCmd8 cmd, const VfxDepthStateObject* s, VfxBindHooks& hooks);

}  // namespace hr::port::vfx

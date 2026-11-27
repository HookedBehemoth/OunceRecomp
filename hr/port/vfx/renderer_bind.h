// Verified against 0x81256a40..0x81257044 by line on 2026-11-27: 0 deviations fixed; differential test tests/vfx_renderer_bind
// The renderer's per-draw binds that use the render info's bind caches: span 0x81256a40..0x81257044
// (vfx_view_block_bind f_81256a40, vfx_system_textures_bind f_81256bc0, vfx_resource_textures_bind f_81256f60; the
// post-draw step f_812573a0 after them is renderer_module.cpp's vfx_renderer_after_draw). Likely original unit:
// nn::vfx3's renderer base (the shared bind helpers of the renderer resources' +0x358) (I).
//
// What they bind (C): c13 (the view block, uploaded per draw unless the cache says the same block hash and slots are
// bound), the system's three per-core textures (A and B cached by id and slots, C every time; A / B through the
// system's callbacks when it has them), and the resource's texture list (every entry, no cache).
#pragma once

#include <cstdint>

#include "port/vfx/bind_hooks.h"
#include "port/vfx/bind_types.h"
#include "port/vfx/types.h"

namespace hr::port::vfx {

/// f_81256a40 (cmd, ri, slots, alignment): c13. When ri.cache.w8 / .wc equal the slots (ldrsb) and ri.cache.q0
/// equals the view block's hash ([view+0x200]) it returns true at once. Else the block is uploaded
/// (vfx_view_block_upload); on success each slot != -1 gets the uniform bind (vertex 0, fragment 4; 0x210 bytes) and
/// the cache takes the hash and slots. Returns false only when the upload did not fit (then the caller binds nothing
/// more).
bool vfx_view_block_bind(VfxCmd8 cmd, VfxRenderInfo& ri, const int8_t slots[2], uint64_t alignment,
                         VfxBindHooks& hooks);

/// f_81256bc0 (cmd, ri, A slots, B slots, C slots): texture A = id ri.head[0] / sampler ri.head[3] (through
/// [sys+0x950] when set, else draw_texture_handle cached by ri.cache q10 / w18 / w1c), texture B = ri.head[1] /
/// ri.head[3] (through [sys+0x958], else cached by q20 / w28 / w2c), texture C = ri.head[2] / ri.head[4] (always).
/// A bind needs a non-negative slot and neither id -1; the vertex slot goes first.
void vfx_system_textures_bind(VfxCmd8 cmd, VfxRenderInfo& ri, const int8_t a_slots[2], const int8_t b_slots[2],
                              const int8_t c_slots[2], VfxBindHooks& hooks);

/// f_81256f60 (cmd, ri unused, &list, &slot table): every entry of the resource's texture list whose texture id is
/// not -1, at its two slots (2i vertex, 2i + 1 fragment; < 0: none) when the sampler id is not -1
void vfx_resource_textures_bind(VfxCmd8 cmd, const VfxTextureListEntry* entries, int32_t count,
                                const int8_t* const* slot_table, VfxBindHooks& hooks);

}  // namespace hr::port::vfx

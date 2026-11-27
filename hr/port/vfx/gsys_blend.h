// Verified against 0x80038110..0x800381c8, 0x800381e0..0x80038294 by line on 2026-11-27: 0 deviations fixed (table
//   g_83f0f7e8 read from the image; differential tests hr/port/tests/vfx_bind/ and vfx_draw_list/ walker 11: the
//   image's code under unicorn, the NVN calls logged bitwise)
// The gsys VfxSystemCallback's blend override and the blend state bind: span 0x80038110..0x80038294
// (vfx_gsys_blend_override 0x80038110, slot +0x140 of vtable 0x84b3ffb8; gfx_bind_blend_state 0x800381e0). Likely
// original unit: the game's gsys renderer state helpers (I).
//
// What decides the state (C): after the renderer bound its resource's blend state, the gsys callback rebinds one of
// the gsys object's three blend states for the DrawPasses 3, 8, 22, 23, 31 (and 5 when the camera block's group set
// has a non-zero first qword): +0xef68 when the renderer has flag 6, else +0xef40 with flag 5, else +0xef18.
#pragma once

#include <cstdint>

#include "port/vfx/bind_hooks.h"
#include "port/vfx/bind_types.h"
#include "port/vfx/types.h"

namespace hr::port::vfx {

/// g_83f0f7e8: the gsys object's blend state offsets by index (0, 1: flag 5 clear / set; 4: flag 6), read from the
/// image ({0xef18, 0xef40, 0, 0, 0xef68})
inline constexpr uint64_t kGsysBlendStateOffsets[5] = {0xef18, 0xef40, 0, 0, 0xef68};

/// The DrawPass bits (1 << (pass % 64)) the override always applies to: 3, 8, 22, 23, 31 (0x80c00108)
inline constexpr uint64_t kGsysBlendPassMask = 0x80c00108;
/// The DrawPass bit it applies to when the camera block's [[CB+0xe0]] is non-zero: 5
inline constexpr uint64_t kGsysBlendPassGrouped = 1ull << 5;

/// gfx_bind_blend_state 0x800381e0 (cmd, state): one BindBlendState per target (blend_state_count, the pointer
/// advanced by 8), then the channel mask state, the colour state and the blend colour, all from the object.
void gfx_bind_blend_state(VfxCmd8 cmd, const VfxBlendStateObject* s, VfxBindHooks& hooks);

/// vfx_gsys_blend_override 0x80038110 (obj, cmd, r, pass, pass bit, &args): for the passes above, rebinds the gsys
/// blend state picked by the renderer's flags 5 / 6 (slot +0x2e0) on the camera block's context ([[args+0x48]+0xb0] +
/// 8, not the cmd argument). Otherwise nothing.
void vfx_gsys_blend_override(VfxRenderer* r, uint64_t pass_bit, const VfxCallbackDrawArgs& args, VfxBindHooks& hooks);

}  // namespace hr::port::vfx

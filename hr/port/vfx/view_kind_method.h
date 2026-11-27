// Verified bitwise 2026-11-27: the camera eye's fneg / fmul / fmls 0x8027b974..0x8027b9a0 on math/a64_arith.h /
// a64_fused.h (fmls d, n, m = fmsub(n, m, d), in the code's operand order; it was std::fma with negated operands);
// tests/vfx_pass_water seeds 1..3, 5000 cases per entry (25000): 0 differ.
// Verified against 0x8027b740..0x8027baa4 by line on 2026-11-27: 0 deviations fixed (see view_kind_method.cpp)
// The per-view effect draw of one (method, kind): span 0x8027b740..0x8027baa4 (vfx_draw_view_kind_method). Likely
// original unit: the game's vfx draw adapter (gsys), the same as draw_method.cpp (I: the code around it,
// f_8027b4f0 and f_8027bab0, also calls draw_method_dispatch / vfx_group_has_emitters; that unit spans about
// 0x8027aef0..0x8027d040). Kept in its own file because draw_method.cpp holds the verified contiguous span from
// 0x8027be40 and the unported f_8027bab0 0x8027bab0..0x8027be3c lies between the two.
//
// What it decides (C): like vfx_draw_scene_method it returns unless the view draws vfx (view +0x54de bits 0 and 1),
// the manager exists and enables the method (+0x13ec), and a group of the view (or the system's last group) has an
// emitter set with the method bit. The core's two system slots come from the agl primitive textures White2D and
// Depth32_1 (not the view set), the camera block takes the caller's view / projection rows and camera record, its
// size is Depth32_1's, and for kinds 1..4 the block carries the method, the kind and the variation selector
// [mgr + {0x1404, 0x1404, 0x1404, 0x1408}[kind - 1]] (table g_83e79fe0); any other kind leaves method 0x20 and
// selector 0. The callers: pass_water (kind 3, methods 0xc / 0xd), f_802795c0 (kind 1, 0x14 / 0x15), f_80279730
// (kind 2, 0x11 / 0x12), f_80279c60 (kind 4, not ported).
#pragma once

#include <cstdint>

#include "port/vfx/hooks.h"
#include "port/vfx/types.h"

namespace hr::port::vfx {

/// An agl texture object (agl_primitive_texture's entries); only what the effect draw reads
struct VfxAglTexture {
    uint8_t unk_00[0x40];
    uint16_t width;                      // +0x40 (CB+0x7c, at least 1)
    uint16_t height;                     // +0x42 (CB+0x80, at least 1 unless unk_4a == 3)
    uint8_t unk_44[0x4a - 0x44];
    uint16_t unk_4a;                     // +0x4a (== 3: height unclamped, csel eq 0x8027b9dc; I: a texture type)
    uint8_t unk_4c[0x68 - 0x4c];
    int32_t slot;                        // +0x68 (the descriptor slot, ldrsw)
};
static_assert(offsetof(VfxAglTexture, width) == 0x40);
static_assert(offsetof(VfxAglTexture, unk_4a) == 0x4a);
static_assert(offsetof(VfxAglTexture, slot) == 0x68);

/// The agl primitive textures ([g_84ca2d50] = [0x84ea1ba8]; agl_primitive_texture fills [+8 + 8i], names at
/// 0x84c224c8)
struct VfxPrimitiveTextures {
    uint8_t unk_00[0x40];
    const VfxAglTexture* white_2d;       // +0x40 (index 7, White2D)
    uint8_t unk_48[0xd0 - 0x48];
    const VfxAglTexture* depth32_1;      // +0xd0 (index 25, Depth32_1)
};
static_assert(offsetof(VfxPrimitiveTextures, white_2d) == 0x40);
static_assert(offsetof(VfxPrimitiveTextures, depth32_1) == 0xd0);

/// The draw kinds of vfx_draw_view_kind_method (CB+0xc4)
enum class VfxViewKind : int32_t {
    kMethods14_15 = 1,                   // f_802795c0: selector [mgr+0x1404]
    kMethods11_12 = 2,                   // f_80279730: selector [mgr+0x1404]
    kDepth = 3,                          // pass_water's depth pass: selector [mgr+0x1404]
    kKind4 = 4,                          // f_80279c60: selector [mgr+0x1408]
};

/// vfx_draw_view_kind_method 0x8027b740 (view = x0, gfx = x1, method = w2, kind = w3, view_rows = x4 (3 rows of 4,
/// CB+0x00), projection = x5 (4 rows, CB+0x30), camera = x6 (CB+0xa0; may be null: the CB+0x84..+0x9c defaults
/// stay), value_a8 = w7 (CB+0xa8)). The callers' s0 / s1 ([R+0x228] / [R+0x22c]) are dead: the function
/// overwrites v0 / v1 before reading them. mgr = [[g_84ca2bc8]] (null: no draw), prims = [[g_84ca2d50]].
void vfx_draw_view_kind_method(const VfxDrawView& view, VfxGfxContext* gfx, uint32_t method, int32_t kind,
                               const uint8_t* view_rows, const uint8_t* projection, const uint8_t* camera,
                               int32_t value_a8, VfxManager* mgr, const VfxPrimitiveTextures& prims,
                               VfxHooks& hooks);

}  // namespace hr::port::vfx

// UNVERIFIED: written from the listings on 2026-11-27, not yet checked by line or run against the image.
// The renderer instance's shared slots: span 0x81252430..0x81252ef8 (f_81252430 the flag bit, the module fan-outs
// f_81252ac0..f_81252ea0 of slots +0x500..+0x538) and f_812573a0 (the post-draw step). Likely original unit:
// nn::vfx3::RendererModule / the renderer instance base (I). The slots +0x2d0 (f_808387d0), +0x300 (f_82bea440) and
// +0x3b0 (f_80559f60) live in other units but every one of the ten renderer vtables uses them: they are inline here.
//
// What they do (C): a renderer owns sub-modules ([r+0x30]); each fan-out slot has its own index list (r+0x50 +
// 0x18k) and calls one module slot on the listed modules in order. The checks (+0x508, +0x510) stop at the first
// false (true when empty); +0x530 returns the first non-null primitive; +0x538 threads the instance count through
// every module. The module slots themselves are hooks (their code is per module type).
#pragma once

#include <cstdint>

#include "port/vfx/hooks.h"
#include "port/vfx/types.h"

namespace hr::port::vfx {

/// f_808387d0 (slot +0x2d0): the renderer's resource [r+0x190]
inline VfxRendererResource* vfx_renderer_resource(const VfxRenderer* r) { return r->resource; }
/// f_80559f60 (slot +0x3b0): the renderer's DrawPass (w r+0x10)
inline int32_t vfx_renderer_draw_pass(const VfxRenderer* r) { return r->draw_pass; }

/// The signed bit test of a qword bitmap (f_81252430, vfx_renderer_draw_setup 0x805e5a30..0x805e5a58, f_812ac580):
/// word (k < 0 ? k + 63 : k) >> 6, bit (k - that & ~63) taken mod 64 by lsr
inline bool vfx_bitmap64_test(const uint64_t* words, int32_t k) {
    const int32_t q = k < 0 ? k + 0x3f : k;
    const uint64_t w = words[q >> 6];
    return (w >> ((uint32_t)(k - (q & ~0x3f)) & 63)) & 1;
}
/// f_81252430 (slot +0x2e0): the renderer's flag bit k (qwords at r+0x28)
inline bool vfx_renderer_flag(const VfxRenderer* r, int32_t k) { return vfx_bitmap64_test(r->flag_bits, k); }
/// f_82bea440 (slot +0x300): the renderer has variation v (words at r+0x24)
inline bool vfx_renderer_has_variation(const VfxRenderer* r, int32_t v) {
    const int32_t q = v < 0 ? v + 0x1f : v;
    const uint32_t w = r->variation_bits[q >> 5];
    return (w >> ((uint32_t)(v - (q & ~0x1f)) & 31)) & 1;
}

/// Slot +0x500 (f_81252ac0): modules' +0x340 (m, r, ri)
void vfx_renderer_modules_340(VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks);
/// Slot +0x508 (f_81252b40): modules' +0x348 (m, r, ri), stops at the first false
bool vfx_renderer_modules_348(VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks);
/// Slot +0x510 (f_81252be0): modules' +0x350 (m, cmd, r, ri), stops at the first false
bool vfx_renderer_modules_350(VfxRenderer* r, VfxCmd8 cmd, VfxRenderInfo& ri, VfxHooks& hooks);
/// Slot +0x520 (f_81252d20): modules' +0x360 (m, cmd, r, ri)
void vfx_renderer_modules_360(VfxRenderer* r, VfxCmd8 cmd, VfxRenderInfo& ri, VfxHooks& hooks);
/// Slot +0x528 (f_81252da0): modules' +0x368 (m, cmd, r, ri)
void vfx_renderer_modules_368(VfxRenderer* r, VfxCmd8 cmd, VfxRenderInfo& ri, VfxHooks& hooks);
/// Slot +0x530 (f_81252e20): the first module's non-null +0x370 (m, ri), else null
VfxPrimitive* vfx_renderer_modules_370(VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks);
/// Slot +0x538 (f_81252ea0): n = +0x378 (m, n, ri) through every module
int32_t vfx_renderer_modules_378(VfxRenderer* r, int32_t n, VfxRenderInfo& ri, VfxHooks& hooks);

/// f_812573a0 (after a particle draw): slot +0x528, then the system's +0x148 callbacks when present
void vfx_renderer_after_draw(VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks);

}  // namespace hr::port::vfx

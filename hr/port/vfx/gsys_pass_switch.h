// UNVERIFIED. vfx_gsys_renderer_pass_switch 0x8003bf90 (273 instructions, 0x8003bf90..0x8003c3d4, whole) with its
// callee f_8003c3e0 (the emitter's translation): the gsys VfxSystemCallback (vtable 0x84b3ffb8) slot +0x108, called by
// the renderer prepare walk (system_callbacks.cpp) before each renderer's draw. Test: hr/port/tests/vfx_gsys_pass_switch/.
//
// What it decides (C): the DrawPass a DrawPass 7 renderer draws in. Untouched unless the renderer's DrawPass (slot
// +0x3b0) is 7, its flag 3 (slot +0x2e0) is clear and the gsys object's switch record R = G+0xf2d0 + 12 x (1 - [G+0x30c])
// (G+0xf2d0 when that index is not 0 or 1) has b[R] == 1. Then ri.renderer_pass = 7 when the emitter's position, along
// the camera's view direction (G+0x3f0 eye, G+0x3fc target, normalised; zero below 1e-13, inf rescaled by 2^-65 first),
// lies nearer than [R+8] + the renderer's "NSurface/AfterDofAutoSwitchDist" (3 when it has none), else 6 (an unordered
// compare gives 7). The position is the eset's matrix (+0x270, columns) applied to the emitter's translation
// t = [em+0x558] + [em+0x568..] x [em+0x560] (f_8003c3e0, fused).
//
// Omitted: f_8003d240 (the emitter's rotation angles, the same shape as f_8003c3e0 on +0x538 / +0x540 / +0x548) and the
// rotation matrix the code builds from them (0x8003c070..0x8003c268): only the matrix's lanes 0..2 depend on it, and the
// position uses lane 3 (the zips put t there), so neither reaches the output (no stores, no calls). A renderer whose
// DrawPass slot is not f_80559f60 is not handled (the slot is taken as r->draw_pass, renderer_module.h).
//
// Inputs. Game state (captures): the renderer's DrawPass and flags, the eset's matrix, the emitter's translation
// fields, the gsys object's +0x30c, +0x3f0..+0x404 and the switch records, the renderer's parameter. Hooks: the
// renderer's parameter lookup (VfxGsysHooks::renderer_param, gsys_cull.h).
#pragma once

#include <cstddef>
#include <cstdint>

#include "port/vfx/gsys_cull.h"
#include "port/vfx/types.h"

namespace hr::port::vfx {

/// The emitter's translation fields (f_8003c3e0): t = base + scale x dir, per lane, fused
struct VfxEmitterTranslation {
    uint8_t unk_0[0x558];
    const float* base;                   // +0x558 (3 floats)
    const float* dir;                    // +0x560 (3 floats)
    float scale[3];                      // +0x568
};
static_assert(offsetof(VfxEmitterTranslation, scale) == 0x568);

/// vfx_gsys_renderer_pass_switch 0x8003bf90 (obj, r, ri): may rewrite ri.renderer_pass to 6 or 7
void vfx_gsys_renderer_pass_switch(const VfxRenderer* r, VfxRenderInfo& ri, const VfxGsysGlobals& g, VfxGsysHooks& hooks);

}  // namespace hr::port::vfx

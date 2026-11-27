// Verified against 0x81270d40..0x81272418 (vfx_draw 0x81270d60..0x81270fd0, f_81270d40, f_81271130, f_81272400, f_812721d0) by line on 2026-11-27: 0 deviations fixed
// Tested: hr/port/tests/vfx_emitter (unicorn, vfx_draw and everything below it).
// One emitter set's draw: span 0x81270d40..0x81272418 (f_81270d40, vfx_draw, f_81271130, f_812721d0, f_81272400).
// Likely original unit: nn::vfx3::EmitterSet (I).
//
// What decides the draws (C): a set draws nothing when it is hidden (+0x19 bit 0) or stopped (+0x1a bit 0), when it
// is owner-gated (+0xb5 == 1) and its owner ([+0x378]) is missing or not ready, when |alpha| (+0x32c) <= 2^-23, or
// when a system eset check callback refuses it (the game's: vfx_gsys_eset_cull, hook). It then walks its emitters in
// order until the first null and draws each one whose method mask has the method bit and that every emitter check
// passes (vfx_emitter_draw, emitter_draw.cpp). The bind caches flow from the method info into the emitter info and
// back after the loop.
#pragma once

#include <cstdint>

#include "port/vfx/hooks.h"
#include "port/vfx/types.h"

namespace hr::port::vfx {

/// f_81270d40: the owner gate byte (+0xb5; callers test bit 0)
inline uint8_t vfx_eset_owner_gated(const VfxEmitterSet* e) { return e->owner_gated; }
/// f_81271130: the set's handle (+0x40)
inline int64_t vfx_eset_handle(const VfxEmitterSet* e) { return e->handle; }
/// f_81272400 (x = [eset+0x378]): the owner's state is ready
inline bool vfx_eset_owner_ready(const VfxEsetOwner* o) { return o->state ? (o->state->ready & 1) : false; }

/// vfx_draw 0x81270d60 (eset, cmd, pass = [sys+0x2238], mask = 1 << method, mi, core)
void vfx_draw(VfxEmitterSet* eset, VfxCmd8 cmd, int32_t pass, uint64_t mask, VfxMethodInfo& mi, int32_t core,
              VfxHooks& hooks);

}  // namespace hr::port::vfx

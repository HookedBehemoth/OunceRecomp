// Verified against vfx_callback_program_bind 0x812ad9e0 and the gsys +0x140 slot (phase 2) by line on 2026-11-27: 0 deviations fixed; differential test tests/vfx_renderer_bind
// Verified against 0x812ac560..0x812ae2d4 by line on 2026-11-27: 2 deviations fixed
//   the walkers read the list's items and count once (ldrsw: the count is sign-extended), were re-read per object
//   hooks.h: the per-DrawPass callback's blr is at 0x812ac5ec (was 0x812ac5f8)
// The gsys vtable 0x84b3ffb8 slots read from the image: +0xf8 0x82bf1020, +0x100 / +0x118 return 1, +0x108 0x8003bf90,
// +0x110 0x8002e240, +0x130 0x80105170, +0x138 / +0x148 / +0x190..+0x1a8 ret, +0x140 0x80038110. Tested by unicorn
// differential (vfx_draw_list test: hr/port/tests/vfx_draw_list/).
// The Vfx3 system's callback fan-outs: span 0x812ac560..0x812ae2d4 (the presence getters f_812ac7b0..f_812ac8d0 and
// f_812ae1d0, the per-DrawPass draw callbacks f_812ac560 / f_812ac580, and the list walkers f_812ad700..f_812ae1e0).
// Likely original unit: nn::vfx3::System's callback manager (I).
//
// What they do (C): each list holds callback objects; a walker calls one vtable slot on every object in order. The
// checks (+0xf8, +0x100, +0x110) stop at the first false and return the last result (true when the list is empty);
// +0x118 ANDs every result without stopping. The game puts one object on the lists, the gsys VfxSystemCallback
// (vtable 0x84b3ffb8): its slots are resolved here (constant returns, no-ops, f_8002e240 ported in
// gsys_callback.cpp) or handed to the hooks (the eset cull, the DrawPass switch, the binds).
#pragma once

#include <cstdint>

#include "port/vfx/bind_types.h"
#include "port/vfx/hooks.h"
#include "port/vfx/types.h"

namespace hr::port::vfx {

/// The presence getters (cset ne of the list's count word): f_812ac7b0 (+0xc60) .. f_812ac8d0 (+0xe28), f_812ae1d0
inline bool vfx_callbacks_present(const VfxCallbackList& l) { return l.count != 0; }

/// vfx_callback_eset_draw_check 0x812ad700 (slot +0xf8)
bool vfx_callback_eset_check(VfxSystem* sys, VfxEmitterSet* eset, VfxEsetInfo& ei, VfxHooks& hooks);
/// vfx_callback_emitter_draw_check 0x812ad7a0 (slot +0x100)
bool vfx_callback_emitter_check(VfxSystem* sys, VfxEmitter* em, VfxEmitterInfo& emi, VfxHooks& hooks);
/// f_812ad840 (slot +0x108)
void vfx_callback_renderer_prepare(VfxSystem* sys, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks);
/// f_812ad8a0 (slot +0x110, stops at the first false)
bool vfx_callback_renderer_check(VfxSystem* sys, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks);
/// f_812ad940 (slot +0x118, ANDs all)
bool vfx_callback_renderer_check_cmd(VfxSystem* sys, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri,
                                     VfxHooks& hooks);
/// f_812ad9e0 (slots +0x120 then +0x128 per object, list +0xcd0; f_812ac800 its presence getter)
void vfx_callback_program_bind(VfxSystem* sys, VfxCmd8 cmd, VfxRenderer* r, const VfxGfxShader* shader,
                               VfxRenderInfo& ri, VfxHooks& hooks);
/// f_812adae0 (slots +0x130 then +0x138 per object)
void vfx_callback_renderer_bind(VfxSystem* sys, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks);
/// f_812adbe0 (slot +0x148)
void vfx_callback_renderer_post(VfxSystem* sys, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks);
/// f_812adf60 / f_812adfe0 (slots +0x190 / +0x198)
void vfx_callback_eset_begin(VfxSystem* sys, VfxCmd8 cmd, VfxEmitterSet* eset, VfxEsetInfo& ei, VfxHooks& hooks);
void vfx_callback_eset_end(VfxSystem* sys, VfxCmd8 cmd, VfxEmitterSet* eset, VfxEsetInfo& ei, VfxHooks& hooks);
/// f_812ae060 / f_812ae0e0 (slots +0x1a0 / +0x1a8)
void vfx_callback_emitter_begin(VfxSystem* sys, VfxCmd8 cmd, VfxEmitter* em, VfxEmitterInfo& emi, VfxHooks& hooks);
void vfx_callback_emitter_end(VfxSystem* sys, VfxCmd8 cmd, VfxEmitter* em, VfxEmitterInfo& emi, VfxHooks& hooks);
/// f_812ae1e0 (slot +0x140, list +0x9a0)
void vfx_callback_pass_bind(VfxSystem* sys, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks);

/// f_812ac560: the per-DrawPass enable byte sys+0x480+sxtw(pass), returned whole (ldrb). Its callers test bit 0 only
/// (tbz / tbnz, e.g. renderer_setup.cpp), so the caller must apply `& 1`.
inline uint8_t vfx_pass_draw_enabled(const VfxSystem* sys, int32_t pass) {
    return reinterpret_cast<const uint8_t*>(sys)[0x480 + (int64_t)pass];
}
/// f_812ac580: every table entry with a function and the pass's bit set is called with (cmd, args)
void vfx_pass_draw_callbacks(VfxSystem* sys, VfxCmd8 cmd, VfxPassDrawArgs& args, VfxHooks& hooks);

/// The callbacks' block from the render info (f_812adae0 0x812adb40..0x812adb9c, f_812ae1e0 0x812ae1fc..0x812ae248)
VfxCallbackDrawArgs vfx_callback_draw_args(const VfxRenderInfo& ri);

}  // namespace hr::port::vfx

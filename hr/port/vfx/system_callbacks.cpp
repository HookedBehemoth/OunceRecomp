// UNVERIFIED: written from the listings on 2026-11-27, not yet checked by line or run against the image.
// Sections (see system_callbacks.h for the unit):
//   f_812ac560 / f_812ac580 (the per-DrawPass draw callbacks) 0x812ac560..0x812ac604
//   f_812ac7b0..f_812ac8d0 (presence getters, inline in the header)
//   vfx_callback_eset_draw_check 0x812ad700..0x812ad784, vfx_callback_emitter_draw_check 0x812ad7a0..0x812ad824
//   f_812ad840 0x812ad840..0x812ad89c, f_812ad8a0 0x812ad8a0..0x812ad924, f_812ad940 0x812ad940..0x812ad9b4
//   f_812adae0 0x812adae0..0x812adbd4, f_812adbe0 0x812adbe0..0x812adc5c
//   f_812adf60 / f_812adfe0 / f_812ae060 / f_812ae0e0 0x812adf60..0x812ae15c, f_812ae1e0 0x812ae1e0..0x812ae2d4
// The gsys object's slots (vtable 0x84b3ffb8): +0xf8 vfx_gsys_eset_cull (hook), +0x100 f_812bb1a0 (return 1),
// +0x108 f_8003bf90 (hook), +0x110 f_8002e240 (gsys_callback.cpp), +0x118 f_812bb1b0 (return 1), +0x130 f_80105170
// (hook), +0x138 f_82bf1780 (ret), +0x140 vfx_gsys_blend_override (hook), +0x148 f_812bb1c0 (ret), +0x190..+0x1a8 ret.
#include "port/vfx/system_callbacks.h"

#include <cstring>

#include "port/vfx/gsys_callback.h"

namespace hr::port::vfx {
namespace {

bool is_gsys(const VfxCallbackObject* obj) { return obj->vtable == kGsysSystemCallbackVtable; }

void notify(const VfxCallbackList& l, uint32_t slot, VfxCmd8 cmd, void* a, void* info, VfxHooks& hooks) {
    for (uint32_t i = 0; i < l.count; ++i) {
        VfxCallbackObject* obj = l.items[i];
        if (!is_gsys(obj)) hooks.callback_notify(obj, slot, cmd, a, info);
    }
}

}  // namespace

VfxCallbackDrawArgs vfx_callback_draw_args(const VfxRenderInfo& ri) {
    VfxCallbackDrawArgs a;
    std::memset(&a, 0, sizeof a);
    std::memcpy(a.head, ri.head, sizeof a.head);
    a.view = ri.view;
    a.system = ri.system;
    a.eset = ri.eset;
    a.emitter = ri.emitter;
    a.camera = ri.camera;
    a.cache_q0 = ri.cache.q0;
    a.method_mask = ri.method_mask;
    a.draw_pass = ri.draw_pass;
    std::memcpy(a.cache_w8_wc, &ri.cache.w8, 8);
    a.core = ri.core;
    a.zero = 0;
    a.core_block_718 = ri.core_block_718;
    a.core_entry_748 = ri.core_entry_748;
    a.slot_708 = ri.slot_708;
    return a;
}

// ---- f_812ac580 (0x812ac580..0x812ac604) ----

void vfx_pass_draw_callbacks(VfxSystem* sys, VfxCmd8 cmd, VfxPassDrawArgs& args, VfxHooks& hooks) {
    for (int e = 0; e < 0x40; ++e) {
        const VfxPassDrawCallback& c = sys->pass_draw[e];
        if (!c.function) continue;
        const int32_t p = args.renderer_pass;                              // re-read per entry
        const int32_t q = p < 0 ? p + 0x3f : p;
        const uint64_t word = reinterpret_cast<const uint64_t*>(&c.pass_mask)[q >> 6];
        if ((word >> ((uint32_t)p & 63)) & 1) hooks.pass_draw_callback(c.function, cmd, args);
    }
}

// ---- the checks (0x812ad700..0x812ad9b4) ----

bool vfx_callback_eset_check(VfxSystem* sys, VfxEmitterSet* eset, VfxEsetInfo& ei, VfxHooks& hooks) {
    const VfxCallbackList& l = sys->eset_check;
    if (l.count == 0) return true;
    bool r = true;
    for (uint32_t i = 0; i < l.count; ++i) {
        VfxCallbackObject* obj = l.items[i];
        r = is_gsys(obj) ? hooks.gsys_eset_cull(obj, eset, ei) : hooks.callback_eset_check(obj, eset, ei);
        if (!r) break;
    }
    return r;
}

bool vfx_callback_emitter_check(VfxSystem* sys, VfxEmitter* em, VfxEmitterInfo& emi, VfxHooks& hooks) {
    const VfxCallbackList& l = sys->emitter_check;
    if (l.count == 0) return true;
    bool r = true;
    for (uint32_t i = 0; i < l.count; ++i) {
        VfxCallbackObject* obj = l.items[i];
        r = is_gsys(obj) ? true : hooks.callback_emitter_check(obj, em, emi);   // gsys +0x100: return 1
        if (!r) break;
    }
    return r;
}

void vfx_callback_renderer_prepare(VfxSystem* sys, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks) {
    const VfxCallbackList& l = sys->renderer_prepare;
    for (uint32_t i = 0; i < l.count; ++i) {
        VfxCallbackObject* obj = l.items[i];
        if (is_gsys(obj)) hooks.gsys_renderer_prepare(obj, r, ri);
        else hooks.callback_renderer_prepare(obj, r, ri);
    }
}

bool vfx_callback_renderer_check(VfxSystem* sys, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks) {
    const VfxCallbackList& l = sys->renderer_check;
    if (l.count == 0) return true;
    bool ok = true;
    for (uint32_t i = 0; i < l.count; ++i) {
        VfxCallbackObject* obj = l.items[i];
        ok = is_gsys(obj) ? gsys_renderer_draw_check(r, ri, hooks) : hooks.callback_renderer_check(obj, r, ri);
        if (!ok) break;
    }
    return ok;
}

bool vfx_callback_renderer_check_cmd(VfxSystem* sys, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri,
                                     VfxHooks& hooks) {
    const VfxCallbackList& l = sys->renderer_check_cmd;
    bool all = true;
    for (uint32_t i = 0; i < l.count; ++i) {
        VfxCallbackObject* obj = l.items[i];
        const bool ok = is_gsys(obj) ? true : hooks.callback_renderer_check_cmd(obj, cmd, r, ri);  // gsys: 1
        all = all && ok;                                                   // and w, no break
    }
    return all;
}

// ---- the binds and notifications (0x812adae0..0x812ae2d4) ----

void vfx_callback_renderer_bind(VfxSystem* sys, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks) {
    const VfxCallbackList& l = sys->renderer_bind;
    for (uint32_t i = 0; i < l.count; ++i) {
        VfxCallbackObject* obj = l.items[i];
        if (is_gsys(obj)) hooks.gsys_renderer_bind(obj, cmd, r, ri);
        else hooks.callback_renderer_bind(obj, cmd, r, ri);
        VfxCallbackDrawArgs args = vfx_callback_draw_args(ri);             // built after +0x130, per object
        if (!is_gsys(obj))                                                 // gsys +0x138: ret
            hooks.callback_renderer_bind_pass(obj, cmd, r, ri.draw_pass, ri.method_mask, args);
    }
}

void vfx_callback_renderer_post(VfxSystem* sys, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks) {
    const VfxCallbackList& l = sys->renderer_post;
    for (uint32_t i = 0; i < l.count; ++i) {
        VfxCallbackObject* obj = l.items[i];
        if (!is_gsys(obj)) hooks.callback_renderer_post(obj, cmd, r, ri);    // gsys +0x148: ret
    }
}

void vfx_callback_eset_begin(VfxSystem* sys, VfxCmd8 cmd, VfxEmitterSet* eset, VfxEsetInfo& ei, VfxHooks& hooks) {
    notify(sys->eset_begin, 0x190, cmd, eset, &ei, hooks);
}
void vfx_callback_eset_end(VfxSystem* sys, VfxCmd8 cmd, VfxEmitterSet* eset, VfxEsetInfo& ei, VfxHooks& hooks) {
    notify(sys->eset_end, 0x198, cmd, eset, &ei, hooks);
}
void vfx_callback_emitter_begin(VfxSystem* sys, VfxCmd8 cmd, VfxEmitter* em, VfxEmitterInfo& emi, VfxHooks& hooks) {
    notify(sys->emitter_begin, 0x1a0, cmd, em, &emi, hooks);
}
void vfx_callback_emitter_end(VfxSystem* sys, VfxCmd8 cmd, VfxEmitter* em, VfxEmitterInfo& emi, VfxHooks& hooks) {
    notify(sys->emitter_end, 0x1a8, cmd, em, &emi, hooks);
}

void vfx_callback_pass_bind(VfxSystem* sys, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks) {
    VfxCallbackDrawArgs args = vfx_callback_draw_args(ri);                 // built once, before the loop
    const VfxCallbackList& l = sys->pass_bind;
    for (uint32_t i = 0; i < l.count; ++i) {
        VfxCallbackObject* obj = l.items[i];
        const int32_t p = ri.renderer_pass;
        const int32_t rem = p % 64;                                        // and #0x3f / csneg
        const uint64_t bit = 1ull << ((uint32_t)rem & 63);
        if (is_gsys(obj)) hooks.gsys_pass_bind(obj, cmd, r, ri.draw_pass, bit, args);
        else hooks.callback_pass_bind(obj, cmd, r, ri.draw_pass, bit, args);
    }
}

}  // namespace hr::port::vfx

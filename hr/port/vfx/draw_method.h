// Verified bitwise 2026-11-27: the camera eye (fnmadd 0x8027c1c8.., fmls 0x8027c58c..0x8027c5c4) and the list key
// (0x8027cf0c..0x8027cf24) on math/a64_arith.h / a64_fused.h in the code's operand order (NaN results A64's; the key
// differed on 17 of 5000 list builds); tests/vfx_draw_list seeds 1..3, 5000 cases of each of 8 kinds: 0 differ.
// Verified against 0x8027be40..0x8027d040 by line on 2026-11-27: 4 deviations fixed
//   0x8027c1c8 / 0x8027c208 / 0x8027c218 fnmadd: fma(-n, m, -a), was -fma(n, m, a) (an exact zero eye term was -0)
//   0x8027c0c8 / 0x8027c110 / 0x8027c2a8 smaddl: by_method's clamped view-set / fog index is sign-extended
//   0x8027ce48 asr: the sort's depth limit from the signed entry count (clz 64 for 0)
//   the manager: [[g_84ca2bc8]] and [g_84ea2ea8] are one variable (g_84ca2bc8 is its GOT slot), documented
// Tested by unicorn differential (vfx_draw_list test: hr/port/tests/vfx_draw_list/).
// The Vfx3 draw-method entries of the render layer and the per-call draw list: span 0x8027be40..0x8027d040
// (vfx_group_has_emitters, vfx_draw_by_method, the two per-core setters, vfx_draw_scene_method, vfx_draw_method,
// draw_method_dispatch, vfx_draw_list_reset / _sort / _build). Likely original unit: the game's vfx draw adapter
// (gsys) around nn::vfx3::System::Draw (I).
//
// What decides the draws (C unless marked): an entry draws the effects of one draw method (= one emitter DrawPass,
// mask 1 << method) into the target the caller has bound. It returns unless the view draws vfx (view +0x54de bits 0
// and 1), the manager enables the method (+0x13ec) and some group of the view (or the system's last group) has an
// emitter set with the method bit (vfx_group_has_emitters). It sets the core's two system slots, builds the camera
// block CB from the view's camera, and calls the dispatch. The dispatch makes the view parameters, gathers every
// emitter set of the view's groups (+ the last group for by_method and scene views with flag bit 2) that is alive,
// not stopped, in the manager's eset mask and the method, into the core's draw list with a depth key, sorts it
// (engine sort, hook), and draws each set through vfx_draw (eset_draw.cpp).
#pragma once

#include <cstdint>

#include "port/vfx/hooks.h"
#include "port/vfx/types.h"

namespace hr::port::vfx {

/// vfx_group_has_emitters 0x8027be40: some entry of the system's mask table has [entry+0x38][group] & mask
bool vfx_group_has_emitters(const VfxSystem* sys, int32_t group, uint64_t mask);

/// f_8007f690 0x8007f690: the system's last group (group_count - 1)
inline int32_t vfx_last_group(const VfxSystem* sys) { return sys->group_count - 1; }

/// f_8027c310 0x8027c310: [sys+0x900][core] = value
inline void vfx_core_slot_set(VfxSystem* sys, int32_t core, int64_t value) {
    sys->core_slot_900[core] = (uint64_t)value;
}
/// vfx_core_texture_set 0x8027c320: [sys+0x918][core] = value
inline void vfx_core_texture_set(VfxSystem* sys, int32_t core, int64_t value) {
    sys->core_texture_918[core] = (uint64_t)value;
}

/// vfx_draw_by_method 0x8027bfe0 (pass_fog_water: methods 5 and 3; pass_reduce_prepass: 0x16).
/// fog = a0, gfx = a1, index = a2 (the fog / view set record), method = a3, view = a4, views = a5, width / height
/// = a6 / a7 (CB+0x7c / +0x80, ucvtf). mgr = [[g_84ca2bc8]] = [g_84ea2ea8].
void vfx_draw_by_method(const VfxFogSet& fog, VfxGfxContext* gfx, uint32_t index, uint32_t method, VfxDrawView& view,
                        const VfxViewSet& views, uint32_t width, uint32_t height, VfxManager& mgr, VfxHooks& hooks);

/// vfx_draw_scene_method 0x8027c330 (view = a0, gfx = a1, views = a2, method = a3, variation = a4 (CB+0xc0), a5
/// unused, ctx = a6 (may be null), kind = a7). gate_mgr = [g_84ea2ea8] (null: no draw), mgr = [[g_84ca2bc8]] (the same
/// variable, re-read after the gate; null: the engine faults at 0x8027c5d8, the port returns).
void vfx_draw_scene_method(VfxDrawView& view, VfxGfxContext* gfx, const VfxViewSet& views, uint32_t method,
                           uint32_t variation, VfxPassContext* ctx, uint32_t kind, const VfxManager* gate_mgr,
                           VfxManager* mgr, VfxHooks& hooks);

/// draw_method_dispatch 0x8027c9e0 (mgr, gfx, groups = the view's group words, count, mask, CB, last group flag)
void draw_method_dispatch(VfxManager& mgr, VfxGfxContext* gfx, const int32_t* groups, int32_t count, uint32_t mask,
                          VfxCameraBlock& cb, bool last_group, VfxHooks& hooks);

/// vfx_draw_list_build 0x8027ce80: the group's emitter sets into the core's list (group mask = mgr +0x1370)
void vfx_draw_list_build(VfxSystem* sys, int32_t group, uint64_t method_mask, uint64_t group_mask,
                         const VfxDrawContext& ctx, int32_t core, VfxHooks& hooks);
/// vfx_draw_list_sort 0x8027ce10
void vfx_draw_list_sort(VfxSystem* sys, int32_t core, VfxHooks& hooks);
/// vfx_draw_list_reset 0x8027cdc0: end = begin
void vfx_draw_list_reset(VfxSystem* sys, int32_t core);
/// vfx_draw_method 0x8027c880: the method info, then vfx_draw per list entry
void vfx_draw_method(VfxSystem* sys, VfxCmd8 cmd, int32_t pass, uint64_t mask, const VfxDrawContext& ctx, int32_t core,
                     VfxHooks& hooks);

}  // namespace hr::port::vfx

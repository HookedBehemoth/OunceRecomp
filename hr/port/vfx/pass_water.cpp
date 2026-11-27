// Verified against 0x80279400..0x802795b4, 0x802795c0..0x80279898 and 0x83539270..0x83539288 by line on 2026-11-27:
// 0 deviations fixed. Listed deviation (kept): with a water mask set and no manager the engine faults at 0x802795a0
// (ldrb [mgr+0x137a]); the port returns there.
// Tested by unicorn differential (vfx_pass_water test: hr/port/tests/vfx_pass_water/).
// Sections (see pass_water.h for the unit):
//   pass_water               0x80279400..0x802795b4
//   vfx_draw_methods_14_15   0x802795c0..0x80279724 (f_802795c0)
//   vfx_draw_methods_11_12   0x80279730..0x80279898 (f_80279730)
//   vfx_colour_writes_set    0x83539270..0x83539288 (f_83539270)
#include "port/vfx/pass_water.h"

#include "port/vfx/draw_method.h"

namespace hr::port::vfx {
namespace {

/// ManagerFlag-like bits of mgr +0x1378 read as bytes here (C): +0x137a bit 4, +0x137b bit 0
constexpr uint32_t kMgrWaterEffectsAlways = 1u << 20;   // pass_water 0x802795a4: the kind 1 / 2 pairs despite a mask
constexpr uint32_t kMgrNoViewMethods = 1u << 24;        // f_802795c0 0x802795f0 / f_80279730 0x80279760: return

/// The mask bits of the water object of the view set record (rec +0x5338; its +0x510 / +0xaa8 words, low 5 bits)
constexpr uint32_t kWaterMaskBits = 0x1f;

/// The body of f_802795c0 / f_80279730 (the same instructions but for the methods, the kind and which s0 / s1 they
/// load, which vfx_draw_view_kind_method does not read)
void draw_method_pair(const VfxViewSetHolder& holder, VfxGfxContext* gfx, VfxDrawView& view, bool draw_view,
                      uint32_t method_a, uint32_t method_b, int32_t kind, VfxManager* mgr,
                      const VfxPrimitiveTextures& prims, VfxHooks& hooks) {
    if (mgr && (mgr->flags & kMgrNoViewMethods)) return;                  // ldrb +0x137b, tbz #0
    if (!draw_view) {                                                       // tbz w4 / w5, #0
        vfx_draw_scene_method(view, gfx, *holder.views, method_a, 0, nullptr, 0, mgr, mgr, hooks);
        vfx_draw_scene_method(view, gfx, *holder.views, method_b, 0, nullptr, 0, mgr, mgr, hooks);
        return;
    }
    const uint8_t* R = view.camera;                                         // x22
    const uint8_t* rows = R;                                                // x4
    if (mgr) {
        vfx_colour_writes_set(false, gfx, hooks);
        rows = view.camera;                                                 // re-read after the call
    }
    vfx_draw_view_kind_method(view, gfx, method_a, kind, rows, rows + 0x1a8, R + 0x60, -1, mgr, prims, hooks);
    rows = view.camera;                                                     // re-read
    vfx_draw_view_kind_method(view, gfx, method_b, kind, rows, rows + 0x1a8, R + 0x60, -1, mgr, prims, hooks);
    if (mgr) vfx_colour_writes_set(true, gfx, hooks);                       // tail call
}

}  // namespace

// ---- f_83539270 (0x83539270..0x83539288) ----

void vfx_colour_writes_set(bool on, VfxGfxContext* gfx, VfxHooks& hooks) {
    if (!gfx) return;                                                       // cbz x2
    hooks.colour_write_mask(reinterpret_cast<VfxCmd8>(gfx) + 8, on ? 0xfu : 0u);   // csel w1, #0xf, wzr, ne
}

// ---- f_802795c0 (0x802795c0..0x80279724) ----

void vfx_draw_methods_14_15(const VfxViewSetHolder& holder, VfxGfxContext* gfx, VfxDrawView& view, bool draw_view,
                            VfxManager* mgr, const VfxPrimitiveTextures& prims, VfxHooks& hooks) {
    draw_method_pair(holder, gfx, view, draw_view, 0x14, 0x15, 1, mgr, prims, hooks);
}

// ---- f_80279730 (0x80279730..0x80279898) ----

void vfx_draw_methods_11_12(const VfxViewSetHolder& holder, VfxGfxContext* gfx, VfxDrawView& view, bool draw_view,
                            VfxManager* mgr, const VfxPrimitiveTextures& prims, VfxHooks& hooks) {
    draw_method_pair(holder, gfx, view, draw_view, 0x11, 0x12, 2, mgr, prims, hooks);
}

// ---- pass_water (0x80279400..0x802795b4) ----

void pass_water(const VfxWaterDrawer& drawer, VfxGfxContext* gfx, const VfxViewSet& views, VfxDrawView& view,
                uint32_t index, VfxPassContext* ctx, VfxManager* mgr, const VfxPrimitiveTextures& prims,
                VfxHooks& hooks) {
    if (drawer.pre_draw != 0)                                               // B1: blr [a0+0x150]
        hooks.water_pre_draw(drawer.pre_draw, gfx, &views, &view, index, ctx);

    // B2: the view set record (cmp, csel lo, smaddl: the clamped index sign-extended), its water object's masks
    const uint32_t i = index < views.count ? index : 0;
    const uint8_t* rec = views.records + (int64_t)(int32_t)i * (int64_t)kViewSetRecordSize;
    const uint8_t* water = load<const uint8_t*>(rec, 0x5338);
    const uint32_t water_mask = load<uint32_t>(water, 0x510) | load<uint32_t>(water, 0xaa8);

    bool pairs = (water_mask & kWaterMaskBits) == 0;
    if (!pairs) {
        if (!mgr) return;                                                   // B11: the engine faults at 0x802795a0
        pairs = (mgr->flags & kMgrWaterEffectsAlways) != 0;                 // ldrb +0x137a, tbnz #4
    }

    const uint8_t* R;                                                       // x22
    const uint8_t* rows;                                                    // x4
    bool mask_off;
    if (pairs) {                                                            // B3
        const VfxViewSetHolder& holder =
            *reinterpret_cast<const VfxViewSetHolder*>(drawer.scene + 0x1b58);
        vfx_draw_methods_14_15(holder, gfx, view, true, mgr, prims, hooks);     // w4 = 1, w5 = 0
        vfx_draw_methods_11_12(holder, gfx, view, true, mgr, prims, hooks);     // w5 = 1, w6 = 0
        R = view.camera;                                                    // ldr x22, [x24, #0x18]!
        mask_off = mgr != nullptr && gfx != nullptr;                        // 0x802794e4 cbz [x23], B4 cbz x19
    } else {                                                                // B12
        R = view.camera;
        mask_off = gfx != nullptr;                                          // B4
    }
    if (mask_off) {
        vfx_colour_writes_set(false, gfx, hooks);                           // f_80105fa0(gfx + 8, 0) at 0x802794f4
        rows = view.camera;                                                 // 0x802794f8 re-read
    } else {
        rows = R;                                                           // B9
    }

    // B6: methods 0xc / 0xd, kind 3 (the second call re-reads [view+0x18]; x6 = R + 0x60 for both)
    vfx_draw_view_kind_method(view, gfx, 0xc, (int32_t)VfxViewKind::kDepth, rows, rows + 0x1a8, R + 0x60, -1, mgr,
                              prims, hooks);
    rows = view.camera;
    vfx_draw_view_kind_method(view, gfx, 0xd, (int32_t)VfxViewKind::kDepth, rows, rows + 0x1a8, R + 0x60, -1, mgr,
                              prims, hooks);
    if (gfx && mgr) hooks.colour_write_mask(reinterpret_cast<VfxCmd8>(gfx) + 8, 0xf);   // tail call at 0x80279578
}

}  // namespace hr::port::vfx

// UNVERIFIED: written from the listings on 2026-11-27, not yet checked by line or run against the image.
// Sections (see water_caller.h for the unit):
//   pass_water_caller 0x80279b30..0x80279c60
#include "port/vfx/water_caller.h"

#include "port/vfx/draw_method.h"

namespace hr::port::vfx {

void pass_water_caller(uint64_t a0, VfxGfxContext* gfx, const VfxViewSet& views, VfxDrawView& view, uint64_t a4,
                       VfxPassContext& ctx, const VfxManager& gate_mgr, VfxManager* mgr, VfxHooks& hooks) {
    const int32_t key = ctx.pass_key;
    if (key == 1) {
        vfx_draw_scene_method(view, gfx, views, 0xc, 0, &ctx, 0, &gate_mgr, mgr, hooks);
        vfx_draw_scene_method(view, gfx, views, 0xd, 0, &ctx, 0, &gate_mgr, mgr, hooks);
        // and #0x1fffff8, and #0xff00000f: bit 3 set, bit 24 clear (re-read after the two draws)
        if ((gate_mgr.flags & 0x1fffff8u & 0xff00000fu) != 8) return;
        vfx_draw_scene_method(view, gfx, views, 0x14, 0, &ctx, 0, &gate_mgr, mgr, hooks);
        vfx_draw_scene_method(view, gfx, views, 0x15, 0, &ctx, 0, &gate_mgr, mgr, hooks);
        return;
    }
    if ((uint32_t)(key - 2) <= 1) hooks.pass_water(a0, gfx, &views, &view, a4, &ctx);
}

}  // namespace hr::port::vfx

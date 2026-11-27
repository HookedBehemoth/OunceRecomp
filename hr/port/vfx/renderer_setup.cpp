// Verified against the phase-2 edit (the resource's +0x358 at 0x805e5ad4 through vfx_resource_bind) by line on 2026-11-27: 0 deviations fixed
// Verified against vfx_renderer_draw_setup 0x805e5a30..0x805e5bc8 by line on 2026-11-27: 1 deviation fixed
//   - f_812ac560's byte is tested by bit 0 (tbnz / tbz w0, #0), not != 0
// Sections (see renderer_setup.h for the unit):
//   f_805e5a20 (inline in the header)
//   vfx_renderer_draw_setup 0x805e5a30..0x805e5bc8
#include "port/vfx/renderer_setup.h"

#include "port/vfx/eset_draw.h"
#include "port/vfx/particle_renderer.h"
#include "port/vfx/renderer_module.h"
#include "port/vfx/system_callbacks.h"

namespace hr::port::vfx {

bool vfx_renderer_draw_setup(VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks) {
    if (!vfx_bitmap64_test(&ri.method_mask, ri.renderer_pass)) return false;   // 0x805e5a30..0x805e5a58
    if (vfx_eset_owner_gated(ri.eset) & 1) {
        VfxRendererResource* res = vfx_renderer_resource(r);
        if (!res) return false;
        if (!hooks.resource_ready(res)) return false;
    }
    vfx_resource_bind(vfx_renderer_resource(r), cmd, r, ri, hooks);        // slot +0x2d0 again, no null check
    vfx_renderer_modules_360(r, cmd, ri, hooks);                           // slot +0x520
    if (vfx_callbacks_present(ri.system->renderer_bind)) vfx_callback_renderer_bind(ri.system, cmd, r, ri, hooks);
    // f_812ac560 returns the byte sys+0x480+[ri+0xa8] (sxtw); the caller tests its bit 0 (tbnz / tbz w0, #0)
    if (reinterpret_cast<const uint8_t*>(ri.system)[0x480 + (int64_t)ri.renderer_pass] & 1) {
        VfxPassDrawArgs args{ri.system, ri.eset, ri.emitter, r, ri.camera, ri.renderer_pass, ri.variation};
        vfx_pass_draw_callbacks(ri.system, cmd, args, hooks);
    }
    if (vfx_callbacks_present(ri.system->pass_bind)) vfx_callback_pass_bind(ri.system, cmd, r, ri, hooks);
    return true;
}

}  // namespace hr::port::vfx

// Verified against 0x802fd360..0x802fd730 by line on 2026-11-27: 0 deviations fixed; differential test tests/vfx_renderer_bind
// Sections (see renderer_state.h for the unit):
//   f_802fd360, f_802fd630, f_802fd640 (inline in the header)
//   vfx_render_state_bind (f_802fd650) 0x802fd650..0x802fd69c
//   vfx_renderer_program_bind (f_802fd6a0) 0x802fd6a0..0x802fd730
#include "port/vfx/renderer_state.h"

#include "port/vfx/agl_bind.h"
#include "port/vfx/gfx_bind.h"
#include "port/vfx/gsys_blend.h"
#include "port/vfx/renderer_module.h"
#include "port/vfx/system_callbacks.h"

namespace hr::port::vfx {

void vfx_render_state_bind(VfxCmd8 cmd, const VfxBlendStateObject* blend, const VfxDepthStateObject* depth,
                           const VfxRasterStateObject* raster, VfxBindHooks& hooks) {
    gfx_bind_blend_state(cmd, blend, hooks);
    gfx_bind_depth_state(cmd, depth, hooks);
    gfx_bind_polygon_state(cmd, raster, hooks);
}

void vfx_renderer_program_bind(VfxCmd8 cmd, VfxRenderer* r, const VfxGfxShader* shader, VfxRenderInfo& ri,
                               VfxHooks& hooks) {
    gfx_bind_program(cmd, shader, 0x1ff, hooks);
    vfx_renderer_modules_358(r, cmd, shader, ri, hooks);                   // blr [[r]+0x518] (r, cmd, r, shader, ri)
    if (vfx_callbacks_present(ri.system->program_bind))                    // f_812ac800 ([ri+0x38], ldr w, cset ne)
        vfx_callback_program_bind(ri.system, cmd, r, shader, ri, hooks);   // [ri+0x38] re-read
}

}  // namespace hr::port::vfx

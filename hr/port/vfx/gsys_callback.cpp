// UNVERIFIED: written from the listings on 2026-11-27, not yet checked by line or run against the image.
// Sections (see gsys_callback.h for the unit):
//   f_8002e240 0x8002e240..0x8002e3ec (the slot compares with g_84ca2cb0 / g_84ca2cb8 are the inlined f_808387d0 /
//   f_80559f60; every renderer vtable holds those, so both arms read the same fields)
//   f_8002e3f0 (inline in the header)
#include "port/vfx/gsys_callback.h"

#include "port/vfx/renderer_module.h"

namespace hr::port::vfx {

bool gsys_renderer_draw_check(VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks) {
    const uint32_t t = hooks.resource_type(vfx_renderer_resource(r));      // 0x8002e280
    if (t <= 0x19 && ((1u << t) & 0x02010010u)) {
        if (vfx_eset_value_360(ri.eset) != 0) return false;                // 0x8002e3b0
    }
    // (else f_8002e3f0 at 0x8002e2a8, result unused)
    if (!vfx_renderer_flag(r, 0)) return true;
    const VfxCameraBlock* cb = ri.camera;                                  // x21
    const int32_t dp = vfx_renderer_draw_pass(r);                          // w20
    const uint32_t t2 = hooks.resource_type(vfx_renderer_resource(r));     // 0x8002e2fc
    const uint32_t sel = cb->variation;                                    // [CB+0xc0]
    if (t2 <= 0x1c && ((1u << t2) & 0x14200000u)) {
        if (sel != 1 && vfx_renderer_flag(r, 1)) return false;             // 0x8002e388..0x8002e3ac
    } else if ((uint32_t)dp <= 0x16 && ((0x400082u >> dp) & 1) && sel == 1) {
        return false;                                                      // 0x8002e320..0x8002e33c
    }
    if (dp == 5 && cb->variation == 1 && vfx_renderer_flag(r, 2)) return false;   // 0x8002e340..0x8002e37c
    return true;
}

}  // namespace hr::port::vfx

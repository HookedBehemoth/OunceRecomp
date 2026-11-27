// Verified against 0x805e5a20..0x805e5bc8 (f_805e5a20, vfx_renderer_draw_setup) and f_812ac560 by line on 2026-11-27: 1 deviation fixed
//   - the per-DrawPass callbacks' gate tests bit 0 of the byte f_812ac560 returns (was != 0)
// The renderer's draw set-up and the VolumeRenderer's draw: span 0x805e5a20..0x805e5bc8 (f_805e5a20,
// vfx_renderer_draw_setup). Likely original unit: the game's renderer base (gsys, next to the gsys renderers) (I).
//
// What decides the draws (C): a renderer draws only when its (possibly rewritten) DrawPass ri.renderer_pass has its
// bit in the render info's method mask (1 << method): this is where an emitter of another DrawPass drops out. An
// owner-gated set also needs the renderer's resource present and ready. The rest is binds (phase 2, hooks): the
// resource's +0x358, the modules' +0x360, the system's +0x130 / +0x138 callbacks, the per-DrawPass callbacks, +0x140.
#pragma once

#include "port/vfx/hooks.h"
#include "port/vfx/types.h"

namespace hr::port::vfx {

/// vfx_renderer_draw_setup 0x805e5a30 (cmd, r, ri): false = no draw
bool vfx_renderer_draw_setup(VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks);

/// f_805e5a20 (VolumeRenderer slot +0x2b8): (r, cmd, ri) -> vfx_renderer_draw_setup(cmd, r, ri), nothing drawn here
inline void vfx_volume_renderer_draw(VfxRenderer* r, VfxCmd8 cmd, VfxRenderInfo& ri, VfxHooks& hooks) {
    vfx_renderer_draw_setup(cmd, r, ri, hooks);
}

}  // namespace hr::port::vfx

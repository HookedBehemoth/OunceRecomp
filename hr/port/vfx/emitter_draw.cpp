// UNVERIFIED: written from the listings on 2026-11-27, not yet checked by line or run against the image.
// Sections (see emitter_draw.h for the unit):
//   vfx_emitter_draw 0x81261320..0x812615b4
//   the +0x2b8 dispatch (blr at 0x81261444) by the ten renderer vtables
#include "port/vfx/emitter_draw.h"

#include <cstring>

#include "port/vfx/eset_draw.h"
#include "port/vfx/particle_renderer.h"
#include "port/vfx/renderer_module.h"
#include "port/vfx/renderer_setup.h"
#include "port/vfx/system_callbacks.h"

namespace hr::port::vfx {

void vfx_renderer_draw(VfxRenderer* r, VfxCmd8 cmd, VfxRenderInfo& ri, VfxHooks& hooks) {
    switch ((RendererVtable)r->vtable) {
    case RendererVtable::kParticle: vfx_particle_renderer_inst_draw(r, cmd, ri, hooks); return;
    case RendererVtable::kVolume: vfx_volume_renderer_draw(r, cmd, ri, hooks); return;
    case RendererVtable::kBase:
    case RendererVtable::kGsysA:
    case RendererVtable::kLight:
    case RendererVtable::kGsysB: return;                                   // +0x2b8: ret
    default: hooks.renderer_draw(r, cmd, ri); return;                      // stripes, the gsys mesh renderer
    }
}

void vfx_emitter_draw(VfxEmitter* em, VfxCmd8 cmd, VfxEmitterInfo& emi, VfxHooks& hooks) {
    if (vfx_eset_owner_gated(emi.eset) & 1) {
        if (!em->owner) return;
        if (!vfx_emitter_owner_ready(em->owner)) return;
    }
    if (vfx_callbacks_present(emi.system->emitter_begin)) vfx_callback_emitter_begin(emi.system, cmd, em, emi, hooks);

    VfxRenderInfo ri;                                                      // sp
    std::memset(&ri, 0, sizeof ri);
    std::memcpy(ri.head, emi.head, sizeof ri.head);
    ri.method_mask = emi.method_mask;
    ri.view = emi.view;
    ri.system = emi.system;
    ri.eset = emi.eset;
    ri.emitter = em;
    ri.emitter_1f8 = reinterpret_cast<uintptr_t>(em) + 0x1f8;
    ri.emitter_970 = reinterpret_cast<uintptr_t>(em) + 0x970;
    ri.emitter_988 = reinterpret_cast<uintptr_t>(em) + 0x988;
    ri.camera = emi.camera;
    ri.cache = emi.cache;
    ri.draw_pass = emi.draw_pass;
    ri.core = emi.core;
    ri.renderer_pass = -1;                                                 // mov w8, #-1; stp x8: +0xac = 0
    ri.variation = 0;
    ri.core_block_718 = emi.core_block_718;
    ri.core_entry_748 = emi.core_entry_748;
    ri.slot_708 = emi.slot_708;
    ri.core_block_760 = emi.core_block_760;

    const int64_t n = em->renderer_count;                                  // ldrsw once; subs-loop of n * 8 bytes
    VfxRenderer* const* it = em->renderers;
    for (uint64_t left = (uint64_t)n * 8; left != 0; left -= 8, ++it) {
        VfxRenderer* r = *it;
        ri.variation = (int32_t)emi.variation;
        ri.renderer_pass = vfx_renderer_draw_pass(r);                      // slot +0x3b0
        if (!vfx_renderer_has_variation(r, ri.variation)) ri.variation = 0;    // slot +0x300
        vfx_renderer_modules_340(r, ri, hooks);                            // slot +0x500 (r, r, ri)
        if (vfx_callbacks_present(ri.system->renderer_prepare))
            vfx_callback_renderer_prepare(ri.system, r, ri, hooks);
        if (!vfx_renderer_modules_348(r, ri, hooks)) continue;             // slot +0x508
        if (vfx_callbacks_present(ri.system->renderer_check) && !vfx_callback_renderer_check(ri.system, r, ri, hooks))
            continue;
        if (!vfx_renderer_modules_350(r, cmd, ri, hooks)) continue;        // slot +0x510 (r, cmd, r, ri)
        if (vfx_callbacks_present(ri.system->renderer_check_cmd) &&
            !vfx_callback_renderer_check_cmd(ri.system, cmd, r, ri, hooks))
            continue;
        vfx_renderer_draw(r, cmd, ri, hooks);
    }
    emi.cache = ri.cache;                                                  // 0x81261560..0x81261578
    if (vfx_callbacks_present(emi.system->emitter_end)) vfx_callback_emitter_end(emi.system, cmd, em, emi, hooks);
}

}  // namespace hr::port::vfx

// UNVERIFIED: written from the listings on 2026-11-27, not yet checked by line or run against the image.
// Sections (see eset_draw.h for the unit):
//   vfx_draw 0x81270d60..0x81270fd0 (f_812721d0 at 0x81270e74 is a bare ret: not called here)
//   f_81270d40, f_81271130, f_81272400: inline in eset_draw.h
// NaN: the alpha gate is fcmp + b.ls, so a NaN alpha draws.
#include "port/vfx/eset_draw.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"
#include "port/vfx/emitter_draw.h"
#include "port/vfx/system_callbacks.h"

namespace hr::port::vfx {

void vfx_draw(VfxEmitterSet* eset, VfxCmd8 cmd, int32_t pass, uint64_t mask, VfxMethodInfo& mi, int32_t core,
              VfxHooks& hooks) {
    if (eset->hidden & 1) return;
    if (eset->stopped & 1) return;
    if (eset->owner_gated == 1) {
        if (!eset->owner) return;
        if (!vfx_eset_owner_ready(eset->owner)) return;
    }
    const float a = std::fabs(eset->alpha);
    if (a <= f32_from_bits(0x34000000)) return;                            // b.ls: false for NaN

    VfxSystem* sys = mi.system;
    VfxEsetInfo ei;                                                        // x29-0x80
    std::memset(&ei, 0, sizeof ei);
    std::memcpy(ei.head, &mi, sizeof ei.head);
    ei.method_mask = mask;
    ei.view = mi.view;
    ei.system = mi.system;
    ei.camera = mi.camera;
    ei.cache_q0 = mi.cache.q0;
    ei.cache_w8 = mi.cache.w8;
    ei.cache_wc = mi.cache.wc;
    ei.draw_pass = pass;
    ei.core = core;
    ei.zero = 0;
    ei.core_block_718 = mi.core_block_718;
    ei.core_entry_748 = mi.core_entry_748;
    ei.slot_708 = mi.slot_708;

    if (vfx_callbacks_present(sys->eset_check) && !vfx_callback_eset_check(mi.system, eset, ei, hooks)) return;
    if (vfx_callbacks_present(mi.system->eset_begin)) vfx_callback_eset_begin(mi.system, cmd, eset, ei, hooks);

    VfxEmitterInfo emi;                                                    // sp
    std::memset(&emi, 0, sizeof emi);
    std::memcpy(emi.head, &mi, sizeof emi.head);
    emi.method_mask = mask;
    emi.view = mi.view;
    emi.system = mi.system;
    emi.eset = eset;
    emi.camera = mi.camera;
    emi.cache = mi.cache;
    emi.core = core;
    emi.draw_pass = pass;
    emi.variation = mi.variation;
    emi.core_block_718 = mi.core_block_718;
    emi.core_entry_748 = mi.core_entry_748;
    emi.slot_708 = mi.slot_708;
    emi.core_block_760 = mi.core_block_760;

    if (eset->emitter_count >= 1) {
        for (int64_t i = 0; i < (int64_t)eset->emitter_count; ++i) {      // ldrsw [eset+0x20] re-read
            VfxEmitter* em = eset->emitters[i];
            if (!em) break;
            if (!(em->method_mask & mask)) continue;
            if (vfx_callbacks_present(mi.system->emitter_check) &&
                !vfx_callback_emitter_check(mi.system, em, emi, hooks))
                continue;
            vfx_emitter_draw(em, cmd, emi, hooks);
        }
    }
    mi.cache = emi.cache;                                                  // 0x81270f7c..0x81270f90
    if (vfx_callbacks_present(mi.system->eset_end)) vfx_callback_eset_end(mi.system, cmd, eset, ei, hooks);
}

}  // namespace hr::port::vfx

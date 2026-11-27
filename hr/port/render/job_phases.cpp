// job_phase_per_list 0x800766e0 (see render/job_phases.h). Block names are the lifter's (B0..B60).
#include "port/render/job_phases.h"

namespace hr::port::render {

namespace {

using shadow::ViewElement;

constexpr uint32_t kCameraStride = 0x480;
constexpr int32_t kLastIndex = 0x2a;         // cmp w21, #0x2a; b.gt / cmp w21, #0x2b; b.lt
constexpr int32_t kListenerFirst = 11;       // subs w4, w21, #0xb
constexpr uint64_t kBlockStride = 0x600;

void run_index(PassPipeline& l, ViewElement& e, int32_t i, const PhaseHooks& h, const PassKeyImage& img,
               const PassSetupHooks& ph, const shadow::CascadePassKey* residue) {
    if (i >= kListenerFirst) {                                             // B4..B15, B51
        if (l.listener != 0 && h.listener_job) h.listener_job(l, e, (uint32_t)(i - kListenerFirst));
        return;
    }
    if ((uint32_t)i > 9) return;                                           // B18: cmp w21, #9; b.hi
    switch (i) {
    case 0:                                                                // B20
        if (h.view_block_write) h.view_block_write(e);
        break;
    case 1: {                                                              // B29..B36
        const ViewItemSet* x = l.items;
        if (x == nullptr) break;
        if (l.item_settings->unk_900 != 1) break;
        if (x->unk_2468 == 0) break;
        const uint32_t m = x->unk_246c;
        if (!(m > 3 || m == 2)) break;                                     // cmp #3; ccmp #2, #4, ls; b.ne
        const int32_t n = x->item_count;
        if (n == 0) break;
        const uint64_t cam = e.cameras + (uint64_t)e.camera_index * kCameraStride;   // umaddl
        const uint8_t slot = e.view_slot;
        for (int32_t k = 0; k < n; k++)                                    // (n < 0: not modelled)
            if (h.item_update) h.item_update(x->items[k], slot, cam);
        break;
    }
    case 2:                                                                // B25
        if (h.shadow_bind) h.shadow_bind(l, e);
        break;
    case 3:                                                                // B26, B55, B56
        if (h.shadow_update) h.shadow_update(l, e);
        if (l.unk_3100 != 0 && l.probe_settings->unk_5e0 == 1 && h.object_3100_update)
            h.object_3100_update(l.unk_3100, e.view_slot, e.cameras);
        break;
    case 4: {                                                              // B21..B23, B54
        if (h.view_flags_update) h.view_flags_update(l, e);
        if (h.view_passes)
            h.view_passes(l, e);
        else
            view_passes_create(l, e, img, ph, residue);
        const PassConfig& c = *l.config;
        const uint32_t slot = e.view_slot;
        const uint32_t at = c.entry_count > slot ? slot : 0u;              // csel hi
        uint32_t bit = 0;
        if ((l.unk_3b14 >> 19) & 1) {                                      // ldrb +0x3b16; tbz #3
            const QueueLayer& layer = *l.layer;
            const int64_t s = e.queue_set;                                 // ldrsb
            const int64_t set = layer.view_limit > (uint32_t)s ? s : 0;
            bit = ((uint32_t)layer.views[set].queues[0].flags << 3) & 0x10;   // ldrb +0x1e0; lsl #3; and #0x10
        }
        PassConfigEntry& entry = c.entries[at];
        entry.unk_1c8 = (entry.unk_1c8 & ~0x10u) | bit;
        break;
    }
    case 5:                                                                // B37
        if (h.slot_update) h.slot_update(l, e.view_slot);
        break;
    case 6:                                                                // B38, B57, B58
        if (l.unk_3b70 != 0 && l.settings->unk_680 == 1 && h.object_3b70_update)
            h.object_3b70_update(l.unk_3b70, e.view_slot, e.cameras);
        break;
    case 7:                                                                // B28
        if (h.view_update_1a98) h.view_update_1a98(l, e);
        break;
    case 8: {                                                              // B40..B47, B59, B60
        if (!(e.unk_54dc & 4)) break;
        if (l.unk_3108 != 0 && l.probe_settings->unk_480 == 1 && h.object_3108_update)
            h.object_3108_update(l.unk_3108);
        const ProbeSet* x = l.probes;
        if (x == nullptr) break;
        if (l.probe_settings->unk_540 != 1) break;
        const int32_t n = x->block_count;
        if (n == 0) break;
        for (int32_t k = 0; k < n; k++)                                    // (n < 0: not modelled)
            if (h.probe_block_write) h.probe_block_write(x->blocks + (uint64_t)k * kBlockStride);
        break;
    }
    case 9:                                                                // B24
        if (h.view_update_19e8) h.view_update_19e8(l, e, (l.unk_3b14 >> 5) & 1);
        break;
    default:
        break;
    }
}

}  // namespace

void job_phase_per_list(PassPipeline& l, const PhaseHooks& h, const PassKeyImage& img, const PassSetupHooks& ph,
                        const shadow::CascadePassKey* residue) {
    const int32_t n = l.element_count;                                     // ldrsw
    for (int32_t k = 0; k < n; k++) {                                      // B2, B48 (n < 0: not modelled)
        ViewElement& e = l.elements[k];
        if (!(e.unk_54dc & 1)) continue;                                   // B2
        const uint32_t slot = e.view_slot;
        ClaimSlot& c = l.claims[l.claim_limit > slot ? slot : 0u];         // B3: csel hi
        int32_t i = (int32_t)c.phase++;                                    // ldadd
        if (i > kLastIndex) continue;
        do {
            run_index(l, e, i, h, img, ph, residue);
            i = (int32_t)c.phase++;                                        // B16
            if (h.yield) h.yield();
        } while (i <= kLastIndex);
    }
}

}  // namespace hr::port::render

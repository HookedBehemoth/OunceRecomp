// Verified by line on 2026-11-27 (see view_slots_env_write.h)
#include "port/water/view_slots_env_write.h"

namespace hr::port::water {

namespace {

/// One override: the address into slot k, the slot's state bit 0 cleared (str, ldrb, and #0xfe, strb)
inline void slot_set(ViewSystemSlots* slots, int k, uint64_t texture) {
    slots->texture[k] = texture;
    slots->state[k].bits = (uint8_t)(slots->state[k].bits & 0xfe);
}

}  // namespace

void view_system_slots_env_write(const SlotSource* src, const SlotScene* scene, const SlotCtx* ctx,
                                 ViewSystemSlots* slots, const SlotWaterSim* sim) {
    // B0 0x803503d8..0x803503f4: the loads kept in registers
    const SlotSky* sky = scene->sky;                           // x10
    uint8_t flags = slots->flags;                              // w9
    const SystemTextureSet* g = system_texture_set();          // x19
    const uint32_t sky_flags = sky->flags;                     // w14
    const uint64_t g_slot16 = g->slot16;                       // x12
    uint64_t slot26 = g->slot26_default;                       // x8

    // B0..B2: slot 24, the sky LUT (tbz w14, #2; and #0x60; ccmp with w9 & 2)
    if ((sky_flags & 4u) && (sky_flags & 0x60u) != 0 && (flags & ViewSlotsFlag::kLocked) == 0)
        slot_set(slots, SystemSlot::kUser0, sky->lut + 8);

    // B3, B4: slots 25 and 12
    const uint8_t view = slots->view;                          // w10
    if ((flags & ViewSlotsFlag::kLocked) == 0) {
        const SlotObjectBd0* o = scene->bd0;
        const uint64_t off = o->count > 1u ? 0x1e0u : 0u;      // cmp w15, #1; csel hi
        slot_set(slots, SystemSlot::kUser1, o->entries + off + 0xc8);
        const uint64_t first = *reinterpret_cast<const uint64_t*>(scene->bd0->entries);   // reloaded at 0x80350460
        slot_set(slots, SystemSlot::kUnk12, first + 0xf8);
    }

    // B5..B9, B20..B22: slot 13 (the water sim's output while its timer runs) and slot 16
    uint64_t sim_texture;                                      // x13
    bool to_slot13;
    if (!(sim->timer <= 0.0f)) {                               // fcmp s0, #0.0; b.ls: not taken on NaN
        const uint32_t v = sim->view_count > view ? view : 0u; // cmp w13, w10; csel hi
        sim_texture = (uint64_t)v * kSimRecordSize + sim->records + kSimRecordOutputView;   // umaddl, add
        to_slot13 = true;
    } else {
        sim_texture = system_texture_set()->water_sim_default; // B20: [g_84ea1ba8] re-read, +0x18
        to_slot13 = sim_texture != 0;
    }
    if (to_slot13) {
        if ((flags & ViewSlotsFlag::kLocked) == 0) {           // B7
            slot_set(slots, SystemSlot::kGbufferShadow, sim_texture);
            if (g_slot16 != 0) slot_set(slots, SystemSlot::kUnk16, g_slot16);   // B8 cbz x12, B9
        }
    } else if (g_slot16 != 0 && (flags & ViewSlotsFlag::kLocked) == 0) {        // B21: ccmp, b.eq B9
        slot_set(slots, SystemSlot::kUnk16, g_slot16);
    }

    // B10..B15, B23..B25: slot 22
    if ((src->flags & SlotSourceFlag::kNoSlot22) == 0) {
        const SlotObjectBf0* c = scene->bf0;
        const uint64_t* p = nullptr;                           // x11
        bool have = true;
        if (c->flags & 1u) {
            p = &c->texture;                                   // B12: add x11, x12, #0x10
        } else {
            const SlotCtxObject* o = view_ctx_object_get(&ctx->sub);   // B23 bl f_836211c0
            if (!o) {
                flags = slots->flags;                          // B25: ldrb w9, [x3, #0xa]
                have = false;
            } else {
                const SlotCtxObject* o2 = view_ctx_object_get(&ctx->sub);   // B24, the second call
                const int pick = (o2->flags & 1u) ? 1 : 0;     // tst w8, #1; csel 0x28 / 0x30 on x19 + 8
                flags = slots->flags;                          // ldrb w9, [x3, #0xa]
                p = &g->slot22[pick];
            }
        }
        if (have) {
            const uint64_t t = *p;                             // B13 ldr x11, [x11]
            if (t != 0 && (flags & ViewSlotsFlag::kLocked) == 0) slot_set(slots, SystemSlot::kUnk22, t);
        }
    }

    // B16..B18: slots 14 and 26
    if ((flags & ViewSlotsFlag::kLocked) == 0) {
        const SlotObjectBd8* o = scene->bd8;
        const uint64_t v = o->count > view ? view : 0u;        // cmp w11, w10; csel hi
        const uint64_t e = *reinterpret_cast<const uint64_t*>(o->entries + (v << 5) + 0x10);
        slot_set(slots, SystemSlot::kUnk14, e + 0x200);
        if (src->flags & SlotSourceFlag::kOwnSlot26) slot26 = reinterpret_cast<uint64_t>(src) + 0x10;   // tst #1; csel eq
        if (slot26 != 0) slot_set(slots, SystemSlot::kUnk26, slot26);
    }
}

}  // namespace hr::port::water

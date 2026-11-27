// model_lds_casters_add_a 0x80521420 and draw_binding_entries_init 0x80521a70's entries loop, in address order; the
// overview and the verified ranges are in model/unit_draw.h.
#include "port/model/unit_draw.h"


namespace hr::port::model {

using render::PathFlag::kGates;

// ==== model_lds_casters_add_a 0x80521420 ==============================================================================

/// The gate: either mode byte's bit 0 (0x80521440..0x8052145c), then the body. Called from cull_cpu_shapes' region F
/// (0x800a3130) with bit 2, the local depth shadow caster bit.
uint32_t model_lds_casters_add_a(LocalDepthShadow& sb, const ShadowModel& model, uint32_t bit) {
    if (!(sb.mode_a & LocalDepthShadow::kModeOn) && !(sb.mode_b & LocalDepthShadow::kModeOn)) return 0;
    return model_lds_casters_add(sb, model, bit);
}

// ==== draw_binding_entries_init 0x80521a70 ============================================================================

/// The item's program entries: for every slot with an entry (slot_entry != kNoEntry) that owns its program, the entry
/// takes the slot's program and program object; a slot whose render state has the flag sets the item's byte +0x59 bit
/// 2; with an occlusion query, the binding query on the entry may turn on the path flags' gate bits. Entries of alias
/// slots are left (their owner fills the shared entry).
void draw_binding_entries_fill(ShapeItem& item, uint8_t* entries, uint8_t& item_flags_59,
                               const ShapeSlot slots[kShapeSlotCount]) {
    for (int u = 0; u < kShapeSlotCount; u++) {                               // 0x80521c50 x9 == 0x17
        const int64_t e = item.slot_entry[u];                                 // 0x80521c58 ldrsb
        if (e == ShapeItem::kNoEntry) continue;
        if (slots[u].owner_slot != (uint32_t)u) continue;                     // 0x80521c74
        render::ProgramEntry* entry =
            reinterpret_cast<render::ProgramEntry*>(entries + (int64_t)item.entry_stride * e);   // smaddl
        entry->program = slots[u].program;                                    // 0x80521c88
        entry->program_object = slots[u].program_object;                      // 0x80521c90
        if (slots[u].render_state != nullptr &&
            (slots[u].render_state[render::kRenderStateFlagsOffset] >> render::RenderStateFlag::kItemFlagBit & 1))
            item_flags_59 |= ItemFlag59::kRenderState;                        // 0x80521c98..0x80521cac
        if (item.occlusion_query != nullptr &&
            (occl_binding_query(item.occlusion_query, item.binding_query_arg, entry) & 1))   // 0x80521c44, 0x80521dfc
            item.path_flags = item.path_flags | kGates;                       // 0x80521e0c
    }
}

}  // namespace hr::port::model

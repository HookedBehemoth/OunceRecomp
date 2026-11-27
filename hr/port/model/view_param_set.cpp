// Verified against f_80c55150 0x80c55150..0x80c55394 by line on 2026-11-27: 1 deviations fixed
// f_80c55150 model_view_param_set; the overview is in model/view_param_set.h. Exactness: the view index and the slot
// are sign-extended (sxtw), the presence bit is lsl w by (slot + 4) mod 32 truncated to 16 bits, the item loop's
// bound is re-read after every item (cmp x8, w9, sxtw), the view count is tested signed (b.ge #2) and walked as an
// unsigned 32-bit count; [model+0x40] is re-read per view. The default vfuncs the engine inlines (+0x1e8, +0x1f0,
// +0x228 compared with g_84ca30f8 / g_84ca3100 / g_84ca3018) are the hooks' defaults.
#include "port/model/view_param_set.h"

#include "port/model/setup_hooks.h"

namespace hr::port::model {

void model_view_param_set(ModelUnitSetup& unit, int32_t slot, uint64_t value, int32_t view) {
    // -- 0x80c55150..0x80c55198
    UnitViewTable& table = unit.view_tables[int64_t(view)];               // sxtw x9, w3; lsl #8
    if (value == table.params[int64_t(slot)]) return;                     // ldr x10 [x8, w1, sxtw #3]; b.eq
    const uint32_t bit = 1u << (uint32_t(slot + kViewParamBitShift) & 31);   // add w10, w1, #4; lsl w10, w11, w10
    const uint32_t mask = table.param_mask;
    table.param_mask = uint16_t(value == 0 ? (mask & ~bit) : (mask | bit));   // bic / orr; sturh
    table.params[int64_t(slot)] = value;

    // -- 0x80c5519c..0x80c5523c: every shape item's copies of the bits
    int32_t count = model_shape_item_count(unit);
    if (count >= 1) {
        int64_t k = 0;
        do {
            ShapeItemObject* item = model_shape_item_get(unit, int32_t(k));
            if (item != nullptr) {
                ModelUnitSetup* owner = item->model;                      // [x9+8]
                const uint16_t first = owner->view_tables[0].param_mask;  // ldrh [[x10+0x40]+0xf8]
                item->view_param_mask_any = 0;                            // strh wzr +0x16
                item->view_param_mask = first;                            // strh +0x14
                const int32_t views = model_view_count(*owner);           // +0x228 (default: b[+0xf0])
                if (views >= 2) {                                         // cmp w10, #2; b.ge
                    uint32_t any = item->view_param_mask_any;             // ldrh +0x16
                    ModelUnitSetup* walked = item->model;                 // ldr x15 [x9+8], re-read after +0x228
                    for (uint64_t v = 0; v != uint64_t(uint32_t(views)); v++) {
                        any |= walked->view_tables[v].param_mask;         // ldr x17 [x15+0x40] per view
                        item->view_param_mask_any = uint16_t(any);
                    }
                }
            }
            count = model_shape_item_count(unit);
            k++;
        } while (k < int64_t(count));
    }

    // -- 0x80c55240..0x80c55254: the tail call
    model_view_param_changed(unit, slot, value, view);
}

}  // namespace hr::port::model

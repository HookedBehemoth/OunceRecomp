// shape_material_list_driver 0x80443000's slot -> entry table loop (0x80444424..0x8044448c); the overview is in
// draw/material_list.h.
#include "port/draw/material_list.h"

namespace hr::port::draw {

void shape_material_slot_table(const ShapeSlot slots[kShapeSlotCount], uint8_t table[kShapeSlotCount]) {
    uint32_t next = 0;                                                        // w10
    for (int u = 0; u < kShapeSlotCount; u++) {                               // 0x80444454 x8 == 0x5c0
        if (slots[u].program == 0) continue;                                  // 0x8044446c
        const uint32_t owner = slots[u].owner_slot;                           // 0x80444474
        if ((uint32_t)u == owner) table[u] = (uint8_t)next++;                 // 0x80444484: a new entry
        else table[u] = table[owner];                                         // 0x80444444: the owner's
    }
}

}  // namespace hr::port::draw

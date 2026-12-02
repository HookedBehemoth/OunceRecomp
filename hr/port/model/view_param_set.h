// model_view_param_set is libs gsys::SetModelViewParam (tests/view_param_set LIBS=1); this declares it for the ports that
// call it (instance_setup_tail). 2026-12-02
//
// f_80c55150 model_view_param_set (146 instructions, 0x80c55150..0x80c55394, whole): stores a per-view parameter
// word of the model unit (slot s of the view's table, [unit+0x40] + 0x100·view + 0xb8 + 8s) with its presence bit
// (bit s + 4 of the table's h+0xf8), refreshes every shape item's copies of those bits (SI+0x14: view 0's,
// SI+0x16: the OR over all views when there are two or more) and tail-calls the unit's vfunc +0x2e0 with the same
// arguments. Nothing happens when the slot already holds the value.
//
// Callers: model_instance_setup 0x80515f64 (unit, 3, setup+0x1a0, 0) when the material loop's [sp+0xc] bit 0 is set
// (not ported: instance_setup_path_flags.h "Left out"), f_80c54e10, f_80f2d810, f_83b11c80 (tail). The same code is
// inlined in model_instance_setup for slot 6 (0x80514990..0x805149b0, 0x80514ba8..0x80514c8c; the hook
// instance_setup_view_param_sync, instance_setup_options.h).
//
// The per-view table also holds the LOD table T (+0x00, +0x04, +0x08, +0x4c: lod/instance_lod.h,
// model/lod_table_write.h).
#pragma once

#include <cstdint>

#include "port/model/shape_item_setup_types.h"

namespace hr::port::model {

constexpr int kViewParamSlots = 8;          // +0xb8..+0xf7 (the callers pass 3 and 6; a slot of 8 or more would
                                            //   reach +0xf8 itself, not modelled)
constexpr int kViewParamBitShift = 4;       // slot s: param_mask bit s + 4 (lsl w by (s + 4) mod 32, stored as h)

/// [unit+0x40] + 0x100·v: the unit's per-view table (allocated with the unit, f_80516f10 seeds it)
struct UnitViewTable {
    float lod_distance = 0;                 // +0x00: D (model_lod_table_write)
    float unk_4 = 0;                        // +0x04: 1.0 (model_lod_table_write)
    float lod_step_scale = 0;               // +0x08: 1 / (D - 1), or 1 when D == 1
    uint8_t unk_0c[0xac] = {};              // +0x0c..+0xb7: not read here (+0x4c the cascade cut: lod/instance_lod.h)
    uint64_t params[kViewParamSlots] = {};  // +0xb8: the parameter words (meaning per slot U)
    uint16_t param_mask = 0;                // +0xf8: bit s + 4 set when params[s] != 0
    uint8_t unk_fa[6] = {};
};
static_assert(sizeof(UnitViewTable) == 0x100);

/// Hook: [[unit]+0x2e0](unit, slot, value, view), the tail call (the unit class's reaction to the change; U)
void model_view_param_changed(ModelUnitSetup& unit, int32_t slot, uint64_t value, int32_t view);

/// f_80c55150 (unit, slot, value, view)
void model_view_param_set(ModelUnitSetup& unit, int32_t slot, uint64_t value, int32_t view);

}  // namespace hr::port::model

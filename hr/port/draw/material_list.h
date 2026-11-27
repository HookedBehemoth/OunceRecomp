// Verified against 0x80444424 .. 0x8044448c by line on 2026-11-27: 0 deviations fixed (on the literal form,
//   hr/port/rjr_program.{h,cpp}; this file is its readability pass, object code identical:
//   work/handover/tools/port_neutral.py)
//
// Translation unit: shape_material_list_driver 0x80443000, one large function with no ported neighbour; this file
// ports one loop of it (0x80444424..0x8044448c). Likely original unit (I): the shape's material / program setup of the
// g3d model resource (it drives the shader selector per pass slot, labels.txt).
//
// shape_material_list_driver's slot -> entry table: for each of the shape's 23 pass slots that has a program, the
// entry its draws use. A slot that owns its program (owner_slot == itself) gets the next new entry index; an alias
// slot takes its owner's index. The table lives at ShapeResource +0x5d0 (23 bytes); draw_binding_entries_init copies
// it into ShapeItem::slot_entry (0x80521b00, model/unit_draw.h), where draw_material_bind reads it. Unknown (rule C):
// the table's value for a slot without a program (the code leaves it; its initial value is set before 0x80444424).
#pragma once

#include <cstdint>

#include "port/render/job_record_types.h"

namespace hr::port::draw {

using render::kShapeSlotCount;
using render::ShapeSlot;

/// shape_material_list_driver 0x80444424..0x8044448c: table = ShapeResource +0x5d0 (kShapeSlotCount bytes)
void shape_material_slot_table(const ShapeSlot slots[kShapeSlotCount], uint8_t table[kShapeSlotCount]);

}  // namespace hr::port::draw

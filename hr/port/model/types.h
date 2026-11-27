// The model unit as the material parameter setters and the wind words read it (offsets against
// model_unit_material_param_set 0x80513400 and model_unit_material_param_set_by_name 0x809856a0, verified
// 2026-11-27 on the literal form hr/port/material_param_set.h; this file is its readability pass, object code
// identical: work/handover/tools/port_neutral.py). A ModelUnit is the engine's model instance; its materials are
// block::Material (block/types.h).
#pragma once

#include <cstdint>

#include "port/block/types.h"

namespace hr::port::model {

using block::Material;

/// model_unit_material_param_set's guest address, the default of the vtable's +0x128
constexpr uint64_t kMaterialParamSetAddress = 0x80513400;

/// The ModelUnit fields the setters read (owner: engine)
struct ModelUnit {
    uint16_t ring = 0;                           // +0x14: bits 7..9 the copies with dirty materials (kDirtyCopiesShift),
                                                 //        bits 2..3 the copy count (block::RingState)
    Material* materials = nullptr;               // +0x108: 0x80 bytes each (used when material_pointers is null)
    Material* const* material_pointers = nullptr;// +0x110: non-null: used instead of +0x108
    uint64_t param_set_vfunc = kMaterialParamSetAddress;   // the vtable's +0x128 (the default: this port)
};

constexpr uint32_t kDirtyCopiesShift = 7;
constexpr uint32_t kDirtyCopiesMask = 7u << kDirtyCopiesShift;

}  // namespace hr::port::model

// Verified against 0x80518e00 .. 0x80518f64 by line on 2026-11-27: 0 deviations fixed
//
// Translation unit: 0x80518e00..0x80518f64, model_variant_flag_set alone (89 instructions; its neighbours
// model_shape_flags_from_material 0x80518380 and f_80518f70 are not ported). Likely original unit (I): the model
// unit's material set.
//
// model_variant_flag_set sets or clears flag n (bit n of MaterialViewEntry::flags) of one material's entry in one
// view, or in every view (view -1). When a word changes, the set is marked changed (kMaterialSetRebuild) and the
// material asks for its pass bits' rebuild (MaterialFlag::kRebuild). 45 call sites; model_cascade_mask_build uses it
// for flags 0 and 1.
#pragma once

#include <cstdint>

#include "port/model/pass_bits_types.h"

namespace hr::port::model {

/// model_variant_flag_set's "every view"
constexpr int32_t kAllViews = -1;

/// model_variant_flag_set 0x80518e00 (set, material, flag, value, view): only bit 0 of value is read; the flag is
/// shifted by flag & 31
void model_variant_flag_set(PassMaterialSet& set, int32_t material, uint32_t flag, uint32_t value, int32_t view);

}  // namespace hr::port::model

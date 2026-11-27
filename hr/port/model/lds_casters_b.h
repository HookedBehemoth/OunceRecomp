// Verified against 0x80b96390 .. 0x80b9651c by line on 2026-11-27: 0 deviations fixed (on the literal form,
// hr/port/lds_casters_add.{h,cpp}; this file is its readability pass, object code identical:
// work/handover/tools/port_neutral.py)
// Span 0x80b96390..0x80b9651c (model_lds_casters_add_b). Unit (I): unknown; the function lies far from its twin
// model_lds_casters_add_a 0x80521420 (model/unit_draw.h), so it is likely another unit's instantiation of the same
// inline body.
//
// The local depth shadow's casters' list behind the second gate: the shadow's third mode byte is 1 and the fourth's
// bit 0 clear. From 0x80b963cc on the code is model_lds_casters_add_a's body instruction for instruction
// (model_lds_casters_add in model/unit_draw.h, which this file's copy instantiates). Caller: cull_cpu_shapes' region F
// (0x8009fb28..0x8009fb34) with bit 2, the local depth shadow caster bit.
#pragma once

#include <cstdint>

#include "port/model/unit_draw.h"

namespace hr::port::model {

/// model_lds_casters_add_b 0x80b96390 (sb, model, bit): 0 unless sb.mode_c == 1 and sb.mode_d's bit 0 is clear;
/// else the casters' list body (model_lds_casters_add)
uint32_t model_lds_casters_add_b(LocalDepthShadow& sb, const ShadowModel& model, uint32_t bit);

}  // namespace hr::port::model

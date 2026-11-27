// Verified against f_8051a590 0x8051a590..0x8051a770 by line on 2026-11-27: 0 deviations fixed
//
// f_8051a590 unit_info_create (121 instructions, 0x8051a590..0x8051a770, whole): the model's info object Q (0x98
// bytes) with its defaults, its per-material records (0xc bytes each: {1.0, 0, 0}) when the model has materials, and
// [model+0x78]+0x18 = Q. Callers: f_80516bf0, f_80522970 (the model units' setup; once per model).
//
// The allocations are the heap's inline form (f_8005ea70's body): the heap root null -> heap_aligned_alloc (8, size);
// else the allocator argument, or the thread's default ([tls+0x88], else [root+8]). Q's allocation is not null-tested
// (a null default allocator is dereferenced); the records' is: on failure Q keeps no records (count 0).
#pragma once

#include <cstdint>

#include "port/model/shape_item_setup_types.h"
#include "port/model/unit_info_lod.h"

namespace hr::port::model {

constexpr uint64_t kUnitInfoVtable = 0x84babf30;
constexpr uint64_t kUnitInfoSize = 0x98;
constexpr uint64_t kUnitInfoMaterialSize = 0xc;

/// Hook: the 0x98 bytes of Q from the allocator chosen as above (the port's model of the allocation: returns a
/// UnitInfoLod the integration owns)
UnitInfoLod* unit_info_alloc(Allocator* allocator);
/// Hook: count records (count · 0xc bytes, align 8) from the allocator chosen as above; null when no allocator or
/// the allocation fails
UnitInfoMaterial* unit_info_materials_alloc(Allocator* allocator, uint32_t count);
/// Hook: [g_84c9dad0], stored at Q+8 (meaning U)
uint64_t unit_info_word_8();

/// Q's defaults (0x8051a608..0x8051a664)
void unit_info_defaults(UnitInfoLod& q, uint64_t word_8);

/// f_8051a590 (model, allocator)
UnitInfoLod* unit_info_create(ModelUnitSetup& model, Allocator* allocator);

}  // namespace hr::port::model

// Verified against model_shape_item_count 0x80517330 (2 instructions), model_shape_item_get 0x80517340 (3) and
// model_shape_item_get_b 0x835ba2e0 (3), whole, by line on 2026-11-27: 0 deviations fixed. Differential test:
// tests/shape_item_getters.
//
// The ModelUnit's default vfuncs +0x1e8, +0x1f0 and +0x1f8 (the hooks of setup_hooks.h; their GOT words g_84ca30f8,
// g_84ca3100 and g_84ca3108 name them for the inlined default tests). +0x1f0 and +0x1f8 are the same code (C:
// ldr x8, [x0, #0x158]; ldr x0, [x8, w1, sxtw #3]; ret): the item k with k sign-extended, no bounds or null test.
// Other vtables with +0x1f8 = 0x835ba2e0: the pointers at 0x84b41b58, 0x84c28ec0, 0x84c774d8 (vtable slots, I).
#pragma once

#include <cstdint>

#include "port/model/shape_item_setup_types.h"

namespace hr::port::model {

/// model_shape_item_count 0x80517330 (unit): h[unit+0xf4]
int32_t model_shape_item_count_default(const ModelUnitSetup& unit);
/// model_shape_item_get 0x80517340 (unit, k): [[unit+0x158] + 8·sxtw(k)]
ShapeItemObject* model_shape_item_get_default(const ModelUnitSetup& unit, int32_t k);
/// model_shape_item_get_b 0x835ba2e0 (unit, k): the same as model_shape_item_get
ShapeItemObject* model_shape_item_get_b_default(const ModelUnitSetup& unit, int32_t k);

}  // namespace hr::port::model

// UNVERIFIED: not yet verified line by line
//
// Hooks the model's shape item setup calls: engine functions and virtual calls not ported, defined by the
// integration. Each states its call site and its contract. The heap pattern the setup inlines everywhere is:
// root = heap_root(); no root: heap_aligned_alloc(align, size); else the context's allocator, or when null
// heap_thread_allocator(root), and allocator_alloc on it.
#pragma once

#include <cstdint>

#include "port/model/shape_item_setup_types.h"

namespace hr::port::model {

// ---- the heap -----------------------------------------------------------------------------------------------------

/// [g_84c9dff0]: the heap root (null before the heap system exists)
void* heap_root();
/// The thread's default allocator: os_get_tls_value([[g_84cb4890]+0x48]) (= [0x84e9f668+0x48]); non-null: [tls+0x88],
/// else [root+8]
Allocator* heap_thread_allocator(void* root);
/// [[allocator]+0x30](allocator, size, align)
void* allocator_alloc(Allocator* allocator, uint64_t size, uint64_t align);
/// heap_aligned_alloc 0x8005eca0 (align, size)
void* heap_aligned_alloc(uint64_t align, uint64_t size);
/// f_8005ebe0 (size, allocator, align): allocate from allocator (null: the default heap)
void* heap_alloc(uint64_t size, Allocator* allocator, uint64_t align);

// ---- the model unit's virtual calls -------------------------------------------------------------------------------

/// [[object]+0](object, 0x84e41c70): the ModelUnit type cast. Returns object when its class derives from ModelUnit
/// (the three model classes' casts f_805132f0 / f_83a79830 do), else null. (The guarded static init of the type
/// object, g_84ca3058 / g_84ca3050 = [g_84ca3060]+0x10, is not ported.)
ModelUnitSetup* model_unit_type_cast(ModelUnitSetup* object);
/// [[unit]+0x1e8](unit): the shape item count (default model_shape_item_count 0x80517330: h[unit+0xf4])
int32_t model_shape_item_count(ModelUnitSetup& unit);
/// [[unit]+0x1f0](unit, k): the shape item k (default model_shape_item_get 0x80517340: [[unit+0x158] + 8k])
ShapeItemObject* model_shape_item_get(ModelUnitSetup& unit, int32_t k);
/// [[unit]+0x1f8](unit, k): a second per-shape getter (default model_shape_item_get_b 0x835ba2e0: the same code as
/// +0x1f0). The three defaults are gsys::SetupUnit's (libs); the full hook list with returns is README.md
ShapeItemObject* model_shape_item_get_b(ModelUnitSetup& unit, int32_t k);
/// [[unit]+0x228](unit): the view count (ModelUnit: f_80516f00: b[unit+0xf0])
int32_t model_view_count(ModelUnitSetup& unit);
/// [[unit]+0x28](unit): the frame heap's key (ModelUnit: f_835b5800)
uint64_t model_heap_key(ModelUnitSetup& unit);
/// [[unit]+0x20](unit, block, ctx): the instance set (ModelUnit and the 0x80df01b4 / 0x809dc9b0 classes:
/// model_unit_instanced_items_create 0x8051a4e0 (libs gsys_ModelItems.cpp); nine other classes: instance_set_create
/// 0x8050f200 alone)
void model_unit_instancing_create(ModelUnitSetup& unit, const InstancingBlock* block, AllocContext* ctx);
/// [[unit]+0x318](unit, k, allocator): the default shape item creator (the three classes: shape_item_create_default
/// 0x8051dac0, libs gsys_ModelItems.cpp)
ShapeItemObject* model_unit_shape_item_create(ModelUnitSetup& unit, int32_t k, Allocator* allocator);
/// [[unit]+0x208](unit, allocator): a per-view run buffer (ModelUnit: f_8051b6d0)
uint8_t* model_view_run_buffer(ModelUnitSetup& unit, Allocator* allocator);
/// [[unit]+0x250](unit, lod_limit): (ModelUnit: f_8051d520; meaning unknown)
void model_lod_limit_set(ModelUnitSetup& unit, uint32_t lod_limit);

// ---- the shape item's virtual calls -------------------------------------------------------------------------------

/// [[item]+8](item): the destructor
void shape_item_destroy(ShapeItemObject* item);
/// [[item]+0x10](item, unit, k, allocator): the init (all three classes' default: shape_item_init 0x80511fd0,
/// libs gsys_ModelItems.cpp)
void shape_item_vinit(ShapeItemObject* item, ModelUnitSetup& unit, int32_t k, Allocator* allocator);
/// [[item]+0x20](item): bit 0 set: the shape is visible (ModelUnit items: f_83604190)
uint32_t shape_item_visible(ShapeItemObject* item);
/// [[item]+0x30](item, lod): the LOD's submesh count (default shape_item_submesh_count 0x801e9390,
/// libs gsys_ModelUnit.h)
int32_t shape_item_vsubmesh_count(ShapeItemObject* item, int32_t lod);
/// [[item]+0x48](item, ctx): the program bindings (both ModelUnit classes: draw_binding_entries_init 0x80521a70)
void shape_item_bindings_init(ShapeItemObject* item, AllocContext* ctx);
/// f_8051d980 (item, allocator): the item's per-view lists ([SI+0x78])
void shape_item_view_lists_alloc(ShapeItemObject* item, Allocator* allocator);
/// The item's guest address, which the engine hashes into SI+0x20 (crc32x of the pointer)
uint64_t shape_item_address(const ShapeItemObject* item);

}  // namespace hr::port::model

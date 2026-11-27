// Verified against 0x8051a4e0 .. 0x8051e08c (the listed ranges) by line on 2026-11-27: 1 deviation fixed
//
// Translation unit: 0x8051a4e0..0x8051e08c (the ModelUnit class's shape item code; likely original unit (I): the
// model unit): model_unit_instanced_items_create 0x8051a4e0, the shape item parts of model_unit_init 0x8051c740,
// shape_item_create_default 0x8051dac0, shape_item_alloc 0x8051dba0, model_unit_shape_item_set 0x8051dd50 and
// shape_item_create_b 0x8051df30.
//
// Which models get instanced items (vtable 0x84c324d0, drawn by draw_occlusion_gated_b) instead of the default ones
// (0x84c2a130, drawn by draw_occlusion_helper = [g_84cb5dc0]): model_unit_init calls the model's vfunc +0x20 only
// when its init record has an instancing block (+0x20 != 0), after clearing every item. For the ModelUnit classes
// (0x84c28cc8, and the ones built at 0x80df01b4 / 0x809dc9b0) vfunc +0x20 is model_unit_instanced_items_create: it
// makes the instance set ([unit+0x48], whose +8 is the unit) and one instanced item per shape that owns its
// resource (the FSHP index check of shape_item_alloc). Shapes left without an item then get the default item from
// vfunc +0x318. The builders that pass a block: actor_preactor_model_build 0x83b08450 (unless the global byte
// [[g_84c9e238]+0x268] bit 2 is clear and the actor info's IsSinglePreActorRender bit is set), f_831df1f0 (unless
// IsSinglePreActorRender), and model_component_models_build 0x82e78ec0 (when its ModelArray group has two or more
// placement records). Every other builder passes none.
//
// The init fragments here run in model_unit_init's order: model_unit_init_unit_flags at its entry, the item loop
// (model_unit_items_finish) after the shape entries are seeded, before material_set_build 0x8051cebc. Not ported
// between them: 0x8051c79c..0x8051ccac (the stack tables, the shape entry seeding, [unit+0x170] = 0x84c29030,
// [[unit+0xf8]+0x50] = 0), 0x8051ccac..0x8051ccd8 (h[[unit+0xf8]+0x4a] clamped against its +0x48) and
// 0x8051ccdc..0x8051cd3c (every items[k] cleared, f_800a89a0 per shape entry with its copy record), so
// model_unit_items_finish starts with all items null. Hooks:
// setup_hooks.h; the item init, LOD count and instance set: shape_item_init.h, shape_item_lod.h,
// instance_set_create.h.
#pragma once

#include <cstdint>

#include "port/model/shape_item_setup_types.h"

namespace hr::port::model {

/// ~crc32x(0xffffffff, address) truncated to a byte (CRC-32, reflected polynomial 0xedb88320, the 8 address bytes
/// low first): the shape item's +0x20
uint8_t shape_item_address_hash(uint64_t address);

/// model_unit_init 0x8051c764..0x8051c79c (+ 0x8051d40c, 0x8051d41c, 0x8051d220): the unit's flags from the record
void model_unit_init_unit_flags(ModelUnitSetup& unit, const ModelInitRecord& record);

/// model_unit_init 0x8051ccb0..0x8051ccc0: clears UnitFlag::kCalculator (inside the shape entry seeding, not ported)
void model_unit_init_calculator_clear(ModelUnitSetup& unit);

/// model_unit_init 0x8051cd40..0x8051cea0 (+ 0x8051d234..0x8051d384, 0x8051d388, 0x8051d3c8, 0x8051d3ec,
/// 0x8051d440): the instance set, the items, their LOD limits and path flags, and the per-view run buffers
void model_unit_items_finish(ModelUnitSetup& unit, const ModelInitRecord& record, AllocContext* ctx);

/// model_unit_instanced_items_create 0x8051a4e0 (unit, block, ctx): the ModelUnit classes' vfunc +0x20
InstanceSetObject* model_unit_instanced_items_create(ModelUnitSetup& unit, const InstancingBlock* block,
                                                     AllocContext* ctx);

/// shape_item_create_b 0x8051df30 (set, index, ctx): an instanced item for shape index of the set's model
ShapeItemObject* shape_item_create_b(InstanceSetObject* set, int32_t index, AllocContext* ctx);

/// shape_item_create_default 0x8051dac0 (unit, index, allocator): the ModelUnit classes' vfunc +0x318
ShapeItemObject* shape_item_create_default(ModelUnitSetup& unit, int32_t index, Allocator* allocator);

/// shape_item_alloc 0x8051dba0 (unit, index, carry, size, allocator): replaces the old item, allocates the new one
void* shape_item_alloc(ModelUnitSetup& unit, int32_t index, ShapeItemCarry* carry, uint32_t size,
                       Allocator* allocator);

/// model_unit_shape_item_set 0x8051dd50 (unit, item, index, carry, allocator)
void model_unit_shape_item_set(ModelUnitSetup& unit, ShapeItemObject* item, int32_t index, const ShapeItemCarry* carry,
                               Allocator* allocator);

}  // namespace hr::port::model

// Verified against 0x8050f200 .. 0x8050f67c by line on 2026-11-27: 0 deviations fixed
//
// Translation unit: 0x8050f200..0x8050f67c, instance_set_create 0x8050f200 and instance_set_init 0x8050f320
// (adjacent). Likely original unit (I): the instance set class (vtable 0x84c324b0) of the model unit.
//
// instance_set_create is the model classes' vfunc +0x20 default (nine vtables point at it; the ModelUnit classes
// call it first from model_unit_instanced_items_create 0x8051a4e0). model_unit_init 0x8051cd44 calls vfunc +0x20
// only when its init record carries an instancing block ([x1+0x20] != 0), so a model has an instance set exactly
// when its builder passed one (shape_item_create.h names the builders).
//
// The set is made empty: box min FLT_MAX / max -FLT_MAX, identity rows, no instances. With a block of count >= 1
// and InstancingFlag::kAllocate, instance_set_init also allocates and constructs the instances in a frame heap; the
// three builders that pass a block all pass count 0, so that branch does not run at creation (the pre-actor job and
// model_component_models_build fill the set later). The view records (one per view of the model, 0x10 bytes) are
// always allocated, and the set is registered with the global manager [[g_84ca9cc0]+0x50].
#pragma once

#include <cstdint>

#include "port/model/shape_item_setup_types.h"

namespace hr::port::model {

// ---- hooks --------------------------------------------------------------------------------------------------------

/// f_835ae5c0 (heap, &key, allocator, size, align): initialise the scoped frame heap at heap->heap_vtable
void frame_heap_init(ScopedFrameHeap* heap, const uint64_t* key, Allocator* allocator, int64_t size, int32_t align);
/// [[heap+0x10]+0](heap+0x10, size, align): allocate from the frame heap
void* frame_heap_alloc(ScopedFrameHeap* heap, uint64_t size, uint64_t align);
/// f_80827470 (heap): end the scoped frame heap
void frame_heap_finish(ScopedFrameHeap* heap);
/// f_835b1fb0 (instance): the instance constructor
void instance_construct(InstanceObject* instance);
/// instance_array_init 0x80827830 (first, count, params, ctx)
void instance_array_init(InstanceObject* first, int32_t count, const InstanceArrayParams* params, AllocContext* ctx);
/// f_83628800 (model): called after each instance is added (meaning unknown)
void instance_set_model_notify(ModelUnitSetup* model);
/// [[g_84ca9cc0]+0x50]: the instance set manager (may be null)
InstanceSetManager* instance_set_manager();
/// [[manager]+0x78](manager, model, set, ctx): register the set
void instance_set_manager_register(InstanceSetManager* manager, ModelUnitSetup* model, InstanceSetObject* set,
                                   AllocContext* ctx);

// ---- the port -----------------------------------------------------------------------------------------------------

/// instance_set_create 0x8050f200 (unit, block, ctx): allocate X, store it at unit+0x48, initialise it; returns
/// [unit+0x48]
InstanceSetObject* instance_set_create(ModelUnitSetup& unit, const InstancingBlock& block, AllocContext* ctx);

/// instance_set_init 0x8050f320 (set, model, block, ctx)
void instance_set_init(InstanceSetObject& set, ModelUnitSetup* model, const InstancingBlock& block, AllocContext* ctx);

}  // namespace hr::port::model

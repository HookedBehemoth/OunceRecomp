#pragma once

#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_ModelViews.h"

namespace gsys {

/// What a model's builder asks for to get an instance set ([init record +0x20])
struct ModelInstancing {
    s32 count = 0;        // +0x00
    u8 flags = 0;         // +0x04
    u8 unk06 = 0;         // +0x06: to the instances' init
    static constexpr u8 Allocate = 1u << 0;   // the instances are allocated with the set
};

/// The instances' init parameters
struct ModelInstanceParams {
    s32 viewCount = 0;    // +0x00
    u32 copyCount = 1;    // +0x04
    u8 unk08 = 0;         // +0x08
    u8 reserved09 = 0;    // +0x09
    u8 unk0a = 0;         // +0x0a: ModelInstancing::unk06
};
static_assert(NN_OFFSETOF(ModelInstanceParams, unk0a) == 0x0a);

/// The heap of exactly the instances (a frame heap on the caller's stack)
struct ModelInstanceHeap {
    const char* pName = nullptr;
    u8* pBase = nullptr;
};

// ---- engine calls (not ported) ----

/// Memory of the allocator; null: of the calling thread's heap
void* AllocSetupMemory(void* pAllocator, u64 size, s32 alignment);
/// Creates the heap with room for `size` bytes
void InitModelInstanceHeap(ModelInstanceHeap& heap, void* pAllocator, s64 size, s32 alignment);
void* AllocFromModelInstanceHeap(ModelInstanceHeap& heap, u64 size, s32 alignment);
/// Closes the heap (the memory stays)
void FinishModelInstanceHeap(ModelInstanceHeap& heap);
void ConstructModelInstance(ModelInstance* pInstance);
void InitModelInstances(ModelInstance* pFirst, s32 count, const ModelInstanceParams& params, SetupAllocContext* pCtx);
/// f_83628800: the model's instances changed (meaning unknown)
void NotifyModelInstancesChanged(SetupUnit& unit);
/// The set into the instance manager, when there is one
void RegisterModelInstanceSet(SetupUnit& unit, ModelInstanceSet& set, SetupAllocContext* pCtx);
void ConstructShapeOcclusionQuery(ShapeOcclusionQuery& query);
void InitShapeOcclusionQuery(ShapeOcclusionQuery& query, void* pAllocator, SetupShapeItem& item, s32 viewCount);
void InitShapeItemBindings(SetupShapeItem& item, SetupAllocContext* pCtx);

// ---- gsys_ModelItems.cpp ----

constexpr MaterialOptionName GeometryCullingOption = {"gsys_geometry_culling", 21};

/// The low byte of the CRC-32 of an item's address
u8 HashShapeItemAddress(u64 address);
/// The unit's empty instance set, registered; with ModelInstancing::Allocate also its instances
ModelInstanceSet* CreateModelInstanceSet(SetupUnit& unit, const ModelInstancing& instancing, SetupAllocContext* pCtx);
/// The set's shape item k; null when the set's model is no ModelUnit or another shape owns the resource
SetupShapeItem* CreateInstancedShapeItem(ModelInstanceSet& set, s32 k, SetupAllocContext* pCtx);

}  // namespace gsys

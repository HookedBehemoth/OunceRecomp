#pragma once

#include "gsys/gsys_ModelInstance.h"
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
    u8 reserved08 = 0;    // +0x08
    u8 ownQueries = 0;    // +0x09: 1: every instance gets an occlusion query of its own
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
void* AllocSetupMemory(sead::Heap* pAllocator, u64 size, s32 alignment);
void FreeSetupMemory(void* pMemory);
/// Creates the heap with room for `size` bytes
void InitModelInstanceHeap(ModelInstanceHeap& heap, sead::Heap* pAllocator, s64 size, s32 alignment);
void* AllocFromModelInstanceHeap(ModelInstanceHeap& heap, u64 size, s32 alignment);
/// Closes the heap (the memory stays)
void FinishModelInstanceHeap(ModelInstanceHeap& heap);
/// The shape block: its size, its layout (gsys_shape, the scene layout's)
const agl::UniformBlock& GetShapeBlock();

struct ModelResource;
struct ModelGroup;

/// Who is told of new instance sets, units and materials, and of a model resource's end (the pipeline manager's
/// listener: one of the game's objects)
class GUEST_CLASS() ModelInstanceListener {
public:
    GUEST_VIRTUAL(0x8) void OnResourceEnd(ModelResource* pResource);
    GUEST_VIRTUAL(0x18) void OnGroupCreated(ModelGroup* pGroup, const SetupAllocContext* pContext);
    GUEST_VIRTUAL(0x28) void OnGroupUnitMade(ModelGroup* pGroup, ModelUnit* pUnit, SetupAllocContext* pContext);
    GUEST_VIRTUAL(0x38) void OnMaterialSetUp(ModelUnit* pUnit, s32 material, sead::Heap* pAllocator);
    GUEST_VIRTUAL(0x50) void OnGroupEnd(ModelGroup* pGroup);
    GUEST_VIRTUAL(0x78) void OnInstanceSetCreated(SetupUnit& unit, ModelInstanceSet& set, SetupAllocContext* pCtx);
    GUEST_VIRTUAL(0x90) void OnUnitMade(ModelUnit* pUnit, SetupAllocContext* pContext);

    const void* pVtable;
};

/// Who is told of a material's new flags (the pipeline manager's listener: one of the game's objects)
class GUEST_CLASS() ModelMaterialListener {
public:
    GUEST_VIRTUAL(0x18) void OnMaterialChanged(ModelUnit* pUnit, s32 material);

    const void* pVtable;
};

// ---- gsys_ModelInstanceInit.cpp ----

/// An instance's copies of its element as the engine hands them to the functions that write them (on the stack)
struct InstanceElementRef {
    const agl::UniformBlock* pBlock = nullptr;   // +0x00: ModelInstance::pUniformBlock
    s32 firstElement = 0;                        // +0x08: the copy count x the instance's index
    u32 reserved0c = 0;
    u64* pOutdated = nullptr;                    // +0x10: ModelInstance::outdated
    u16* pRing = nullptr;                        // +0x18: ModelInstance::ring
};
static_assert(sizeof(InstanceElementRef) == 0x20);

/// Every copy of the instance's element at the origin (WriteShapeBlockDefaults), none out of date
GUEST_REPLACE(model_instance_elements_init) void InitInstanceElements(const InstanceElementRef& ref, s32 skinCount,
                                                                      s32 index, u32 serial);
/// The instances of an array: their uniform block (a copy count of elements each), view records and spheres (or
/// queries of their own), in one allocation of the context's heap; each at the origin
GUEST_REPLACE(instance_array_init) void InitModelInstances(ModelInstance* pFirst, s32 count, const ModelInstanceParams& params,
                                                          SetupAllocContext* pCtx);

/// A shape block's members of a shape or an instance at the origin
void WriteShapeBlockDefaults(u8* pBlock, s32 skinCount, s32 index, u32 serial);

/// Tells the listener of the set, when there is one
void RegisterModelInstanceSet(SetupUnit& unit, ModelInstanceSet& set, SetupAllocContext* pCtx);

// ---- gsys_ModelItems.cpp ----

constexpr MaterialOptionName GeometryCullingOption = {"gsys_geometry_culling", 21};

/// The model's draw items: its own, a shape each, an instance each (f_83628800)
void NotifyModelInstancesChanged(SetupUnit& unit);
/// The low byte of the CRC-32 of an item's address
u8 HashShapeItemAddress(u64 address);
/// The unit's empty instance set, registered; with ModelInstancing::Allocate also its instances
ModelInstanceSet* CreateModelInstanceSet(SetupUnit& unit, const ModelInstancing& instancing, SetupAllocContext* pCtx);
/// The set's shape item k; null when the set's model is no ModelUnit or another shape owns the resource
SetupShapeItem* CreateInstancedShapeItem(ModelInstanceSet& set, s32 k, SetupAllocContext* pCtx);

}  // namespace gsys

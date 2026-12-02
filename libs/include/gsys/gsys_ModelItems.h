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
    u8 unk08 = 0;         // +0x08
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
void* AllocSetupMemory(void* pAllocator, u64 size, s32 alignment);
void FreeSetupMemory(void* pMemory);
/// Creates the heap with room for `size` bytes
void InitModelInstanceHeap(ModelInstanceHeap& heap, void* pAllocator, s64 size, s32 alignment);
void* AllocFromModelInstanceHeap(ModelInstanceHeap& heap, u64 size, s32 alignment);
/// Closes the heap (the memory stays)
void FinishModelInstanceHeap(ModelInstanceHeap& heap);
void InitModelInstances(ModelInstance* pFirst, s32 count, const ModelInstanceParams& params, SetupAllocContext* pCtx);
/// The shape block: its size, its layout (gsys_shape)
const agl::UniformBlock& GetShapeBlock();

/// Who is told of a new instance set
class ModelInstanceListener {
public:
    virtual ~ModelInstanceListener() = default;
    virtual void OnInstanceSetCreated(SetupUnit& unit, ModelInstanceSet& set, SetupAllocContext* pCtx) = 0;   // +0x78
    virtual void OnUnitMade(SetupUnit& unit, SetupAllocContext* pCtx) {}                                      // +0x90
    virtual void OnMaterialSetUp(SetupUnit& unit, s32 material, void* pAllocator) {}                          // +0x38
};

/// Who is told of a material's new flags
class ModelMaterialListener {
public:
    virtual ~ModelMaterialListener() = default;
    virtual void OnMaterialChanged(PassUnit& unit, s32 material) = 0;   // +0x18
};

/// The scene list (some of it)
struct SceneList {
    ModelMaterialListener* pMaterialListener = nullptr;   // +0x40: or null
    ModelInstanceListener* pInstanceListener = nullptr;   // +0x50: or null
    u32 instanceSerial = 0;                               // +0x9c: of the next model instance
};
SceneList& GetSceneList();

// ---- gsys_ModelInstanceInit.cpp ----

/// The instances of an array: their uniform block, view records and spheres (or queries), at the origin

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

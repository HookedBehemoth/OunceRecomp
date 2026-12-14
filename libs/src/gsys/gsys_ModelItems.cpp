#include "gsys/gsys_ModelItems.h"

#include <cstdint>
#include <new>

#include "nn/util/util_Hash.h"

#include "agl/agl_GPUMemBlock.h"
#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

namespace {

constexpr s32 ItemAlignment = 0x40;
constexpr s32 SetAlignment = 8;
/// SetupUnit::ring: the bits of the copies' mask

/// What a replaced item hands its successor
struct ReplacedShapeItem {
    bool replaced = false;
    u16 kindFlags = 0;
    u8 passSlots[ItemPassSlots] = {};
};

void MarkViewCaches(PassMaterialSet& set) {
    set.RebuildViewCaches();
}

/// Takes shape k's old item out of the unit and allocates the new one's memory. Null when the shape does not own its
/// resource
void* AllocShapeItem(SetupUnit& unit, s32 k, ReplacedShapeItem& old, u64 size, sead::Heap* pAllocator) {
    if (SetupShapeItem* pOld = unit.ppItems[k]) {
        old.replaced = true;
        old.kindFlags = pOld->kindFlags;
        for (s32 i = 0; i < ItemPassSlots; ++i) old.passSlots[i] = pOld->passSlots[i];
        delete pOld;
        unit.ppItems[k] = nullptr;
    }
    if (unit.pShapeEntries[k].GetResource()->pUserPtr->pFile->index != k) return nullptr;

    void* pMemory = AllocSetupMemory(pAllocator, size, ItemAlignment);
    unit.MarkRingCopies();
    unit.pCopyRecords[k].copyMask = static_cast<u8>(unit.GetAllCopiesMask());
    return pMemory;
}

/// The list of the unit's visible shapes
void RebuildVisibleShapes(SetupUnit& unit) {
    unit.visibleCount = 0;
    for (s32 k = 0; k < unit.GetShapeItemCount(); ++k) {
        const SetupShapeItem* pItem = unit.GetShapeItem(k);
        if (pItem && pItem->IsVisible()) unit.pVisibleShapes[unit.visibleCount++] = static_cast<u16>(k);
    }
}

/// Puts the item into the unit and initialises it; a replacement also takes the old item's kind and pass slots
void SetShapeItem(SetupUnit& unit, SetupShapeItem& item, s32 k, const ReplacedShapeItem& old, sead::Heap* pAllocator) {
    unit.ppItems[k] = &item;
    item.Init(unit, k, pAllocator);
    if (!old.replaced) return;

    item.kindFlags = old.kindFlags;
    if (item.pModel && item.pModel->pMaterialSet) MarkViewCaches(*item.pModel->pMaterialSet);
    for (s32 i = 0; i < ItemPassSlots; ++i) item.passSlots[i] = old.passSlots[i];
    RebuildVisibleShapes(unit);
    MarkViewCaches(*unit.pMaterialSet);
}

bool IsBitSet(const u32* pBits, u32 bit) { return (pBits[bit / 32] >> (bit % 32)) & 1u; }

void MarkInstancesChanged(ModelInstanceSet& set) {
    NotifyModelInstancesChanged(*set.pModel);
    set.flags = static_cast<u8>((set.flags & ~ModelInstanceSetFlag::UpdateState) | ModelInstanceSetFlag::Changed);
}

/// Allocates the set's instances, their pointers behind them in one block, and adds them to the set
void AllocModelInstances(ModelInstanceSet& set, const ModelInstancing& instancing, SetupAllocContext* pCtx) {
    const s32 count = instancing.count;
    ModelInstanceHeap heap;
    heap.pName = set.pModel->GetHeapName();
    InitModelInstanceHeap(heap, pCtx->pAllocator,
                          static_cast<s64>(count) * static_cast<s64>(sizeof(ModelInstance) + sizeof(ModelInstance*)),
                          SetAlignment);
    set.flags |= ModelInstanceSetFlag::OwnsStorage;
    set.flags = static_cast<u8>((set.flags & ~ModelInstanceSetFlag::UpdateState) | ModelInstanceSetFlag::Changed);
    set.capacity = static_cast<u16>(count);
    set.ppInstances = reinterpret_cast<ModelInstance**>(reinterpret_cast<ModelInstance*>(heap.pBase) + count);
    set.pStorage = static_cast<ModelInstance*>(AllocFromModelInstanceHeap(heap, sizeof(ModelInstance) * static_cast<u64>(count), SetAlignment));
    if (set.pStorage) {
        for (s32 i = 0; i < count; ++i) ConstructModelInstance(&set.pStorage[i]);
    }
    FinishModelInstanceHeap(heap);

    ModelInstanceParams params;
    params.viewCount = set.pModel->GetViewCount();
    if (const SetupUnit* pUnit = set.pModel->AsModelUnit()) params.copyCount = pUnit->GetCopyCount();
    params.unk0a = instancing.unk06;
    InitModelInstances(set.pStorage, count, params, pCtx);

    for (s32 i = 0; i < count; ++i) {
        set.ppInstances[set.count++] = &set.pStorage[i];
        MarkInstancesChanged(set);
    }
    set.count = static_cast<u16>(count);
    MarkInstancesChanged(set);
}

/// The set's visible lists, one per view; without memory the set has none
void AllocVisibleLists(ModelInstanceSet& set, SetupAllocContext* pCtx) {
    const s32 views = set.pModel->GetViewCount();
    if (views < 1) return;
    void* pMemory = AllocSetupMemory(pCtx->pAllocator, sizeof(ModelVisibleList) * static_cast<u64>(views), SetAlignment);
    if (pMemory == nullptr) return;
    set.pVisibleLists = static_cast<ModelVisibleList*>(pMemory);
    for (s32 v = 0; v < views; ++v) new (&set.pVisibleLists[v]) ModelVisibleList();
    set.viewCount = static_cast<u32>(views);
}

}  // namespace

// ---- The shape items --------------------------------------------------------

u8 HashShapeItemAddress(u64 address) {
    return static_cast<u8>(~nn::util::UpdateCrc32(nn::util::Crc32InitialValue, address));
}

SetupShapeItem::SetupShapeItem() : addressHash(HashShapeItemAddress(reinterpret_cast<std::uintptr_t>(this))) {}

void SetupShapeItem::Init(SetupUnit& unit, s32 k, sead::Heap* pAllocator) {
    const nn::g3d::ShapeObj& entry = unit.pShapeEntries[k];
    pModel = &unit;
    shapeIndex = static_cast<u16>(k);
    materialIndex = entry.GetResource()->materialIndex;
    pShape = entry.GetResource()->pUserPtr;
    pMaterialResource = unit.GetMaterial(materialIndex)->pShading->pParams;
    unk1c = static_cast<u16>(pShape->unk6a8);
    pathFlags &= ~ItemPathFlag::PerViewShapeBlocks;
    if (entry.IsPerView()) pathFlags |= ItemPathFlag::PerViewShapeBlocks;

    const bool culling = GetMaterialOptionBool(pMaterialResource, GeometryCullingOption) & 1u;
    const nn::g3d::ResShape& file = *pShape->pFile;
    if (file.meshCount == 0 || file.pMeshArray[0].primitive != nn::gfx::PrimitiveTopology_TriangleList || !culling) return;
    pOcclusionQuery = new (AllocSetupMemory(pAllocator, sizeof(ShapeOcclusionQuery), 8)) ShapeOcclusionQuery;
    pOcclusionQuery->Init(pAllocator, *this, unit.GetViewCount());
}

s32 SetupShapeItem::GetSubmeshCount(s32 lod) const {
    if (pShape->pFile->meshCount == 0) return 1;
    return pModel->pShapeEntries[shapeIndex].GetResource()->pMeshArray[lod].submeshCount;
}

bool SetupShapeItem::IsVisible() const {
    const nn::g3d::ResShape& file = *pModel->pShapeEntries[shapeIndex].GetResource();
    return IsBitSet(pModel->pMaterialVisibility, file.materialIndex) && IsBitSet(pModel->pBoneVisibility, file.boneIndex);
}

SetupShapeItem* CreateModelShapeItem(SetupUnit& unit, s32 k, sead::Heap* pAllocator) {
    ReplacedShapeItem old;
    void* pMemory = AllocShapeItem(unit, k, old, sizeof(SetupShapeItem), pAllocator);
    if (pMemory == nullptr) return nullptr;
    SetupShapeItem* pItem = new (pMemory) SetupShapeItem;
    SetShapeItem(unit, *pItem, k, old, pAllocator);
    return pItem;
}

SetupShapeItem* CreateInstancedShapeItem(ModelInstanceSet& set, s32 k, SetupAllocContext* pCtx) {
    SetupUnit* pUnit = set.pModel ? set.pModel->AsModelUnit() : nullptr;
    if (pUnit == nullptr) return nullptr;
    ReplacedShapeItem old;
    void* pMemory = AllocShapeItem(*pUnit, k, old, sizeof(SetupInstancedShapeItem), pCtx->pAllocator);
    if (pMemory == nullptr) return nullptr;
    SetupShapeItem* pItem = new (pMemory) SetupInstancedShapeItem;
    SetShapeItem(*pUnit, *pItem, k, old, pCtx->pAllocator);
    return pItem;
}

// ---- The instance set -------------------------------------------------------

void RegisterModelInstanceSet(SetupUnit& unit, ModelInstanceSet& set, SetupAllocContext* pCtx) {
    if (ModelInstanceListener* pListener = GetPipelineManager().pInstanceListener) pListener->OnInstanceSetCreated(unit, set, pCtx);
}

ModelInstanceSet* CreateModelInstanceSet(SetupUnit& unit, const ModelInstancing& instancing, SetupAllocContext* pCtx) {
    unit.pInstanceSet = new (AllocSetupMemory(pCtx->pAllocator, sizeof(ModelInstanceSet), SetAlignment)) ModelInstanceSet;
    ModelInstanceSet& set = *unit.pInstanceSet;
    set.pModel = &unit;
    if (instancing.count >= 1 && (instancing.flags & ModelInstancing::Allocate)) AllocModelInstances(set, instancing, pCtx);
    AllocVisibleLists(set, pCtx);
    RegisterModelInstanceSet(unit, set, pCtx);
    return unit.pInstanceSet;
}

ModelInstanceSet* CreateModelInstancing(SetupUnit& unit, const ModelInstancing& instancing, SetupAllocContext* pCtx) {
    ModelInstanceSet* pSet = CreateModelInstanceSet(unit, instancing, pCtx);
    for (s32 k = 0; k < unit.GetShapeItemCount(); ++k) {
        const bool replaces = unit.ppItems[k] != nullptr;
        SetupShapeItem* pItem = CreateInstancedShapeItem(*unit.pInstanceSet, k, pCtx);
        if (replaces) pItem->InitBindings(pCtx);
    }
    return pSet;
}



namespace {

constexpr s32 ListAlignment = 8;
constexpr u32 EntryBlockAlignment = 4;
constexpr u16 EntryBlockKind = 3;
constexpr u8 MaterialBlendMode = 7u;
constexpr u8 MaterialBlendMode2 = 2;
constexpr u8 ItemStateBit = 1u << 3;
constexpr s32 FirstLayer = -32;
constexpr s32 MiddleOrder = 8;
/// A material's place in its layer, by its unk15b
constexpr s32 MaterialOrders[6] = {0, 6, 5, 7, 2, 3};

struct ShapeBindingEntries {
    u8* pEntries = nullptr;
    s32 count = 0;
    s32 stride = 0;
};

void ClearCaches(ShapeBindingEntry& entry, s32 count) {
    for (s32 i = 0; i < count; ++i) {
        entry.GetCaches()[i].commandHandle = 0;
        entry.GetCaches()[i].flags = 0;
    }
}

void ClearEntry(ShapeBindingEntry& entry, u8 cacheCount) {
    new (&entry) ShapeBindingEntry;
    // (one cache at least)
    ClearCaches(entry, cacheCount > 1 ? cacheCount : 1);
}

/// The resource's entries, one per program slot that shares no other slot's, behind their GPU memory block
/// (f_80521e20)
ShapeBindingEntries AllocShapeBindingEntries(const ShapeResource& resource, SetupAllocContext* pCtx) {
    ShapeBindingEntries entries;
    if (resource.entryCount == 0) return entries;
    entries.stride = static_cast<s32>(sizeof(ShapeBindingEntry) + sizeof(ShapeBindingCache) * resource.cacheCount);
    const s32 dataSize = resource.cacheDataSize * resource.cacheCount;
    const u64 size = sizeof(agl::GPUMemBlockBase) + static_cast<u64>((entries.stride + dataSize) * resource.entryCount);
    auto* pBlock = static_cast<agl::GPUMemBlockBase*>(AllocSetupMemory(pCtx->pAllocator, size, ListAlignment));
    pBlock->Construct(engine::pGpuMemBlockVirtuals, nullptr);
    if (resource.entryBlockSize != 0) {
        agl::GPUMemBlockDesc desc;
        desc.size = resource.entryBlockSize;
        desc.pHeap = pCtx->pGpuHeap;
        desc.alignment = EntryBlockAlignment;
        desc.kind = EntryBlockKind;
        desc.pName = "gsys::ShapeDL";
        pBlock->Allocate(desc, 1);
        pBlock->SetKind(EntryBlockKind);
    }
    entries.pEntries = reinterpret_cast<u8*>(pBlock + 1);
    for (s32 i = 0; i < ShapeProgramSlots; ++i) {
        const ShapeProgramSlot& slot = resource.slots[i];
        if (slot.pProgram == nullptr || slot.owner != i) continue;
        ClearEntry(*reinterpret_cast<ShapeBindingEntry*>(entries.pEntries + entries.stride * entries.count), resource.cacheCount);
        ++entries.count;
    }
    return entries;
}

void MarkItemViewCaches(const SetupShapeItem& item) {
    PassMaterialSet* pSet = item.pModel ? item.pModel->pMaterialSet : nullptr;
    if (pSet == nullptr) return;
    pSet->RebuildViewCaches();
}

void SetItemLayer(SetupShapeItem& item, s32 layer) {
    const u32 other = item.kindFlags & ~SetupShapeItem::KindLayerField;
    item.kindFlags = static_cast<u16>(other | static_cast<u32>(layer - FirstLayer));
    MarkItemViewCaches(item);
}

void SetItemOrder(SetupShapeItem& item, s32 order) {
    const u32 other = item.kindFlags & ~SetupShapeItem::KindOrderField;
    item.kindFlags = static_cast<u16>(other | static_cast<u32>(order + MiddleOrder) << SetupShapeItem::KindOrderShift);
    MarkItemViewCaches(item);
}

/// The item's entries: allocated the first time, cleared the next
void PrepareEntries(SetupShapeItem& item, SetupAllocContext* pCtx) {
    const ShapeResource& resource = *item.pShape;
    if (!(item.bindingFlags & ItemBindingFlag::HasEntries)) {
        item.bindingFlags |= ItemBindingFlag::HasEntries;
        const ShapeBindingEntries entries = AllocShapeBindingEntries(resource, pCtx);
        item.pEntries = entries.pEntries;
        item.entryCount = static_cast<u8>(entries.count);
        item.entryStride = static_cast<u8>(entries.stride);
        for (s32 i = 0; i < ShapeProgramSlots; ++i) item.slotEntries[i] = resource.slotEntries[i];
        return;
    }
    for (s32 i = 0; i < item.entryCount; ++i) {
        ShapeBindingEntry& entry = item.GetEntry(i);
        if (entry.pProgram) ClearCaches(entry, resource.cacheCount);
    }
    item.bindingFlags &= static_cast<u8>(~ItemBindingFlag::VertexListEnded);
    item.pathFlags &= ~ItemPathFlag::IndexStream;
}

void FillEntries(SetupShapeItem& item) {
    for (s32 i = 0; i < ShapeProgramSlots; ++i) {
        if (item.slotEntries[i] == SetupShapeItem::NoEntry) continue;
        const ShapeProgramSlot& slot = item.pShape->slots[i];
        if (slot.owner != i) continue;
        ShapeBindingEntry& entry = item.GetEntry(static_cast<u8>(item.slotEntries[i]));
        entry.pProgram = slot.pProgram;
        entry.pProgramObject = slot.pProgramObject;
        if (slot.pVertexList && NN_UTIL_HAS_ANY(slot.pVertexList->flags, agl::lyr::CommandListFlag::Ended)) {
            item.bindingFlags |= ItemBindingFlag::VertexListEnded;
        }
        if (item.pOcclusionQuery && item.pOcclusionQuery->ResolveIndexStream(entry)) item.pathFlags |= ItemPathFlag::IndexStream;
    }
}

}  // namespace

void SetupShapeItem::InitBindings(SetupAllocContext* pCtx) {
    pShape = pModel->pShapeEntries[shapeIndex].GetResource()->pUserPtr;
    pMaterialResource = pModel->GetMaterial(materialIndex)->pShading->pParams;
    if (!(bindingFlags & ItemBindingFlag::FixedEntries)) {
        PrepareEntries(*this, pCtx);
        FillEntries(*this);
    }
    for (u8 i = 0; i < ItemPassSlots; ++i) passSlots[i] = i;

    const MaterialResource& material = *pMaterialResource;
    stateFlags = static_cast<u8>((material.unk15a & ~ItemStateBit) | (stateFlags & ItemStateBit));
    unk10 = pShape->unk66c;
    SetItemLayer(*this, material.layer);
    const s32 order = MaterialOrders[material.unk15b];
    SetItemOrder(*this, (material.flags158 & MaterialBlendMode) == MaterialBlendMode2 ? -order : order);
}

void AllocShapeItemViewLists(SetupShapeItem& item, sead::Heap* pAllocator) {
    const s32 views = item.pModel->GetViewCount();
    auto* pLists = static_cast<ItemSubmeshRuns*>(AllocSetupMemory(pAllocator, sizeof(ItemSubmeshRuns) * static_cast<u64>(views), ListAlignment));
    item.pViewLists = pLists;
    for (s32 v = 0; v < views; ++v) {
        ItemSubmeshRuns& list = pLists[v];
        list.pRuns = nullptr;
        list.pSecondRuns = nullptr;
        list.lod = ItemSubmeshRuns::kCulledLod;
        list.flags = 1u << ItemSubmeshRuns::kBuildBit;
    }
}

SubmeshRun* AllocModelViewRunBuffer(SetupUnit& unit, sead::Heap* pAllocator) {
    u64 runs = 0;
    const s32 shapes = unit.GetShapeItemCount();
    for (s32 k = 0; k < shapes; ++k) runs += GetShapeRunCount(*unit.pShapeEntries[k].GetResource()) + 1;
    auto* pRuns = static_cast<SubmeshRun*>(AllocSetupMemory(pAllocator, sizeof(SubmeshRun) * runs, ListAlignment));
    for (u64 i = 0; i < runs; ++i) pRuns[i] = {};
    return pRuns;
}

void NotifyModelInstancesChanged(SetupUnit& unit) {
    unit.drawItemCount = unit.baseItemCount + unit.GetShapeItemCount();
    if (unit.pInstanceSet) unit.drawItemCount += unit.pInstanceSet->count;
}


}  // namespace gsys

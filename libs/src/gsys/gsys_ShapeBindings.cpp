#include <new>

#include "agl/agl_GPUMemBlock.h"
#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_ModelItems.h"

namespace gsys {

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
        entry.GetCaches()[i].unk00 = 0;
        entry.GetCaches()[i].unk08 = 0;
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
    auto* pBlock = new (AllocSetupMemory(pCtx->pAllocator, size, ListAlignment)) agl::GPUMemBlockBase;
    if (resource.entryBlockSize != 0) {
        agl::GPUMemBlockDesc desc;
        desc.size = resource.entryBlockSize;
        desc.pHeap = pCtx->pGpuHeap;
        desc.alignment = EntryBlockAlignment;
        desc.kind = EntryBlockKind;
        desc.pName = "gsys::ShapeDL";
        agl::AllocGPUMemBlock(*pBlock, desc, 1);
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
    for (u32 v = 0; v < pSet->viewCount; ++v) pSet->pViewCaches[ViewCacheStride * v + ViewCacheRebuildOffset] |= 1u;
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
    item.bindingFlags &= static_cast<u8>(~ItemBindingFlag::Variation);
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
        if (slot.pState && (slot.pState->flags & ShapeProgramState::Variation)) item.bindingFlags |= ItemBindingFlag::Variation;
        if (item.pOcclusionQuery && item.pOcclusionQuery->ResolveIndexStream(entry)) item.pathFlags |= ItemPathFlag::IndexStream;
    }
}

}  // namespace

void SetupShapeItem::InitBindings(SetupAllocContext* pCtx) {
    pShape = pModel->pShapeEntries[shapeIndex].pShape->pResource;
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

void AllocShapeItemViewLists(SetupShapeItem& item, void* pAllocator) {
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

SubmeshRun* AllocModelViewRunBuffer(SetupUnit& unit, void* pAllocator) {
    u64 runs = 0;
    const s32 shapes = unit.GetShapeItemCount();
    for (s32 k = 0; k < shapes; ++k) runs += GetShapeRunCount(*unit.pShapeEntries[k].pShape) + 1;
    auto* pRuns = static_cast<SubmeshRun*>(AllocSetupMemory(pAllocator, sizeof(SubmeshRun) * runs, ListAlignment));
    for (u64 i = 0; i < runs; ++i) pRuns[i] = {};
    return pRuns;
}

void NotifyModelInstancesChanged(SetupUnit& unit) {
    unit.drawItemCount = unit.baseItemCount + unit.GetShapeItemCount();
    if (unit.pInstanceSet) unit.drawItemCount += unit.pInstanceSet->count;
}

}  // namespace gsys

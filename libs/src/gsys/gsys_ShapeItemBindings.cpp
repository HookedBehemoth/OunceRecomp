// A shape item's program bindings: made and filled from its shape and material, and given back with the item
#include <new>

#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_TextureData.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

namespace {

constexpr s32 EntryAlignment = 8;
constexpr u32 EntryBlockAlignment = 4;
constexpr u16 EntryBlockKind = 3;
constexpr u8 MaterialBlendMode = 7u;
constexpr u8 MaterialBlendMode2 = 2;
constexpr u8 ItemStateBit = 1u << 3;
constexpr s32 FirstLayer = -32;
constexpr s32 MiddleOrder = 8;
/// A material's place in its layer, by its unk15b
constexpr s32 MaterialOrders[6] = {0, 6, 5, 7, 2, 3};

const ModelUnit& GetModel(const SetupShapeItem& item) { return *reinterpret_cast<const ModelUnit*>(item.pModel); }

struct ShapeBindingEntries {
    u8* pEntries = nullptr;
    s32 count = 0;
    s32 stride = 0;
};

/// The entry's caches emptied: as many as the item's entries were made with (its shape may be another now, or gone)
void ClearCaches(const SetupShapeItem& item, ShapeBindingEntry& entry) {
    const s32 count = (item.entryStride - static_cast<s32>(sizeof(ShapeBindingEntry))) / static_cast<s32>(sizeof(ShapeBindingCache));
    for (s32 i = 0; i < count; ++i) {
        entry.GetCaches()[i].recorded.Reset();
        entry.GetCaches()[i].flags = 0;
    }
}

/// The entry in its place, with its caches (one at least)
void MakeEntry(u8* pPlace, s32 cacheCount) {
    auto* pEntry = new (pPlace) ShapeBindingEntry;
    new (pEntry->GetCaches()) ShapeBindingCache;
    for (s32 i = 1; i < cacheCount; ++i) new (pEntry->GetCaches() + i) ShapeBindingCache;
}

/// The resource's entries, one per program slot that shares no other slot's, behind their GPU memory block
/// (shape_binding_entries_alloc)
ShapeBindingEntries AllocShapeBindingEntries(const ShapeResource& resource, SetupAllocContext* pCtx) {
    ShapeBindingEntries entries;
    if (resource.entryCount == 0) return entries;
    entries.stride = static_cast<s32>(sizeof(ShapeBindingEntry) + sizeof(ShapeBindingCache) * resource.cacheCount);
    const s32 dataSize = resource.cacheDataSize * resource.cacheCount;
    const u64 size = sizeof(agl::GPUMemBlockBase) + static_cast<u64>((entries.stride + dataSize) * resource.entryCount);
    auto* pBlock = static_cast<agl::GPUMemBlockBase*>(agl::detail::AllocHeapMemory(pCtx->pAllocator, size, EntryAlignment));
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
        MakeEntry(entries.pEntries + entries.stride * entries.count, resource.cacheCount);
        ++entries.count;
    }
    return entries;
}

void MarkItemViewCaches(const SetupShapeItem& item) {
    if (item.pModel == nullptr) return;
    if (PassMaterialSet* pSet = GetModel(item).pMaterialSet) pSet->RebuildViewCaches();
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
        if (entry.pProgram) ClearCaches(item, entry);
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
    const ModelUnit& model = GetModel(*this);
    pShape = model.pShapeEntries[shapeIndex].GetResource()->pUserPtr;
    pMaterialResource = &model.GetMaterialResource(materialIndex);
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

void SetupShapeItem::Destruct() {
    if ((bindingFlags & ItemBindingFlag::HasEntries) != 0) {
        if ((bindingFlags & ItemBindingFlag::FixedEntries) == 0 && entryCount != 0 && pEntries != nullptr) {
            for (s32 i = 0; i < entryCount; ++i) ClearCaches(*this, GetEntry(i));
            // (their GPU memory block lies right before them)
            static_cast<agl::GameGPUMemBlock*>(reinterpret_cast<agl::GPUMemBlockBase*>(pEntries) - 1)->Delete();
            pEntries = nullptr;
        }
        bindingFlags &= static_cast<u8>(~ItemBindingFlag::HasEntries);
    }
    if (pViewLists != nullptr) {
        // (the runs are one buffer of the model's, which its first shape's lists begin: AllocModelViewRunBuffer)
        const s32 views = shapeIndex == 0 ? GetModel(*this).GetViewCount() : 0;
        for (s32 v = 0; v < views; ++v) {
            if (pViewLists[v].pRuns != nullptr) agl::DeleteObject(pViewLists[v].pRuns, sizeof(SubmeshRun));
            pViewLists[v].pRuns = nullptr;
        }
        agl::DeleteObject(pViewLists, sizeof(ItemSubmeshRuns));
        pViewLists = nullptr;
    }
    if (pOcclusionQuery != nullptr) {
        reinterpret_cast<ShapeOcclusionQueryOfGame*>(pOcclusionQuery)->Delete();
        pOcclusionQuery = nullptr;
    }
}

}  // namespace gsys

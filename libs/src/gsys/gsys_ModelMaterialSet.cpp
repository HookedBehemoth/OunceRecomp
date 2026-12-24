#include <algorithm>
#include <iterator>
#include <new>

#include "gsys/gsys_ModelInit.h"
#include "gsys/gsys_ModelItems.h"
#include "gsys/gsys_RenderPipeline.h"
#include "nn/util/util_BitUtil.h"

namespace gsys {

namespace {

constexpr s32 ListAlignment = 8;
constexpr u32 MaterialStateBits = 26;
constexpr u32 MaterialViewFlags = 17;
/// A set's view cache before its first build (meaning of the bit unknown)
constexpr u32 EmptyViewCacheWord = 4u << 24;

/// A view's LOD table before the model's size is known
constexpr f32 FirstLodDistance = 0.25f;
constexpr f32 FirstLodUnk04 = 0.0625f;
constexpr f32 FirstLodStepScale = 16.0f / 3.0f;
constexpr f32 FirstSizeThresholds[] = {0.25f, 0.125f, 0.0625f};
constexpr u8 NoCascadeCut = 16;

/// Memory for `count` new objects; null without memory or objects
template <class T>
T* NewArray(ModelInitHeap& heap, s32 count) {
    if (count < 1) return nullptr;
    T* pArray = static_cast<T*>(heap.Alloc(sizeof(T) * static_cast<u64>(count), ListAlignment));
    if (pArray != nullptr) {
        for (s32 i = 0; i < count; ++i) new (&pArray[i]) T;
    }
    return pArray;
}

void InitViewCache(ShapeViewCache& cache, s32 shapes, u16 recordCount, ModelInitHeap& heap) {
    cache.word = EmptyViewCacheWord;
    cache.pRecords = NewArray<ShapeListRecord>(heap, recordCount);
    for (ShapeListQueue& queue : cache.queues) {
        queue.ppRecords = static_cast<ShapeListRecord**>(heap.Alloc(sizeof(ShapeListRecord*) * static_cast<u64>(shapes), ListAlignment));
        queue.capacity = static_cast<u16>(shapes);
    }
}

void InitLodBlock(ModelLodBlock& block) {
    block.lodTable.distance = FirstLodDistance;
    block.lodTable.unk04 = FirstLodUnk04;
    block.lodTable.stepScale = FirstLodStepScale;
    std::copy(std::begin(FirstSizeThresholds), std::end(FirstSizeThresholds), block.lodTable.sizeThresholds);
    block.lodTable.cascadeCut = NoCascadeCut;
    block.record.pLodSource = &block.record.lod;
    block.record.visibilityMask = ~0u;
    block.record.screenSize = 1.0f;
    block.record.querySlotCount = ~0u;
    block.record.previousSlotCount = ~0u;
    block.pBlockSetVtable = engine::pDrawBlockSetVtable;
}

void MarkChanged(PassMaterialSet& set, s32 material) {
    set.flags |= MaterialSetRebuildFlag;
    set.pMaterials[material].flags |= MaterialFlag::Rebuild;
}

void SetMaterialFlag(PassMaterialSet& set, s32 material, u32 flag, bool on) {
    u32& flags = set.pMaterials[material].flags;
    if (on == ((flags & flag) != 0)) return;
    flags = on ? (flags | flag) : (flags & ~flag);
    MarkChanged(set, material);
}

/// The unit's list of visible shapes
void ListVisibleShapes(ModelUnit& unit, u16* pIndices) {
    unit.shapeIndexCount = 0;
    for (s32 k = 0; k < static_cast<s32>(unit.GetShapeItemCount()); ++k) {
        const ShapeListItem* pItem = unit.GetShapeItem(k);
        if (pItem != nullptr && pItem->IsVisible()) pIndices[unit.shapeIndexCount++] = static_cast<u16>(k);
    }
}

}  // namespace

void* ModelInitHeap::AllocOwn(u64 allocSize, s32 alignment) {
    const u64 step = static_cast<u32>(alignment);
    const u64 free = reinterpret_cast<u64>(pBase) + used;
    const u64 place = nn::util::AlignUpToMultiple(free, step);
    used += place + allocSize - free;
    return reinterpret_cast<void*>(place);
}

void InitMaterialSet(PassMaterialSet& set, s32 materials, s32 shapes, s32 views, ModelInitHeap& heap) {
    set.materialCount = static_cast<u16>(materials);
    set.shapeCount = static_cast<u16>(shapes);
    set.viewCount = static_cast<u8>(views);
    set.cascadeMaskAny = 0xff;
    set.layerMask = 0xff;
    set.recordCount = static_cast<u16>(shapes * PassMaterialSet::RecordsPerShape);

    if (views >= 1) {
        set.pViewCaches = NewArray<ShapeViewCache>(heap, views);
        for (s32 v = 0; v < views; ++v) InitViewCache(set.pViewCaches[v], shapes, set.recordCount, heap);
    }
    set.pMaterials = NewArray<MaterialSetEntry>(heap, materials);
    for (s32 m = 0; m < materials && set.pMaterials != nullptr; ++m) {
        set.pMaterials[m].viewMask = 0xff;
        set.pMaterials[m].cascadeMask = 0xff;
    }
    set.pViews = NewArray<MaterialViewEntry>(heap, views * materials);
}

u32 ModelUnit::GetMaterialStateOptionOwn(s32 material, u32 bit) const {
    const MaterialResource& options = GetMaterialResource(material);
    switch (bit) {
        case 0: return (options.flags160 >> 2 & 1u) != 0;
        case 1: return (options.flags160 >> 3 & 1u) != 0;
        case 2: return (options.flags160 >> 4 & 1u) != 0;
        case 3: return (options.flags160 >> 5 & 1u) != 0;
        case 4: return (options.flags161 & 1u) != 0;
        case 7: return options.flags15d == 2;
        case 8: return (options.flags208 >> 2 & 1u) != 0;
        case 10: return (options.flags208 >> 5 & 1u) != 0;
        case 12: return (options.flags208 >> 6 & 1u) != 0;
        case 13: return (options.flags208 >> 3 & 1u) != 0;
        case 15: return (options.flags209 >> 1 & 1u) != 0;
        case 16: return (options.flags208 >> 7 & 1u) != 0;
        case 17: return (options.flags209 & 1u) != 0;
        case 18: return (options.flags209 >> 2 & 1u) != 0;
        case 19: return (options.flags209 >> 3 & 1u) != 0;
        case 20: return (options.flags209 >> 4 & 1u) != 0;
        case 24: return false;
        default: return (pMaterialSet->pMaterials[material].state >> (bit & 31u) & 1u) != 0;
    }
}

u32 ModelUnit::GetMaterialViewFlagOwn(s32 material, u32 flag, s32 view) const {
    const MaterialResource& options = GetMaterialResource(material);
    if (flag == ViewEntryFlag::ParamCast) return (options.flags160 & 1u) != 0;
    if (flag == ViewEntryFlag::FarCast) return (options.flags160 >> 1 & 1u) != 0;
    const s32 index = material * pMaterialSet->viewCount + view;
    return (pMaterialSet->pViews[index].flags >> (flag & 31u) & 1u) != 0;
}

u32 ModelUnit::GetShapeMaterialIndexOwn(s32 k) const { return pShapeEntries[k].GetResource()->materialIndex; }

bool ModelUnit::SetupMaterialOwn(s32 material, sead::Heap*) {
    PassMaterialSet& set = *pMaterialSet;
    const MaterialResource& resource = GetMaterialResource(material);
    SetMaterialFlag(set, material, MaterialFlag::Summary8, (resource.flags208 & 3u) == 1);
    SetMaterialFlag(set, material, MaterialFlag::Summary10, (resource.flags208 & 0x10u) != 0);
    if (set.pMaterials[material].stateClass != resource.flags158) {
        set.pMaterials[material].stateClass = resource.flags158;
        MarkChanged(set, material);
    }
    if (ModelMaterialListener* pListener = GetPipelineManager().pMaterialListener) pListener->OnMaterialChanged(this, material);
    return true;
}

void SetupMaterialFlags(ModelUnit* pUnit, s32 material, SetupAllocContext* pContext) {
    ModelUnit& unit = *pUnit;
    for (u32 bit = 0; bit < MaterialStateBits; ++bit) {
        const bool on = (unit.GetMaterialStateOption(material, bit) & 1u) != 0;
        PassMaterialSet& set = *unit.pMaterialSet;
        u32& state = set.pMaterials[material].state;
        if (on == ((state >> bit & 1u) != 0)) continue;
        state ^= 1u << bit;
        MarkChanged(set, material);
    }
    for (s32 v = 0; v < unit.GetViewCount(); ++v) {
        for (u32 flag = 0; flag < MaterialViewFlags; ++flag) {
            SetModelVariantFlag(*unit.pMaterialSet, material, flag, unit.GetMaterialViewFlag(material, flag, v) & 1u, v);
        }
    }
    unit.SetupMaterial(material, pContext->pAllocator);
    for (u32 k = 0; k < unit.GetShapeItemCount(); ++k) {
        if (unit.GetShapeMaterialIndex(static_cast<s32>(k)) != static_cast<u32>(material)) continue;
        if (ShapeListItem* pItem = unit.GetShapeItem(static_cast<s32>(k))) pItem->InitBindings(pContext);
    }
    if (ModelInstanceListener* pListener = GetPipelineManager().pInstanceListener) {
        pListener->OnMaterialSetUp(&unit, material, pContext->pAllocator);
    }
}

void BuildMaterialSet(ModelUnit* pUnit, const ModelInitAlloc* pAlloc) {
    ModelUnit& unit = *pUnit;
    ModelInitHeap& heap = *pAlloc->pHeap;
    unit.pLodBlocks = NewArray<ModelLodBlock>(heap, unit.GetViewCount());
    for (s32 v = 0; v < unit.GetViewCount(); ++v) InitLodBlock(unit.pLodBlocks[v]);

    u16* pIndices = NewArray<u16>(heap, static_cast<s32>(unit.GetShapeItemCount()));
    unit.pShapeIndices = pIndices;

    const s32 materials = unit.GetMaterialCount();
    const s32 shapes = static_cast<s32>(unit.GetShapeItemCount());
    const s32 views = unit.GetViewCount();
    auto* pSet = new (heap.Alloc(sizeof(PassMaterialSet), ListAlignment)) PassMaterialSet;
    InitMaterialSet(*pSet, materials, shapes, views, heap);
    unit.pMaterialSet = pSet;

    for (s32 m = 0; m < unit.GetMaterialCount(); ++m) {
        const s32 viewCount = unit.GetViewCount();
        for (s32 v = 0; v < viewCount; ++v) SetModelViewAlpha(unit.pMaterialSet, &unit, m, v, 1.0f);
        SetupMaterialFlags(&unit, m, pAlloc->pContext);
        SetModelVariantFlag(*unit.pMaterialSet, m, ViewEntryFlag::TranslucentBit, 1, AllViews);
    }
    ListVisibleShapes(unit, pIndices);
    unit.pMaterialSet->RebuildViewCaches();

    unit.drawItemCount = unit.baseItemCount + static_cast<s32>(unit.GetShapeItemCount());
    if (unit.pInstanceSet != nullptr) unit.drawItemCount += unit.pInstanceSet->count;
    unit.pSphere[3] = 1.0f;
}

}  // namespace gsys

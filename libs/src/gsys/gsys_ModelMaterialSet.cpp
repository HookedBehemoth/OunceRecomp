#include <algorithm>
#include <iterator>
#include <new>

#include "gsys/gsys_ModelInit.h"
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
void ListVisibleShapes(SetupUnit& unit) {
    unit.visibleCount = 0;
    for (s32 k = 0; k < unit.GetShapeItemCount(); ++k) {
        const SetupShapeItem* pItem = unit.GetShapeItem(k);
        if (pItem != nullptr && pItem->IsVisible()) unit.pVisibleShapes[unit.visibleCount++] = static_cast<u16>(k);
    }
}

}  // namespace

void* ModelInitHeap::Alloc(u64 allocSize, s32 alignment) {
    const u64 step = static_cast<u64>(static_cast<s64>(alignment));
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

void SetupMaterialStateClass(PassUnit& unit, s32 material) {
    PassMaterialSet& set = *unit.pMaterialSet;
    const MaterialResource& resource = unit.GetMaterialResource(material);
    SetMaterialFlag(set, material, MaterialFlag::Summary8, (resource.flags208 & 3u) == 1);
    SetMaterialFlag(set, material, MaterialFlag::Summary10, (resource.flags208 & 0x10u) != 0);
    if (set.pMaterials[material].stateClass != resource.flags158) {
        set.pMaterials[material].stateClass = resource.flags158;
        MarkChanged(set, material);
    }
    if (ModelMaterialListener* pListener = GetPipelineManager().pMaterialListener) pListener->OnMaterialChanged(unit, material);
}

void SetupMaterialFlags(ModelSetupUnit& unit, s32 material, SetupAllocContext* pCtx) {
    PassMaterialSet& set = *unit.pass.pMaterialSet;
    for (u32 bit = 0; bit < MaterialStateBits; ++bit) {
        u32& state = set.pMaterials[material].state;
        const bool on = (unit.pass.GetMaterialStateOption(material, bit) & 1u) != 0;
        if (on == ((state >> bit & 1u) != 0)) continue;
        state ^= 1u << bit;
        MarkChanged(set, material);
    }
    for (s32 v = 0; v < unit.setup.GetViewCount(); ++v) {
        for (u32 flag = 0; flag < MaterialViewFlags; ++flag) {
            SetModelVariantFlag(set, material, flag, unit.pass.GetMaterialViewFlag(material, flag, v), v);
        }
    }
    unit.pass.SetupMaterial(material, pCtx->pAllocator);
    for (s32 k = 0; k < unit.setup.GetShapeItemCount(); ++k) {
        if (unit.setup.GetShapeMaterialIndex(k) != material) continue;
        if (SetupShapeItem* pItem = unit.setup.GetShapeItem(k)) pItem->InitBindings(pCtx);
    }
    if (ModelInstanceListener* pListener = GetPipelineManager().pInstanceListener) {
        pListener->OnMaterialSetUp(unit.setup, material, pCtx->pAllocator);
    }
}

void BuildModelMaterialSet(ModelSetupUnit& unit, ModelInitHeap& heap, SetupAllocContext* pCtx) {
    SetupUnit& setup = unit.setup;
    setup.pLodBlocks = NewArray<ModelLodBlock>(heap, setup.GetViewCount());
    unit.model.pLodBlocks = setup.pLodBlocks;
    for (s32 v = 0; v < setup.GetViewCount(); ++v) InitLodBlock(setup.pLodBlocks[v]);

    setup.pVisibleShapes = NewArray<u16>(heap, setup.GetShapeItemCount());
    std::fill_n(setup.pVisibleShapes, setup.pVisibleShapes ? setup.GetShapeItemCount() : 0, u16(0));

    auto* pSet = new (heap.Alloc(sizeof(PassMaterialSet), ListAlignment)) PassMaterialSet;
    InitMaterialSet(*pSet, setup.GetMaterialCount(), setup.GetShapeItemCount(), setup.GetViewCount(), heap);
    unit.pass.pMaterialSet = setup.pMaterialSet = unit.model.pMaterialSet = pSet;

    for (s32 m = 0; m < setup.GetMaterialCount(); ++m) {
        const s32 views = setup.GetViewCount();
        for (s32 v = 0; v < views; ++v) SetModelViewAlpha(*pSet, unit.pass, 1.0f, m, v);
        SetupMaterialFlags(unit, m, pCtx);
        SetModelVariantFlag(*pSet, m, ViewEntryFlag::TranslucentBit, 1, AllViews);
    }
    ListVisibleShapes(setup);
    pSet->RebuildViewCaches();

    setup.drawItemCount = setup.baseItemCount + setup.GetShapeItemCount();
    if (setup.pInstanceSet != nullptr) setup.drawItemCount += setup.pInstanceSet->count;
    unit.model.pSphere[3] = 1.0f;
}

}  // namespace gsys

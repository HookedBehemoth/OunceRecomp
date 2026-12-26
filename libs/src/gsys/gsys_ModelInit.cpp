#include "gsys/gsys_ModelInit.h"
#include "gsys/gsys_ModelGroup.h"
#include "gsys/gsys_ModelResource.h"
#include "gsys/gsys_RenderPipeline.h"

#include <cstring>

#include "agl/agl_DrawHolder.h"
#include "engine/engine_Calls.h"
#include "nn/util/util_BitUtil.h"

namespace gsys {

namespace {

constexpr s32 UnitAlignment = 0x10;
constexpr usize PartAlignment = 8;

/// The unit's place before its owner sets one (the game passes sead's identity matrix and unit vector)
constexpr f32 IdentityRows[3][4] = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}};
constexpr f32 UnitScale[3] = {1.0f, 1.0f, 1.0f};

/// The GPU memory of the model object's blocks: its kind, its name, the block object's alignment
constexpr u32 BlockMemoryKind = 3;
constexpr const char* BlockMemoryName = "gsys::ModelNW";
constexpr s32 BlockObjectAlignment = 8;
/// The unit's model's least pool size is a multiple of this
constexpr u64 BlockPoolExtraAlignment = 4;

/// MaterialSetEntry::state: set once the material's textures are bound (meaning unknown)
constexpr u32 TexturesBoundState = 1u << 25;

/// The memory BuildMaterialSet takes
usize GetMaterialSetSize(usize materials, usize shapes, usize views) {
    const usize viewSize = sizeof(ShapeViewCache) +
                           shapes * (PassMaterialSet::RecordsPerShape * sizeof(ShapeListRecord) +
                                     ShapeQueue::kCount * sizeof(ShapeListRecord*));
    const usize size = nn::util::AlignUp(materials * sizeof(MaterialSetEntry), PartAlignment) + shapes * sizeof(u64) +
                       views * (sizeof(ModelLodBlock) + viewSize) +
                       nn::util::AlignUp(materials * views * sizeof(MaterialViewEntry), PartAlignment) + sizeof(PassMaterialSet);
    return nn::util::AlignUp(size, PartAlignment);
}

u32 GetCopyCount(u16 ring) { return (ring >> ShapeModelCycle::kLengthShift) & ShapeModelCycle::kLengthMask; }
u32 GetAllCopiesMask(u16 ring) { return ~(~0u << GetCopyCount(ring)); }

/// The unit's flags and block copies from the record
void InitFlags(ModelUnit& unit, const ModelInitRecord& record) {
    const auto& model = *static_cast<const ModelResourceModel*>(record.pRes->pUserPtr);
    if (model.pResource->flags2ac & ModelResource::Flag_UnitSetting) unit.placementFlags |= SetupUnitFlag::ModelSetting;
    if (record.previousBlocks == 1) unit.placementFlags |= SetupUnitFlag::PreviousBlocks;
    if (record.copyCount != -1) {
        unit.ring = static_cast<u16>((unit.ring & ~(ShapeModelCycle::kLengthMask << ShapeModelCycle::kLengthShift)) |
                                     (static_cast<u32>(record.copyCount) << ShapeModelCycle::kLengthShift));
    }
}

/// The model object's blocks in GPU memory of their own (a block of the context's GPU heap, or the thread's)
void MakeBlockMemory(ModelUnit& unit, nn::g3d::ModelObj& obj, SetupAllocContext& context, usize size) {
    const auto* pDevice = static_cast<const nn::gfx::Device*>(agl::GetRenderManager().pDevice);
    const auto& model = *static_cast<const ModelResourceModel*>(obj.GetResource()->pUserPtr);
    agl::GPUMemBlockDesc desc;
    desc.size = size;
    desc.pHeap = context.pGpuHeap;
    desc.alignment = static_cast<u32>(obj.GetBlockBufferAlignment(pDevice));
    desc.kind = BlockMemoryKind;
    desc.minPoolSize = nn::util::AlignUp(static_cast<u64>(model.blockPoolExtra), BlockPoolExtraAlignment) + size;
    desc.pName = BlockMemoryName;

    // (the block made as the engine inlines its making: agl's block class, its memory one copy)
    auto* pBlock = static_cast<agl::GPUMemBlockBase*>(
        agl::detail::AllocHeapMemory(context.pGpuHeap, sizeof(agl::GPUMemBlockBase), BlockObjectAlignment));
    pBlock->Construct(engine::pGpuMemBlockVirtuals, context.pGpuHeap != nullptr ? context.pGpuHeap : sead::GetCurrentHeap());
    // (the thread's heap asked again when the memory failed, its answer unused, as the game's check does)
    if (!pBlock->Allocate(desc, 1) && context.pGpuHeap == nullptr) sead::GetCurrentHeap();
    pBlock->SetKind(static_cast<u16>(BlockMemoryKind));

    agl::detail::MemoryPool* pPool = pBlock->GetMemoryPool();
    unit.blockMemory = agl::GPUMemAddress(pPool != nullptr ? pBlock->GetMemoryPoolOffset() : 0,
                                          pPool != nullptr ? pPool->GetSerial() : 0u, pPool, pBlock);
    if (unit.blockPool.IsInitialized()) unit.blockPool.ClearInitialized();
    const agl::detail::MemoryPoolHeap* pHeap = pPool != nullptr ? pPool->GetHeap() : nullptr;
    unit.blockPool.Attach(pPool != nullptr ? pPool->GetNativePool() : nullptr,
                          pHeap != nullptr ? pHeap->GetStorage() : pBlock->GetMemory());
    obj.SetupBlockBuffer(pDevice, &unit.blockPool, static_cast<s64>(unit.blockMemory.offset), size);
}

/// Every copy of the material's block, with the file's values
void InitMaterialBlocks(const nn::g3d::MaterialObj& material, const Material& view) {
    const u64 size = material.GetMaterialBlockSize();
    if (size == 0) return;
    for (s32 copy = 0; copy < material.GetCopyCount(); ++copy) {
        const nn::gfx::Buffer& block = *material.GetMaterialBlock(copy);
        void* pBlock = block.Map();
        std::memcpy(pBlock, view.pShading->pParams->pBlockSource->Map(), size);
    }
}

/// Each material's block, and its textures' record with a ref per sampler
void InitMaterials(ModelUnit& unit, MaterialTextures* pTextures, MaterialTextureRef* pRefs) {
    nn::g3d::ModelObj& obj = unit.GetModelObj();
    const s32 count = unit.materialCount;
    for (s32 m = 0; m < count; ++m) {
        Material& view = *unit.GetMaterial(m);
        const nn::g3d::MaterialObj& material = *obj.GetMaterial(m);
        InitMaterialBlocks(material, view);
        const u32 samplers = material.GetResource()->GetSamplerCount();
        MaterialTextures& textures = pTextures[m];
        textures.pModel = &unit;
        textures.material = static_cast<u16>(m);
        textures.flags = 0;
        textures.pRefs = samplers != 0 ? pRefs : nullptr;
        textures.pTextureA = nullptr;
        textures.pTextureB = nullptr;
        view.pTextures = &textures;
        pRefs += samplers;
    }
}

/// The item's per-view submesh runs, one per view of its unit
void AllocShapeItemViewLists(ShapeListItem& item, sead::Heap* pAllocator) {
    const s32 views = item.pModel->GetViewCount();
    item.pSubmeshRuns = static_cast<ItemSubmeshRuns*>(engine::heap_alloc(sizeof(ItemSubmeshRuns) * static_cast<u64>(views), pAllocator,
                                                                         alignof(ItemSubmeshRuns)));
    for (s32 v = 0; v < views; ++v) {
        ItemSubmeshRuns& runs = item.pSubmeshRuns[v];
        runs.pRuns = nullptr;
        runs.pSecondRuns = nullptr;
        runs.lod = ItemSubmeshRuns::kCulledLod;
        runs.flags = 1u << ItemSubmeshRuns::kBuildBit;
    }
}

/// Each shape's item (made when it has none) with its LOD limit and paths, its owner's view caches rebuilt; the unit's
/// LOD count, then with submesh paths and the record's view lists the items' per-view lists and run buffers
/// (gsys::InitModelUnit's, after the instance set)
void InitShapeItems(ModelUnit& unit, const ModelInitRecord& record, SetupAllocContext& context) {
    const u32 count = unit.shapeCount;   // (read once)
    const bool viewLists = record.viewLists != 0;
    s32 lodLimit = 1;
    if (count != 0) {
        bool queries = false;
        for (u32 k = 0; k < count; ++k) {
            ShapeListItem* pItem = const_cast<ShapeListItem*>(unit.ppShapes[k]);
            if (pItem == nullptr) pItem = unit.CreateShapeItem(static_cast<s32>(k), context.pAllocator);
            const nn::g3d::ResShape& shape = *unit.pShapeEntries[k].GetResource();
            const u8 limit = shape.pUserPtr->lodLimit;
            if (limit > lodLimit) lodLimit = limit;
            if (pItem == nullptr) continue;
            pItem->flags = static_cast<u16>((pItem->flags & ~SetupShapeItem::LodLimitField) |
                                            (static_cast<u32>(limit) << SetupShapeItem::LodLimitShift));
            if (pItem->pModel != nullptr && pItem->pModel->pMaterialSet != nullptr) pItem->pModel->pMaterialSet->RebuildViewCaches();
            if (shape.meshCount != 0 && pItem->GetPartCount(0) >= 2) {
                unit.placementFlags |= SetupUnitFlag::SubmeshPaths;
                pItem->drawFlags |= nn::util::ToUnderlying(ItemPathFlag::SubmeshesA);
                if (viewLists) pItem->drawFlags |= nn::util::ToUnderlying(ItemPathFlag::ViewList);
            }
            if (pItem->pOcclusionQuery != nullptr) queries = true;
            if (record.previousBlocks == 1) pItem->drawFlags |= nn::util::ToUnderlying(ItemPathFlag::PreviousShapeBlock);
        }
        if (queries) unit.cullFlags |= SetupQueryFlag::OcclusionQuery;
    }
    unit.SetLodCount(lodLimit);
    if (!(unit.placementFlags & SetupUnitFlag::SubmeshPaths) || !viewLists) return;

    // the per-view lists and run buffers
    unit.cullFlags |= SetupQueryFlag::ViewLists;
    for (u32 k = 0; k < count; ++k) {
        if (ShapeListItem* pItem = const_cast<ShapeListItem*>(unit.ppShapes[k])) AllocShapeItemViewLists(*pItem, context.pAllocator);
    }
    for (s32 v = 0; v < unit.GetViewCount(); ++v) {
        SubmeshRun* pRuns = unit.AllocViewRunBuffer(context.pAllocator);
        const s32 items = static_cast<s32>(unit.GetShapeItemCount());   // (once per view)
        for (s32 k = 0; k < items; ++k) {
            ShapeListItem* pItem = const_cast<ShapeListItem*>(unit.ppShapes[k]);
            if (pItem == nullptr) continue;
            if (pItem->pSubmeshRuns != nullptr) pItem->pSubmeshRuns[v].pRuns = pRuns;
            pRuns += GetShapeRunCount(*unit.pShapeEntries[k].GetResource()) + 1;
        }
    }
}

/// Each sampler's ref of the material: its texture, held by the texture manager when the manager's records hold it
void BindMaterialTextures(ModelUnit& unit, s32 m, agl::TextureDataMgr* pManager) {
    const Material& view = *unit.GetMaterial(m);
    const u32 samplers = unit.GetModelObj().GetMaterial(m)->GetResource()->GetSamplerCount();
    if (samplers == 0) return;
    MaterialTextures& textures = *view.pTextures;
    for (u32 i = 0; i < samplers; ++i) {
        MaterialTextureRef& ref = textures.pRefs[i];
        ref = {};
        ref.pUser = &GetPipelineManager().textureUser;
        ref.pArg = &textures;
        const MaterialTextureEntry* pEntry = view.ppTextures[i];
        if (pEntry == nullptr) continue;
        ref.pTexture = pEntry->GetTexture();
        if (pManager == nullptr || ref.pTexture == nullptr || !pManager->pUnitHeap->IsInside(ref.pTexture)) continue;
        const char* pName = ref.pTexture->pName->text;
        pManager->Acquire(*ref.pTexture, agl::TexNameKey::Make(pName), &ref, nullptr);
    }
}

void SetTexturesBound(PassMaterialSet& set, s32 m) {
    MaterialSetEntry& entry = set.pMaterials[m];
    if (entry.state & TexturesBoundState) return;
    entry.state |= TexturesBoundState;
    MarkMaterialChanged(set, m);
}

/// Its animations: another unit's stepped by nothing on it, else its model's own when the record asks for them
void InitAnims(ModelUnit& unit, const ModelInitRecord& record, SetupAllocContext& context) {
    if (record.pAnim != nullptr) {
        unit.pAnim = record.pAnim;
        StepAnimController(record.pAnim, &unit, 0.0f);
        return;
    }
    if (record.autoAnims != 1) return;
    const auto& model = *static_cast<const ModelResourceModel*>(unit.GetModelObj().GetResource()->pUserPtr);
    if (model.autoAnims.count == 0) return;
    auto* pController = static_cast<AnimController*>(
        engine::heap_alloc(sizeof(AnimController), context.pAllocator, alignof(AnimController)));
    pController->Construct();
    unit.pAnim = pController;
    BindModelAutoAnims(pController, &model.autoAnims, &unit, context.pAllocator);
}

}  // namespace

ModelInitLayout::ModelInitLayout(const nn::g3d::ResModel& res, s32 viewCount, usize modelSize) {
    usize samplers = 0;
    for (u32 m = 0; m < res.materialCount; ++m) samplers += res.pMaterialArray[m].GetSamplerCount();
    items = modelSize;
    copyRecords = items + res.shapeCount * sizeof(ShapeListItem*);
    textureRefs = copyRecords + res.shapeCount * sizeof(ShapeCopyRecord);
    textures = textureRefs + samplers * sizeof(MaterialTextureRef);
    fixedSize = textures + res.materialCount * sizeof(MaterialTextures);
    size = fixedSize + GetMaterialSetSize(res.materialCount, res.shapeCount, static_cast<usize>(static_cast<s64>(viewCount)));
}

void InitShapeBlocks(const ShapeBlocksRef& ref, s32 skinCount, s32 index, u32 serial) {
    ref.pRecord->dirty = 0;
    const u32 copies = GetCopyCount(*ref.pRing);
    for (u32 copy = 0; copy < copies; ++copy) {
        const nn::g3d::ShapeObj& shape = *ref.pShape;
        for (u32 view = 0; view < shape.GetCopyCount(); ++view) {
            const s32 slot = shape.IsPerView() ? static_cast<s32>(copy + view * shape.GetViewStride()) : static_cast<s32>(copy);
            const nn::gfx::Buffer& block = *shape.GetShapeBlockSlot(slot);
            WriteShapeBlockDefaults(static_cast<u8*>(block.Map()), skinCount, index, serial);
        }
    }
}

void InitModelUnit(ModelUnit* pUnit, const ModelInitRecord* pRecord, SetupAllocContext* pContext) {
    ModelUnit& unit = *pUnit;
    const ModelInitRecord& record = *pRecord;
    SetupAllocContext& context = *pContext;
    InitFlags(unit, record);

    nn::g3d::ModelObj::InitializeArgument arg;
    arg.pRes = record.pRes;
    arg.SetLodCountMaxFromShapes();
    arg.viewCount = record.viewCount;
    arg.skeletonCopyCount = arg.shapeCopyCount = arg.materialCopyCount = static_cast<s32>(GetCopyCount(unit.ring));
    arg.CalculateMemorySize();
    const usize modelSize = arg.layout.size;
    const ModelInitLayout layout(*record.pRes, record.viewCount, modelSize);

    // the one piece of memory, the model object and the parts behind it at its start
    ModelInitHeap heap;
    if (layout.size != 0) {
        sead::Heap* pHeap = context.pAllocator != nullptr ? context.pAllocator : sead::GetCurrentHeap();
        heap.pBase = static_cast<u8*>(pHeap->TryAlloc(layout.size, UnitAlignment));
        heap.size = layout.size;
    }
    auto* pMemory = static_cast<u8*>(heap.Alloc(layout.fixedSize, UnitAlignment));
    nn::g3d::ModelObj& obj = unit.GetModelObj();
    obj.Initialize(arg, pMemory, modelSize);
    unit.OnModelObjMade();
    if (const usize blockSize = obj.CalculateBlockBufferSize(static_cast<const nn::gfx::Device*>(agl::GetRenderManager().pDevice));
        blockSize != 0) {
        MakeBlockMemory(unit, obj, context, blockSize);
    }

    auto** ppShapes = reinterpret_cast<ShapeListItem**>(pMemory + layout.items);
    unit.ppShapes = ppShapes;
    unit.pShapeRecords = reinterpret_cast<ShapeCopyRecord*>(pMemory + layout.copyRecords);
    InitMaterials(unit, reinterpret_cast<MaterialTextures*>(pMemory + layout.textures),
                  reinterpret_cast<MaterialTextureRef*>(pMemory + layout.textureRefs));
    unit.pPartVtable = engine::pModelUnitVtable170;
    obj.GetSkeleton()->ResetRootBone();
    unit.placementFlags &= static_cast<u16>(~SetupUnitFlag::Unk3);
    const u32 shapes = unit.shapeCount;
    for (u32 k = 0; k < shapes; ++k) {
        ppShapes[k] = nullptr;
        const ShapeBlocksRef ref{&unit.pShapeEntries[k], &unit.pShapeRecords[k], &unit.ring};
        InitShapeBlocks(ref, unit.pShapeEntries[k].GetResource()->vertexSkinCount, 0, unit.serial);
    }

    if (record.pInstancing != nullptr) unit.CreateInstancedItems(record.pInstancing, &context);
    InitShapeItems(unit, record, context);
    const ModelInitAlloc alloc{&heap, &context};
    BuildMaterialSet(&unit, &alloc);
    // (the last LOD has no end)
    const u8 lodCount = unit.lodCount;
    for (s32 v = 0; v < unit.GetViewCount(); ++v) unit.pLodBlocks[v].lodTable.sizeThresholds[lodCount - 1] = 0.0f;

    agl::TextureDataMgr* pManager = agl::s_pTextureDataMgr;
    const s32 materials = unit.materialCount;
    for (s32 m = 0; m < materials; ++m) {
        BindMaterialTextures(unit, m, pManager);
        SetTexturesBound(*unit.pMaterialSet, m);
    }
    InitAnims(unit, record, context);
    unit.SetWorldMatrix(&IdentityRows[0][0], UnitScale);
    PrepareUnitPoints(unit);
    if (ModelInstanceListener* pListener = GetPipelineManager().pInstanceListener) pListener->OnUnitMade(&unit, &context);

    // every copy of its blocks out of date: the ring's, each shape's, the materials'
    unit.ring = static_cast<u16>((unit.ring & ~SetupUnit::RingCopyMaskField) | (GetAllCopiesMask(unit.ring) << SetupUnit::RingCopyMaskShift));
    const s32 items = static_cast<s32>(unit.GetShapeItemCount());
    for (s32 k = 0; k < items; ++k) unit.pShapeRecords[k].copyMask = static_cast<u8>(GetAllCopiesMask(unit.ring));
    unit.ring = static_cast<u16>((unit.ring & ~SetupUnit::MaterialCopyMaskField) |
                                 (GetAllCopiesMask(unit.ring) << SetupUnit::MaterialCopyMaskShift));

    auto& model = *static_cast<ModelResourceModel*>(obj.GetResource()->pUserPtr);
    nn::os::LockMutex(&model.mutex);
    model.units.pushBack(&unit);
    nn::os::UnlockMutex(&model.mutex);
}

void OnModelTextureChanged(RenderPipelineManager*, const agl::TexData&, const MaterialTextures& textures) {
    ModelUnit& unit = *textures.pModel;
    const s32 count = static_cast<s32>(unit.GetShapeItemCount());
    for (s32 k = 0; k < count; ++k) {
        if (unit.pShapeEntries[k].GetResource()->materialIndex != textures.material) continue;
        const u32 copies = GetAllCopiesMask(unit.ring);
        unit.ring = static_cast<u16>((unit.ring & ~SetupUnit::RingCopyMaskField) | (copies << SetupUnit::RingCopyMaskShift));
        unit.pShapeRecords[k].copyMask = static_cast<u8>(copies);
    }
}

}  // namespace gsys

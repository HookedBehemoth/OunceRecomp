#include "gsys/gsys_ModelInit.h"
#include "gsys/gsys_RenderPipeline.h"

#include <cstring>

#include "nn/util/util_BitUtil.h"

namespace gsys {

namespace {

constexpr s32 UnitAlignment = 0x10;
constexpr usize PartAlignment = 8;

constexpr f32 Identity[3][4] = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}};
constexpr f32 UnitScale[3] = {1.0f, 1.0f, 1.0f};

/// MaterialSetEntry::state: set once the material has its textures (meaning unknown)
constexpr u32 TexturesBoundState = 1u << 25;

template <class T>
T* At(u8* pMemory, usize place) {
    return reinterpret_cast<T*>(pMemory + place);
}

/// The memory BuildModelMaterialSet takes
usize GetMaterialSetSize(usize materials, usize shapes, usize views) {
    const usize viewSize = sizeof(ShapeViewCache) +
                           shapes * (PassMaterialSet::RecordsPerShape * sizeof(ShapeListRecord) +
                                     ShapeQueue::kCount * sizeof(ShapeListRecord*));
    const usize size = nn::util::AlignUp(materials * sizeof(MaterialSetEntry), PartAlignment) + shapes * sizeof(u64) +
                       views * (sizeof(ModelLodBlock) + viewSize) +
                       nn::util::AlignUp(materials * views * sizeof(MaterialViewEntry), PartAlignment) + sizeof(PassMaterialSet);
    return nn::util::AlignUp(size, PartAlignment);
}

/// Every copy of the material's block, with the file's values
void InitMaterialBlocks(const nn::g3d::MaterialObj& material, const MaterialResource& resource) {
    const u64 size = material.GetMaterialBlockSize();
    if (size == 0) return;
    for (s32 copy = 0; copy < material.GetCopyCount(); ++copy) {
        const nn::gfx::Buffer& block = *material.GetMaterialBlock(copy);
        void* pBlock = block.Map();
        std::memcpy(pBlock, resource.pBlockSource->Map(), size);
        block.FlushMappedRange(0, size);
    }
}

void InitMaterials(ModelInitUnit& unit, MaterialTextures* pTextures, MaterialTextureRef* pRefs) {
    const s32 count = unit.setup.setup.materialCount;
    for (s32 m = 0; m < count; ++m) {
        const nn::g3d::MaterialObj& material = *unit.obj.GetMaterial(m);
        InitMaterialBlocks(material, unit.setup.pass.GetMaterialResource(m));
        const u32 samplers = material.GetResource()->GetSamplerCount();
        MaterialTextures& textures = pTextures[m];
        textures.pModel = &unit.setup.model;
        textures.material = static_cast<u16>(m);
        textures.flags = 0;
        textures.pRefs = samplers ? pRefs : nullptr;
        textures.pTextureA = nullptr;
        textures.pTextureB = nullptr;
        unit.setup.model.GetMaterial(m)->pTextures = &textures;
        pRefs += samplers;
    }
}

/// Every copy of the shape's blocks, at the origin
void InitShapeBlocks(const nn::g3d::ShapeObj& shape, u32 copies, u32 serial) {
    for (u32 copy = 0; copy < copies; ++copy) {
        for (u32 view = 0; view < shape.GetCopyCount(); ++view) {
            const nn::gfx::Buffer& block = *shape.GetShapeBlockSlot(shape.IsPerView() ? copy + view * shape.GetViewStride() : copy);
            WriteShapeBlockDefaults(static_cast<u8*>(block.Map()), shape.GetResource()->vertexSkinCount, 0, serial);
            block.FlushMappedRange(0, nn::g3d::ShapeBlock::Size);
        }
    }
}

void InitShapes(ModelInitUnit& unit) {
    SetupUnit& setup = unit.setup.setup;
    const s32 count = setup.shapeCount;
    for (s32 k = 0; k < count; ++k) {
        setup.ppItems[k] = nullptr;
        setup.pCopyRecords[k].dirty = 0;
        InitShapeBlocks(unit.setup.model.pShapeEntries[k], setup.GetCopyCount(), unit.setup.model.serial);
    }
}

void BindMaterialTextures(ModelInitUnit& unit, s32 m, const ModelInitEnv& env) {
    const nn::g3d::MaterialObj& material = *unit.obj.GetMaterial(m);
    const u32 samplers = material.GetResource()->GetSamplerCount();
    if (samplers == 0) return;
    MaterialTextures& textures = *unit.setup.model.GetMaterial(m)->pTextures;
    for (u32 i = 0; i < samplers; ++i) {
        MaterialTextureRef& ref = textures.pRefs[i];
        ref = {};
        ref.pTarget = env.pTextureTarget;
        ref.pOwner = &textures;
        const auto* pView = static_cast<const agl::BoundTextureView*>(static_cast<const void*>(material.GetTexture(i)));
        ref.pTexture = pView ? pView->pTexture : nullptr;
        if (env.pTextures == nullptr || ref.pTexture == nullptr || !env.pTextures->pRecords->Contains(ref.pTexture)) continue;
        env.pTextures->Acquire(*ref.pTexture, agl::TexNameKey::Make(ref.pTexture->pName->text), ref);
    }
}

void SetTexturesBound(PassMaterialSet& set, s32 m) {
    MaterialSetEntry& entry = set.pMaterials[m];
    if (entry.state & TexturesBoundState) return;
    entry.state |= TexturesBoundState;
    set.flags |= MaterialSetRebuildFlag;
    entry.flags |= MaterialFlag::Rebuild;
}

void InitAnims(ModelInitUnit& unit, const ModelInitRecord& record, ModelInitEnv& env, SetupAllocContext* pCtx) {
    if (record.pAnim != nullptr) {
        unit.cull.pAnim = record.pAnim;
        StepModelAnim(unit.cull, 0.0f);   // (no time passes)
    } else if (record.autoAnims == 1 && env.HasAutoAnims()) {
        unit.cull.pAnim = env.MakeAutoAnims(unit.setup, pCtx);
    }
}

}  // namespace

bool TextureRecordHeap::Contains(const agl::BoundTexture* pTexture) const {
    const u8* p = reinterpret_cast<const u8*>(pTexture);
    const u8* pFirst = spare == SpareFirst ? pRecords + RecordSize : pRecords;
    const u8* pEnd = spare == SpareFirst ? pRecords + size : pRecords + size - RecordSize;
    return p >= pFirst && p < pEnd;
}

ModelInitLayout::ModelInitLayout(const nn::g3d::ResModel& res, s32 viewCount, usize modelSize) {
    usize samplers = 0;
    for (u32 m = 0; m < res.materialCount; ++m) samplers += res.pMaterialArray[m].GetSamplerCount();
    items = modelSize;
    copyRecords = items + res.shapeCount * sizeof(SetupShapeItem*);
    textureRefs = copyRecords + res.shapeCount * sizeof(ShapeCopyRecord);
    textures = textureRefs + samplers * sizeof(MaterialTextureRef);
    fixedSize = textures + res.materialCount * sizeof(MaterialTextures);
    size = fixedSize + GetMaterialSetSize(res.materialCount, res.shapeCount, static_cast<usize>(viewCount));
}

void InitModelUnit(ModelInitUnit& unit, const ModelInitRecord& record, ModelInitEnv& env, SetupAllocContext* pCtx) {
    SetupUnit& setup = unit.setup.setup;
    InitModelUnitFlags(setup, record);

    nn::g3d::ModelObj::InitializeArgument arg;
    arg.pRes = record.pRes;
    arg.SetLodCountMaxFromShapes();
    arg.viewCount = record.viewCount;
    arg.skeletonCopyCount = arg.shapeCopyCount = arg.materialCopyCount = static_cast<s32>(setup.GetCopyCount());
    arg.CalculateMemorySize();
    const usize modelSize = arg.layout.size;
    const ModelInitLayout layout(*record.pRes, record.viewCount, modelSize);

    ModelInitHeap heap;
    heap.pBase = static_cast<u8*>(AllocSetupMemory(pCtx->pAllocator, layout.size, UnitAlignment));
    heap.size = layout.size;
    u8* pMemory = static_cast<u8*>(heap.Alloc(layout.fixedSize, UnitAlignment));
    unit.obj.Initialize(arg, pMemory, modelSize);
    setup.OnModelObjMade();
    env.MakeBlocks(unit.setup, unit.obj, pCtx);

    setup.ppItems = At<SetupShapeItem*>(pMemory, layout.items);
    setup.pCopyRecords = At<ShapeCopyRecord>(pMemory, layout.copyRecords);
    InitMaterials(unit, At<MaterialTextures>(pMemory, layout.textures), At<MaterialTextureRef>(pMemory, layout.textureRefs));
    unit.obj.GetSkeleton()->ResetRootBone();
    setup.unitFlags &= static_cast<u16>(~SetupUnitFlag::Unk3);
    InitShapes(unit);

    FinishModelUnitItems(setup, record, pCtx);
    const ModelInitAlloc alloc{&heap, pCtx};
    BuildMaterialSet(&unit.cull, &alloc);
    // (the last LOD has no end)
    for (s32 v = 0; v < setup.GetViewCount(); ++v) setup.pLodBlocks[v].lodTable.sizeThresholds[setup.lodCount - 1] = 0.0f;

    const s32 materials = setup.materialCount;
    for (s32 m = 0; m < materials; ++m) {
        BindMaterialTextures(unit, m, env);
        SetTexturesBound(*setup.pMaterialSet, m);
    }
    InitAnims(unit, record, env, pCtx);
    setup.SetWorldMatrix(Identity, UnitScale);
    if (unit.cull.NeedsShapeSpheres()) unit.cull.UpdateShapeSpheres();
    if (ModelInstanceListener* pListener = GetPipelineManager().pInstanceListener) pListener->OnUnitMade(setup, pCtx);
    setup.MarkBlockCopies();
    setup.MarkMaterialCopies();

    nn::os::LockMutex(&env.pFile->mutex);
    env.pFile->units.pushBack(&unit.setup.model);
    nn::os::UnlockMutex(&env.pFile->mutex);
}

}  // namespace gsys

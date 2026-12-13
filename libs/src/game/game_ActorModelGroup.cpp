#include "game/game_ActorModelGroup.h"

#include "agl/agl_TextureTexels.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_ModelGroup.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_RenderPipeline.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_ResDic.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Heap.h"

#include <cstring>

namespace game {

namespace {

const agl::utl::ParameterTypeId ActorModelGroupParamTypeId{&engine::pActorModelGroupParamType,
                                                           engine::pActorModelParamTypeVtable};

constexpr f32 FramesPerSecond = 60.0f;
constexpr s32 BoneBlockKind = 3;

/// The model group creation's settings (model_group_create's x1)
struct ModelGroupCreateArg {
    u32 unk00;
    s32 viewCount;           // +0x04: the pipeline's
    u8 unk08;
    u8 unk09;
    u8 unk0a;
    u8 hasModelBit;          // +0x0b
    u8 reserved0c[4];
    u64 unk10;
    u8 unk18;
    u8 queueSet13;           // +0x19: the pipeline's pass config flag 13
    u8 reserved1a[6];
};
static_assert(NN_OFFSETOF(ModelGroupCreateArg, queueSet13) == 0x19);

/// A name and its length (model_group_setup's x2)
struct NameArg {
    const char* pName;
    u32 length;
    u32 unk0c;
};

template <typename T>
void AddRef(CountedParamResource<T>* pResource) {
    nn::os::AtomicRef<u32>(pResource->refCount).fetch_add(1, nn::os::MemoryOrder_Relaxed);
}
template <typename T>
void Release(CountedParamResource<T>* pResource) {
    // (the engine's counted resources share the stage parameter resource's layout and release)
    gsys::ReleaseStageResource(reinterpret_cast<gsys::GameBancParamResource*>(pResource), gsys::s_pReleaseQueue);
}

template <typename V>
const V& Inherited(const ActorModelGroupParam* pParam, V ActorModelGroupParam::*pValue,
                   u8 ActorModelGroupParam::*pOwn) {
    return agl::utl::GetInheritedValue(pParam, pValue, pOwn, ActorModelGroupParamTypeId);
}

/// Whether the model file's model of the parameters' name has its bit
bool HasModelBit(const ActorModelFile* pFile, const ActorModelNameResource& nameResource) {
    if (pFile == nullptr || pFile->modelCount == 0) return false;
    const char* pName = GetActorModelGroupName(nameResource.pParam)->pName;
    const u32 length = pName != nullptr ? static_cast<u32>(std::strlen(pName)) : 0;
    if (pFile->pModelDic == nullptr) return false;
    const s32 index = pFile->pModelDic->FindIndex(pName, length);
    if (index == nn::util::ResDic::Npos || pFile->pModels == nullptr) return false;
    return pFile->pModels[index].unk6c != 0;
}

/// The owner's values and flags from the parameter object
void ReadParams(ActorModelGroupOwner& owner, const ActorModelGroupParam* pParam) {
    using P = ActorModelGroupParam;
    owner.frames5c = Inherited(pParam, &P::seconds50, &P::ownSeconds50) * FramesPerSecond;
    owner.frames68 = Inherited(pParam, &P::seconds5c, &P::ownSeconds5c) * FramesPerSecond;
    owner.frames64 = Inherited(pParam, &P::seconds54, &P::ownSeconds54) * FramesPerSecond;
    owner.frames70 = Inherited(pParam, &P::seconds78, &P::ownSeconds78) * FramesPerSecond;
    owner.frames58 = owner.frames5c;
    owner.value6c = Inherited(pParam, &P::switch8d, &P::ownSwitch8d) == 1 ? *GetActorModelGroupValue(pParam) : 0;
    u32 flags = owner.flags;
    flags = (flags & ~ActorModelGroupOwner::Flag_Switch8c) | Inherited(pParam, &P::switch8c, &P::ownSwitch8c);
    flags = (flags & ~ActorModelGroupOwner::Flag_Switch8d) |
            (static_cast<u32>(Inherited(pParam, &P::switch8d, &P::ownSwitch8d) & 1u) << 1);
    flags = (flags & ~ActorModelGroupOwner::Flag_Switch96) |
            (static_cast<u32>(Inherited(pParam, &P::switch96, &P::ownSwitch96) & 1u) << 2);
    flags = (flags & ~ActorModelGroupOwner::Flag_Switch92) |
            (static_cast<u32>(Inherited(pParam, &P::switch92, &P::ownSwitch92) & 1u) << 7);
    flags = (flags & ~ActorModelGroupOwner::Flags_Switch8eCleared) |
            (static_cast<u32>(Inherited(pParam, &P::switch8e, &P::ownSwitch8e)) << 8);
    owner.flags = flags;
}

/// The bones' block: one member of a word 1, 1, 1, 1 per bone, flushed; the group's units bound to it
void MakeBoneBlock(ActorModelGroupOwner& owner, s32 boneCount) {
    agl::UniformBlock& block = owner.block;
    block.DeclareOfGame(1, owner.pHeap);
    block.AddMember(static_cast<u32>(boneCount), 4, 8, 0x10);
    block.AllocateMemoryOfGame(owner.pHeap, 2, 1);
    const nn::util::Float4 one = {1.0f, 1.0f, 1.0f, 1.0f};
    u8* pData = block.GetMemberData(0);
    for (s32 i = 0; i < boneCount; ++i) {
        std::memcpy(pData + static_cast<u32>(i) * block.GetMemberStride(0) * sizeof(u32), &one, sizeof(one));
    }
    block.FlushCurrentCopy();
    gsys::ModelGroup& group = *owner.pGroup;
    const u32 nodes = group.nodeCount < group.nodeLimit ? group.nodeCount : group.nodeLimit;
    for (u32 i = 0; i < nodes; ++i) BindModelUnitBlock(group.pNodes[i].pUnit, BoneBlockKind, &block, 0);
}

/// The records of the bones but the root (made when there were none; the old ones kept when the heap is full); null:
/// none
ActorModelBoneRecord* MakeRecords(ActorModelGroupOwner& owner, u32 count, u32* pCount) {
    const usize size = count * sizeof(ActorModelBoneRecord);
    void* pMemory = nullptr;
    if (sead::s_pHeapMgr == nullptr) {
        pMemory = sead::AlignedAlloc(8, size);
    } else {
        sead::Heap* pHeap = owner.pHeap != nullptr ? owner.pHeap : sead::GetCurrentHeap();
        if (pHeap != nullptr) pMemory = pHeap->TryAlloc(size, 8);
    }
    if (pMemory == nullptr) {
        *pCount = owner.recordCount;
        return owner.recordCount != 0 ? owner.pRecords : nullptr;
    }
    auto* pRecords = static_cast<ActorModelBoneRecord*>(pMemory);
    for (u32 i = 0; i < count; ++i) {
        ActorModelBoneRecord& r = pRecords[i];
        r.unk28 = 0;
        r.bone = 0;
        r.unk40 = 0;
        r.flags = 0;
        r.unk2c = 0xff;
        r.unk2e = 0xffff;
        r.unk30 = 0;
        r.unk34 = 0xff;
        r.unk36 = 0xffff;
        r.unk38 = 0;
        r.pGroup = nullptr;
        r.unk50 = -1;
        r.unk58 = 0;
        r.pVtable60 = pActorModelBoneRecordVtable;
        r.unk78 = 0;
        r.unk68 = 0;
        r.unk70 = 0;
        std::memset(r.reserved04, 0, sizeof(r.reserved04));
        r.time0c = 0.0f;
        r.time10 = 0.0f;
        r.value14 = 0;
        std::memset(r.reserved1c, 0, sizeof(r.reserved1c));
    }
    owner.recordCount = count;
    owner.pRecords = pRecords;
    *pCount = count;
    return pRecords;
}

/// Each record: the group, its bone, the owner's times and value; in the records mode bound to the record resource
void SetUpRecords(ActorModelGroupOwner& owner, u32 count, ActorModelGroupParamResource* pRecordResource) {
    for (u32 i = 0; i < count; ++i) {
        ActorModelBoneRecord& r = owner.pRecords[i < owner.recordCount ? i : 0];
        r.pGroup = owner.pGroup;
        r.bone = static_cast<s32>(i);
        r.time0c = owner.frames64;
        r.time10 = owner.frames68;
        r.value14 = owner.value6c;
        r.flags |= ActorModelBoneRecord::Flag_Ready;
        if (pRecordResource == nullptr || pRecordResource->pParam == nullptr) continue;
        AddRef(pRecordResource);
        ActorModelGroupParamResource* pHandle = pRecordResource;
        BindActorModelBoneRecord(&owner.pRecords[i < owner.recordCount ? i : 0], &pHandle, owner.pHeap);
        if (pHandle != nullptr) Release(pHandle);
    }
}

/// The block, then the records (the records mode: bound to the record resource) of a group of more than one bone
s32 MakeBones(ActorModelGroupOwner& owner, ActorModelGroupParamResource* pRecordResource, bool bindsRecords) {
    const s32 boneCount = owner.pGroup->ppHeads[0]->pUnit->GetBoneCount();
    if (boneCount <= 1) return boneCount;
    MakeBoneBlock(owner, boneCount);
    u32 count = 0;
    if (MakeRecords(owner, static_cast<u32>(boneCount - 1), &count) != nullptr) {
        SetUpRecords(owner, count, bindsRecords ? pRecordResource : nullptr);
    }
    return boneCount;
}

}  // namespace

bool InitActorModelGroup(ActorModelGroupOwner& owner, ActorModelNameResource* const& pNameResource,
                         ActorModelGroupParamResource* const& pParamResource, gsys::RenderPipeline* pPipeline, s32 mode,
                         ActorModelGroupParamResource* const& pRecordResource) {
    owner.unk10 = 0;
    owner.mode = static_cast<ActorModelGroupOwner::Mode>(mode);

    engine::res::Resource* pResource = owner.handle.GetResource();
    const auto* pObj = pResource != nullptr
                           ? static_cast<const ActorModelResourceObj*>(pResource->Cast(
                                 engine::MakeTypeObject(engine::pActorModelResourceType, engine::pActorModelResourceTypeVtable)))
                           : nullptr;
    ActorModelResource* pModel = pObj->pModel;
    const bool hasModelBit = HasModelBit(pModel->pFile, *pNameResource);

    ModelGroupCreateArg arg = {};
    arg.unk00 = 1;
    arg.viewCount = pPipeline != nullptr ? pPipeline->viewCount : 0;
    arg.unk08 = 1;
    arg.unk09 = 1;
    arg.unk0a = 1;
    arg.hasModelBit = hasModelBit;
    arg.unk10 = 0;
    arg.unk18 = 0xff;
    arg.queueSet13 =
        pPipeline != nullptr && (pPipeline->pPassConfig->flags & gsys::RenderPassConfig::Flag_QueueSet13) != 0;
    const char* pGroupName = GetActorModelGroupName(pNameResource->pParam)->pName;
    const char* pFileName = pModel->pFile->pName->text;
    sead::Heap* pHeap = owner.pHeap != nullptr ? owner.pHeap : sead::GetCurrentHeap();
    void* pGpuHeap = s_pActorModelGpuHeapHolder->pGpuHeap;
    gsys::SetupAllocContext context;
    context.pVtable = engine::pSetupAllocContextVtable;
    context.pAllocator = pHeap;
    context.pGpuHeap = pGpuHeap != nullptr ? pGpuHeap : pHeap;
    context.pUnk18 = agl::s_pScratchHeap != nullptr ? agl::s_pScratchHeap->pUnk80 : nullptr;
    gsys::ModelGroup* pGroup = CreateModelGroup(&pFileName, &arg, &context);
    const NameArg name = {pGroupName, pGroupName != nullptr ? static_cast<u32>(std::strlen(pGroupName)) : 0u, 0};
    SetUpModelGroup(pGroup, pModel, &name, &context);
    owner.pGroup = pGroup;
    if (pPipeline != nullptr) {
        const gsys::RenderPipeline* pOld = pGroup->pPipeline;
        if (pOld != nullptr && pOld != pPipeline) gsys::RemoveSceneGroup(*pOld, *pGroup);
        pGroup->pPipeline = pPipeline;
        gsys::OnGroupSceneSet(*pGroup);
    }

    ReadParams(owner, pParamResource->pParam);

    s32 boneCount = 0;
    switch (owner.mode) {
    case ActorModelGroupOwner::Mode::Block: {
        ActorModelGroupParamResource* pParams = pParamResource;
        if (pParams != nullptr) AddRef(pParams);
        boneCount = MakeBones(owner, nullptr, false);
        if (pParams != nullptr) Release(pParams);
        break;
    }
    case ActorModelGroupOwner::Mode::None: {
        ActorModelGroupParamResource* pParams = pParamResource;
        if (pParams != nullptr) {
            AddRef(pParams);
            Release(pParams);
        }
        owner.unk14 = 0;
        return true;
    }
    case ActorModelGroupOwner::Mode::BlockAndRecords: {
        ActorModelGroupParamResource* pParams = pParamResource;
        if (pParams != nullptr) AddRef(pParams);
        ActorModelGroupParamResource* pRecords = pRecordResource;
        if (pRecords != nullptr) AddRef(pRecords);
        boneCount = MakeBones(owner, pRecords, true);
        if (pRecords != nullptr) Release(pRecords);
        if (pParams != nullptr) Release(pParams);
        break;
    }
    default:
        return false;
    }
    if (boneCount < 2) return false;
    owner.unk14 = 0;
    return true;
}

}  // namespace game

// A group's models: made, taken out, a scene set
#include "gsys/gsys_ModelGroup.h"
#include "gsys/gsys_ModelInit.h"
#include "gsys/gsys_ModelItems.h"
#include "gsys/gsys_ModelResource.h"
#include "gsys/gsys_RenderPipeline.h"

#include "agl/agl_GPUMemBlock.h"
#include "engine/engine_Calls.h"
#include "nn/os/os_Atomic.h"

#include <new>

namespace gsys {

namespace {

/// The flags of a node model_group_setup adds
constexpr ModelGroupNodeFlag SetupNodeFlags = ModelGroupNodeFlag::Setup | ModelGroupNodeFlag::Added | ModelGroupNodeFlag::Enabled;
/// Where a cull callback's list node lies in it (behind its vtable)
constexpr s32 CullCallbackNodeOffset = 8;
constexpr s32 UnitAlignment = 8;

constexpr s32 GroupAlignment = 8;

/// An array of the group's from the context's heap (null: none made)
template <typename T>
T* AllocArray(const SetupAllocContext& context, u32 count) {
    return static_cast<T*>(agl::detail::AllocHeapMemory(context.pAllocator, sizeof(T) * count, GroupAlignment));
}

/// The head's depth: the heads its parent chain goes through
s32 GetHeadDepth(const ModelGroup& group, const ModelGroupNode& head) {
    s32 depth = 0;
    const ModelGroupNode* pNode = &head;
    s16 parent = head.parentHead;
    while (parent != ModelGroupNode::NoParent && pNode->parentBone != ModelGroupNode::NoParent) {
        ++depth;
        pNode = group.ppHeads[parent];
        parent = pNode->parentHead;
    }
    return depth;
}

}  // namespace

ModelGroup* CreateModelGroup(const char* const* ppName, const ModelGroupCreateArg* pArg, const SetupAllocContext* pContext) {
    const ModelGroupCreateArg& arg = *pArg;
    auto* pGroup = new (agl::detail::AllocHeapMemory(pContext->pAllocator, sizeof(ModelGroup), GroupAlignment)) ModelGroup;
    ModelGroup& group = *pGroup;
    group.pVtable = engine::pModelGroupVtable;
    group.pSecondaryVtable = engine::pModelGroupSecondaryVtable;
    group.attachments.init(ModelGroup::AttachmentNodeOffset);
    nn::os::InitializeMutex(&group.attachmentsMutex, true, 0);
    group.userData = arg.userData;
    if (arg.unitRecordFlag != 0) group.flags |= ModelGroupFlag::UnitRecordFlag;
    if (arg.viewLists != 0) group.flags |= ModelGroupFlag::ViewLists;
    if (arg.hasModelBit != 0) group.flags |= ModelGroupFlag::SharesGroupId;
    if (arg.queueSet13 != 0) group.flags |= ModelGroupFlag::QueueSet13;

    const u32 capacity = arg.nodeCapacity;
    if (static_cast<s32>(capacity) > 0) {
        if (ModelGroupNode* pNodes = AllocArray<ModelGroupNode>(*pContext, capacity)) {
            for (u32 i = 0; i < capacity; ++i) {
                ModelGroupNode& node = *new (&pNodes[i]) ModelGroupNode;
                node.callbacks.init(-1);
            }
            group.nodeCount = capacity;
            group.pNodes = pNodes;
        }
        if (ModelGroupNode** ppHeads = AllocArray<ModelGroupNode*>(*pContext, capacity)) {
            group.ppHeads = ppHeads;
            group.headCount = 0;
            group.headCapacity = static_cast<s32>(capacity);
        }
        if (ModelGroupNode** ppPrepared = AllocArray<ModelGroupNode*>(*pContext, capacity)) {
            group.ppPrepared = ppPrepared;
            group.preparedCount = 0;
            group.preparedCapacity = static_cast<s32>(capacity);
        }
    }
    group.viewCount = static_cast<u8>(arg.viewCount);
    group.name.terminate();
    const sead::SafeString name(*ppName);
    group.name.copy(name.cstr(), name.calcLength());
    group.copyCount = arg.copyCount;

    RenderPipelineManager& manager = GetPipelineManager();
    nn::os::LockMutex(&manager.groupsMutex);
    group.serial = manager.groupSerial++;
    if (arg.sharesRecord == 1) ShareGroupRecordOfGame(&manager, &group);
    manager.groups.pushBack(&group);
    if (ModelInstanceListener* pListener = manager.pInstanceListener) pListener->OnGroupCreated(&group, pContext);
    nn::os::UnlockMutex(&manager.groupsMutex);
    return &group;
}

ModelUnit* SetUpModelGroup(ModelGroup* pGroup, const ModelResource* pResource, const ResourceNameArg* pName,
                           SetupAllocContext* pContext) {
    ModelGroup& group = *pGroup;
    const agl::ResFileTex& file = *pResource->pResFile;
    const nn::g3d::ResModel* pRes = nullptr;
    if (file.pModelDic != nullptr) {
        const s32 index = file.pModelDic->FindIndex(pName->pName, pName->length);
        if (index != nn::util::ResDic::Npos) pRes = reinterpret_cast<const nn::g3d::ResModel*>(&file.pModels[index]);
    }
    ModelUnit& unit = *static_cast<ModelUnit*>(agl::detail::AllocHeapMemory(pContext->pAllocator, sizeof(ModelUnit), UnitAlignment));
    ConstructModelUnit(&unit);

    ModelInitRecord record;
    record.pRes = pRes;
    record.viewCount = group.viewCount;
    record.copyCount = static_cast<s8>(group.copyCount);   // signed, as the game reads it: NoCopies is -1, keep them
    record.pAnim = nullptr;
    record.autoAnims = 1;
    // (the game also puts ModelGroupFlag::UnitRecordFlag at +0x19, which model_unit_init does not read)
    record.viewLists = nn::util::HasAny(group.flags, ModelGroupFlag::ViewLists) ? 1 : 0;
    record.previousBlocks = nn::util::HasAny(group.flags, ModelGroupFlag::QueueSet13) ? 1 : 0;
    record.pInstancing = nullptr;
    InitModelUnit(&unit, &record, pContext);

    // its materials in the group's material group: a new one for the first model, else the first model's
    if (nn::util::HasAny(group.flags, ModelGroupFlag::SharesGroupId)) {
        const u16 groupId = group.nodeLimit == 0
                                ? static_cast<u16>(nn::os::AtomicRef<u32>(GetPipelineManager().nextGroupId).fetch_add(1) &
                                                   MaterialSetEntry::GroupIdMask)
                                : group.pNodes[0].pUnit->pMaterialSet->pMaterials[0].groupId;
        PassMaterialSet& set = *unit.pMaterialSet;
        for (u32 m = 0; m < set.materialCount; ++m) set.pMaterials[m].groupId = groupId;
    }

    // a head of its own
    const u16 index = group.nodeLimit++;
    ModelGroupNode& node = group.pNodes[group.nodeCount <= index ? 0u : index];
    node.headIndex = index;
    node.pUnit = &unit;
    node.pNext = nullptr;
    node.pNextVisible = nullptr;
    node.parentHead = ModelGroupNode::NoParent;
    node.parentBone = ModelGroupNode::NoParent;
    node.callbacks.offset = CullCallbackNodeOffset;
    node.flags = SetupNodeFlags;
    if (group.headCount < group.headCapacity) group.ppHeads[group.headCount++] = &node;
    if (nn::util::HasAny(group.flags, ModelGroupFlag::PipelineGroup)) {
        group.headKind = ModelGroupHeadKind::Pipeline;
    } else {
        group.headKind = group.headCount < 2 ? ModelGroupHeadKind::One : ModelGroupHeadKind::Several;
    }
    unit.OnMadeInGroup();
    unit.AsPlacementModel();   // (its answer unused, as the game's)

    // the heads whose points are prepared, by their depth
    group.preparedCount = 0;
    if (group.headCount != 0) {
        s32 depth = 0;
        do {
            const s32 heads = group.headCount;
            for (s32 h = 0; h < heads; ++h) {
                ModelGroupNode* pHead = group.ppHeads[h];
                if (GetHeadDepth(group, *pHead) == depth && group.preparedCount < group.preparedCapacity) {
                    group.ppPrepared[group.preparedCount++] = pHead;
                }
            }
            ++depth;
        } while (group.headCount != group.preparedCount);
    }

    if (ModelInstanceListener* pListener = GetPipelineManager().pInstanceListener) pListener->OnGroupUnitMade(&group, &unit, pContext);
    return &unit;
}

void ModelGroup::Clear() {
    const u32 count = GetUpdatedNodeCount();
    for (u32 i = 0; i < count; ++i) {
        ModelGroupNode& node = pNodes[i];
        node.pUnit->OnRemoved();
        node.callbacks.clear();
    }
    nodeLimit = 0;
    headCount = 0;
    preparedCount = 0;
    headKind = nn::util::HasAny(flags, ModelGroupFlag::PipelineGroup) ? ModelGroupHeadKind::Pipeline : ModelGroupHeadKind::One;
}

void ModelGroup::SetScene(const RenderPipeline* pScene) {
    if (pPipeline != nullptr && pPipeline != pScene) RemoveSceneGroup(*pPipeline, *this);
    pPipeline = pScene;
    OnGroupSceneSet(*this);
}

}  // namespace gsys

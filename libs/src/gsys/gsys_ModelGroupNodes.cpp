// A group's models: made, taken out, a scene set
#include "gsys/gsys_ModelGroup.h"
#include "gsys/gsys_ModelInit.h"
#include "gsys/gsys_ModelItems.h"
#include "gsys/gsys_ModelResource.h"
#include "gsys/gsys_RenderPipeline.h"

#include "agl/agl_GPUMemBlock.h"
#include "nn/os/os_Atomic.h"

namespace gsys {

namespace {

/// The flags of a node model_group_setup adds
constexpr ModelGroupNodeFlag SetupNodeFlags = ModelGroupNodeFlag::Setup | ModelGroupNodeFlag::Added | ModelGroupNodeFlag::Enabled;
/// Where a cull callback's list node lies in it (behind its vtable)
constexpr s32 CullCallbackNodeOffset = 8;
constexpr s32 UnitAlignment = 8;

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
    record.copyCount = group.copyCount;
    record.pAnim = nullptr;
    record.autoAnims = 1;
    // (the game also puts ModelGroupFlag::Unk1 at +0x19, which model_unit_init does not read)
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

// A group's models: added, taken out
#include "gsys/gsys_ModelGroup.h"

namespace gsys {

namespace {

constexpr u32 GroupIdMask = 0x1fff;

}  // namespace

void ModelGroup::ShareGroupId(const ModelUnit& unit, u32& nextGroupId) const {
    const u16 id = nodeLimit == 0 ? static_cast<u16>(nextGroupId++ & GroupIdMask)
                                  : pNodes[0].pUnit->pMaterialSet->pMaterials[0].groupId;
    PassMaterialSet& set = *unit.pMaterialSet;
    for (u32 i = 0; i < set.materialCount; ++i) set.pMaterials[i].groupId = id;
}

s32 ModelGroup::GetDepth(const ModelGroupNode& node) const {
    s32 depth = 0;
    const ModelGroupNode* pNode = &node;
    while (pNode->parentHead != ModelGroupNode::NoParent && pNode->parentBone != ModelGroupNode::NoParent) {
        ++depth;
        pNode = ppHeads[pNode->parentHead];
    }
    return depth;
}

/// The heads, the ones without a parent first
void ModelGroup::ListPrepared() {
    preparedCount = 0;
    if (headCount == 0) return;
    for (s32 depth = 0; preparedCount != headCount; ++depth) {
        for (s32 i = 0; i < headCount; ++i) {
            if (GetDepth(*ppHeads[i]) == depth && preparedCount < preparedCapacity) ppPrepared[preparedCount++] = ppHeads[i];
        }
    }
}

void ModelGroup::AddNode(ModelUnit& unit, bool setsUnk1, u32& nextGroupId) {
    if ((flags240 & Flag240_SharesGroupId) != 0) ShareGroupId(unit, nextGroupId);

    const u16 index = nodeLimit++;
    ModelGroupNode& node = pNodes[index < nodeCount ? index : 0];
    node.headIndex = index;
    node.pUnit = &unit;
    node.pNext = nullptr;
    node.pNextVisible = nullptr;
    node.parentHead = ModelGroupNode::NoParent;
    node.parentBone = ModelGroupNode::NoParent;
    node.flags = ModelGroupNode::Flag_Enabled | ModelGroupNode::Flag_Unk4;
    node.callbacks.offset = sizeof(void*);   // (behind the callback's virtual table)
    if (setsUnk1) node.flags |= ModelGroupNode::Flag_Unk1;
    if (headCount < headCapacity) ppHeads[headCount++] = &node;
    if ((flags240 & Flag240_Unk6) != 0) {
        unk24a = 2;
    } else {
        unk24a = headCount < 2 ? 0 : 1;
    }

    OnUnitAdded(*this, unit);
    ListPrepared();
    OnGroupNodeAdded(*this, unit);
}

void ModelGroup::Clear() {
    for (u32 i = 0; i < GetUpdatedNodeCount(); ++i) {
        ModelGroupNode& node = pNodes[i];
        OnUnitRemoved(*node.pUnit);
        sead::ListNode& head = node.callbacks.head;
        for (sead::ListNode* pNode = head.next; pNode != &head;) {
            sead::ListNode* const pNext = pNode->next;
            pNode->prev = nullptr;
            pNode->next = nullptr;
            pNode = pNext;
        }
        node.callbacks.count = 0;
        head.prev = &head;
        head.next = &head;
    }
    nodeLimit = 0;
    headCount = 0;
    preparedCount = 0;
    unk24a = (flags240 & Flag240_Unk6) != 0 ? 2 : 0;
}

void ModelGroup::SetScene(const RenderPipeline* pScene) {
    if (pPipeline != nullptr && pPipeline != pScene) RemoveSceneGroup(*pPipeline, *this);
    pPipeline = pScene;
    OnGroupSceneSet(*this);
}

}  // namespace gsys

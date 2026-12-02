// The model groups' part of the frame: where their models are and which of them are visible
#include "gsys/gsys_ModelGroup.h"

#include "gsys/gsys_RenderPipeline.h"
#include "nn/g3d/g3d_SkeletonObj.h"

namespace gsys {

nn::util::MatrixRowMajor4x3f CalcUnitBoneMatrix(const ModelUnit& unit, s32 bone) {
    const nn::util::MatrixColumnMajor4x3f& world = unit.pSkeleton->GetWorldMatrix(bone);
    nn::util::MatrixRowMajor4x3f matrix;
    for (s32 column = 0; column < 4; ++column) {
        matrix.m[0][column] = world.c[column].x;
        matrix.m[1][column] = world.c[column].y;
        matrix.m[2][column] = world.c[column].z;
    }
    if ((unit.placementFlags & ModelUnit::PlacementFlag_Offset) != 0) {
        for (s32 row = 0; row < 3; ++row) matrix.m[row][3] += unit.offset[row];
    }
    return matrix;
}

void ModelGroup::UpdatePlace() {
    const nn::util::MatrixRowMajor4x3f matrix = GetUnitBoneMatrix(*ppHeads[pivotHead]->pUnit, pivotBone);
    const u32 count = GetUpdatedNodeCount();
    for (u32 i = 0; i < count; ++i) {
        ModelUnit* pUnit = CastModelUnit(pNodes[i].pUnit);
        if (pUnit == nullptr) continue;
        for (s32 row = 0; row < 3; ++row) pUnit->translation[row] = matrix.m[row][3];
        pUnit->placementFlags |= ModelUnit::PlacementFlag_Translation;
    }
}

void ModelGroup::TellSceneChange() {
    const u32 count = GetUpdatedNodeCount();
    for (u32 i = 0; i < count; ++i) pNodes[i].pUnit->state |= ModelUnit::State_SceneChanged;
    sceneChange = pPipeline->sceneChangeCount;
}

void ModelGroup::RunCalcJob() {
    if ((calcFlags & Calc_Animation) != 0) ApplyGroupAnimation(*this);
    if ((calcFlags & Calc_Listener) != 0) UpdateGroupListener(*this, pListener);
    if ((calcFlags & Calc_Points) == 0) return;
    for (s32 i = 0; i < preparedCount; ++i) PrepareUnitPoints(*ppPrepared[i]->pUnit);
}

bool ModelGroup::UpdateFrame() {
    if ((flags240 & Flag240_Off) != 0 || (flags241 & Flag241_Off) != 0) {
        flags241 &= static_cast<u8>(~(Flag241_Unk1 | Flag241_Calc | Flag241_Updated));
        return false;
    }
    const bool hasCalc = (flags241 & Flag241_Calc) != 0;
    flags241 &= static_cast<u8>(~(Flag241_Off | Flag241_Unk1 | Flag241_Updated));
    if (hasCalc) {
        RunCalcJob();
        flags241 &= static_cast<u8>(~Flag241_Calc);
    }
    if (pivotHead != NoIndex && pivotBone != NoIndex) UpdatePlace();
    flags241 |= Flag241_Unk3 | Flag241_Unk5;
    if ((flags240 & Flag240_FollowsSceneChanges) != 0 && pPipeline->sceneChangeCount != sceneChange) TellSceneChange();
    flags241 |= Flag241_Updated;
    return true;
}

ModelGroupNode* ModelGroup::LinkVisible(s32 head, u32 viewMask, u8 layerMask, u32& order) {
    ModelGroupNode* pHead = ppHeads[head];
    const bool skips = (pHead->flags & ModelGroupNode::Flag_Skip) != 0;
    pHead->flags &= static_cast<u8>(~ModelGroupNode::Flag_Visible);
    if (skips) return nullptr;

    ModelGroupNode* pFirst = nullptr;
    ModelGroupNode* pLast = nullptr;
    for (ModelGroupNode* pNode = pHead; pNode != nullptr; pNode = pNode->pNext) {
        ModelUnit& unit = *pNode->pUnit;
        if ((pNode->flags & ModelGroupNode::Flag_Enabled) == 0 || (unit.viewMask & viewMask) == 0 ||
            (unit.pMaterialSet->layerMask & layerMask) == 0) {
            pNode->flags &= static_cast<u8>(~ModelGroupNode::Flag_Visible);
            continue;
        }
        pNode->flags |= ModelGroupNode::Flag_Visible;
        unit.flags16 |= ModelUnit::Flag16_Visible;
        if (pListener != nullptr) pListener->OnVisible(*this, unit, pHead->headIndex, order++);
        if (pLast == nullptr) {
            pFirst = pNode;
        } else {
            pLast->pNextVisible = pNode;
        }
        pLast = pNode;
    }
    if (pLast != nullptr) pLast->pNextVisible = nullptr;
    return pFirst;
}

}  // namespace gsys

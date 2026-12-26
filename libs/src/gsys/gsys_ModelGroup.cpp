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
    if (nn::util::HasAny(calcFlags, ModelGroupCalc::Animation)) ApplyGroupAnimation(*this);
    if (nn::util::HasAny(calcFlags, ModelGroupCalc::Listener)) UpdateGroupListener(*this, pListener);
    if (!nn::util::HasAny(calcFlags, ModelGroupCalc::Points)) return;
    for (s32 i = 0; i < preparedCount; ++i) PrepareUnitPoints(*ppPrepared[i]->pUnit);
}

bool ModelGroup::UpdateFrame() {
    // (frameFlags as an integer: with the enum's operators the step compiles to other code)
    using F = ModelGroupFrameFlag;
    constexpr u8 kOff = static_cast<u8>(F::Off), kListed = static_cast<u8>(F::Listed);
    constexpr u8 kCalc = static_cast<u8>(F::Calc), kUpdated = static_cast<u8>(F::Updated);
    constexpr u8 kEachUpdate = static_cast<u8>(F::Unk3 | F::Unk5);   // set by every update
    if (nn::util::HasAny(flags, ModelGroupFlag::Off) || (static_cast<u8>(frameFlags) & kOff) != 0) {
        frameFlags = static_cast<F>(static_cast<u8>(frameFlags) & static_cast<u8>(~(kListed | kCalc | kUpdated)));
        return false;
    }
    const bool hasCalc = (static_cast<u8>(frameFlags) & kCalc) != 0;
    frameFlags = static_cast<F>(static_cast<u8>(frameFlags) & static_cast<u8>(~(kOff | kListed | kUpdated)));
    if (hasCalc) {
        RunCalcJob();
        frameFlags = static_cast<F>(static_cast<u8>(frameFlags) & static_cast<u8>(~kCalc));
    }
    if (pivotHead != NoIndex && pivotBone != NoIndex) UpdatePlace();
    frameFlags = static_cast<F>(static_cast<u8>(frameFlags) | kEachUpdate);
    if (nn::util::HasAny(flags, ModelGroupFlag::FollowsSceneChanges) && pPipeline->sceneChangeCount != sceneChange) TellSceneChange();
    frameFlags = static_cast<F>(static_cast<u8>(frameFlags) | (kUpdated));
    return true;
}

void PrepareUnitPoints(ModelUnit& unit) {
    if (unit.NeedsShapeSpheres()) unit.UpdateShapeSpheres();
}

ModelGroupNode* ModelGroup::LinkVisible(s32 head, u32 viewMask, u8 layerMask, u32& order) {
    ModelGroupNode* pHead = ppHeads[head];
    const bool skips = nn::util::HasAny(pHead->flags, ModelGroupNodeFlag::Skip);
    pHead->flags &= ~ModelGroupNodeFlag::Visible;
    if (skips) return nullptr;

    ModelGroupNode* pFirst = nullptr;
    ModelGroupNode* pLast = nullptr;
    for (ModelGroupNode* pNode = pHead; pNode != nullptr; pNode = pNode->pNext) {
        ModelUnit& unit = *pNode->pUnit;
        if (!nn::util::HasAny(pNode->flags, ModelGroupNodeFlag::Enabled) || (unit.viewMask & viewMask) == 0 ||
            (unit.pMaterialSet->layerMask & layerMask) == 0) {
            pNode->flags &= ~ModelGroupNodeFlag::Visible;
            continue;
        }
        pNode->flags |= ModelGroupNodeFlag::Visible;
        unit.flags16 = unit.flags16 | ModelUnitFlag16::Visible;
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

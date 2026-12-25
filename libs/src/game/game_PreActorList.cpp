// The pre-actors' lists: a record, an instance and its matrix for every displayed placement

#include "game/game_PreActorRenderer.h"
#include "gsys/gsys_ModelInstance.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_ViewCreate.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Math.h"

#include <cstring>

namespace game {

namespace {

/// The model's placementFlags: its instances' offsets stay apart
constexpr u16 SplitOffsetPlacement = 1u << 7;

/// The game's identity, where a parent is missing
constexpr nn::util::MatrixRowMajor4x3f kIdentity = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}};

/// a * b of two 3x4 matrices as the engine's vector code does it: each row of b times a's column, fused, the
/// translation the first addend (the other columns start from +0)
nn::util::MatrixRowMajor4x3f Multiply(const nn::util::MatrixRowMajor4x3f& a, const nn::util::MatrixRowMajor4x3f& b) {
    nn::util::MatrixRowMajor4x3f result;
    for (s32 row = 0; row < 3; ++row) {
        for (s32 column = 0; column < 4; ++column) {
            f32 value = column == 3 ? a.m[row][3] : 0.0f;
            value = nn::util::math::fma(b.m[0][column], a.m[row][0], value);
            value = nn::util::math::fma(b.m[1][column], a.m[row][1], value);
            value = nn::util::math::fma(b.m[2][column], a.m[row][2], value);
            result.m[row][column] = value;
        }
    }
    return result;
}

bool IsDisplayed(const ActorSlot& slot) {
    return (slot.stateFlags & ActorSlotState::DisplayMask) == ActorSlotState::DisplayValue;
}

}  // namespace

void PreActorList::ClearRecords(s32 first) {
    const s32 rest = records.size() - first;
    if (rest == 0) return;
    std::memset(&records.get(first), 0, static_cast<usize>(static_cast<s64>(rest)) * sizeof(PreActorRecord));
}

const PreActorParent* PreActorParentList::Find(u32 index) {
    if (index >= count) return nullptr;
    nn::os::LockMutex(&mutex);
    const PreActorParent* pParent = pEntries[index < count ? index : 0].pParent;
    nn::os::UnlockMutex(&mutex);
    return pParent;
}

nn::util::MatrixRowMajor4x3f PreActorParentList::GetOuter(u32 index) {
    const PreActorParent* pParent = Find(index);
    return pParent != nullptr ? pParent->outer : kIdentity;
}

nn::util::MatrixRowMajor4x3f PreActorParentList::GetInner(u32 index) {
    const PreActorParent* pParent = Find(index);
    return pParent != nullptr ? pParent->inner : kIdentity;
}

void PlaceInstance(gsys::ModelInstance& instance, const ActorSlot& slot, PreActorParentList* pParents) {
    const f32 position[3] = {slot.position.x, slot.position.y, slot.position.z};
    nn::util::MatrixRowMajor4x3f matrix;
    for (s32 row = 0; row < 3; ++row) {
        for (s32 column = 0; column < 3; ++column) matrix.m[row][column] = slot.rotation[row][column];
        matrix.m[row][3] = position[row];
    }
    if (pParents != nullptr && slot.parentIndex != -1) {
        const u32 parent = static_cast<u16>(slot.parentIndex);
        const nn::util::MatrixRowMajor4x3f outer = pParents->GetOuter(parent);
        const nn::util::MatrixRowMajor4x3f inner = pParents->GetInner(parent);
        matrix = Multiply(outer, Multiply(inner, matrix));
    }
    instance.matrix = matrix;
    instance.flags |= gsys::ModelInstanceFlag::kWorldPending;
    const nn::util::Float3& scale = slot.pInfo->modelScale;
    instance.scale = {scale.x * slot.scale.x, scale.y * slot.scale.y, scale.z * slot.scale.z};
}

void PreActorRenderer::SetDrawn(gsys::ModelInstance& instance, ActorSlot& slot) const {
    const bool isDisplayed = IsDisplayed(slot);
    const bool isHidden = isDisplayed && IsHiddenByReference(slot);
    nn::os::AtomicRef<ActorSlotState> flags(slot.stateFlags);
    if (isHidden) {
        flags.fetch_or(ActorSlotState::HiddenByReference, nn::os::MemoryOrder_Relaxed);
    } else {
        flags.fetch_and(~ActorSlotState::HiddenByReference, nn::os::MemoryOrder_Relaxed);
    }
    instance.flags = static_cast<u16>((instance.flags & ~gsys::ModelInstanceFlag::kDraw) |
                                      (isDisplayed && !isHidden ? gsys::ModelInstanceFlag::kDraw : 0));
}

void PreActorRenderer::FillRecord(PreActorRecord& record, gsys::ModelInstance& instance, ActorSlot& slot, bool hasModel,
                                  u32 listIndex) const {
    record.pSlot = hasModel ? &slot : nullptr;
    record.pInstance = &instance;
    // (an instance of a pre-actor has its placement where other instances have their resource)
    instance.pResource = reinterpret_cast<const gsys::LodInstanceResource*>(&slot);
    const f32 random = CalcPlacementRandom(slot.hash);
    record.pInstance->SetSeed(random, gsys::ReadShapeMembers());
    record.bakeWords.words[0] = 0;
    record.bakeWords.words[1] = 0;
    record.probePoint = 0;
    slot.pRecords[listIndex] = &record;
    SetDrawn(*record.pInstance, slot);
}

void PreActorRenderer::FillGroup(PreActorGroup& group, u32 listIndex, PreActorParentList* pParents,
                                 PreActorBakes& bakes) {
    PreActorList& list = lists[listIndex];
    const s32 first = group.range.first;
    const s32 count = group.range.countAndFlags & PreActorGroup::CountMask;
    const s32 end = first + count;
    gsys::ModelUnit* const pModel = s_pPlacementManager->GetTypeModel(group.range.typeIndex);

    s32 parent = group.range.parentsBefore;
    for (s32 i = first; i < end; ++i) {
        ActorSlot& slot = *ppSlots[i];
        gsys::ModelInstance& instance = slot.parentIndex != -1 ? list.parentInstances.get(parent++) : list.instances.get(i);
        PreActorRecord& record = list.records.get(i);
        list.instancePointers.get(i) = &instance;
        FillRecord(record, instance, slot, pModel != nullptr, listIndex);
    }

    PreActorRange& range = list.ranges.get(group.range.typeIndex);
    range.first = group.range.first;
    range.countAndFlags = static_cast<u16>((group.range.countAndFlags & nn::util::ToUnderlying(PreActorRangeFlag::HasParents)) |
                                           (group.range.countAndFlags & PreActorRange::CountMask));
    if (pModel == nullptr) return;
    group.range.countAndFlags |= nn::util::ToUnderlying(PreActorRangeFlag::ModelReady);

    for (s32 i = first; i < end; ++i) {
        ActorSlot& slot = *ppSlots[i];
        gsys::ModelInstance& instance = *list.instancePointers.get(i);
        PlaceInstance(instance, slot, pParents);
        if (pModel->pInstanceSet != nullptr) {
            const u32 flags = (pModel->placementFlags & SplitOffsetPlacement) != 0 ? gsys::WorldMatrixSplitOffset : 0;
            gsys::SetModelWorldMatrixFull(pModel->pSphere[3], instance, pModel->pSphere, pModel->pInstanceSet->rows, flags);
            slot.pRenderInfo->UpdateInstanceFade(instance);
        }
        instance.ResetBakeWords();
        bakes.Update(listIndex, &slot, &instance, pModel);
    }
}

s32 PreActorRenderer::FillList(u32 listIndex, PreActorParentList* pParents, PreActorBakes& bakes) {
    s32 recordCount = 0;
    for (s32 i = 0; i < groupCount; ++i) {
        PreActorGroup& group = *ppGroups[i];
        const s32 end = group.range.first + (group.range.countAndFlags & PreActorGroup::CountMask);
        // (the game takes the end before the group's model)
        recordCount = recordCount > end ? recordCount : end;
        FillGroup(group, listIndex, pParents, bakes);
    }
    lists[listIndex].ClearRecords(recordCount);
    return recordCount;
}

}  // namespace game

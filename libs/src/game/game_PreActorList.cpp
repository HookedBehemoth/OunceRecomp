// The pre-actors' lists: a record, an instance and its matrix for every displayed placement
#include <algorithm>

#include "game/game_PreActorRenderer.h"
#include "gsys/gsys_ModelInstance.h"

namespace game {

namespace {

/// The model's placementFlags: its instances' offsets stay apart
constexpr u16 SplitOffsetPlacement = 1u << 7;

}  // namespace

void PreActorList::ClearRecords(s32 first) {
    const s32 size = records.size();
    if (size == first) return;
    PreActorRecord* pRecord = &records.get(first);
    for (s32 i = first; i < size; ++i, ++pRecord) {
        pRecord->pSlot = nullptr;
        pRecord->pInstance = nullptr;
        pRecord->bakeWords.words[0] = 0;
        pRecord->bakeWords.words[1] = 0;
        pRecord->probePoint = 0;
        pRecord->reserved1c[0] = pRecord->reserved1c[1] = pRecord->reserved1c[2] = pRecord->reserved1c[3] = 0;
    }
}

void PreActorRenderer::FillRecord(PreActorRecord& record, gsys::ModelInstance& instance, ActorSlot& slot, bool hasModel,
                                  u32 listIndex, const nn::g3d::ShapeMemberTable& members) const {
    record.pSlot = hasModel ? &slot : nullptr;
    record.pInstance = &instance;
    // (an instance of a pre-actor has its placement where other instances have their resource)
    instance.pResource = reinterpret_cast<const gsys::LodInstanceResource*>(&slot);
    instance.SetSeed(CalcPlacementRandom(slot.hash), members);
    record.bakeWords.words[0] = 0;
    record.bakeWords.words[1] = 0;
    record.probePoint = 0;
    slot.pRecords[listIndex] = &record;
    SetDrawn(instance, slot);
}

void PreActorRenderer::FillGroup(PreActorGroup& group, u32 listIndex, const PreActorListContext& context) {
    PreActorList& list = lists[listIndex];
    const nn::g3d::ShapeMemberTable& members = context.globals.members;
    const s32 first = group.range.first;
    const s32 end = first + (group.range.countAndFlags & PreActorGroup::CountMask);
    const gsys::ModelUnit* pModel = context.types.get(group.range.typeIndex).GetReadyUnit(context.loaders);

    s32 parent = group.range.parentsBefore;
    for (s32 i = first; i < end; ++i) {
        ActorSlot& slot = *ppSlots[i];
        gsys::ModelInstance& instance = slot.parentIndex != -1 ? list.parentInstances.get(parent++) : list.instances.get(i);
        list.instancePointers.get(i) = &instance;
        FillRecord(list.records.get(i), instance, slot, pModel != nullptr, listIndex, members);
    }

    PreActorRange& range = list.ranges.get(group.range.typeIndex);
    range.first = group.range.first;
    range.countAndFlags = static_cast<u16>(group.range.countAndFlags & (PreActorRange::CountMask | PreActorRange::Flag_HasParents));
    if (pModel == nullptr) return;
    group.range.countAndFlags |= PreActorGroup::Flag_ModelReady;

    for (s32 i = first; i < end; ++i) {
        ActorSlot& slot = *ppSlots[i];
        gsys::ModelInstance& instance = *list.instancePointers.get(i);
        PlaceInstance(instance, slot, context.pParents);
        if (pModel->pInstanceSet != nullptr) {
            const u32 flags = (pModel->placementFlags & SplitOffsetPlacement) != 0 ? gsys::WorldMatrixSplitOffset : 0;
            gsys::SetModelWorldMatrixFull(pModel->pSphere[3], instance, pModel->pSphere, pModel->pInstanceSet->rows, flags, members);
            UpdateInstanceFade(instance, &slot, members);
        }
        instance.SetBakeWords(gsys::BakeWords{}, context.globals.system.files.instanceRow, members);
        // (the model as the baked lighting sees it)
        context.bakes.Update(listIndex, &slot, &instance, reinterpret_cast<const gsys::BakeModelObject*>(pModel), context.globals);
    }
}

s32 PreActorRenderer::FillList(u32 listIndex, const PreActorListContext& context) {
    s32 recordCount = 0;
    for (s32 i = 0; i < groupCount; ++i) {
        PreActorGroup& group = *ppGroups[i];
        FillGroup(group, listIndex, context);
        recordCount = std::max(recordCount, group.range.first + (group.range.countAndFlags & PreActorGroup::CountMask));
    }
    lists[listIndex].ClearRecords(recordCount);
    context.bakes.EndFrame(context.globals);
    return recordCount;
}

}  // namespace game

// The pre-actors' models: the types' models in the list's group

#include "game/game_PreActorRenderer.h"
#include "agl/agl_TextureTexels.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_ModelGroup.h"
#include "gsys/gsys_ShapeCull.h"
#include "nn/os/os_Atomic.h"
#include "sead/sead_Heap.h"

#include <cstring>

namespace game {

gsys::ModelUnit* PreActorRenderInfo::GetModel() const {
    // (the type's slot as gsys has it)
    return const_cast<gsys::ModelUnit*>(reinterpret_cast<const gsys::ResourceSlot*>(this)->GetReadyUnit());
}

gsys::ModelUnit* PlacementManager::GetTypeModel(u32 typeIndex) const {
    return const_cast<gsys::ModelUnit*>(types.get(typeIndex).GetReadyUnit());
}

bool PreActorRenderInfo::IsLoadFinished() const {
    using engine::res::HandleFlag;
    if (pInfo == nullptr) return false;
    const bool hasModel = pInfo->pModelProjectName[0] != '\0';
    if (hasModel) {
        if (pHandle == nullptr) return false;
        bool isAnyDone = false;
        // false: it still loads
        const auto look = [&](const engine::res::Handle& handle) {
            if (handle.IsFailed()) return true;
            if (handle.IsLoadDone()) {
                isAnyDone = true;
                return true;
            }
            return !NN_UTIL_HAS_ANY(handle.flags, HandleFlag::Requested) || handle.IsReady() || handle.IsFailed();
        };
        if (!look(pHandle->handle)) return false;
        for (s32 i = 0; i < pHandle->dependencyCount; ++i) {
            if (!look(pHandle->pDependencies[i])) return false;
        }
        if (!isAnyDone) return false;
    }
    const ActorInfoRow* pRow = pInfo->pRow;
    if (pRow == nullptr || (pRow->pElinkUserName[0] == '\0' && pRow->pSlinkUserName[0] == '\0')) return hasModel;
    return NN_UTIL_HAS_ANY(flags, PreActorRenderInfoFlag::Loaded) && !NN_UTIL_HAS_ANY(flags, PreActorRenderInfoFlag::Unk17);
}

void UpdateSlotShown(ActorLinkUnits*, ActorSlot& slot) {
    constexpr u32 ShownBit = 1;   // gsys::ModelInstance::flags, and the first view of gsys::ModelUnit::viewMask
    const bool isShown = (slot.stateFlags & ActorSlotState::DisplayMask) == ActorSlotState::DisplayValue;
    if (isShown && NN_UTIL_HAS_ANY(slot.pInfo->flags, ActorInfoFlag::FarActor)) {
        const ActorLink* pLinks = s_pPlacementManager->pLinks->pLinks;
        for (u32 link = slot.firstLinkTo; link != ActorLink::None; link = pLinks[link].nextTo & ActorLink::None) {
            if (std::strcmp(pLinks[link].pName, "Reference") != 0) continue;
            if (pLinks[link].pSource != nullptr) return;
            break;
        }
    }
    for (const PreActorRecord* pRecord : slot.pRecords) {
        if (slot.pRenderInfo == nullptr) return;
        gsys::ModelUnit* const pModel = slot.pRenderInfo->GetModel();
        if (pModel == nullptr || pRecord == nullptr || pRecord->pSlot != &slot) continue;
        gsys::ModelInstance& instance = *pRecord->pInstance;
        instance.flags = static_cast<u16>((instance.flags & ~ShownBit) | (isShown ? ShownBit : 0));
        // (a model of instances stays shown for the others)
        if (isShown || pModel->pInstanceSet == nullptr) pModel->viewMask = (pModel->viewMask & ~ShownBit) | (isShown ? ShownBit : 0);
    }
}

void PreActorRenderer::RegisterModels(PreActorList& list) {
    list.animatedCount = 0;
    for (s32 i = 0; i < groupCount; ++i) {
        const PreActorGroup& group = *ppGroups[i];
        if ((group.range.countAndFlags & nn::util::ToUnderlying(PreActorRangeFlag::ModelReady)) == 0) continue;
        gsys::ModelUnit* const pModel = s_pPlacementManager->GetTypeModel(group.range.typeIndex);
        if (pModel == nullptr) continue;
        // (the engine's allocation context on the stack: the thread's current heap)
        const gsys::SetupAllocContext context = gsys::SetupAllocContext::OfCurrentHeap();
        list.pGroup->AddNode(*pModel, false, &context);

        const ActorInfo& info = s_pPlacementManager->infos.get(group.range.typeIndex);
        if (!NN_UTIL_HAS_ANY(info.flags, ActorInfoFlag::NotTurnToActor)) continue;
        if (pModel->pAnim == nullptr || pModel->pAnim->list1Count < 1) continue;
        if (list.animatedCount >= PreActorList::AnimatedMax) continue;
        const u16 head = list.animatedCount++;
        list.animatedHeads[head] = static_cast<u16>(list.pGroup->headCount - 1);
    }
}

void PreActorRenderer::FinishList(u32 listIndex, s32 recordCount) {
    PreActorList& list = lists[listIndex];
    if (listCallback.IsSet()) {
        PreActorRecordSpan span;
        span.count = 0;
        span.pRecords = nullptr;
        if (recordCount >= 1 && list.records.data() != nullptr) {
            span.count = recordCount;
            span.pRecords = list.records.data();
        }
        listCallback.Invoke(&span);
    }

    nn::os::AtomicRef<PreActorRendererFlag> flags(flags600);
    PreActorRendererFlag old = flags600;
    constexpr PreActorRendererFlag kFinish = PreActorRendererFlag::Unk7 | PreActorRendererFlag::NoModels;
    while ((old & kFinish) == PreActorRendererFlag::Unk7) {
        if (flags.compare_exchange_strong(old, old & ~kFinish, nn::os::MemoryOrder_Relaxed)) {
            break;
        }
    }
    if (!nn::util::HasAny(old, PreActorRendererFlag::NoModels)) {
        nn::os::LockMutex(&list.mutex);
        list.pGroup->Clear();
        RegisterModels(list);
        list.pGroup->SetScene(reinterpret_cast<gsys::RenderPipeline*>(*gsys::s_pRmRoot->ppMainScene));
        nn::os::UnlockMutex(&list.mutex);
    }

    nn::os::LockMutex(&listMutex);
    filledList = static_cast<u8>(listIndex);
    nn::os::UnlockMutex(&listMutex);
}

}  // namespace game
